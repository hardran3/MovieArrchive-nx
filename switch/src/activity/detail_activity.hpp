#pragma once

#include <memory>
#include <string>

#include <borealis.hpp>

#include "core/movie.hpp"

namespace moviearchive {

// Shows one note: the cover, the title, the facts about it, and the buttons.
// A opens the player, B goes back to the grid. The check of the link and the
// options for resume and favorites come here in later steps.
class DetailActivity : public brls::Activity {
public:
    explicit DetailActivity(Movie movie);
    ~DetailActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    struct PosterToken;

    void play();
    void loadCover(const std::string& url);
    void showMessage(const std::string& text);

    Movie movie_;
    brls::View* rootView_ = nullptr;
    brls::Image* cover_ = nullptr;
    std::shared_ptr<PosterToken> posterToken_;
};

}  // namespace moviearchive
