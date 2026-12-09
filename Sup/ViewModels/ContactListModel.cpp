//
// ContactListModel.cpp
//

#include "pch.h"
#include "ViewModels\ContactListModel.h"
#include "Data\queries.h"
#include "Data\utf.h"

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;

namespace
{
	String^ Str(const std::string &utf8)
	{
		const std::wstring s = sup::data::utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}
}

ContactListModel::ContactListModel(Sup::Services::ControlClient &client, Reader &reader)
	: _client(client), _reader(reader), _job(newJobToken()), _epoch(-1), _seq(-1), _busy(false), _dirty(true),
	  _items(ref new Vector<Object^>()), _nextSubscription(0)
{
}

void ContactListModel::Start()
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
	Pump();
}

void ContactListModel::Resume()
{
	Ask();
}

void ContactListModel::Ask()
{
	_dirty = true;
	Pump();
}

void ContactListModel::Pump()
{
	// One query at a time; asks meanwhile become the next one (as RefreshGate).
	if (_busy || !_dirty)
	{
		return;
	}
	_busy = true;
	_dirty = false;
	const int64_t epoch = _epoch, seq = _seq;
	ContactListModel *self = this;
	_reader.run(_job, [self, epoch, seq](sqlite3 *db) -> std::function<void()>
	{
		ContactsResult r;
		std::string error;
		if (!readContacts(db, epoch, seq, &r, &error))
		{
			OutputDebugStringA(("ContactListModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]() { self->Apply(r); };
	}, [self]()
	{
		self->_busy = false;
	});
}

void ContactListModel::Apply(const ContactsResult &r)
{
	_busy = false;
	if (r.changed)
	{
		_epoch = r.epoch;
		_seq = r.seq;
		std::vector<Object^> items;
		items.reserve(r.rows.size());
		for (size_t i = 0; i < r.rows.size(); ++i)
		{
			items.push_back(ref new ContactItem(Str(r.rows[i].jid), Str(r.rows[i].name)));
		}
		if (items.empty())
		{
			_items->Clear();
		}
		else
		{
			_items->ReplaceAll(ArrayReference<Object^>(&items[0], static_cast<unsigned>(items.size())));
		}
		// A copy: a subscriber may unsubscribe (or subscribe) from inside.
		std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
		for (size_t i = 0; i < subscribers.size(); ++i)
		{
			subscribers[i].second();
		}
	}
	Pump();
}

int ContactListModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void ContactListModel::Unsubscribe(int id)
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
