//
// MessageItem.cpp
//

#include "pch.h"
#include "ViewModels\MessageItem.h"
#include "Data\chattime.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Windows::UI::Xaml::Data;

namespace
{
	String^ Str(const std::string &utf8)
	{
		const std::wstring s = sup::data::utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	// A name, else the number (Sup's phoneTitle); "" when neither is known.
	String^ Who(const std::string &name, const std::string &jid)
	{
		return Str(!name.empty() ? name : !jid.empty() ? phoneTitle(jid) : std::string());
	}

	// A call among the messages: WhatsApp's "Missed voice call at 9:41" for one
	// we missed, Sup's own for the rest, an answered one with how long it went.
	String^ CallText(const MessageRow &r)
	{
		Sup::Services::AppHost &host = Sup::Services::AppHost::Current();
		Sup::Services::Localizer &loc = host.Localizer();
		String^ time = host.Format().BubbleTime(r.ts);
		if (!r.fromMe && r.callResult == CallResult::Missed)
		{
			return loc.Format(r.callVideo ? L"MissedVideoCallSystemMessage" : L"MissedCallSystemMessage", time);
		}
		const wchar_t *key = L"SupCallMsgNoAnswer";
		switch (r.callResult)
		{
		case CallResult::Answered: key = r.fromMe ? L"SupCallMsgOutgoing" : L"SupCallMsgIncoming"; break;
		case CallResult::Cancelled: key = L"SupCallMsgCancelled"; break;
		case CallResult::Rejected: key = L"SupCallMsgDeclined"; break;
		case CallResult::Failed: key = L"SupCallMsgFailed"; break;
		default: break;  // ours not answered (Unavailable; Missed is theirs)
		}
		String^ text = loc.Format(ref new String(key), loc.Get(r.callVideo ? L"SupCallMsgVideo" : L"SupCallMsgVoice"), time);
		if (r.callResult == CallResult::Answered && r.duration > 0)
		{
			text += L" \u00B7 " + Str(formatDuration(r.duration));
		}
		return text;
	}
}

MessageItem::MessageItem()
	: _kind(MessageKind::Text), _grouped(Grouped::None), _dayStart(false), _albumRole(AlbumRole::None), _group(false), _text(L""),
	  _author(L""), _time(L""), _dayTitle(nullptr),
	  _quoteAuthor(L""), _quoteText(L""), _reactions(L""), _unreadCount(0), _progress(-1), _thumbAsked(false), _richMade(false)
{
}

MessageItem^ MessageItem::Divider(int unreadCount)
{
	MessageItem^ item = ref new MessageItem();
	item->_kind = MessageKind::Divider;
	item->_row.id = -1;
	item->_unreadCount = unreadCount;
	return item;
}

void MessageItem::Fill(const MessageRow &row, Grouped grouped, bool dayStart, bool group)
{
	_row = row;
	_kind = messageKind(row);
	_grouped = grouped;
	_dayStart = dayStart;
	_group = group;
	_text = Str(row.text);
	_author = group && !row.fromMe ? Who(row.senderName, row.senderJid) : L"";
	_reactions = Str(row.reactions);
	_richMade = false;
	if (row.mediaState != MediaState::Loading && !(row.fromMe && row.status == MsgStatus::Pending))
	{
		_progress = -1;  // neither downloading nor uploading any more (Sup)
	}
	MakeTexts();
	Raise(L"");
}

void MessageItem::SetPlace(Grouped grouped, bool dayStart)
{
	if (grouped == _grouped && dayStart == _dayStart)
	{
		return;
	}
	_grouped = grouped;
	if (dayStart != _dayStart)
	{
		_dayStart = dayStart;
		MakeTexts();
	}
	Raise(L"");
}

void MessageItem::SetAlbum(sup::data::AlbumRole role, const std::vector<MessageItem^> &items)
{
	if (role == _albumRole && items == _albumItems)
	{
		return;
	}
	_albumRole = role;
	_albumItems = items;
	Raise(L"");
}

String^ MessageItem::Preview()
{
	const char *key = _text->IsEmpty() ? mediaWordKey(_row.type) : nullptr;
	if (key == nullptr)
	{
		return _text;
	}
	String^ word = Sup::Services::AppHost::Current().Localizer().Get(Str(key));
	if (_row.type == MsgType::Voice && _row.duration > 0)
	{
		word += L" (" + Str(formatDuration(_row.duration)) + L")";
	}
	return word;
}

String^ MessageItem::Day()
{
	return _row.ts > 0 ? Sup::Services::AppHost::Current().Format().DayTitle(_row.ts) : nullptr;
}

void MessageItem::Refresh()
{
	if (MakeTexts())
	{
		Raise(L"");
	}
}

void MessageItem::SetThumb(const std::string &jpeg)
{
	_thumb = jpeg;
	Raise(L"Thumb");
}

void MessageItem::SetProgress(double progress)
{
	if (progress == _progress)
	{
		return;
	}
	_progress = progress;
	Raise(L"Progress");
}

bool MessageItem::MakeTexts()
{
	String^ day = _dayStart && _row.ts > 0 ? Sup::Services::AppHost::Current().Format().DayTitle(_row.ts) : nullptr;
	const bool dayChanged = day != _dayTitle;
	_dayTitle = day;
	if (_kind == MessageKind::Call)
	{
		String^ text = CallText(_row);
		const bool changed = text != _text;
		_text = text;
		return changed || dayChanged;
	}
	if (IsDivider())
	{
		return dayChanged;
	}
	Sup::Services::AppHost &host = Sup::Services::AppHost::Current();
	// The clock alone: the day is the title over the day's first message.
	String^ time = host.Format().DateOf(ChatTimeStyle::Time, _row.ts);
	String^ quoteAuthor = L"";
	if (_row.hasQuote)
	{
		quoteAuthor = _row.quotedFromMe ? host.Localizer().Get(L"You") : Who(_row.quotedSenderName, _row.quotedSenderJid);
	}
	// A quoted picture's or voice note's line is the core's English word: ours.
	String^ quoteText = Str(_row.quotedText);
	const char *quoteKey = nullptr;
	std::string quoteRest;
	if (_row.hasQuote && corePreviewWord(_row.quotedText, &quoteKey, &quoteRest))
	{
		quoteText = host.Localizer().Get(Str(quoteKey));
		if (!quoteRest.empty())
		{
			quoteText += L": " + Str(quoteRest);
		}
	}
	// 2.18's RevokedMessageViewPanel words, in the language of the moment.
	String^ text = _kind == MessageKind::Revoked ? host.Localizer().Get(_row.fromMe ? L"SentDeleted" : L"ReceivedDeleted")
		: _text;
	const bool changed = dayChanged || time != _time || quoteAuthor != _quoteAuthor || quoteText != _quoteText || text != _text;
	_quoteText = quoteText;
	if (text != _text)
	{
		_richMade = false;
	}
	_text = text;
	_time = time;
	_quoteAuthor = quoteAuthor;
	return changed;
}

const RichText &MessageItem::Rich()
{
	if (!_richMade)
	{
		_rich = parseRichText(std::wstring(_text->Data(), _text->Length()));
		_richMade = true;
	}
	return _rich;
}

void MessageItem::Raise(String^ name)
{
	PropertyChanged(this, ref new PropertyChangedEventArgs(name));
}
