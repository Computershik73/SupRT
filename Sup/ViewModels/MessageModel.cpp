//
// MessageModel.cpp
//

#include "pch.h"
#include "ViewModels\MessageModel.h"
#include "Data\queries.h"
#include "Services\Format.h"

#include <algorithm>

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation::Collections;

MessageModel::MessageModel(Sup::Services::ControlClient &client, Sup::Services::Localizer &localizer, Reader &reader)
	: _client(client), _localizer(localizer), _reader(reader), _job(newJobToken()), _items(ref new Vector<Object^>()),
	  _dividerBelow(0), _unreadAtOpen(0), _group(false), _loading(false), _querying(false), _dirty(false), _foreground(true), _nextSubscription(0)
{
}

void MessageModel::Start()
{
	_client.SubscribeChanged([this](int64_t, const std::vector<int64_t> &chats)
	{
		if (_jid.empty())
		{
			return;
		}
		// Another chat's change: not ours (a chat not stored yet takes any).
		const int64_t id = _window.chatId();
		if (id != 0 && !chats.empty() && std::find(chats.begin(), chats.end(), id) == chats.end())
		{
			return;
		}
		QueryChanged();
	});
	_client.SubscribeThumb([this](int64_t msgId, const std::string &jpeg)
	{
		if (MessageItem^ item = Find(msgId))
		{
			item->SetThumb(jpeg);
			if (MessageItem^ holder = HolderOf(item))
			{
				holder->RaiseMember(L"Thumb");
			}
		}
	});
	_client.SubscribeProgress([this](int64_t msgId, int64_t done, int64_t total)
	{
		if (MessageItem^ item = Find(msgId))
		{
			// done < 0: an upload waiting for the connection - still under way.
			item->SetProgress(done > 0 && total > 0 ? static_cast<double>(done) / total : 0.0);
			if (MessageItem^ holder = HolderOf(item))
			{
				holder->RaiseMember(L"Progress");
			}
		}
	});
	_localizer.Subscribe([this]()
	{
		for (size_t i = 0; i < _byWindow.size(); ++i)
		{
			_byWindow[i]->Refresh();
		}
	});
}

void MessageModel::Open(const std::string &jid, int unread)
{
	cancelJob(_job);  // whatever the last chat still had in flight
	_job = newJobToken();
	_jid = jid;
	_window = MessageWindow();
	_byWindow.clear();
	_items->Clear();
	_divider = nullptr;
	_dividerBelow = 0;
	_unreadAtOpen = unread;
	_group = false;
	_header = ChatHeader();
	_querying = _dirty = false;
	_downloadAsked.clear();
	_client.SetActiveChat(jid);
	LoadHeader();
	LoadLatest();
	ArmDayTimer();
}

void MessageModel::ArmDayTimer()
{
	if (_dayTimer == nullptr)
	{
		_dayTimer = ref new Windows::UI::Xaml::DispatcherTimer();
		MessageModel *self = this;  // process lifetime (the header)
		_dayTimer->Tick += ref new Windows::Foundation::EventHandler<Object^>([self](Object^, Object^)
		{
			for (size_t i = 0; i < self->_byWindow.size(); ++i)
			{
				self->_byWindow[i]->Refresh();
			}
			self->ArmDayTimer();
		});
	}
	_dayTimer->Stop();
	Windows::Foundation::TimeSpan wait;
	wait.Duration = (untilNextLocalDay(Sup::Services::Format::NowMs(), Sup::Services::Format::UtcOffsetMs()) + 1000) * 10000;
	_dayTimer->Interval = wait;
	_dayTimer->Start();
}

void MessageModel::Close()
{
	cancelJob(_job);
	_job = newJobToken();
	_jid.clear();
	_client.SetActiveChat(std::string());
	SetLoading(false);
	if (_dayTimer != nullptr)
	{
		_dayTimer->Stop();
	}
}

void MessageModel::SetForeground(bool on)
{
	_foreground = on;
	if (on)
	{
		// Back from suspension: the clock moved, and what came is now seen.
		for (size_t i = 0; i < _byWindow.size(); ++i)
		{
			_byWindow[i]->Refresh();
		}
		MarkReadIfSeen(true);
	}
}

