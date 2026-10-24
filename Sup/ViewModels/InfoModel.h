//
// InfoModel.h
// What a contact's or a group's info page shows (plan U4, design §5.2): the
// person's or the group's row from sup.db (Data/queries: readContactInfo,
// readGroupInfo), a person's groups in common (their chat rows, for the
// rows of CommonGroupsPage), and the core's Profile - the full picture and
// the about text, which come by FetchProfile (once with what the core keeps,
// again when the server answered).
//
// One per page, not one for the app as the chat's MessageModel: two info
// pages may be on the stack (a group, then one of its members). The page
// opens it in OnNavigatedTo and closes it in OnNavigatedFrom; Close cancels
// the read in flight (Reader's JobToken: a cancelled job's continuation
// never runs, so the page may die meanwhile) and unsubscribes. Changed is
// coalesced as the chat's: one read at a time, a change meanwhile only marks
// it dirty.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data\reader.h"
#include "Data\rows.h"
#include "Services\ControlClient.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace ViewModels
	{
		class InfoModel
		{
		public:
			InfoModel(Services::ControlClient &client, sup::data::Reader &reader);
			~InfoModel();

			// A person's or a group's JID (a group's ends with @g.us).
			void Open(const std::string &jid);
			// Safe twice; the destructor calls it.
			void Close();

			const std::string &Jid() const { return _jid; }
			bool IsGroup() const { return _group; }
			// The first read and the first Profile are in.
			bool Loaded() const { return _read && _profiled; }
			const sup::data::ContactInfo &Contact() const { return _contact; }
			const sup::data::GroupInfo &Group() const { return _groupInfo; }
			// A person's groups in common, latest first.
			const std::vector<sup::data::ChatRow> &CommonGroups() const { return _common; }
			// photo "" until known (or none).
			const sup::wire::Profile &Profile() const { return _profile; }

			// fn runs after each read and each Profile; it may unsubscribe inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			InfoModel(const InfoModel &);
			InfoModel &operator=(const InfoModel &);

			void Query();
			void Notify();

			Services::ControlClient &_client;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			std::string _jid;
			bool _group;
			bool _open;
			bool _read;
			bool _profiled;
			bool _querying;
			bool _dirty;
			int _changedSubscription;
			int _profileSubscription;
			sup::data::ContactInfo _contact;
			sup::data::GroupInfo _groupInfo;
			std::vector<sup::data::ChatRow> _common;
			sup::wire::Profile _profile;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}
