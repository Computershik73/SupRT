//
// MediaStrip.xaml.cpp
//

#include "pch.h"
#include "Views\MediaStrip.xaml.h"
#include "Controls\MediaCell.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;

namespace
{
	const int kSquares = 4;   // places across the page: three pictures and "more"
	const int kPictures = 3;
	const double kGap = 6.4;  // .strip gap 4px
}

MediaStrip::MediaStrip()
	: _subscription(0)
{
	InitializeComponent();
}

void MediaStrip::Open(String^ jid)
{
	AppHost &host = AppHost::Current();
	_model.reset(new MediaModel(host.Client(), host.Reader(), host.Format(), host.Localizer()));
	WeakReference weak(this);
	_subscription = _model->Subscribe([weak]()
	{
		if (MediaStrip^ self = weak.Resolve<MediaStrip>())
		{
			self->Show();
		}
	});
	_model->Open(std::string(sup::data::utf8(jid->Data(), jid->Length())), true);
}

void MediaStrip::Close()
{
	if (_model != nullptr)
	{
		_model->Unsubscribe(_subscription);
		_model->Close();
		_model.reset();
	}
	Cells->Children->Clear();
}

int MediaStrip::Count() const
{
	return _model != nullptr ? static_cast<int>(_model->Items()->Size) : 0;
}

void MediaStrip::Show()
{
	auto items = _model->Items();
	const unsigned n = items->Size;
	Cells->Children->Clear();
	for (unsigned i = 0; i < n && i < static_cast<unsigned>(kPictures); ++i)
	{
		MediaItem^ item = safe_cast<MediaItem^>(items->GetAt(n - 1 - i));  // newest first
		auto cell = ref new Sup::Controls::MediaCell();
		cell->Item = item;
		cell->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
		cell->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Top;
		WeakReference weak(this);
		cell->Tapped += ref new TappedEventHandler([weak, item](Object^ sender, TappedRoutedEventArgs^)
		{
			MediaStrip^ self = weak.Resolve<MediaStrip>();
			if (self != nullptr && self->Opened)
			{
				self->Opened(item, safe_cast<FrameworkElement^>(sender));
			}
		});
		Cells->Children->Append(cell);
	}
	if (n > 0)
	{
		// "More": the pinned chats' "+" ring (WaTileRingButtonStyle, the user's,
		// 2026-11-17) in the middle of the last place, three dots in it - each
		// as thick as the plus's line, the row as wide as the plus - the whole
		// of it scaled to a ring of 44.8, the size this ring had before.
		auto ring = ref new Button();
		ring->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaTileRingButtonStyle"));
		const double kDot = 5.6, kStep = 11.2;  // 3 dots over 28: add.png's plus at 60 is 27.8 wide, its line 4.4
		auto shape = ref new Windows::UI::Xaml::Media::GeometryGroup();
		for (int i = 0; i < 3; ++i)
		{
			auto dot = ref new Windows::UI::Xaml::Media::EllipseGeometry();
			dot->Center = Point(static_cast<float>(kDot / 2 + i * kStep), static_cast<float>(kDot / 2));
			dot->RadiusX = kDot / 2;
			dot->RadiusY = kDot / 2;
			shape->Children->Append(dot);
		}
		auto dots = ref new PathIcon();
		dots->Data = shape;
		dots->Width = kDot + 2 * kStep;
		dots->Height = kDot;
		ring->Content = dots;
		WeakReference weak(this);
		ring->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			MediaStrip^ self = weak.Resolve<MediaStrip>();
			if (self != nullptr && self->More)
			{
				self->More();
			}
		});
		auto shrink = ref new Viewbox();
		shrink->Width = 44.8;
		shrink->Height = 44.8;
		shrink->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
		shrink->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
		shrink->Child = ring;
		auto place = ref new Grid();
		place->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
		place->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Top;
		place->Children->Append(shrink);
		Cells->Children->Append(place);
	}
	Lay();
	if (Changed)
	{
		Changed();
	}
}

void MediaStrip::OnSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Lay();
}

void MediaStrip::Lay()
{
	const double side = (Cells->ActualWidth - (kSquares - 1) * kGap) / kSquares;
	if (side <= 0)
	{
		return;
	}
	Cells->Height = Cells->Children->Size > 0 ? side : 0;
	for (unsigned i = 0; i < Cells->Children->Size; ++i)
	{
		auto cell = safe_cast<FrameworkElement^>(Cells->Children->GetAt(i));
		cell->Width = side;
		cell->Height = side;
		// The pictures from the left; the last child, "more", always in the last place.
		const unsigned at = i + 1 == Cells->Children->Size ? kSquares - 1 : i;
		cell->Margin = Thickness(at * (side + kGap), 0, 0, 0);
	}
}
