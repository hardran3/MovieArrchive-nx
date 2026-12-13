#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <borealis.hpp>

#include "core/config.hpp"

namespace moviearchive {

// The Settings screen: three tabs, `General`, `Curators` and `Relays`, on a
// brls::TabFrame with the names in a sidebar. Only the open tab is in memory, so
// the two lists never draw at once. Home opens this screen with Y.
//
// The screen reads and writes `config.json` itself; the library worker reads the
// same file at the next start. The curator rows come at the next milestone
// (`nostr.md`).
class SettingsActivity : public brls::Activity {
public:
    SettingsActivity() = default;
    ~SettingsActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    // One line of a tab: a name, an optional value on the right, and the buttons
    // it answers. A row with no button takes no focus, so the focus only lands
    // where something can happen.
    class Row;

    brls::View* createGeneralTab();
    brls::View* createCuratorsTab();
    brls::View* createRelaysTab();

    // Makes the relay rows again after a change. The frame deletes the old
    // content, so the old rows go with it.
    void fillRelayRows(size_t focusIndex);
    void toggleRelay(size_t index, Row* row);
    void askRemoveRelay(size_t index);
    void removeRelay(size_t index);
    void resetLists();
    void reloadFromCard();
    void save();
    void setStatus(const std::string& text, bool bad);
    void updateCounts();
    void switchTab(int step);
    // The rows are not in the tree on the first frame, so the focus answers only
    // a frame or two later. Asks again until a row holds it.
    void focusFirstRow(int attempt);
    // The frame frees the tab that is left, so its pointers go at once.
    void forgetTabViews();

    std::string relayCountText() const;
    std::string curatorCountText() const;

    config::Config config_;
    std::string configError_;
    brls::TabFrame* tabs_ = nullptr;
    brls::Label* status_ = nullptr;
    brls::View* rootView_ = nullptr;

    // The views of the open tab only. brls::TabFrame deletes the others.
    brls::ScrollingFrame* relayScroll_ = nullptr;
    brls::Label* countRelays_ = nullptr;
    brls::Label* countCurators_ = nullptr;
    std::vector<brls::Box*> rows_;

    int activeTab_ = 0;  // 0 General, 1 Curators, 2 Relays
    // False once this screen is gone: a pending focus try must not touch it.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace moviearchive
