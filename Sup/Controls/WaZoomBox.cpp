//
// WaZoomBox.cpp
//

#include "pch.h"
#include "Controls\WaZoomBox.h"
#include "Data\wazoom.h"

using namespace Sup::Controls;

using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;

namespace
{
	// ResolutionHelper.GetPixelSize: the phone's height in pixels by its width
	// (the window's height in view pixels is not the screen's: the status bar,
	// the app bar).
	double PixelHeight(double widthPx)
	{
		if (widthPx < 600)
			return widthPx * 800 / 480;  // WVGA
		if (widthPx < 900)
			return 1280;                 // 720p, WXGA
		return widthPx * 16 / 9;         // 1080p
	}
}

WaZoomBox::WaZoomBox()
{
}

double WaZoomBox::Scale()
{
	const Rect bounds = Window::Current->Bounds;
	// The portrait width: WhatsApp's 480 units are across the short side in
	// landscape too - a unit keeps its size when the phone turns.
	const double viewWidth = (std::min)(bounds.Width, bounds.Height);
	DisplayInformation^ display = DisplayInformation::GetForCurrentView();
	const double widthPx = viewWidth * display->RawPixelsPerViewPixel;
	const double multiplier = sup::data::waZoomMultiplier(widthPx, PixelHeight(widthPx), display->RawDpiX);
	return sup::data::waScale(viewWidth, multiplier);
}

Size WaZoomBox::MeasureOverride(Size available)
{
	const double scale = Scale();
	Size inner(static_cast<float>(available.Width / scale), static_cast<float>(available.Height / scale));
	Size desired(0, 0);
	for (unsigned i = 0; i < Children->Size; ++i)
	{
		UIElement^ child = Children->GetAt(i);
		child->Measure(inner);
		desired.Width = (std::max)(desired.Width, static_cast<float>(child->DesiredSize.Width * scale));
		desired.Height = (std::max)(desired.Height, static_cast<float>(child->DesiredSize.Height * scale));
	}
	return desired;
}

Size WaZoomBox::ArrangeOverride(Size final)
{
	const double scale = Scale();
	const Rect inner(0, 0, static_cast<float>(final.Width / scale), static_cast<float>(final.Height / scale));
	for (unsigned i = 0; i < Children->Size; ++i)
	{
		UIElement^ child = Children->GetAt(i);
		// A transform of its own: WinRT shares none between elements.
		ScaleTransform^ transform = dynamic_cast<ScaleTransform^>(child->RenderTransform);
		if (transform == nullptr)
		{
			transform = ref new ScaleTransform();
			child->RenderTransform = transform;
		}
		transform->ScaleX = scale;
		transform->ScaleY = scale;
		child->Arrange(inner);
	}
	return final;
}
