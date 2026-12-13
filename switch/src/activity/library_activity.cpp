#include "activity/library_activity.hpp"

#include "activity/settings_activity.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <exception>
#include <set>
#include <thread>

#include <cmath>

#include "core/bech32.hpp"
#include "core/config.hpp"
#include "core/home_sections.hpp"
#include "core/log.hpp"
#include "core/notice.hpp"
#include "core/outbox.hpp"
#include "core/relay_health.hpp"
#include "core/watch_state.hpp"
#include "media/cover_cache.hpp"
#include "ui/home_grid.hpp"
#include "ui/input.hpp"
#include "ui/movie_grid.hpp"

namespace moviearchive {
namespace {

const char* sortLabel(SortOption option)
{
    switch (option) {
    case SortOption::Alphabetical:
        return "A-Z";
    case SortOption::ReleaseYear:
        return "Year";
    case SortOption::Likes:
        return "Likes";
    case SortOption::Zaps:
        return "Zaps";
    case SortOption::UnwatchedFirst:
        return "Unwatched first";
    case SortOption::UploadDate:
    default:
        return "Latest";
    }
}

// A since query cannot see edits, deletes or notes that reached a relay late,
// so now and then we ask for everything again.
constexpr int64_t kFullRefreshSeconds = 7 * 24 * 3600;

// The library keeps a profile together with its time; the cache file keeps the raw
// content only. This is the way from the file to the library.
std::map<std::string, nostr::Profile> profilesForLibrary(const std::map<std::string, std::string>& saved)
{
    std::map<std::string, nostr::Profile> profiles;
    for (const auto& [pubkey, content] : saved) {
        nostr::Profile profile;
        profile.content = content;
        profiles[pubkey] = profile;
    }
    return profiles;
}

// Holding up or down moves one row each 260 ms. A row needs about 120 ms of
// work for its seven covers, and the pictures are sent to the graphics chip a
// few at a time, so this keeps the grid close to the pictures.
constexpr int kScrollRepeatTrigger = 700;   // ms before the first repeat
constexpr int kScrollRepeatInterval = 260;  // ms between repeats

// A header pill: a Kenney button icon and a text. It does not take the focus,
// so the grid keeps it; X and Y open the same lists, and a touch taps the pill.
brls::Box* makeHintButton(const char* iconName, const std::string& text,
    brls::Label** labelOut, std::function<void()> onClick)
{
    auto* box = new brls::Box(brls::Axis::ROW);
    box->setAlignItems(brls::AlignItems::CENTER);
    box->setPadding(6.0f, 14.0f, 6.0f, 10.0f);
    box->setCornerRadius(8.0f);
    box->setBackgroundColor(nvgRGBA(255, 255, 255, 26));
    box->setMarginRight(12.0f);

    auto* icon = new brls::Image();
    icon->setImageFromFile(std::string(BRLS_RESOURCES) + "hints/" + iconName + ".png");
    icon->setWidth(24.0f);
    icon->setHeight(24.0f);
    icon->setScalingType(brls::ImageScalingType::FIT);
    icon->setMarginRight(8.0f);
    box->addView(icon);

    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(15.0f);
    box->addView(label);
    if (labelOut != nullptr)
        *labelOut = label;

    // A hint without a tap does nothing: the A button is not a button here.
    if (onClick)
        box->addGestureRecognizer(new brls::TapGestureRecognizer(box, std::move(onClick)));
    return box;
}

// The hint box of Home goes away 5 s after the last input and comes back on the
// next one. Any button counts, mapped or not, and so does the movement of a
// stick: the box reads the controller itself.
constexpr double kHintsHoldMs = 5000.0;
constexpr double kHintsFadeMs = 200.0;
constexpr double kHintsTickMs = 40.0;

// Where the focus was: the row and the cover in it. A refresh reloads the
// cells, so the place is taken before the reload and put back after it.
struct FocusSpot {
    int row = -1;
    int column = -1;
};

// True when the focus is inside that frame. The other screen's rows are also
// TileRowCells, and their row numbers mean nothing here.
bool insideFrame(brls::View* view, brls::View* frame)
{
    for (brls::View* v = view; v != nullptr; v = v->getParent()) {
        if (v == frame)
            return true;
    }
    return false;
}

TileRowCell* rowCellOf(brls::View* view)
{
    for (brls::View* v = view; v != nullptr; v = v->getParent()) {
        if (auto* cell = dynamic_cast<TileRowCell*>(v))
            return cell;
    }
    return nullptr;
}

FocusSpot spotOf(brls::View* focus)
{
    FocusSpot spot;
    TileRowCell* cell = focus != nullptr ? rowCellOf(focus) : nullptr;
    if (cell == nullptr)
        return spot;
    spot.row = cell->getIndexPath().row;
    spot.column = cell->columnOf(focus);
    return spot;
}

TileRowCell* findRowCell(brls::View* view, int row)
{
    if (view == nullptr)
        return nullptr;
    if (auto* cell = dynamic_cast<TileRowCell*>(view)) {
        if (cell->getIndexPath().row == row)
            return cell;
    }
    if (auto* box = dynamic_cast<brls::Box*>(view)) {
        for (brls::View* child : box->getChildren()) {
            if (auto* found = findRowCell(child, row))
                return found;
        }
    }
    return nullptr;
}

// Scrolls the row back in and puts the focus on the same cover. The frame only
// keeps the rows near the window, so the scroll comes first.
void restoreSpot(brls::RecyclerFrame* frame, const FocusSpot& spot)
{
    if (frame == nullptr || spot.row < 0)
        return;

    frame->selectRowAt(brls::IndexPath(0, static_cast<size_t>(spot.row), 0), false);

    TileRowCell* cell = findRowCell(frame, spot.row);
    if (cell == nullptr) {
        brls::Application::giveFocus(frame);
        return;
    }
    if (spot.column >= 0 && cell->focusColumn(spot.column))
        return;
    brls::Application::giveFocus(cell->getDefaultFocus());
}

// What the watch state says about each cover, ready for the grid and the
// shelves: the two keys for the filters and the badges by note id.
struct WatchMaps {
    std::set<std::string> watched;
    std::set<std::string> favorites;
    std::map<std::string, WatchBadge> badges;
};

WatchMaps watchMapsFor(const std::vector<Movie>& movies)
{
    WatchMaps maps;
    const watchstate::Store& store = watchstate::sharedStore();
    for (const auto& movie : movies) {
        const watchstate::Entry* entry = watchstate::find(store, watchstate::keyFor(movie));
        if (entry == nullptr)
            continue;

        WatchBadge badge;
        badge.watched = entry->watched;
        // The same rule as the Continue shelf, so a film with the watching
        // badge is always one the shelf offers.
        badge.inProgress = watchstate::canResume(*entry);
        badge.favorite = entry->favorite;
        if (badge.watched)
            maps.watched.insert(movie.id);
        if (badge.favorite)
            maps.favorites.insert(movie.id);
        if (badge.watched || badge.inProgress || badge.favorite)
            maps.badges[movie.id] = badge;
    }
    return maps;
}

const std::vector<SortOption>& sortOptions()
{
    static const std::vector<SortOption> options = {
        SortOption::UploadDate,
        SortOption::Alphabetical,
        SortOption::ReleaseYear,
        SortOption::Likes,
        SortOption::Zaps,
        SortOption::UnwatchedFirst,
    };
    return options;
}

}  // namespace

LibraryActivity::LibraryActivity() { MA_LOG("activity: library created"); }

LibraryActivity::~LibraryActivity()
{
    if (state_) {
        state_->cancelled = true;
        state_->status = nullptr;
        state_->genreLabel = nullptr;
        state_->sortLabel = nullptr;
        state_->favoritesLabel = nullptr;
        state_->grid = nullptr;
        state_->source = nullptr;
        state_->root = nullptr;
        state_->allView = nullptr;
        state_->status = nullptr;
        state_->headerStatus = nullptr;
        state_->homeStatus = nullptr;
        state_->homeView = nullptr;
        state_->homeGrid = nullptr;
        state_->homeSource = nullptr;
        state_->hints = nullptr;
        state_->noticeBox = nullptr;
        state_->noticeLabel = nullptr;
    }
    // Let the worker finish before the app shuts the sockets down. A thread
    // still inside a TLS read at that point crashes the app.
    if (worker_.joinable()) {
        for (int i = 0; i < 30 && state_ && !state_->finished.load(); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));

        if (!state_ || state_->finished.load()) {
            worker_.join();
            MA_LOG("activity: library destroyed, worker joined");
        } else {
            worker_.detach();
            MA_LOG("activity: library destroyed, worker still busy, detached");
        }
    } else {
        MA_LOG("activity: library destroyed");
    }
}

