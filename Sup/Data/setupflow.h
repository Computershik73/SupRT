#pragma once

// The setup wizard's decisions (spec §8.3), apart from XAML so the host tests
// cover them: which step a run starts on, where "back" goes, and what the
// QR / phone steps show for each core State and pairing reply. SetupPage only
// renders a LoginView and sends what LoginFlow says.
//
// The core reports errors as Sup's English text (State.error, Reply.error);
// the app translates (spec §9) - coreErrorKey maps each text the core can send
// to a string key. A text with no key is shown as it came.
//
// Plain C++11, no WinRT; UI thread only (no lock).

#include <string>

#include "wire/protocol.h"

namespace sup { namespace data {

// Values are the wizard pivot's item indices. Notifications (background or
// not) comes before Signin: with the background on, signing in already goes
// through supd's core; BackgroundInstall is only on the background's path.
enum class SetupStep { Language = 0, Style = 1, Notifications = 2, BackgroundInstall = 3, Signin = 4, Qr = 5, Phone = 6 };

// Signin once language, style and notifications were chosen (a returning
// user, or a run interrupted after them), else Language.
SetupStep firstStep(bool prefsDone);

// The step "back" leads to, as an index; -1: not handled (the system closes the
// app) - on the first step and on the "no network" layer.
int backTarget(SetupStep step, bool offline);

// The string key for an English error text of the core, nullptr if none.
const char *coreErrorKey(const std::string &coreError);

struct LoginView
{
    LoginView() : waiting(false), tapToRetry(false), finished(false), statusKey(nullptr) {}

    std::string qr;           // the code to draw, "" none
    std::string pairingCode;  // "ABCD-EFGH", "" none
    bool waiting;             // a ring: connecting, no code yet
    bool tapToRetry;          // pairing ended (expired, closed): a tap logs in again
    bool finished;            // conn Open: the wizard ends
    const char *statusKey;    // the status line's key, nullptr none
    std::string statusRaw;    // a core error text with no key, shown as is
};

class LoginFlow
{
public:
    LoginFlow();

    void onLoginSent();  // a Login (or a tap's retry) went to the core
    void onState(const sup::wire::State &s);
    void onNetwork(bool up);
    void onPairingReply(const sup::wire::Reply &r);

    // Entering the QR or phone step: the core is idle, so log in.
    bool shouldLoginOnEnter() const;
    bool offline() const { return offline_; }
    LoginView view() const;

private:
    sup::wire::State state_;
    bool loginSent_;
    bool qrSeen_;              // a QR was shown since the last Login
    bool offline_;
    const char *replyKey_;     // the last failed pairing reply, nullptr none
    std::string replyRaw_;
};

}} // namespace sup::data
