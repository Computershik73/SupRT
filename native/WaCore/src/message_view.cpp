#include "message_view.h"

#include "utils/generics.h"

#include <cstdio>
#include <string_view>
#include <utility>

namespace wacore {

namespace {

using google::protobuf::FieldDescriptor;

const proto::Message_FutureProofMessage* envelope(const proto::Message& m) {
  if (m.has_ephemeralmessage()) return &m.ephemeralmessage();
  if (m.has_viewoncemessage()) return &m.viewoncemessage();
  if (m.has_viewoncemessagev2()) return &m.viewoncemessagev2();
  if (m.has_viewoncemessagev2extension()) return &m.viewoncemessagev2extension();
  if (m.has_documentwithcaptionmessage()) return &m.documentwithcaptionmessage();
  if (m.has_editedmessage()) return &m.editedmessage();
  if (m.has_lottiestickermessage()) return &m.lottiestickermessage();
  if (m.has_groupmentionedmessage()) return &m.groupmentionedmessage();
  if (m.has_botinvokemessage()) return &m.botinvokemessage();
  if (m.has_associatedchildmessage()) return &m.associatedchildmessage();
  return nullptr;
}

bool isViewOnceEnvelope(const proto::Message& m) {
  return m.has_viewoncemessage() || m.has_viewoncemessagev2() || m.has_viewoncemessagev2extension();
}

std::string durationText(uint32_t seconds) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%u:%02u", seconds / 60, seconds % 60);
  return buf;
}

std::string pollName(const proto::Message& c) {
  if (c.has_pollcreationmessage()) return c.pollcreationmessage().name();
  if (c.has_pollcreationmessagev2()) return c.pollcreationmessagev2().name();
  if (c.has_pollcreationmessagev3()) return c.pollcreationmessagev3().name();
  if (c.has_pollcreationmessagev5()) return c.pollcreationmessagev5().name();
  return {};
}

const proto::Message_PollCreationMessage* pollOf(const proto::Message& c) {
  if (c.has_pollcreationmessage()) return &c.pollcreationmessage();
  if (c.has_pollcreationmessagev2()) return &c.pollcreationmessagev2();
  if (c.has_pollcreationmessagev3()) return &c.pollcreationmessagev3();
  if (c.has_pollcreationmessagev5()) return &c.pollcreationmessagev5();
  return nullptr;
}

// ------------------------------------------------ framed messages (Sup's port)
//
// WhatsApp's own broadcasts (security notices with a video), businesses and
// bots send a header (a title, or a photo, video or document), a body and a
// footer: templates (hydrated, hydrated four-row, interactive), interactive
// messages and buttons messages. Shown as their text lines, as a photo, video
// or document with that caption when the header is one (Sup ingest.cpp
// framed() and content()).

// The header's text lines joined, and the kind its media makes it.
template <class H>
void framed(const H& h, const std::string& title, const std::string& body, const std::string& footer,
            std::string& k, std::string& text) {
  text.clear();
  for (const std::string* part : {&title, &body, &footer})
    if (!part->empty()) text += (text.empty() ? "" : "\n") + *part;
  if (h.has_imagemessage()) {
    k = kind::Image;
  } else if (h.has_videomessage()) {
    k = h.videomessage().gifplayback() ? kind::Gif : kind::Video;
  } else if (h.has_documentmessage()) {
    k = kind::Document;
    if (text.empty()) text = h.documentmessage().filename();
  } else {
    k = text.empty() ? kind::Unsupported : kind::Text;
  }
}

// The template's header holder (the four-row one when it has it).
const proto::Message_TemplateMessage_HydratedFourRowTemplate* hydratedOf(const proto::Message_TemplateMessage& t) {
  if (t.has_hydratedfourrowtemplate()) return &t.hydratedfourrowtemplate();
  if (t.has_hydratedtemplate()) return &t.hydratedtemplate();
  return nullptr;
}

// Copies the header's media into `storage` as a message of its own.
template <class H>
const proto::Message* headerMedia(const H& h, proto::Message& storage) {
  storage.Clear();
  if (h.has_imagemessage()) *storage.mutable_imagemessage() = h.imagemessage();
  else if (h.has_videomessage()) *storage.mutable_videomessage() = h.videomessage();
  else if (h.has_documentmessage()) *storage.mutable_documentmessage() = h.documentmessage();
  else return nullptr;
  return &storage;
}

}  // namespace

