//
// AttachPanel.xaml.cpp
//

#include "pch.h"
#include "Views\AttachPanel.xaml.h"
#include "Services\AppHost.h"
#include "Services\PickerContinuation.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::Xaml;

AttachPanel::AttachPanel()
{
	InitializeComponent();
	Refresh();
}

void AttachPanel::Refresh()
{
	Localizer &loc = AppHost::Current().Localizer();
	Title->Text = loc.Get(L"AttachMedia");
	CameraText->Text = loc.Get(L"AttachButtonCamera");
	AlbumText->Text = loc.Get(L"AttachButtonAlbum");
	DocumentText->Text = loc.Get(L"AttachButtonDocument");
	ContactText->Text = loc.Get(L"AttachButtonContact");
	AudioText->Text = loc.Get(L"AttachButtonAudio");
	LocationText->Text = loc.Get(L"AttachButtonLocation");
}

void AttachPanel::OnTile(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	if (!Chosen)
	{
		return;
	}
	// Camera and album: the camera roll's picker, which has the camera in it.
	String^ kind = dynamic_cast<String^>(safe_cast<FrameworkElement^>(sender)->Tag);
	Chosen(kind != nullptr ? _wtoi(kind->Data()) : static_cast<int>(PickerContinuation::Picture));
}

Windows::Foundation::Size AttachPanel::MeasureOverride(Windows::Foundation::Size available)
{
	// Three squares across: the grid's 19.2 + 9.6 and each tile's 9.6 off the width.
	const double width = available.Width < 10000 ? available.Width : Window::Current->Bounds.Width;
	const double side = floor((width - 28.8) / 3 - 9.6);
	Windows::UI::Xaml::Controls::Button^ tiles[] = { Camera, Album, Document, ContactTile, AudioTile, LocationTile };
	for (int i = 0; i < 6; ++i)
	{
		tiles[i]->Width = side;
		tiles[i]->Height = side;
	}
	return Windows::UI::Xaml::Controls::UserControl::MeasureOverride(available);
}
