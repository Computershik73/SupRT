// The disconnect rules (policy.h). Sup's decide() with what WaCore adds:
// a refused registration backs off and gives up, an expired QR stops while
// nobody looks, a failed Noise handshake is retried a few times.
#include "policy.h"

#include <algorithm>

namespace wacore::policy {

int backoffMs(int failures) {
  if (failures <= 0) return 0;
  return std::min(kMaxBackoffMs, 1'000 << std::min(failures - 1, 6));
}

bool isPaired(const wa::auth::AuthCreds& c) {
  return c.registered || c.account.has_value() || !c.signalIdentities.empty() ||
         (c.me && c.me->lid && !c.me->lid->empty());
}

bool isPairingLeftover(const wa::auth::AuthCreds& c) { return c.me.has_value() && !isPaired(c); }

namespace {

const char* wipeText(int reason) {
  switch (reason) {
    case 401: return "logged out on the phone";
    case 403: return "WhatsApp refused this account";
    default: return "the session is no longer valid";  // 411 multi-device mismatch, 419 unauthorized
  }
}

}  // namespace

Decision decide(const Input& in) {
  Decision d;
  switch (in.reason) {
    case 401:  // removed from the phone's linked devices
    case 403:  // the account (or this client) refused
    case 411:
    case 419:
      d.error = wipeText(in.reason);
      if (in.paired) {
        d.kind = Decision::Wipe;
        return d;
      }
      // A registration turned away (the login a pairing-code leftover sends,
      // or WhatsApp refusing this client or network): nothing of an account
      // to wipe. A new identity, a pause, and after a few refusals in a row
      // the person decides - not a tight loop of handshakes.
      d.resetAuth = true;
      d.counter = Decision::Refusal;
      if (in.refusals + 1 >= kMaxRefusals) {
        d.kind = Decision::Stop;
        return d;
      }
      d.delayMs = backoffMs(in.refusals + 1);
      return d;
    case 440:  // the same session connected from somewhere else: taking it back kicks that one
      d.kind = Decision::Stop;
      d.error = "the session was opened elsewhere";
      return d;
    case 405:  // client version rejected: fetch the current one, retry with the backoff
      d.refetchVersion = true;
      d.delayMs = backoffMs(in.failures + 1);
      d.counter = Decision::Failure;
      d.error = "client version rejected";
      return d;
    case 515:  // restart required, e.g. right after pairing
      return d;
    default:
      break;
  }

  if (in.exit) {
    if (!in.paired && in.reason == 408) {
      // "QR refs attempts ended": nobody scanned this connection's codes.
      // New ones while the app is in front (a few rounds), otherwise wait
      // until it comes to front instead of rotating codes forever.
      d.counter = Decision::QrRound;
      d.error = "QR code expired";
      if (in.foreground && in.qrRounds + 1 < kMaxQrRounds) return d;
      d.kind = Decision::Stop;
      d.softStop = true;
      return d;
    }
    if (in.error.rfind("noise handshake failed", 0) == 0) {
      // Garbage instead of a server hello (a captive portal, a proxy, a bad
      // link). Retrying gives a man in the middle nothing: the server's
      // certificate is checked before anything of ours is sent.
      d.counter = Decision::Handshake;
      if (in.handshakeFailures + 1 >= kMaxHandshakeFailures) {
        // Not a tight loop against it - but not a dead end either: the
        // network changing or the app resuming tries again (a 440 stop is
        // the one that waits for the person only).
        d.kind = Decision::Stop;
        d.networkStop = true;
        return d;
      }
      d.delayMs = backoffMs(in.failures + 1);
      return d;
    }
    // Anything else BaileysCPP ends for good ("error in pairing", ...).
    d.kind = Decision::Stop;
    return d;
  }

  // A dropped connection (428, 408, 500, 503, an exception): back off, 1 s
  // after the first drop, up to a minute.
  d.delayMs = backoffMs(in.failures + 1);
  d.counter = Decision::Failure;
  return d;
}

}  // namespace wacore::policy
