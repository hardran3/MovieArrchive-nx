#include "activity/settings_activity.hpp"

#include <json.hpp>

#include <string>

#include <borealis/core/style.hpp>

#include "core/bech32.hpp"
#include "core/build_info.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "core/notice.hpp"
#include "core/relay_health.hpp"

namespace moviearchive {
namespace {

constexpr float kPad = 26.0f;
constexpr float kRowHeight = 46.0f;
constexpr float kTallRowHeight = 58.0f;  // a row with a line under the name
constexpr float kRowGap = 6.0f;

const NVGcolor kOnColor = nvgRGBA(150, 220, 170, 255);
const NVGcolor kOffColor = nvgRGBA(150, 150, 158, 255);
const NVGcolor kValueColor = nvgRGBA(210, 210, 218, 255);

// The theme lays a sidebar out for a 410 point column: 80 points of air on the
// left, 40 on the right and 70 point items. With three words that is mostly empty
// space and no room for the words, so the numbers are set for a narrow column.
// The frame and its items read these metrics when they are made, so they go in
// before the frame exists.
constexpr float kSidebarWidth = 180.0f;

void setSidebarStyle()
{
    brls::Style style = brls::getStyle();
    style.addMetric("brls/tab_frame/sidebar_width", kSidebarWidth);
    style.addMetric("brls/sidebar/padding_left", 16.0f);
    style.addMetric("brls/sidebar/padding_right", 8.0f);
    style.addMetric("brls/sidebar/padding_top", 6.0f);
    style.addMetric("brls/sidebar/padding_bottom", 6.0f);
    style.addMetric("brls/sidebar/item_height", 52.0f);
    style.addMetric("brls/sidebar/item_font_size", 20.0f);
    style.addMetric("brls/sidebar/item_accent_margin_sides", 6.0f);
}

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

// A tab is a column of rows with a little air on the left of the sidebar.
brls::Box* tabBox()
{
    auto* box = new brls::Box(brls::Axis::COLUMN);
    box->setGrow(1.0f);
    box->setPadding(kPad, kPad, kPad / 2.0f, kPad / 2.0f);
    return box;
}

// "npub1tn2lsp...chmc3": enough to tell two curators apart in a row, and short
// enough to sit under a name.
std::string shortNpub(const std::string& npub)
{
    if (npub.size() <= 20)
        return npub;
    return npub.substr(0, 12) + "..." + npub.substr(npub.size() - 5);
}

brls::Label* note(const std::string& words)
{
    auto* label = new brls::Label();
    label->setText(words);
    label->setFontSize(15.0f);
    label->setTextColor(nvgRGBA(160, 160, 168, 255));
    label->setMarginTop(8.0f);
    label->setWidthPercentage(100.0f);
    return label;
}

}  // namespace

// One line of a tab. It takes the focus only when it answers a button, so the
// focus never lands on a line that does nothing.
class SettingsActivity::Row : public brls::Box {
public:
    // `subtitle` is the small grey line under the name: the npub under a curator
    // name. A row without one keeps the one-line height.
    explicit Row(const std::string& name, const std::string& subtitle = {})
    {
        setAxis(brls::Axis::ROW);
        setHeight(subtitle.empty() ? kRowHeight : kTallRowHeight);
        setMarginBottom(kRowGap);
        setPadding(0.0f, 16.0f, 0.0f, 16.0f);
        setCornerRadius(8.0f);
        setBackgroundColor(nvgRGBA(255, 255, 255, 26));
        setAlignItems(brls::AlignItems::CENTER);

        auto* texts = new brls::Box(brls::Axis::COLUMN);
        texts->setGrow(1.0f);
        texts->setAlignItems(brls::AlignItems::FLEX_START);
        texts->setJustifyContent(brls::JustifyContent::CENTER);

        auto* nameLabel = new brls::Label();
        nameLabel->setText(name);
        nameLabel->setFontSize(17.0f);
        texts->addView(nameLabel);

        if (!subtitle.empty()) {
            auto* subLabel = new brls::Label();
            subLabel->setText(subtitle);
            subLabel->setFontSize(13.0f);
            subLabel->setTextColor(nvgRGBA(150, 150, 158, 255));
            subLabel->setMarginTop(2.0f);
            texts->addView(subLabel);
        }
        addView(texts);

        value_ = new brls::Label();
        value_->setFontSize(15.0f);
        value_->setMarginLeft(12.0f);
        value_->setVisibility(brls::Visibility::GONE);
        addView(value_);
    }

    // The value on the right, for a count that changes while the tab is open.
    brls::Label* valueLabel() const { return value_; }

