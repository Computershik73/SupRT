//
// ChatListModel.cpp
//

#include "pch.h"
#include "ViewModels\ChatListModel.h"
#include "Data\chattime.h"
#include "Data\queries.h"
#include "Services\Format.h"

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;

namespace
{
	const int64_t kHalfHourMs = 30 * 60 * 1000;
}

ChatListModel::ChatListModel(Sup::Services::ControlClient &client, Sup::Services::Localizer &localizer, Reader &reader)
	: _client(client), _localizer(localizer), _reader(reader), _job(newJobToken()),
	  _items(ref new Vector<Object^>()), _nextSubscription(0)
{
}

void ChatListModel::Start()
{
	// The model lives as long as the process (AppHost): raw `this` is safe in
	// these subscriptions and in the Reader's continuations.
	_client.SubscribeChanged([this](int64_t seq, const std::vector<int64_t> &chats)
	{
		_gate.onChanged(seq, chats);
		Pump();
	});
	// The core ready (it may have just created sup.db) or its connection
	// moved: catch up - a query that finds nothing new costs little.
	_client.Subscribe([this]()
	{
		if (_client.IsReady())
		{
			Nudge();
		}
	});
	_localizer.Subscribe([this]() { RefreshTexts(); });
	ArmTimer();
	Pump();
}

void ChatListModel::Resume()
{
	RefreshTexts();
	ArmTimer();
	Nudge();
}

ChatItem^ ChatListModel::Find(String^ jid) const
{
	for (unsigned i = 0; i < _items->Size; ++i)
	{
		ChatItem^ item = safe_cast<ChatItem^>(_items->GetAt(i));
		if (item->Jid == jid)
		{
			return item;
		}
	}
	return nullptr;
}

int ChatListModel::UnreadChats() const
{
	int count = 0;
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		if (_rows[i].unread != 0)
		{
			++count;
		}
	}
	return count;
}

int ChatListModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void ChatListModel::Unsubscribe(int id)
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

void ChatListModel::RequestAvatar(const std::string &jid)
{
	if (!_client.IsReady() || !_avatarAsked.insert(jid).second)
	{
		return;
	}
	_client.FetchAvatar(jid);
}

void ChatListModel::Nudge()
{
	_gate.onChanged(_gate.seq() + 1, std::vector<int64_t>());
	Pump();
}

void ChatListModel::Pump()
{
	RefreshRequest q;
	if (!_gate.take(&q))
	{
		return;
	}
	ChatListModel *self = this;
	_reader.run(_job, [self, q](sqlite3 *db) -> std::function<void()>
	{
		// The Reader's thread: SQL only; the answer goes back by value.
		ChatsResult r;
		std::string error;
		if (!readChats(db, q.since, q.hints, &r, &error))
		{
			OutputDebugStringA(("ChatListModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]() { self->Apply(r); };
	}, [self]()
	{
		self->_gate.failed();  // no sup.db yet: the next Changed or State asks again
	});
}

ChatItem^ ChatListModel::MakeItem(int64_t id)
{
	ChatItem^ item = ref new ChatItem();
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		if (_rows[i].id == id)
		{
			item->Fill(_rows[i]);
			break;
		}
	}
	return item;
}

void ChatListModel::Apply(const ChatsResult &r)
{
	switch (_gate.finished(r))
	{
	case RefreshGate::Replace:
		{
			_rows = listedSorted(r.rows);
			std::vector<Object^> items;
			items.reserve(_rows.size());
			for (size_t i = 0; i < _rows.size(); ++i)
			{
				ChatItem^ item = ref new ChatItem();
				item->Fill(_rows[i]);
				items.push_back(item);
			}
			// One Reset: the first load, or a new epoch whose ids mean nothing.
			if (items.empty())
			{
				_items->Clear();
			}
			else
			{
				_items->ReplaceAll(ArrayReference<Object^>(&items[0], static_cast<unsigned>(items.size())));
			}
			Notify();
			break;
		}
	case RefreshGate::Merge:
		{
			const std::vector<int64_t> news = newIncoming(_rows, r.rows, Services::Format::NowMs());
			const std::vector<ListOp> ops = mergeChats(&_rows, r);
			for (size_t i = 0; i < ops.size(); ++i)
			{
				const ListOp &op = ops[i];
				switch (op.kind)
				{
				case ListOp::Insert:
					_items->InsertAt(op.index, MakeItem(op.id));
					break;
				case ListOp::Remove:
					_items->RemoveAt(op.index);
					break;
				case ListOp::Move:
					{
						Object^ item = _items->GetAt(op.index);
						_items->RemoveAt(op.index);
						_items->InsertAt(op.to, item);
						break;
					}
				case ListOp::Update:
					{
						ChatItem^ item = safe_cast<ChatItem^>(_items->GetAt(op.index));
						for (size_t k = 0; k < _rows.size(); ++k)
						{
							if (_rows[k].id == op.id)
							{
								item->Fill(_rows[k]);
								break;
							}
						}
						break;
					}
				}
			}
			if (!ops.empty())
			{
				Notify();
			}
			for (size_t i = 0; i < news.size() && Incoming; ++i)
			{
				for (unsigned k = 0; k < _items->Size; ++k)
				{
					ChatItem^ item = safe_cast<ChatItem^>(_items->GetAt(k));
					if (item->Id() == news[i])
					{
						Incoming(item);
						break;
					}
				}
			}
			break;
		}
	case RefreshGate::Discard:
		break;
	}
	Pump();  // what came in meanwhile
}

void ChatListModel::RefreshTexts()
{
	for (unsigned i = 0; i < _items->Size; ++i)
	{
		safe_cast<ChatItem^>(_items->GetAt(i))->Refresh();
	}
}

void ChatListModel::ArmTimer()
{
	// Next local midnight, or half an hour: "12:34" turns into "Mon" at
	// midnight, and a time 10 hours old may turn at any hour.
	const int64_t wait = (std::min)(untilNextLocalDay(Sup::Services::Format::NowMs(), Sup::Services::Format::UtcOffsetMs()),
		kHalfHourMs) + 1000;
	if (_timer == nullptr)
	{
		_timer = ref new DispatcherTimer();
		ChatListModel *self = this;
		_timer->Tick += ref new EventHandler<Object^>([self](Object^, Object^)
		{
			self->RefreshTexts();
			self->ArmTimer();
		});
	}
	_timer->Stop();
	TimeSpan interval;
	interval.Duration = wait * 10000;
	_timer->Interval = interval;
	_timer->Start();
}

void ChatListModel::Notify()
{
	// A copy: a subscriber may unsubscribe (or subscribe) from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
