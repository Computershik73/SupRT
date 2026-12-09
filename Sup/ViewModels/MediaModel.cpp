//
// MediaModel.cpp
//

#include "pch.h"
#include "ViewModels\MediaModel.h"
#include "Data\chattime.h"
#include "Data\mediagroup.h"
#include "Data\queries.h"
#include "Data\utf.h"

#include <algorithm>
#include <map>

using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Globalization::DateTimeFormatting;
using namespace Windows::UI::Xaml;

namespace
{
	const int64_t kThrottleTicks = 10000000;  // 1 s
	const int64_t kUnixEpochTicks = 116444736000000000LL;

	String^ Str(const std::string &utf8)
	{
		const std::wstring s = utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	bool IsGroupJid(const std::string &jid)
	{
		const std::string suffix = "@g.us";
		return jid.size() > suffix.size() && jid.compare(jid.size() - suffix.size(), suffix.size(), suffix) == 0;
	}

	bool Shown(const MediaRow &r, bool viewer)
	{
		return !viewer || r.type == MsgType::Image || r.type == MsgType::Video;
	}
}

MediaModel::MediaModel(Sup::Services::ControlClient &client, Reader &reader, Sup::Services::Format &format,
	Sup::Services::Localizer &localizer)
	: _client(client), _reader(reader), _format(format), _localizer(localizer), _group(false), _viewer(false), _kinds(AllKinds),
	  _open(false), _loaded(false), _querying(false), _dirty(false), _items(ref new Vector<Object^>()),
	  _groups(ref new Vector<Object^>()), _changedSubscription(0), _thumbSubscription(0), _progressSubscription(0),
	  _languageSubscription(0), _nextSubscription(0)
{
	_throttle = ref new DispatcherTimer();
	TimeSpan interval;
	interval.Duration = kThrottleTicks;
	_throttle->Interval = interval;
}

MediaModel::~MediaModel()
{
	Close();
}

void MediaModel::Open(const std::string &jid, bool viewer)
{
	Close();
	_open = true;
	_job = newJobToken();
	_jid = jid;
	_group = IsGroupJid(jid);
	_viewer = viewer;
	_loaded = _querying = _dirty = false;
	_rows.clear();
	_items->Clear();
	_groups->Clear();
	_downloadAsked.clear();
	MediaModel *self = this;
	_throttleToken = _throttle->Tick += ref new EventHandler<Object^>([self](Object^, Object^)
	{
		self->_throttle->Stop();
		self->Query();
	});
	_changedSubscription = _client.SubscribeChanged([self](int64_t, const std::vector<int64_t> &)
	{
		// At most one read a second, the first change after a quiet one waiting it out.
		if (!self->_throttle->IsEnabled)
		{
			self->_throttle->Start();
		}
	});
	_thumbSubscription = _client.SubscribeThumb([self](int64_t msgId, const std::string &jpeg)
	{
		if (MediaItem^ item = self->Find(msgId))
		{
			item->SetThumb(jpeg);
		}
	});
	_progressSubscription = _client.SubscribeProgress([self](int64_t msgId, int64_t done, int64_t total)
	{
		if (MediaItem^ item = self->Find(msgId))
		{
			item->SetProgress(done > 0 && total > 0 ? static_cast<double>(done) / total : 0.0);
		}
	});
	_languageSubscription = _localizer.Subscribe([self]()
	{
		for (unsigned i = 0; i < self->_items->Size; ++i)
		{
			safe_cast<MediaItem^>(self->_items->GetAt(i))->Fill(self->_rows[i], self->FooterOf(self->_rows[i]));
		}
		self->RebuildGroups();
	});
	Query();
}

void MediaModel::Close()
{
	if (!_open)
	{
		return;
	}
	_open = false;
	cancelJob(_job);
	_throttle->Stop();
	_throttle->Tick -= _throttleToken;
	_client.UnsubscribeChanged(_changedSubscription);
	_client.UnsubscribeThumb(_thumbSubscription);
	_client.UnsubscribeProgress(_progressSubscription);
	_localizer.Unsubscribe(_languageSubscription);
	_changedSubscription = _thumbSubscription = _progressSubscription = _languageSubscription = 0;
}

int MediaModel::IndexOf(int64_t id) const
{
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		if (_rows[i].id == id)
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

MediaItem^ MediaModel::Find(int64_t id) const
{
	const int i = IndexOf(id);
	return i < 0 ? nullptr : safe_cast<MediaItem^>(_items->GetAt(static_cast<unsigned>(i)));
}

void MediaModel::RequestThumb(MediaItem^ item)
{
	if (item == nullptr || item->ThumbAsked() || !_client.IsReady())
	{
		return;
	}
	item->MarkThumbAsked();
	_client.Thumbnail(item->Id());
}

void MediaModel::Download(MediaItem^ item)
{
	if (item == nullptr || _downloadAsked.count(item->Id()) != 0)
	{
		return;
	}
	_downloadAsked.insert(item->Id());
	item->SetProgress(0);
	_client.DownloadMedia(item->Id());
}

void MediaModel::Query()
{
	if (_querying)
	{
		_dirty = true;
		return;
	}
	_querying = true;
	_dirty = false;
	const std::string jid = _jid;
	MediaModel *self = this;
	_reader.run(_job, [jid, self](sqlite3 *db) -> std::function<void()>
	{
		std::vector<MediaRow> rows;
		std::string error;
		if (!readChatMedia(db, jid, kLimit, &rows, &error))
		{
			OutputDebugStringA(("MediaModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, rows]()
		{
			self->_querying = false;
			self->Apply(rows);
			if (self->_dirty)
			{
				self->Query();
			}
		};
	}, [self]()
	{
		// sup.db could not be read (the app just came back, the core has it):
		// again in a second - before, a strip opened then stayed empty until
		// the next Changed.
		self->_querying = false;
		self->_throttle->Start();
	});
}

void MediaModel::Apply(const std::vector<MediaRow> &newestFirst)
{
	std::vector<MediaRow> rows;
	for (size_t i = 0; i < newestFirst.size(); ++i)
	{
		if (Shown(newestFirst[i], _viewer))
		{
			rows.push_back(newestFirst[i]);
		}
	}
	if (_viewer)
	{
		std::reverse(rows.begin(), rows.end());
	}
	const MediaDiff diff = diffMedia(_rows, rows);
	std::map<int64_t, MediaItem^> byId;
	for (unsigned i = 0; i < _items->Size; ++i)
	{
		MediaItem^ item = safe_cast<MediaItem^>(_items->GetAt(i));
		byId[item->Id()] = item;
	}
	// Into the new order with as few changes as the lists allow: an item in
	// place stays, a new one is inserted, a gone one removed.
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const int64_t id = rows[i].id;
		const bool inPlace = i < _items->Size && safe_cast<MediaItem^>(_items->GetAt(static_cast<unsigned>(i)))->Id() == id;
		if (!inPlace)
		{
			MediaItem^ item;
			std::map<int64_t, MediaItem^>::iterator found = byId.find(id);
			if (found != byId.end())
			{
				item = found->second;
				unsigned at = 0;
				_items->IndexOf(item, &at);
				_items->RemoveAt(at);
			}
			else
			{
				item = ref new MediaItem();
				item->Fill(rows[i], FooterOf(rows[i]));
			}
			_items->InsertAt(static_cast<unsigned>(i), item);
		}
	}
	while (_items->Size > rows.size())
	{
		_items->RemoveAt(_items->Size - 1);
	}
	for (size_t i = 0; i < diff.changed.size(); ++i)
	{
		for (size_t k = 0; k < rows.size(); ++k)
		{
			if (rows[k].id == diff.changed[i])
			{
				MediaItem^ item = safe_cast<MediaItem^>(_items->GetAt(static_cast<unsigned>(k)));
				item->Fill(rows[k], FooterOf(rows[k]));
				if (rows[k].state != MediaState::Loading)
				{
					_downloadAsked.erase(rows[k].id);
				}
				break;
			}
		}
	}
	_rows = rows;
	const bool first = !_loaded;
	_loaded = true;
	if (!_viewer && (first || !diff.added.empty() || !diff.removed.empty()))
	{
		RebuildGroups();
	}
	Notify();
}

void MediaModel::RebuildGroups()
{
	if (_viewer)
	{
		return;
	}
	const int64_t now = Sup::Services::Format::NowMs();
	const int64_t offset = Sup::Services::Format::UtcOffsetMs();
	auto languages = ref new Vector<String^>();
	languages->Append(_localizer.Language());
	auto month = ref new DateTimeFormatter(L"month.full", languages);
	std::vector<Object^> groups;
	MediaGroupItem^ current;
	String^ currentTitle;
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		if (!Shows(_rows[i]))
		{
			continue;  // the other tab's
		}
		String^ title = GroupTitle(_rows[i], now, offset, month);
		if (current == nullptr || title != currentTitle)
		{
			current = ref new MediaGroupItem(title);
			currentTitle = title;
			groups.push_back(current);
		}
		current->Items->Append(_items->GetAt(static_cast<unsigned>(i)));
	}
	if (groups.empty())
	{
		_groups->Clear();
	}
	else
	{
		_groups->ReplaceAll(ArrayReference<Object^>(&groups[0], static_cast<unsigned>(groups.size())));
	}
}

String^ MediaModel::FooterOf(const MediaRow &row)
{
	// ChatMediaPage.Item.GetFooterStr: "You, <when>", a group's "<author>, <when>", else "<when>".
	String^ when = _format.LastSeen(row.ts / 1000);
	if (row.fromMe)
	{
		return _localizer.Get(L"You") + L", " + when;
	}
	if (_group)
	{
		const std::string author = row.senderName.empty() ? phoneTitle(row.senderJid) : row.senderName;
		return Str(author) + L", " + when;
	}
	return when;
}

bool MediaModel::Shows(const MediaRow &row) const
{
	const bool visual = row.type == MsgType::Image || row.type == MsgType::Video;
	return _kinds == AllKinds || (_kinds == Visual) == visual;
}

String^ MediaModel::GroupTitle(const MediaRow &row, int64_t nowMs, int64_t offsetMs, DateTimeFormatter^ month)
{
	// A month, as the chat's day picker counts them; its year when not this one.
	const CivilDate date = localDate(row.ts, offsetMs);
	const CivilDate today = localDate(nowMs, offsetMs);
	DateTime when;
	when.UniversalTime = row.ts * 10000 + kUnixEpochTicks;
	String^ name = _localizer.Lower(month->Format(when));
	return date.year == today.year ? name : name + L" " + date.year.ToString();
}

int MediaModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void MediaModel::Unsubscribe(int id)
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

void MediaModel::Notify()
{
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
