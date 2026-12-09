//
// Loc.cpp
//

#include "pch.h"
#include "Controls\Loc.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;

DependencyProperty^ Loc::s_keyProperty = nullptr;

namespace
{
	// Not a function-local static (MSVC 2013 does not make those thread-safe);
	// UI thread only anyway.
	std::vector<WeakReference> *g_registry = nullptr;
}

void Loc::Register()
{
	if (s_keyProperty != nullptr)
	{
		return;
	}
	g_registry = new std::vector<WeakReference>();
	s_keyProperty = DependencyProperty::RegisterAttached(L"Key", String::typeid, Loc::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&Loc::OnKeyChanged)));
}

String^ Loc::GetKey(DependencyObject^ target)
{
	return safe_cast<String^>(target->GetValue(s_keyProperty));
}

void Loc::SetKey(DependencyObject^ target, String^ value)
{
	target->SetValue(s_keyProperty, value);
}

void Loc::OnKeyChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	String^ key = safe_cast<String^>(e->NewValue);
	if (key == nullptr || key->IsEmpty())
	{
		return;
	}
	if (e->OldValue == nullptr)
	{
		g_registry->push_back(WeakReference(target));
	}
	Apply(target, key);
}

void Loc::Apply(DependencyObject^ target, String^ key)
{
	String^ text = Sup::Services::AppHost::Current().Localizer().Get(key);
	if (auto block = dynamic_cast<TextBlock^>(target))
	{
		block->Text = text;
	}
	else if (auto box = dynamic_cast<TextBox^>(target))
	{
		box->PlaceholderText = text;
	}
	else if (auto item = dynamic_cast<PivotItem^>(target))
	{
		item->Header = text;
	}
	else if (auto button = dynamic_cast<AppBarButton^>(target))
	{
		button->Label = text;
	}
	else if (auto content = dynamic_cast<ContentControl^>(target))
	{
		content->Content = text;
	}
}

void Loc::Refresh()
{
	if (g_registry == nullptr)
	{
		return;
	}
	std::vector<WeakReference> live;
	live.reserve(g_registry->size());
	for (size_t i = 0; i < g_registry->size(); ++i)
	{
		DependencyObject^ target = (*g_registry)[i].Resolve<DependencyObject>();
		if (target == nullptr)
		{
			continue;
		}
		live.push_back((*g_registry)[i]);
		String^ key = GetKey(target);
		if (key != nullptr && !key->IsEmpty())
		{
			Apply(target, key);
		}
	}
	g_registry->swap(live);
}