const proto::Message* headerMediaOf(const proto::Message& c, proto::Message& storage) {
  if (c.has_templatemessage()) {
    const auto& t = c.templatemessage();
    if (const auto* h = hydratedOf(t)) return headerMedia(*h, storage);
    if (t.has_interactivemessagetemplate()) return headerMedia(t.interactivemessagetemplate().header(), storage);
    return nullptr;
  }
  if (c.has_interactivemessage()) return headerMedia(c.interactivemessage().header(), storage);
  if (c.has_buttonsmessage()) return headerMedia(c.buttonsmessage(), storage);
  return nullptr;
}

std::string albumOf(const proto::Message& raw) {
  // The association sits on the outer message, or inside a wrapper (view
  // once, ephemeral, associated child): every level is looked at.
  const proto::Message* m = &raw;
  for (int i = 0; m && i < 7; i++) {
    if (m->has_messagecontextinfo()) {
      const auto& a = m->messagecontextinfo().messageassociation();
      if (a.associationtype() == proto::MessageAssociation_AssociationType_MEDIA_ALBUM &&
          !a.parentmessagekey().id().empty())
        return a.parentmessagekey().id();
    }
    const proto::Message_FutureProofMessage* inner = envelope(*m);
    m = inner ? &inner->message() : nullptr;
  }
  return {};
}

bool isAlbumParent(const proto::Message& raw) {
  proto::Message storage;
  const proto::Message* c = unwrapContent(&raw, storage);
  return raw.has_albummessage() || (c && c->has_albummessage());
}

const proto::Message* unwrapContent(const proto::Message* content, proto::Message& storage) {
  (void)storage;
  for (int i = 0; content && i < 6; i++) {
    const proto::Message_FutureProofMessage* inner = envelope(*content);
    if (!inner) break;
    content = &inner->message();
  }
  return content;
}

const proto::ContextInfo* contextInfoOf(const proto::Message& content) {
  // Every content type keeps its ContextInfo in a field of that name: find
  // the set sub-message that has one instead of listing forty types.
  std::vector<const FieldDescriptor*> fields;
  content.GetReflection()->ListFields(content, &fields);
  for (const FieldDescriptor* f : fields) {
    if (f->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE || f->is_repeated()) continue;
    const google::protobuf::Message& sub = content.GetReflection()->GetMessage(content, f);
    const FieldDescriptor* ci = sub.GetDescriptor()->FindFieldByName("contextInfo");
    if (!ci || ci->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE) continue;
    if (!sub.GetReflection()->HasField(sub, ci)) continue;
    return static_cast<const proto::ContextInfo*>(&sub.GetReflection()->GetMessage(sub, ci));
  }
  return nullptr;
}

