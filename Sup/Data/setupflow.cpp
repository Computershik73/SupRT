#include "Data/setupflow.h"

namespace sup { namespace data {

namespace wire = sup::wire;

SetupStep firstStep(bool prefsDone)
{
    return prefsDone ? SetupStep::Signin : SetupStep::Language;
}

std::vector<SetupStep> nextSteps(SetupStep step)
{
    std::vector<SetupStep> next;
    switch (step)
    {
    case SetupStep::Language:
        next.push_back(SetupStep::Notifications);
        next.push_back(SetupStep::Signin);
        break;
    case SetupStep::Notifications:
    case SetupStep::BackgroundInstall:
        next.push_back(SetupStep::Signin);
        break;
    default:
        break;
    }
    return next;
}

int backTarget(SetupStep step, bool offline)
{
    if (offline)
        return -1;
    switch (step)
    {
    case SetupStep::Language: return -1;
    case SetupStep::Notifications: return int(SetupStep::Language);
    case SetupStep::BackgroundInstall:
    case SetupStep::Signin:   return int(SetupStep::Notifications);
    case SetupStep::Qr:
    case SetupStep::Phone:    return int(SetupStep::Signin);
    }
    return -1;
}

const char *coreErrorKey(const std::string &coreError)
{
    // The texts as the core writes them: SupCore/session/policy.cpp (decide),
    // session.cpp (requestPairingCode), host/corehost.cpp (storageErrorText).
    struct Entry { const char *text; const char *key; };
    static const Entry kTable[] = {
        { "Logged out on the phone", "SupLoginUnlinkedPhone" },
        { "WhatsApp refused this account", "SupLoginRefused" },
        { "The session is no longer valid", "SupLoginSessionInvalid" },
        { "The session was opened elsewhere", "SupLoginReplaced" },
        { "Enter the phone number with the country code", "SupLoginPhoneFull" },
        { "storage full", "SupStorageFull" },
        { "storage failed", "SupStorageFailed" },
    };
    for (size_t i = 0; i < sizeof kTable / sizeof kTable[0]; ++i)
        if (coreError == kTable[i].text)
            return kTable[i].key;
    return nullptr;
}

LoginFlow::LoginFlow() : loginSent_(false), qrSeen_(false), offline_(false), replyKey_(nullptr) {}

void LoginFlow::onLoginSent()
{
    loginSent_ = true;
    qrSeen_ = false;
    replyKey_ = nullptr;
    replyRaw_.clear();
}

void LoginFlow::onState(const wire::State &s)
{
    state_ = s;
    if (s.conn == wire::Conn::Pairing && !s.qr.empty())
        qrSeen_ = true;
    if (!s.pairingCode.empty())  // a code came: an older failure no longer applies
    {
        replyKey_ = nullptr;
        replyRaw_.clear();
    }
}

void LoginFlow::onNetwork(bool up)
{
    offline_ = !up;
}

void LoginFlow::onPairingReply(const wire::Reply &r)
{
    if (r.ok())
    {
        replyKey_ = nullptr;
        replyRaw_.clear();
        return;
    }
    replyKey_ = coreErrorKey(r.error);
    replyRaw_ = replyKey_ ? std::string() : r.error;
    if (!replyKey_)
        replyKey_ = "SupLoginCodeFailed";
}

bool LoginFlow::shouldLoginOnEnter() const
{
    return state_.conn == wire::Conn::LoggedOut;
}

LoginView LoginFlow::view() const
{
    LoginView v;
    switch (state_.conn)
    {
    case wire::Conn::Open:
        v.finished = true;
        return v;
    case wire::Conn::Connecting:
        v.waiting = true;
        v.statusKey = "SupLoginConnecting";
        break;
    case wire::Conn::Pairing:
        v.qr = state_.qr;
        v.pairingCode = state_.pairingCode;
        // A code on screen needs no status line: the numbered steps under it
        // say what to do with it (as on Sup for MeeGo).
        if (state_.pairingCode.empty() && state_.qr.empty())
        {
            v.waiting = true;
            v.statusKey = "SupLoginWaitingCode";
        }
        break;
    case wire::Conn::LoggedOut:
        if (!loginSent_)
        {
            v.waiting = true;  // the wizard logs in on entering the step
            break;
        }
        v.tapToRetry = true;
        v.statusKey = qrSeen_ ? "SupLoginCodeExpired" : "SupLoginClosed";
        break;
    case wire::Conn::Offline:
        v.waiting = true;
        v.statusKey = "SupLoginNoServer";
        break;
    }
    if (!state_.error.empty())
    {
        v.statusKey = coreErrorKey(state_.error);
        v.statusRaw = v.statusKey ? std::string() : state_.error;
    }
    if (replyKey_)
    {
        v.statusKey = replyKey_;
        v.statusRaw = replyRaw_;
    }
    return v;
}

}} // namespace sup::data
