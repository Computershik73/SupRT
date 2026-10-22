//
// SupTitle.cpp
//

#include "pch.h"
#include "Controls\SupTitle.h"

#include <limits>

#include "Controls\Motion.h"
#include "Data\noisemath.h"
#include "Data\titlefit.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	const double kMorphSeconds = 0.5;

	const Size kUnbounded(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity());

	// The text's cap box (its own bounds: TextLineBounds Tight) as seen from root.
	sup::data::TitleBox BoxOf(FrameworkElement^ text, UIElement^ root)
	{
		const Rect r = text->TransformToVisual(root)->TransformBounds(
			Rect(0, 0, float(text->ActualWidth), float(text->ActualHeight)));
		sup::data::TitleBox box = { r.X, r.Y, r.Height };
		return box;
	}

	double TopOf(FrameworkElement^ element, UIElement^ root)
	{
		return element->TransformToVisual(root)->TransformPoint(Point(0, 0)).Y;
	}

	// From the warp drawing `text` over `from` to the one over `to`.
	void AddWarp(Storyboard^ board, FrameworkElement^ text, const sup::data::TitleBox &natural,
		const sup::data::TitleBox &from, const sup::data::TitleBox &to)
	{
		const sup::data::TitleWarp a = sup::data::titleWarp(natural, from);
		const sup::data::TitleWarp b = sup::data::titleWarp(natural, to);
		Transform^ t = text->RenderTransform;
		Motion::AddSlide(board, t, L"ScaleX", a.scale, b.scale, 0, kMorphSeconds);
		Motion::AddSlide(board, t, L"ScaleY", a.scale, b.scale, 0, kMorphSeconds);
		Motion::AddSlide(board, t, L"TranslateX", a.dx, b.dx, 0, kMorphSeconds);
		Motion::AddSlide(board, t, L"TranslateY", a.dy, b.dy, 0, kMorphSeconds);
	}
}

FrameworkElement^ SupTitle::TemplatePart(DependencyObject^ root, String^ name)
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

SupTitle::SupTitle()
	: _fittedWidth(0), _isSmall(false), _smallTop(-1), _smallBottom(0), _spacer(0), _spacerFrom(0),
	  _morphStart(-1), _rendering(false)
{
	DefaultStyleKey = L"Sup.Controls.SupTitle";
	RenderTransform = ref new TranslateTransform();
	IsHitTestVisible = false;
}

void SupTitle::OnApplyTemplate()
{
	_text = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Text"));
	_small = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Small"));
	WeakReference weak(this);
	TextBlock^ texts[] = { _text, _small };
	for (int i = 0; i < 2; ++i)
	{
		if (texts[i] == nullptr)
		{
			continue;
		}
		texts[i]->RenderTransform = ref new CompositeTransform();  // the morph's
		texts[i]->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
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

void SupTitle::SetSmall(bool compact, bool animate)
{
	if (compact == _isSmall)
	{
		return;
	}
	Pivot^ pivot = _pivot.Resolve<Pivot>();
	if (!animate || pivot == nullptr || _text == nullptr || _small == nullptr || _text->ActualHeight <= 0)
	{
		_isSmall = compact;
		Layout();
		return;
	}
	Morph(pivot, compact);
}

// FLIP: where both texts and the pivot's content stand now; the new layout,
// one layout pass; then each text drawn over its old place by its
// RenderTransform and let go (independent animations, on the compositor).
// The room under the title follows by layout: a bottom margin (the spacer)
// keeps the old room and eases to 0 frame by frame (Rendering), so the
// steps rise while what stands at the foot of the screen stays - moving the
// pivot's content by a transform instead took its bottom buttons off the
// screen and back.
void SupTitle::Morph(Pivot^ pivot, bool compact)
{
	if (_morph != nullptr)
	{
		_morph->Stop();
		_morph = nullptr;
	}
	FrameworkElement^ content = TemplatePart(pivot, L"ScrollViewer");  // what stands under the title
	TextBlock^ out = compact ? _text : _small;
	TextBlock^ in = compact ? _small : _text;
	const sup::data::TitleBox outFirst = BoxOf(out, pivot);
	const double contentFirst = content != nullptr ? TopOf(content, pivot) : 0;

	_isSmall = compact;
	_spacer = 0;
	Layout();
	pivot->UpdateLayout();

	const sup::data::TitleBox outNatural = BoxOf(out, pivot);
	const sup::data::TitleBox inNatural = BoxOf(in, pivot);
	auto board = ref new Storyboard();
	// The old text shrinks (or grows) into the new one's place and fades; the
	// new one comes out of the old one's place.
	AddWarp(board, out, outNatural, outFirst, inNatural);
	AddWarp(board, in, inNatural, outFirst, inNatural);
	out->Opacity = 0;
	in->Opacity = 1;
	// Grown, the small "SUP" is a stretched raster - blurred: it goes faster.
	Motion::AddFade(board, out, 1, 0, 0, kMorphSeconds * (compact ? 0.6 : 0.3));
	Motion::AddFade(board, in, 0, 1, kMorphSeconds * 0.2, kMorphSeconds * 0.6);
	if (content != nullptr)
	{
		_spacerFrom = contentFirst - TopOf(content, pivot);
		_spacer = _spacerFrom;
		ApplySpacer();
		_morphStart = -1;
		if (!_rendering)
		{
			WeakReference weak(this);
			_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^ e)
			{
				if (SupTitle^ self = weak.Resolve<SupTitle>())
				{
					self->OnRendering(safe_cast<RenderingEventArgs^>(e)->RenderingTime);
				}
			});
			_rendering = true;
		}
	}
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();  // the own values: no warp, the end's opacity
	});
	_morph = board;
	board->Begin();
}

