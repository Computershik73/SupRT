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
// Rules. One call at a time (the core's too). A call being dialled has no id
// until the core's first CallState: Place shows it at once as Calling with the
// peer's jid, and a hang-up before the id arrives ends it as soon as it does.
// One tap, one command: Answer, Decline and Hangup are ignored until the next
// CallState (_acting). An Ended state stays until the next call, so the page
// can show "ended" for its last two seconds.
//
// Video (spec §4.4). A video call answered is answered with our camera on
// (the core marks sending only on SetCallVideo); the peer's request to turn
// a voice call into video, accepted, turns our camera on too, as 2.18 did. A
// call that has video goes to the speaker once, when it connects (2.16's
// rule: video on the speaker), and the speaker takes the screen-off away.
//
// UI thread only, every member.
//

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Services\CallAudio.h"
#include "Services\CallVideo.h"
#include "Services\ControlClient.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Services
	{
		class CallService
		{
		public:
			CallService(ControlClient &client, InProcCoreLink &link);

			// AppHost::Start: follows the core's CallState from now on.
			void Start();
			// Brings the call screen up (App: navigates to CallScreenPage unless it is shown).
			void SetShowScreen(std::function<void()> show) { _showScreen = show; }
			// The call screen again, left by Back while the call runs (the banner's tap).
			void ShowScreen() { if (_showScreen) { _showScreen(); } }

			const sup::wire::CallState *Current() const { return _has ? &_state : nullptr; }
			bool Live() const { return _has && _state.phase != sup::wire::CallPhase::Ended; }
			std::string PeerJid() const { return _has ? _state.jid : std::string(); }

			// A call to jid; ignored while a call is live.
			void Place(const std::string &jid, bool video = false);
			void Answer();
			void Decline();
			void Hangup();
			void SetMuted(bool muted);
			bool SetSpeaker(bool on);
			bool Speaker() const { return _speakerOn; }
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

			void OnState(const sup::wire::CallState &s);
			void Apply();
			void Notify();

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
			bool _speakerAuto;  // the speaker was turned on for this call's video
			std::function<void()> _showScreen;
			bool _has;
			sup::wire::CallState _state;
			bool _acting;
			bool _hangupWanted;  // Hangup came before the dialled call's id
			Windows::System::Display::DisplayRequest^ _display;
			bool _displayOn;
			bool _speakerOn;
			bool _proximityOn;  // asked of the phone (whatever it answered)
			int _next;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
		};
	}
}
