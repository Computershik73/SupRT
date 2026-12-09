//
// MessageModel.h
// The open chat's messages (spec §7.3) - Sup's MessageModel on the UI thread:
// the window (Data/MessageWindow: latest 50, older pages, changes by seq, the
// 500 cap) read by the Reader, its operations played onto the list the page
// shows. One for the app, as there is one ChatPage (spec §7.4): Open moves it
// to another chat, cancelling what the last one still had in flight
// (JobToken), so a late answer never lands in the wrong chat.
//
// The list is newest first: the message list is WhatsApp's inverted one
// (spec UI §6.1), whose top is its first item. A parallel vector in the
// window's own order (oldest first) holds the same items, so updates and
// regrouping touch items without index arithmetic; only inserts and removals
// map onto the list. The "N unread" divider is a list item of its own,
// above the oldest unread message (WhatsApp's UnreadDividerViewPanel), made
// at Open and gone at the next.
//
// Each bubble knows its place in its run and whether it begins a local day
// (modern Metro M3: the day's title); a timer at local midnight makes the
// texts again while a chat is open ("today" becomes "yesterday").
//
// Changes coalesce as ChatListModel's: while a changes query runs, Changed
// only marks the model dirty; one more query follows. Everything in the open
// chat is marked read (MarkRead) when it loads and when new incoming messages
// come, while the app is in front.
//
// UI thread only; one instance, owned by AppHost (process lifetime: raw
// `this` is safe in its subscriptions and the Reader's continuations).
//

#pragma once

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Data\messagewindow.h"
#include "Data\reader.h"
#include "Services\ControlClient.h"
#include "Services\Localizer.h"
#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace ViewModels
	{
		class MessageModel
		{
		public:
			MessageModel(Services::ControlClient &client, Services::Localizer &localizer, sup::data::Reader &reader);

			// Once, after the Reader started: subscribes.
			void Start();
			// The chat on screen: a new window, its latest messages, its header.
			// unread: the chat list's count, for the divider.
			void Open(const std::string &jid, int unread);
			// Off the screen: cancels, SetActiveChat("").
			void Close();
			// The app went to the background and back (AppHost).
			void SetForeground(bool on);
			// The list's far end was reached: an older page, or the phone asked.
			void LoadOlder();
			// Nothing older is stored: LoadOlder would ask the phone.
			bool AtStart() const { return _window.atStart(); }
			// A message brought into the window (a quote's tap, the chat's search,
			// ShowMessage): at once when it is there, else everything from it down
			// to the window in one read (Data/queries readMessagesDownTo), at most
			// kRevealMost; done(nullptr) when it is not of this chat or farther.
			static const int kRevealMost = 1500;
			// The list is at its bottom (or not): only then do new messages push
			// the oldest out of the window (MessageWindow::holdOldest) - else a
			// message read far back vanished from under the reader.
			void SetAtBottom(bool on);
			void RevealOlder(int64_t msgId, std::function<void(MessageItem^)> done);
			// The messages the window holds (its calls not counted): what RevealOlder
			// need not read (the day picker's reach, Data/daypicker pickerReach).
			int WindowMessages() const;

			// MessageItem^, newest first.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			const std::string &Jid() const { return _jid; }
			const sup::data::ChatHeader &Header() const { return _header; }
			bool IsLoading() const { return _loading; }
			MessageItem^ Find(int64_t id) const;
			// A message came at the newest end while the chat is open (a changes
			// query; not the first read, not older pages): the list moves it in.
			std::function<void(MessageItem^)> Arrived;
			// fn runs when the header or "loading" changes; it may unsubscribe inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

			// A bubble shows a photo, video or sticker without its preview: ask
			// the core once (ThumbData follows).
			void RequestThumb(MessageItem^ item);
			// Shows "loading" at once; the core's media.state follows.
			void Download(MessageItem^ item);
			// Stops its download (protocol 23); the core's Cancelled follows.
			void CancelDownload(MessageItem^ item);

		private:
			static const int kFirstRows;  // the first read, and an older page (MessageModel.cpp says why)
			static const int kOlderRows;
			MessageModel(const MessageModel &);
			MessageModel &operator=(const MessageModel &);

			void LoadLatest();
			void LoadHeader();
			void QueryChanged();
			void ApplyLatest(const sup::data::MessagesResult &r);
			void ApplyOps(const std::vector<sup::data::WindowOp> &ops);
			void PlaceDivider(int unread);
			int ListIndex(int windowIndex) const;
			void MarkReadIfSeen(bool newIncoming);
			void SetLoading(bool on);
			void Notify();
			void ArmDayTimer();
			void PlaceAlbums(const std::vector<sup::data::AlbumRole> &roles);
			// An album member's holder: the first Head after it in the window; null if none.
			MessageItem^ HolderOf(MessageItem^ member) const;

			Services::ControlClient &_client;
			Services::Localizer &_localizer;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			std::string _jid;
			sup::data::MessageWindow _window;
			std::vector<MessageItem^> _byWindow;      // the window's items, oldest first
			Platform::Collections::Vector<Platform::Object^>^ _items;  // the list: newest first, + divider
			MessageItem^ _divider;                    // nullptr: none
			int64_t _dividerBelow;                    // the message just under the divider (oldest unread)
			int _unreadAtOpen;                        // the list's count at Open, for the divider
			bool _group;                              // a group chat (as the latest read said)
			sup::data::ChatHeader _header;
			bool _loading;
			bool _querying;   // a changes query runs
			bool _dirty;      // a Changed came meanwhile: one more query follows
			bool _foreground;
			std::set<int64_t> _downloadAsked;         // tapped, the core's "loading" not seen yet
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
			Windows::UI::Xaml::DispatcherTimer^ _dayTimer;  // the next local midnight, while a chat is open
		};
	}
}