// The spacer's next frame, on the texts' curve (ExponentialEase 6 out).
void SupTitle::OnRendering(TimeSpan time)
{
	const double now = double(time.Duration) / 10000000;
	if (_morphStart < 0)
	{
		_morphStart = now;
	}
	const double t = (now - _morphStart) / kMorphSeconds;
	_spacer = t >= 1 ? 0 : _spacerFrom * (1 - sup::data::expoEaseOut(t, 6));
	ApplySpacer();
	if (t >= 1 && _rendering)
	{
		CompositionTarget::Rendering -= _renderToken;
		_rendering = false;
	}
}

void SupTitle::ApplySpacer()
{
	Thickness m = Margin;
	m.Bottom = _spacer;
	Margin = m;
}

void SupTitle::Layout()
{
	Pivot^ pivot = _pivot.Resolve<Pivot>();
	if (pivot == nullptr || _text == nullptr || _small == nullptr)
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
		_text->Measure(kUnbounded);
		_text->FontSize = sup::data::titleFontSize(width, _text->DesiredSize.Width);
	}
	// The line runs from the capitals' top to the baseline (Tight); keep the
	// "p"'s tail, clip the rest.
	const double tail = sup::data::kTitleTail * _text->FontSize;
	const double height = _text->ActualHeight;
	auto clip = ref new RectangleGeometry();
	clip->Rect = Rect(float(-width), float(-height), float(3 * width), float(2 * height + tail));
	_text->Clip = clip;
	// The small title is Tight too (the morph meets cap box to cap box); its
	// margins give back the line's room above the capitals and below the
	// baseline, so it stands where the system pivot's title does.
	if (_smallTop < 0)
	{
		auto probe = ref new TextBlock();
		probe->Text = _small->Text;
		probe->FontFamily = _small->FontFamily;
		probe->FontSize = _small->FontSize;
		probe->FontWeight = _small->FontWeight;
		probe->TextLineBounds = TextLineBounds::Full;
		probe->Measure(kUnbounded);
		const double full = probe->DesiredSize.Height;
		probe->TextLineBounds = TextLineBounds::TrimToBaseline;
		probe->Measure(kUnbounded);
		const double toBaseline = probe->DesiredSize.Height;
		probe->TextLineBounds = TextLineBounds::Tight;
		probe->Measure(kUnbounded);
		_smallTop = toBaseline - probe->DesiredSize.Height;
		_smallBottom = full - toBaseline;
	}
	const double smallHeight = _small->ActualHeight;
	_text->Opacity = _isSmall ? 0 : 1;  // the end values of a morph too
	_small->Opacity = _isSmall ? 1 : 0;
	if (_isSmall)
	{
		// Metro: the system title's own margins; "Sup" is drawn (the morph) but
		// takes no room.
		Margin = Thickness(0, 0, 0, _spacer);
		_text->Margin = Thickness(0, 0, 0, -height);
		_small->Margin = Thickness(0, _smallTop, 0, _smallBottom);
		return;
	}
	_text->Margin = Thickness(0, 0, 0, tail);
	_small->Margin = Thickness(0, 0, 0, -smallHeight);
	// The system title's margins (portrait and landscape differ) away; up by
	// the visible area's top inset and by all of "Sup" above the visible strip.
	FrameworkElement^ title = TemplatePart(pivot, L"TitleContentControl");
	const Thickness m = title != nullptr ? title->Margin : Thickness(0);
	const double inset = ApplicationView::GetForCurrentView()->VisibleBounds.Top - Window::Current->Bounds.Top;
	Margin = Thickness(-m.Left, -m.Top - inset - sup::data::titleHidden(height, _text->FontSize), -m.Right, _spacer);
}
