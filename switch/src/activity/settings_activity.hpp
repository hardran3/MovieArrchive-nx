#pragma once

#include <functional>
#include <map>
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
// same file at the next start. A curator row shows the kind 0 name when the
// library in memory has it, and the start of the npub when it does not.
class SettingsActivity : public brls::Activity {
public:
    // `profiles` is pubkey to kind 0 content, from the library that is already
    // loaded, so this screen needs no parse of the library file.
    explicit SettingsActivity(std::map<std::string, std::string> profiles = {});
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

    // Makes the rows of a list again after a change. The frame deletes the old
    // content, so the old rows go with it.
    void fillRelayRows(size_t focusIndex);
    void fillCuratorRows(size_t focusIndex);

    void toggleRelay(size_t index, Row* row);
    void askRemoveRelay(size_t index);
    void removeRelay(size_t index);

    void toggleCurator(size_t index, Row* row);
    void askRemoveCurator(size_t index);
    void removeCurator(size_t index);
    // The kind 0 name of a curator, empty when the library does not know it.
    std::string curatorName(const std::string& npub);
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
    brls::ScrollingFrame* curatorScroll_ = nullptr;
    // The line above the relay rows: it counts the relays that are skipped.
    brls::Label* relayNote_ = nullptr;
    brls::Label* countRelays_ = nullptr;
    brls::Label* countCurators_ = nullptr;
    std::vector<brls::Box*> rows_;

    int activeTab_ = 0;  // 0 General, 1 Curators, 2 Relays
    // pubkey to kind 0 content, from the library in memory.
    std::map<std::string, std::string> profiles_;
    // npub to name, so a profile is read once.
    std::map<std::string, std::string> names_;

    // False once this screen is gone: a pending focus try must not touch it.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace moviearchive
