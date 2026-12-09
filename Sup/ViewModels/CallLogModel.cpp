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

	const int64_t kDayMs = 24LL * 3600 * 1000;

	// The mock-up's arrows: in and missed down-left, out up-right.
	String^ Arrow(const CallRow &c)
	{
		return callArrow(c) == CallArrow::Out ? L"\x2197" : L"\x2199";
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}
}

CallLogModel::CallLogModel(Sup::Services::ControlClient &client, Sup::Services::Localizer &localizer,
	Sup::Services::Format &format, Sup::Services::Settings &settings, Reader &reader)
	: _client(client), _localizer(localizer), _format(format), _settings(settings), _reader(reader),
	  _job(newJobToken()), _epoch(-1), _seq(-1), _busy(false), _dirty(true), _open(0),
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
		String^ count = groups[i].count > 1 ? L"(" + ref new String(std::to_wstring(groups[i].count).c_str()) + L")"
			: L"";
		// The mock-up's "↙ missed · 21:40": the newest call's arrow and kind, video
		// said, then when; missed in the accent as text.
		String^ subtitle = Arrow(c) + L" " + _localizer.GetLower(Str(callLogKindKey(c)))
			+ (c.video ? L" \x00B7 " + _localizer.Get(L"SupCallKindVideo") : L"") + L" \x00B7 " + _format.CallTime(c.ts);
		Brush^ brush = Resource(callArrow(c) == CallArrow::Missed ? L"WaAccentTextBrush" : L"WaSubtleBrush");
		const std::string photo = localFileUri(folder, c.avatarPath);
		items.push_back(ref new CallLogItem(Str(c.jid), Sup::Services::AppHost::Current().ChatTitle(c.jid, c.title), count, subtitle, brush,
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
	_panel = nullptr;  // ReplaceAll took every panel out
	for (unsigned i = 0; i < _items->Size && open != 0; ++i)
	{
		CallLogItem^ group = safe_cast<CallLogItem^>(_items->GetAt(i));
		if (group->LatestId == open)
		{
			OpenAt(i, group);
			break;
		}
	}
	Notify();
}

// Its arrow (Data/calllog) and the word of its kind; voice or video and,
// answered, how long in words; its day and time apart.
CallDetailItem^ CallLogModel::Detail(const CallRow &c, Sup::Services::Localizer &localizer, Sup::Services::Format &format)
{
	const int64_t today = (Sup::Services::Format::NowMs() + Sup::Services::Format::UtcOffsetMs()) / kDayMs;
	String^ detail = localizer.Get(c.video ? L"SupCallKindVideo" : L"SupCallKindVoice");
	if (c.result == CallResult::Answered && c.duration > 0)
	{
		detail += L" \x00B7 " + (c.duration >= 60
			? localizer.Format(L"SupDurationMinSec", (c.duration / 60).ToString(), (c.duration % 60).ToString())
			: localizer.Format(L"SupDurationSec", c.duration.ToString()));
	}
	const int64_t ago = today - (c.ts + Sup::Services::Format::UtcOffsetMs()) / kDayMs;
	String^ day = ago == 0 ? localizer.GetLower(L"Today") : ago == 1 ? localizer.GetLower(L"Yesterday") : format.ChatTime(c.ts);
	const bool missed = callArrow(c) == CallArrow::Missed;
	return ref new CallDetailItem(callArrow(c) == CallArrow::Out, localizer.GetLower(Str(callLogKindKey(c))), detail, day,
		format.DateOf(ChatTimeStyle::Time, c.ts), Resource(missed ? L"WaAccentTextBrush" : L"PhoneForegroundBrush"));
}

CallGroupPanel^ CallLogModel::Open(CallLogItem^ group)
{
	unsigned index = 0;
	return _items->IndexOf(group, &index) ? OpenAt(index, group) : nullptr;
}

CallGroupPanel^ CallLogModel::OpenAt(unsigned index, CallLogItem^ group)
{
	auto calls = ref new Vector<Object^>();
	for (size_t k = group->First; k < group->First + group->Calls && k < _rows.size(); ++k)
	{
		calls->Append(Detail(_rows[k], _localizer, _format));
	}
	auto panel = ref new CallGroupPanel(group->Jid, calls);
	_items->InsertAt(index + 1, panel);
	_open = group->LatestId;
	_panel = panel;
	return panel;
}

void CallLogModel::Remove(CallGroupPanel^ panel)
{
	unsigned index = 0;
	if (panel != nullptr && _items->IndexOf(panel, &index))
	{
		_items->RemoveAt(index);
	}
	if (panel == _panel)
	{
		_panel = nullptr;
		_open = 0;
	}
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
