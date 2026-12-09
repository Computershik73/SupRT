//
// UiScheduler.h
// The state machines' clock on the UI thread (Data/hsm.h setScheduler): "call
// this once ms have passed", on the thread that asked. A ThreadPoolTimer and
// the asking thread's dispatcher, as CallVideo's keyframe wait did: the
// system keeps a pending ThreadPoolTimer alive by itself, and nothing has to
// be cancelled - the machine drops a late call (its state was left, or it is
// gone).
//

#pragma once

#include "Data\hsm.h"

namespace Sup
{
	namespace Services
	{
		// For a machine used on a thread with a CoreWindow (the UI's).
		sup::hsm::Scheduler UiScheduler();
	}
}
