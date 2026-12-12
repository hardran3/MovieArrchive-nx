#include "media/mpv_player.hpp"

#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_dk3d.h>

#include <borealis/core/application.hpp>
#include <borealis/platforms/switch/switch_video.hpp>
#include <switch.h>

#include <cstring>

#include "core/log.hpp"
#include "media/curl_stream.hpp"
#include "youtube/resolve.hpp"

namespace moviearchive {
namespace {

std::string getStringProperty(mpv_handle* mpv, const char* name)
{
    char* value = mpv_get_property_string(mpv, name);
    if (value == nullptr)
        return {};
    std::string result = value;
    mpv_free(value);
    return result;
}

double getDoubleProperty(mpv_handle* mpv, const char* name)
{
    double value = 0.0;
    if (mpv_get_property(mpv, name, MPV_FORMAT_DOUBLE, &value) < 0)
        return 0.0;
    return value;
}

}  // namespace

MpvPlayer::~MpvPlayer() { stop(); }

bool MpvPlayer::start(const std::string& url, const std::string& userAgent,
    const std::string& referer, const std::string& audioUrl, double startSeconds)
{
    stop();
    httpstream::setRequestHeaders(userAgent, referer);

    MA_STEP("mpv: create");
    mpv_ = mpv_create();
    if (mpv_ == nullptr) {
        error_ = "cannot create mpv";
        MA_LOG("mpv: %s", error_.c_str());
        return false;
    }

    mpv_set_option_string(mpv_, "vo", "libmpv");

    // averne's mpv has the nvtegra hwdec driver, which decodes into deko3d.
    const int hwdecResult = mpv_set_option_string(mpv_, "hwdec", "nvtegra");
    MA_LOG("mpv: hwdec=nvtegra -> %d (%s)", hwdecResult, mpv_error_string(hwdecResult));
    if (hwdecResult < 0) {
        mpv_set_option_string(mpv_, "hwdec", "auto-safe");
    } else {
        mpv_set_option_string(mpv_, "hwdec-codecs",
            "h264,hevc,vp8,vp9,mpeg2video,mpeg4,vc1,mjpeg");
        // Direct rendering keeps the decoded frames on the GPU.
        mpv_set_option_string(mpv_, "vd-lavc-dr", "yes");
    }

    // Native Switch audio, also from averne's fork.
    const int aoResult = mpv_set_option_string(mpv_, "ao", "hos");
    MA_LOG("mpv: ao=hos -> %d (%s)", aoResult, mpv_error_string(aoResult));
    if (aoResult < 0)
        mpv_set_option_string(mpv_, "ao", "null");

    mpv_set_option_string(mpv_, "terminal", "no");
    mpv_set_option_string(mpv_, "msg-level", "all=info");
    mpv_set_option_string(mpv_, "cache", "yes");
    mpv_set_option_string(mpv_, "demuxer-max-bytes", "64MiB");
    mpv_set_option_string(mpv_, "ytdl", "no");
    mpv_set_option_string(mpv_, "user-agent", "MovieArchive/0.1 (Nintendo Switch homebrew)");
    // We render without waiting for the target time, so let mpv not plan for it.
    mpv_set_option_string(mpv_, "video-timing-offset", "0");

    // Start where the viewer stopped. "start" is read when the file loads, so
    // the first picture is at the saved place and no seek follows.
    startSeconds_ = startSeconds > 0.0 ? startSeconds : 0.0;
    if (startSeconds_ > 0.0) {
        const std::string startOption = std::to_string(startSeconds_);
        const int startResult = mpv_set_option_string(mpv_, "start", startOption.c_str());
        MA_LOG("mpv: start at %.1f s -> %d (%s)", startSeconds_, startResult,
            mpv_error_string(startResult));
    }

    MA_STEP("mpv: initialize");
    if (mpv_initialize(mpv_) < 0) {
        error_ = "mpv_initialize failed";
        MA_LOG("mpv: %s", error_.c_str());
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
        return false;
    }

    // ffmpeg here has no TLS, so https goes through our curl stream.
    httpstream::install(mpv_);
    // mpv only sends log messages after we ask for them.
    mpv_request_log_messages(mpv_, "info");

    const std::string playable = httpstream::toPlayableUrl(url);
    // Pairs with the "mpv gave" line of curl_stream: if the two lengths differ,
    // mpv changed the link.
    MA_LOG("mpv: link handed over: %zu chars", playable.size());

    // YouTube often sends the sound as a second file. It is added as a track
    // once the picture is open, in pollEvents().
    pendingAudioUrl_ = audioUrl.empty() ? std::string() : httpstream::toPlayableUrl(audioUrl);
    audioAdded_ = false;
    if (!pendingAudioUrl_.empty())
        MA_LOG("mpv: sound to add: %zu chars", pendingAudioUrl_.size());

    MA_STEP("mpv: loadfile");
    const char* command[] = {"loadfile", playable.c_str(), nullptr};
    if (mpv_command(mpv_, command) < 0) {
        error_ = "cannot load the video";
        MA_LOG("mpv: %s: %s", error_.c_str(), playable.c_str());
        return false;
    }

    MA_LOG("mpv: loading %s", playable.c_str());
    return true;
}

void MpvPlayer::startYouTube(const std::string& videoId, double startSeconds)
{
    stop();
    // The stream starts when the link is resolved, and it starts at this place.
    startSeconds_ = startSeconds > 0.0 ? startSeconds : 0.0;
    if (videoId.empty()) {
        error_ = "YouTube: no video id in this note";
        setStatus(error_);
        return;
    }

    youtubeWatchUrl_ = youtube::watchUrl(videoId);
    resolveCancel_ = false;
    setStatus("YouTube: asking for the stream");
    MA_LOG("youtube: resolving %s", youtubeWatchUrl_.c_str());

    resolver_ = std::thread([this, videoId]() {
        const youtube::Stream stream = youtube::resolve(videoId, &resolveCancel_);
        std::lock_guard<std::mutex> lock(resolveMutex_);
        resolvedUrl_ = stream.url;
        resolvedAudioUrl_ = stream.audioUrl;
        resolvedUserAgent_ = stream.userAgent;
        resolvedQuality_ = stream.quality;
        resolvedError_ = stream.error;
        resolveFinished_ = true;
    });
}

void MpvPlayer::tick() { checkResolved(); }

void MpvPlayer::checkResolved()
{
    std::string url;
    std::string audioUrl;
    std::string userAgent;
    std::string error;
    std::string quality;
    std::string watch;
    {
        std::lock_guard<std::mutex> lock(resolveMutex_);
        if (!resolveFinished_)
            return;
        resolveFinished_ = false;
        url = resolvedUrl_;
        audioUrl = resolvedAudioUrl_;
        userAgent = resolvedUserAgent_;
        error = resolvedError_;
        quality = resolvedQuality_;
        watch = youtubeWatchUrl_;
        resolvedUrl_.clear();
        resolvedAudioUrl_.clear();
        resolvedUserAgent_.clear();
        resolvedError_.clear();
        resolvedQuality_.clear();
    }

    if (resolver_.joinable())
        resolver_.join();

    if (url.empty()) {
        error_ = error.empty() ? "YouTube: no playable stream" : error;
        setStatus(error_);
        MA_LOG("youtube: %s", error_.c_str());
        return;
    }

    const double startAt = startSeconds_;
    if (!start(url, userAgent.empty() ? youtube::userAgent() : userAgent, watch, audioUrl, startAt))
        return;  // start() has logged the reason, and the overlay shows it

    setStatus(quality.empty() ? "YouTube" : "YouTube: " + quality);
}

void MpvPlayer::setStatus(const std::string& text)
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    status_ = text;
}

