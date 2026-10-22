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
	  _language(L"")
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
