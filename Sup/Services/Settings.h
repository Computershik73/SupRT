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
			// When the call log was last looked at, ms (2.16's
			// LastSeenMissedCallTimeUtc): later missed calls are counted in the title.
			int64_t CallsSeenMs() const;
			void SetCallsSeenMs(int64_t ms);
			// The phone's app bar and status bar heights, DIP, as Controls/BarRoom
			// learnt them; 0 not yet.
			double BarHeight() const;
			void SetBarHeight(double dip);
			double StatusBarHeight() const;
			void SetStatusBarHeight(double dip);
			// The emoji keyboard's recent ones, newest first, one per line.
			Platform::String^ RecentEmoji() const;
			void SetRecentEmoji(Platform::String^ lines);

		private:
			Settings(const Settings &);
			Settings &operator=(const Settings &);

			Windows::Foundation::Collections::IPropertySet^ _values;
		};
	}
}
