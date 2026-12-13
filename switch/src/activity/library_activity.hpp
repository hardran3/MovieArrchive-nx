#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <borealis.hpp>

#include "core/library_cache.hpp"
#include "core/library_model.hpp"
#include "core/social_stats.hpp"
#include "nostr/nostr_service.hpp"

namespace moviearchive {

class HomeDataSource;
class MovieGridDataSource;

// The main screen, in two modes: the Home shelves and the All Movies grid. The
// library is loaded once, in either mode, and both modes draw from it.
// Home has no header: the loading text and the button hints float over the
// covers. X opens All Movies, and B there comes back to Home.
class LibraryActivity : public brls::Activity {
public:
    LibraryActivity();
    ~LibraryActivity() override;

    brls::View* createContentView() override;
    void willAppear(bool resetState = false) override;
    void onResume() override;

private:
    struct LoadState {
        std::atomic<bool> cancelled{false};
        std::atomic<bool> finished{false};
        std::shared_ptr<nostr::Library> library;
        std::map<std::string, SocialCount> stats;
        LibraryFilter filter;
        librarycache::Snapshot cached;  // what the card had, empty when there is no cache
        brls::Label* status = nullptr;        // the one that shows now
        brls::Label* headerStatus = nullptr;  // in the header of All Movies
        brls::Label* homeStatus = nullptr;    // floating on Home
        brls::Label* genreLabel = nullptr;
        brls::Label* sortLabel = nullptr;
        brls::Label* favoritesLabel = nullptr;
        brls::RecyclerFrame* grid = nullptr;
        MovieGridDataSource* source = nullptr;
        // Home mode: the shelves, and the view that holds them.
        bool homeMode = true;
        bool focusGiven = false;  // the first shelf takes the focus once
        brls::Box* root = nullptr;     // takes the focus when a mode is empty
        brls::Box* allView = nullptr;  // the header and the grid
        brls::Box* homeView = nullptr;
        brls::RecyclerFrame* homeGrid = nullptr;
        HomeDataSource* homeSource = nullptr;
        // What failed, floating in the lower right of Home, and the words that
        // are on it now.
        brls::Box* noticeBox = nullptr;
        brls::Label* noticeLabel = nullptr;
        std::string noticeShown;
        // The floating hints of Home and their fade.
        brls::Box* hints = nullptr;
        float hintsAlpha = 1.0f;
        double hintsLastPressMs = 0.0;
        double hintsLastTickMs = 0.0;
    };

    void createHeader(brls::Box* root);
    void createHomeView(brls::Box* root);
    // Switches between the shelves and the grid, and moves the status text and
    // the focus with it.
    void showMode(bool home);
    void loadCachedLibrary();
    void startLoad();
    static void runWorker(const std::shared_ptr<LoadState>& state);
    void openGenreDropdown();
    void openSortDropdown();
    // The header button and L: only the starred films, or all of them.
    void toggleFavorites();
    // Y on Home, which has no header: the Settings screen, which says which
    // build runs.
    void openSettings();

    static void refreshGrid(const std::shared_ptr<LoadState>& state);
    static void refreshHome(const std::shared_ptr<LoadState>& state);
    // Puts the focus on the first cover, and asks again for a few frames: the
    // scrolling frame makes its cells in its first layout, one frame after the
    // data arrives, and a focus on cells that do not exist yet goes nowhere.
    static void focusFirstCover(const std::shared_ptr<LoadState>& state, int attempt);
    // The hint box fades on its own clock, not on a draw: a view with no alpha
    // is not drawn, so a draw could never bring it back.
    static void startHintTicker(const std::shared_ptr<LoadState>& state);
    static void tickHints(const std::shared_ptr<LoadState>& state);
    static void pokeHints(const std::shared_ptr<LoadState>& state);

    std::shared_ptr<LoadState> state_;
    std::thread worker_;
};

}  // namespace moviearchive
