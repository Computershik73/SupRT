//
// LocationMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\LocationMessageView.h"
#include "Controls\Messages\MessageMedia.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;

LocationMessageView::LocationMessageView()
	: _footerWidth(0)
{
	DefaultStyleKey = L"Sup.Controls.LocationMessageView";
}

void LocationMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_root = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Root"));
	_map = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Map"));
	_name = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Name"));
	safe_cast<Windows::UI::Xaml::Controls::Primitives::ButtonBase^>(GetTemplateChild(L"PART_Tap"))->Click +=
		ref new RoutedEventHandler(this, &LocationMessageView::OnClick);
	Fill();
}

void LocationMessageView::Show(MessageItem^ item, double footerWidth)
{
	_item = item;
	_footerWidth = footerWidth;
	Fill();
}

void LocationMessageView::Fill()
{
	if (_item == nullptr || _root == nullptr)
	{
		return;
	}
	// LocationMessageViewModel.GetTargetThumbnailSizeImpl.
	const double width = BubbleContentWidth();
	_root->Width = width;
	_map->Height = width * 160 / 340;
	_name->Text = _item->Text;
	_name->Visibility = _item->Text->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	_name->Margin = Thickness(4.8, 0, _footerWidth, 4.8);
}

void LocationMessageView::OnClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_item == nullptr || _item->Text->IsEmpty())
	{
		return;
	}
	auto uri = ref new Uri(L"bingmaps:?q=" + Uri::EscapeComponent(_item->Text));
	create_task(Windows::System::Launcher::LaunchUriAsync(uri)).then([](task<bool> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	});
}
