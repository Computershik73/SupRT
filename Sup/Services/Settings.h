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
			int MainStyle() const;                // 0 Zune (default), 1 Metro
			void SetMainStyle(int style);
			bool PrefsDone() const;               // language, style and notifications chosen
			void SetPrefsDone(bool done);
			bool SetupDone() const;               // signed in through the wizard
			void SetSetupDone(bool done);
			// The core lives in supd.exe, not in this process (AppHost, read at
			// launch). Off by default; the toggle and supd's install come later.
			bool Background() const;
			void SetBackground(bool on);

		private:
			Settings(const Settings &);
			Settings &operator=(const Settings &);

			Windows::Foundation::Collections::IPropertySet^ _values;
		};
	}
}