void MessageModel::LoadOlder()
{
	if (_jid.empty() || _loading)
	{
		return;
	}
	switch (_window.nextOlder(Sup::Services::Format::NowMs()))
	{
	case MessageWindow::Older::AskPhone:
		_client.FetchHistory(_jid);  // they come as a change and land on top
		return;
	case MessageWindow::Older::Nothing:
		return;
	case MessageWindow::Older::Query:
		break;
	}
	SetLoading(true);
	const std::string jid = _jid;
	const int64_t ts = _window.rows().front().ts;
	const int64_t id = _window.rows().front().id;
	MessageModel *self = this;
	_reader.run(_job, [self, jid, ts, id](sqlite3 *db) -> std::function<void()>
	{
		MessagesResult r;
		std::string error;
		if (!readMessages(db, jid, ts, id, kOlderRows, &r, &error))
		{
			OutputDebugStringA(("MessageModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]()
		{
			self->SetLoading(false);
			std::vector<WindowOp> ops;
			if (!self->_window.applyOlder(r, &ops))
			{
				self->LoadLatest();  // a logout or a recreated chat meanwhile
				return;
			}
			self->ApplyOps(ops);
		};
	}, [self]() { self->SetLoading(false); });
}

void MessageModel::SetAtBottom(bool on)
{
	_window.holdOldest(!on);
}

int MessageModel::WindowMessages() const
{
	int n = 0;
	for (size_t i = 0; i < _window.rows().size(); ++i)
	{
		n += _window.rows()[i].call ? 0 : 1;
	}
	return n;
}

void MessageModel::RevealOlder(int64_t msgId, std::function<void(MessageItem^)> done)
{
	if (MessageItem^ item = Find(msgId))
	{
		done(item);
		return;
	}
	if (_jid.empty() || msgId <= 0 || _window.rows().empty() || _loading)
	{
		done(nullptr);
		return;
	}
	SetLoading(true);
	const std::string jid = _jid;
	const int64_t ts = _window.rows().front().ts;
	const int64_t id = _window.rows().front().id;
	MessageModel *self = this;
	_reader.run(_job, [self, jid, msgId, ts, id, done](sqlite3 *db) -> std::function<void()>
	{
		MessagesResult r;
		bool within = false;
		std::string error;
		if (!readMessagesDownTo(db, jid, msgId, ts, id, kRevealMost, &r, &within, &error))
		{
			OutputDebugStringA(("MessageModel: " + error + "\n").c_str());
			return [self, done]()
			{
				self->SetLoading(false);
				done(nullptr);
			};
		}
		return [self, r, within, msgId, done]()
		{
			self->SetLoading(false);
			std::vector<WindowOp> ops;
			if (!within || !self->_window.applyOlder(r, &ops))
			{
				done(nullptr);
				return;
			}
			self->ApplyOps(ops);
			done(self->Find(msgId));
		};
	}, [self, done]()
	{
		self->SetLoading(false);
		done(nullptr);
	});
}

MessageItem^ MessageModel::Find(int64_t id) const
{
	const int at = _window.indexOf(id);
	return at >= 0 && at < static_cast<int>(_byWindow.size()) ? _byWindow[at] : nullptr;
}

int MessageModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void MessageModel::Unsubscribe(int id)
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

void MessageModel::RequestThumb(MessageItem^ item)
{
	if (item == nullptr || item->ThumbAsked() || !_client.IsReady())
	{
		return;
	}
	item->MarkThumbAsked();
	_client.Thumbnail(item->Id());
}

void MessageModel::Download(MessageItem^ item)
{
	if (item == nullptr || _downloadAsked.count(item->Id()) != 0)
	{
		return;
	}
	_downloadAsked.insert(item->Id());
	item->SetProgress(0);
	_client.DownloadMedia(item->Id());
	if (MessageItem^ holder = HolderOf(item))
	{
		holder->RaiseMember(L"Progress");
	}
}

void MessageModel::CancelDownload(MessageItem^ item)
{
	if (item == nullptr)
	{
		return;
	}
	_downloadAsked.erase(item->Id());  // a later tap asks again
	item->SetProgress(-1);
	_client.CancelDownload(item->Id());
	if (MessageItem^ holder = HolderOf(item))
	{
		holder->RaiseMember(L"Progress");
	}
}

MessageItem^ MessageModel::HolderOf(MessageItem^ member) const
{
	if (member == nullptr || member->AlbumRole() != AlbumRole::Member)
	{
		return nullptr;
	}
	std::vector<MessageItem^>::const_iterator at = std::find(_byWindow.begin(), _byWindow.end(), member);
	for (; at != _byWindow.end(); ++at)
	{
		if ((*at)->AlbumRole() == AlbumRole::Head)
		{
			return *at;
		}
	}
	return nullptr;
}

// The list makes every row it is given (no virtualizing panel,
// Views/MessageListView.xaml), and a row is some milliseconds of the UI thread:
// Sup's 50 at once were a pause before the chat showed. So the first read is
// what fills a screen and a half, and the list asks for older ones in small
// pages as soon as it has drawn (MessageListView::LoadOlderIfNear).
const int MessageModel::kFirstRows = 24;
const int MessageModel::kOlderRows = 25;

void MessageModel::LoadLatest()
{
	SetLoading(true);
	const std::string jid = _jid;
	MessageModel *self = this;
	_reader.run(_job, [self, jid](sqlite3 *db) -> std::function<void()>
	{
		MessagesResult r;
		std::string error;
		if (!readMessages(db, jid, -1, -1, kFirstRows, &r, &error))
		{
			OutputDebugStringA(("MessageModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]() { self->ApplyLatest(r); };
	}, [self]() { self->SetLoading(false); });
}

void MessageModel::LoadHeader()
{
	const std::string jid = _jid;
	const std::string me = _client.CurrentState().me;
	MessageModel *self = this;
	_reader.run(_job, [self, jid, me](sqlite3 *db) -> std::function<void()>
	{
		ChatHeader h;
		std::string error;
		if (!readChatHeader(db, jid, me, &h, &error))
		{
			OutputDebugStringA(("MessageModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, h]()
		{
			self->_header = h;
			self->Notify();
		};
	}, std::function<void()>());
}

void MessageModel::QueryChanged()
{
	if (_window.epoch() < 0)
	{
		return;  // the latest are still loading: they query changes after
	}
	if (_querying)
	{
		_dirty = true;
		return;
	}
	_querying = true;
	_dirty = false;
	const std::string jid = _jid;
	const int64_t since = _window.seq();
	MessageModel *self = this;
	_reader.run(_job, [self, jid, since](sqlite3 *db) -> std::function<void()>
	{
		MessagesResult r;
		std::string error;
		if (!readChangedMessages(db, jid, since, &r, &error))
		{
			OutputDebugStringA(("MessageModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]()
		{
			self->_querying = false;
			std::vector<WindowOp> ops;
			if (!self->_window.applyChanged(r, &ops))
			{
				self->LoadHeader();
				self->LoadLatest();
				return;
			}
			bool incoming = false;
			for (size_t i = 0; i < r.rows.size(); ++i)
			{
				const MessageRow &row = r.rows[i];
				if (!row.fromMe && !(row.flags & kHidden))
				{
					incoming = true;
				}
				// The core has the download now (loading, done or failed).
				if (row.mediaState != MediaState::None)
				{
					self->_downloadAsked.erase(row.id);
				}
			}
			const int64_t newest = self->_byWindow.empty() ? 0 : self->_byWindow.back()->Id();
			const size_t before = self->_byWindow.size();
			self->ApplyOps(ops);
			self->MarkReadIfSeen(incoming);
			// What now stands past the old newest came just now (modern Metro §6.3).
			if (self->Arrived && before > 0)
			{
				size_t from = self->_byWindow.size();
				while (from > 0 && self->_byWindow[from - 1]->Id() != newest)
				{
					--from;
				}
				for (size_t i = from; from > 0 && i < self->_byWindow.size(); ++i)
				{
					self->Arrived(self->_byWindow[i]);
				}
			}
			if (self->_dirty)
			{
				self->QueryChanged();
			}
		};
	}, [self]() { self->_querying = false; });
}

void MessageModel::ApplyLatest(const MessagesResult &r)
{
	std::vector<WindowOp> ops;
	_window.applyLatest(r, &ops);
	_group = r.kind == ChatKind::Group;
	std::vector<bool> days = dayStarts(_window.rows(), Sup::Services::Format::UtcOffsetMs());
	std::vector<Grouped> grouped = groupPositions(_window.rows(), _group, &days);
	const std::vector<AlbumRole> roles = albumRoles(_window.rows(), 4);
	foldAlbumPlaces(roles, &grouped, &days);
	_byWindow.clear();
	_byWindow.reserve(_window.rows().size());
	for (size_t i = 0; i < _window.rows().size(); ++i)
	{
		MessageItem^ item = ref new MessageItem();
		item->Fill(_window.rows()[i], grouped[i], days[i], _group);
		_byWindow.push_back(item);
	}
	PlaceAlbums(roles);
	_divider = nullptr;
	_dividerBelow = 0;
	// One Reset, newest first.
	std::vector<Object^> list;
	list.reserve(_byWindow.size() + 1);
	for (size_t i = _byWindow.size(); i-- > 0;)
	{
		list.push_back(_byWindow[i]);
	}
	if (list.empty())
	{
		_items->Clear();
	}
	else
	{
		_items->ReplaceAll(ArrayReference<Object^>(&list[0], static_cast<unsigned>(list.size())));
	}
	PlaceDivider(_unreadAtOpen);
	_unreadAtOpen = 0;  // once: a reload (a logout meanwhile) has none
	SetLoading(false);
	MarkReadIfSeen(true);
	QueryChanged();  // what changed while it loaded
}

void MessageModel::PlaceDivider(int unread)
{
	// Above the oldest of the `unread` newest incoming messages.
	if (unread <= 0)
	{
		return;
	}
	int seen = 0;
	for (size_t i = _byWindow.size(); i-- > 0;)
	{
		if (_byWindow[i]->FromMe || _byWindow[i]->KindOf() == sup::data::MessageKind::Call)
		{
			continue;  // ours, or a call: no unread message
		}
		if (++seen == unread || i == 0)
		{
			_dividerBelow = _byWindow[i]->Id();
			const int at = ListIndex(static_cast<int>(i));
			_divider = MessageItem::Divider(seen);
			_items->InsertAt(static_cast<unsigned>(at + 1), _divider);
			return;
		}
	}
}

int MessageModel::ListIndex(int windowIndex) const
{
	// Newest first; the divider sits just after (above) the message it is over.
	const int n = static_cast<int>(_byWindow.size());
	int at = n - 1 - windowIndex;
	if (_divider != nullptr)
	{
		const int below = _window.indexOf(_dividerBelow);
		if (below >= 0 && windowIndex < below)
		{
			++at;
		}
	}
	return at;
}

void MessageModel::ApplyOps(const std::vector<WindowOp> &ops)
{
	// The window's rows are final; _byWindow follows the operations one by one
	// (an insert makes an empty item, filled below from its final row), so each
	// operation's index means what it meant when the window made it.
	std::vector<MessageItem^> fresh;
	int dividerBelow = -1;  // the divider's message, by position while the ops run
	if (_divider != nullptr)
	{
		for (size_t i = 0; i < _byWindow.size(); ++i)
		{
			if (_byWindow[i]->Id() == _dividerBelow)
			{
				dividerBelow = static_cast<int>(i);
				break;
			}
		}
	}
	for (size_t k = 0; k < ops.size(); ++k)
	{
		const WindowOp &op = ops[k];
		switch (op.kind)
		{
		case WindowOp::Insert:
			{
				for (int c = 0; c < op.count; ++c)
				{
					MessageItem^ item = ref new MessageItem();
					_byWindow.insert(_byWindow.begin() + op.index, item);
					fresh.push_back(item);
				}
				if (dividerBelow >= op.index)
				{
					dividerBelow += op.count;
				}
				const int n = static_cast<int>(_byWindow.size());
				for (int w = op.index + op.count - 1; w >= op.index; --w)
				{
					int at = n - 1 - w;
					if (_divider != nullptr && w < dividerBelow)
					{
						++at;
					}
					_items->InsertAt(static_cast<unsigned>(at), _byWindow[w]);
				}
				break;
			}
		case WindowOp::Remove:
			{
				const int n = static_cast<int>(_byWindow.size());
				for (int w = op.index; w < op.index + op.count; ++w)
				{
					int at = n - 1 - w;
					if (_divider != nullptr && w < dividerBelow)
					{
						++at;
					}
					_items->RemoveAt(static_cast<unsigned>(at));
				}
				_byWindow.erase(_byWindow.begin() + op.index, _byWindow.begin() + op.index + op.count);
				if (_divider != nullptr)
				{
					if (dividerBelow >= op.index && dividerBelow < op.index + op.count)
					{
						unsigned at;
						if (_items->IndexOf(_divider, &at))
						{
							_items->RemoveAt(at);
						}
						_divider = nullptr;
						dividerBelow = -1;
					}
					else if (dividerBelow >= op.index + op.count)
					{
						dividerBelow -= op.count;
					}
				}
				break;
			}
		case WindowOp::Update:
			fresh.push_back(_byWindow[op.index]);
			break;
		case WindowOp::Reset:
			break;  // applyLatest only (ApplyLatest)
		}
	}
	// Fill what is new or changed, regroup the rest (a neighbour came or went).
	std::vector<bool> days = dayStarts(_window.rows(), Sup::Services::Format::UtcOffsetMs());
	std::vector<Grouped> grouped = groupPositions(_window.rows(), _group, &days);
	const std::vector<AlbumRole> roles = albumRoles(_window.rows(), 4);
	foldAlbumPlaces(roles, &grouped, &days);
	for (size_t i = 0; i < _byWindow.size() && i < _window.rows().size(); ++i)
	{
		MessageItem^ item = _byWindow[i];
		if (std::find(fresh.begin(), fresh.end(), item) != fresh.end())
		{
			item->Fill(_window.rows()[i], grouped[i], days[i], _group);
		}
		else
		{
			item->SetPlace(grouped[i], days[i]);
		}
	}
	PlaceAlbums(roles);
	// A member's media state changed (done, failed, cancelled): its tile's button.
	for (size_t i = 0; i < fresh.size(); ++i)
	{
		if (MessageItem^ holder = HolderOf(fresh[i]))
		{
			holder->RaiseMember(L"Progress");
		}
	}
}

void MessageModel::PlaceAlbums(const std::vector<AlbumRole> &roles)
{
	// Albums of four and more as one mosaic on their newest (spec M §6.3).
	std::vector<MessageItem^> album;
	for (size_t i = 0; i < _byWindow.size() && i < roles.size(); ++i)
	{
		if (roles[i] == AlbumRole::None)
		{
			album.clear();
			_byWindow[i]->SetAlbum(AlbumRole::None, std::vector<MessageItem^>());
			continue;
		}
		album.push_back(_byWindow[i]);
		if (roles[i] == AlbumRole::Head)
		{
			_byWindow[i]->SetAlbum(AlbumRole::Head, album);
			album.clear();
		}
		else
		{
			_byWindow[i]->SetAlbum(AlbumRole::Member, std::vector<MessageItem^>());
		}
	}
}

void MessageModel::MarkReadIfSeen(bool newIncoming)
{
	if (newIncoming && _foreground && !_jid.empty() && _window.chatId() != 0)
	{
		_client.MarkRead(_jid);
	}
}

void MessageModel::SetLoading(bool on)
{
	if (on == _loading)
	{
		return;
	}
	_loading = on;
	Notify();
}

void MessageModel::Notify()
{
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
