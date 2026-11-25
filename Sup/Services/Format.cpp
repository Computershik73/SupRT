//
// Format.cpp
//

#include "pch.h"
#include "Services\Format.h"
#include "Data\chattime.h"
#include "Data\preview.h"
#include "Data\utf.h"

using namespace Sup::Services;
using namespace sup::data;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Globalization::DateTimeFormatting;

namespace
{
	// FILETIME's epoch (1601) to the Unix epoch, in 100 ns ticks.
	const int64_t kUnixEpochTicks = 116444736000000000LL;

	int64_t Ticks(const FILETIME &ft)
	{
		return (static_cast<int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	}
}

Format::Format(Localizer &localizer)
	: _localizer(localizer), _decimalPoint('.')
{
}

int64_t Format::NowMs()
{
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	return (Ticks(ft) - kUnixEpochTicks) / 10000;
}

int64_t Format::UtcOffsetMs()
{
	// The zone's rules applied to now (daylight saving included), as Win32
	// gives them: WinRT 8.1 has no time zone offset of its own.
	FILETIME utc;
	GetSystemTimeAsFileTime(&utc);
	SYSTEMTIME utcTime, localTime;
	FILETIME local;
	if (!FileTimeToSystemTime(&utc, &utcTime) || !SystemTimeToTzSpecificLocalTime(nullptr, &utcTime, &localTime) ||
		!SystemTimeToFileTime(&localTime, &local))
	{
		return 0;
	}
	return (Ticks(local) - Ticks(utc)) / 10000;
}

void Format::Prepare()
{
	String^ language = _localizer.Language();
	if (_time != nullptr && language == _language)
	{
		return;
	}
	auto languages = ref new Vector<String^>();
	languages->Append(language);
	_time = ref new DateTimeFormatter(L"shorttime", languages);
	_weekday = ref new DateTimeFormatter(L"dayofweek.abbreviated", languages);
	// Numeric, in the language's order: WhatsApp's CompactDateFormat (d.M / M/d).
	_shortDate = ref new DateTimeFormatter(L"month.numeric day", languages);
	_fullDate = ref new DateTimeFormatter(L"shortdate", languages);
	_dayOfWeek = ref new DateTimeFormatter(L"dayofweek.full", languages);
	_dayMonth = ref new DateTimeFormatter(L"day month.full", languages);
	_dayMonthYear = ref new DateTimeFormatter(L"day month.full year", languages);
	// Alone, so the name is the nominative ("ноябрь", not "ноября"); the year is
	// put after it here, not by the formatter, which adds "г." in Russian.
	_month = ref new DateTimeFormatter(L"month.full", languages);
	auto decimal = ref new Windows::Globalization::NumberFormatting::DecimalFormatter(languages, L"ZZ");
	decimal->FractionDigits = 1;
	decimal->IsGrouped = false;
	String^ half = decimal->Format(1.5);
	_decimalPoint = half->Length() == 3 && half->Data()[1] < 128 ? static_cast<char>(half->Data()[1]) : '.';
	_language = language;
}

String^ Format::ChatTime(int64_t tsMs)
{
	return DateOf(chatTimeStyle(tsMs, NowMs(), UtcOffsetMs()), tsMs);
}

String^ Format::DateOf(ChatTimeStyle style, int64_t tsMs)
{
	Prepare();
	DateTime when;
	when.UniversalTime = tsMs * 10000 + kUnixEpochTicks;
	switch (style)
	{
	case ChatTimeStyle::Time: return _time->Format(when);
	case ChatTimeStyle::Weekday: return _weekday->Format(when);
	case ChatTimeStyle::ShortDate: return _shortDate->Format(when);
	case ChatTimeStyle::FullDate: return _fullDate->Format(when);
	default: return L"";
	}
}

String^ Format::DayTitle(int64_t tsMs)
{
	Prepare();
	DateTime when;
	when.UniversalTime = tsMs * 10000 + kUnixEpochTicks;
	switch (dayTitleStyle(tsMs, NowMs(), UtcOffsetMs()))
	{
	case DayTitleStyle::Today: return _localizer.GetLower(L"Today");
	case DayTitleStyle::Yesterday: return _localizer.GetLower(L"Yesterday");
	case DayTitleStyle::Weekday: return _localizer.Lower(_dayOfWeek->Format(when));
	case DayTitleStyle::Date: return _localizer.Lower(_dayMonth->Format(when));
	default: return _localizer.Lower(_dayMonthYear->Format(when));
	}
}

String^ Format::MonthTitle(int64_t day)
{
	Prepare();
	// Noon UTC of the local day is that day in any zone within 12 hours.
	DateTime when;
	when.UniversalTime = (day * 86400000LL + 43200000LL) * 10000 + kUnixEpochTicks;
	const int year = sup::data::localDate(day * 86400000LL, 0).year;
	return _localizer.Lower(_month->Format(when)) + L" " + year.ToString();
}

String^ Format::BubbleTime(int64_t tsMs)
{
	const BubbleTimeStyle style = bubbleTimeStyle(tsMs, NowMs(), UtcOffsetMs());
	String^ date = DateOf(style.date, tsMs);
	return style.withTime ? date + L" " + DateOf(ChatTimeStyle::Time, tsMs) : date;
}

String^ Format::CallTime(int64_t tsMs)
{
	const ChatTimeStyle style = chatTimeStyle(tsMs, NowMs(), UtcOffsetMs());
	String^ date = DateOf(style, tsMs);
	return style == ChatTimeStyle::Weekday ? date + L" " + DateOf(ChatTimeStyle::Time, tsMs) : date;
}

String^ Format::LastSeen(int64_t unixSeconds)
{
	if (unixSeconds <= 0)
	{
		return L"";
	}
	const int64_t tsMs = unixSeconds * 1000;
	const LastSeenStyle style = lastSeenStyle(tsMs, NowMs(), UtcOffsetMs());
	if (style.day != LastSeenDay::Other)
	{
		return _localizer.Format(L"TimeFormatWithAt", _localizer.Get(style.day == LastSeenDay::Today ? L"Today"
			: L"Yesterday"), DateOf(ChatTimeStyle::Time, tsMs));
	}
	String^ date = DateOf(style.date, tsMs);
	return style.withTime ? date + L" " + DateOf(ChatTimeStyle::Time, tsMs) : date;
}

String^ Format::MuteEnd(int64_t endMs)
{
	const sup::data::MuteEnd style = muteEndStyle(endMs, NowMs(), UtcOffsetMs());
	switch (style)
	{
	case sup::data::MuteEnd::Forever:
		return _localizer.Get(L"SupMutedForever");
	case sup::data::MuteEnd::Today:
	case sup::data::MuteEnd::Tomorrow:
		return _localizer.Format(L"TimeFormatWithAt",
			_localizer.Get(style == sup::data::MuteEnd::Today ? L"Today" : L"Tomorrow"), DateOf(ChatTimeStyle::Time, endMs));
	default:
		return DateOf(ChatTimeStyle::FullDate, endMs) + L" " + DateOf(ChatTimeStyle::Time, endMs);
	}
}

String^ Format::FileSize(int64_t bytes)
{
	Prepare();
	const std::wstring s = utf16(formatFileSize(bytes, _decimalPoint));
	return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
}
