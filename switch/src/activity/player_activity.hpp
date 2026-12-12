#pragma once

#include <memory>
#include <string>

#include <borealis.hpp>

#include "core/movie.hpp"
#include "media/link_check.hpp"

namespace moviearchive {

// Full screen playback with a small control bar.
class PlayerActivity : public brls::Activity {
public:
    // `preload` is the link the detail screen already checked. When it is set
    // the player skips the resolve; nullptr means it resolves itself.
    explicit PlayerActivity(Movie movie,
        std::shared_ptr<const linkcheck::Preload> preload = nullptr);
    ~PlayerActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    struct State;
    std::shared_ptr<State> state_;
    brls::View* rootView_ = nullptr;
};

}  // namespace moviearchive
