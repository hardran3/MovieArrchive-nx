#include "activity/settings_activity.hpp"

#include <string>

#include "core/build_info.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "core/notice.hpp"

namespace moviearchive {
namespace {

constexpr float kPad = 36.0f;
constexpr float kRowHeight = 48.0f;
constexpr float kRowGap = 6.0f;

// A key and its words, without a tap: this screen is for the pad.
brls::Box* hint(const char* iconName, const std::string& words)
{
    auto* box = new brls::Box(brls::Axis::ROW);
    box->setAlignItems(brls::AlignItems::CENTER);
    box->setPadding(4.0f, 10.0f, 4.0f, 6.0f);
    box->setCornerRadius(8.0f);
    box->setBackgroundColor(nvgRGBA(255, 255, 255, 22));
    box->setMarginRight(10.0f);

    auto* icon = new brls::Image();
    icon->setImageFromFile(std::string(BRLS_RESOURCES) + "hints/" + iconName + ".png");
    icon->setWidth(22.0f);
    icon->setHeight(22.0f);
    icon->setScalingType(brls::ImageScalingType::FIT);
    icon->setMarginRight(6.0f);
    box->addView(icon);

    auto* label = new brls::Label();
    label->setText(words);
    label->setFontSize(14.0f);
    label->setTextColor(nvgRGBA(200, 200, 208, 255));
    box->addView(label);
    return box;
}

}  // namespace

// One row of the relay list. It takes the focus and its own A and X, so the
// screen never has to guess which row the viewer means.
class SettingsActivity::RelayRow : public brls::Box {
public:
    RelayRow(SettingsActivity* owner, size_t index, const std::string& url, bool on)
        : owner_(owner)
        , index_(index)
    {
        setAxis(brls::Axis::ROW);
        setFocusable(true);
        setHeight(kRowHeight);
        setMarginBottom(kRowGap);
        setPadding(0.0f, 16.0f, 0.0f, 16.0f);
        setCornerRadius(8.0f);
        setBackgroundColor(nvgRGBA(255, 255, 255, 26));
        setAlignItems(brls::AlignItems::CENTER);

        auto* urlLabel = new brls::Label();
        urlLabel->setText(url);
        urlLabel->setFontSize(17.0f);
        urlLabel->setGrow(1.0f);
        addView(urlLabel);

        state_ = new brls::Label();
        state_->setFontSize(15.0f);
        addView(state_);
        showState(on);

        registerAction("On or off", brls::BUTTON_A, [this](brls::View*) {
            owner_->toggleRelay(index_);
            return true;
        });
        // The row asks first, so the remove runs from the dialog and not from
        // inside this row: the rows are made again after it.
        registerAction("Remove", brls::BUTTON_X, [this](brls::View*) {
            owner_->askRemoveRelay(index_);
            return true;
        });
    }

