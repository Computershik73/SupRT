//
// CallLogModel.cpp
//

#include "pch.h"
#include "ViewModels\CallLogModel.h"

#include "Data\calllog.h"
#include "Data\preview.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;

namespace
{
	String^ Str(const std::string &utf8)
	{
		const std::wstring s = sup::data::utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}
}

CallLogModel::CallLogModel(Sup::Services::ControlClient &client, Sup::Services::Localizer &localizer,
	Sup::Services::Format &format, Sup::Services::Settings &settings, Reader &reader)
	: _client(client), _localizer(localizer), _format(format), _settings(settings), _reader(reader),
	  _job(newJobToken()), _epoch(-1), _seq(-1), _busy(false), _dirty(true), _open(0), _openIndex(0), _openRows(0),
	  _items(ref new Vector<Object^>()), _nextSubscription(0)
{
}

void CallLogModel::Start()
{
	// Lives as long as the process (AppHost): raw `this` is safe here.
	_client.SubscribeChanged([this](int64_t, const std::vector<int64_t> &) { Ask(); });
	_client.Subscribe([this]()
	{
		if (_client.IsReady())
		{
			Ask();
		}
	});
	_localizer.Subscribe([this]() { Fill(); });
	Pump();
}

void CallLogModel::Resume()
{
	Fill();  // "today" may have moved
	Ask();
}

int CallLogModel::MissedUnseen() const
{
	return missedCallsSince(_rows, _settings.CallsSeenMs());
}

void CallLogModel::MarkSeen()
{
	const bool had = MissedUnseen() > 0;
	_settings.SetCallsSeenMs(Sup::Services::Format::NowMs());
	if (had)
	{
		Notify();
	}
}

void CallLogModel::Ask()
{
	_dirty = true;
	Pump();
}

void CallLogModel::Pump()
{
	// One query at a time; asks meanwhile become the next one (ContactListModel).
	if (_busy || !_dirty)
	{
		return;
	}
	_busy = true;
	_dirty = false;
	const int64_t epoch = _epoch, seq = _seq;
	CallLogModel *self = this;
	_reader.run(_job, [self, epoch, seq](sqlite3 *db) -> std::function<void()>
	{
		CallsResult r;
		std::string error;
		if (!readCalls(db, std::string(), epoch, seq, kLimit, &r, &error))
		{
			OutputDebugStringA(("CallLogModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]() { self->Apply(r); };
	}, [self]()
	{
		self->_busy = false;
	});
}

void CallLogModel::Apply(const CallsResult &r)
{
	_busy = false;
	if (r.changed)
	{
		_epoch = r.epoch;
		_seq = r.seq;
		_rows = r.rows;
		Fill();
	}
	Pump();
}

void CallLogModel::Fill()
{
	if (_epoch < 0)
	{
		return;
	}
	const std::string &folder = Sup::Services::AppHost::Current().LocalFolder();
	const std::vector<CallGroup> groups = coalesceCalls(_rows, Sup::Services::Format::UtcOffsetMs());
	std::vector<Object^> items;
	items.reserve(groups.size());
	for (size_t i = 0; i < groups.size(); ++i)
	{
		const CallRow &c = _rows[groups[i].first];
		String^ count = groups[i].count > 1 ? L" (" + ref new String(std::to_wstring(groups[i].count).c_str()) + L")"
			: L"";
		String^ subtitle = _localizer.Get(Str(callLogKindKey(c))) + L", " + _format.CallTime(c.ts);
		Brush^ brush = Resource(c.result == CallResult::Missed && !c.fromMe ? L"SupAccentBrush" : L"WaSubtleBrush");
		const std::string photo = localFileUri(folder, c.avatarPath);
		items.push_back(ref new CallLogItem(Str(c.jid), Str(c.title), count, subtitle, brush,
			photo.empty() ? L"ms-appx:///Assets/Wa/default-contact-icon.png" : Str(photo), c.id, groups[i].first,
			groups[i].count));
	}
	if (items.empty())
	{
		_items->Clear();
	}
	else
	{
		_items->ReplaceAll(ArrayReference<Object^>(&items[0], static_cast<unsigned>(items.size())));
	}
	// The group that was open, open again if it is still there.
	const int64_t open = _open;
	_open = 0;
	_openRows = 0;
	for (unsigned i = 0; i < _items->Size && open != 0; ++i)
	{
		CallLogItem^ group = safe_cast<CallLogItem^>(_items->GetAt(i));
		if (group->LatestId == open)
		{
			Open(i, group);
			break;
		}
	}
	Notify();
}

void CallLogModel::Toggle(CallLogItem^ group)
{
	const int64_t was = _open;
	Close();
	if (was == group->LatestId)
	{
		return;
	}
	unsigned index = 0;
	if (_items->IndexOf(group, &index))
	{
		Open(index, group);
	}
}

void CallLogModel::Open(unsigned index, CallLogItem^ group)
{
	// Each call: its arrow (Data/calllog), the word of its kind, voice or
	// video, how long when answered; when; the missed in the accent.
	unsigned at = index + 1;
	for (size_t k = group->First; k < group->First + group->Calls && k < _rows.size(); ++k)
	{
		const CallRow &c = _rows[k];
		const CallArrow arrow = callArrow(c);
		String^ text = _localizer.Get(Str(callLogKindKey(c))) + L", "
			+ _localizer.GetLower(c.video ? L"InitiateVideoCall" : L"InitiateVoiceCall");
		if (c.result == CallResult::Answered && c.duration > 0)
		{
			text += L", " + Str(formatDuration(c.duration));
		}
		_items->InsertAt(at++, ref new CallDetailItem(arrow == CallArrow::Out ? L"\x2197" : L"\x2199", text,
			_format.CallTime(c.ts), Resource(arrow == CallArrow::Missed ? L"SupAccentBrush" : L"WaSubtleBrush")));
	}
	_items->InsertAt(at++, ref new CallActionsItem(group->Jid));
	_open = group->LatestId;
	_openIndex = index;
	_openRows = at - index - 1;
}

void CallLogModel::Close()
{
	for (unsigned i = 0; i < _openRows; ++i)
	{
		_items->RemoveAt(_openIndex + 1);
	}
	_open = 0;
	_openRows = 0;
}

void CallLogModel::Notify()
{
	// A copy: a subscriber may unsubscribe (or subscribe) from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}

int CallLogModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void CallLogModel::Unsubscribe(int id)
{
	for (size_t i = 0; i < _subscribers.size(); ++i)
	{
		if (_subscribers[i].first == id)
		{
			_subscribers.erase(_subscribers.begin() + i);
			return;
		}
	}
}
