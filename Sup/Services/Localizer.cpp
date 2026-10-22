//
// Localizer.cpp
//

#include "pch.h"
#include "Services\Localizer.h"
#include "Controls\Loc.h"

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
