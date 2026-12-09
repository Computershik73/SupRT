#pragma once

// A contact card as WhatsApp sends one (CardSharing, the attach panel's
// "contact"): vCard 3.0 with the name (FN, and N with it whole as the family
// name - WhatsApp's own cards carry no split), each phone number as TEL with
// WhatsApp's waid=<digits> when it is one (so the receiver's "message" works),
// each e-mail as EMAIL. Text values escaped per RFC 6350 (\ , ; and new lines).
//
// Plain C++11, no WinRT.

#include <string>
#include <vector>

namespace sup { namespace data {

// digits[i]: the international digits of phones[i] ("" when not known).
std::string makeVcard(const std::string &name, const std::vector<std::string> &phones,
                      const std::vector<std::string> &digits, const std::vector<std::string> &emails);

}} // namespace sup::data
