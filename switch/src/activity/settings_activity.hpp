#pragma once

#include <borealis.hpp>

namespace moviearchive {

// The Settings screen. For now it says which build runs, so "did my .nro reach
// the card" is answered on the console and not only in the log. The lists that
// change the app (the curators, the relays, the cache) come here next.
class SettingsActivity : public brls::Activity {
public:
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    brls::View* rootView_ = nullptr;
};

}  // namespace moviearchive
