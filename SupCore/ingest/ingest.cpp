#include "ingest/ingest.h"

#include <algorithm>

#include "utils/media.h"

#include <set>

#include "binary/jid.h"
#include "db/display.h"
#include "db/types.h"
#include "types/events.h"
#include "utils/event_buffer.h"
#include "utils/generics.h"
#include "utils/process_message.h"

namespace sup::ingest {

using wa::binary::isJidStatusBroadcast;
using wa::binary::isLidUser;
using wa::binary::isPnUser;
using wa::binary::jidNormalizedUser;

void Canon::learn(const std::string &lid, const std::string &pn)
{
    if (!lid.empty() && !pn.empty()) known_[jidNormalizedUser(lid)] = jidNormalizedUser(pn);
}

std::string Canon::jid(const std::string &jid, const std::string &alt)
{
    const std::string j = jidNormalizedUser(jid);
    if (!isLidUser(j)) return j;
    if (!alt.empty() && isPnUser(alt)) {
        const std::string pn = jidNormalizedUser(alt);
        known_[j] = pn;
        return pn;
    }
    auto it = known_.find(j);
    if (it != known_.end()) return it->second;
    if (lookup_) {
        if (std::optional<std::string> pn = lookup_(j)) {
            const std::string n = jidNormalizedUser(*pn);
            known_[j] = n;
            return n;
        }
    }
    return j;
}

namespace {

template <class M>
store::MediaRec media(const M &m)
{
    store::MediaRec r;
    r.mime = m.mimetype();
    r.size = static_cast<int64_t>(m.filelength());
    return r;
}

// A header / body / footer message: its text lines, as a photo, video or
// document with that caption when the header is one.
template <class H>
void framed(const H &h, const std::string &title, const std::string &body, const std::string &footer, store::MsgRec &r)
{
    using db::MsgType;
    std::string text;
    for (const std::string *part : {&title, &body, &footer})
        if (!part->empty()) text += (text.empty() ? "" : "\n") + *part;
    r.text = text;
    if (h.has_imagemessage()) {
        r.type = int(MsgType::Image);
        r.media = media(h.imagemessage());
        r.media->width = h.imagemessage().width();
        r.media->height = h.imagemessage().height();
    } else if (h.has_videomessage()) {
        r.type = int(MsgType::Video);
        r.media = media(h.videomessage());
        r.media->width = h.videomessage().width();
        r.media->height = h.videomessage().height();
        r.media->duration = h.videomessage().seconds();
    } else if (h.has_documentmessage()) {
        r.type = int(MsgType::Document);
        r.media = media(h.documentmessage());
        if (r.text.empty()) r.text = h.documentmessage().filename();
    } else {
        r.type = int(text.empty() ? MsgType::Other : MsgType::Text);
    }
}

// Type + the text shown for it (the text itself, a caption, a file name …),
// and the media details.
void content(const proto::Message &c, store::MsgRec &r)
{
    using db::MsgType;
    auto set = [&](MsgType t, const std::string &text) {
        r.type = int(t);
        r.text = text;
    };
    if (c.has_conversation()) set(MsgType::Text, c.conversation());
    else if (c.has_extendedtextmessage()) {
        set(MsgType::Text, c.extendedtextmessage().text());
    } else if (c.has_imagemessage()) {
        const auto &m = c.imagemessage();
        set(MsgType::Image, m.caption());
        r.media = media(m);
        r.media->width = m.width();
        r.media->height = m.height();
    } else if (c.has_videomessage() || c.has_ptvmessage()) {
        const auto &m = c.has_videomessage() ? c.videomessage() : c.ptvmessage();
        set(MsgType::Video, m.caption());
        r.media = media(m);
        r.media->width = m.width();
        r.media->height = m.height();
        r.media->duration = m.seconds();
    } else if (c.has_audiomessage()) {
        const auto &m = c.audiomessage();
        set(m.ptt() ? MsgType::Voice : MsgType::Audio, std::string());
        r.media = media(m);
        r.media->duration = m.seconds();
    } else if (c.has_documentmessage()) {
        const auto &d = c.documentmessage();
        set(MsgType::Document, !d.caption().empty() ? d.caption() : d.filename());
        r.media = media(d);
    } else if (c.has_stickermessage()) {
        const auto &m = c.stickermessage();
        set(MsgType::Sticker, std::string());
        r.media = media(m);
        r.media->width = m.width();
        r.media->height = m.height();
    }
    else if (c.has_locationmessage()) {
        const auto &l = c.locationmessage();
        set(MsgType::Location, !l.name().empty() ? l.name() : l.address());
    } else if (c.has_livelocationmessage()) set(MsgType::Location, c.livelocationmessage().caption());
    else if (c.has_contactmessage()) set(MsgType::Contact, c.contactmessage().displayname());
    else if (c.has_contactsarraymessage()) set(MsgType::Contact, c.contactsarraymessage().displayname());
    else if (c.has_pollcreationmessage()) set(MsgType::Poll, c.pollcreationmessage().name());
    else if (c.has_pollcreationmessagev2()) set(MsgType::Poll, c.pollcreationmessagev2().name());
    else if (c.has_pollcreationmessagev3()) set(MsgType::Poll, c.pollcreationmessagev3().name());
    // Broadcasts (WhatsApp's own), businesses, bots: a header (text, photo,
    // video or document), a body and a footer; answers to their buttons / lists.
    else if (c.has_templatemessage()) {
        const auto &t = c.templatemessage();
        if (t.has_hydratedtemplate() || t.has_hydratedfourrowtemplate()) {
            const auto &h = t.has_hydratedfourrowtemplate() ? t.hydratedfourrowtemplate() : t.hydratedtemplate();
            framed(h, h.hydratedtitletext(), h.hydratedcontenttext(), h.hydratedfootertext(), r);
        } else if (t.has_interactivemessagetemplate()) {
            const auto &i = t.interactivemessagetemplate();
            framed(i.header(), i.header().title(), i.body().text(), i.footer().text(), r);
        } else set(MsgType::Other, std::string());
    } else if (c.has_interactivemessage()) {
        const auto &i = c.interactivemessage();
        framed(i.header(), i.header().title(), i.body().text(), i.footer().text(), r);
    } else if (c.has_buttonsmessage()) {
        const auto &b = c.buttonsmessage();
        framed(b, b.text(), b.contenttext(), b.footertext(), r);
    } else if (c.has_listmessage()) {
        const auto &l = c.listmessage();
        set(MsgType::Text, l.title() + (l.title().empty() || l.description().empty() ? "" : "\n") + l.description());
        if (r.text.empty()) r.type = int(MsgType::Other);
    }
    else if (c.has_buttonsresponsemessage()) set(MsgType::Text, c.buttonsresponsemessage().selecteddisplaytext());
    else if (c.has_templatebuttonreplymessage()) set(MsgType::Text, c.templatebuttonreplymessage().selecteddisplaytext());
    else if (c.has_listresponsemessage()) set(MsgType::Text, c.listresponsemessage().title());
    else if (c.has_interactiveresponsemessage()) set(MsgType::Text, c.interactiveresponsemessage().body().text());
    // Kept from linked devices by the sender (WhatsApp Web says as much).
    else if (c.has_placeholdermessage()) set(MsgType::Text, "Open WhatsApp on your phone to see this message");
    else set(MsgType::Other, std::string());
}

// The context of a message that has one (the quote of a reply).
const proto::ContextInfo *contextOf(const proto::Message &c)
{
#define SUP_CONTEXT(m) \
    if (c.has_##m() && c.m().has_contextinfo()) return &c.m().contextinfo();
    SUP_CONTEXT(extendedtextmessage)
    SUP_CONTEXT(imagemessage)
    SUP_CONTEXT(videomessage)
    SUP_CONTEXT(audiomessage)
    SUP_CONTEXT(documentmessage)
    SUP_CONTEXT(stickermessage)
    SUP_CONTEXT(locationmessage)
    SUP_CONTEXT(contactmessage)
    SUP_CONTEXT(buttonsresponsemessage)
    SUP_CONTEXT(templatebuttonreplymessage)
    SUP_CONTEXT(listresponsemessage)
    SUP_CONTEXT(interactiveresponsemessage)
#undef SUP_CONTEXT
    return nullptr;
}

} // namespace

Extras extras(const proto::Message &top)
{
    Extras x;
    const proto::Message *c = wa::utils::normalizeMessageContent(&top);
    if (!c) return x;
    x.albumParent = c->has_albummessage();
    // The association sits on the outer message (or inside a view-once wrapper).
    for (const proto::Message *m : {&top, c}) {
        const auto &a = m->messagecontextinfo().messageassociation();
        if (a.associationtype() == proto::MessageAssociation::MEDIA_ALBUM && !a.parentmessagekey().id().empty()) {
            x.album = a.parentmessagekey().id();
            break;
        }
    }
    if (c->has_audiomessage()) x.waveform = c->audiomessage().waveform();
    x.gif = c->has_videomessage() && c->videomessage().gifplayback();
    if (const proto::ContextInfo *ci = contextOf(*c); ci && !ci->stanzaid().empty()) {
        x.quotedId = ci->stanzaid();
        x.quotedParticipant = ci->participant();
        if (ci->has_quotedmessage())
            if (const proto::Message *q = wa::utils::normalizeMessageContent(&ci->quotedmessage())) {
                store::MsgRec quoted;
                content(*q, quoted);
                x.quotedText = display::preview(quoted.type, quoted.text, 0);
            }
    }
    return x;
}

namespace {

store::ChatRec chat(const wa::Chat &c, Canon &canon, bool unreadIsDelta)
{
    store::ChatRec r;
    r.jid = canon.jid(c.id());
    if (c.has_name() && !c.name().empty()) r.name = c.name();
    if (c.has_conversationtimestamp()) r.lastTs = static_cast<int64_t>(c.conversationtimestamp()) * 1000;
    if (c.has_unreadcount()) {
        const int32_t v = static_cast<int32_t>(c.unreadcount());  // 0xFFFFFFFF = -1 = marked unread
        if (unreadIsDelta && v > 0) r.unreadAdd = v;
        else r.unread = v;
    }
    if (c.has_archived()) r.archived = c.archived();
    if (c.has_pinned()) r.pinned = c.pinned() != 0;
    if (c.has_muteendtime()) r.mutedUntil = static_cast<int64_t>(c.muteendtime());
    return r;
}

store::ContactRec contact(const wa::Contact &c, Canon &canon)
{
    if (c.lid && c.phoneNumber) canon.learn(*c.lid, *c.phoneNumber);
    if (isLidUser(c.id) && c.phoneNumber) canon.learn(c.id, *c.phoneNumber);
    store::ContactRec r;
    r.jid = canon.jid(c.id, c.phoneNumber.value_or(std::string()));
    if (c.lid) r.lid = jidNormalizedUser(*c.lid);
    else if (isLidUser(c.id)) r.lid = jidNormalizedUser(c.id);
    r.name = c.name ? c.name : c.verifiedName;
    r.notify = c.notify;
    r.avatarChanged = c.imgUrl && (*c.imgUrl == "changed" || *c.imgUrl == "removed");
    return r;
}

bool storedChat(const std::string &jid) { return !jid.empty() && !isJidStatusBroadcast(jid); }
// SupRT: statuses are kept as messages of the status@broadcast chat (the
// app's status page reads them; its chat list leaves the chat out). Sup
// dropped them; WhatsApp's own chats list never names that chat.
bool storedMessageChat(const std::string &jid) { return !jid.empty(); }

} // namespace

namespace {
// Who reacted: us (""), a group participant, or the other side of a 1:1 chat.
std::string reactorOf(const proto::MessageKey &k, Canon &canon)
{
    if (k.fromme()) return std::string();
    return canon.jid(!k.participant().empty() ? k.participant() : k.remotejid());
}

void receiptOf(const std::string &chat, const std::string &waId, const proto::UserReceipt &u, Canon &canon,
               store::Batch &out)
{
    store::ReceiptRec r;
    r.chat = chat;
    r.waId = waId;
    r.contact = canon.jid(u.userjid());
    const int64_t played = u.playedtimestamp(), read = u.readtimestamp(), got = u.receipttimestamp();
    r.status = int(played ? db::MsgStatus::Played : read ? db::MsgStatus::Read : db::MsgStatus::Delivered);
    r.ts = std::max(played, std::max(read, got)) * 1000;
    if (!r.contact.empty() && r.ts > 0) out.receipts.push_back(std::move(r));
}
} // namespace

void embedded(const wa::WAMessage &m, const std::string &chat, Canon &canon, store::Batch &out)
{
    const std::string &waId = m.key.id;
    const proto::WebMessageInfo &info = m.info;
    for (const proto::Reaction &x : info.reactions())
        out.reactions.push_back({chat, waId, reactorOf(x.key(), canon), x.text(), x.sendertimestampms()});
    for (const proto::UserReceipt &u : info.userreceipt()) receiptOf(chat, waId, u, canon, out);
}

std::optional<store::MsgRec> message(const wa::WAMessage &m, Canon &canon)
{
    if (!wa::utils::isRealMessage(m) || m.hasStub()) return std::nullopt;
    const proto::Message *c = wa::utils::normalizeMessageContent(&m.message());
    if (!c) return std::nullopt;

    std::string rawChat;
    try {
        rawChat = wa::utils::getChatId(m.key);
    } catch (const std::exception &) {
        return std::nullopt;
    }
    if (!storedMessageChat(rawChat)) return std::nullopt;

    store::MsgRec r;
    r.chat = canon.jid(rawChat, m.key.remoteJidAlt);
    r.waId = m.key.id;
    r.fromMe = m.key.fromMe;
    if (!r.fromMe) {
        // Live messages carry the author in the key; history ones in WebMessageInfo.participant.
        const std::string &who = !m.key.participant.empty() ? m.key.participant : m.info.participant();
        r.sender = who.empty() ? r.chat : canon.jid(who, m.key.participantAlt);
        if (m.info.has_pushname()) r.pushName = m.info.pushname();
    }
    r.ts = static_cast<int64_t>(m.info.messagetimestamp()) * 1000;
    r.status = static_cast<int>(m.info.status());
    const Extras x = extras(m.message());
    if (x.albumParent) return std::nullopt;
    content(*c, r);
    r.album = x.album;
    r.gif = x.gif;
    r.starred = m.info.starred();
    r.quotedId = x.quotedId;
    r.quotedText = x.quotedText;
    if (!x.quotedParticipant.empty()) r.quotedSender = canon.jid(x.quotedParticipant);
    if (r.media) r.media->waveform = x.waveform;
    r.proto = m.toProto().SerializeAsString();
    return r;
}

store::Batch batch(const wa::EventBatch &b, Canon &canon)
{
    store::Batch out;

    // Mappings first: everything after resolves LIDs with them.
    if (b.historySet)
        for (const auto &[lid, pn] : b.historySet->lidPnMappings) {
            canon.learn(lid, pn);
            out.lidToPn.emplace_back(jidNormalizedUser(lid), jidNormalizedUser(pn));
        }

    auto contacts = [&](const std::vector<wa::Contact> &list) {
        for (const wa::Contact &c : list) {
            store::ContactRec r = contact(c, canon);
            if (r.lid && isPnUser(r.jid)) out.lidToPn.emplace_back(*r.lid, r.jid);
            out.contacts.push_back(std::move(r));
        }
    };
    auto chats = [&](const std::vector<wa::Chat> &list, bool delta) {
        for (const wa::Chat &c : list) {
            // SupRT: the conversation's other jid (history's pnJid / lidJid): a
            // LID-keyed one is the number's chat, a number-keyed one names the
            // LID its receipts come from. Read past, they made a LID chat beside
            // the number's (the phone, 2026-12-09).
            const std::string id = jidNormalizedUser(c.id());
            std::string lid, pn;
            if (isLidUser(id) && c.has_pnjid() && isPnUser(c.pnjid())) lid = id, pn = jidNormalizedUser(c.pnjid());
            else if (isPnUser(id) && c.has_lidjid() && isLidUser(c.lidjid())) lid = jidNormalizedUser(c.lidjid()), pn = id;
            if (!lid.empty()) {
                canon.learn(lid, pn);
                out.lidToPn.emplace_back(lid, pn);
            }
            if (storedChat(c.id())) out.chats.push_back(chat(c, canon, delta));
        }
    };
    auto reactor = [&](const proto::MessageKey &k) { return reactorOf(k, canon); };
    auto receipt = [&](const std::string &chat, const std::string &waId, const proto::UserReceipt &u) {
        receiptOf(chat, waId, u, canon, out);
    };
    auto chatOf = [&](const wa::WAMessageKey &key) -> std::string {
        try {
            const std::string raw = wa::utils::getChatId(key);
            return storedChat(raw) ? canon.jid(raw, key.remoteJidAlt) : std::string();
        } catch (const std::exception &) {
            return std::string();
        }
    };
    auto messages = [&](const std::vector<wa::WAMessage> &list) {
        for (const wa::WAMessage &m : list) {
            if (std::optional<store::MsgRec> r = message(m, canon)) out.messages.push_back(std::move(*r));
            if (m.info.reactions_size() == 0 && m.info.userreceipt_size() == 0) continue;
            // History carries a message's reactions and receipts inside it.
            const std::string chat = chatOf(m.key);
            if (!chat.empty()) embedded(m, chat, canon, out);
        }
    };

    if (b.historySet) {
        contacts(b.historySet->contacts);
        chats(b.historySet->chats, false);
        messages(b.historySet->messages);
    }
    if (b.contactsUpsert) contacts(b.contactsUpsert->contacts);
    if (b.contactsUpdate) contacts(b.contactsUpdate->updates);
    if (b.chatsUpsert) chats(b.chatsUpsert->chats, false);
    if (b.chatsUpdate) chats(b.chatsUpdate->updates, true);
    if (b.messagesUpsert) {
        const size_t first = out.messages.size();
        messages(b.messagesUpsert->messages);
        // Live arrivals ("notify": not history, not re-syncs) may notify.
        if (b.messagesUpsert->type == "notify") {
            std::set<std::string> seen;
            for (size_t i = first; i < out.messages.size(); ++i) {
                const store::MsgRec &r = out.messages[i];
                if (!r.fromMe && seen.insert(r.chat).second) out.notifyChats.push_back(r.chat);
            }
        }
    }
    if (b.chatsUpdate)
        for (const store::ChatRec &c : out.chats)
            if (c.unread && *c.unread == 0) out.readChats.push_back(c.jid);

    if (b.messagesUpdate) {
        for (const wa::WAMessageUpdate &u : b.messagesUpdate->updates) {
            store::MsgUpdate r;
            std::string rawChat;
            try {
                rawChat = wa::utils::getChatId(u.key);
            } catch (const std::exception &) {
                // SupRT: a receipt from our own other device in our own chat has
                // no recipient, so no chat. Ours: the store finds it by its id.
                if (!u.key.fromMe || !u.update.has_status()) continue;
            }
            r.chat = rawChat.empty() ? std::string() : canon.jid(rawChat, u.key.remoteJidAlt);
            r.waId = u.key.id;
            if (u.update.has_status()) r.status = static_cast<int>(u.update.status());
            if (u.update.has_starred()) r.starred = u.update.starred();
            r.revoked = u.messageDeleted;
            if (u.update.has_message() && u.update.message().has_editedmessage()) {
                store::MsgRec edited;
                content(u.update.message().editedmessage().message(), edited);
                r.editedText = edited.text;
            } else if (u.update.has_message() && wa::utils::getMediaContent(u.update.message())) {
                r.message = u.update.message().SerializeAsString();  // media re-uploaded: its new link
            }
            if (r.status || r.revoked || r.editedText || r.starred || !r.message.empty()) out.updates.push_back(std::move(r));
        }
    }
    if (b.messagesReaction)
        for (const wa::MessageReaction &x : b.messagesReaction->reactions) {
            const std::string chat = chatOf(x.key);
            if (!chat.empty())
                out.reactions.push_back({chat, x.key.id, reactor(x.reaction.key()), x.reaction.text(),
                                         x.reaction.sendertimestampms()});
        }
    if (b.messageReceiptUpdate)
        for (const wa::MessageUserReceiptUpdate &u : b.messageReceiptUpdate->updates) {
            const std::string chat = chatOf(u.key);
            if (!chat.empty()) receipt(chat, u.key.id, u.receipt);
        }
    if (b.messagesDelete) {
        if (b.messagesDelete->all && b.messagesDelete->jid) {
            out.deletedChats.push_back(canon.jid(*b.messagesDelete->jid));
        } else {
            for (const wa::WAMessageKey &k : b.messagesDelete->keys) {
                store::MsgUpdate r;
                r.chat = canon.jid(k.remoteJid, k.remoteJidAlt);
                r.waId = k.id;
                r.hidden = true;
                out.updates.push_back(std::move(r));
            }
        }
    }
    if (b.chatsDelete)
        for (const std::string &id : b.chatsDelete->ids) out.deletedChats.push_back(canon.jid(id));
    return out;
}

} // namespace sup::ingest
