//
// ContactMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\ContactMessageView.h"
#include "Controls\Messages\MessageMedia.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

ContactMessageView::ContactMessageView()
{
	DefaultStyleKey = L"Sup.Controls.ContactMessageView";
}

void ContactMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_band = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Band"));
	_name = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Name"));
	Fill();
}

void ContactMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

void ContactMessageView::Fill()
{
	if (_item == nullptr || _band == nullptr)
	{
		return;
	}
	_band->Width = TileWidth();
	_name->Text = _item->Text;
	_name->Foreground = SideText(_item);
}
