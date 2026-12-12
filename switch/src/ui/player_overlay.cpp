#include "ui/player_overlay.hpp"

#include <cmath>
#include <cstdio>

#include "core/log.hpp"
#include "media/cover_cache.hpp"
#include "media/mpv_player.hpp"

namespace moviearchive {
namespace {

constexpr float kPosterWidth  = 126.0f;
constexpr float kPosterHeight = 180.0f;
constexpr float kBarHeight    = 6.0f;

// Height of the hint row under the dark area: 26 for the icons, 6 and 8 for
// the padding above and below.
constexpr float kHintsHeight = 40.0f;

// Air inside the dark area. There is little above the title, so the dark part
// starts right at the top of the movie name and the cover sticks out over the
// video.
constexpr float kPanelPaddingTop    = 10.0f;
constexpr float kPanelPaddingBottom = 14.0f;
constexpr float kPanelPaddingSide   = 20.0f;

// Hide the overlay after this long without input, and fade it in and out.
constexpr double kHideAfterMs = 3000.0;
constexpr double kFadeMs      = 150.0;

// How long the bar shows a seek target before it follows mpv again.
constexpr double kPreviewMs = 800.0;

// Axes run from -1 to 1 and 0 is the middle. Past this the stick has moved.
constexpr float kStickMoved = 0.35f;

// True on any press and on any stick movement, mapped or not: the overlay reads
// the pad itself, so a button the player has no action for still brings it up.
bool anyInput()
{
    const brls::ControllerState& state = brls::Application::getControllerState();
    for (bool down : state.buttons) {
        if (down)
            return true;
    }
    for (float axis : state.axes) {
        if (std::fabs(axis) > kStickMoved)
            return true;
    }
    return false;
}

// Button icons from the Kenney Input Prompts set (public domain), packed in
// romfs at hints/.
brls::Image* hintIcon(const std::string& name)
{
    auto* image = new brls::Image();
    image->setImageFromFile(std::string(BRLS_RESOURCES) + "hints/" + name + ".png");
    image->setWidth(26.0f);
    image->setHeight(26.0f);
    image->setScalingType(brls::ImageScalingType::FIT);
    image->setMarginRight(4.0f);
    return image;
}

brls::Label* hintText(const std::string& text, float marginRight)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(14.0f);
    label->setTextColor(nvgRGBA(190, 190, 198, 255));
    label->setMarginRight(marginRight);
    return label;
}

std::string formatTime(double seconds)
{
    if (seconds < 0.0)
        seconds = 0.0;
    const int total = static_cast<int>(seconds);
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

}  // namespace

ProgressBarView::ProgressBarView(MpvPlayer* player)
    : player_(player)
{
    setHeight(12.0f);
}

void ProgressBarView::setPreview(double seconds)
{
    preview_ = seconds;
    previewUntilMs_ = brls::getCPUTimeUsec() / 1000.0 + kPreviewMs;
}

double ProgressBarView::displayPosition() const
{
    if (brls::getCPUTimeUsec() / 1000.0 < previewUntilMs_)
        return preview_;
    return player_ != nullptr ? player_->position() : 0.0;
}

void ProgressBarView::draw(NVGcontext* vg, float x, float y, float width, float height,
    brls::Style style, brls::FrameContext* ctx)
{
    (void)style;
    (void)ctx;

    const double total    = player_ != nullptr ? player_->duration() : 0.0;
    const double position = displayPosition();

    float fraction = 0.0f;
    if (total > 0.0)
        fraction = static_cast<float>(position / total);
    if (fraction < 0.0f)
        fraction = 0.0f;
    if (fraction > 1.0f)
        fraction = 1.0f;

    const float barY   = y + (height - kBarHeight) / 2.0f;
    const float radius = kBarHeight / 2.0f;

    // Track
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, barY, width, kBarHeight, radius);
    nvgFillColor(vg, nvgRGBA(255, 255, 255, 60));
    nvgFill(vg);

    // Played part
    if (fraction > 0.0f) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, barY, width * fraction, kBarHeight, radius);
        nvgFillColor(vg, nvgRGB(0, 255, 204));
        nvgFill(vg);
    }

    // Knob at the play head
    nvgBeginPath(vg);
    nvgCircle(vg, x + width * fraction, barY + radius, radius + 3.0f);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgFill(vg);
}

