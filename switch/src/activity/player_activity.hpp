#pragma once

#include <memory>
#include <string>

#include <borealis.hpp>

#include "core/movie.hpp"

namespace moviearchive {

// Full screen playback with a small control bar.
class PlayerActivity : public brls::Activity {
public:
    explicit PlayerActivity(Movie movie);
    ~PlayerActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    struct State;
    std::shared_ptr<State> state_;
    brls::View* rootView_ = nullptr;
};

}  // namespace moviearchive
