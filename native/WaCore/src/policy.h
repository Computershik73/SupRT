// What the connection loop does when a connection ends, as pure functions
// (ported from Sup's src/core/session/policy.{h,cpp}), so the rules are
// unit-tested apart from the network (native/tests/wacore_session_tests.cpp).
//
// Client::run() feeds every close through decide() and acts on the answer:
//   Reconnect  after delayMs ("waiting" while it waits, nothing when 0);
//   Stop       "closed" until the person asks again (wa_client_reconnect_now);
//              a soft stop (an expired QR nobody looked at) also ends when the
//              app comes to front, a network stop (handshakes that kept
//              failing: a proxy or a portal in the way) when the network
//              comes back or the app resumes (wa_client_network_up);
//   Wipe       the paired session is gone: auth, store and media are wiped,
//              "logged_out", then fresh QR codes.
// resetAuth (with Reconnect or Stop) gives a registration that WhatsApp turned
// away a new identity; the store keeps nothing of an unlinked account.
//
// "Paired" is creds.registered (set by pair-success), not creds.me: a
// pairing-code request writes creds.me before anything is paired
// (BaileysCPP requestPairingCode), and a creds.me without a pairing turns
// the next connection into a login for an account that was never linked.
#pragma once

#include <string>

#include "auth/creds.h"

namespace wacore::policy {

// Consecutive refusals, QR rounds and handshake failures before the loop
// waits for the person instead of trying again.
constexpr int kMaxRefusals = 3;
constexpr int kMaxQrRounds = 3;
constexpr int kMaxHandshakeFailures = 5;
// The longest pause between two attempts.
constexpr int kMaxBackoffMs = 60'000;

// Reconnect delay after `failures` consecutive failures: 0, 1 s, 2 s, 4 s ... 60 s.
int backoffMs(int failures);

// Linked to a phone: pair-success happened (registered, the ADV account, our
// Signal identity) or a login succeeded (only a paired session learns its LID).
bool isPaired(const wa::auth::AuthCreds& creds);
// creds.me without a pairing: what an unfinished pairing-code attempt leaves.
bool isPairingLeftover(const wa::auth::AuthCreds& creds);

// One ended connection, and the counters before it.
struct Input {
  int reason = 0;             // the disconnect code (0: none, an exception)
  bool exit = false;          // BaileysCPP said NextAction::Exit
  std::string error;          // the close's error text
  bool paired = false;        // isPaired() after the close
  bool foreground = true;     // the app is in front (someone may look at the QR)
  int failures = 0;           // closes in a row without reaching WhatsApp
  int qrRounds = 0;           // expired QR rounds in a row
  int refusals = 0;           // wipe codes in a row on a connection that was never paired
  int handshakeFailures = 0;  // failed Noise handshakes in a row
};

struct Decision {
  enum Kind { Reconnect, Stop, Wipe };
  // Which counter this close adds one to (Client::run keeps them).
  enum Counter { None, Failure, QrRound, Refusal, Handshake };

  Kind kind = Reconnect;
  int delayMs = 0;
  bool refetchVersion = false;  // WhatsApp rejected our client version (405)
  bool resetAuth = false;       // a new registration identity (store kept)
  bool softStop = false;        // Stop that the app coming to front ends
  bool networkStop = false;     // Stop that the network coming back (or a resume) ends
  Counter counter = None;
  std::string error;            // for the state event; empty: the close's own error
};

Decision decide(const Input& in);

}  // namespace wacore::policy
