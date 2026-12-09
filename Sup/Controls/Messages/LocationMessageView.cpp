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
	_square = dynamic_cast<Windows::UI::Xaml::Shapes::Shape^>(GetTemplateChild(L"PART_Square"));
	_name = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Name"));
	SwipeWithBubble(safe_cast<UIElement^>(GetTemplateChild(L"PART_Tap")));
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
	// Modern Metro's band (M3): the place's glyph on the square, its name.
	_root->Width = TileWidth();
	_square->Fill = SquareFill(_item);
	_name->Text = _item->Text;
	_name->Foreground = SideText(_item);
	_name->Margin = Thickness(11.2, 0, 11.2 + _footerWidth, 0);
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
