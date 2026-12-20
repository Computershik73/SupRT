//
// Settings.cpp
//

#include "pch.h"
#include "Services\Settings.h"

#include <cstdio>

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Storage;

namespace
{
	const wchar_t *const kLanguage = L"ui.language";
	const wchar_t *const kPrefsDone = L"setup.prefsDone";
	const wchar_t *const kSetupDone = L"setup.done";
	const wchar_t *const kFirstSync = L"setup.firstSync";
	const wchar_t *const kBackground = L"daemon.background";
	const wchar_t *const kCompressPhotos = L"media.compress";
	const wchar_t *const kCallsSeen = L"calls.seen";
	const wchar_t *const kStatusesSeen = L"statuses.seen";
	const wchar_t *const kBarHeight = L"ui.appbarheight";  // not ui.barheight: that one could hold the navigation bar too
	const wchar_t *const kStatusHeight = L"ui.statusheight";
	const wchar_t *const kRecentEmoji = L"emoji.recent";
	const wchar_t *const kTheme = L"ui.theme";

	bool Flag(Windows::Foundation::Collections::IPropertySet^ values, const wchar_t *key)
	{
		String^ k = ref new String(key);
		return values->HasKey(k) && safe_cast<bool>(values->Lookup(k));
	}

#ifdef _DEBUG
	// tools/emu-data.py puts a signed-in LocalFolder back on a fresh emulator,
	// but LocalSettings - these values - is out of ISETool's reach. So it also
	// leaves LocalFolder\debug-settings.txt ("<language tag> <style> [<background
	// 0|1>]" - the style is read past: there is one now; the last one is how
	// the daemon's device check turns it on), taken
	// here once, before anything reads the settings, and deleted. A read of a
	// few bytes at launch on the UI thread: Debug only, and only on a fresh
	// install (no setup.done yet).
	void Seed(Windows::Foundation::Collections::IPropertySet^ values)
	{
		if (Flag(values, kSetupDone))
		{
			return;
		}
		std::wstring path = ApplicationData::Current->LocalFolder->Path->Data();
		path += L"\\debug-settings.txt";
		FILE *file = nullptr;
		if (_wfopen_s(&file, path.c_str(), L"r") != 0 || file == nullptr)
		{
			return;
		}
		wchar_t tag[32] = {};
		int style = 0;
		int background = 0;
		const int read = fwscanf_s(file, L"%31ls %d %d", tag, static_cast<unsigned>(_countof(tag)), &style, &background);
		fclose(file);
		_wremove(path.c_str());
		if (read < 2)
		{
			return;
		}
		values->Insert(ref new String(kBackground), PropertyValue::CreateBoolean(read == 3 && background != 0));
		values->Insert(ref new String(kLanguage), ref new String(tag));
		values->Insert(ref new String(kPrefsDone), PropertyValue::CreateBoolean(true));
		values->Insert(ref new String(kSetupDone), PropertyValue::CreateBoolean(true));
	}
#endif
}

Settings::Settings()
	: _values(ApplicationData::Current->LocalSettings->Values)
{
#ifdef _DEBUG
	Seed(_values);
#endif
}

String^ Settings::Language() const
{
	String^ k = ref new String(kLanguage);
	return _values->HasKey(k) ? safe_cast<String^>(_values->Lookup(k)) : L"";
}

void Settings::SetLanguage(String^ tag)
{
	_values->Insert(ref new String(kLanguage), tag);
}

bool Settings::FirstSync() const
{
	return Flag(_values, kFirstSync);
}

void Settings::SetFirstSync(bool on)
{
	_values->Insert(ref new String(kFirstSync), PropertyValue::CreateBoolean(on));
}

bool Settings::PrefsDone() const
{
	return Flag(_values, kPrefsDone);
}

void Settings::SetPrefsDone(bool done)
{
	_values->Insert(ref new String(kPrefsDone), PropertyValue::CreateBoolean(done));
}

bool Settings::Background() const
{
	return Flag(_values, kBackground);
}

void Settings::SetBackground(bool on)
{
	_values->Insert(ref new String(kBackground), PropertyValue::CreateBoolean(on));
}

bool Settings::CompressPhotos() const
{
	String^ k = ref new String(kCompressPhotos);
	return !_values->HasKey(k) || safe_cast<bool>(_values->Lookup(k));  // on until turned off
}

void Settings::SetCompressPhotos(bool on)
{
	_values->Insert(ref new String(kCompressPhotos), PropertyValue::CreateBoolean(on));
}

int64_t Settings::CallsSeenMs() const
{
	String^ k = ref new String(kCallsSeen);
	return _values->HasKey(k) ? safe_cast<int64_t>(_values->Lookup(k)) : 0;
}

void Settings::SetCallsSeenMs(int64_t ms)
{
	_values->Insert(ref new String(kCallsSeen), PropertyValue::CreateInt64(ms));
}

int64_t Settings::StatusesSeenMs() const
{
	String^ k = ref new String(kStatusesSeen);
	return _values->HasKey(k) ? safe_cast<int64_t>(_values->Lookup(k)) : 0;
}

void Settings::SetStatusesSeenMs(int64_t ms)
{
	_values->Insert(ref new String(kStatusesSeen), PropertyValue::CreateInt64(ms));
}

double Settings::BarHeight() const
{
	String^ k = ref new String(kBarHeight);
	return _values->HasKey(k) ? safe_cast<double>(_values->Lookup(k)) : 0;
}

void Settings::SetBarHeight(double dip)
{
	_values->Insert(ref new String(kBarHeight), PropertyValue::CreateDouble(dip));
}

double Settings::StatusBarHeight() const
{
	String^ k = ref new String(kStatusHeight);
	return _values->HasKey(k) ? safe_cast<double>(_values->Lookup(k)) : 0;
}

void Settings::SetStatusBarHeight(double dip)
{
	_values->Insert(ref new String(kStatusHeight), PropertyValue::CreateDouble(dip));
}

bool Settings::SetupDone() const
{
	return Flag(_values, kSetupDone);
}

void Settings::SetSetupDone(bool done)
{
	_values->Insert(ref new String(kSetupDone), PropertyValue::CreateBoolean(done));
}

String^ Settings::RecentEmoji() const
{
	String^ k = ref new String(kRecentEmoji);
	return _values->HasKey(k) ? safe_cast<String^>(_values->Lookup(k)) : L"";
}

void Settings::SetRecentEmoji(String^ lines)
{
	_values->Insert(ref new String(kRecentEmoji), lines);
}

UiTheme Settings::Theme() const
{
	String^ k = ref new String(kTheme);
	const int v = _values->HasKey(k) ? safe_cast<int>(_values->Lookup(k)) : static_cast<int>(UiTheme::Dark);
	return v >= static_cast<int>(UiTheme::System) && v <= static_cast<int>(UiTheme::Light) ? static_cast<UiTheme>(v)
		: UiTheme::Dark;
}

void Settings::SetTheme(UiTheme theme)
{
	_values->Insert(ref new String(kTheme), PropertyValue::CreateInt32(static_cast<int>(theme)));
}
