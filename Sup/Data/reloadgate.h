#pragma once

// When the main page's "all" tab reads the phone's address book again (spec
// UI §5.2). It reads lazily - the first time the tab shows - and the book may
// change while the app is away, so a resume makes it stale. But the page is
// cached and WP8.1 resumes on every screen unlock: reading thousands of
// contacts then, on another tab, cost seconds and threw away the tab's scroll
// (the final review of plan 2026-10-23-ui216). So a resume reads at once only
// while the tab is on screen; otherwise the next showing does.
//
// Plain C++11, no WinRT: host-tested (tests/tst_data.cpp).

namespace sup { namespace data {

class ReloadGate
{
public:
    ReloadGate() : loaded_(false), stale_(false) {}

    // The tab came on screen: true if the book must be read now (the first
    // time, or stale since a resume).
    bool shown();

    // The app resumed; onScreen: the tab is the one showing. True if the
    // book must be read now.
    bool resumed(bool onScreen);

private:
    bool loaded_;  // read at least once
    bool stale_;   // a resume came while the tab was away
};

}} // namespace sup::data