void describeContent(const proto::Message* c, std::string& k, std::string& text) {
  k.clear();
  text.clear();
  if (!c) return;
  if (c->has_conversation()) {
    k = kind::Text;
    text = c->conversation();
  } else if (c->has_extendedtextmessage()) {
    k = kind::Text;
    text = c->extendedtextmessage().text();
  } else if (c->has_imagemessage()) {
    k = kind::Image;
    text = c->imagemessage().caption();
  } else if (c->has_ptvmessage()) {
    k = kind::RoundVideo;
  } else if (c->has_videomessage()) {
    k = c->videomessage().gifplayback() ? kind::Gif : kind::Video;
    text = c->videomessage().caption();
  } else if (c->has_audiomessage()) {
    k = c->audiomessage().ptt() ? kind::Voice : kind::Audio;
  } else if (c->has_documentmessage()) {
    k = kind::Document;
    text = c->documentmessage().caption();
    if (text.empty()) text = c->documentmessage().filename();
  } else if (c->has_stickermessage()) {
    k = kind::Sticker;
  } else if (c->has_locationmessage()) {
    k = kind::Location;
    text = c->locationmessage().name();
  } else if (c->has_livelocationmessage()) {
    k = kind::LiveLocation;
    text = c->livelocationmessage().caption();
  } else if (c->has_contactmessage()) {
    k = kind::Contact;
    text = c->contactmessage().displayname();
  } else if (c->has_contactsarraymessage()) {
    k = kind::Contact;
    text = c->contactsarraymessage().displayname();
  } else if (pollOf(*c)) {
    k = kind::Poll;
    text = pollName(*c);
  } else if (c->has_eventmessage()) {
    k = kind::Event;
    text = c->eventmessage().name();
  } else if (c->has_groupinvitemessage()) {
    k = kind::GroupInvite;
    text = c->groupinvitemessage().groupname();
  } else if (c->has_calllogmesssage()) {
    k = kind::CallLog;
  } else if (c->has_templatemessage()) {
    // Header, body and footer; a media header makes it a photo, video or
    // document (framed(), Sup ingest.cpp content()).
    const auto& t = c->templatemessage();
    if (const auto* h = hydratedOf(t)) {
      framed(*h, h->hydratedtitletext(), h->hydratedcontenttext(), h->hydratedfootertext(), k, text);
    } else if (t.has_interactivemessagetemplate()) {
      const auto& i = t.interactivemessagetemplate();
      framed(i.header(), i.header().title(), i.body().text(), i.footer().text(), k, text);
    } else {
      k = kind::Unsupported;
    }
  } else if (c->has_interactivemessage()) {
    const auto& i = c->interactivemessage();
    framed(i.header(), i.header().title(), i.body().text(), i.footer().text(), k, text);
  } else if (c->has_buttonsmessage()) {
    const auto& b = c->buttonsmessage();
    framed(b, b.text(), b.contenttext(), b.footertext(), k, text);
  } else if (c->has_listmessage()) {
    const auto& l = c->listmessage();
    text = l.title() + (l.title().empty() || l.description().empty() ? "" : "\n") + l.description();
    k = text.empty() ? kind::Unsupported : kind::Text;
  } else if (c->has_interactiveresponsemessage()) {
    k = kind::Text;
    text = c->interactiveresponsemessage().body().text();
  } else if (c->has_placeholdermessage()) {
    k = kind::Placeholder;
  } else if (c->has_buttonsresponsemessage()) {
    k = kind::Text;
    text = c->buttonsresponsemessage().selecteddisplaytext();
  } else if (c->has_listresponsemessage()) {
    k = kind::Text;
    text = c->listresponsemessage().title();
  } else if (c->has_templatebuttonreplymessage()) {
    k = kind::Text;
    text = c->templatebuttonreplymessage().selecteddisplaytext();
  } else {
    k = kind::Unsupported;
  }
}

bool isDisplayable(const wa::WAMessage& msg) {
  if (msg.hasStub()) {
    // Stubs that only carry protocol state (ciphertext placeholders and the
    // like) are dropped; group/call changes are shown as system lines.
    const int stub = msg.info.messagestubtype();
    return stub != proto::WebMessageInfo_StubType_CIPHERTEXT;
  }
  if (!msg.hasMessage()) return false;
  proto::Message storage;
  const proto::Message* c = unwrapContent(&msg.message(), storage);
  if (!c) return false;
  if (c->has_protocolmessage() || c->has_reactionmessage() || c->has_encreactionmessage() ||
      c->has_pollupdatemessage())
    return false;
  // An album message has nothing to show: its photos and videos come as
  // messages of their own (Sup ingest.cpp: albumParent is not stored).
  if (isAlbumParent(msg.message())) return false;
  std::string k, t;
  describeContent(c, k, t);
  if (k == kind::Unsupported) {
    // Only transport parts (sender-key distribution, message secret, keep in
    // chat, pin, ...) -> not a message of its own.
    std::vector<const FieldDescriptor*> fields;
    c->GetReflection()->ListFields(*c, &fields);
    for (const FieldDescriptor* f : fields) {
      const std::string& n = f->name();
      if (n == "senderKeyDistributionMessage" || n == "messageContextInfo" ||
          n == "fastRatchetKeySenderKeyDistributionMessage" || n == "keepInChatMessage" ||
          n == "pinInChatMessage" || n == "encEventResponseMessage" || n == "encCommentMessage" ||
          n == "stickerSyncRmrMessage" || n == "deviceSentMessage" || n == "messageHistoryNotice")
        continue;
      return true;  // something we cannot render: show it as "unsupported"
    }
    return false;
  }
  return true;
}

