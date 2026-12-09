//
// ContactGroups.cpp
//

#include "pch.h"
#include "ViewModels\ContactGroups.h"

#include <map>

using namespace Sup::ViewModels;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation::Collections;
using namespace Windows::Globalization::Collation;

namespace
{
	// CharGroupings.Globe.
	const wchar_t kGlobe[] = L"\U0001F310";
}

ContactGroup::ContactGroup(String^ key, String^ title)
	: _key(key), _title(title), _items(ref new Vector<Object^>())
{
}

IVector<Object^>^ ContactGroups::Group(IVector<Object^>^ items, std::function<String^(Object^)> nameOf)
{
	auto groupings = ref new CharacterGroupings();
	auto groups = ref new Vector<Object^>();
	std::map<std::wstring, ContactGroup^> byLabel;
	for (unsigned i = 0; i < groupings->Size; ++i)
	{
		String^ label = groupings->GetAt(i)->Label;
		// "..." is the system's "everything else": WhatsApp's globe takes it.
		if (label->IsEmpty() || String::CompareOrdinal(label, L"...") == 0 || byLabel.count(label->Data()) != 0)
		{
			continue;
		}
		auto group = ref new ContactGroup(label);
		byLabel[label->Data()] = group;
		groups->Append(group);
	}
	auto globe = ref new ContactGroup(ref new String(kGlobe));
	groups->Append(globe);

	for (unsigned i = 0; i < items->Size; ++i)
	{
		Object^ item = items->GetAt(i);
		// No name at all: the globe, as any name the system groups nowhere.
		String^ name = nameOf(item);
		String^ label = name == nullptr || name->IsEmpty() ? nullptr : groupings->Lookup(name);
		std::map<std::wstring, ContactGroup^>::const_iterator found = label == nullptr
			? byLabel.end() : byLabel.find(label->Data());
		(found != byLabel.end() ? found->second : globe)->Items->Append(item);
	}
	return groups;
}
