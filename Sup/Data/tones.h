#pragma once

// The ringback a caller hears while the peer's phone rings (voip plan V2).
// 2.16 played it from its native VoIP engine and its XAP has no file for it,
// so it is made here, in the call's own format (16 kHz mono int16, 60 ms
// frames) and mixed by CallAudio instead of the peer's audio: ETSI's European
// ringback, 425 Hz, 1 s on and 4 s off, at a quarter of full scale.
//
// Plain C++11, no WinRT; one thread at a time.

#include <stdint.h>

namespace sup { namespace data {

class Ringback
{
public:
    Ringback();
    void next(int16_t *frame);  // the next 960 samples

private:
    int64_t _sample;  // since the start, 16 kHz
};

}} // namespace sup::data