    void setValue(const std::string& text, NVGcolor color)
    {
        value_->setText(text);
        value_->setTextColor(color);
        value_->setVisibility(text.empty() ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
    }

    // A: the line does something when it is picked.
    void setSelect(std::function<void()> onSelect)
    {
        select_ = std::move(onSelect);
        setFocusable(true);
        registerAction("Select", brls::BUTTON_A, [this](brls::View*) {
            if (select_)
                select_();
            return true;
        });
    }

    // X: the line can be taken out. The caller asks first, so the row is never
    // deleted inside its own handler.
    void setRemove(std::function<void()> onRemove)
    {
        remove_ = std::move(onRemove);
        setFocusable(true);
        registerAction("Remove", brls::BUTTON_X, [this](brls::View*) {
            if (remove_)
                remove_();
            return true;
        });
    }

private:
    brls::Label* value_ = nullptr;
    std::function<void()> select_;
    std::function<void()> remove_;
};

SettingsActivity::SettingsActivity(std::map<std::string, std::string> profiles)
    : profiles_(std::move(profiles))
{
}

SettingsActivity::~SettingsActivity()
{
    *alive_ = false;
}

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
    title->setFontSize(28.0f);
    title->setMarginBottom(10.0f);
    root->addView(title);

    setSidebarStyle();
    tabs_ = new brls::TabFrame();
    tabs_->setGrow(1.0f);
    tabs_->addTab("General", [this]() { return createGeneralTab(); });
    tabs_->addTab("Curators", [this]() { return createCuratorsTab(); });
    tabs_->addTab("Relays", [this]() { return createRelaysTab(); });
    root->addView(tabs_);

    status_ = new brls::Label();
    status_->setFontSize(15.0f);
    status_->setMarginTop(6.0f);
    root->addView(status_);

    auto* hints = new brls::Box(brls::Axis::ROW);
    hints->setMarginTop(8.0f);
    hints->setAlignItems(brls::AlignItems::CENTER);
    hints->addView(hint("switch_button_l", "Tab"));
    hints->addView(hint("switch_button_a", "Select"));
    hints->addView(hint("switch_button_x", "Remove"));
    hints->addView(hint("switch_button_b", "Back"));
    root->addView(hints);

    root->setFocusable(true);
    root->setHideHighlight(true);
    root->registerAction("Back", brls::BUTTON_B, [](brls::View*) {
        brls::Application::popActivity();
        return true;
    });
    // A tab is one shoulder button away from anywhere on the screen.
    root->registerAction("Next tab", brls::BUTTON_RB, [this](brls::View*) {
        switchTab(1);
        return true;
    });
    root->registerAction("Previous tab", brls::BUTTON_LB, [this](brls::View*) {
        switchTab(-1);
        return true;
    });

    if (configError_.empty())
        setStatus("A new list is used on the next start.", false);
    else
        setStatus("config.json cannot be read: " + configError_ + ". The defaults are shown.", true);

