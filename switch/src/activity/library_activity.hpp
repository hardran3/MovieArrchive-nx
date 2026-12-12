#pragma once

#include <atomic>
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

class MovieGridDataSource;

// The library screen: header with genre and sort buttons, then the cover grid.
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
        brls::Label* status = nullptr;
        brls::Label* genreLabel = nullptr;
        brls::Label* sortLabel = nullptr;
        brls::Label* favoritesLabel = nullptr;
        brls::RecyclerFrame* grid = nullptr;
        MovieGridDataSource* source = nullptr;
    };

    void createHeader(brls::Box* root);
    void loadCachedLibrary();
    void startLoad();
    static void runWorker(const std::shared_ptr<LoadState>& state);
    void openGenreDropdown();
    void openSortDropdown();
    // The header button and L: only the starred films, or all of them.
    void toggleFavorites();

    static void refreshGrid(const std::shared_ptr<LoadState>& state);

    std::shared_ptr<LoadState> state_;
    std::thread worker_;
};

}  // namespace moviearchive
