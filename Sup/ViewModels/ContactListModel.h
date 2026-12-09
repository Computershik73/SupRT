//
// ContactListModel.h
// The contacts tab: named people from sup.db's address book, by name. Asked
// on Changed like the chat list, one query at a time, but the Reader reads the
// rows only when meta.epoch or the latest contacts.seq moved (readContacts):
// a history sync's ten Changed a second rarely touch contacts. When they did
// move, the list is made anew (one Reset): contacts change in batches - the
// phone's address book sync - and the tab's scroll matters less than the
// chats'.
//
// UI thread only; one instance, owned by AppHost.
//

#pragma once

#include <stdint.h>

#include <functional>
#include <utility>
#include <vector>

#include "Data\reader.h"
#include "Services\ControlClient.h"
#include "ViewModels\ContactItem.h"

namespace Sup
{
	namespace ViewModels
	{
		class ContactListModel
		{
		public:
			ContactListModel(Services::ControlClient &client, sup::data::Reader &reader);

			void Start();
			void Resume();

			// ContactItem^ by name.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			// The first answer came: an empty list now means no contacts.
			bool IsLoaded() const { return _epoch >= 0; }
			// fn runs after every change of the list; it may unsubscribe from inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			ContactListModel(const ContactListModel &);
			ContactListModel &operator=(const ContactListModel &);

			void Ask();
			void Pump();
			void Apply(const sup::data::ContactsResult &r);

			Services::ControlClient &_client;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			int64_t _epoch;  // -1: nothing loaded yet
			int64_t _seq;
			bool _busy;
			bool _dirty;
			Platform::Collections::Vector<Platform::Object^>^ _items;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}
