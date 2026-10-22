//
// Localizer.h
// The interface language, switched live (spec §9). Strings come from the
// PRI's "Resources" map through a ResourceContext of our own whose Languages
// is the chosen language alone: the default context follows
// PrimaryLanguageOverride only after a restart on 8.1, which is also why
// x:Uid is not used. PrimaryLanguageOverride is still set, so the next launch
// and the system's own parts (pickers, the keyboard) start in that language.
//
// A missing key reads as the key itself: visible at once, never a blank.
// UI thread only; one instance, owned by AppHost.
//

#pragma once

namespace Sup
{
	namespace Services
	{
		class Localizer
		{
		public:
			Localizer();

			// Switches every string with a Loc.Key at once (Controls::Loc::Refresh).
			void SetLanguage(Platform::String^ tag);
			Platform::String^ Get(Platform::String^ key) const;
			Platform::String^ Language() const { return _language; }

		private:
			Localizer(const Localizer &);
			Localizer &operator=(const Localizer &);

			Windows::ApplicationModel::Resources::Core::ResourceMap^ _map;
			Windows::ApplicationModel::Resources::Core::ResourceContext^ _context;
			Platform::String^ _language;
		};
	}
}