    rootView_ = root;
    // The screen opens on the first tab, General. Opening a tab makes it: the
    // frame builds the content when the sidebar item takes the focus.
    activeTab_ = 0;
    tabs_->focusTab(activeTab_);
    return root;
}

void SettingsActivity::onContentAvailable()
{
    focusFirstRow(0);
}

void SettingsActivity::forgetTabViews()
{
    relayScroll_ = nullptr;
    curatorScroll_ = nullptr;
    relayNote_ = nullptr;
    countRelays_ = nullptr;
    countCurators_ = nullptr;
    rows_.clear();
}

brls::View* SettingsActivity::createGeneralTab()
{
    forgetTabViews();
    activeTab_ = 0;

    auto* box = tabBox();

    auto* version = new Row("Version");
    version->setValue(std::string("MovieArchive ") + buildinfo::appVersion(), kValueColor);
    box->addView(version);

    auto* build = new Row("Build");
    build->setValue(std::string(buildinfo::date()) + "  " + buildinfo::time(), kValueColor);
    box->addView(build);

    auto* folder = new Row("Folder on the card");
    folder->setValue("sdmc:/switch/MovieArchive/", kValueColor);
    box->addView(folder);

    // The two counts, and a way to the list they count.
    auto* curators = new Row("Curators");
    curators->setValue(curatorCountText(), kValueColor);
    curators->setSelect([this]() { tabs_->focusTab(1); });
    box->addView(curators);
    countCurators_ = curators->valueLabel();
    rows_.push_back(curators);

    auto* relays = new Row("Relays");
    relays->setValue(relayCountText(), kValueColor);
    relays->setSelect([this]() { tabs_->focusTab(2); });
    box->addView(relays);
    countRelays_ = relays->valueLabel();
    rows_.push_back(relays);

    auto* read = new Row("Read the lists from the card");
    read->setValue("A", kValueColor);
    read->setSelect([this]() { reloadFromCard(); });
    box->addView(read);
    rows_.push_back(read);

    auto* reset = new Row("Reset the lists to the defaults");
    reset->setValue("A", kValueColor);
    reset->setSelect([this]() { resetLists(); });
    box->addView(reset);
    rows_.push_back(reset);

    box->addView(note("A list that was edited over FTP comes in with the read above, without a restart."));
    return box;
}

brls::View* SettingsActivity::createCuratorsTab()
{
    forgetTabViews();
    activeTab_ = 1;

    auto* box = tabBox();
    box->addView(note("A curator that is off stays in the file. A new list is used at the next start."));

    curatorScroll_ = new brls::ScrollingFrame();
    curatorScroll_->setGrow(1.0f);
    curatorScroll_->setMarginTop(8.0f);
    box->addView(curatorScroll_);

    fillCuratorRows(0);
    return box;
}

std::string SettingsActivity::curatorName(const std::string& npub)
{
    const auto known = names_.find(npub);
    if (known != names_.end())
        return known->second;

    std::string name;
    const auto pubkey = npubToHex(npub);
    if (pubkey.has_value()) {
        const auto profile = profiles_.find(*pubkey);
        if (profile != profiles_.end()) {
            const auto j = nlohmann::json::parse(profile->second, nullptr, false);
            if (!j.is_discarded() && j.is_object()) {
                auto field = j.find("name");
                if (field == j.end() || !field->is_string() || field->get<std::string>().empty())
                    field = j.find("display_name");
                if (field != j.end() && field->is_string())
                    name = field->get<std::string>();
            }
        }
    }

    names_[npub] = name;
    return name;
}

void SettingsActivity::fillCuratorRows(size_t focusIndex)
{
    if (curatorScroll_ == nullptr)
        return;

    auto* column = new brls::Box(brls::Axis::COLUMN);
    rows_.clear();

    if (config_.curators.empty()) {
        column->addView(note("No curator is in the list. General puts the defaults back."));
    } else {
        rows_.reserve(config_.curators.size());
        for (size_t i = 0; i < config_.curators.size(); i++) {
            config::Curator& curator = config_.curators[i];
            const std::string name = curatorName(curator.npub);
            // Keep the name in the file, so the row needs no profile next time.
            if (!name.empty())
                curator.name = name;

            auto* row = name.empty() ? new Row(shortNpub(curator.npub)) : new Row(name, shortNpub(curator.npub));
            row->setValue(curator.on ? "On" : "Off", curator.on ? kOnColor : kOffColor);
            row->setSelect([this, i, row]() { toggleCurator(i, row); });
            row->setRemove([this, i]() { askRemoveCurator(i); });
            rows_.push_back(row);
            column->addView(row);
        }
    }

    curatorScroll_->setContentView(column);

    if (!rows_.empty()) {
        const size_t index = focusIndex < rows_.size() ? focusIndex : rows_.size() - 1;
        brls::Application::giveFocus(rows_[index]);
    }
}

void SettingsActivity::toggleCurator(size_t index, Row* row)
{
    if (index >= config_.curators.size())
        return;

    config::Curator& curator = config_.curators[index];
    curator.on = !curator.on;
    if (row != nullptr)
        row->setValue(curator.on ? "On" : "Off", curator.on ? kOnColor : kOffColor);
    MA_LOG("settings: curator %s is %s", curator.npub.c_str(), curator.on ? "on" : "off");
    save();
}

void SettingsActivity::askRemoveCurator(size_t index)
{
    if (index >= config_.curators.size())
        return;

    const std::string name = curatorName(config_.curators[index].npub);
    const std::string shown = name.empty() ? shortNpub(config_.curators[index].npub) : name;
    auto* dialog = new brls::Dialog("Remove " + shown + "?");
    dialog->addButton("Remove", [this, index]() { removeCurator(index); });
    dialog->addButton("Keep", [] {});
    dialog->open();
}

void SettingsActivity::removeCurator(size_t index)
{
    if (index >= config_.curators.size())
        return;

    MA_LOG("settings: curator %s removed", config_.curators[index].npub.c_str());
    config_.curators.erase(config_.curators.begin() + static_cast<long>(index));
    save();
    fillCuratorRows(index);
}

brls::View* SettingsActivity::createRelaysTab()
{
    forgetTabViews();
    activeTab_ = 2;

    auto* box = tabBox();
    relayNote_ = note("A relay that is off stays in the file. A new list is used at the next start.");
    box->addView(relayNote_);

    relayScroll_ = new brls::ScrollingFrame();
    relayScroll_->setGrow(1.0f);
    relayScroll_->setMarginTop(8.0f);
    box->addView(relayScroll_);

    fillRelayRows(0);
    return box;
}

void SettingsActivity::fillRelayRows(size_t focusIndex)
{
    if (relayScroll_ == nullptr)
        return;

    auto* column = new brls::Box(brls::Axis::COLUMN);
    rows_.clear();

    // The health table of this run: a relay that did not answer says how long it is
    // skipped, and the line above the rows counts them.
    const int64_t healthNow = relayhealth::nowMs();
    const int skipped = relayhealth::shared().skippedCount(healthNow);
    if (relayNote_ != nullptr) {
        if (skipped == 0) {
            relayNote_->setText(
                "A relay that is off stays in the file. A new list is used at the next start.");
        } else {
            relayNote_->setText((skipped == 1 ? std::string("1 relay") : std::to_string(skipped) + " relays")
                + " did not answer and is skipped for a while. The log has the lines.");
        }
    }

    if (config_.relays.empty()) {
        column->addView(note("No relay is in the list. General puts the defaults back."));
    } else {
        rows_.reserve(config_.relays.size());
        for (size_t i = 0; i < config_.relays.size(); i++) {
            const config::Relay& relay = config_.relays[i];
            auto* row = new Row(relay.url, relayhealth::shared().status(relay.url, healthNow));
            row->setValue(relay.on ? "On" : "Off", relay.on ? kOnColor : kOffColor);
            row->setSelect([this, i, row]() { toggleRelay(i, row); });
            row->setRemove([this, i]() { askRemoveRelay(i); });
            rows_.push_back(row);
            column->addView(row);
        }
    }

    // The frame takes one child and deletes the one that was there.
    relayScroll_->setContentView(column);

    if (!rows_.empty()) {
        const size_t index = focusIndex < rows_.size() ? focusIndex : rows_.size() - 1;
        brls::Application::giveFocus(rows_[index]);
    }
}

void SettingsActivity::toggleRelay(size_t index, Row* row)
{
    if (index >= config_.relays.size())
        return;

    config::Relay& relay = config_.relays[index];
    relay.on = !relay.on;
    if (row != nullptr)
        row->setValue(relay.on ? "On" : "Off", relay.on ? kOnColor : kOffColor);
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
    fillRelayRows(index);
}

void SettingsActivity::resetLists()
{
    auto* dialog = new brls::Dialog("Put the default lists back? The relays and the curators of "
                                    "nostr/defaults.cpp come back, and anything you added leaves.");
    dialog->addButton("Reset", [this]() {
        config_ = config::defaults();
        MA_LOG("settings: both lists reset to the defaults");
        save();
        updateCounts();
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

    updateCounts();
    // The relay rows are of the open tab only; this runs from General.
    if (relayScroll_ != nullptr)
        fillRelayRows(0);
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
    updateCounts();
}

void SettingsActivity::setStatus(const std::string& text, bool bad)
{
    if (status_ == nullptr)
        return;
    status_->setText(text);
    status_->setTextColor(bad ? nvgRGBA(255, 170, 150, 255) : nvgRGBA(150, 150, 158, 255));
}

void SettingsActivity::updateCounts()
{
    if (countRelays_ != nullptr)
        countRelays_->setText(relayCountText());
    if (countCurators_ != nullptr)
        countCurators_->setText(curatorCountText());
}

std::string SettingsActivity::relayCountText() const
{
    return std::to_string(config_.relays.size()) + ", "
        + std::to_string(config::countRelaysOn(config_)) + " on";
}

std::string SettingsActivity::curatorCountText() const
{
    return std::to_string(config_.curators.size()) + ", "
        + std::to_string(config::countCuratorsOn(config_)) + " on";
}

void SettingsActivity::switchTab(int step)
{
    if (tabs_ == nullptr)
        return;

    int next = (activeTab_ + step) % 3;
    if (next < 0)
        next += 3;
    // The frame gives the focus to the sidebar item, which builds the tab. Then
    // the focus goes to a row, so a shoulder press never leaves the viewer in
    // the sidebar.
    tabs_->focusTab(next);
    focusFirstRow(0);
}

void SettingsActivity::focusFirstRow(int attempt)
{
    if (rows_.empty())
        return;

    brls::Application::giveFocus(rows_.front());
    if (brls::Application::getCurrentFocus() == rows_.front()) {
        MA_LOG("settings: focus on the first row of tab %d", activeTab_);
        return;
    }

    // The frame that holds the rows sets its content in its first layout, one
    // frame after this screen asks, so the request is made again until it lands.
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

}  // namespace moviearchive
