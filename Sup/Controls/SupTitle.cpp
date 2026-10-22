//
// SupTitle.cpp
//

#include "pch.h"
#include "Controls\SupTitle.h"

#include <limits>

#include "Data\titlefit.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	// A part of the system pivot's template by name (generic.xaml of SDK 8.1).
	FrameworkElement^ TemplatePart(DependencyObject^ root, String^ name)
	{
		const int n = VisualTreeHelper::GetChildrenCount(root);
		for (int i = 0; i < n; ++i)
		{
			DependencyObject^ child = VisualTreeHelper::GetChild(root, i);
			FrameworkElement^ element = dynamic_cast<FrameworkElement^>(child);
			if (element != nullptr && element->Name == name)
			{
				return element;
			}
			if (FrameworkElement^ found = TemplatePart(child, name))
			{
				return found;
			}
		}
		return nullptr;
	}
}

SupTitle::SupTitle()
	: _fittedWidth(0)
{
	DefaultStyleKey = L"Sup.Controls.SupTitle";
	RenderTransform = ref new TranslateTransform();
	IsHitTestVisible = false;
}

void SupTitle::OnApplyTemplate()
{
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	if (_text != nullptr)
	{
		WeakReference weak(this);
		_text->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
		{
			if (SupTitle^ self = weak.Resolve<SupTitle>())
			{
				self->Layout();
			}
		});
	}
	Layout();
}

void SupTitle::Fit(Pivot^ pivot)
{
	_pivot = WeakReference(pivot);
	Layout();
}

void SupTitle::Layout()
{
	Pivot^ pivot = _pivot.Resolve<Pivot>();
	if (pivot == nullptr || _text == nullptr)
	{
		return;
	}
	// The size: letters across the whole width - again only for a new width
	// (a new size resizes the text, which calls back here).
	const double width = pivot->ActualWidth;
	if (width > 0 && width != _fittedWidth)
	{
		_fittedWidth = width;
		_text->FontSize = 100;
		_text->Measure(Size(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()));
		_text->FontSize = sup::data::titleFontSize(width, _text->DesiredSize.Width);
	}
	// The line runs from the capitals' top to the baseline (Tight); keep the
	// "p"'s tail, clip the rest.
	const double tail = sup::data::kTitleTail * _text->FontSize;
	const double height = _text->ActualHeight;
	_text->Margin = Thickness(0, 0, 0, tail);
	auto clip = ref new RectangleGeometry();
	clip->Rect = Rect(float(-width), float(-height), float(3 * width), float(2 * height + tail));
	_text->Clip = clip;
	// The system title's margins (portrait and landscape differ) away; up by
	// the visible area's top inset and by all of "Sup" above the visible strip.
	FrameworkElement^ title = TemplatePart(pivot, L"TitleContentControl");
	const Thickness m = title != nullptr ? title->Margin : Thickness(0);
	const double inset = ApplicationView::GetForCurrentView()->VisibleBounds.Top - Window::Current->Bounds.Top;
	Margin = Thickness(-m.Left, -m.Top - inset - sup::data::titleHidden(height, _text->FontSize), -m.Right, 0);
}