MessageRow makeRow(const wa::WAMessage& msg, const std::string& chat, const std::string& sender) {
  MessageRow r;
  r.chat = chat;
  r.id = msg.key.id;
  r.fromMe = msg.key.fromMe;
  r.sender = msg.key.fromMe ? std::string() : sender;
  r.pushName = msg.info.pushname();
  r.ts = static_cast<int64_t>(msg.info.messagetimestamp());
  r.status = msg.info.has_status() ? static_cast<int>(msg.info.status()) : (msg.key.fromMe ? 1 : 0);
  r.starred = msg.info.starred();
  r.proto = msg.toProto().SerializeAsString();

  if (msg.hasStub()) {
    r.kind = kind::System;
    Json j;
    j.obj().kv("stub", static_cast<int64_t>(msg.info.messagestubtype())).key("params").arr();
    for (const auto& p : msg.info.messagestubparameters()) j.str(p);
    j.end().end();
    r.extraJson = j.take();
    if (msg.info.messagestubtype() == proto::WebMessageInfo_StubType_REVOKE) r.kind = kind::Deleted;
    return r;
  }

  if (!msg.hasMessage()) {
    r.kind = kind::Unsupported;
    return r;
  }

  const proto::Message& raw = msg.message();
  r.viewOnce = isViewOnceEnvelope(raw) ||
               (raw.has_ephemeralmessage() && isViewOnceEnvelope(raw.ephemeralmessage().message()));
  proto::Message storage;
  const proto::Message* c = unwrapContent(&raw, storage);
  if (!c) {
    r.kind = kind::Unsupported;
    return r;
  }
  describeContent(c, r.kind, r.text);
  r.album = albumOf(raw);
  // A template / buttons / interactive message with a photo, video or
  // document header: its media details come from the header (below).
  proto::Message headerStorage;
  const proto::Message* header = headerMediaOf(*c, headerStorage);

  if (const proto::ContextInfo* ci = contextInfoOf(*c)) {
    r.forwarded = ci->isforwarded();
    if (!ci->stanzaid().empty()) {
      r.quotedId = ci->stanzaid();
      r.quotedSender = ci->participant();
      if (ci->has_quotedmessage()) {
        proto::Message qs;
        describeContent(unwrapContent(&ci->quotedmessage(), qs), r.quotedKind, r.quotedText);
      }
    }
    if (ci->mentionedjid_size() > 0) {
      Json j;
      j.arr();
      for (const auto& m : ci->mentionedjid()) j.str(m);
      j.end();
      r.mentionsJson = j.take();
    }
  }

  if (header) c = header;
  if (c->has_imagemessage()) {
    const auto& m = c->imagemessage();
    r.mime = m.mimetype();
    r.width = m.width();
    r.height = m.height();
    r.size = m.filelength();
    r.thumb.assign(m.jpegthumbnail().begin(), m.jpegthumbnail().end());
  } else if (c->has_videomessage() || c->has_ptvmessage()) {
    const auto& m = c->has_ptvmessage() ? c->ptvmessage() : c->videomessage();
    r.mime = m.mimetype();
    r.width = m.width();
    r.height = m.height();
    r.seconds = m.seconds();
    r.size = m.filelength();
    r.thumb.assign(m.jpegthumbnail().begin(), m.jpegthumbnail().end());
  } else if (c->has_audiomessage()) {
    const auto& m = c->audiomessage();
    r.mime = m.mimetype();
    r.seconds = m.seconds();
    r.size = m.filelength();
    r.waveform.assign(m.waveform().begin(), m.waveform().end());
  } else if (c->has_documentmessage()) {
    const auto& m = c->documentmessage();
    r.mime = m.mimetype();
    r.size = m.filelength();
    r.fileName = m.filename().empty() ? m.title() : m.filename();
    r.thumb.assign(m.jpegthumbnail().begin(), m.jpegthumbnail().end());
    if (m.pagecount()) r.seconds = m.pagecount();  // pages, shown as such for documents
  } else if (c->has_stickermessage()) {
    const auto& m = c->stickermessage();
    r.mime = m.mimetype();
    r.width = m.width();
    r.height = m.height();
    r.size = m.filelength();
    r.animated = m.isanimated();
    r.lottie = m.islottie() || raw.has_lottiestickermessage() ||
               (raw.has_ephemeralmessage() && raw.ephemeralmessage().message().has_lottiestickermessage());
    r.thumb.assign(m.pngthumbnail().begin(), m.pngthumbnail().end());
  } else if (c->has_locationmessage() || c->has_livelocationmessage()) {
    Json j;
    if (c->has_locationmessage()) {
      const auto& m = c->locationmessage();
      j.obj().key("lat").real(m.degreeslatitude()).key("lon").real(m.degreeslongitude());
      j.opt("name", m.name()).opt("address", m.address()).opt("url", m.url()).end();
      r.thumb.assign(m.jpegthumbnail().begin(), m.jpegthumbnail().end());
    } else {
      const auto& m = c->livelocationmessage();
      j.obj().key("lat").real(m.degreeslatitude()).key("lon").real(m.degreeslongitude()).kvb("live", true).end();
      r.thumb.assign(m.jpegthumbnail().begin(), m.jpegthumbnail().end());
    }
    r.extraJson = j.take();
  } else if (c->has_contactmessage() || c->has_contactsarraymessage()) {
    Json j;
    j.arr();
    auto card = [&](const proto::Message_ContactMessage& m) {
      j.obj().kv("name", m.displayname()).kv("vcard", m.vcard()).end();
    };
    if (c->has_contactmessage()) card(c->contactmessage());
    else
      for (const auto& m : c->contactsarraymessage().contacts()) card(m);
    j.end();
    r.extraJson = j.take();
  } else if (const auto* poll = pollOf(*c)) {
    Json j;
    j.obj().kv("selectable", static_cast<int64_t>(poll->selectableoptionscount())).key("options").arr();
    for (const auto& o : poll->options()) j.str(o.optionname());
    j.end().end();
    r.extraJson = j.take();
  } else if (c->has_calllogmesssage()) {
    const auto& m = c->calllogmesssage();
    Json j;
    j.obj().kvb("video", m.isvideo()).kv("outcome", static_cast<int64_t>(m.calloutcome()))
        .kv("seconds", static_cast<int64_t>(m.durationsecs())).end();
    r.extraJson = j.take();
  }
  return r;
}

