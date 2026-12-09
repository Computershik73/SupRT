//
// NamedPipe.h
// The app's end of the daemon's control channel (дизайн фона §3): a named
// pipe the app serves and supd.exe dials. Plain Win32 in the desktop
// partition, without WinRT and the PCH, like AppContainer.cpp: the Phone SDK
// declares no named pipes, ACLs or overlapped results; the phone's KERNELBASE
// exports them and lib/appimports links them.
//
// Why this way round, and these names - measured on WP8.1 by EchoHelper:
//   - an app container cannot be the *client* of a pipe served from outside
//     (ERROR_NOT_SUPPORTED_IN_APPCONTAINER), so the app serves;
//   - it may create a pipe only in its own namespace,
//     \\.\pipe\Sessions\<session>\AppContainerNamedObjects\<package SID>\...
//     (5 in the global one); SYSTEM - the daemon - dials it there;
//   - an app-container token passes the pipe's access check only if the DACL
//     grants both its user SID and its package SID; either alone gives 5.
//     The DACL is SYSTEM + both, nothing else.
//
// Threads: one pipe thread does all I/O, overlapped, and calls back on it.
// Send is any thread: frames queue and the pipe thread writes them in order.
// Frames queued while no daemon is connected wait for the next one; a frame
// written into a link that then breaks is lost (the core re-syncs on Hello).
// The greeting goes first on every connection: the daemon's core outlives
// this app, so a reconnect must handshake again and restate what the core
// must not guess - kGreetings slots, sent in slot order (PipeCoreLink: the
// Hello, then the last SetForeground).
//
// The namespace is Sup::Native, not Sup::Platform (see AppContainer.h).
//

#pragma once

#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace Sup
{
	namespace Native
	{
		class PipeServer
		{
		public:
			typedef std::function<void(const std::string &frame)> FrameFn;

			PipeServer();
			~PipeServer();

			// This app's pipe namespace after \\.\pipe\ ("Sessions\1\AppContainer
			// NamedObjects\S-1-15-2-...\"), or "" when the token does not say.
			static std::wstring LocalNamespace();

			// Writes `announce` (the pipe's name after \\.\pipe\, UTF-8) where the
			// daemon looks for it, then serves \\.\pipe\<name> until Close or the
			// object dies: accept, pump, accept again. onFrame runs on the pipe
			// thread. false (and nothing started) if the pipe cannot be created.
			bool Listen(const std::wstring &name, const std::wstring &announce, FrameFn onFrame);
			// Any thread but the pipe's: stops serving, drops the daemon and the
			// frames queued for it, deletes the announce file (supd stops
			// dialling). The greetings stay; Listen serves again. The app's own
			// core takes over after it (background setup design §4).
			void Close();

			void Send(const std::string &frame);
			static const int kGreetings = 2;
			// Replaces greeting `slot`; sent now too if a daemon is connected.
			void Greet(int slot, const std::string &frame);
			// A daemon is on the pipe now (any thread): the background's status.
			bool Connected() const;

		private:
			PipeServer(const PipeServer &);
			PipeServer &operator=(const PipeServer &);

			void Run();
			bool Pump();          // one connection; false when stopping
			bool WriteAll(const std::string &bytes);

			void *_pipe;          // HANDLE
			void *_stop;          // events: manual-reset
			void *_outReady;
			void *_ioDone;
			void *_writeDone;
			FrameFn _onFrame;
			std::wstring _announce;
			std::thread _thread;

			mutable std::mutex _lock;  // guards the three below; never held across I/O
			std::deque<std::string> _out;
			std::string _greeting[kGreetings];
			bool _connected;
		};
	}
}