std::string MpvPlayer::status() const
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}

void MpvPlayer::stop()
{
    // A resolve in flight stops at the next byte curl reads.
    resolveCancel_ = true;
    if (resolver_.joinable())
        resolver_.join();
    {
        std::lock_guard<std::mutex> lock(resolveMutex_);
        resolveFinished_ = false;
        resolvedUrl_.clear();
        resolvedAudioUrl_.clear();
        resolvedError_.clear();
        resolvedQuality_.clear();
    }
    setStatus({});

    if (render_ != nullptr) {
        mpv_render_context_free(render_);
        render_ = nullptr;
    }
    if (mpv_ != nullptr) {
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
    }
    videoWidth_ = 0;
    videoHeight_ = 0;
    loaded_ = false;
    ended_ = false;
    lastDuration_ = 0.0;
    firstFrameLogged_ = false;
    pendingAudioUrl_.clear();
    audioAdded_ = false;
    startSeconds_ = 0.0;
}

bool MpvPlayer::ensureRenderContext(DkDevice device)
{
    if (render_ != nullptr)
        return true;
    if (mpv_ == nullptr)
        return false;

    mpv_deko3d_init_params dkInit{device};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_DEKO3D)},
        {MPV_RENDER_PARAM_DEKO3D_INIT_PARAMS, &dkInit},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };

    MA_STEP("mpv: render context");
    if (mpv_render_context_create(&render_, mpv_, params) < 0) {
        error_ = "cannot create the render context";
        MA_LOG("mpv: %s", error_.c_str());
        render_ = nullptr;
        return false;
    }

    MA_LOG("mpv: deko3d render context ready");
    return true;
}

