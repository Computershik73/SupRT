//
// StickerMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\StickerMessageView.h"
#include "Services\AppHost.h"
#include "Services\StickerCache.h"
#include "Controls\Messages\MessageMedia.h"

#include <cmath>

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

StickerMessageView::StickerMessageView()
	: _generation(0)
{
	DefaultStyleKey = L"Sup.Controls.StickerMessageView";
}

void StickerMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_word = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Word"));
	_placeholder = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Placeholder"));
	_picture = dynamic_cast<Image^>(GetTemplateChild(L"PART_Picture"));
	Tapped += ref new Windows::UI::Xaml::Input::TappedEventHandler(this, &StickerMessageView::OnTapped);
	_shownPath.clear();
	Fill();
}

void StickerMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

void StickerMessageView::Fill()
{
	if (_item == nullptr || _word == nullptr)
	{
		return;
	}
	// The language may have changed since: the word again each time.
	_word->Text = Sup::Services::AppHost::Current().Localizer().Get(L"MediaSticker");
	const sup::data::MessageRow &row = _item->Row();
	const std::string path = MediaHere(row) ? row.mediaPath : std::string();
	if (path == _shownPath)
	{
		return;
	}
	_shownPath = path;
	const unsigned generation = ++_generation;
	_picture->Source = nullptr;
	_placeholder->Visibility = Windows::UI::Xaml::Visibility::Visible;
	if (path.empty())
	{
		// A sticker is small and has no button: fetched once shown, as WhatsApp does. Only
		// a never-tried one (a failure waits for a tap) and only online - asked offline, the
		// model would keep it as asked; the next show asks again.
		Sup::Services::AppHost &host = Sup::Services::AppHost::Current();
		if (row.hasMedia && row.mediaState == sup::data::MediaState::None && !MediaMoving(_item)
			&& !(row.fromMe && row.status == sup::data::MsgStatus::Pending)
			&& host.Client().IsReady() && host.Client().CurrentState().conn == sup::wire::Conn::Open)
		{
			host.Messages().Download(_item);
		}
		return;
	}
	WeakReference weak(this);
	Sup::Services::StickerCache::Png(path, [weak, generation](const std::string &png)
	{
		StickerMessageView^ self = weak.Resolve<StickerMessageView>();
		String^ uri = !png.empty() ? LocalUri(png) : nullptr;
		if (self == nullptr || self->_generation != generation || uri == nullptr)
		{
			return;
		}
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		DecodePicture(uri, static_cast<int>(std::ceil(152 * scale)), [weak, generation](Windows::UI::Xaml::Media::ImageSource^ image)
		{
			StickerMessageView^ self = weak.Resolve<StickerMessageView>();
			if (self != nullptr && self->_generation == generation && image != nullptr)
			{
				self->_picture->Source = image;
				self->_placeholder->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			}
		});
	});
}

void StickerMessageView::OnTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	if (_item != nullptr && !MediaHere(_item->Row()))
	{
		OpenOrDownload(_item);  // not here yet: the core downloads it
		e->Handled = true;
	}
}