struct PlayerOverlay::PosterToken {
    bool alive = true;
    brls::Image* image = nullptr;
};

PlayerOverlay::PlayerOverlay(MpvPlayer* player, const Movie& movie)
    : brls::Box(brls::Axis::COLUMN), player_(player)
{
    setPositionType(brls::PositionType::ABSOLUTE);
    setPositionBottom(0.0f);
    setPositionLeft(0.0f);
    setWidthPercentage(100.0f);

    // The dark area holds the title, the bar, the time and the hint row. It
    // starts at the top of the title and runs down to the bottom edge of the
    // screen. The poster is put over it afterwards, so its top part stands on
    // the video.
    auto* panel = new brls::Box(brls::Axis::COLUMN);
    panel->setBackgroundColor(nvgRGBA(0, 0, 0, 200));

    // The text column keeps clear of the poster: side padding plus its width
    // plus the gap.
    auto* panelRow = new brls::Box(brls::Axis::ROW);
    panelRow->setPadding(kPanelPaddingTop, kPanelPaddingSide, kPanelPaddingBottom,
        kPanelPaddingSide + kPosterWidth + 18.0f);

    // Title, bar and time.
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setGrow(1.0f);
    column->setAlignItems(brls::AlignItems::STRETCH);

    std::string titleText = movie.title.empty() ? "Untitled" : movie.title;
    if (!movie.year.empty())
        titleText += " (" + movie.year + ")";

    auto* title = new brls::Label();
    title->setText(titleText);
    title->setFontSize(26.0f);
    title->setSingleLine(true);
    title->setMarginBottom(12.0f);
    column->addView(title);

    bar_ = new ProgressBarView(player);
    column->addView(bar_);

    auto* infoRow = new brls::Box(brls::Axis::ROW);
    infoRow->setMarginTop(8.0f);
    infoRow->setAlignItems(brls::AlignItems::CENTER);

    timeLabel_ = new brls::Label();
    timeLabel_->setText("0:00 / 0:00");
    timeLabel_->setFontSize(15.0f);
    timeLabel_->setGrow(1.0f);
    infoRow->addView(timeLabel_);

    stateLabel_ = new brls::Label();
    stateLabel_->setText("");
    stateLabel_->setFontSize(13.0f);
    stateLabel_->setTextColor(nvgRGBA(170, 170, 178, 255));
    infoRow->addView(stateLabel_);

    column->addView(infoRow);
    panelRow->addView(column);
    panel->addView(panelRow);

    // Control hints under the title row, with the button icons. They sit on the
    // same dark area, which runs down to the bottom edge of the screen.
    auto* hintBox = new brls::Box(brls::Axis::ROW);
    hintBox->setPadding(6.0f, 20.0f, 8.0f, 20.0f);
    hintBox->setAlignItems(brls::AlignItems::CENTER);

    hintBox->addView(hintIcon("switch_button_a"));
    hintBox->addView(hintText("play/pause", 22.0f));

    hintBox->addView(hintIcon("switch_dpad_left"));
    hintBox->addView(hintIcon("switch_dpad_right"));
    hintBox->addView(hintText("10 s", 22.0f));

    hintBox->addView(hintIcon("switch_button_l"));
    hintBox->addView(hintIcon("switch_button_r"));
    hintBox->addView(hintText("60 s", 22.0f));

    hintBox->addView(hintIcon("switch_button_b"));
    hintBox->addView(hintText("back", 0.0f));

    panel->addView(hintBox);
    addView(panel);

    // Poster on the far left, over the dark area. Its bottom edge lines up with
    // the bottom of the time row, so it stands out above the dark area.
    auto* posterBox = new brls::Box(brls::Axis::COLUMN);
    posterBox->setWidth(kPosterWidth);
    posterBox->setHeight(kPosterHeight);
    posterBox->setCornerRadius(6.0f);
    posterBox->setBackgroundColor(nvgRGBA(24, 24, 28, 255));
    posterBox->setPositionType(brls::PositionType::ABSOLUTE);
    posterBox->setPositionLeft(kPanelPaddingSide);
    posterBox->setPositionBottom(kHintsHeight + kPanelPaddingBottom);

    poster_ = new brls::Image();
    // FILL keeps the poster shape and crops the overflow, so no edge smear.
    poster_->setScalingType(brls::ImageScalingType::FILL);
    poster_->setGrow(1.0f);
    posterBox->addView(poster_);
    addView(posterBox);

    loadPoster(movie.coverImage);
}