bool MpvPlayer::render(brls::SwitchVideoContext* video, int width, int height)
{
    if (mpv_ == nullptr || video == nullptr)
        return false;

    pollEvents();
    if (!ensureRenderContext(video->getDeko3dDevice()))
        return false;

    // The UI runs at 60 frames a second and the video at its own rate. Redraw
    // the last frame on every UI frame, so the video does not blink out on the
    // frames that have no new picture. This is what switchfin does.
    const bool newFrame = (mpv_render_context_update(render_) & MPV_RENDER_UPDATE_FRAME) != 0;
    if (!newFrame && !drewOnce_)
        return false;

    DkImage* target = video->getFramebuffer();
    if (target == nullptr)
        return false;

    // The clear of this frame was put on the borealis queue at beginFrame.
    // Signal a fence there and let mpv wait for it on its own queue, so the
    // video lands above the clear and not below it.
    dkFenceWait(&readyFence_, 0); // drop a signal left by a failed frame
    video->queueSignalFence(&readyFence_);
    video->queueFlush();

    // The framebuffer has the size borealis gives the UI, not the one the
    // applet reports (that one is 1920x1080 even in handheld mode).
    mpv_deko3d_fbo fbo{};
    fbo.tex = target;
    fbo.ready_fence = &readyFence_;
    fbo.done_fence = &doneFence_;
    fbo.w = width;
    fbo.h = height;
    fbo.format = DkImageFormat_RGBA8_Unorm;

    // Do not block on the frame target time: the UI thread draws this frame.
    int blockForTargetTime = 0;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_DEKO3D_FBO, &fbo},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &blockForTargetTime},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };

    const int result = mpv_render_context_render(render_, params);
    if (result < 0) {
        MA_LOG("mpv: render failed (%d)", result);
        return false;
    }
    mpv_render_context_report_swap(render_);

    // The UI draws on top. Let the borealis queue wait for mpv's done fence,
    // so the nanovg draw and the present run after the video frame. A wait on
    // the CPU here would instead stall the whole UI thread.
    video->queueWaitFence(&doneFence_);
    video->queueFlush();

    drewOnce_ = true;
    if (!firstFrameLogged_) {
        firstFrameLogged_ = true;
        MA_LOG("mpv: first frame queued (%dx%d into %dx%d), fences ready+done", videoWidth_,
            videoHeight_, fbo.w, fbo.h);
    } else if (++renderedFrames_ % 120 == 0) {
        MA_LOG("mpv: %d frames drawn", renderedFrames_);
    }
    return true;
}

