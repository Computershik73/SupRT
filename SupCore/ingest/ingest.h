// baileys events -> store records (spec §2). Runs on baileys' worker, inside the
// event-buffer handler: cheap conversion only, the writer does the SQL.
//
// Chat keys: WhatsApp addresses a person by phone number (…@s.whatsapp.net) or
// by LID (…@lid). One chat per person needs one key: the phone-number JID when
// it can be resolved (the key's alt JID, mappings in the same batch, baileys'
// LID store), else the LID — merged later when a mapping arrives (mergeLid).
#pragma once
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "store/records.h"

namespace wa {
struct WAMessage;
struct EventBatch;
}
namespace proto {
class Message;
}

namespace sup::ingest {

using PnForLid = std::function<std::optional<std::string>(const std::string &lid)>;

class Canon {
public:
    explicit Canon(PnForLid lookup = nullptr) : lookup_(std::move(lookup)) {}
    void learn(const std::string &lid, const std::string &pn);  // mappings seen in this batch
    // Normalized (no device), a LID replaced by its phone-number JID when known.
    std::string jid(const std::string &jid, const std::string &alt = std::string());

private:
    PnForLid lookup_;
    std::map<std::string, std::string> known_;
};

// What a message carries besides its content; also read back from message_raw
// (the schema v5 step). An album arrives as an album message (nothing to show:
// not stored) and its photos / videos, each pointing at it.
struct Extras {
    bool albumParent = false;
    std::string album;     // the album message's id
    std::string waveform;  // a voice message's levels
    std::string quotedId;  // a reply: the quoted message …
    std::string quotedParticipant;  // … its author as sent (not canonical)
    std::string quotedText;         // … its text as a preview shows it
    bool gif = false;      // a video sent as a GIF
};
Extras extras(const proto::Message &top);

// nullopt: not a stored message (protocol messages, reactions, poll votes,
// status updates, undecryptable placeholders, system stubs).
std::optional<store::MsgRec> message(const wa::WAMessage &m, Canon &canon);

// The reactions and receipts WhatsApp keeps inside a history message, for
// `chat` (canonical) -> out.reactions / out.receipts.
void embedded(const wa::WAMessage &m, const std::string &chat, Canon &canon, store::Batch &out);

store::Batch batch(const wa::EventBatch &b, Canon &canon);

} // namespace sup::ingest
