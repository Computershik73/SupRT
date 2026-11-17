//
// ControlClient.h
// The UI end of Sup's control channel - Sup's ControlClient (sup/src/client/
// controlclient.*) by name and rules: Hello first, one Reply per command, State
// mirrored, Changed coalesced into the models (phase 3).
//
// UI thread only, every member: CoreLink delivers on the UI thread, so there
// is no lock here, and none may be added.
//
// So far: Hello, State, Changed, Login, Logout, FetchAvatar, RequestPairingCode,
// NetworkChanged, the lifecycle frames (SetForeground, Suspend, Resume),
// SelfTest, and the chat's (plan U3): SendText, SendMedia, DeleteMessage,
// React, SetActiveChat, FetchHistory, DownloadMedia, Thumbnail; with the
// core's ThumbData, Progress and Presence handed to their subscribers; and
// the info pages' (plan U4): FetchProfile, with Profile to its subscribers;
// our own profile's (ProfilePage): UpdateProfile; the groups' (protocol 16):
// CreateGroup, GroupAction, SendLocation, SendContact, PostStatus;
// the calls' (voip plans V2, V3): StartCall, AcceptCall, RejectCall, EndCall,
// SetCallMuted, SetCallVideo, AnswerVideoUpgrade, SetCallOrientation, with every CallState to its subscribers (CallService);
// the live tile's TileState (protocol 17) to LiveTile. A
// call's media never comes here: it takes the C ABI's media channel
// (InProcCoreLink::MediaSink), not this UI-thread path.
// Commands come with their features.
//

#pragma once

