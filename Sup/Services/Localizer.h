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
// Texts made in code (chat previews, times) are not Loc.Key's: their owners
// Subscribe and make them again after a switch.
// UI thread only; one instance, owned by AppHost.
//

#pragma once

#include <functional>
#include <utility>
#include <vector>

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
			// WhatsApp's app bar labels (Localizable.StringForKey): the string in
			// lower case, by the language's rules - but German's, as it is
			// (Extensions.ToLangFriendlyLower).
			Platform::String^ GetLower(Platform::String^ key) const;
			// PageTitlePanel's small title: the string in upper case, by the
			// language's rules (German's too).
			Platform::String^ GetUpper(Platform::String^ key) const;
			// Any text so (a name in a small title).
			Platform::String^ Upper(Platform::String^ text) const { return MapCase(text, LCMAP_UPPERCASE); }
			// And in lower case, as GetLower (German keeps its capitals): a day's
			// title over the chat's messages.
			Platform::String^ Lower(Platform::String^ text) const;
			// A string with a count (keys ...Plural): the form WhatsApp's rules
			// pick for n in the language of the moment, {0} replaced by n
			// (Data/plurals, Plurals.GetString).
			Platform::String^ GetPlural(Platform::String^ key, int64_t n) const;
			// The string with {0} and {1} replaced (WhatsApp's string.Format of
			// its resources, Bidi.Format without the direction marks: no RTL
			// language here, main spec §8.7).
			Platform::String^ Format(Platform::String^ key, Platform::String^ a0, Platform::String^ a1 = nullptr) const;
			Platform::String^ Language() const { return _language; }

			// fn runs after every SetLanguage, once Loc.Key strings are switched;
			// it may unsubscribe from inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			Localizer(const Localizer &);
			Localizer &operator=(const Localizer &);
			// LCMapStringEx in the language of the moment (flags: LCMAP_*CASE).
			Platform::String^ MapCase(Platform::String^ value, unsigned long flags) const;

			Windows::ApplicationModel::Resources::Core::ResourceMap^ _map;
			Windows::ApplicationModel::Resources::Core::ResourceContext^ _context;
			Platform::String^ _language;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}
