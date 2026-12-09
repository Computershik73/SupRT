//
// VoicePlayer.h
// Voice notes and audio files played in the bubble, as WhatsApp 2.16 did -
// not by the phone's music app (UI spec §6.2, plan U3's "the voice stage").
//
// WinRT 8.1 plays no Opus, so a voice note (or any .ogg / .opus) is first
// made a 16 kHz WAV by the core's sup_voice_decode on a worker thread, kept
// in LocalFolder\sup\voicecache\<msgId>.wav for the next play; other audio
// (mp3, m4a, aac, wav) plays from its own file. The player is the page's
// MediaElement (SetElement: a MediaElement plays only in the visual tree);
// one message at a time - a tap on another stops the first, the page going
// stops it all. It plays only what a tap opened: no AutoPlay, and a stopped
// element keeps no source (the chat page is cached, and its element played
// the last note again each time the page came back). Bubbles follow it by Subscribe: which message, playing or
// paused, how far - a DispatcherTimer reads the position 10 times a second
// while it plays.
//
// Seek (the bubble's bar, a Slider: the user, 2026-11-17): the one playing or
// paused moves there; another note keeps the place (PendingFraction) and
// starts from it when played - WhatsApp's way, a touch on the bar does not
// start playing. One place kept at a time.
//
// UI thread only.
//

#pragma once

#include <stdint.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Sup
{
	namespace Services
	{
		class VoicePlayer
		{
		public:
			VoicePlayer();

			void SetElement(Windows::UI::Xaml::Controls::MediaElement^ element);
			// Plays msgId's file (the core's path, UTF-8), pauses it, or goes on.
			void Toggle(int64_t msgId, const std::string &path);
			void Stop();

			int64_t Current() const { return _msgId; }  // 0: none
			bool Playing() const { return _playing; }
			double Fraction() const;   // 0..1 of the current one
			int PositionSeconds() const;
			// To fraction (0..1) of msgId: at once if it is the current one, else kept for its play.
			void Seek(int64_t msgId, double fraction);
			// The place kept for msgId by Seek; 0 for none.
			double PendingFraction(int64_t msgId) const { return msgId == _seekMsg ? _seekFraction : 0; }

			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			void Open(int64_t msgId, Platform::String^ file);
			void Notify();

			Platform::WeakReference _element;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			Windows::Foundation::EventRegistrationToken _endedToken, _failedToken, _openedToken;
			int64_t _msgId;
			bool _playing;
			int64_t _seekMsg;      // Seek's note not open yet; 0 none
			double _seekFraction;
			unsigned _generation;  // an open older than the last Toggle is dropped
			int _nextId;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
		};
	}
}
