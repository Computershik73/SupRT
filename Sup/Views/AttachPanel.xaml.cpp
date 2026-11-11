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
	Chosen(sender == Document ? PickerContinuation::Document : sender == AudioTile ? PickerContinuation::Audio
		: sender == ContactTile ? PickerContinuation::Contact : sender == LocationTile ? PickerContinuation::Location
		: PickerContinuation::Picture);
}