void LibraryActivity::willAppear(bool resetState)
{
    brls::Application::setRepeatTiming(kScrollRepeatTrigger, kScrollRepeatInterval);
    brls::Activity::willAppear(resetState);
}

void LibraryActivity::onResume()
{
    // Back from the player: scroll slowly again, and show the new watch state.
    // The player writes the place before it closes, so the badges are fresh.
    brls::Application::setRepeatTiming(kScrollRepeatTrigger, kScrollRepeatInterval);
    if (state_ != nullptr && state_->library != nullptr) {
        refreshGrid(state_);
        refreshHome(state_);
    }
}

brls::View* LibraryActivity::createContentView()
{
    MA_STEP("activity: create content view");

    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    // The focus sits here while a mode has nothing to show, so X and B keep
    // working on an empty screen.
    root->setFocusable(true);
    root->setHideHighlight(true);

    state_ = std::make_shared<LoadState>();
    state_->root = root;

    CoverCache::instance().configure("sdmc:/switch/MovieArchive/covers");

    // All Movies: the header with the controls, then the whole grid.
    auto* allView = new brls::Box(brls::Axis::COLUMN);
    allView->setGrow(1.0f);
    createHeader(allView);

    auto* grid = new brls::RecyclerFrame();
    grid->setGrow(1.0f);
    grid->setPadding(8.0f, 14.0f, 18.0f, 14.0f);
    grid->estimatedRowHeight = kRowHeight;
    grid->registerCell("MovieRow", []() { return new MovieRow(); });

    auto* source = new MovieGridDataSource();
    grid->setDataSource(source, true);
    allView->addView(grid);
    root->addView(allView);

    state_->grid = grid;
    state_->source = source;
    state_->allView = allView;

    // Home: the shelves, with no header at all.
    createHomeView(root);
    startHintTicker(state_);

    // X on Home opens All Movies, where X picks the genre; L is All Movies only.
    // Y is Sort there and Settings on Home, which has no header of its own. B
    // comes back from All Movies and does nothing on Home.
    root->registerAction("All Movies", brls::BUTTON_X, [this](brls::View*) {
        if (state_ != nullptr && state_->homeMode) {
            showMode(false);
        } else {
            openGenreDropdown();
        }
        return true;
    });
    root->registerAction("Sort", brls::BUTTON_Y, [this](brls::View*) {
        if (state_ == nullptr)
            return false;
        if (state_->homeMode) {
            openSettings();
            return true;
        }
        openSortDropdown();
        return true;
    });
    root->registerAction("Favorites", brls::BUTTON_LB, [this](brls::View*) {
        if (state_ == nullptr || state_->homeMode)
            return false;
        toggleFavorites();
        return true;
    });
    root->registerAction("Home", brls::BUTTON_B, [this](brls::View*) {
        if (state_ != nullptr && !state_->homeMode) {
            showMode(true);
            return true;
        }
        return false;
    });

    showMode(true);

    // The card first, so the shelves are usable before any relay answers.
    loadCachedLibrary();
    startLoad();
    return root;
}

