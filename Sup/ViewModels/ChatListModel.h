//
// ChatListModel.h
// The chat list (spec §7.3) - Sup's ChatListModel: one for the app, shared by
// the Zune and Metro views, owned by AppHost. It catches up with sup.db by
// seq: Changed frames are hints for Data/RefreshGate (one query at a time),
// the Reader runs readChats, and the answer is merged in place
// (Data/chatlistmerge) - inserted, removed, moved (RemoveAt + InsertAt of the
// same ChatItem) or re-filled. The list is replaced only by the first load
// and a new epoch (logout): during a history sync it never resets, so the
// ListView keeps its scroll position and its containers.
//
// Platform::Collections::Vector is enough for that: a move is two changes
// of the same object, not a Reset (spec §7.3 had planned an own vector).
//
// Texts depending on the moment are made again on a language switch, on
// Resume and when the day turns (a timer at local midnight, and every half
// hour for WhatsApp's "within 10 hours" rule); unchanged items stay quiet.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Data\chatlistmerge.h"
#include "Data\reader.h"
#include "Services\ControlClient.h"
#include "Services\Localizer.h"
#include "ViewModels\ChatItem.h"

namespace Sup
{
	namespace ViewModels
	{
		class ChatListModel
		{
		public:
			ChatListModel(Services::ControlClient &client, Services::Localizer &localizer, sup::data::Reader &reader);

			// Once, on the UI thread, after the Reader started: subscribes and loads.
			void Start();
			// The app is back from suspension: catch up and refresh the times.
			void Resume();

			// ChatItem^ in the list's order (pinned first, then the latest).
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			// The first answer came: an empty list now means no chats.
			bool IsLoaded() const { return _gate.epoch() >= 0; }
			// The row of a chat, or nullptr (not listed yet).
			ChatItem^ Find(Platform::String^ jid) const;
			// Chats with something unread (the Metro tab's badge).
			int UnreadChats() const;
			// A row shown without a known picture: ask the core for it, once per
			// session (Sup's askAvatar - on demand, not for every chat at once).
			void RequestAvatar(const std::string &jid);
			// fn runs after every change of the list; it may unsubscribe from inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);
			// A merge brought someone's new message (Data/chatlistmerge's
			// newIncoming): its chat's row, once the list has changed. One
			// listener, the in-app banner (Views/InAppBanner).
			std::function<void(ChatItem^)> Incoming;

		private:
			ChatListModel(const ChatListModel &);
			ChatListModel &operator=(const ChatListModel &);

			void Nudge();
			void Pump();
			void Apply(const sup::data::ChatsResult &r);
			void RefreshTexts();
			void ArmTimer();
			void Notify();
			ChatItem^ MakeItem(int64_t id);

			Services::ControlClient &_client;
			Services::Localizer &_localizer;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			sup::data::RefreshGate _gate;
			std::vector<sup::data::ChatRow> _rows;  // in the order of _items
			Platform::Collections::Vector<Platform::Object^>^ _items;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
			std::set<std::string> _avatarAsked;
		};
	}
}
