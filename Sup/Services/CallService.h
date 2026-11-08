//
// CallService.h
// The app's one call (voip plan V2): what the core says of it (CallState),
// what the user does to it, and everything a call turns on around the page -
// its sound (CallAudio), the screen kept on (DisplayRequest), the call screen
// brought up for an incoming call on whatever page is open, the screen
// blanked at the ear while the call is in the earpiece (Platform/Proximity).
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
// UI thread only, every member.
//

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Services\CallAudio.h"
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

			const sup::wire::CallState *Current() const { return _has ? &_state : nullptr; }
			bool Live() const { return _has && _state.phase != sup::wire::CallPhase::Ended; }
			std::string PeerJid() const { return _has ? _state.jid : std::string(); }

			// A voice call to jid; ignored while a call is live.
			void Place(const std::string &jid);
			void Answer();
			void Decline();
			void Hangup();
			void SetMuted(bool muted);
			bool SpeakerAvailable() const { return _audio.SpeakerAvailable(); }
			bool SetSpeaker(bool on);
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

			ControlClient &_client;
			InProcCoreLink &_link;
			CallAudio _audio;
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
