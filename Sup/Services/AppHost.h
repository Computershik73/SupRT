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

#pragma once

#include "Data\reader.h"
#include "Services\ControlClient.h"
#include "Services\Format.h"
#include "Services\InProcCoreLink.h"
#include "Services\Localizer.h"
#include "Services\NetworkMonitor.h"
#include "Services\PipeCoreLink.h"
#include "Services\Settings.h"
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
			ViewModels::MessageModel &Messages() { return _messages; }
			// ApplicationData's LocalFolder (LocalState), UTF-8: the core's files
			// are under it (Data/rows localFileUri).
			const std::string &LocalFolder() const { return _localFolder; }

			void Suspend();
			void Resume();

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
			// (Settings::Background, read once at launch): never both - sup.db
			// has one writer. The other link is built and never opened.
			InProcCoreLink _link;
			PipeCoreLink _pipeLink;
			bool _background;
			CoreLink &_activeLink;
			ControlClient _client;  // after _activeLink: it registers itself as the link's sink
			sup::data::Reader _reader;
			ViewModels::ChatListModel _chats;       // after _client and _reader: they serve it
			ViewModels::ContactListModel _contacts;
			ViewModels::MessageModel _messages;     // the one chat page's
		};
	}
}
