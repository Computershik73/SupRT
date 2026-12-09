//
// MediaCell.cpp
//

#include "pch.h"
#include "Controls\MediaCell.h"
#include "Controls\Messages\MessageMedia.h"
#include "Services\AppHost.h"

#include <algorithm>
#include <cmath>

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Media;

namespace
{
	const double kCell = 78.4;  // 98 x 0.8
}

DependencyProperty^ MediaCell::s_itemProperty = nullptr;
// The core's preview, once per item, whoever shows the cell (the info page's
// strip, the media page's grid): the item's own model hears ThumbData.
std::function<void(MediaItem^)> MediaCell::ThumbWanted = [](MediaItem^ item)
{
	Sup::Services::ControlClient &client = Sup::Services::AppHost::Current().Client();
	if (!item->ThumbAsked() && client.IsReady())
	{
		item->MarkThumbAsked();
		client.Thumbnail(item->Id());
	}
};

void MediaCell::Register()
{
	if (s_itemProperty != nullptr)
	{
		return;
	}
	s_itemProperty = DependencyProperty::Register(L"Item", Object::typeid, MediaCell::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MediaCell::OnItemChanged)));
}

MediaCell::MediaCell()
	: _shownId(0), _shownThumb(false), _generation(0)
{
	DefaultStyleKey = L"Sup.Controls.MediaCell";
}

Object^ MediaCell::Item::get()
{
	return GetValue(s_itemProperty);
}

void MediaCell::Item::set(Object^ value)
{
	SetValue(s_itemProperty, value);
}

void MediaCell::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_picture = dynamic_cast<Image^>(GetTemplateChild(L"PART_Picture"));
	_video = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Video"));
	_audio = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Audio"));
	_photo = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Photo"));
	_shownId = 0;
	Show();
}

void MediaCell::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	MediaCell^ cell = safe_cast<MediaCell^>(target);
	cell->Listen(dynamic_cast<MediaItem^>(e->NewValue));
	cell->Show();
}

void MediaCell::Listen(MediaItem^ item)
{
	if (_listened != nullptr)
	{
		_listened->PropertyChanged -= _token;
	}
	_listened = item;
	if (item == nullptr)
	{
		return;
	}
	WeakReference weak(this);
	_token = item->PropertyChanged += ref new PropertyChangedEventHandler([weak](Object^, PropertyChangedEventArgs^ e)
	{
		MediaCell^ self = weak.Resolve<MediaCell>();
		if (self != nullptr && (e->PropertyName->IsEmpty() || e->PropertyName == L"Thumb"))
		{
			self->Show();
		}
	});
}

void MediaCell::AskLater()
{
	if (_retry == nullptr)
	{
		_retry = ref new DispatcherTimer();
		Windows::Foundation::TimeSpan second;
		second.Duration = 10000000;
		_retry->Interval = second;
		WeakReference weak(this);
		_retry->Tick += ref new Windows::Foundation::EventHandler<Object^>([weak](Object^ sender, Object^)
		{
			MediaCell^ self = weak.Resolve<MediaCell>();
			MediaItem^ item = self != nullptr ? dynamic_cast<MediaItem^>(self->Item) : nullptr;
			if (item != nullptr && !item->ThumbAsked() && item->Thumb().empty() && ThumbWanted)
			{
				ThumbWanted(item);
			}
			if (item == nullptr || item->ThumbAsked() || !item->Thumb().empty())
			{
				safe_cast<DispatcherTimer^>(sender)->Stop();
			}
		});
	}
	_retry->Start();
}

void MediaCell::Show()
{
	MediaItem^ item = dynamic_cast<MediaItem^>(Item);
	if (_picture == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	const bool video = item != nullptr && item->IsVideo;
	const bool audio = item != nullptr && item->IsAudio;
	_video->Visibility = video ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_audio->Visibility = audio ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	// A photo on the phone is drawn from its file, as the bubbles draw it: the
	// core's preview is empty for one we sent (no raw message) or one without
	// an embedded preview, and the cell stayed blank.
	const bool file = item != nullptr && !audio && !video && item->Downloaded() && !item->Row().path.empty();
	const bool thumb = item != nullptr && !audio && (file || !item->Thumb().empty());
	_photo->Visibility = item != nullptr && !audio && !thumb ? Windows::UI::Xaml::Visibility::Visible
		: Windows::UI::Xaml::Visibility::Collapsed;
	if (item == nullptr || audio)
	{
		++_generation;
		_shownId = 0;
		_picture->Source = nullptr;
		return;
	}
	if (item->Id() == _shownId && thumb == _shownThumb)
	{
		return;
	}
	if (item->Id() != _shownId)
	{
		_picture->Source = nullptr;  // not another item's picture meanwhile
	}
	_shownId = item->Id();
	_shownThumb = thumb;
	const int generation = ++_generation;
	if (!thumb)
	{
		if (ThumbWanted)
		{
			ThumbWanted(item);
		}
		if (!item->ThumbAsked())
		{
			AskLater();
		}
		return;
	}
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	WeakReference weak(this);
	auto shown = [weak, generation](ImageSource^ image)
	{
		MediaCell^ self = weak.Resolve<MediaCell>();
		if (self != nullptr && self->_generation == generation)
		{
			self->_picture->Source = image;
		}
	};
	String^ uri = file ? LocalUri(item->Row().path) : nullptr;
	if (uri != nullptr)
	{
		DecodePicture(uri, static_cast<int>(std::ceil((std::max)(kCell, ActualWidth) * scale)), shown);
	}
	else
	{
		DecodeJpeg(item->Thumb(), static_cast<int>(std::ceil((std::max)(kCell, ActualWidth) * scale)), shown);
	}
}
