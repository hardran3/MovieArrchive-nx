#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include <borealis.hpp>

#include "core/movie.hpp"
#include "media/link_check.hpp"

namespace moviearchive {

// Shows one note: the cover, the title, the facts about it, the buttons, and
// the state of the link check. A opens the player, B goes back to the grid.
// While the screen is open one worker checks the link, so Play starts at once
// and a bad link says why.
class DetailActivity : public brls::Activity {
public:
    explicit DetailActivity(Movie movie);
    ~DetailActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    struct PosterToken;
    struct CheckToken;

    void play(bool fromStart = false);
    // Y: puts the film in the favorites, or takes it out again.
    void toggleFavorite();
    std::string favoriteText() const;
    void loadCover(const std::string& url);
    void showMessage(const std::string& text);
    void setStatus(const std::string& text, bool bad);
    void startCheck();
    void showCheckResult();

    Movie movie_;
    brls::View* rootView_ = nullptr;
    brls::Image* cover_ = nullptr;
    brls::Label* statusLabel_ = nullptr;
    brls::Label* favoriteLabel_ = nullptr;
    bool favorite_ = false;
    std::shared_ptr<PosterToken> posterToken_;

    // The check: one worker, one answer.
    std::shared_ptr<CheckToken> checkToken_;
    std::thread checker_;
    // The checked link, kept for the player while it is fresh.
    std::shared_ptr<const linkcheck::Preload> ready_;

    // The saved place, when there is one worth going back to.
    std::string key_;
    double resume_ = 0.0;

    // The handover to the player runs one frame later; dead means this screen
    // went away first.
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    bool leaving_ = false;
};

}  // namespace moviearchive
