//
// AppHost.h
// The app's composition root (spec §7.1): owns the services for the life of
// the process. Pages take what they need from AppHost::Current() and never
// create services themselves.
//
// UI thread only. The instance is a plain static pointer set once in Start,
// not a function-local static: MSVC 2013 does not make those thread-safe.
//
// The Reader is the one exception to "UI thread": its own thread reads
// sup.db; what it posts back comes through the window's dispatcher.
//
// One core on sup.db at any moment, the switch included (background setup
// design §4): UseBackground points ControlClient's SwitchCoreLink at the new
// link first (what is posted meanwhile waits there, the old core's late frames
// are dropped), closes the old core, and only then opens the new one.
//

#pragma once

#include "Data\reader.h"
#include "Services\CallService.h"
#include "Services\ControlClient.h"
#include "Services\Format.h"
#include "Services\InProcCoreLink.h"
#include "Services\LiveTile.h"
#include "Services\Localizer.h"
#include "Services\NetworkMonitor.h"
#include "Services\PipeCoreLink.h"
#include "Services\SwitchCoreLink.h"
#include "Services\VoicePlayer.h"
#include "Services\Settings.h"
#include "ViewModels\CallLogModel.h"
#include "ViewModels\ChatListModel.h"
#include "ViewModels\ContactListModel.h"
#include "ViewModels\MessageModel.h"

namespace Sup
{
	namespace Services
	{
		class AppHost
		{
		public:
			// App::OnLaunched, once, on the UI thread: builds the services and
			// opens the core off the UI thread.
			static void Start(Windows::UI::Core::CoreDispatcher^ dispatcher);
			static AppHost &Current();

			ControlClient &Client() { return _client; }
			Services::Settings &Settings() { return _settings; }
			Services::Localizer &Localizer() { return _localizer; }
			NetworkMonitor &Network() { return _network; }
			Services::Format &Format() { return _format; }
			sup::data::Reader &Reader() { return _reader; }
			ViewModels::ChatListModel &Chats() { return _chats; }
			ViewModels::ContactListModel &Contacts() { return _contacts; }
			ViewModels::CallLogModel &CallLog() { return _callLog; }
			ViewModels::MessageModel &Messages() { return _messages; }
			// A chat's title as shown (UTF-8 in): our chat with ourselves is
			// SupSelfChat ("Saved messages", the user's ask), not our number.
			Platform::String^ ChatTitle(const std::string &jid, const std::string &title);
			// The core in this process: its media channel (voip spec §3.4).
			InProcCoreLink &InProcLink() { return _link; }
			// Calls work only with the core in this process (voip spec §3.7) and
			// once it has answered Hello.
			bool CallsAvailable() const { return !_background && _client.IsReady(); }
			Services::CallService &Calls() { return _calls; }
			Services::VoicePlayer &Voice() { return _voice; }
			// ApplicationData's LocalFolder (LocalState), UTF-8: the core's files
			// are under it (Data/rows localFileUri).
			const std::string &LocalFolder() const { return _localFolder; }

			void Suspend();
			void Resume();

			// Moves the core into supd.exe (on) or back into this process (off)
			// without a restart; done(ok) on the UI thread when the new link is
			// open. off is refused (done(false)) while a daemon is on the pipe:
			// its core still holds sup.db. Also refused while a switch runs.
			// Settings::Background is the caller's to write.
			void UseBackground(bool on, std::function<void(bool ok)> done);
			// The core is supd's now.
			bool BackgroundActive() const { return _background; }
			// Polls every 500 ms for up to 15 s: connected - a daemon is on the
			// pipe and has answered Hello; !connected - no daemon on the pipe.
			// done(ok) once, on the UI thread.
			void WaitForDaemon(bool connected, std::function<void(bool ok)> done);

		private:
			explicit AppHost(Windows::UI::Core::CoreDispatcher^ dispatcher);
			AppHost(const AppHost &);
			AppHost &operator=(const AppHost &);

			static AppHost *s_current;

			std::string _localFolder;  // see LocalFolder()
			Services::Settings _settings;
			Services::Localizer _localizer;  // in Settings' language from the start
			Services::Format _format;
			NetworkMonitor _network;
			// The core in this process, or in supd.exe when the background is on
			// (Settings::Background at launch, UseBackground after): never both -
			// sup.db has one writer. _switch leads to the one in use.
			InProcCoreLink _link;
			PipeCoreLink _pipeLink;
			SwitchCoreLink _switch;
			bool _background;
			bool _switching;        // UseBackground is closing one core and opening the other
			ControlClient _client;  // after _switch: it registers itself as the link's sink
			CallService _calls;     // after _client and _link: it serves them
			LiveTile _tile;         // after _client
			VoicePlayer _voice;
			sup::data::Reader _reader;
			ViewModels::ChatListModel _chats;       // after _client and _reader: they serve it
			ViewModels::ContactListModel _contacts;
			ViewModels::CallLogModel _callLog;
			ViewModels::MessageModel _messages;     // the one chat page's
		};
	}
}
