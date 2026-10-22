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
	: _jid(L""), _title(L""), _sender(L""), _preview(L""), _time(L""), _muted(false)
{
}

void ChatItem::Fill(const ChatRow &row)
{
	_row = row;
	_jid = Str(row.jid);
	_title = Str(row.title);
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

	// WhatsApp's preview: a key in the language of the moment, then the data.
	const sup::data::Preview p = previewOf(_row);
	String^ preview = Str(p.text);
	if (p.key != nullptr)
	{
		String^ word = loc.Get(Str(p.key));
		preview = p.text.empty() ? word : word + L" " + preview;
	}

	// WhatsApp's ShowSender: a group's message from someone else, "Name: ";
	// ours carry the ticks instead.
	String^ sender = L"";
	if (_row.kind == ChatKind::Group && _row.hasLast && !_row.lastFromMe && !_row.lastSender.empty())
	{
		sender = Str(_row.lastSender + ": ");
	}

	String^ time = host.Format().ChatTime(_row.lastTs);
	const bool muted = _row.mutedUntil == -1 || _row.mutedUntil > Sup::Services::Format::NowMs();

	const bool changed = preview != _preview || sender != _sender || time != _time || muted != _muted;
	_preview = preview;
	_sender = sender;
	_time = time;
	_muted = muted;
	return changed;
}

void ChatItem::Changed()
{
	PropertyChanged(this, ref new PropertyChangedEventArgs(L""));
}
