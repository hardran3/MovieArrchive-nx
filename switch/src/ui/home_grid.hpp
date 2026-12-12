#pragma once

#include <map>
#include <vector>

#include <borealis.hpp>

#include "core/home_sections.hpp"
#include "core/movie.hpp"
#include "core/social_stats.hpp"
#include "ui/movie_grid.hpp"

namespace moviearchive {

// One home shelf: a title and a row of up to 10 compact covers. It is a cell of
// the RecyclerFrame, like a grid row.
class HomeShelfCell : public brls::RecyclerCell {
public:
    HomeShelfCell();

    // The shelf holds pointers into the library, which must live as long as the
    // covers show.
    void setShelf(const home::Shelf& shelf, const std::map<std::string, SocialCount>& stats,
        const std::map<std::string, WatchBadge>& badges);
    void prepareForReuse() override;
    // Left and right stay inside the shelf; up and down go to the next shelf.
    brls::View* getNextFocus(brls::FocusDirection direction, brls::View* currentView) override;

private:
    brls::Label* title_ = nullptr;
    brls::Box* row_ = nullptr;
    std::vector<MovieTile*> tiles_;
};

// The shelved home screen, on the same RecyclerFrame as the grid.
class HomeDataSource : public brls::RecyclerDataSource {
public:
    void setShelves(const std::vector<home::Shelf>& shelves);
    void setStats(const std::map<std::string, SocialCount>& stats);
    void setBadges(const std::map<std::string, WatchBadge>& badges);
    size_t shelfCount() const { return shelves_.size(); }

    int numberOfRows(brls::RecyclerFrame* recycler, int section) override;
    brls::RecyclerCell* cellForRow(brls::RecyclerFrame* recycler, brls::IndexPath index) override;
    float heightForRow(brls::RecyclerFrame* recycler, brls::IndexPath index) override;

private:
    // Prepares the covers of one shelf before the scroll gets there.
    void prefetchShelf(int shelf);

    std::vector<home::Shelf> shelves_;
    std::map<std::string, SocialCount> stats_;
    std::map<std::string, WatchBadge> badges_;  // by note id
};

}  // namespace moviearchive
