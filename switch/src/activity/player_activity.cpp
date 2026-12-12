#include "activity/player_activity.hpp"

#include <borealis/platforms/switch/switch_video.hpp>

#include <deko3d.h>

#include <atomic>
#include <functional>

#include "core/log.hpp"
#include "core/watch_state.hpp"
#include "media/mpv_player.hpp"
#include "ui/player_overlay.hpp"

namespace moviearchive {
namespace {

// The place is written every this many ms of play, once when the film ends and
// once on close.
constexpr double kSaveIntervalMs = 20000.0;

// mpv draws into the framebuffer of this frame, before nanovg draws the UI.
// The view only decides when mpv may write, so it paints nothing itself.
class VideoView : public brls::View {
public:
    VideoView(MpvPlayer* player, PlayerOverlay* overlay)
        : player_(player), overlay_(overlay)
    {
        setGrow(1.0f);
    }

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
        brls::FrameContext* ctx) override
    {
        (void)vg;
        (void)x;
        (void)y;
        (void)style;
        (void)ctx;

        if (player_ == nullptr)
            return;

        // Starts mpv once a YouTube link is resolved. It never waits: the
        // answer comes from a worker thread.
        player_->tick();

        // Lets the screen write the place now and then.
        if (onTick)
            onTick();

        if (!player_->running()) {
            // No picture yet; the overlay still has the state to show.
            if (overlay_ != nullptr)
                overlay_->refresh();
            return;
        }

        // Layout units are points of a 1280 wide screen; the framebuffer is
        // larger when docked, so mpv needs points * windowScale pixels.
        const float scale = brls::Application::windowScale;
        const int frameWidth = static_cast<int>(width * scale);
        const int frameHeight = static_cast<int>(height * scale);

        if (draws_++ == 0)
            MA_LOG("video: first draw, view %.0fx%.0f points, scale %.2f, frame %dx%d", width,
                height, scale, frameWidth, frameHeight);

        if (video_ == nullptr)
            video_ = dynamic_cast<brls::SwitchVideoContext*>(
                brls::Application::getPlatform()->getVideoContext());
        if (video_ == nullptr)
            return;

        // mpv runs on its own queue. It waits for a fence that the borealis
        // queue signals after the clear of this frame, so the order is clear,
        // video, UI. A waitIdle() here stalls the queue and loses the video.
        player_->render(video_, frameWidth, frameHeight);

        // The overlay is drawn after this view, so its new text shows at once.
        if (overlay_ != nullptr)
            overlay_->refresh();
    }

    std::function<void()> onTick;

private:
    MpvPlayer* player_ = nullptr;
    PlayerOverlay* overlay_ = nullptr;
    brls::SwitchVideoContext* video_ = nullptr;
    int draws_ = 0;
};

}  // namespace

namespace {

// The Switch dims the screen and then sleeps during media playback unless the
// app says that media is playing. The menu keeps the normal power saving; the
// player turns it off from open to close.
void keepScreenAwake(bool awake)
{
    brls::Platform* platform = brls::Application::getPlatform();
    if (platform == nullptr)
        return;
    platform->disableScreenDimming(awake, "video playback", "MovieArchive");
    MA_LOG("player: screen dimming %s", awake ? "off" : "on again");
}

}  // namespace

struct PlayerActivity::State {
    Movie movie;
    std::shared_ptr<const linkcheck::Preload> preload;
    double startSeconds = 0.0;
    std::string key;  // record in state.json
    double lastSaveMs = 0.0;
    bool savedAtEnd = false;  // the end of the film is written once
    MpvPlayer player;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};

PlayerActivity::PlayerActivity(Movie movie, std::shared_ptr<const linkcheck::Preload> preload,
    double startSeconds)
    : state_(std::make_shared<State>())
{
    state_->movie = std::move(movie);
    state_->preload = std::move(preload);
    state_->startSeconds = startSeconds;
    state_->key = watchstate::keyFor(state_->movie);
    state_->lastSaveMs = linkcheck::nowMs();
    MA_LOG("watch: key '%s', start at %.0f s", state_->key.c_str(), startSeconds);
}

PlayerActivity::~PlayerActivity()
{
    // The last place must be read while mpv is still open.
    saveProgress(true);
    state_->alive->store(false);
    state_->player.stop();
    keepScreenAwake(false);
    MA_LOG("player: closed");
}

