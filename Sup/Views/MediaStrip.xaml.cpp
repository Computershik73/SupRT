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
	const int kSquares = 4;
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
	for (unsigned i = 0; i < n && i < static_cast<unsigned>(kSquares); ++i)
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
		cell->Margin = Thickness(i * (side + kGap), 0, 0, 0);
	}
}
