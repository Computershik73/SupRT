//
// Format.h
// Times as the chat list shows them (spec §8.7, §9): which kind of time is
// WhatsApp's rule (Data/chattime, host-tested); the words are the system's
// DateTimeFormatter in the interface language, so "Mon" and "22.10" read as
// the phone reads them in that language, and the local time zone is the
// phone's. The formatters are made once per language: a DateTimeFormatter
// is not cheap, and a list asks for hundreds of times at once.
//
// UI thread only; one instance, owned by AppHost.
//

#pragma once

#include <stdint.h>

#include "Services\Localizer.h"

namespace Sup
{
	namespace Services
	{
		class Format
		{
		public:
			explicit Format(Services::Localizer &localizer);

			// "12:34", "Mon", "22.10", "22.10.2026"; "" for no time (tsMs <= 0).
			Platform::String^ ChatTime(int64_t tsMs);

			// Now, ms since the epoch (UTC), and the local zone's offset from
			// UTC now (positive east), in ms.
			static int64_t NowMs();
			static int64_t UtcOffsetMs();

		private:
			Format(const Format &);
			Format &operator=(const Format &);

			void Prepare();

			Services::Localizer &_localizer;
			Platform::String^ _language;  // of the formatters below
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _time;
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _weekday;
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _shortDate;
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _fullDate;
		};
	}
}
