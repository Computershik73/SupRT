//
// Settings.h
// The app's own choices, typed, over ApplicationData's LocalSettings (spec
// §7.1). Written as each is made - the setup wizard saves on every "next" - so
// a run cut short resumes where it stopped.
// Debug builds take a seed of them from LocalFolder on a fresh install
// (tools/emu-data.py: a saved sign-in put back on a reset emulator).
//
// UI thread only; one instance, owned by AppHost.
//

#pragma once

namespace Sup
{
	namespace Services
	{
		// The look (modern Metro spec §3): the phone's own theme, or one of
		// three. Black is the dark theme with Sup's chrome black too.
		enum class UiTheme { System = 0, Dark = 1, Black = 2, Light = 3 };

		class Settings
		{
		public:
			Settings();

			Platform::String^ Language() const;  // "" not chosen yet
			void SetLanguage(Platform::String^ tag);
			bool PrefsDone() const;               // language and notifications chosen
			void SetPrefsDone(bool done);
			bool SetupDone() const;               // signed in through the wizard
			void SetSetupDone(bool done);
			// The wizard just signed in and the phone's chats are still coming
			// (the main page says so until they stop: Data/mainstatus SyncWatch).
			bool FirstSync() const;
			void SetFirstSync(bool on);
			// The core lives in supd.exe, not in this process (AppHost, read at
			// launch). Off by default; the toggle and supd's install come later.
			bool Background() const;
			void SetBackground(bool on);
			// A photo picked to send goes at 1600 on its long side (on, the
			// default, as WhatsApp's) or as it is, a Lumia's __highres too
			// (Services/PickerContinuation).
			bool CompressPhotos() const;
			void SetCompressPhotos(bool on);
			// When the call log was last looked at, ms (2.16's
			// LastSeenMissedCallTimeUtc): later missed calls are counted in the title.
			int64_t CallsSeenMs() const;
			void SetCallsSeenMs(int64_t ms);
			// The newest status shown when the statuses tab was last left: newer
			// ones carry the accent's stripe (Views/StatusGrid).
			int64_t StatusesSeenMs() const;
			void SetStatusesSeenMs(int64_t ms);
			// The phone's app bar and status bar heights, DIP, as Controls/BarRoom
			// learnt them; 0 not yet.
			double BarHeight() const;
			void SetBarHeight(double dip);
			double StatusBarHeight() const;
			void SetStatusBarHeight(double dip);
			// The emoji keyboard's recent ones, newest first, one per line.
			Platform::String^ RecentEmoji() const;
			void SetRecentEmoji(Platform::String^ lines);
			// Taken at launch only (App::App): Dark until chosen, so an
			// upgrade looks as before.
			UiTheme Theme() const;
			void SetTheme(UiTheme theme);

		private:
			Settings(const Settings &);
			Settings &operator=(const Settings &);

			Windows::Foundation::Collections::IPropertySet^ _values;
		};
	}
}
