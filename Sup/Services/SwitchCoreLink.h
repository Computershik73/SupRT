//
// SwitchCoreLink.h
// The one CoreLink ControlClient keeps while the app moves between its own
// core (InProcCoreLink) and supd's (PipeCoreLink) without a restart
// (background setup design §4). ControlClient holds a reference to its link
// for life; this is that link, and Use() points it at the real one.
//
// Frames out go to the current link. Frames in are heard only from the
// current link: a closed core's late frames (queued on the dispatcher before
// its Close finished) are dropped, so nothing of the old core reaches
// ControlClient once AppHost has switched. AppHost keeps the order that makes
// this safe - the old core closed before the new one opens: one core on
// sup.db at a time.
//
// UI thread only, as every CoreLink's sink. Header-only plain C++ (no WinRT):
// tst_switchlink builds it on the host.
//

#pragma once

#include "Services/CoreLink.h"

namespace Sup
{
	namespace Services
	{
		class SwitchCoreLink : public CoreLink
		{
		public:
			SwitchCoreLink() : _current(0) {}

			// The links outlive this (AppHost owns all three).
			void Use(CoreLink &link)
			{
				_current = &link;
				SwitchCoreLink *self = this;
				CoreLink *mine = &link;
				link.SetSink([self, mine](const std::string &frame)
				{
					if (self->_current == mine && self->_sink)
					{
						self->_sink(frame);
					}
				});
			}

			virtual void Post(const std::string &frame) override
			{
				if (_current)
				{
					_current->Post(frame);
				}
			}

		private:
			SwitchCoreLink(const SwitchCoreLink &);
			SwitchCoreLink &operator=(const SwitchCoreLink &);

			CoreLink *_current;
		};
	}
}
