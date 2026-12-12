#include "ui/movie_grid.hpp"

#include <memory>

#include "activity/detail_activity.hpp"
#include "core/log.hpp"
#include "media/cover_cache.hpp"
#include "media/cover_texture.hpp"

namespace moviearchive {
namespace {

SocialCount statsFor(const std::map<std::string, SocialCount>& stats, const std::string& id)
{
    const auto it = stats.find(id);
    return it == stats.end() ? SocialCount{} : it->second;
}

WatchBadge badgeFor(const std::map<std::string, WatchBadge>& badges, const std::string& id)
{
    const auto it = badges.find(id);
    return it == badges.end() ? WatchBadge{} : it->second;
}

// A small box in a corner of the cover, with one short word in it.
brls::Box* cornerBadge(const char* text, NVGcolor color, float fontSize, float pad, float inset)
{
    auto* box = new brls::Box(brls::Axis::ROW);
    box->setBackgroundColor(color);
    box->setCornerRadius(4.0f);
    box->setPadding(pad, pad * 2.0f, pad, pad * 2.0f);
    box->setPositionType(brls::PositionType::ABSOLUTE);
    box->setPositionTop(inset);
    box->setPositionRight(inset);
    box->setVisibility(brls::Visibility::GONE);

    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(fontSize);
    label->setTextColor(nvgRGB(255, 255, 255));
    box->addView(label);
    return box;
}

}  // namespace

MovieTile::MovieTile(bool compact)
    : brls::Box(brls::Axis::COLUMN)
{
    compact_ = compact;
    setFocusable(true);
    setWidthPercentage(compact ? 100.0f / static_cast<float>(kHomeColumns)
                               : 100.0f / static_cast<float>(kColumns));
    // 10 tiles of a tenth of the row, so the padding leaves the cover 116 wide
    // with 4 points of air on each side.
    const float upDown = compact ? 4.0f : 7.0f;
    const float side = compact ? 4.0f : 7.0f;
    setPadding(upDown, side, upDown, side);

    const float coverWidth = compact ? kHomeCoverWidth : kCoverWidth;
    const float coverHeight = compact ? kHomeCoverHeight : kCoverHeight;
    const float badgeFont = compact ? 10.0f : 12.0f;
    const float badgePad = compact ? 2.0f : 3.0f;
    const float badgeInset = compact ? 4.0f : 6.0f;

    // A fixed 2:3 box, so every poster keeps the same shape. FILL keeps the
    // aspect and crops what does not fit, instead of smearing the edges.
    auto* cover = new brls::Box(brls::Axis::COLUMN);
    cover->setWidth(coverWidth);
    cover->setHeight(coverHeight);
    cover->setBackgroundColor(nvgRGBA(24, 24, 28, 255));
    cover->setCornerRadius(6.0f);
    cover->setGrow(0.0f);

    image_ = new brls::Image();
    image_->setScalingType(brls::ImageScalingType::FILL);
    // The cover pictures are owned by media/cover_texture, not by this view.
    image_->setFreeTexture(false);
    image_->setGrow(1.0f);
    cover->addView(image_);

    badge_ = new brls::Box(brls::Axis::ROW);
    badge_->setBackgroundColor(nvgRGBA(176, 46, 46, 240));
    badge_->setCornerRadius(4.0f);
    badge_->setPadding(badgePad, badgePad * 2.0f, badgePad, badgePad * 2.0f);
    badge_->setPositionType(brls::PositionType::ABSOLUTE);
    badge_->setPositionTop(badgeInset);
    badge_->setPositionLeft(badgeInset);
    badge_->setVisibility(brls::Visibility::GONE);

    auto* badgeText = new brls::Label();
    badgeText->setText("YouTube");
    badgeText->setFontSize(badgeFont);
    badgeText->setTextColor(nvgRGB(255, 255, 255));
    badge_->addView(badgeText);
    cover->addView(badge_);

    // Seen and in progress, on the other corner: green for a finished film,
    // amber for one that was left in the middle.
    seenBadge_ = cornerBadge("Seen", nvgRGBA(46, 140, 88, 240), badgeFont, badgePad, badgeInset);
    cover->addView(seenBadge_);
    watchingBadge_ = cornerBadge("Watching", nvgRGBA(196, 132, 40, 240), badgeFont, badgePad,
        badgeInset);
    cover->addView(watchingBadge_);

    // A gold star for a favorite. It sits in the lower corner, so it covers
    // neither of the badges above it.
    star_ = new brls::Label();
    star_->setText("★");
    star_->setFontSize(compact ? 16.0f : 22.0f);
    star_->setTextColor(nvgRGB(255, 206, 64));
    star_->setPositionType(brls::PositionType::ABSOLUTE);
    star_->setPositionLeft(compact ? 6.0f : 8.0f);
    star_->setPositionBottom(compact ? 3.0f : 4.0f);
    star_->setVisibility(brls::Visibility::GONE);
    cover->addView(star_);

    addView(cover);

    title_ = new brls::Label();
    title_->setFontSize(compact ? 13.0f : 14.0f);
    title_->setSingleLine(true);
    title_->setMarginTop(compact ? 4.0f : 6.0f);
    title_->setLineHeight(compact ? 16.0f : 17.0f);
    addView(title_);

    // On a home shelf only the title shows: one line, and three shelves fit.
    meta_ = new brls::Label();
    meta_->setFontSize(12.0f);
    meta_->setTextColor(nvgRGBA(180, 180, 186, 255));

    stats_ = new brls::Label();
    stats_->setFontSize(11.0f);
    stats_->setTextColor(nvgRGBA(150, 150, 158, 255));
    if (!compact) {
        addView(meta_);
        addView(stats_);
    }

    // A opens the detail screen, not the player: that is where the buttons and
    // the check of the link live. Play is one more press from there.
    registerClickAction([this](brls::View*) {
        MA_LOG("tile: detail '%s'", movie_.title.c_str());
        brls::Application::pushActivity(new DetailActivity(movie_));
        return true;
    });
}

MovieTile::~MovieTile()
{
    if (token_)
        token_->alive = false;
}

void MovieTile::setMovie(const Movie& movie, const SocialCount& stats, const WatchBadge& badge)
{
    if (token_)
        token_->alive = false;

    token_ = std::make_shared<Token>();
    token_->owner = this;

    movie_ = movie;
    // Laying out text costs a few ms, so a label that keeps its text is left
    // alone. Seven covers of text were part of the row fill cost.
    auto setText = [](brls::Label* label, std::string& shown, std::string text) {
        if (shown == text)
            return;
        shown = std::move(text);
        label->setText(shown);
    };
    setText(title_, shownTitle_, movie.title.empty() ? "Untitled" : movie.title);
    setText(meta_, shownMeta_, movie.year.empty() ? "Unknown" : movie.year);
    setText(stats_, shownStats_,
        std::to_string(stats.likes) + " likes   " + formatSats(stats.zaps));
    badge_->setVisibility(movie.isYouTube ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    if (seenBadge_ != nullptr)
        seenBadge_->setVisibility(badge.watched ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    if (watchingBadge_ != nullptr)
        watchingBadge_->setVisibility(
            badge.inProgress && !badge.watched ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    if (star_ != nullptr)
        star_->setVisibility(badge.favorite ? brls::Visibility::VISIBLE : brls::Visibility::GONE);

    MA_STEP("tile: cover");
    coverPath_.clear();
    coverTexture_ = 0;
    image_->clear();
    loadCover(movie.coverImage, token_);
}

void MovieTile::prepareForReuse()
{
    if (token_)
        token_->alive = false;
    coverPath_.clear();
    coverTexture_ = 0;
    image_->clear();
}

void MovieTile::draw(NVGcontext* vg, float x, float y, float width, float height,
    brls::Style style, brls::FrameContext* ctx)
{
    // The covers are decoded in the background. Take what is ready now, so a
    // new cover shows up as soon as it is done.
    covertexture::pump();
    applyCoverTexture();
    brls::Box::draw(vg, x, y, width, height, style, ctx);
}

void MovieTile::setCoverPath(const std::string& path)
{
    coverPath_ = path;
    coverTexture_ = 0;
    applyCoverTexture();
}

void MovieTile::applyCoverTexture()
{
    if (coverPath_.empty())
        return;

    const int tex = covertexture::get(coverPath_);
    if (tex == coverTexture_)
        return;

    coverTexture_ = tex;
    if (tex > 0) {
        image_->innerSetImage(tex);
    } else if (image_->getTexture() != 0) {
        image_->clear();
    }
}

void MovieTile::loadCover(const std::string& url, const std::shared_ptr<Token>& token)
{
    if (url.empty())
        return;

    const std::string cached = CoverCache::instance().cachedPath(url);
    if (!cached.empty()) {
        setCoverPath(cached);
        return;
    }

    CoverCache::instance().request(url, [token](const std::string& path) {
        if (path.empty())
            return;
        brls::sync([token, path]() {
            if (!token->alive || token->owner == nullptr)
                return;
            token->owner->setCoverPath(path);
        });
    });
}

int TileRowCell::columnOf(brls::View* view) const
{
    for (size_t i = 0; i < tiles_.size(); i++) {
        brls::View* tile = tiles_[i];
        for (brls::View* v = view; v != nullptr; v = v->getParent()) {
            if (v == tile)
                return static_cast<int>(i);
        }
    }
    return -1;
}

bool TileRowCell::focusColumn(int column)
{
    if (column < 0 || column >= static_cast<int>(tiles_.size()))
        return false;

    MovieTile* tile = tiles_[static_cast<size_t>(column)];
    if (tile->getVisibility() != brls::Visibility::VISIBLE)
        return false;

    brls::Application::giveFocus(tile);
    return true;
}

MovieRow::MovieRow()
{
    setAxis(brls::Axis::ROW);
    setHeight(kRowHeight);
    setPadding(0.0f, 10.0f, 0.0f, 10.0f);

    tiles_.reserve(kColumns);
    for (int i = 0; i < kColumns; i++) {
        auto* tile = new MovieTile();
        keepTile(tile);
        addView(tile);
    }
}

void MovieRow::setMovies(const std::vector<Movie>& movies, size_t start,
    const std::map<std::string, SocialCount>& stats,
    const std::map<std::string, WatchBadge>& badges)
{
    MA_STEP("row: fill tiles");
    for (int i = 0; i < kColumns; i++) {
        MovieTile* tile = tiles_[static_cast<size_t>(i)];
        const size_t index = start + static_cast<size_t>(i);
        if (index < movies.size()) {
            tile->setVisibility(brls::Visibility::VISIBLE);
            tile->setMovie(movies[index], statsFor(stats, movies[index].id),
                badgeFor(badges, movies[index].id));
        } else {
            tile->prepareForReuse();
            tile->setVisibility(brls::Visibility::GONE);
        }
    }

}

void MovieRow::prepareForReuse()
{
    for (auto* tile : tiles_)
        tile->prepareForReuse();
}

brls::View* MovieRow::getNextFocus(brls::FocusDirection direction, brls::View* currentView)
{
    if (direction == brls::FocusDirection::LEFT || direction == brls::FocusDirection::RIGHT) {
        int index = -1;
        for (size_t i = 0; i < tiles_.size(); i++) {
            if (tiles_[i] == currentView) {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0)
            return nullptr;

        const int step = direction == brls::FocusDirection::LEFT ? -1 : 1;
        for (int next = index + step; next >= 0 && next < static_cast<int>(tiles_.size()); next += step) {
            if (tiles_[static_cast<size_t>(next)]->getVisibility() == brls::Visibility::VISIBLE)
                return tiles_[static_cast<size_t>(next)];
        }
        return nullptr;
    }
    return brls::Box::getNextFocus(direction, currentView);
}

void MovieGridDataSource::setMovies(const std::vector<const Movie*>& movies)
{
    movies_.clear();
    movies_.reserve(movies.size());
    for (const auto* movie : movies) {
        if (movie != nullptr)
            movies_.push_back(*movie);
    }
}

void MovieGridDataSource::setStats(const std::map<std::string, SocialCount>& stats)
{
    stats_ = stats;
}

void MovieGridDataSource::setBadges(const std::map<std::string, WatchBadge>& badges)
{
    badges_ = badges;
}

int MovieGridDataSource::numberOfRows(brls::RecyclerFrame* recycler, int section)
{
    (void)recycler;
    (void)section;
    if (movies_.empty())
        return 0;
    return static_cast<int>((movies_.size() + kColumns - 1) / kColumns);
}

brls::RecyclerCell* MovieGridDataSource::cellForRow(brls::RecyclerFrame* recycler, brls::IndexPath index)
{
    auto* row = dynamic_cast<MovieRow*>(recycler->dequeueReusableCell("MovieRow"));
    if (row == nullptr) {
        MA_LOG("grid: dequeue returned no MovieRow (row %d), creating a new one", index.row);
        row = new MovieRow();
        row->reuseIdentifier = "MovieRow";
    }
    row->setMovies(movies_, static_cast<size_t>(index.row) * kColumns, stats_, badges_);

    // Read ahead: the rows just before and after this one, so a scroll finds
    // its covers almost ready. They wait behind the covers that are on screen.
    prefetchRow(index.row + 1);
    prefetchRow(index.row - 1);
    return row;
}

void MovieGridDataSource::prefetchRow(int row)
{
    if (row < 0)
        return;

    const size_t start = static_cast<size_t>(row) * static_cast<size_t>(kColumns);
    for (size_t i = start; i < start + static_cast<size_t>(kColumns) && i < movies_.size(); i++) {
        const std::string cached = CoverCache::instance().cachedPath(movies_[i].coverImage);
        if (!cached.empty())
            covertexture::prefetch(cached);
    }
}

float MovieGridDataSource::heightForRow(brls::RecyclerFrame* recycler, brls::IndexPath index)
{
    (void)recycler;
    (void)index;
    return kRowHeight;
}

}  // namespace moviearchive
