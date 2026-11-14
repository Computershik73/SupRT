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
// Three such lists (modern Metro §6.1, Data/chatlistmerge ChatPart), each
// merged from the same answer: the rows, the pinned chats' tiles and the
// archive. A chat moving between them is a new ChatItem in the other list.
//
// Someone typing (Presence, which the core sends for every chat) shows in
// the chat's row as ChatPage's subtitle words it (Data/typing: it lapses
// after 25 s; a timer runs only while someone types).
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
#include "Data\typing.h"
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

			// ChatItem^ by the latest: the rows (neither pinned nor archived),
			// the pinned chats' tiles, the archive page.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _parts[0].items; }
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Pinned() { return _parts[1].items; }
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Archived() { return _parts[2].items; }
			// The chats a picker or a search offers: pinned, then the rows.
			std::vector<Platform::Object^> Listed() const;
			// The first answer came: an empty list now means no chats.
			bool IsLoaded() const { return _gate.epoch() >= 0; }
			// The row of a chat in any part, or nullptr (not listed yet).
			ChatItem^ Find(Platform::String^ jid) const;
			// Chats with something unread, rows and pinned (the chats tab's counter;
			// the archive stays quiet, as WhatsApp's).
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
			void OnPresence(const sup::wire::Presence &p);
			void ShowTyping(const std::string &jid);
			void ExpireTyping();

			struct Part
			{
				sup::data::ChatPart kind;
				std::vector<sup::data::ChatRow> rows;  // in the order of items
				Platform::Collections::Vector<Platform::Object^>^ items;
			};
			// Replace or merge one part; true when it changed.
			static bool ApplyPart(Part &part, const sup::data::ChatsResult &r, bool replace);
			static ChatItem^ ItemOf(const Part &part, int64_t id);

			Services::ControlClient &_client;
			Services::Localizer &_localizer;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			sup::data::RefreshGate _gate;
			Part _parts[3];  // Main, Pinned, Archived
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
			std::set<std::string> _avatarAsked;
			sup::data::TypingBook _typing;
			Windows::UI::Xaml::DispatcherTimer^ _typingTimer;  // while _typing is not empty
		};
	}
}
