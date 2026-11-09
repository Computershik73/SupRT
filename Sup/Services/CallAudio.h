//
// CallAudio.h
// A call's sound (voip plan V2): the microphone to the core, the core's audio
// (or the ringback) to the earpiece or the speaker, through WASAPI.
//
// Why WASAPI and not MediaCapture / MediaElement: a call is 16 kHz PCM every
// 60 ms both ways, and only WASAPI gives frames that small at a steady pace;
// AudioCategory_Communications is how the phone knows it is a call (its
// volume, its routing, echo cancellation where the phone has it - probe P1).
// The category is asked for and, refused (an app that is not VoIP), dropped:
// the call goes on with plain audio and a "CallAudio:" line in the debug log.
//
// Threads. Start, Stop and the setters run on the UI thread and never wait:
// devices are activated asynchronously (ActivateAudioInterfaceAsync) and each
// runs on its own thread, event-driven, joined on the thread pool by Stop.
// OnMedia runs on the core's media thread and only queues the frame. What the
// threads share lives in a Session that each holds, so a late completion or a
// late frame after Stop finds a stopped session, never a dead object.
//
// The speaker: AudioRoutingManager where the phone lets the app use it; on a
// Lumia 930 it does not (probe P2: VoIP apps only), so both streams are
// reopened outside the call category - the earpiece as media
// (AudioCategory_ForegroundOnlyMedia), which the phone plays on the
// loudspeaker, the microphone as Other: with a call-category stream open the
// phone kept media silent. No call path, so no echo cancelling. Each reopening
// is a new generation; the older device threads see it and stop.
//
// A device that cannot be opened is logged and skipped: the call is not
// ended for it (the peer still hears us without our speaker, and so on).
//
// The self-test asks the same questions without a call (Probe) and shows the
// last lines logged (RecentLog): on the phone no debugger reads them, and a
// redeploy to attach one takes back the ID_CAP_VOIP given by hand.
//

#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "Services\InProcCoreLink.h"

namespace Sup
{
	namespace Services
	{
		class CallAudio : public InProcCoreLink::MediaSink
		{
		public:
			explicit CallAudio(InProcCoreLink &link);
			virtual ~CallAudio();

			// UI thread. Opens the microphone and the earpiece for this call.
			void Start(const std::string &callId);
			// UI thread. Closes both; their threads are joined off the UI thread.
			void Stop();
			bool Running() const { return _session != nullptr; }
			void SetMuted(bool muted);    // the microphone sends silence
			void SetRingback(bool on);    // the earpiece plays the ringback instead of the peer
			// Always: AudioRoutingManager, or the render stream reopened as media.
			bool SpeakerAvailable() const;
			bool SetSpeaker(bool on);     // false: no call's audio running

			// The core's media thread: an AUDIO frame for the earpiece.
			virtual void OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len,
				unsigned arg) override;

			// UI thread: starts opening the microphone and the earpiece in the call
			// category (initialized, never started, then closed); the function it
			// returns runs on the thread pool, waits up to 3 s and reports each
			// stream and AudioRoutingManager as self-test lines.
			static std::function<std::string()> Probe();
			// Any thread: the last lines logged since the app started, "call-log <line>".
			static std::string RecentLog();

			struct Session;

		private:
			CallAudio(const CallAudio &);
			CallAudio &operator=(const CallAudio &);

			InProcCoreLink &_link;
			std::shared_ptr<Session> _session;  // UI thread
			std::mutex _mediaLock;              // held only to copy or swap _media
			std::shared_ptr<Session> _media;    // the media thread's view of _session
		};
	}
}