std::string previewOf(const MessageRow& r) {
  auto with = [&](const char* label) { return r.text.empty() ? std::string(label) : std::string(label) + " " + r.text; };
  if (r.kind == kind::Text) return r.text;
  if (r.kind == kind::Image) return with("\xF0\x9F\x93\xB7");  // camera
  if (r.kind == kind::Video) return with("\xF0\x9F\x8E\xA5");  // film camera
  if (r.kind == kind::Gif) return with("GIF");
  if (r.kind == kind::RoundVideo) return "\xF0\x9F\x93\xB9 " + durationText(r.seconds);
  if (r.kind == kind::Voice) return "\xF0\x9F\x8E\xA4 " + durationText(r.seconds);
  if (r.kind == kind::Audio) return "\xF0\x9F\x8E\xB5 " + durationText(r.seconds);
  if (r.kind == kind::Document) return "\xF0\x9F\x93\x84 " + (r.fileName.empty() ? r.text : r.fileName);
  if (r.kind == kind::Sticker) return "\xF0\x9F\x92\x9F";  // heart decoration
  if (r.kind == kind::Location || r.kind == kind::LiveLocation) return with("\xF0\x9F\x93\x8D");
  if (r.kind == kind::Contact) return with("\xF0\x9F\x91\xA4");
  if (r.kind == kind::Poll) return with("\xF0\x9F\x93\x8A");
  if (r.kind == kind::Event) return with("\xF0\x9F\x93\x85");
  if (r.kind == kind::CallLog) return "\xF0\x9F\x93\x9E";
  if (r.kind == kind::GroupInvite) return with("\xF0\x9F\x91\xA5");
  return r.text;  // system / deleted / unsupported: the app renders these itself
}

// ------------------------------------------------------- media file names

