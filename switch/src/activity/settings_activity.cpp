#include "activity/settings_activity.hpp"

#include <string>

#include "core/build_info.hpp"
#include "core/log.hpp"

namespace moviearchive {
namespace {

constexpr float kPad = 36.0f;
constexpr float kNameWidth = 200.0f;

// One fact on the screen: a grey name on the left, the value on the right.
void addRow(brls::Box* column, const std::string& name, const std::string& value)
{
    auto* row = new brls::Box(brls::Axis::ROW);
    row->setAlignItems(brls::AlignItems::CENTER);
    row->setMarginTop(12.0f);

    auto* nameLabel = new brls::Label();
    nameLabel->setText(name);
    nameLabel->setFontSize(17.0f);
    nameLabel->setTextColor(nvgRGBA(160, 160, 168, 255));
    nameLabel->setWidth(kNameWidth);
    row->addView(nameLabel);

    auto* valueLabel = new brls::Label();
    valueLabel->setText(value);
    valueLabel->setFontSize(17.0f);
    row->addView(valueLabel);

    column->addView(row);
}

brls::Label* text(const std::string& words, float fontSize, NVGcolor color)
{
    auto* label = new brls::Label();
    label->setText(words);
    label->setFontSize(fontSize);
    label->setTextColor(color);
    label->setWidthPercentage(100.0f);
    return label;
}

}  // namespace

brls::View* SettingsActivity::createContentView()
{
    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    root->setPadding(kPad, kPad, kPad, kPad);
    root->setBackgroundColor(nvgRGBA(16, 16, 20, 255));

    auto* title = new brls::Label();
    title->setText("Settings");
    title->setFontSize(32.0f);
    root->addView(title);

    auto* column = new brls::Box(brls::Axis::COLUMN);
    column->setMarginTop(24.0f);
    column->setPadding(18.0f, 24.0f, 18.0f, 24.0f);
    column->setCornerRadius(8.0f);
    column->setBackgroundColor(nvgRGBA(26, 26, 32, 255));

    // The build stamp: the same date and time as the first line of the log, so
    // the screen and the log cannot name two different builds.
    addRow(column, "Version", std::string("MovieArchive ") + buildinfo::appVersion());
    addRow(column, "Build", std::string(buildinfo::date()) + "  " + buildinfo::time());
    addRow(column, "Files", "sdmc:/switch/MovieArchive/");
    root->addView(column);

    auto* note = text("The curators, the relays and the cache come here next.", 15.0f,
        nvgRGBA(150, 150, 158, 255));
    note->setMarginTop(18.0f);
    root->addView(note);

    root->setFocusable(true);
    root->setHideHighlight(true);
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });

    rootView_ = root;
    MA_LOG("settings: open, build %s %s", buildinfo::date(), buildinfo::time());
    return root;
}

void SettingsActivity::onContentAvailable()
{
    if (rootView_ != nullptr)
        brls::Application::giveFocus(rootView_);
}

}  // namespace moviearchive
