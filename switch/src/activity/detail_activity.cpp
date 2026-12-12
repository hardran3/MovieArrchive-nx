#include "activity/detail_activity.hpp"

#include <atomic>
#include <functional>

#include "activity/player_activity.hpp"
#include "core/library_model.hpp"
#include "core/log.hpp"
#include "media/cover_cache.hpp"

namespace moviearchive {
namespace {

// Air around the screen content, and the strip that the buttons take at the
// bottom. The cover fills what is left, so it uses the full height.
constexpr float kPadTop = 30.0f;
constexpr float kPadBottom = 24.0f;
constexpr float kSidePad = 36.0f;
constexpr float kButtonHeight = 42.0f;  // 8 + 26 + 8, the hint boxes
constexpr float kButtonGap = 22.0f;

// Same look as the header buttons of the library: icon, text, a light box.
brls::Box* hintButton(const char* iconName, const std::string& text,
    std::function<void()> onClick)
{
    auto* box = new brls::Box(brls::Axis::ROW);
    box->setAlignItems(brls::AlignItems::CENTER);
    box->setPadding(8.0f, 16.0f, 8.0f, 12.0f);
    box->setCornerRadius(8.0f);
    box->setBackgroundColor(nvgRGBA(255, 255, 255, 26));
    box->setMarginRight(14.0f);

    auto* icon = new brls::Image();
    icon->setImageFromFile(std::string(BRLS_RESOURCES) + "hints/" + iconName + ".png");
    icon->setWidth(26.0f);
    icon->setHeight(26.0f);
    icon->setScalingType(brls::ImageScalingType::FIT);
    icon->setMarginRight(8.0f);
    box->addView(icon);

    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(17.0f);
    box->addView(label);

    box->addGestureRecognizer(new brls::TapGestureRecognizer(box, std::move(onClick)));
    return box;
}

brls::Label* fact(const std::string& text, float fontSize, NVGcolor color, float marginTop)
{
    auto* label = new brls::Label();
    label->setText(text);
    label->setFontSize(fontSize);
    label->setTextColor(color);
    label->setMarginTop(marginTop);
    label->setWidthPercentage(100.0f);
    return label;
}

std::string joinGenres(const std::vector<std::string>& genres)
{
    std::string out;
    for (size_t i = 0; i < genres.size() && i < 4; i++) {
        if (!out.empty())
            out += ", ";
        out += genres[i];
    }
    return out;
}

// "rr4---sn-abc.googlevideo.com" for a direct link, so the screen says where
// the film comes from.
std::string hostOf(const std::string& url)
{
    const size_t from = url.find("://");
    const size_t start = from == std::string::npos ? 0 : from + 3;
    const size_t slash = url.find('/', start);
    if (slash == std::string::npos)
        return url.substr(start);
    return url.substr(start, slash - start);
}

}  // namespace

struct DetailActivity::PosterToken {
    std::atomic<bool> alive { true };
    brls::Image* image = nullptr;
};

DetailActivity::DetailActivity(Movie movie)
    : movie_(std::move(movie))
{
}

DetailActivity::~DetailActivity()
{
    if (posterToken_)
        posterToken_->alive = false;
}

brls::View* DetailActivity::createContentView()
{
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    root->setPadding(kPadTop, kSidePad, kPadBottom, kSidePad);
    root->setBackgroundColor(nvgRGBA(16, 16, 20, 255));

    auto* row = new brls::Box(brls::Axis::ROW);
    row->setGrow(1.0f);

    // The cover fills the height that is left, in the same 2:3 shape as the
    // grid, so its width follows from that height.
    const float coverHeight = brls::Application::contentHeight
        - (kPadTop + kPadBottom + kButtonHeight + kButtonGap);
    const float coverWidth = coverHeight * 2.0f / 3.0f;

    auto* coverBox = new brls::Box(brls::Axis::COLUMN);
    coverBox->setWidth(coverWidth);
    coverBox->setHeight(coverHeight);
    coverBox->setCornerRadius(8.0f);
    coverBox->setBackgroundColor(nvgRGBA(24, 24, 28, 255));

    cover_ = new brls::Image();
    cover_->setScalingType(brls::ImageScalingType::FILL);
    cover_->setGrow(1.0f);
    coverBox->addView(cover_);
    row->addView(coverBox);

    // Title and facts, to the right of the cover.
    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setGrow(1.0f);
    column->setMarginLeft(30.0f);

    auto* title = new brls::Label();
    title->setText(movie_.title.empty() ? "Untitled" : movie_.title);
    title->setFontSize(32.0f);
    title->setWidthPercentage(100.0f);
    column->addView(title);

    std::string meta = movie_.year.empty() ? "Year unknown" : movie_.year;
    const std::string genres = joinGenres(movie_.genres);
    if (!genres.empty())
        meta += "   " + genres;
    column->addView(fact(meta, 17.0f, nvgRGBA(190, 190, 198, 255), 12.0f));

    if (movie_.curator && !movie_.curator->name.empty())
        column->addView(fact("Curated by " + movie_.curator->name, 15.0f,
            nvgRGBA(170, 170, 178, 255), 8.0f));

    std::string stats = std::to_string(movie_.likes) + " likes   " + formatSats(movie_.zapAmount);
    if (movie_.isYouTube)
        stats += "   YouTube";
    else if (!movie_.videoUrl.empty())
        stats += "   " + hostOf(movie_.videoUrl);
    column->addView(fact(stats, 15.0f, nvgRGBA(150, 150, 158, 255), 8.0f));

    row->addView(column);
    root->addView(row);

    // The buttons.
    auto* buttons = new brls::Box(brls::Axis::ROW);
    buttons->setMarginTop(kButtonGap);
    buttons->setAlignItems(brls::AlignItems::CENTER);
    buttons->addView(hintButton("switch_button_a", "Play", [this]() { play(); }));
    buttons->addView(hintButton("switch_button_b", "Back",
        []() { brls::Application::popActivity(); }));
    root->addView(buttons);

    loadCover(movie_.coverImage);

    root->setFocusable(true);
    root->setHideHighlight(true);

    root->registerAction("Play", brls::BUTTON_A, [this](brls::View*) {
        play();
        return true;
    });
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });

    rootView_ = root;
    MA_LOG("detail: open '%s' (%zu genres)", movie_.title.c_str(), movie_.genres.size());
    return root;
}

void DetailActivity::onContentAvailable()
{
    if (rootView_ != nullptr)
        brls::Application::giveFocus(rootView_);
}

void DetailActivity::play()
{
    if (movie_.isYouTube && movie_.youtubeId.empty()) {
        showMessage("This note links a YouTube page, but the video id is missing.");
        return;
    }
    if (movie_.videoUrl.empty() && movie_.youtubeId.empty()) {
        showMessage("This note has no video link.");
        return;
    }

    MA_LOG("detail: play '%s'", movie_.title.c_str());
    brls::Application::pushActivity(new PlayerActivity(movie_));
}

void DetailActivity::showMessage(const std::string& text)
{
    auto* dialog = new brls::Dialog(text);
    dialog->addButton("OK", [] {});
    dialog->open();
}

void DetailActivity::loadCover(const std::string& url)
{
    if (url.empty() || cover_ == nullptr)
        return;

    const std::string cached = CoverCache::instance().cachedPath(url);
    if (!cached.empty()) {
        cover_->setImageFromFile(cached);
        return;
    }

    posterToken_ = std::make_shared<PosterToken>();
    posterToken_->image = cover_;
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
