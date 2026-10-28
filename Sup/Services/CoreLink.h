//
// CoreLink.h
// The link under ControlClient (spec §7.1, §14): frames go out, frames come
// back on the UI thread. InProcCoreLink is SupCore.dll inside this process,
// PipeCoreLink the core in supd.exe; SwitchCoreLink moves between them while
// the app runs and nothing above it notices - which is why ControlClient talks
// to this class and never to sup_core_*.
//

#pragma once

#include <functional>
#include <string>

namespace Sup
{
	namespace Services
	{
		class CoreLink
		{
		public:
			typedef std::function<void(const std::string &frame)> FrameSink;

			virtual ~CoreLink() {}

			// UI thread. Never blocks; a frame posted before the core is up waits.
			virtual void Post(const std::string &frame) = 0;

			// The sink is called on the UI thread, once per frame from the core.
			void SetSink(FrameSink sink) { _sink = sink; }

		protected:
			FrameSink _sink;
		};
	}
}
