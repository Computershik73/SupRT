//
// ChatItem.cpp
//

#include "pch.h"
#include "ViewModels\ChatItem.h"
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
}

ChatItem::ChatItem()
	: _jid(L""), _title(L""), _sender(L""), _preview(L""), _time(L""), _avatarUri(L""), _muted(false), _previewIcon(0), _micColor(0)
{
}

void ChatItem::Fill(const ChatRow &row)
{
	_row = row;
	_jid = Str(row.jid);
	_avatarUri = Str(sup::data::localFileUri(Sup::Services::AppHost::Current().LocalFolder(), row.avatarPath));
	MakeTexts();
	Changed();
}

void ChatItem::Refresh()
{
	if (MakeTexts())
	{
		Changed();
	}
}

bool ChatItem::MakeTexts()
{
	Sup::Services::AppHost &host = Sup::Services::AppHost::Current();
	Sup::Services::Localizer &loc = host.Localizer();

	// WhatsApp's preview: a word in the language of the moment, or the data.
	const sup::data::Preview p = previewOf(_row);
	String^ preview = p.key != nullptr ? loc.Get(Str(p.key)) : Str(p.text);
	_previewIcon = static_cast<int>(p.icon);
	_micColor = static_cast<int>(p.mic);

	// WhatsApp's ShowSender: a group's message from someone else, "Name: ";
	// ours carry the ticks instead.
	String^ sender = L"";
	if (_row.kind == ChatKind::Group && _row.hasLast && !_row.lastFromMe && !_row.lastSender.empty())
	{
		sender = Str(_row.lastSender + ": ");
	}

	String^ time = host.Format().ChatTime(_row.lastTs);
	const bool muted = _row.mutedUntil == -1 || _row.mutedUntil > Sup::Services::Format::NowMs();

	String^ title = host.ChatTitle(_row.jid, _row.title);

	const bool changed = title != _title || preview != _preview || sender != _sender || time != _time || muted != _muted;
	_title = title;
	_preview = preview;
	_sender = sender;
	_time = time;
	_muted = muted;
	return changed;
}

void ChatItem::SetTyping(String^ text)
{
	if (text != _typing)
	{
		_typing = text;
		Changed();
	}
}

void ChatItem::Changed()
{
	PropertyChanged(this, ref new PropertyChangedEventArgs(L""));
}
