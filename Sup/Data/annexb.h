#pragma once

// H.264 access units between the phone's codecs and baileys (voip spec §3.4,
// §3.6). baileys takes and gives Annex B (start codes, SPS/PPS in band before
// an IDR). The phone's encoder behind MediaCapture may hand out the length-
// prefixed form (AVCC) and keep SPS/PPS in the media type
// (MF_MT_MPEG_SEQUENCE_HEADER) instead of in the IDR, and a decoder fed
// through MediaStreamSource wants the picture's size before its first sample:
// the SPS says it. All of it is here, testable on the host.
//
// Plain C++11, no WinRT.

#include <stddef.h>
#include <stdint.h>

#include <vector>

namespace sup { namespace data {

enum NalType { kNalSlice = 1, kNalIdr = 5, kNalSei = 6, kNalSps = 7, kNalPps = 8, kNalAud = 9 };

struct Nal
{
    size_t offset;  // of the NAL header byte, after its start code
    size_t size;    // to the next start code (trailing zeros dropped)
    int type;       // nal_unit_type
};

// The NAL units of an Annex B buffer; none when it has no start code.
std::vector<Nal> annexBNals(const uint8_t *data, size_t size);

// Starts with 00 00 01 or 00 00 00 01.
bool isAnnexB(const uint8_t *data, size_t size);

// 4-byte big-endian lengths -> start codes; false (out untouched) when a
// length runs past the end.
bool avccToAnnexB(const uint8_t *data, size_t size, std::vector<uint8_t> &out);

// An access unit as baileys wants it: Annex B, and an IDR without SPS/PPS gets
// the sequence header's (Annex B or AVCC; may be empty) in front. Returns
// whether it holds an IDR. false and out empty when data is neither form.
bool toSendableAccessUnit(const uint8_t *data, size_t size, const std::vector<uint8_t> &sequenceHeader,
                          std::vector<uint8_t> &out, bool *idr);

// The picture's size from an SPS NAL (its header byte first, emulation
// prevention bytes still in): false when it is not one or is cut short.
bool spsPictureSize(const uint8_t *nal, size_t size, int *width, int *height);

}} // namespace sup::data
