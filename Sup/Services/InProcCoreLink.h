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
// Lifetime: one per process (AppHost). sup_core_close is not called on a
// normal exit - the process ends, and the core is crash-safe by design (spec
// §7.4) - so OnFrame's raw `this` never outlives the object.
//

#pragma once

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

			// UI thread, once. done(result) runs on the UI thread with a SUP_* code.
			void Open(std::function<void(int result)> done);

			virtual void Post(const std::string &frame) override;

		private:
			InProcCoreLink(const InProcCoreLink &);             // = delete (not in MSVC 2013's
			InProcCoreLink &operator=(const InProcCoreLink &);  // implicit move rules: spelled out)

			static void SUP_CALL OnFrame(void *ctx, const unsigned char *frame, unsigned len);

			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			sup_core *_core;                    // UI thread
			std::vector<std::string> _pending;  // UI thread: posted before the core opened
		};
	}
}
