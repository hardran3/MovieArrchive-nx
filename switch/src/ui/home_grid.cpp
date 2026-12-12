#include "ui/home_grid.hpp"

#include <string>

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

}  // namespace

HomeShelfCell::HomeShelfCell()
{
    setAxis(brls::Axis::COLUMN);
    setHeight(kHomeRowHeight);

    // The title of the shelf: 28 points, so 10 covers and a title line fit
    // three times on the screen.
    title_ = new brls::Label();
    title_->setFontSize(18.0f);
    title_->setHeight(kHomeShelfTitleHeight);
    title_->setMarginLeft(4.0f);
    addView(title_);

    row_ = new brls::Box(brls::Axis::ROW);
    row_->setGrow(1.0f);
    addView(row_);

    tiles_.reserve(static_cast<size_t>(kHomeColumns));
    for (int i = 0; i < kHomeColumns; i++) {
        auto* tile = new MovieTile(true);
        tiles_.push_back(tile);
        row_->addView(tile);
    }
}

void HomeShelfCell::setShelf(const home::Shelf& shelf,
    const std::map<std::string, SocialCount>& stats,
    const std::map<std::string, WatchBadge>& badges)
{
    MA_STEP("home: fill shelf");
    title_->setText(shelf.title);

    for (int i = 0; i < kHomeColumns; i++) {
        MovieTile* tile = tiles_[static_cast<size_t>(i)];
        const size_t index = static_cast<size_t>(i);
        if (index < shelf.movies.size()) {
            const Movie& movie = *shelf.movies[index];
            tile->setVisibility(brls::Visibility::VISIBLE);
            tile->setMovie(movie, statsFor(stats, movie.id), badgeFor(badges, movie.id));
        } else {
            tile->prepareForReuse();
            tile->setVisibility(brls::Visibility::GONE);
        }
    }
}

void HomeShelfCell::prepareForReuse()
{
    for (auto* tile : tiles_)
        tile->prepareForReuse();
}

brls::View* HomeShelfCell::getNextFocus(brls::FocusDirection direction, brls::View* currentView)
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
        for (int next = index + step; next >= 0 && next < static_cast<int>(tiles_.size());
             next += step) {
            if (tiles_[static_cast<size_t>(next)]->getVisibility() == brls::Visibility::VISIBLE)
                return tiles_[static_cast<size_t>(next)];
        }
        // The end of the shelf: the focus stays on it, so a press never jumps
        // to the shelf below.
        return nullptr;
    }
    return brls::Box::getNextFocus(direction, currentView);
}

void HomeDataSource::setShelves(const std::vector<home::Shelf>& shelves)
{
    shelves_ = shelves;
    MA_LOG("home: %zu shelves", shelves_.size());
    for (const auto& shelf : shelves_) {
        MA_LOG("home: shelf '%s' with %zu covers", shelf.title.c_str(), shelf.movies.size());
    }
}

void HomeDataSource::setStats(const std::map<std::string, SocialCount>& stats) { stats_ = stats; }

void HomeDataSource::setBadges(const std::map<std::string, WatchBadge>& badges)
{
    badges_ = badges;
}

int HomeDataSource::numberOfRows(brls::RecyclerFrame* recycler, int section)
{
    (void)recycler;
    (void)section;
    return static_cast<int>(shelves_.size());
}

brls::RecyclerCell* HomeDataSource::cellForRow(brls::RecyclerFrame* recycler, brls::IndexPath index)
{
    auto* cell = dynamic_cast<HomeShelfCell*>(recycler->dequeueReusableCell("HomeShelf"));
    if (cell == nullptr) {
        MA_LOG("home: dequeue returned no HomeShelfCell (shelf %d), creating a new one", index.row);
        cell = new HomeShelfCell();
        cell->reuseIdentifier = "HomeShelf";
    }

    if (index.row >= 0 && index.row < static_cast<int>(shelves_.size()))
        cell->setShelf(shelves_[static_cast<size_t>(index.row)], stats_, badges_);

    // Read ahead: the shelves just before and after this one, so a scroll finds
    // its covers almost ready.
    prefetchShelf(index.row + 1);
    prefetchShelf(index.row - 1);
    return cell;
}

void HomeDataSource::prefetchShelf(int shelf)
{
    if (shelf < 0 || shelf >= static_cast<int>(shelves_.size()))
        return;

    for (const auto* movie : shelves_[static_cast<size_t>(shelf)].movies) {
        const std::string cached = CoverCache::instance().cachedPath(movie->coverImage);
        if (!cached.empty())
            covertexture::prefetch(cached);
    }
}

float HomeDataSource::heightForRow(brls::RecyclerFrame* recycler, brls::IndexPath index)
{
    (void)recycler;
    (void)index;
    return kHomeRowHeight;
}

}  // namespace moviearchive
