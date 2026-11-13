//
// CardSharing.cpp
//

#include "pch.h"
#include "Services\CardSharing.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Data\vcard.h"
#include "Services\AppHost.h"


using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel::Contacts;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	std::string Utf8(String^ s)
	{
		return s != nullptr ? sup::data::utf8(s->Data(), s->Length()) : std::string();
	}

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
