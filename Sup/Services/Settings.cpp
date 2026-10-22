//
// Settings.cpp
//

#include "pch.h"
#include "Services\Settings.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Storage;

namespace
{
	const wchar_t *const kLanguage = L"ui.language";
	const wchar_t *const kMainStyle = L"ui.mainStyle";
	const wchar_t *const kPrefsDone = L"setup.prefsDone";
	const wchar_t *const kSetupDone = L"setup.done";

	bool Flag(Windows::Foundation::Collections::IPropertySet^ values, const wchar_t *key)
	{
		String^ k = ref new String(key);
		return values->HasKey(k) && safe_cast<bool>(values->Lookup(k));
	}
}

Settings::Settings()
	: _values(ApplicationData::Current->LocalSettings->Values)
{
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

int Settings::MainStyle() const
{
	String^ k = ref new String(kMainStyle);
	return _values->HasKey(k) ? safe_cast<int>(_values->Lookup(k)) : 0;
}

void Settings::SetMainStyle(int style)
{
	_values->Insert(ref new String(kMainStyle), PropertyValue::CreateInt32(style));
}

bool Settings::PrefsDone() const
{
	return Flag(_values, kPrefsDone);
}

void Settings::SetPrefsDone(bool done)
{
	_values->Insert(ref new String(kPrefsDone), PropertyValue::CreateBoolean(done));
}

bool Settings::SetupDone() const
{
	return Flag(_values, kSetupDone);
}

void Settings::SetSetupDone(bool done)
{
	_values->Insert(ref new String(kSetupDone), PropertyValue::CreateBoolean(done));
}
