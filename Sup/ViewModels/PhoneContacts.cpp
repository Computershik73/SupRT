//
// PhoneContacts.cpp
//

#include "pch.h"
#include "ViewModels\PhoneContacts.h"
#include "Data\utf.h"

#include <algorithm>
#include <memory>
#include <vector>

using namespace Sup::ViewModels;

using namespace concurrency;
using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::ApplicationModel::Contacts;
using namespace Windows::Foundation::Collections;

namespace
{
	// By name as the user's language sorts, case aside.
	bool ByName(PhoneContactItem^ a, PhoneContactItem^ b)
	{
		return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a->Name->Data(),
			static_cast<int>(a->Name->Length()), b->Name->Data(), static_cast<int>(b->Name->Length()),
			nullptr, nullptr, 0) == CSTR_LESS_THAN;
	}
}

void PhoneContacts::Load(std::function<void(IVector<Object^>^ items, String^ error)> done)
{
	typedef std::vector<PhoneContactItem^> People;
	// Reading and sorting off the UI thread (thousands of WinRT calls); the
	// list is made and handed over on it.
	create_task(ContactManager::RequestStoreAsync())
		.then([](ContactStore^ store)
	{
		return store->FindContactsAsync();
	}, task_continuation_context::use_arbitrary())
		.then([](IVectorView<Contact^>^ found)
	{
		auto people = std::make_shared<People>();
		people->reserve(found->Size);
		for (unsigned i = 0; i < found->Size; ++i)
		{
			Contact^ contact = found->GetAt(i);
			String^ name = contact->DisplayName;
			if (name != nullptr && !name->IsEmpty())
			{
				std::vector<std::string> numbers;
				for (unsigned k = 0; k < contact->Phones->Size; ++k)
				{
					String^ number = contact->Phones->GetAt(k)->Number;
					numbers.push_back(sup::data::utf8(number->Data(), number->Length()));
				}
				people->push_back(ref new PhoneContactItem(name, contact->Thumbnail, numbers));
			}
		}
		std::sort(people->begin(), people->end(), &ByName);
		return people;
	}, task_continuation_context::use_arbitrary())
		.then([done](task<std::shared_ptr<People> > t)
	{
		try
		{
			std::shared_ptr<People> people = t.get();
			auto items = ref new Vector<Object^>();
			for (size_t i = 0; i < people->size(); ++i)
			{
				items->Append((*people)[i]);
			}
			done(items, nullptr);
		}
		catch (Exception^ e)
		{
			done(nullptr, e->Message);
		}
	}, task_continuation_context::use_current());
}
