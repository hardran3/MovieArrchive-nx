#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <borealis.hpp>

#include "core/config.hpp"

namespace moviearchive {

// The Settings screen: which build runs, and the relay list the app fetches with.
// It reads and writes `config.json` itself; the library worker reads the same file
// at the next start. The curator list joins it at the next milestone (`nostr.md`).
class SettingsActivity : public brls::Activity {
public:
    SettingsActivity() = default;
    ~SettingsActivity() override;

    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    // One row of the relay list. It takes the focus and its own A and X, so the
    // screen never has to guess which row the viewer means.
    class RelayRow;

    // Makes the rows again, and puts the focus on `focusIndex` when it can.
    void buildRows(size_t focusIndex);
    void toggleRelay(size_t index);
    void removeRelay(size_t index);
    void askRemoveRelay(size_t index);
    void resetRelays();
    void reloadFromCard();
    // Writes `config.json` and says on the screen what happened.
    void save();
    void setStatus(const std::string& text, bool bad);
    void updateCount();
    // The rows are not in the tree on the first frame, so the focus answers only
    // a frame or two later. Asks again until a row holds it.
    void focusFirstRow(int attempt);

    config::Config config_;
    std::string configError_;
    brls::ScrollingFrame* scrolling_ = nullptr;
    brls::Label* count_ = nullptr;
    brls::Label* status_ = nullptr;
    brls::View* rootView_ = nullptr;
    std::vector<brls::Box*> rows_;
    // False once this screen is gone: a pending focus try must not touch it.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace moviearchive
