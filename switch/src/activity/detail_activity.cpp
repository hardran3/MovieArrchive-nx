#include "activity/detail_activity.hpp"

#include <atomic>
#include <cstdio>
#include <functional>
#include <mutex>

#include "activity/player_activity.hpp"
#include "core/library_model.hpp"
#include "core/log.hpp"
#include "core/watch_state.hpp"
#include "media/cover_cache.hpp"

namespace moviearchive {
namespace {

// Air around the screen content, and the strip that the buttons take at the
// bottom. The cover fills what is left, so it uses the full height.
constexpr float kPadTop = 30.0f;
constexpr float kPadBottom = 24.0f;
constexpr float kSidePad = 36.0f;
// The hint boxes (8 + 26 + 8) and the line of text under them.
constexpr float kButtonHeight = 70.0f;
constexpr float kButtonGap = 22.0f;

// A checked link is used by the player only while it is this young.
constexpr double kPreloadMaxAgeMs = 30000.0;

// Same look as the header buttons of the library: icon, text, a light box.
brls::Box* hintButton(const char* iconName, const std::string& text,
    std::function<void()> onClick, brls::Label** labelOut = nullptr)
{
    auto* box = new brls::Box(brls::Axis::ROW);
    box->setAlignItems(brls::AlignItems::CENTER);
    box->setPadding(8.0f, 16.0f, 8.0f, 12.0f);
    box->setCornerRadius(8.0f);
    box->setBackgroundColor(nvgRGBA(255, 255, 255, 26));
    box->setMarginRight(14.0f);

    auto* icon = new brls::Image();
    icon->setImageFromFile(std::string(BRLS_RESOURCES) + "hints/" + iconName + ".png");
    icon->setWidth(26.0f);
    icon->setHeight(26.0f);
    icon->setScalingType(brls::ImageScalingType::FIT);
    icon->setMarginRight(8.0f);
    box->addView(icon);

    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(17.0f);
    box->addView(label);
    if (labelOut != nullptr)
        *labelOut = label;

    box->addGestureRecognizer(new brls::TapGestureRecognizer(box, std::move(onClick)));
    return box;
}

brls::Label* fact(const std::string& text, float fontSize, NVGcolor color, float marginTop)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(fontSize);
    label->setTextColor(color);
    label->setMarginTop(marginTop);
    label->setWidthPercentage(100.0f);
    return label;
}

// "12:34", or "1:02:03" for a long film.
std::string formatTime(double seconds)
{
    if (seconds < 0.0)
        seconds = 0.0;
    const int total = static_cast<int>(seconds);
    char text[16];
    if (total >= 3600)
        std::snprintf(text, sizeof(text), "%d:%02d:%02d", total / 3600, (total / 60) % 60,
            total % 60);
    else
        std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

std::string joinGenres(const std::vector<std::string>& genres)
{
    std::string out;
    for (size_t i = 0; i < genres.size() && i < 4; i++) {
        if (!out.empty())
            out += ", ";
        out += genres[i];
    }
    return out;
}

// "rr4---sn-abc.googlevideo.com" for a direct link, so the screen says where
// the film comes from.
std::string hostOf(const std::string& url)
{
    const size_t from = url.find("://");
    const size_t start = from == std::string::npos ? 0 : from + 3;
    const size_t slash = url.find('/', start);
    if (slash == std::string::npos)
        return url.substr(start);
    return url.substr(start, slash - start);
}

}  // namespace

struct DetailActivity::PosterToken {
    std::atomic<bool> alive { true };
    brls::Image* image = nullptr;
};

// The check runs on its own thread and hands its answer back through this, so
// a closed screen never touches a dead label.
struct DetailActivity::CheckToken {
    std::atomic<bool> alive { true };
    std::atomic<bool> cancelled { false };
    DetailActivity* owner = nullptr;
    std::mutex mutex;
    linkcheck::Result result;
};

DetailActivity::DetailActivity(Movie movie)
    : movie_(std::move(movie))
{
}

DetailActivity::~DetailActivity()
{
    alive_->store(false);
    if (posterToken_)
        posterToken_->alive = false;

    // Stop the check, and wait for it: its curl transfer ends at the next byte.
    if (checkToken_)
        checkToken_->alive = false;
    if (checker_.joinable())
        checker_.join();
}

brls::View* DetailActivity::createContentView()
{
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    root->setPadding(kPadTop, kSidePad, kPadBottom, kSidePad);
    root->setBackgroundColor(nvgRGBA(16, 16, 20, 255));

    auto* row = new brls::Box(brls::Axis::ROW);
    row->setGrow(1.0f);

    // The cover fills the height that is left, in the same 2:3 shape as the
    // grid, so its width follows from that height.
    const float coverHeight = brls::Application::contentHeight
        - (kPadTop + kPadBottom + kButtonHeight + kButtonGap);
    const float coverWidth = coverHeight * 2.0f / 3.0f;

    auto* coverBox = new brls::Box(brls::Axis::COLUMN);
    coverBox->setWidth(coverWidth);
    coverBox->setHeight(coverHeight);
    coverBox->setCornerRadius(8.0f);
    coverBox->setBackgroundColor(nvgRGBA(24, 24, 28, 255));

    cover_ = new brls::Image();
    cover_->setScalingType(brls::ImageScalingType::FILL);
    cover_->setGrow(1.0f);
    coverBox->addView(cover_);
    row->addView(coverBox);

    // Title and facts, to the right of the cover.
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setGrow(1.0f);
    column->setMarginLeft(30.0f);

    auto* title = new brls::Label();
    title->setText(movie_.title.empty() ? "Untitled" : movie_.title);
    title->setFontSize(32.0f);
    title->setWidthPercentage(100.0f);
    column->addView(title);

    std::string meta = movie_.year.empty() ? "Year unknown" : movie_.year;
    const std::string genres = joinGenres(movie_.genres);
    if (!genres.empty())
        meta += "   " + genres;
    column->addView(fact(meta, 17.0f, nvgRGBA(190, 190, 198, 255), 12.0f));

    if (movie_.curator && !movie_.curator->name.empty())
        column->addView(fact("Curated by " + movie_.curator->name, 15.0f,
            nvgRGBA(170, 170, 178, 255), 8.0f));

    std::string stats = std::to_string(movie_.likes) + " likes   " + formatSats(movie_.zapAmount);
    if (movie_.isYouTube)
        stats += "   YouTube";
    else if (!movie_.videoUrl.empty())
        stats += "   " + hostOf(movie_.videoUrl);
    column->addView(fact(stats, 15.0f, nvgRGBA(150, 150, 158, 255), 8.0f));

    row->addView(column);
    root->addView(row);

    // Where this film stops, when the viewer left it in the middle.
    key_ = watchstate::keyFor(movie_);
    resume_ = watchstate::resumePosition(watchstate::sharedStore(), key_);
    const watchstate::Entry* saved = key_.empty()
        ? nullptr
        : watchstate::find(watchstate::sharedStore(), key_);
    favorite_ = saved != nullptr && saved->favorite;

    // The buttons.
    auto* buttons = new brls::Box(brls::Axis::ROW);
    buttons->setMarginTop(kButtonGap);
    buttons->setAlignItems(brls::AlignItems::CENTER);
    const std::string playText = resume_ > 0.0 ? "Continue at " + formatTime(resume_) : "Play";
    buttons->addView(hintButton("switch_button_a", playText, [this]() { play(); }));
    if (resume_ > 0.0)
        buttons->addView(hintButton("switch_button_x", "Start over", [this]() { play(true); }));
    buttons->addView(hintButton("switch_button_y", favoriteText(), [this]() { toggleFavorite(); },
        &favoriteLabel_));
    buttons->addView(hintButton("switch_button_b", "Back",
        []() { brls::Application::popActivity(); }));
    root->addView(buttons);

    // What the check found: the place where a bad link says why.
    statusLabel_ = new brls::Label();
    statusLabel_->setText("Checking the link");
    statusLabel_->setFontSize(15.0f);
    statusLabel_->setTextColor(nvgRGBA(170, 170, 178, 255));
    statusLabel_->setMarginTop(8.0f);
    root->addView(statusLabel_);

    loadCover(movie_.coverImage);

    root->setFocusable(true);
    root->setHideHighlight(true);

    root->registerAction("Play", brls::BUTTON_A, [this](brls::View*) {
        play();
        return true;
    });
    if (resume_ > 0.0) {
        root->registerAction("Start over", brls::BUTTON_X, [this](brls::View*) {
            play(true);
            return true;
        });
    }
    root->registerAction("Favorite", brls::BUTTON_Y, [this](brls::View*) {
        toggleFavorite();
        return true;
    });
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });

    rootView_ = root;
    startCheck();
    MA_LOG("detail: open '%s' (%zu genres)", movie_.title.c_str(), movie_.genres.size());
    return root;
}