#include <stdint.h>

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Services\CoreLink.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Services
	{
		class ControlClient
		{
		public:
			explicit ControlClient(CoreLink &link);

			void Hello();
			// The link now leads to another core (AppHost::UseBackground): the old
			// one's half-read frame is dropped, its unanswered requests and a
			// running self-test are refused with "core switched" - it will not
			// answer them - and the handshake starts again. The last State stays
			// until the new core sends its own, so no page sees a gap.
			void Relink();
			// Connect to WhatsApp (QR flow when not paired); the answer is not
			// waited for - the State that follows says how it goes.
			void Login();
			// Log out of WhatsApp and wipe sup.db; not waited for either: the
			// core's State goes LoggedOut and AppHost leads back to the wizard.
			void Logout();
			// The picture of a person or group into sup.db (contacts.avatar_path,
			// 64x64); the core asks WhatsApp once per session, and the chat's
			// Changed tells when it is there.
			void FetchAvatar(const std::string &jid);
			// Everything in the chat read (its count cleared, receipts sent); the
			// chat's Changed brings the list up to date.
			void MarkRead(const std::string &jid);
			void SetForeground(bool on);
			void Suspend();
			void Resume();
			// The core's self-test (wire SelfTest). done runs once, on the UI
			// thread: with the report, or with "core: <why>\n" when the core
			// refused it or is not ready. One at a time: a second call while one
			// runs gets "core: self-test running\n" at once.
			void SelfTest(std::function<void(const std::string &report)> done);
			// Login by a code typed on the phone instead of the QR; done gets the
			// core's Reply (the code itself comes in State.pairingCode).
			void RequestPairingCode(const std::string &phone, std::function<void(const sup::wire::Reply &)> done);
			void NetworkChanged(bool up);

			// The chat's commands (plan U3). jid, text and paths UTF-8; message ids
			// are sup.db's. None waits for its Reply: what they change comes back
			// through sup.db (Changed) or the notifications below.
			void SendText(const std::string &jid, const std::string &text, int64_t quotedMsgId);
			// type: sup::data::MsgType Image, Video, Audio, Document or Sticker.
			void SendMedia(const std::string &jid, const std::string &path, int type, const std::string &caption);
			void DeleteMessage(int64_t msgId, bool forEveryone);
			void React(int64_t msgId, const std::string &emoji);
			// The chat on screen ("" none): no notifications for it, presence watched.
			void SetActiveChat(const std::string &jid);
			void FetchHistory(const std::string &jid);
			void DownloadMedia(int64_t msgId);
			// Protocol 23: stops it; media.state becomes Cancelled (Changed follows).
			void CancelDownload(int64_t msgId);
			// Its preview, never stored: the answer comes to SubscribeThumb.
			void Thumbnail(int64_t msgId);

			// The core's notifications for the chat; same rules as Subscribe.
			int SubscribeThumb(std::function<void(int64_t msgId, const std::string &jpeg)> fn);
			void UnsubscribeThumb(int id);
			int SubscribeProgress(std::function<void(int64_t msgId, int64_t done, int64_t total)> fn);
			void UnsubscribeProgress(int id);
			int SubscribePresence(std::function<void(const sup::wire::Presence &)> fn);
			void UnsubscribePresence(int id);
			// A chat's full picture and about text: Profile once with what is kept,
			// again when the server answered.
			void FetchProfile(const std::string &jid);
			int SubscribeProfile(std::function<void(const sup::wire::Profile &)> fn);
			void UnsubscribeProfile(int id);
			// Ours: field is wire::UpdateProfile::Field; Profile for our JID follows.
			void UpdateProfile(int field, const std::string &value);
			// Groups: done gets the core's Reply once WhatsApp answered
			// (CreateGroup's value: the new group's JID). action: wire::GroupAction::Action.
			void CreateGroup(const std::string &subject, const std::vector<std::string> &participants,
				std::function<void(const sup::wire::Reply &)> done);
			// A place (degrees x 1e7) and a contact card (vCard 3.0); the message
			// comes by the core's echo.
			void SendLocation(const std::string &jid, int64_t latE7, int64_t lonE7, const std::string &name,
				const std::string &address);
			void SendContact(const std::string &jid, const std::string &name, const std::string &vcard);
			// Our text status; done once WhatsApp took it.
			void PostStatus(const std::string &text, std::function<void(const sup::wire::Reply &)> done);
			// "Delete call history" (protocol 19); the lists follow by Changed.
			void ClearCalls();
			// A chat's own state (protocol 20, wire::ChatAction::Action): done with the
			// core's Reply - Failed when the patch could not go out.
			void ChatAction(const std::string &jid, int action, int64_t value,
				std::function<void(const sup::wire::Reply &)> done);
			// A message starred or not (protocol 21): done with the core's Reply.
			void StarMessage(int64_t msgId, bool on, std::function<void(const sup::wire::Reply &)> done);
			// A contact's name in our WhatsApp account (protocol 22).
			void EditContact(const std::string &jid, const std::string &firstName, const std::string &fullName,
				std::function<void(const sup::wire::Reply &)> done);
			void GroupAction(const std::string &jid, int action, const std::string &value,
				const std::vector<std::string> &participants, std::function<void(const sup::wire::Reply &)> done);
			// 1:1 calls (voip spec §3.3). StartCall's done gets the core's Reply;
			// the call's id comes in its first CallState. The others are not
			// waited for: the CallState that follows says what happened.
			void StartCall(const std::string &jid, bool video, std::function<void(const sup::wire::Reply &)> done);
			void AcceptCall(const std::string &callId);
			void RejectCall(const std::string &callId);
			void EndCall(const std::string &callId);
			void SetCallMuted(const std::string &callId, bool muted);
			void SetCallVideo(const std::string &callId, bool on);
			void AnswerVideoUpgrade(const std::string &callId, bool accept);
			void SetCallOrientation(const std::string &callId, int quarterTurns);
			int SubscribeCall(std::function<void(const sup::wire::CallState &)> fn);
			void UnsubscribeCall(int id);
			// The phone's history after a sign-in (protocol 18): the last SyncState
			// and how many came; each tells the State subscribers.
			const sup::wire::SyncState &Sync() const { return _sync; }
			unsigned SyncFrames() const { return _syncFrames; }
			// The core's live tile, drawn (LiveTile; for the life of the app).
			void SubscribeTile(std::function<void(const sup::wire::TileState &)> fn);

			// A frame whose Reply goes to done (once, on the UI thread). reqId: the
			// frame's, from NextReqId.
			void Request(const std::string &frame, uint32_t reqId, std::function<void(const sup::wire::Reply &)> done);
			uint32_t NextReqId();

			// Hello answered with ok: the core and the UI agree on protocol and schema.
			bool IsReady() const { return _ready; }
			const sup::wire::State &CurrentState() const { return _state; }
			// Set when the core could not be opened or refused the handshake.
			const std::string &Failure() const { return _failure; }
			void Fail(const std::string &why);

			// fn runs after every State and on Failure, until unsubscribed. A page
			// subscribes in OnNavigatedTo and unsubscribes in OnNavigatedFrom; a
			// subscriber may unsubscribe from inside fn.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

			// fn runs on every Changed frame: a hint that sup.db moved to seq,
			// with the chats it touched (spec §6; lost or merged hints are
			// harmless - the models catch up by seq). Same rules as Subscribe.
			int SubscribeChanged(std::function<void(int64_t seq, const std::vector<int64_t> &chats)> fn);
			void UnsubscribeChanged(int id);

		private:
			// Subscribe / Unsubscribe for any of the lists below.
			template <typename F> int Add(std::vector<std::pair<int, F> > &list, F fn)
			{
				list.push_back(std::make_pair(++_nextSubscription, fn));
				return _nextSubscription;
			}
			template <typename F> static void Remove(std::vector<std::pair<int, F> > &list, int id)
			{
				for (size_t i = 0; i < list.size(); ++i)
				{
					if (list[i].first == id)
					{
						list.erase(list.begin() + i);
						return;
					}
				}
			}

			ControlClient(const ControlClient &);
			ControlClient &operator=(const ControlClient &);

			template <typename T> void Send(const T &message)
			{
				_link.Post(sup::wire::encode(NextReqId(), message));
			}
			void OnBytes(const std::string &bytes);
			void OnFrame(const sup::wire::Frame &frame);
			void Notify();
			void FinishSelfTest(const std::string &report);

			CoreLink &_link;
			sup::wire::FrameBuffer _buffer;
			sup::wire::State _state;
			std::string _failure;
			uint32_t _nextReqId;
			uint32_t _helloReqId;
			uint32_t _selfTestReqId;  // 0: none running
			std::function<void(const std::string &)> _selfTestDone;
			std::map<uint32_t, std::function<void(const sup::wire::Reply &)> > _pending;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			std::vector<std::pair<int, std::function<void(int64_t, const std::vector<int64_t> &)> > > _changedSubscribers;
			std::vector<std::pair<int, std::function<void(int64_t, const std::string &)> > > _thumbSubscribers;
			std::vector<std::pair<int, std::function<void(int64_t, int64_t, int64_t)> > > _progressSubscribers;
			std::vector<std::pair<int, std::function<void(const sup::wire::Presence &)> > > _presenceSubscribers;
			std::vector<std::pair<int, std::function<void(const sup::wire::Profile &)> > > _profileSubscribers;
			std::vector<std::pair<int, std::function<void(const sup::wire::CallState &)> > > _callSubscribers;
			std::vector<std::pair<int, std::function<void(const sup::wire::TileState &)> > > _tileSubscribers;
			sup::wire::SyncState _sync;
			unsigned _syncFrames;
			int _nextSubscription;
			bool _ready;
		};
	}
}