namespace {

std::string asciiLower(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

std::string_view trimmed(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

// What Windows runs, installs or follows when such a file is opened.
bool runsWhenOpened(std::string_view ext) {
  static constexpr std::string_view kRun[] = {
      "exe", "com", "bat", "cmd", "scr", "pif", "cpl", "msi", "msp", "mst", "msc", "lnk", "url",
      "scf", "ps1", "psm1", "psd1", "vb", "vbs", "vbe", "js", "jse", "ws", "wsf", "wsc", "wsh",
      "hta", "reg", "inf", "jar", "dll", "sys", "ocx", "drv", "chm", "hlp", "gadget", "application",
      "xbap", "shb", "shs", "xll", "website", "appref"};
  for (std::string_view r : kRun)
    if (ext == r) return true;
  return false;
}

// [a-z0-9]{1,10} and nothing that runs: the only extensions that come from
// the sender's data.
bool usableExtension(std::string_view ext) {
  if (ext.empty() || ext.size() > 10) return false;
  for (char c : ext)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
  return !runsWhenOpened(ext);
}

const char* knownMimeExtension(std::string_view mime) {
  static constexpr std::pair<std::string_view, const char*> kKnown[] = {
      {"image/jpeg", ".jpg"},
      {"image/jpg", ".jpg"},
      {"image/pjpeg", ".jpg"},
      {"image/png", ".png"},
      {"image/webp", ".webp"},
      {"image/gif", ".gif"},
      {"image/bmp", ".bmp"},
      {"image/heic", ".heic"},
      {"image/heif", ".heif"},
      {"video/mp4", ".mp4"},
      {"video/3gpp", ".3gp"},
      {"video/3gpp2", ".3g2"},
      {"video/quicktime", ".mov"},
      {"video/x-matroska", ".mkv"},
      {"video/x-msvideo", ".avi"},
      {"video/x-ms-wmv", ".wmv"},
      {"video/webm", ".webm"},
      {"audio/ogg", ".ogg"},
      {"audio/opus", ".opus"},
      {"audio/mpeg", ".mp3"},
      {"audio/mp3", ".mp3"},
      {"audio/mp4", ".m4a"},
      {"audio/m4a", ".m4a"},
      {"audio/x-m4a", ".m4a"},
      {"audio/aac", ".aac"},
      {"audio/amr", ".amr"},
      {"audio/wav", ".wav"},
      {"audio/wave", ".wav"},
      {"audio/x-wav", ".wav"},
      {"audio/flac", ".flac"},
      {"audio/x-flac", ".flac"},
      {"audio/x-ms-wma", ".wma"},
      {"application/pdf", ".pdf"},
      {"application/zip", ".zip"},
      {"application/x-zip-compressed", ".zip"},
      {"application/x-rar-compressed", ".rar"},
      {"application/vnd.rar", ".rar"},
      {"application/x-7z-compressed", ".7z"},
      {"application/msword", ".doc"},
      {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", ".docx"},
      {"application/vnd.ms-excel", ".xls"},
      {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", ".xlsx"},
      {"application/vnd.ms-powerpoint", ".ppt"},
      {"application/vnd.openxmlformats-officedocument.presentationml.presentation", ".pptx"},
      {"application/vnd.android.package-archive", ".apk"},
      {"application/rtf", ".rtf"},
      {"text/plain", ".txt"},
      {"text/csv", ".csv"},
  };
  for (const auto& [m, ext] : kKnown)
    if (mime == m) return ext;
  return nullptr;
}

}  // namespace

std::string mediaExtension(std::string_view kindName, bool lottie, std::string_view mimetype,
                           std::string_view fileName) {
  if (kindName == kind::Sticker) return lottie ? ".was" : ".webp";
  if (kindName == kind::Voice) return ".ogg";

  // The mimetype: "type/subtype; parameters", subtype maybe "+suffix".
  const std::string mime = asciiLower(trimmed(mimetype.substr(0, mimetype.find(';'))));
  if (const char* known = knownMimeExtension(mime)) return known;
  if (const size_t slash = mime.find('/'); slash != std::string::npos) {
    std::string_view sub = std::string_view(mime).substr(slash + 1);
    sub = sub.substr(0, sub.find('+'));
    if (usableExtension(sub)) return "." + std::string(sub);
  }

  // The sender's file name: what follows its last dot.
  if (const size_t dot = fileName.rfind('.'); dot != std::string_view::npos) {
    const std::string ext = asciiLower(fileName.substr(dot + 1));
    if (usableExtension(ext)) return "." + ext;
  }

  if (kindName == kind::Image) return ".jpg";
  if (kindName == kind::Video || kindName == kind::Gif || kindName == kind::RoundVideo) return ".mp4";
  if (kindName == kind::Audio) return ".ogg";
  return ".bin";
}

}  // namespace wacore
