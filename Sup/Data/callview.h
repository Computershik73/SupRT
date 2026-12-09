#pragma once

// What the call screen shows for the core's CallState (voip plan V2), as one
// pure function so every rule is host-tested (tst_chat): which of 2.16's three
// faces (incoming buttons, in-call buttons, ended), the line above the name
// (CallScreenViewModel.StateAndDurationStr: a resw key, or the duration once
// Active), and what sounds - the ring for an incoming call, the ringback while
// the peer's phone rings, the call's audio from Connecting on. The page and
// CallService only act on it.
//
// Plain C++11, no WinRT.

#include <stdint.h>

#include <string>

#include "wire/protocol.h"

namespace sup { namespace data {

enum class CallScreen { Incoming, InCall, Ended };

// The living background's palette (M5 spec §3): Sup's emerald while the call
// is being made or rings, the peer's picture's while it runs, red for a call
// declined, unanswered or broken; an ordinary end keeps what was there.
enum class CallTint { Sup, Photo, Error, Keep };

struct CallView
{
    CallScreen screen;
    std::string labelKey;  // resw key of the line above the name; "" when Active (duration instead)
    std::string duration;  // "m:ss" when Active, else ""
    bool ringtone;         // incoming and ringing: incoming.wav + vibration
    bool ringback;         // outgoing and ringing at the peer: the ringback tone
    bool audio;            // Connecting or Active: CallAudio runs
    CallTint tint;
    bool videoCall;        // either side sends or the call began as video: the video row of tiles
    bool peerCameraOff;    // a video call running while the peer sends no picture
};

CallView callView(const sup::wire::CallState &s, int64_t nowMs);

}} // namespace sup::data