    // The switch without a new row: the row that answered A is never deleted
    // under its own handler.
    void showState(bool on)
    {
        state_->setText(on ? "On" : "Off");
        state_->setTextColor(on ? nvgRGBA(150, 220, 170, 255) : nvgRGBA(150, 150, 158, 255));
    }

private:
    SettingsActivity* owner_;
    size_t index_;
    brls::Label* state_ = nullptr;
};

brls::View* SettingsActivity::createContentView()
{
    const config::Loaded loaded = config::load(config::defaultPath());
    config_ = loaded.config;
    if (!loaded.fromFile && !loaded.error.empty())
        configError_ = loaded.error;

    if (configError_.empty())
        MA_LOG("settings: open, %s", config::describe(config_).c_str());
    else
        MA_LOG("settings: open, %s, the file cannot be read (%s)", config::describe(config_).c_str(),
            configError_.c_str());

    auto* root = new brls::Box(brls::Axis::COLUMN);
    root->setGrow(1.0f);
    root->setPadding(kPad, kPad, kPad, kPad);
    root->setBackgroundColor(nvgRGBA(16, 16, 20, 255));

    auto* title = new brls::Label();
    title->setText("Settings");
    title->setFontSize(32.0f);
    root->addView(title);

    // The relay list, with the count that says what the app will use.
    auto* header = new brls::Box(brls::Axis::ROW);
    header->setAlignItems(brls::AlignItems::CENTER);
    header->setMarginTop(20.0f);

    auto* headerLabel = new brls::Label();
    headerLabel->setText("Relays");
    headerLabel->setFontSize(20.0f);
    header->addView(headerLabel);

    count_ = new brls::Label();
    count_->setFontSize(15.0f);
    count_->setTextColor(nvgRGBA(150, 150, 158, 255));
    count_->setMarginLeft(12.0f);
    header->addView(count_);
    root->addView(header);

    scrolling_ = new brls::ScrollingFrame();
    scrolling_->setGrow(1.0f);
    scrolling_->setMarginTop(10.0f);
    root->addView(scrolling_);

    status_ = new brls::Label();
    status_->setFontSize(15.0f);
    status_->setMarginTop(6.0f);
    root->addView(status_);

    auto* hints = new brls::Box(brls::Axis::ROW);
    hints->setMarginTop(10.0f);
    hints->setAlignItems(brls::AlignItems::CENTER);
    hints->addView(hint("switch_button_a", "On or off"));
    hints->addView(hint("switch_button_x", "Remove"));
    hints->addView(hint("switch_button_l", "Reset"));
    hints->addView(hint("switch_button_r", "Read the card"));
    hints->addView(hint("switch_button_b", "Back"));
    root->addView(hints);

    // The build stamp stays: it is the answer to "did my .nro reach the card".
    auto* build = new brls::Label();
    build->setText(std::string("MovieArchive ") + buildinfo::appVersion() + "   build "
        + buildinfo::date() + " " + buildinfo::time() + "   sdmc:/switch/MovieArchive/");
    build->setFontSize(13.0f);
    build->setTextColor(nvgRGBA(130, 130, 138, 255));
    build->setMarginTop(6.0f);
    root->addView(build);

    root->setFocusable(true);
    root->setHideHighlight(true);
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });
    root->registerAction("Reset the relays", brls::BUTTON_LB, [this](brls::View*) {
        resetRelays();
        return true;
    });
    root->registerAction("Read the card", brls::BUTTON_RB, [this](brls::View*) {
        reloadFromCard();
        return true;
    });

    updateCount();
    if (configError_.empty()) {
        setStatus("A new list is used on the next start.", false);
    } else {
        setStatus("config.json cannot be read: " + configError_ + ". The defaults are shown.", true);
        notice::fail(notice::Kind::Config, "config.json cannot be read. The defaults are used.");
    }
    buildRows(0);

    rootView_ = root;
    return root;
}

SettingsActivity::~SettingsActivity()
{
    *alive_ = false;
}

void SettingsActivity::onContentAvailable()
{
    focusFirstRow(0);
}

void SettingsActivity::focusFirstRow(int attempt)
{
    if (rows_.empty()) {
        if (rootView_ != nullptr)
            brls::Application::giveFocus(rootView_);
        return;
    }

    brls::Application::giveFocus(rows_.front());
    if (brls::Application::getCurrentFocus() == rows_.front()) {
        MA_LOG("settings: focus on the first row");
        return;
    }

    // The frame that holds the rows sets its content in its first layout, one
    // frame after this screen asks. So the request is made again until it lands,
    // as the Home shelves do.
    if (attempt >= 5) {
        MA_LOG("settings: no row took the focus after %d tries", attempt);
        return;
    }

    const std::shared_ptr<bool> alive = alive_;
    brls::delay(60, [this, alive, attempt]() {
        if (!*alive)
            return;
        focusFirstRow(attempt + 1);
    });
}

