//
// InfoModel.cpp
//

#include "pch.h"
#include "ViewModels\InfoModel.h"
#include "Data\queries.h"

#include <limits>

using namespace Sup::ViewModels;
using namespace sup::data;

namespace
{
	struct Result
	{
		ContactInfo contact;
		GroupInfo group;
		std::vector<ChatRow> common;
	};

	bool IsGroupJid(const std::string &jid)
	{
		const std::string suffix = "@g.us";
		return jid.size() > suffix.size() && jid.compare(jid.size() - suffix.size(), suffix.size(), suffix) == 0;
	}
}

InfoModel::InfoModel(Sup::Services::ControlClient &client, Reader &reader)
	: _client(client), _reader(reader), _group(false), _open(false), _read(false), _profiled(false), _querying(false),
	  _dirty(false), _changedSubscription(0), _profileSubscription(0), _nextSubscription(0)
{
}

InfoModel::~InfoModel()
{
	Close();
}

void InfoModel::Open(const std::string &jid)
{
	Close();
	_open = true;
	_job = newJobToken();
	_jid = jid;
	_group = IsGroupJid(jid);
	_read = _profiled = _querying = _dirty = false;
	_contact = ContactInfo();
	_groupInfo = GroupInfo();
	_common.clear();
	_profile = sup::wire::Profile();
	InfoModel *self = this;
	_changedSubscription = _client.SubscribeChanged([self](int64_t, const std::vector<int64_t> &)
	{
		self->Query();
	});
	_profileSubscription = _client.SubscribeProfile([self](const sup::wire::Profile &p)
	{
		if (p.jid != self->_jid)
		{
			return;
		}
		self->_profile = p;
		self->_profiled = true;
		self->Notify();
	});
	_client.FetchProfile(jid);
	Query();
}

void InfoModel::Close()
{
	if (!_open)
	{
		return;
	}
	_open = false;
	cancelJob(_job);
	_client.UnsubscribeChanged(_changedSubscription);
	_client.UnsubscribeProfile(_profileSubscription);
	_changedSubscription = _profileSubscription = 0;
}

void InfoModel::Query()
{
	if (_querying)
	{
		_dirty = true;
		return;
	}
	_querying = true;
	_dirty = false;
	const std::string jid = _jid;
	const std::string me = _client.CurrentState().me;
	const bool group = _group;
	InfoModel *self = this;
	_reader.run(_job, [jid, me, group, self](sqlite3 *db) -> std::function<void()>
	{
		Result r;
		std::string error;
		bool ok;
		if (group)
		{
			ok = readGroupInfo(db, jid, me, &r.group, &error);
		}
		else
		{
			std::vector<int64_t> ids;
			ChatsResult chats;
			ok = readContactInfo(db, jid, &r.contact, &error) && readCommonGroupIds(db, jid, &ids, &error)
				&& (ids.empty() || readChats(db, (std::numeric_limits<int64_t>::max)(), ids, &chats, &error));
			// readChats answers in its own order: the groups' (latest first).
			for (size_t i = 0; ok && i < ids.size(); ++i)
			{
				for (size_t k = 0; k < chats.rows.size(); ++k)
				{
					if (chats.rows[k].id == ids[i])
					{
						r.common.push_back(chats.rows[k]);
						break;
					}
				}
			}
		}
		if (!ok)
		{
			OutputDebugStringA(("InfoModel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [self, r]()
		{
			self->_querying = false;
			self->_contact = r.contact;
			self->_groupInfo = r.group;
			self->_common = r.common;
			self->_read = true;
			self->Notify();
			if (self->_dirty)
			{
				self->Query();
			}
		};
	}, [self]()
	{
		self->_querying = false;
	});
}

int InfoModel::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void InfoModel::Unsubscribe(int id)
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

void InfoModel::Notify()
{
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
