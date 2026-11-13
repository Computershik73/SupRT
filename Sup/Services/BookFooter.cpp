//
// BookFooter.cpp
//

#include "pch.h"
#include "Services\BookFooter.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel::Contacts;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	void Launch(String^ uri)
	{
		try
		{
			Windows::System::Launcher::LaunchUriAsync(ref new Uri(uri));
		}
		catch (Exception^)
		{
			// Not a URI the phone takes.
		}
	}

	// 2.16's row: what it is (25.6 SemiLight) over the value in the accent colour.
	void AddRow(Panel^ into, String^ title, String^ value, std::function<void()> tap)
	{
		auto head = ref new TextBlock();
		head->Text = title;
		head->FontSize = 25.6;
		head->FontFamily = safe_cast<FontFamily^>(Application::Current->Resources->Lookup(L"WaLightTextFontFamily"));
		auto body = ref new TextBlock();
		body->Text = value;
		body->FontSize = 17.6;
		body->TextWrapping = TextWrapping::Wrap;
		body->Foreground = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneAccentBrush"));
		auto lines = ref new StackPanel();
		lines->Children->Append(head);
		lines->Children->Append(body);
		auto row = ref new Button();
		row->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaBareButtonStyle"));
		row->HorizontalAlignment = HorizontalAlignment::Stretch;
		row->Margin = Thickness(0, 9.6, 0, 0);
		row->Content = lines;
		row->Click += ref new RoutedEventHandler([tap](Object^, RoutedEventArgs^) { tap(); });
		into->Children->Append(row);
	}

	const wchar_t *PhoneKey(ContactPhoneKind kind)
	{
		switch (kind)
		{
		case ContactPhoneKind::Home: return L"NumberKindHome";
		case ContactPhoneKind::Mobile: return L"NumberKindMobile";
		case ContactPhoneKind::Work: return L"NumberKindWork";
		default: return L"NumberKindOther";
		}
	}

	const wchar_t *AddressKey(ContactAddressKind kind)
	{
		switch (kind)
		{
		case ContactAddressKind::Home: return L"MapHomeAddress";
		case ContactAddressKind::Work: return L"MapWorkAddress";
		default: return L"MapOtherAddress";
		}
	}

	String^ AddressLine(ContactAddress^ a)
	{
		String^ parts[] = { a->StreetAddress, a->Locality, a->Region, a->PostalCode, a->Country };
		String^ line = L"";
		for (int i = 0; i < 5; ++i)
		{
			if (parts[i] != nullptr && !parts[i]->IsEmpty())
			{
				line = line->IsEmpty() ? parts[i] : line + L", " + parts[i];
			}
		}
		return line;
	}

	void Show(Panel^ into, Contact^ person, const std::string &digits, const std::string &me)
	{
		Localizer &loc = AppHost::Current().Localizer();
		String^ name = person->DisplayName;
		for (unsigned i = 0; i < person->Phones->Size; ++i)
		{
			ContactPhone^ phone = person->Phones->GetAt(i);
			if (sup::data::internationalDigits(Utf8(phone->Number), me) == digits)
			{
				continue;  // the WhatsApp number: the page's own row
			}
			String^ number = phone->Number;
			AddRow(into, loc.GetLower(ref new String(PhoneKey(phone->Kind))), number, [number, name]()
			{
				Windows::ApplicationModel::Calls::PhoneCallManager::ShowPhoneCallUI(number, name);
			});
		}
		for (unsigned i = 0; i < person->Emails->Size; ++i)
		{
			String^ address = person->Emails->GetAt(i)->Address;
			AddRow(into, loc.GetLower(L"SendEmail"), address, [address, name]()
			{
				auto letter = ref new Windows::ApplicationModel::Email::EmailMessage();
				letter->To->Append(ref new Windows::ApplicationModel::Email::EmailRecipient(address, name));
				Windows::ApplicationModel::Email::EmailManager::ShowComposeNewEmailAsync(letter);
			});
		}
		for (unsigned i = 0; i < person->Addresses->Size; ++i)
		{
			ContactAddress^ address = person->Addresses->GetAt(i);
			String^ line = AddressLine(address);
			if (!line->IsEmpty())
			{
				AddRow(into, loc.GetLower(ref new String(AddressKey(address->Kind))), line, [line]()
				{
					Launch(L"bingmaps:?where=" + Uri::EscapeComponent(line));
				});
			}
		}
		for (unsigned i = 0; i < person->Websites->Size; ++i)
		{
			Uri^ site = person->Websites->GetAt(i)->Uri;
			if (site != nullptr)
			{
				AddRow(into, loc.GetLower(L"ViewWebsite"), site->DisplayUri, [site]()
				{
					Windows::System::Launcher::LaunchUriAsync(site);
				});
			}
		}
	}
}

void BookFooter::Fill(Panel^ into, const std::string &jid)
{
	into->Children->Clear();
	const std::string me = sup::data::bareJid(AppHost::Current().Client().CurrentState().me);
	const std::string digits = jid.substr(0, jid.find('@'));
	create_task(ContactManager::RequestStoreAsync()).then([](ContactStore^ store)
	{
		return store->FindContactsAsync();
	}).then([into, digits, me](task<IVectorView<Contact^>^> t)
	{
		IVectorView<Contact^>^ people;
		try
		{
			people = t.get();
		}
		catch (Exception^)
		{
			return;  // the user refused Sup the contacts
		}
		for (unsigned i = 0; i < people->Size; ++i)
		{
			Contact^ person = people->GetAt(i);
			for (unsigned k = 0; k < person->Phones->Size; ++k)
			{
				if (sup::data::internationalDigits(Utf8(person->Phones->GetAt(k)->Number), me) == digits)
				{
					Show(into, person, digits, me);
					return;
				}
			}
		}
	}, task_continuation_context::use_current());
}
