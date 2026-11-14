#pragma once

// A number from the phone's address book as the WhatsApp account it may be
// (plan U4, design §5.1): the contact page shows which of a person's numbers
// are on WhatsApp (2.16's ContactInfoPageData asked its own phone-number
// table), and finds the address-book person of a chat. WhatsApp's JIDs are
// the international digits; the book holds numbers as people typed them.
//
// The rule, without libphonenumber: "+" or "00" first - the digits as
// written; otherwise a national number of our own country: our calling code
// (the one our JID begins with) before it, its trunk prefix dropped - a
// leading "0" (most countries), for code 7 a leading "8" too. Fewer than 6
// digits is no phone number (short codes, extensions).
//
// Plain C++11, no WinRT.

#include <set>
#include <string>
#include <vector>

namespace sup { namespace data {

std::string internationalDigits(const std::string &number, const std::string &myJid);
std::string userJid(const std::string &digits);

// A JID without its device: State.me is our device's ("7900:29@s.whatsapp.net"),
// sup.db and the core's profiles name the user ("7900@s.whatsapp.net").
std::string bareJid(const std::string &jid);

// An address-book person is on WhatsApp (the people tab, modern Metro §6.1):
// one of their numbers, read by the rule above, is a JID in knownJids.
bool onWhatsApp(const std::vector<std::string> &numbers, const std::string &myJid, const std::set<std::string> &knownJids);

}} // namespace sup::data