void MpvPlayer::pollEvents()
{
    if (mpv_ == nullptr)
        return;

    for (;;) {
        mpv_event* event = mpv_wait_event(mpv_, 0);
        if (event == nullptr || event->event_id == MPV_EVENT_NONE)
            break;

        switch (event->event_id) {
        case MPV_EVENT_START_FILE:
            MA_LOG("mpv: file opened");
            break;
        case MPV_EVENT_FILE_LOADED:
            loaded_ = true;
            if (!pendingAudioUrl_.empty() && !audioAdded_) {
                audioAdded_ = true;
                const char* add[] = { "audio-add", pendingAudioUrl_.c_str(), "select", nullptr };
                const int result = mpv_command_async(mpv_, 0, add);
                MA_LOG("mpv: audio-add -> %d (%s)", result, mpv_error_string(result));
            }
            hwdecCache_ = hwdec();
            videoWidth_ = static_cast<int>(getDoubleProperty(mpv_, "width"));
            videoHeight_ = static_cast<int>(getDoubleProperty(mpv_, "height"));
            MA_LOG("mpv: file loaded, hwdec=%s (option %s), duration %.1f s, %dx%d",
                hwdecCache_.c_str(), getStringProperty(mpv_, "hwdec").c_str(), duration(),
                videoWidth_, videoHeight_);
            break;
        case MPV_EVENT_END_FILE: {
            const auto* end = static_cast<mpv_event_end_file*>(event->data);
            const int reason = end != nullptr ? static_cast<int>(end->reason) : -1;
            const int error = end != nullptr ? end->error : 0;
            MA_LOG("mpv: end of file (reason %d, error %d)", reason, error);
            if (reason == MPV_END_FILE_REASON_EOF) {
                // The film ran to its end. The screen saves the place at once,
                // and that place is the length of the film.
                ended_ = true;
                if (lastDuration_ <= 0.0)
                    lastDuration_ = duration();
                MA_LOG("mpv: film ran to its end (%.1f s)", lastDuration_);
            }
            if (reason == MPV_END_FILE_REASON_ERROR) {
                loaded_ = false;
                error_ = std::string("Cannot open the video: ") + mpv_error_string(error);
            }
            break;
        }
        case MPV_EVENT_LOG_MESSAGE: {
            const auto* message = static_cast<mpv_event_log_message*>(event->data);
            if (message != nullptr)
                MA_LOG("mpv[%s]: %s", message->prefix, message->text);
            break;
        }
        default:
            break;
        }
    }
}

void MpvPlayer::togglePause()
{
    if (mpv_ == nullptr)
        return;
    const char* command[] = {"cycle", "pause", nullptr};
    mpv_command(mpv_, command);
}

void MpvPlayer::seekBy(double seconds)
{
    if (mpv_ == nullptr)
        return;
    const char* command[] = {"seek", std::to_string(seconds).c_str(), "relative", nullptr};
    mpv_command(mpv_, command);
}

void MpvPlayer::seekTo(double seconds)
{
    if (mpv_ == nullptr)
        return;
    if (seconds < 0.0)
        seconds = 0.0;
    const double total = duration();
    if (total > 0.0 && seconds > total)
        seconds = total;
    const char* command[] = {"seek", std::to_string(seconds).c_str(), "absolute", nullptr};
    mpv_command(mpv_, command);
}

bool MpvPlayer::paused()
{
    if (mpv_ == nullptr)
        return false;
    int paused = 0;
    mpv_get_property(mpv_, "pause", MPV_FORMAT_FLAG, &paused);
    return paused != 0;
}

bool MpvPlayer::ended()
{
    // mpv drops the file after it ends, and then forgets eof-reached. The latch
    // from the end-of-file event keeps the answer true after that.
    if (ended_)
        return true;
    if (mpv_ == nullptr)
        return false;
    int ended = 0;
    mpv_get_property(mpv_, "eof-reached", MPV_FORMAT_FLAG, &ended);
    return ended != 0;
}

double MpvPlayer::position() { return mpv_ == nullptr ? 0.0 : getDoubleProperty(mpv_, "time-pos"); }

double MpvPlayer::duration()
{
    if (mpv_ == nullptr)
        return 0.0;
    const double value = getDoubleProperty(mpv_, "duration");
    if (value > 0.0)
        lastDuration_ = value;
    return value;
}

std::string MpvPlayer::hwdec()
{
    if (mpv_ == nullptr)
        return {};
    return getStringProperty(mpv_, "hwdec-current");
}

}  // namespace moviearchive
