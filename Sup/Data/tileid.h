#pragma once

// A chat pinned to Start (modern Metro §6.1, "pin to Start" in the chat
// row's menu) is a SecondaryTile named after the chat: its id must be fewer
// than 64 characters of letters, digits, '.' and '_' (the constructor throws
// otherwise), and a JID has '@' and, in groups, '-'. So every other character
// becomes '_'; JIDs differ in their digits, which stay. The tile's launch
// argument is the JID itself (App::Open opens that chat).
//
// Plain C++11, no WinRT.

#include <string>

namespace sup { namespace data {

std::string chatTileId(const std::string &jid);

}} // namespace sup::data
