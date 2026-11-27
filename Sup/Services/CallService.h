//
// CallService.h
// The app's one call (voip plans V2, V3): what the core says of it (CallState),
// what the user does to it, and everything a call turns on around the page -
// its sound (CallAudio), its video (CallVideo: our camera while we send, the
// peer's pictures while the call lives), the screen kept on (DisplayRequest),
// the call screen brought up for an incoming call on whatever page is open, the screen
// blanked at the ear from the first ring to the end, unless on the speaker
// (Platform/Proximity).
//
// Why a service and not the page: an incoming call has no page yet, a call
// outlives the page's navigation, and its audio must not stop when the page is
// left. The page (CallScreenPage) shows what Current() says and calls back here.
//
// What the call does over time is Data/callflow's state machine (CallFlow:
// its rules and its states, host-tested); this class is its ports - the core's
// commands, the screen kept on and off at the ear, the speaker - and derives
// sound and video from the call's snapshot (Apply). The flags it had
// (_acting, _hangupWanted, _speakerAuto...) are the machine's states now
// (spec 2026-11-27-state-machine-design.md). Every transition is a "hsm call:"
// line in CallAudio's log (the self-test's call-log).
//
// Video (spec §4.4). A video call answered is answered with our camera on
// (the core marks sending only on SetCallVideo); the peer's request to turn
// a voice call into video, accepted, turns our camera on too, as 2.18 did.
//
// UI thread only, every member.
//

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Data\callflow.h"
#include "Services\CallAudio.h"
#include "Services\CallVideo.h"
#include "Services\ControlClient.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Services
	{
		class CallService : private sup::data::CallPorts
		{
		public:
			CallService(ControlClient &client, InProcCoreLink &link);

			// AppHost::Start: follows the core's CallState from now on.
			void Start();
			// Brings the call screen up (App: navigates to CallScreenPage unless it is shown).
			void SetShowScreen(std::function<void()> show) { _showScreen = show; }
			// The call screen again, left by Back while the call runs (the banner's tap).
			void ShowScreen() { if (_showScreen) { _showScreen(); } }

			const sup::wire::CallState *Current() const { return _flow.current(); }
			bool Live() const { return _flow.live(); }
			std::string PeerJid() const { return _flow.current() ? _flow.current()->jid : std::string(); }

			// A call to jid; ignored while a call is live.
			void Place(const std::string &jid, bool video = false);
			void Answer();
			void Decline();
			void Hangup();
			void SetMuted(bool muted);
			// false: the phone refused (the speaker stays as it was).
			bool SetSpeaker(bool on);
			bool Speaker() const { return _flow.speaker(); }
			// Our camera on / off (in a voice call: asks the peer to make it video).
			void SetVideo(bool on);
			// The peer's request to make it video (CallState::upgradeRequested).
			void AnswerUpgrade(bool accept);
			void SwitchCamera();
			Services::CallVideo &Video() { return _video; }
			// "Reply with a message" (2.16's text reply): the text to the caller, then decline.
			void ReplyWithText(const std::string &text);

			// fn after every change of Current(); same rules as ControlClient::Subscribe.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			CallService(const CallService &);
			CallService &operator=(const CallService &);

			void Apply();
			void Notify();
			void Changed() { Apply(); Notify(); }

			// sup::data::CallPorts: what CallFlow does.
			virtual void startCall(const std::string &jid, bool video) override;
			virtual void acceptCall(const std::string &callId) override;
			virtual void rejectCall(const std::string &callId) override;
			virtual void endCall(const std::string &callId) override;
			virtual void setMuted(const std::string &callId, bool muted) override;
			virtual void setVideo(const std::string &callId, bool on) override;
			virtual void answerUpgrade(const std::string &callId, bool accept) override;
			virtual void switchCamera(const std::string &callId) override;
			virtual void sendText(const std::string &jid, const std::string &text) override;
			virtual bool setSpeaker(bool on) override;
			virtual void keepScreen(bool on) override;
			virtual void screenOffAtEar(bool on) override;
			virtual void showScreen() override;

			// The core's media thread: audio to CallAudio, video to CallVideo.
			struct Media : public InProcCoreLink::MediaSink
			{
				CallAudio *audio;
				Services::CallVideo *video;
				virtual void OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len,
					unsigned arg) override
				{
					audio->OnMedia(kind, callId, data, len, arg);
					video->OnMedia(kind, callId, data, len, arg);
				}
			};

			ControlClient &_client;
			InProcCoreLink &_link;
			CallAudio _audio;
			Services::CallVideo _video;
			Media _media;
			std::function<void()> _showScreen;
			sup::data::CallFlow _flow;
			Windows::System::Display::DisplayRequest^ _display;
			int _next;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
		};
	}
}
