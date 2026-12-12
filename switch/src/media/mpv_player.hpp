#pragma once

#include <deko3d.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

struct mpv_handle;
struct mpv_render_context;

namespace brls {
class SwitchVideoContext;
}

namespace moviearchive {

// One mpv instance with the deko3d render API. mpv draws the video straight
// into the framebuffer that borealis is about to present, so the UI draws on
// top of it.
class MpvPlayer {
public:
    MpvPlayer() = default;
    ~MpvPlayer();

    // userAgent and referer are empty for a plain link and set for a YouTube
    // stream, which googlevideo refuses without them. audioUrl is only used
    // when YouTube puts the sound in its own file.
    // startSeconds lets a film open where the viewer stopped. mpv is told
    // before the file loads, so there is no seek after the load.
    bool start(const std::string& url, const std::string& userAgent = {},
        const std::string& referer = {}, const std::string& audioUrl = {},
        double startSeconds = 0.0);
    void stop();

    // A YouTube page is not playable as it is: the player API is asked for a
    // link first. That runs on a worker thread, and tick() starts the stream
    // when the answer is in, so the UI never waits on the network.
    void startYouTube(const std::string& videoId, double startSeconds = 0.0);
    void tick();

    // Queues the next frame into the current framebuffer of the video context.
    // The video is ordered after the clear of this frame, and the UI that is
    // drawn later is ordered after the video. width/height are the framebuffer
    // size in pixels. Returns true when a frame was queued.
    bool render(brls::SwitchVideoContext* video, int width, int height);

    int videoWidth() const { return videoWidth_; }
    int videoHeight() const { return videoHeight_; }

    void togglePause();
    void seekBy(double seconds);
    // Jumps to an absolute position, clamped to the length of the video.
    void seekTo(double seconds);

    bool paused();
    // True from the moment the file plays to its end. It stays true, so the
    // screen can save the place after mpv has dropped the file.
    bool ended();
    // The length mpv last gave for this file. It keeps its value after the
    // end, when mpv no longer knows the file.
    double lastDuration() const { return lastDuration_; }
    double position();
    double duration();

    std::string hwdec();
    // Text for the overlay while the video is not loaded yet.
    std::string status() const;
    bool loaded() const { return loaded_; }
    std::string error() const { return error_; }
    bool running() const { return mpv_ != nullptr; }

private:
    bool ensureRenderContext(DkDevice device);
    void pollEvents();
    void setStatus(const std::string& text);
    void checkResolved();

    mpv_handle* mpv_ = nullptr;
    mpv_render_context* render_ = nullptr;

    // mpv renders on its own queue. These fences tie it to the borealis queue:
    // readyFence_ opens the framebuffer for mpv, doneFence_ closes it again.
    DkFence readyFence_{};
    DkFence doneFence_{};

    int videoWidth_ = 0;
    int videoHeight_ = 0;

    std::string error_;

    // The YouTube resolve: one worker, one answer.
    std::atomic<bool> resolveCancel_ { false };
    std::thread resolver_;
    std::mutex resolveMutex_;
    std::string resolvedUrl_;
    std::string resolvedAudioUrl_;
    std::string resolvedUserAgent_;

    // The sound of a split stream is added once the picture is open: this mpv
    // ignores the "audio-file" option, and adds a track with "audio-add".
    std::string pendingAudioUrl_;
    bool audioAdded_ = false;
    // Where the film opens. Kept through the YouTube resolve, which starts the
    // stream later.
    double startSeconds_ = 0.0;
    std::string resolvedError_;
    std::string resolvedQuality_;
    std::string youtubeWatchUrl_;
    bool resolveFinished_ = false;

    mutable std::mutex statusMutex_;
    std::string status_;

    std::string hwdecCache_;
    bool firstFrameLogged_ = false;
    bool drewOnce_ = false;
    int renderedFrames_ = 0;
    bool loaded_ = false;
    // Set when the file plays to its end. Reset by the next start or stop.
    bool ended_ = false;
    mutable double lastDuration_ = 0.0;
};

}  // namespace moviearchive