void SettingsActivity::buildRows(size_t focusIndex)
{
    auto* column = new brls::Box(brls::Axis::COLUMN);

    rows_.clear();
    if (config_.relays.empty()) {
        auto* empty = new brls::Label();
        empty->setText("No relay is in the list. LB puts the defaults back.");
        empty->setFontSize(16.0f);
        empty->setTextColor(nvgRGBA(160, 160, 168, 255));
        empty->setMarginTop(12.0f);
        column->addView(empty);
    } else {
        rows_.reserve(config_.relays.size());
        for (size_t i = 0; i < config_.relays.size(); i++) {
            auto* row = new RelayRow(this, i, config_.relays[i].url, config_.relays[i].on);
            rows_.push_back(row);
            column->addView(row);
        }
    }

    // The frame takes one child and deletes the one that was there.
    scrolling_->setContentView(column);

    if (!rows_.empty())
        brls::Application::giveFocus(rows_[focusIndex < rows_.size() ? focusIndex : rows_.size() - 1]);
}

void SettingsActivity::toggleRelay(size_t index)
{
    if (index >= config_.relays.size())
        return;

    config::Relay& relay = config_.relays[index];
    relay.on = !relay.on;
    static_cast<RelayRow*>(rows_[index])->showState(relay.on);
    MA_LOG("settings: relay %s is %s", relay.url.c_str(), relay.on ? "on" : "off");
    save();
}

void SettingsActivity::askRemoveRelay(size_t index)
{
    if (index >= config_.relays.size())
        return;

    const std::string url = config_.relays[index].url;
    auto* dialog = new brls::Dialog("Remove " + url + "?");
    dialog->addButton("Remove", [this, index]() { removeRelay(index); });
    dialog->addButton("Keep", [] {});
    dialog->open();
}

void SettingsActivity::removeRelay(size_t index)
{
    if (index >= config_.relays.size())
        return;

    MA_LOG("settings: relay %s removed", config_.relays[index].url.c_str());
    config_.relays.erase(config_.relays.begin() + static_cast<long>(index));
    save();
    buildRows(index);
}

void SettingsActivity::resetRelays()
{
    auto* dialog = new brls::Dialog("Put the default relays back?");
    dialog->addButton("Reset", [this]() {
        config_.relays = config::defaults().relays;
        MA_LOG("settings: relays reset to the defaults");
        save();
        buildRows(0);
    });
    dialog->addButton("Keep", [] {});
    dialog->open();
}

void SettingsActivity::reloadFromCard()
{
    const config::Loaded loaded = config::load(config::defaultPath());
    config_ = loaded.config;
    configError_ = loaded.fromFile ? std::string() : loaded.error;

    if (loaded.fromFile) {
        MA_LOG("settings: read the card, %s", config::describe(config_).c_str());
        setStatus("The lists were read from the card.", false);
        notice::ok(notice::Kind::Config);
    } else if (loaded.error.empty()) {
        MA_LOG("settings: there is no config.json on the card");
        setStatus("There is no config.json on the card. The defaults are shown.", true);
    } else {
        MA_LOG("settings: the card file cannot be read (%s)", loaded.error.c_str());
        setStatus("config.json cannot be read: " + loaded.error + ". The defaults are shown.", true);
        notice::fail(notice::Kind::Config, "config.json cannot be read. The defaults are used.");
    }

    updateCount();
    buildRows(0);
}

void SettingsActivity::save()
{
    std::string error;
    if (config::save(config::defaultPath(), config_, &error)) {
        MA_LOG("settings: saved %s", config::describe(config_).c_str());
        notice::ok(notice::Kind::Config);
        setStatus("Saved. A new list is used on the next start.", false);
    } else {
        MA_LOG("settings: cannot write %s (%s)", config::defaultPath(), error.c_str());
        notice::fail(notice::Kind::Config, "The settings did not save to the card.");
        setStatus("The file did not save: " + error, true);
    }
    updateCount();
}

void SettingsActivity::setStatus(const std::string& text, bool bad)
{
    if (status_ == nullptr)
        return;
    status_->setText(text);
    status_->setTextColor(bad ? nvgRGBA(255, 170, 150, 255) : nvgRGBA(150, 150, 158, 255));
}

void SettingsActivity::updateCount()
{
    if (count_ == nullptr)
        return;
    count_->setText(std::to_string(config_.relays.size()) + " relays, "
        + std::to_string(config::countRelaysOn(config_)) + " on");
}

}  // namespace moviearchive
