//
// AttachPanel.xaml.cpp
//

#include "pch.h"
#include "Views\AttachPanel.xaml.h"
#include "Controls\Motion.h"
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

void AttachPanel::Open()
{
	// The readerboard: each tile tipped back from its top edge, 20 ms apart.
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	Windows::UI::Xaml::Controls::Button^ tiles[] = { Camera, Album, Document, ContactTile, AudioTile, LocationTile };
	std::vector<UIElement^> targets;
	for (int i = 0; i < 6; ++i)
	{
		Sup::Controls::Motion::AddBoardIn(board, tiles[i], 0.02 * i);
		targets.push_back(tiles[i]);
	}
	Sup::Controls::Motion::BeginTurnstile(board, targets);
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

double AttachPanel::HeightFor(double width)
{
	// MeasureOverride's tile; the grid's 9.6 over the rows and 4.8 under, each tile's 8.
	const double side = floor((width - 30.4) / 3 - 8);
	return 9.6 + 2 * (side + 8) + 4.8;
}

Windows::Foundation::Size AttachPanel::MeasureOverride(Windows::Foundation::Size available)
{
	// Three across: the grid's 19.2 + 11.2 and each tile's 8 off the width
	// (19.2 at both sides), square.
	const double width = available.Width < 10000 ? available.Width : Window::Current->Bounds.Width;
	const double side = floor((width - 30.4) / 3 - 8);
	Windows::UI::Xaml::Controls::Button^ tiles[] = { Camera, Album, Document, ContactTile, AudioTile, LocationTile };
	for (int i = 0; i < 6; ++i)
	{
		tiles[i]->Width = side;
		tiles[i]->Height = side;
	}
	return Windows::UI::Xaml::Controls::UserControl::MeasureOverride(available);
}
