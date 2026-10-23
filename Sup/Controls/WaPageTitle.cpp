//
// WaPageTitle.cpp
//

#include "pch.h"
#include "Controls\WaPageTitle.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	bool Has(String^ s)
	{
		return s != nullptr && !s->IsEmpty();
	}

	void Put(TextBlock^ block, String^ text, bool shown)
	{
		block->Text = shown ? text : L"";
		block->Visibility = shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}

WaPageTitle::WaPageTitle()
{
	DefaultStyleKey = L"Sup.Controls.WaPageTitle";
}

void WaPageTitle::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_smallBlock = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Small"));
	_largeBlock = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Large"));
	_subtitleBlock = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Subtitle"));
	Show();
}

void WaPageTitle::Show()
{
	if (_smallBlock == nullptr || _largeBlock == nullptr || _subtitleBlock == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	Put(_smallBlock, _small, Has(_small));
	Put(_largeBlock, _large, Has(_large) && !Has(_subtitle));
	Put(_subtitleBlock, _subtitle, Has(_subtitle) && !Has(_large));
}