void LibraryActivity::openSettings()
{
    // The curator names come from the profiles that are in memory already, so the
    // screen needs no parse of the library file.
    std::map<std::string, std::string> profiles;
    if (state_ != nullptr && state_->library != nullptr) {
        for (const auto& [pubkey, profile] : state_->library->profiles)
            profiles[pubkey] = profile.content;
    }
    brls::Application::pushActivity(new SettingsActivity(std::move(profiles)));
}

void LibraryActivity::createHomeView(brls::Box* root)
{
    auto* home = new brls::Box(brls::Axis::COLUMN);
    home->setGrow(1.0f);
    home->setPadding(10.0f, 0.0f, 0.0f, 0.0f);

    auto* grid = new brls::RecyclerFrame();
    grid->setGrow(1.0f);
    grid->setPadding(0.0f, 14.0f, 8.0f, 14.0f);
    grid->estimatedRowHeight = kHomeRowHeight;
    grid->registerCell("HomeShelf", []() { return new HomeShelfCell(); });

    auto* source = new HomeDataSource();
    grid->setDataSource(source, true);
    home->addView(grid);

    state_->homeGrid = grid;
    state_->homeSource = source;

    // The loading text floats in the middle and goes away with the first shelf.
    auto* statusBox = new brls::Box(brls::Axis::ROW);
    statusBox->setPositionType(brls::PositionType::ABSOLUTE);
    statusBox->setPositionTop(120.0f);
    statusBox->setWidthPercentage(100.0f);
    statusBox->setJustifyContent(brls::JustifyContent::CENTER);

    auto* status = new brls::Label();
    status->setText("Loading from the relays");
    status->setFontSize(17.0f);
    status->setTextColor(nvgRGBA(200, 200, 208, 255));
    statusBox->addView(status);
    home->addView(statusBox);
    state_->homeStatus = status;

    // The hints float over the covers in the lower left: they take no room from
    // the shelves and they never take the focus. They go away 5 s after the
    // last input, and any input brings them back.
    auto* hints = new brls::Box(brls::Axis::ROW);
    hints->setPositionType(brls::PositionType::ABSOLUTE);
    hints->setPositionLeft(12.0f);
    hints->setPositionBottom(12.0f);
    hints->setAlignItems(brls::AlignItems::CENTER);
    hints->setPadding(6.0f, 10.0f, 6.0f, 10.0f);
    hints->setCornerRadius(8.0f);
    hints->setBackgroundColor(nvgRGBA(0, 0, 0, 140));
    hints->addView(makeHintButton("switch_button_a", "Open", nullptr, nullptr));
    hints->addView(makeHintButton("switch_button_x", "All Movies", nullptr, [this]() {
        // A tap on the faded box only brings it back, so a stray touch over a
        // cover never changes the screen.
        if (state_ == nullptr)
            return;
        if (state_->hintsAlpha < 0.5f) {
            pokeHints(state_);
            return;
        }
        showMode(false);
    }));
    hints->addView(makeHintButton("switch_button_y", "Settings", nullptr, [this]() {
        // The same rule as All Movies: a tap on the faded box only brings it
        // back, so a stray touch over a cover never changes the screen.
        if (state_ == nullptr)
            return;
        if (state_->hintsAlpha < 0.5f) {
            pokeHints(state_);
            return;
        }
        openSettings();
    }));
    home->addView(hints);
    state_->hints = hints;

    // What failed floats in the lower right, over the covers: no room of its
    // own and no focus. It is the only way a failed save or refresh can be seen
    // on the console, because the log is not on the screen. A save that failed
    // and then worked takes the box away again by itself.
    auto* noticeBox = new brls::Box(brls::Axis::ROW);
    noticeBox->setPositionType(brls::PositionType::ABSOLUTE);
    noticeBox->setPositionRight(12.0f);
    noticeBox->setPositionBottom(12.0f);
    noticeBox->setPadding(6.0f, 10.0f, 6.0f, 10.0f);
    noticeBox->setCornerRadius(8.0f);
    noticeBox->setBackgroundColor(nvgRGBA(132, 28, 28, 220));
    noticeBox->setVisibility(brls::Visibility::GONE);

    auto* noticeLabel = new brls::Label();
    noticeLabel->setFontSize(15.0f);
    noticeLabel->setTextColor(nvgRGBA(255, 224, 218, 255));
    noticeBox->addView(noticeLabel);
    home->addView(noticeBox);
    state_->noticeBox = noticeBox;
    state_->noticeLabel = noticeLabel;

    root->addView(home);
    state_->homeView = home;
}

