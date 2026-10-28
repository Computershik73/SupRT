//
// Injector.h
// Runs commands in CMD Injector's console from the app itself (background
// setup design §3: installing and removing supd without the user typing it): a
// telnet client on 127.0.0.1:23 driving sup::data::CommandRun (Data/cmdconsole.h
// says how the console is typed into). Every command typed and every answer
// goes to say(), so the user sees exactly what ran on the phone as SYSTEM;
// the markers are bookkeeping and are not said. Proven on a Lumia 930 by
// SupPipeLab first.
//
// Probe() is whether CMD Injector answers at all - what the wizard and the
// settings grey the background out by. It connects and closes; nothing is typed.
//
// UI thread only: the socket's continuations come back to it and the timer
// ticks on it, so no locks. Pending operations hold the object
// (shared_from_this); the timer holds it weakly, so dropping the owner's
// pointer after Stop() frees it. Stop() closes the socket, which ends a
// connect CMD Injector never answers (it serves two sessions; a third hangs).
//

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Data\cmdconsole.h"

namespace Sup
{
	namespace Services
	{
		class Injector : public std::enable_shared_from_this<Injector>
		{
		public:
			typedef std::function<void(const std::string &line)> Say;
			typedef std::function<void(bool ok)> Done;

			Injector(const std::vector<sup::data::Command> &commands, Say say, Done done);
			void Start();
			void Stop();
			// The console answered: something may have been typed. A run that
			// never connected changed nothing on the phone.
			bool Connected() const { return _connected; }

			// done(true) if 127.0.0.1:23 accepts within 3 s; called once, on the UI thread.
			static void Probe(std::function<void(bool reachable)> done);

		private:
			void Read();
			void Write(const std::string &bytes);
			void Type(const std::vector<std::string> &lines);
			void Report();
			void Finish(bool ok, const std::string &why);

			sup::data::TelnetText _telnet;
			sup::data::CommandRun _run;
			std::string _text;     // the console's text since connect
			size_t _reported;      // finished commands already said
			bool _connected;
			bool _over;
			Say _say;
			Done _done;
			Windows::Networking::Sockets::StreamSocket^ _socket;
			Windows::Storage::Streams::DataReader^ _reader;
			Windows::UI::Xaml::DispatcherTimer^ _timer;
			concurrency::task<void> _writes;  // one write at a time, in order
		};
	}
}