void DetailActivity::onContentAvailable()
{
    if (rootView_ != nullptr)
        brls::Application::giveFocus(rootView_);
}

std::string DetailActivity::favoriteText() const
{
    return favorite_ ? "Remove from favorites" : "Add to favorites";
}

void DetailActivity::toggleFavorite()
{
    if (key_.empty())
        return;

    // The record also holds the place, so it is made when it is missing.
    watchstate::Entry& entry = watchstate::findOrAdd(
        watchstate::sharedStore(), key_, watchstate::nowSeconds());
    entry.favorite = !entry.favorite;
    favorite_ = entry.favorite;
    if (!watchstate::flush())
        MA_LOG("watch: the state file did not save (%s)", watchstate::lastSaveError().c_str());

    if (favoriteLabel_ != nullptr)
        favoriteLabel_->setText(favoriteText());
    MA_LOG("detail: '%s' %s the favorites", movie_.title.c_str(),
        favorite_ ? "goes into" : "comes out of");
}

void DetailActivity::play(bool fromStart)
{
    if (movie_.isYouTube && movie_.youtubeId.empty()) {
        showMessage("This note links a YouTube page, but the video id is missing.");
        return;
    }
    if (movie_.videoUrl.empty() && movie_.youtubeId.empty()) {
        showMessage("This note has no video link.");
        return;
    }

    // A checked link saves the resolve, but only while it is fresh: the video
    // servers give a link a short life.
    std::shared_ptr<const linkcheck::Preload> preload;
    if (ready_ != nullptr && linkcheck::nowMs() - ready_->takenAtMs < kPreloadMaxAgeMs)
        preload = ready_;

    if (leaving_) {
        MA_LOG("detail: play pressed twice, the player is already on its way");
        return;
    }
    leaving_ = true;

    // Start over forgets the saved place, so a later close stores the new one.
    double startSeconds = resume_;
    if (fromStart) {
        startSeconds = 0.0;
        if (!key_.empty()) {
            watchstate::Entry& entry = watchstate::findOrAdd(
                watchstate::sharedStore(), key_, watchstate::nowSeconds());
            entry.position = 0.0;
            entry.watched = false;
            if (!watchstate::flush())
                MA_LOG("watch: the state file did not save (%s)", watchstate::lastSaveError().c_str());
            MA_LOG("watch: start over for '%s', the saved place is cleared", movie_.title.c_str());
        }
    }

    MA_LOG("detail: play '%s' (%s, from %.0f s)", movie_.title.c_str(),
        preload != nullptr ? "with the checked link" : "no fresh link, the player checks again",
        startSeconds);

    // Hand over: this screen leaves the stack and the player takes its place,
    // so B in the player lands on the grid and not here. It runs one frame
    // later, so the button press that called this finishes first.
    auto* player = new PlayerActivity(movie_, preload, startSeconds);
    const std::shared_ptr<std::atomic<bool>> alive = alive_;
    brls::sync([alive, player]() {
        if (!alive->load()) {
            delete player;
            return;
        }
        const bool handedOver = brls::Application::popActivity(brls::TransitionAnimation::NONE,
            [player]() { brls::Application::pushActivity(player); });
        if (!handedOver)
            brls::Application::pushActivity(player);
    });
}

