//
// StepStrip.cpp
//

#include "pch.h"
#include "Controls\StepStrip.h"
#include "Controls\Motion.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	const double kGap = 16;     // between headers (SDK 8.1 PivotHeaderItemMargin)
	const double kGrey = 0.4;   // a header not selected (PhonePivotUnselectedItemOpacity)
}

StepStrip::StepStrip()
{
	_panel = ref new StackPanel();
	_panel->Orientation = Orientation::Horizontal;
	_shift = ref new TranslateTransform();
	_panel->RenderTransform = _shift;
}

// The names as the main page's tabs (WaPivotHeaderTemplate: Light 32, 0.8
// down) 16 apart, the first whole, the rest the pivot's grey.
void StepStrip::Build(const std::vector<String^> &names)
{
	_panel->Children->Clear();
	for (size_t i = 0; i < names.size(); ++i)
	{
		auto name = ref new TextBlock();
		name->Text = names[i];
		name->FontFamily = ref new FontFamily(L"ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP L");
		name->FontSize = 32;
		name->Margin = Thickness(i == 0 ? 0 : kGap, 0.8, 0, 0);
		name->Opacity = i == 0 ? 1 : kGrey;
		_panel->Children->Append(name);
	}
}

void StepStrip::Show(const std::vector<String^> &names)
{
	if (_board != nullptr)
	{
		_board->Stop();
		_board = nullptr;
	}
	Build(names);
	_shift->X = 0;
}

void StepStrip::Move(const std::vector<String^> &names, int direction, bool fromStays,
	const std::vector<String^> &rest, double seconds)
{
	if (names.size() < 2)
	{
		Show(rest);
		return;
	}
	if (_board != nullptr)
	{
		_board->Stop();  // a step change before the last one's slide ended
		_board = nullptr;
	}
	Build(names);
	_panel->UpdateLayout();  // the names' widths
	auto first = safe_cast<FrameworkElement^>(_panel->Children->GetAt(0));
	auto second = safe_cast<FrameworkElement^>(_panel->Children->GetAt(1));
	const double room = first->ActualWidth + kGap;
	auto board = ref new Storyboard();
	if (direction > 0)
	{
		_shift->X = -room;
		first->Opacity = 0;
		second->Opacity = 1;
		Motion::AddSlide(board, _shift, L"X", 0, -room, 0, seconds);
		Motion::AddFade(board, first, 1, 0, 0, seconds);
		Motion::AddFade(board, second, kGrey, 1, 0, seconds);
	}
	else
	{
		const double fromEnd = fromStays ? kGrey : 0;
		_shift->X = 0;
		first->Opacity = 1;
		second->Opacity = fromEnd;
		Motion::AddSlide(board, _shift, L"X", -room, 0, 0, seconds);
		Motion::AddFade(board, first, 0, 1, 0, seconds);
		Motion::AddFade(board, second, 1, fromEnd, 0, seconds);
	}
	WeakReference weak(this);
	std::vector<String^> after(rest);
	board->Completed += ref new EventHandler<Object^>([weak, after](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
		if (StepStrip^ self = weak.Resolve<StepStrip>())
		{
			self->_board = nullptr;
			self->Show(after);  // the same picture, at rest
		}
	});
	_board = board;
	board->Begin();
}
