//
// InProcCoreLink.h
// CoreLink over SupCore.dll in this process (Shared/sup_core.h).
//
// Threads: Open and Post on the UI thread; sup_core_open runs on the thread
// pool (it creates the data folder and starts the core's threads), never on
// the UI thread. The core calls OnFrame on its dispatch thread; the bytes are
// copied and handed to the UI thread, where the sink runs - so everything
// above this class lives on the UI thread and needs no lock.
//
// Lifetime: one per process (AppHost), so OnFrame's raw `this` never outlives
// the object. sup_core_close is not called on a normal exit - the process
// ends, and the core is crash-safe by design (spec §7.4) - only by Close, when
// the background is switched on and supd's core takes sup.db (background
// setup design §4: one core on the database, so this one closes first).
// Open and Close may alternate.
//
// A call's media (voip spec §3.4) takes the C ABI's media channel, not the
// frame path above (the UI thread): the core calls OnMediaFromCore on the
// call's media thread and it goes straight to the MediaSink (CallAudio), which
// copies and returns; PostMedia hands the app's captured frames over from any
// thread. Both read the core and the sink through atomics. Passing the media
// callback is what turns calls on in the core - supd's core gets none.
// PostMedia must not race Close: the call's audio stops before the core may
// close (AppHost refuses the background switch while a call is live).
//

#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "Services\CoreLink.h"
#include "sup_core.h"

namespace Sup
{
	namespace Services
	{
		class InProcCoreLink : public CoreLink
		{
		public:
			explicit InProcCoreLink(Windows::UI::Core::CoreDispatcher^ dispatcher);

			// UI thread. done(result) runs on the UI thread with a SUP_* code.
			void Open(std::function<void(int result)> done);
			// UI thread. sup_core_close on the thread pool; done() on the UI thread
			// after the last of this core's frames was handed to the sink. Called
			// while Open is still running, it closes once that finishes.
			void Close(std::function<void()> done);

			virtual void Post(const std::string &frame) override;

			// A call's media from the core, on the core's media thread: copy and
			// return at once; never call back into the link from it.
			struct MediaSink
			{
				virtual ~MediaSink() {}
				virtual void OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len,
					unsigned arg) = 0;
			};
			// UI thread; nullptr: the core's media frames are dropped.
			void SetMediaSink(MediaSink *sink) { _mediaSink = sink; }
			// Any thread, never blocks (sup_core_media_post); false: no core open.
			bool PostMedia(unsigned kind, const std::string &callId, const unsigned char *data, unsigned len,
				unsigned arg);

		private:
			InProcCoreLink(const InProcCoreLink &);             // = delete (not in MSVC 2013's
			InProcCoreLink &operator=(const InProcCoreLink &);  // implicit move rules: spelled out)

			static void SUP_CALL OnFrame(void *ctx, const unsigned char *frame, unsigned len);
			static void SUP_CALL OnMediaFromCore(void *ctx, unsigned kind, const char *callId,
				const unsigned char *data, unsigned len, unsigned arg);

			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			sup_core *_core;                    // UI thread
			bool _opening;                      // UI thread: sup_core_open is running
			std::function<void()> _closeAfterOpen;  // UI thread: a Close that came meanwhile
			std::vector<std::string> _pending;  // UI thread: posted before the core opened
			std::atomic<sup_core *> _mediaCore;    // _core, for the media threads
			std::atomic<MediaSink *> _mediaSink;
		};
	}
}
