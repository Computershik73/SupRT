//
// VoiceRecorder.h
// A voice note recorded in the chat (2.16's AudioRecording, press and hold
// the microphone): MediaCapture records the microphone to a 16 kHz mono PCM
// WAV in LocalFolder\sup\outbox - WinRT 8.1 has no Opus encoder, and WAV is
// what the core's sup_voice_encode takes - and on Stop(send) the core makes
// it WhatsApp's Ogg/Opus on a worker thread; the WAV is deleted either way.
//
// A Stop that comes while the capture is still starting (a quick release) is
// kept and done once it has started. Shorter than a second is no message, as
// WhatsApp's. The state lives in a shared_ptr: the continuations outlive the
// panel that made the recorder when the page goes mid-recording.
//
// UI thread only.
//

#pragma once

#include <functional>
#include <memory>
#include <string>

namespace Sup
{
	namespace Services
	{
		class VoiceRecorder
		{
		public:
			VoiceRecorder();

			// started(false): the microphone could not be had (a call holds it,
			// no permission); nothing is recording then.
			void Start(std::function<void(bool started)> started);
			// done(path of the Ogg/Opus) when sent; done("") when cancelled, too
			// short or failed.
			void Stop(bool send, std::function<void(const std::wstring &ogg)> done);
			bool Active() const;
			int Seconds() const;  // since the capture began

			struct State;  // VoiceRecorder.cpp

		private:
			std::shared_ptr<State> _state;
		};
	}
}