PlayerOverlay::~PlayerOverlay()
{
    if (posterToken_)
        posterToken_->alive = false;
}

void PlayerOverlay::refresh()
{
    if (player_ == nullptr)
        return;

    const std::string time
        = formatTime(player_->position()) + " / " + formatTime(player_->duration());
    if (time != lastTime_) {
        lastTime_ = time;
        if (timeLabel_ != nullptr)
            timeLabel_->setText(time);
    }

    std::string state;
    if (!player_->error().empty()) {
        state = player_->error();
    } else if (!player_->loaded()) {
        // A YouTube link shows what the resolve is doing while it waits.
        const std::string status = player_->status();
        state = status.empty() ? "Loading..." : status;
    } else {
        const std::string hwdec = player_->hwdec();
        state = "Decode: " + (hwdec.empty() ? std::string("no") : hwdec);
    }
    if (state != lastState_) {
        lastState_ = state;
        if (stateLabel_ != nullptr)
            stateLabel_->setText(state);
    }

    const double nowMs = brls::getCPUTimeUsec() / 1000.0;
    const double deltaMs = lastTickMs_ > 0.0 ? nowMs - lastTickMs_ : 0.0;
    lastTickMs_ = nowMs;

    // Any input shows the panel again, even when the button has no action.
    if (anyInput())
        poke();

    updateVisibility(deltaMs);
}

void PlayerOverlay::poke()
{
    idleMs_ = 0.0;
    targetAlpha_ = 1.0f;
}

void PlayerOverlay::seekBy(double seconds)
{
    if (player_ == nullptr)
        return;

    // Add to what the bar shows, so fast repeat presses add up even before
    // mpv has moved the picture.
    const double base = bar_ != nullptr ? bar_->displayPosition() : player_->position();
    const double total = player_->duration();
    double target = base + seconds;
    if (target < 0.0)
        target = 0.0;
    if (total > 0.0 && target > total)
        target = total;

    player_->seekTo(target);
    if (bar_ != nullptr)
        bar_->setPreview(target);
    poke();
}

void PlayerOverlay::updateVisibility(double deltaMs)
{
    if (player_ == nullptr)
        return;

    // Keep the overlay up while the video is paused or still loading.
    if (player_->paused() || !player_->loaded()) {
        idleMs_ = 0.0;
        targetAlpha_ = 1.0f;
    } else {
        idleMs_ += deltaMs;
        if (idleMs_ >= kHideAfterMs)
            targetAlpha_ = 0.0f;
    }

    const float step = static_cast<float>(deltaMs / kFadeMs);
    if (alpha_ < targetAlpha_)
        alpha_ = alpha_ + step < targetAlpha_ ? alpha_ + step : targetAlpha_;
    else if (alpha_ > targetAlpha_)
        alpha_ = alpha_ - step > targetAlpha_ ? alpha_ - step : targetAlpha_;

    setAlpha(alpha_);
    setVisibility(alpha_ <= 0.0f ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
}

void PlayerOverlay::loadPoster(const std::string& url)
{
    if (url.empty() || poster_ == nullptr)
        return;

    const std::string cached = CoverCache::instance().cachedPath(url);
    if (!cached.empty()) {
        poster_->setImageFromFile(cached);
        return;
    }

    posterToken_ = std::make_shared<PosterToken>();
    posterToken_->image = poster_;
    CoverCache::instance().request(url, [token = posterToken_](const std::string& path) {
        if (path.empty())
            return;
        brls::sync([token, path]() {
            if (!token->alive || token->image == nullptr)
                return;
            token->image->setImageFromFile(path);
        });
    });
}

}  // namespace moviearchive
