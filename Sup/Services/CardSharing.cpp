//
// CardSharing.cpp
//

#include "pch.h"
#include "Services\CardSharing.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Data\vcard.h"
#include "Services\AppHost.h"

#include <cmath>
#include <iomanip>
#include <sstream>

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel::Contacts;
using namespace Windows::Devices::Geolocation;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	std::string Utf8(String^ s)
	{
		return s != nullptr ? sup::data::utf8(s->Data(), s->Length()) : std::string();
	}

	void Tell(String^ text)
	{
		auto dialog = ref new Windows::UI::Popups::MessageDialog(text);
		create_task(dialog->ShowAsync()).then([](task<Windows::UI::Popups::IUICommand^> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
		});
	}

	TimeSpan Seconds(int s)
	{
		TimeSpan t;
		t.Duration = s * 10000000LL;
		return t;
	}
}

void CardSharing::ShareLocation(String^ jid)
{
	auto geo = ref new Geolocator();
	geo->DesiredAccuracyInMeters = ref new Platform::Box<unsigned int>(50);
	// A fix up to a minute old will do; at most 20 s to get one.
	create_task(geo->GetGeopositionAsync(Seconds(60), Seconds(20))).then([jid](task<Geoposition^> t)
	{
		Localizer &loc = AppHost::Current().Localizer();
		Geoposition^ position;
		try
		{
			position = t.get();
		}
		catch (Exception^)
		{
		}
		if (position == nullptr)
		{
			Tell(loc.Get(L"LocationFailure"));  // off in the phone's settings, or no fix
			return;
		}
		const BasicGeoposition at = position->Coordinate->Point->Position;
		std::wostringstream where;
		where << std::fixed << std::setprecision(5) << at.Latitude << L", " << at.Longitude;
		auto body = ref new TextBlock();
		body->Text = ref new String(where.str().c_str());
		auto dialog = ref new ContentDialog();
		dialog->Title = loc.Get(L"ShareLocation");
		dialog->Content = body;
		dialog->PrimaryButtonText = loc.Get(L"SendThisLocation");
		dialog->SecondaryButtonText = loc.Get(L"Cancel");
		const int64_t lat = static_cast<int64_t>(std::floor(at.Latitude * 1e7 + 0.5));
		const int64_t lon = static_cast<int64_t>(std::floor(at.Longitude * 1e7 + 0.5));
		create_task(dialog->ShowAsync()).then([jid, lat, lon](task<ContentDialogResult> shown)
		{
			try
			{
				if (shown.get() == ContentDialogResult::Primary)
				{
					AppHost::Current().Client().SendLocation(Utf8(jid), lat, lon, std::string(), std::string());
				}
			}
			catch (Exception^)
			{
			}
		}, task_continuation_context::use_current());
	}, task_continuation_context::use_current());
}

void CardSharing::ShareContact(String^ jid)
{
	auto picker = ref new ContactPicker();
	picker->DesiredFieldsWithContactFieldType->Append(ContactFieldType::PhoneNumber);
	create_task(picker->PickContactAsync()).then([jid](task<Contact^> t)
	{
		Contact^ person;
		try
		{
			person = t.get();
		}
		catch (Exception^)
		{
		}
		if (person == nullptr)
		{
			return;  // the picker was left
		}
		const std::string me = AppHost::Current().Client().CurrentState().me;
		std::vector<std::string> phones, digits, emails;
		for (unsigned i = 0; i < person->Phones->Size; ++i)
		{
			const std::string number = Utf8(person->Phones->GetAt(i)->Number);
			phones.push_back(number);
			digits.push_back(sup::data::internationalDigits(number, sup::data::bareJid(me)));
		}
		for (unsigned i = 0; i < person->Emails->Size; ++i)
		{
			emails.push_back(Utf8(person->Emails->GetAt(i)->Address));
		}
		const std::string name = Utf8(person->DisplayName);
		AppHost::Current().Client().SendContact(Utf8(jid), name, sup::data::makeVcard(name, phones, digits, emails));
	}, task_continuation_context::use_current());
}
