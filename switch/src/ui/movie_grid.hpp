#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <borealis.hpp>

#include "core/library_model.hpp"
#include "core/movie.hpp"
#include "core/social_stats.hpp"

namespace moviearchive {

// Covers are drawn in their own 2:3 shape (163x245), so a row is 313 points
// high and two full rows fit under the header of a 720 point screen.
constexpr int kColumns = 7;
constexpr float kCoverWidth = 163.0f;
constexpr float kCoverHeight = 245.0f;
constexpr float kRowHeight = 313.0f;

// The home shelves: 10 covers across, one title line under a cover, so three
// shelves fit on a 720 point screen (28 title + 174 cover + 20 title line +
// 10 air).
constexpr int kHomeColumns = 10;
constexpr float kHomeCoverWidth = 116.0f;
constexpr float kHomeCoverHeight = 174.0f;
constexpr float kHomeShelfTitleHeight = 28.0f;
constexpr float kHomeRowHeight = 232.0f;

// What the app remembers about a movie, as the cover shows it.
struct WatchBadge {
    bool watched = false;     // past 90% of the film
    bool inProgress = false;  // stopped in the middle
    bool favorite = false;    // a star, set with Y on the detail screen
};

// One cover with its title, year, likes and zap total.
class MovieTile : public brls::Box {
public:
    // Compact is the home shelf tile: smaller cover, badges and title, and no
    // year, likes or zaps, so that 10 fit in a row and 3 rows on the screen.
    explicit MovieTile(bool compact = false);
    ~MovieTile() override;

    void setMovie(const Movie& movie, const SocialCount& stats, const WatchBadge& badge = {});
    void prepareForReuse();
    void setCoverPath(const std::string& path);

    void draw(NVGcontext* vg, float x, float y, float width, float height,
        brls::Style style, brls::FrameContext* ctx) override;

private:
    struct Token {
        std::atomic<bool> alive{true};
        MovieTile* owner = nullptr;
    };

    void loadCover(const std::string& url, const std::shared_ptr<Token>& token);
    void applyCoverTexture();

    Movie movie_;
    bool compact_ = false;
    std::string shownTitle_, shownMeta_, shownStats_;  // text already laid out
    std::string coverPath_;   // file of the cover, empty when there is none
    int coverTexture_ = 0;    // what the image shows now
    brls::Image* image_ = nullptr;
    brls::Box* badge_ = nullptr;
    brls::Box* seenBadge_ = nullptr;
    brls::Box* watchingBadge_ = nullptr;
    brls::Label* star_ = nullptr;
    brls::Label* title_ = nullptr;
    brls::Label* meta_ = nullptr;
    brls::Label* stats_ = nullptr;
    std::shared_ptr<Token> token_;
};

// A row of covers. The grid row and the home shelf share this, so both can be
// asked which cover holds the focus and be told to put it back: a refresh of
// the screen must not cost the viewer their place.
class TileRowCell : public brls::RecyclerCell {
public:
    // The column of the cover that holds `view`, or -1 when it is not a cover
    // of this row.
    int columnOf(brls::View* view) const;
    // Puts the focus on that cover, when it is there and shown.
    bool focusColumn(int column);

protected:
    // Called by the row when it makes a cover.
    void keepTile(MovieTile* tile) { tiles_.push_back(tile); }

    std::vector<MovieTile*> tiles_;
};

// One row of the grid. Recycled by the RecyclerFrame like any other cell.
class MovieRow : public TileRowCell {
public:
    MovieRow();

    void setMovies(const std::vector<Movie>& movies, size_t start,
        const std::map<std::string, SocialCount>& stats,
        const std::map<std::string, WatchBadge>& badges);
    void prepareForReuse() override;
    brls::View* getNextFocus(brls::FocusDirection direction, brls::View* currentView) override;
};

class MovieGridDataSource : public brls::RecyclerDataSource {
public:
    void setMovies(const std::vector<const Movie*>& movies);
    void setStats(const std::map<std::string, SocialCount>& stats);
    void setBadges(const std::map<std::string, WatchBadge>& badges);
    size_t movieCount() const { return movies_.size(); }

    int numberOfRows(brls::RecyclerFrame* recycler, int section) override;
    brls::RecyclerCell* cellForRow(brls::RecyclerFrame* recycler, brls::IndexPath index) override;
    float heightForRow(brls::RecyclerFrame* recycler, brls::IndexPath index) override;

private:
    // Prepares the covers of one row, so they are ready before the scroll gets
    // there.
    void prefetchRow(int row);

    std::vector<Movie> movies_;
    std::map<std::string, SocialCount> stats_;
    std::map<std::string, WatchBadge> badges_;  // by note id
};

}  // namespace moviearchive
