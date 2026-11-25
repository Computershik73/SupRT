//
// Format.h
// Times as the chat list, a bubble's footer and "last seen" show them (spec
// §8.7, §9, UI §6.2): which kind of time is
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

#include "Data\chattime.h"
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
			// A bubble's footer (FormatCompact, TimeDisplay.Always): "12:34",
			// "Mon 12:34", "22.10 12:34", "22.10.2026 12:34".
			Platform::String^ BubbleTime(int64_t tsMs);
			// A call log row's (FormatCompact, TimeDisplay.SameWeekOnly): "12:34",
			// "Mon 12:34", "22.10", "22.10.2026".
			Platform::String^ CallTime(int64_t tsMs);
			// Presence's "last seen ..." words without the "last seen": "today at
			// 12:34", "yesterday at 9:05", "Mon 12:34", "22.10.2026"
			// (FormatLastSeen); "" when unknown (0).
			Platform::String^ LastSeen(int64_t unixSeconds);
			// "muted until ..."'s time (FormatMuteEndTime 2.16): "today at 12:34",
			// "tomorrow at 9:00", "22.10.2026 12:34"; "always" for -1.
			Platform::String^ MuteEnd(int64_t endMs);
			// A file's size (Utils.FileSizeFormatter: "1.5 MB") with the language's
			// decimal mark; "" for none.
			Platform::String^ FileSize(int64_t bytes);

			// Now, ms since the epoch (UTC), and the local zone's offset from
			// UTC now (positive east), in ms.
			static int64_t NowMs();
			static int64_t UtcOffsetMs();

			// tsMs in one style of the chat list's ("12:34", "Mon", ...): an opened
			// group of calls shows its day and its time apart.
			Platform::String^ DateOf(sup::data::ChatTimeStyle style, int64_t tsMs);
			// The title over a day's first message (modern Metro M3, Data/chattime
			// dayTitleStyle), lower case: "today", "yesterday", "monday",
			// "12 november", "12 november 2025".
			Platform::String^ DayTitle(int64_t tsMs);
			// A month of the chat's day picker, lower case, its year after it
			// ("november 2026"): day is a local day of it (Data/chattime localDay).
			Platform::String^ MonthTitle(int64_t day);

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
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _dayOfWeek;     // "Monday"
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _dayMonth;      // "12 November"
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _dayMonthYear;  // "12 November 2025"
			Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ _month;         // "November", the name alone
			char _decimalPoint;  // the language's, as DecimalFormatter writes 1.5
		};
	}
}