void DetailActivity::startCheck()
{
    checkToken_ = std::make_shared<CheckToken>();
    checkToken_->owner = this;

    const std::shared_ptr<CheckToken> token = checkToken_;
    const Movie movie = movie_;
    checker_ = std::thread([token, movie]() {
        linkcheck::Result result = linkcheck::check(movie, &token->cancelled);
        if (token->cancelled.load() || !token->alive.load())
            return;
        {
            std::lock_guard<std::mutex> lock(token->mutex);
            token->result = result;
        }
        brls::sync([token]() {
            if (!token->alive.load() || token->owner == nullptr)
                return;
            token->owner->showCheckResult();
        });
    });
}

void DetailActivity::showCheckResult()
{
    linkcheck::Result result;
    {
        std::lock_guard<std::mutex> lock(checkToken_->mutex);
        result = checkToken_->result;
    }

    if (result.ok)
        ready_ = std::make_shared<const linkcheck::Preload>(result.preload);

    setStatus(result.status, !result.ok);
    if (!result.ok)
        MA_LOG("detail: link check failed: %s", result.status.c_str());
}

void DetailActivity::setStatus(const std::string& text, bool bad)
{
    if (statusLabel_ == nullptr)
        return;
    statusLabel_->setText(text.empty() ? "Checking the link" : text);
    statusLabel_->setTextColor(bad ? nvgRGBA(232, 150, 150, 255) : nvgRGBA(170, 170, 178, 255));
}

void DetailActivity::showMessage(const std::string& text)
{
    auto* dialog = new brls::Dialog(text);
    dialog->addButton("OK", [] {});
    dialog->open();
}

void DetailActivity::loadCover(const std::string& url)
{
    if (url.empty() || cover_ == nullptr)
        return;

    const std::string cached = CoverCache::instance().cachedPath(url);
    if (!cached.empty()) {
        cover_->setImageFromFile(cached);
        return;
    }

    posterToken_ = std::make_shared<PosterToken>();
    posterToken_->image = cover_;
    CoverCache::instance().request(url, [token = posterToken_](const std::string& path) {
        if (path.empty())
            return;
        brls::sync([token, path]() {
            if (!token->alive || token->image == nullptr)
                return;
            token->image->setImageFromFile(path);
        });
    });
}

}  // namespace moviearchive