void LibraryActivity::showMode(bool home)
{
    if (state_ == nullptr)
        return;

    state_->homeMode = home;
    if (state_->homeView != nullptr)
        state_->homeView->setVisibility(home ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    if (state_->allView != nullptr)
        state_->allView->setVisibility(home ? brls::Visibility::GONE : brls::Visibility::VISIBLE);

    // The progress lines go to the floating label on Home and to the header on
    // All Movies. The new label starts with the count, or with the loading text
    // while there is no library yet;
    state_->status = home ? state_->homeStatus : state_->headerStatus;
    if (state_->status != nullptr)
        state_->status->setText(state_->library ? "" : "Loading from the relays");
    if (home)
        refreshHome(state_);
    else
        refreshGrid(state_);

    // Back on Home the hints show again for 5 s, so their buttons are known.
    if (home)
        pokeHints(state_);

    const bool hasContent = home
        ? (state_->homeSource != nullptr && state_->homeSource->shelfCount() > 0)
        : (state_->library != nullptr);
    brls::View* focus = hasContent
        ? (home ? static_cast<brls::View*>(state_->homeGrid) : static_cast<brls::View*>(state_->grid))
        : static_cast<brls::View*>(state_->root);
    if (focus != nullptr)
        brls::Application::giveFocus(focus);

    MA_LOG("activity: %s", home ? "home shelves" : "all movies");
}

void LibraryActivity::startHintTicker(const std::shared_ptr<LoadState>& state)
{
    std::weak_ptr<LoadState> weak = state;
    // The tick holds itself, like the heartbeat of main.cpp, so it runs until
    // the screen goes away.
    auto tick = std::make_shared<std::function<void()>>();
    *tick = [weak, tick]() {
        auto locked = weak.lock();
        if (!locked || locked->cancelled)
            return;
        LibraryActivity::tickHints(locked);
        brls::delay(static_cast<int>(kHintsTickMs), *tick);
    };
    brls::delay(static_cast<int>(kHintsTickMs), *tick);
}

void LibraryActivity::tickHints(const std::shared_ptr<LoadState>& state)
{
    if (state == nullptr || state->cancelled || state->hints == nullptr)
        return;

    // The failure words are read every tick, so a save or a download that failed
    // a moment ago is on the screen by the next frame, and it leaves when that
    // work works again.
    const std::string noticeText = notice::text();
    if (state->noticeLabel != nullptr && noticeText != state->noticeShown) {
        state->noticeShown = noticeText;
        if (state->noticeBox != nullptr)
            state->noticeBox->setVisibility(
                noticeText.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
                state->noticeLabel->setText(noticeText);
    }

    const double nowMs = brls::getCPUTimeUsec() / 1000.0;
    const double deltaMs = state->hintsLastTickMs > 0.0 ? nowMs - state->hintsLastTickMs : 0.0;
    state->hintsLastTickMs = nowMs;
    if (state->hintsLastPressMs <= 0.0)
        state->hintsLastPressMs = nowMs;

    // Any input starts the 5 s again, so a held stick keeps the hints up.
    if (anyControllerInput())
        state->hintsLastPressMs = nowMs;

    const float target = nowMs - state->hintsLastPressMs < kHintsHoldMs ? 1.0f : 0.0f;
    const float step = static_cast<float>(deltaMs / kHintsFadeMs);
    float alpha = state->hintsAlpha;
    if (alpha < target)
        alpha = std::min(1.0f, alpha + step);
    else if (alpha > target)
        alpha = std::max(0.0f, alpha - step);

    if (alpha != state->hintsAlpha) {
        state->hintsAlpha = alpha;
        state->hints->setAlpha(alpha);
        state->hints->invalidate();
    }
}

void LibraryActivity::pokeHints(const std::shared_ptr<LoadState>& state)
{
    if (state == nullptr || state->hints == nullptr)
        return;

    state->hintsLastPressMs = brls::getCPUTimeUsec() / 1000.0;
    state->hintsAlpha = 1.0f;
    state->hints->setAlpha(1.0f);
    state->hints->invalidate();
}

void LibraryActivity::focusFirstCover(const std::shared_ptr<LoadState>& state, int attempt)
{
    if (state == nullptr || state->cancelled)
        return;

    brls::View* target = state->homeMode ? static_cast<brls::View*>(state->homeGrid)
                                         : static_cast<brls::View*>(state->grid);
    const bool hasContent = state->homeMode
        ? (state->homeSource != nullptr && state->homeSource->shelfCount() > 0)
        : (state->library != nullptr);

    if (target != nullptr && hasContent) {
        brls::Application::giveFocus(target);
        MA_LOG("activity: focus on the %s, attempt %d", state->homeMode ? "shelves" : "grid",
            attempt + 1);
    }

    // The cells arrive with the first layout, so try again on the next frames.
    if (attempt >= 4)
        return;

    std::weak_ptr<LoadState> weak = state;
    brls::sync([weak, attempt]() {
        if (auto locked = weak.lock())
            LibraryActivity::focusFirstCover(locked, attempt + 1);
    });
}

void LibraryActivity::refreshHome(const std::shared_ptr<LoadState>& state)
{
    if (state->cancelled || state->homeSource == nullptr)
        return;

    if (!state->library) {
        state->homeSource->setShelves({});
        if (state->homeGrid != nullptr)
            state->homeGrid->reloadData();
        return;
    }

    const std::vector<Movie>& movies = state->library->movies;
    const WatchMaps maps = watchMapsFor(movies);
    const int64_t bucket = home::bucketFor(static_cast<int64_t>(std::time(nullptr)));

    // The same shelf and cover keep the focus through the reload, so coming back
    // from a detail screen lands where the viewer was.
    brls::View* focus = brls::Application::getCurrentFocus();
    const FocusSpot spot = (state->homeMode && state->homeGrid != nullptr
                               && insideFrame(focus, state->homeGrid))
        ? spotOf(focus)
        : FocusSpot {};

    // The shelves hold pointers into the library, which lives in the state, so
    // they stay right until the next library replaces it.
    state->homeSource->setStats(state->stats);
    state->homeSource->setBadges(maps.badges);
    state->homeSource->setShelves(home::build(movies, watchstate::sharedStore(), bucket));
    if (state->homeGrid != nullptr)
        state->homeGrid->reloadData();

    // With a shelf on the screen the loading text is no longer needed.
    if (state->homeStatus != nullptr && state->homeSource->shelfCount() > 0)
        state->homeStatus->setText("");

    if (state->homeMode) {
        if (spot.row >= 0)
            restoreSpot(state->homeGrid, spot);
        else if (!state->focusGiven && state->homeGrid != nullptr
            && state->homeSource->shelfCount() > 0) {
            state->focusGiven = true;
            LibraryActivity::focusFirstCover(state, 0);
        }
    }

    MA_LOG("home: %zu shelves from %zu movies, bucket %lld", state->homeSource->shelfCount(),
        movies.size(), static_cast<long long>(bucket));
}

void LibraryActivity::createHeader(brls::Box* root)
{
    auto* bar = new brls::Box(brls::Axis::ROW);
    bar->setAlignItems(brls::AlignItems::CENTER);
    bar->setPadding(14.0f, 20.0f, 10.0f, 20.0f);

    auto* title = new brls::Label();
    title->setText("Movie Archive");
    title->setFontSize(26.0f);
    bar->addView(title);

    auto* status = new brls::Label();
    status->setText("Loading...");
    status->setFontSize(16.0f);
    status->setTextColor(nvgRGBA(170, 170, 178, 255));
    status->setMarginLeft(16.0f);
    bar->addView(status);
    state_->status = status;
    state_->headerStatus = status;

    auto* spacer = new brls::Box(brls::Axis::ROW);
    spacer->setGrow(1.0f);
    bar->addView(spacer);

    brls::Label* genreLabel = nullptr;
    bar->addView(makeHintButton("switch_button_x", "Genre: All", &genreLabel,
        [this]() { openGenreDropdown(); }));
    state_->genreLabel = genreLabel;

    brls::Label* sortLabel = nullptr;
    bar->addView(makeHintButton("switch_button_y", "Sort: Latest", &sortLabel,
        [this]() { openSortDropdown(); }));
    state_->sortLabel = sortLabel;

    brls::Label* favoritesLabel = nullptr;
    bar->addView(makeHintButton("switch_button_l", "Favorites: Off", &favoritesLabel,
        [this]() { toggleFavorites(); }));
    state_->favoritesLabel = favoritesLabel;

    root->addView(bar);
}

void LibraryActivity::toggleFavorites()
{
    if (state_ == nullptr)
        return;

    // The filter works together with the genre and the sort order.
    state_->filter.favoritesOnly = !state_->filter.favoritesOnly;
    MA_LOG("grid: favorites filter %s", state_->filter.favoritesOnly ? "on" : "off");
    refreshGrid(state_);
}

void LibraryActivity::refreshGrid(const std::shared_ptr<LoadState>& state)
{
    if (state->cancelled || state->source == nullptr)
        return;

    MA_STEP("grid: refresh");

    // Back from a detail screen, the same cover keeps the focus: the reload
    // would otherwise drop it on the first one.
    brls::View* focus = brls::Application::getCurrentFocus();
    const FocusSpot spot = (!state->homeMode && state->grid != nullptr
                               && insideFrame(focus, state->grid))
        ? spotOf(focus)
        : FocusSpot {};

    // The watch state: seen films for the sort, both flags for the covers.
    const WatchMaps maps = state->library ? watchMapsFor(state->library->movies) : WatchMaps {};

    std::vector<const Movie*> filtered;
    if (state->library) {
        filtered = filterAndSort(state->library->movies, state->filter, &maps.watched,
            &maps.favorites);
    }

    state->source->setBadges(maps.badges);
    state->source->setMovies(filtered);
    if (state->grid)
        state->grid->reloadData();

    MA_LOG("grid: %zu movies shown (genre %s, sort %s, library %zu)", filtered.size(),
        state->filter.genre.c_str(), sortLabel(state->filter.sort),
        state->library ? state->library->movies.size() : 0U);

    // Home has no header, so the count belongs to All Movies only.
    if (state->status && !state->homeMode)
        state->status->setText(std::to_string(filtered.size()) + " movies");
    // The focus goes back to the cover it was on. Without one, the first covers
    // take it once, so the screen is usable without a press.
    if (!state->homeMode) {
        if (spot.row >= 0) {
            restoreSpot(state->grid, spot);
        } else if (!state->focusGiven && state->grid != nullptr
            && state->source->movieCount() > 0) {
            state->focusGiven = true;
            LibraryActivity::focusFirstCover(state, 0);
        }
    }

    if (state->genreLabel)
        state->genreLabel->setText("Genre: " + state->filter.genre);
    if (state->sortLabel)
        state->sortLabel->setText(std::string("Sort: ") + sortLabel(state->filter.sort));
    if (state->favoritesLabel)
        state->favoritesLabel->setText(state->filter.favoritesOnly ? "Favorites: On" : "Favorites: Off");
}

void LibraryActivity::openGenreDropdown()
{
    if (state_ == nullptr || state_->library == nullptr)
        return;

    std::vector<std::string> values{"All"};
    for (const auto& genre : collectGenres(state_->library->movies, 4))
        values.push_back(genre);

    int selected = 0;
    for (size_t i = 0; i < values.size(); i++) {
        if (values[i] == state_->filter.genre)
            selected = static_cast<int>(i);
    }

    const std::shared_ptr<LoadState> state = state_;
    auto* dropdown = new brls::Dropdown("Genre", values, [state, values](int index) {
        if (index < 0 || index >= static_cast<int>(values.size()))
            return;
        state->filter.genre = values[static_cast<size_t>(index)];
        LibraryActivity::refreshGrid(state);
    }, selected);

    // The list is normal speed; the slow repeat is only for the cover grid.
    // Coming back from the list, onResume() sets the grid speed again.
    brls::Application::setRepeatTiming(250, 100);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void LibraryActivity::openSortDropdown()
{
    if (state_ == nullptr)
        return;

    std::vector<std::string> values;
    for (const auto& option : sortOptions())
        values.push_back(sortLabel(option));

    int selected = 0;
    for (size_t i = 0; i < sortOptions().size(); i++) {
        if (sortOptions()[i] == state_->filter.sort)
            selected = static_cast<int>(i);
    }

    const std::shared_ptr<LoadState> state = state_;
    auto* dropdown = new brls::Dropdown("Sort by", values, [state](int index) {
        const auto& options = sortOptions();
        if (index < 0 || index >= static_cast<int>(options.size()))
            return;
        state->filter.sort = options[static_cast<size_t>(index)];
        LibraryActivity::refreshGrid(state);
    }, selected);

    // See openGenreDropdown: the grid speed is not for this list.
    brls::Application::setRepeatTiming(250, 100);
    brls::Application::pushActivity(new brls::Activity(dropdown));
}

void LibraryActivity::runWorker(const std::shared_ptr<LoadState>& state)
{
    // The relays and the curators come from the card. `config.json` holds the
    // defaults on the first start, and it can be edited over FTP; the Settings
    // screen for the same lists is milestone 2 of nostr.md.
    MA_STEP("worker: config");
    const config::Loaded loaded = config::load(config::defaultPath());
    if (loaded.fromFile) {
        MA_LOG("config: loaded %s", config::describe(loaded.config).c_str());
        notice::ok(notice::Kind::Config);
    } else if (!loaded.error.empty()) {
        // The file is there but cannot be used. It is not overwritten: a person
        // may be in the middle of an edit. The red box says so, because the log
        // is on the card and nobody reads it.
        MA_LOG("config: %s not used (%s), the defaults are used", config::defaultPath(),
            loaded.error.c_str());
        notice::fail(notice::Kind::Config, "config.json cannot be read. The defaults are used.");
    } else {
        // First start: put the defaults on the card, so they can be edited.
        std::string error;
        if (config::save(config::defaultPath(), loaded.config, &error)) {
            MA_LOG("config: no file, wrote the defaults to %s", config::defaultPath());
            notice::ok(notice::Kind::Config);
        } else {
            MA_LOG("config: no file, and the defaults did not save (%s)", error.c_str());
            notice::fail(notice::Kind::Config, "config.json did not save to the card.");
        }
    }

    // An empty list must not fall through to the defaults of the service: a
    // viewer who turns every relay off gets the card library, and the red box
    // says why.
    const std::vector<std::string> relays = config::relayUrls(loaded.config);
    if (relays.empty()) {
        MA_LOG("worker: no relay is on, the card library only");
        notice::fail(notice::Kind::Refresh, "No relay is on. The card library is shown.");
        return;
    }

    MA_STEP("worker: pubkeys");
    std::vector<std::string> pubkeys;
    for (const auto& npub : config::curatorNpubs(loaded.config)) {
        const auto hex = npubToHex(npub);
        if (hex.has_value())
            pubkeys.push_back(*hex);
        else
            MA_LOG("config: %s is not an npub, left out", npub.c_str());
    }
    MA_LOG("worker: %zu curator keys, %zu relays", pubkeys.size(), relays.size());
    if (pubkeys.empty()) {
        MA_LOG("worker: no curator is on, the card library only");
        notice::fail(notice::Kind::Refresh, "No curator is on. The card library is shown.");
        return;
    }

    nostr::FetchOptions options;
    options.relays = relays;
    options.relay.ioTimeoutMs = 500;
    options.relay.connectTimeoutMs = 4000;
    // One table for the run: a relay that does not answer is skipped for a while,
    // so the next pass and the Settings screen both see it.
    options.health = &relayhealth::shared();
    options.pageIdleTimeoutMs = 8000;
    options.isCancelled = [state]() { return state->cancelled.load(); };
    options.log = [state](const std::string& line) {
        MA_LOG("nostr: %s", line.c_str());
        if (state->cancelled)
            return;
        brls::sync([state, line]() {
            if (state->cancelled || state->status == nullptr)
                return;
            state->status->setText(line);
        });
    };

    nostr::NostrService service;

    // The profiles and the relay lists are kept on relays that hold metadata and
    // not notes, so those come first for kind 0 and kind 10002. They are never
    // asked for kind 1: a metadata relay has no film notes to give.
    const outbox::Merged metaPlan = outbox::merge(config::metadataUrls(loaded.config), relays, 0);
    MA_LOG("metadata: %zu relays for kinds 0 and 10002", metaPlan.relays.size());

    // Each curator's own write relays (kind 10002, NIP-65) join the list, so a
    // note that sits on the curator's home relay is found. The answer is kept for
    // a week, so a normal start opens no extra connection.
    MA_STEP("worker: outbox");
    const int64_t clock = static_cast<int64_t>(std::time(nullptr));
    constexpr int64_t kOutboxMaxAgeSeconds = 7 * 24 * 3600;

    std::map<std::string, std::vector<std::string>> curatorOutbox;  // pubkey -> relays
    bool outboxStale = false;
    for (const auto& pubkey : pubkeys) {
        const auto entry = std::find_if(loaded.config.outbox.begin(), loaded.config.outbox.end(),
            [&pubkey](const config::Outbox& lists) { return lists.pubkey == pubkey; });
        if (entry == loaded.config.outbox.end() || clock - entry->savedAt > kOutboxMaxAgeSeconds) {
            outboxStale = true;
            continue;
        }
        curatorOutbox[pubkey] = entry->relays;
    }

    if (outboxStale && !state->cancelled) {
        MA_LOG("outbox: asking for the relay lists of %zu curators", pubkeys.size());
        nostr::FetchOptions listOptions = options;
        listOptions.relays = metaPlan.relays;
        const auto events = service.fetchNotes(pubkeys, { 10002 }, 0, listOptions);

        // One list for each curator, the newest one when a relay sends two.
        std::map<std::string, NostrEvent> newest;
        for (const auto& event : events) {
            if (event.kind != 10002)
                continue;
            const auto known = newest.find(event.pubkey);
            if (known == newest.end() || event.created_at > known->second.created_at)
                newest[event.pubkey] = event;
        }

        config::Config updated = loaded.config;
        int found = 0;
        for (const auto& pubkey : pubkeys) {
            const auto event = newest.find(pubkey);
            if (event == newest.end())
                continue;
            const std::vector<std::string> lists = outbox::writeRelays(event->second.tags);
            if (lists.empty())
                continue;  // a list with no write relay is not cached, so it is asked again later

            config::Outbox entry;
            entry.pubkey = pubkey;
            entry.relays = lists;
            entry.savedAt = clock;
            const auto stored = std::find_if(updated.outbox.begin(), updated.outbox.end(),
                [&pubkey](const config::Outbox& lists) { return lists.pubkey == pubkey; });
            if (stored == updated.outbox.end())
                updated.outbox.push_back(entry);
            else
                *stored = entry;

            curatorOutbox[pubkey] = lists;
            found++;
        }

        MA_LOG("outbox: %d of %zu curators have a relay list", found, pubkeys.size());
        if (found > 0) {
            std::string error;
            if (config::save(config::defaultPath(), updated, &error))
                MA_LOG("outbox: the lists are kept in %s", config::defaultPath());
            else {
                MA_LOG("outbox: cannot write %s (%s)", config::defaultPath(), error.c_str());
                notice::fail(notice::Kind::Config, "The settings did not save to the card.");
            }
        }
    } else if (!outboxStale) {
        MA_LOG("outbox: %zu cached lists are young enough", curatorOutbox.size());
    }

    std::vector<std::string> curatorRelays;
    for (const auto& pubkey : pubkeys) {
        const auto lists = curatorOutbox.find(pubkey);
        if (lists == curatorOutbox.end() || lists->second.empty()) {
            MA_LOG("outbox: %s has no relay list", pubkey.c_str());
            continue;
        }
        curatorRelays.insert(curatorRelays.end(), lists->second.begin(), lists->second.end());
    }

    // A relay that keeps metadata and not notes gives no film note, like or zap, so
    // it stays out of the note and social lists. That holds for our list and for
    // one that a curator names in their own kind 10002: a request to it would only
    // cost a socket and wait for an answer that never comes.
    std::vector<std::string> noteRelays;
    for (const auto& url : relays) {
        if (outbox::metadataOnly(url)) {
            MA_LOG("relays: %s keeps metadata only, left out", url.c_str());
            continue;
        }
        noteRelays.push_back(url);
    }
    std::vector<std::string> curatorNoteRelays;
    for (const auto& url : curatorRelays) {
        if (outbox::metadataOnly(url))
            continue;
        curatorNoteRelays.push_back(url);
    }
    if (curatorNoteRelays.size() != curatorRelays.size())
        MA_LOG("relays: %zu from curators keep metadata only, left out",
            curatorRelays.size() - curatorNoteRelays.size());

    // Our relays first, then the curators', and twelve in all, so one start does
    // not walk twenty sockets.
    const outbox::Merged plan = outbox::merge(noteRelays, curatorNoteRelays, 12);
    MA_LOG("relays: %d ours, %d from curators, %d over the cap left out", plan.ours,
        plan.fromCurators, plan.overCap);
    MA_LOG("relays: %zu in the check, %d in a wait from an earlier try", plan.relays.size(),
        relayhealth::shared().skippedCount(relayhealth::nowMs()));
    options.relays = plan.relays;

    // Only ask for notes newer than the cache, unless the cache is old.
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    const bool fullRefresh = state->cached.newestNote == 0 || state->cached.savedAt == 0
        || now - state->cached.savedAt > kFullRefreshSeconds;
    const int64_t since = fullRefresh ? 0 : state->cached.newestNote;

    MA_LOG("library: %s, cache saved %s, asking since %lld",
        fullRefresh ? "full refresh" : "new notes only",
        librarycache::describeAge(state->cached.savedAt, now).c_str(), static_cast<long long>(since));

    // The profiles live on the metadata relays, so they are asked for there before
    // the notes. The library keeps them even when the note relays have none.
    std::map<std::string, nostr::Profile> profiles;
    if (!metaPlan.relays.empty() && !state->cancelled) {
        MA_STEP("worker: profiles");
        nostr::FetchOptions profileOptions = options;
        profileOptions.relays = metaPlan.relays;
        for (const auto& event : service.fetchNotes(pubkeys, { 0 }, 0, profileOptions)) {
            if (event.kind == 0)
                nostr::rememberProfile(profiles, event);
        }
        MA_LOG("profiles: %zu of %zu curators have one", profiles.size(), pubkeys.size());
    }

    MA_STEP("worker: library fetch");
    int relaysAnswered = 0;
    const nostr::Library fetched = service.fetchLibrary(pubkeys, since, options, &relaysAnswered,
        &profiles);
    MA_LOG("library: %zu notes from the network, %d relays answered, %zu profiles, %zu curators",
        fetched.movies.size(), relaysAnswered, fetched.profiles.size(), pubkeys.size());

    // A refresh that no relay answered is not the same as one that found no new
    // notes: the shelves then come from the card only, and the viewer must know.
    if (relaysAnswered == 0) {
        notice::fail(notice::Kind::Refresh, "The relays did not answer. The card library is shown.");
    } else {
        notice::ok(notice::Kind::Refresh);
        notice::ok(notice::Kind::Cover);  // the covers get a new try from here
    }
    if (state->cancelled)
        return;

    // Merge, so a start that brings four notes keeps the other 525.
    librarycache::Snapshot snapshot;
    snapshot.movies = fetched.movies;
    for (const auto& [pubkey, profile] : fetched.profiles)
        snapshot.profiles[pubkey] = profile.content;
    if (fullRefresh) {
        snapshot.newestNote = librarycache::newestCreatedAt(snapshot.movies);
    } else {
        librarycache::merge(state->cached, snapshot);
    }
    snapshot.savedAt = static_cast<int64_t>(std::time(nullptr));
    state->cached = snapshot;

    if (librarycache::save(librarycache::defaultPath(), snapshot))
        MA_LOG("cache: saved %zu movies, newest note %s, updated now", snapshot.movies.size(),
            librarycache::describeAge(snapshot.newestNote, snapshot.savedAt).c_str());
    else
        MA_LOG("cache: cannot write %s", librarycache::defaultPath());

    auto library = std::make_shared<nostr::Library>();
    library->movies = snapshot.movies;
    library->profiles = profilesForLibrary(snapshot.profiles);

    MA_STEP("worker: post library");
    brls::sync([state, library]() {
        if (state->cancelled)
            return;
        state->library = library;
        LibraryActivity::refreshGrid(state);
        LibraryActivity::refreshHome(state);
    });

    std::vector<std::string> ids;
    ids.reserve(library->movies.size());
    for (const auto& movie : library->movies)
        ids.push_back(movie.id);
    if (ids.empty())
        return;

    MA_LOG("social: asking for %zu ids", ids.size());
    MA_STEP("worker: social fetch");
    nostr::FetchOptions socialOptions = options;
    // A batch of 25 ids is a big answer from a busy relay, and 4 s of silence was
    // too short: it cut the answer before the events came. These are the numbers
    // of the other app (gruuv): 15 s for one request, plus a moment of linger.
    socialOptions.pageIdleTimeoutMs = 15000;
    socialOptions.requestTimeoutMs = 25000;
    socialOptions.lingerMs = 1000;
    const auto stats = service.fetchSocialStats(ids, socialOptions, 25);
    MA_LOG("social: %zu movies have interactions", stats.size());
    if (state->cancelled)
        return;

    // Keep the counts for the next start.
    for (auto& movie : snapshot.movies) {
        const auto entry = stats.find(movie.id);
        if (entry == stats.end())
            continue;
        movie.likes = entry->second.likes;
        movie.zapAmount = entry->second.zaps;
    }
    snapshot.savedAt = static_cast<int64_t>(std::time(nullptr));
    state->cached = snapshot;
    if (librarycache::save(librarycache::defaultPath(), snapshot))
        MA_LOG("cache: saved social counts for %zu movies", snapshot.movies.size());

    MA_STEP("worker: post stats");
    brls::sync([state, stats]() {
        if (state->cancelled)
            return;
        state->stats = stats;
        if (state->source)
            state->source->setStats(stats);
        LibraryActivity::refreshGrid(state);
        LibraryActivity::refreshHome(state);
    });

    MA_STEP("worker: done");
    MA_LOG("worker: finished");
}

void LibraryActivity::loadCachedLibrary()
{
    librarycache::Snapshot snapshot;
    if (!librarycache::load(librarycache::defaultPath(), snapshot)) {
        MA_LOG("cache: no usable library at %s", librarycache::defaultPath());
        return;
    }

    auto library = std::make_shared<nostr::Library>();
    library->movies = snapshot.movies;
    library->profiles = profilesForLibrary(snapshot.profiles);

    state_->library = library;
    state_->cached = snapshot;

    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    MA_LOG("cache: loaded %zu movies, saved %s, newest note %s", snapshot.movies.size(),
        librarycache::describeAge(snapshot.savedAt, now).c_str(),
        librarycache::describeAge(snapshot.newestNote, now).c_str());

    refreshGrid(state_);
    refreshHome(state_);
}

void LibraryActivity::startLoad()
{
    const std::shared_ptr<LoadState> state = state_;

    if (librarycache::offlineMode()) {
        MA_LOG("worker: %s exists, cache only", librarycache::offlineFlagPath());
        if (state->status != nullptr)
            state->status->setText("Offline: cached library");
        return;
    }

    MA_STEP("activity: start worker thread");
    MA_LOG("worker: starting");
    try {
        worker_ = std::thread([state]() {
            MA_STEP("worker: start");
            try {
                LibraryActivity::runWorker(state);
            } catch (const std::exception& error) {
                MA_LOG("worker: exception at step [%s]: %s", logCurrentStep(), error.what());
            } catch (...) {
                MA_LOG("worker: unknown exception at step [%s]", logCurrentStep());
            }
            state->finished = true;
        });
    } catch (const std::exception& error) {
        MA_LOG("worker: cannot start a thread: %s", error.what());
    }
}

}  // namespace moviearchive