brls::View* PlayerActivity::createContentView()
{
    const std::shared_ptr<State> state = state_;
    const Movie& movie = state->movie;

    // Transparent on purpose: the video is already in the framebuffer and
    // nanovg draws after it, so any filled box here would hide the video.
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    root->setBackgroundColor(nvgRGBA(0, 0, 0, 0));

    auto* overlay = new PlayerOverlay(&state->player, movie);
    auto* video = new VideoView(&state->player, overlay);

    // The video fills the screen; the overlay floats above it.
    video->onTick = [this]() { saveProgress(false); };
    root->addView(video);
    root->addView(overlay);

    if (state->preload != nullptr && !state->preload->url.empty()) {
        // The detail screen checked this link moments ago: go straight to it.
        const linkcheck::Preload& ready = *state->preload;
        MA_LOG("player: checked link, %.0f s old (%s)",
            (linkcheck::nowMs() - ready.takenAtMs) / 1000.0, ready.quality.c_str());
        if (!state->player.start(ready.url, ready.userAgent, ready.referer, ready.audioUrl,
                state->startSeconds))
            MA_LOG("player: cannot start: %s", state->player.error().c_str());
    } else if (movie.isYouTube && !movie.youtubeId.empty()) {
        state->player.startYouTube(movie.youtubeId, state->startSeconds);
    } else if (!state->player.start(movie.videoUrl, {}, {}, {}, state->startSeconds))
        MA_LOG("player: cannot start: %s", state->player.error().c_str());

    // Every button shows the overlay again and restarts its hide timer.
    root->registerAction("Play/Pause", brls::BUTTON_A, [state, overlay](brls::View*) {
        state->player.togglePause();
        overlay->poke();
        return true;
    });
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });
    // The seek buttons repeat while held (last argument), so a long press
    // scrubs the bar. overlay->seekBy() moves the bar at once and pokes.
    root->registerAction("Back 10 s", brls::BUTTON_LEFT, [overlay](brls::View*) {
        overlay->seekBy(-10.0);
        return true;
    }, false, true);
    root->registerAction("Forward 10 s", brls::BUTTON_RIGHT, [overlay](brls::View*) {
        overlay->seekBy(10.0);
        return true;
    }, false, true);
    root->registerAction("Back 60 s", brls::BUTTON_LB, [overlay](brls::View*) {
        overlay->seekBy(-60.0);
        return true;
    }, false, true);
    root->registerAction("Forward 60 s", brls::BUTTON_RB, [overlay](brls::View*) {
        overlay->seekBy(60.0);
        return true;
    }, false, true);

    root->setFocusable(true);
    // borealis fills the focused view with brls/highlight/background. The root
    // covers the whole screen, so that fill would hide the video: nanovg draws
    // it after mpv has written the frame.
    root->setHideHighlight(true);
    rootView_ = root;

    // The movie is about to run: no dimming, no sleep, until the player closes.
    keepScreenAwake(true);

    MA_LOG("player: opening '%s' %s", movie.title.c_str(), movie.videoUrl.c_str());
    return root;
}

void PlayerActivity::saveProgress(bool force)
{
    if (state_ == nullptr || state_->key.empty())
        return;

    MpvPlayer& player = state_->player;
    if (!player.loaded())
        return;

    // The end of the film is checked first: it counts as seen even when it ends
    // below the 90% mark. The last save can also be 20 s behind, so the place
    // to save is the length of the film, not the last place mpv gave.
    const bool ended = player.ended();
    if (ended && state_->savedAtEnd)
        return;

    double duration = player.duration();
    if (duration <= 0.0 && ended)
        duration = player.lastDuration();

    const double position = ended && duration > 0.0 ? duration : player.position();
    if (position < 1.0)
        return;

    const double now = linkcheck::nowMs();
    if (!force && !ended && now < state_->lastSaveMs + kSaveIntervalMs)
        return;
    state_->lastSaveMs = now;

    watchstate::Store& store = watchstate::sharedStore();
    watchstate::Entry& entry = watchstate::findOrAdd(
        store, state_->key, watchstate::nowSeconds());
    entry.duration = duration;

    if (ended || (duration > 0.0 && position >= duration * watchstate::kWatchedFraction)) {
        entry.watched = true;
        entry.position = 0.0;
        state_->savedAtEnd = ended;
        MA_LOG("watch: '%s' is seen (%s, %.0f of %.0f s)", state_->movie.title.c_str(),
            ended ? "the film ended" : "past the end mark", position, duration);
    } else {
        entry.position = position;
        MA_LOG("watch: '%s' at %.0f of %.0f s%s", state_->movie.title.c_str(), position, duration,
            force ? " (saved on close)" : "");
    }
    if (!watchstate::flush())
        MA_LOG("watch: the state file did not save (%s)", watchstate::lastSaveError().c_str());
}

void PlayerActivity::onContentAvailable()
{
    // The library slows the held-button repeat down for its cover grid. Fast
    // seeking with left and right needs the normal speed back.
    brls::Application::setRepeatTiming(250, 100);

    // Without this the old grid keeps the focus and stays usable under the video.
    if (rootView_ != nullptr)
        brls::Application::giveFocus(rootView_);
    MA_LOG("player: focus given to the player view");
}

}  // namespace moviearchive
