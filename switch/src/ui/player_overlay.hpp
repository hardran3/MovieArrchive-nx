#pragma once

#include <memory>
#include <string>

#include <borealis.hpp>

#include "core/movie.hpp"

namespace moviearchive {

class MpvPlayer;

// Progress bar of the player: track, fill and knob, drawn with nanovg.
class ProgressBarView : public brls::View {
public:
    explicit ProgressBarView(MpvPlayer* player);

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
        brls::FrameContext* ctx) override;

    // Shows a seek target at once, while mpv is still moving the picture.
    void setPreview(double seconds);

    // Position to draw: the seek target while it is fresh, else the real time.
    double displayPosition() const;

private:
    MpvPlayer* player_ = nullptr;
    double preview_ = 0.0;
    double previewUntilMs_ = 0.0;
};

// Bottom overlay of the player: poster, title, progress bar, time and the
// control hints under the panel.
class PlayerOverlay : public brls::Box {
public:
    PlayerOverlay(MpvPlayer* player, const Movie& movie);
    ~PlayerOverlay() override;

    // Reads the player and updates the time and state text. It also runs the
    // hide timer, so it must be called once per frame.
    void refresh();

    // Shows the overlay again and restarts the hide timer. Call it on input.
    void poke();

    // Jumps by seconds, from the place shown on the bar, and moves the bar at
    // once so held buttons scrub.
    void seekBy(double seconds);

private:
    struct PosterToken;

    void loadPoster(const std::string& url);
    void updateVisibility(double deltaMs);

    MpvPlayer* player_ = nullptr;
    brls::Image* poster_ = nullptr;
    brls::Label* timeLabel_ = nullptr;
    brls::Label* stateLabel_ = nullptr;
    ProgressBarView* bar_ = nullptr;
    std::shared_ptr<PosterToken> posterToken_;
    std::string lastTime_;
    std::string lastState_;

    // Hide timer and fade. The overlay hides 3 s after the last input while
    // the video plays, and stays up while it is paused or loading.
    double lastTickMs_ = 0.0;
    double idleMs_ = 0.0;
    float alpha_ = 1.0f;
    float targetAlpha_ = 1.0f;
};

}  // namespace moviearchive
