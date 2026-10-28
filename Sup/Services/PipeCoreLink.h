//
// PipeCoreLink.h
// CoreLink to the core inside supd.exe, the background daemon (дизайн фона
// §3), over the pipe this app serves (Platform/NamedPipe.h says why the app
// serves). The same frames as InProcCoreLink; ControlClient does not know
// which link it has. AppHost picks this one when the background is on - then
// no core runs in this process: sup.db has one writer.
//
// Threads: Open and Post on the UI thread. Listening (the token, the pipe,
// the announce file) runs on the thread pool; frames from the daemon arrive on
// the pipe's thread and are copied to the UI thread, where the sink runs.
//
// Hello and the last SetForeground are the pipe's greeting, not queued
// frames: the daemon's core outlives this app and a reconnect (the daemon
// restarted, or dropped a frozen app) must handshake again before anything
// else - and say whether the app is in front, since supd tells the core
// "away" whenever the pipe breaks.
//
// Lifetime: one per process (AppHost), never deleted - as InProcCoreLink.
// Open and Close may alternate as the background is switched on and off.
//

#pragma once

#include <functional>
#include <string>

#include "Platform\NamedPipe.h"
#include "Services\CoreLink.h"

namespace Sup
{
	namespace Services
	{
		class PipeCoreLink : public CoreLink
		{
		public:
			explicit PipeCoreLink(Windows::UI::Core::CoreDispatcher^ dispatcher);

			// UI thread, once. done(result) runs on the UI thread: SUP_OK when the
			// pipe is served (the daemon dials it in its own time), SUP_E_IO if not.
			void Open(std::function<void(int result)> done);
			// UI thread. Stops serving the pipe (supd sees the app gone and stops
			// dialling); done() on the UI thread, after which Open serves again.
			// The background is being switched off (background setup design §4).
			void Close(std::function<void()> done);

			virtual void Post(const std::string &frame) override;
			// A daemon is on the pipe now: what a background status line shows.
			bool DaemonConnected() const { return _server.Connected(); }

		private:
			PipeCoreLink(const PipeCoreLink &);
			PipeCoreLink &operator=(const PipeCoreLink &);

			void OnFrame(const std::string &frame);

			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			Native::PipeServer _server;
		};
	}
}
