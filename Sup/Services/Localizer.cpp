//
// Localizer.cpp
//

#include "pch.h"
#include "Services\Localizer.h"
#include "Controls\Loc.h"
#include "Data\plurals.h"
#include "Data\utf.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::ApplicationModel::Resources::Core;
using namespace Windows::Globalization;

Localizer::Localizer()
	: _map(ResourceManager::Current->MainResourceMap->GetSubtree(L"Resources")),
	  _context(ref new ResourceContext()),
	  _language(L""),
	  _nextSubscription(0)
{
}

void Localizer::SetLanguage(String^ tag)
{
	auto languages = ref new Vector<String^>();
	languages->Append(tag);
	_context->Languages = languages->GetView();
	_language = tag;
	ApplicationLanguages::PrimaryLanguageOverride = tag;
	Controls::Loc::Refresh();
	// A copy: a subscriber may unsubscribe from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}

int Localizer::Subscribe(std::function<void()> fn)
{
	_subscribers.push_back(std::make_pair(++_nextSubscription, fn));
	return _nextSubscription;
}

void Localizer::Unsubscribe(int id)
{
	for (size_t i = 0; i < _subscribers.size(); ++i)
	{
		if (_subscribers[i].first == id)
		{
			_subscribers.erase(_subscribers.begin() + i);
			return;
		}
	}
}

String^ Localizer::GetPlural(String^ key, int64_t n) const
{
	String^ value = Get(key);
	const std::wstring tag = _language->Data();
	const size_t dash = tag.find(L'-');
	const std::string lang = sup::data::utf8(tag.c_str(), dash == std::wstring::npos ? tag.size() : dash);
	const std::wstring form = sup::data::utf16(
		sup::data::pluralString(sup::data::utf8(value->Data(), value->Length()), lang, n));
	return ref new String(form.c_str(), static_cast<unsigned>(form.size()));
}

String^ Localizer::Format(String^ key, String^ a0, String^ a1) const
{
	// Both places found in the resource first: an argument holding "{1}"
	// (someone's name) is not filled in again.
	std::wstring text = Get(key)->Data();
	size_t at0 = a0 != nullptr ? text.find(L"{0}") : std::wstring::npos;
	size_t at1 = a1 != nullptr ? text.find(L"{1}") : std::wstring::npos;
	if (at1 != std::wstring::npos && (at0 == std::wstring::npos || at1 > at0))
	{
		text.replace(at1, 3, a1->Data(), a1->Length());
		at1 = std::wstring::npos;
	}
	if (at0 != std::wstring::npos)
	{
		text.replace(at0, 3, a0->Data(), a0->Length());
	}
	if (at1 != std::wstring::npos)
	{
		text.replace(at1, 3, a1->Data(), a1->Length());
	}
	return ref new String(text.c_str(), static_cast<unsigned>(text.size()));
}

String^ Localizer::GetLower(String^ key) const
{
	return Lower(Get(key));
}

String^ Localizer::Lower(String^ value) const
{
	std::wstring tag = _language->Data();
	if (tag.compare(0, 2, L"de") == 0)
	{
		return value;
	}
	return MapCase(value, LCMAP_LOWERCASE);
}

String^ Localizer::GetUpper(String^ key) const
{
	return MapCase(Get(key), LCMAP_UPPERCASE);
}

String^ Localizer::MapCase(String^ value, unsigned long flags) const
{
	if (value->IsEmpty())
	{
		return value;
	}
	std::wstring tag = _language->Data();
	flags |= LCMAP_LINGUISTIC_CASING;
	const int n = LCMapStringEx(tag.c_str(), flags, value->Data(), static_cast<int>(value->Length()), nullptr, 0,
		nullptr, nullptr, 0);
	if (n <= 0)
	{
		return value;
	}
	std::wstring mapped(static_cast<size_t>(n), L'\0');
	LCMapStringEx(tag.c_str(), flags, value->Data(), static_cast<int>(value->Length()), &mapped[0], n, nullptr,
		nullptr, 0);
	return ref new String(mapped.c_str(), static_cast<unsigned>(mapped.size()));
}

String^ Localizer::Get(String^ key) const
{
	try
	{
		String^ value = _map->GetValue(key, _context)->ValueAsString;
		return value->IsEmpty() ? key : value;
	}
	catch (Exception^)
	{
		return key;  // no such key (8.1 has no TryGetValue)
	}
}
