//
// ChatItemControl.cpp
//

#include "pch.h"

#include <cmath>
#include "Controls\ChatItemControl.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;

DependencyProperty^ ChatItemControl::s_itemProperty = nullptr;

namespace
{
	typedef sup::data::PreviewIcon PreviewIcon;

	// sup::data::MsgStatus.
	const int kError = 0, kPending = 1, kServerAck = 2, kRead = 4;

	const wchar_t *const kAssets = L"ms-appx:///Assets/Wa/";

	Uri^ Asset(const wchar_t *path)
	{
		return ref new Uri(ref new String(kAssets) + ref new String(path));
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	// ChatItemViewModel.MediaIconSource: the white icon, tinted.
	const wchar_t *MediaIcon(PreviewIcon icon)
	{
		switch (icon)
		{
		case PreviewIcon::Picture: return L"inline-photo.png";
		case PreviewIcon::Mic: return L"inline-mic.png";
		case PreviewIcon::Audio: return L"inline-audio.png";
		case PreviewIcon::Video: return L"inline-video.png";
		case PreviewIcon::Contact: return L"inline-contact.png";
		case PreviewIcon::Location: return L"inline-location.png";
		case PreviewIcon::Document: return L"inline-doc.png";
		case PreviewIcon::Gif: return L"inline-gif.png";
		case PreviewIcon::Sticker: return L"inline-sticker.png";
		case PreviewIcon::Call: return L"phone.png";
		default: return L"inline-revoke.png";
		}
	}

	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}

void ChatItemControl::Register()
{
	if (s_itemProperty != nullptr)
	{
		return;
	}
	s_itemProperty = DependencyProperty::Register(L"Item", Object::typeid, ChatItemControl::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&ChatItemControl::OnItemChanged)));
}

ChatItemControl::ChatItemControl()
	: _statusPath(nullptr), _mediaPath(nullptr), _decodeWidth(0)
{
	DefaultStyleKey = L"Sup.Controls.ChatItemControl";
}

Object^ ChatItemControl::Item::get()
{
	return GetValue(s_itemProperty);
}

void ChatItemControl::Item::set(Object^ value)
{
	SetValue(s_itemProperty, value);
}

void ChatItemControl::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_pictureImage = dynamic_cast<Image^>(GetTemplateChild(L"PART_Picture"));
	_title = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Title"));
	_time = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Time"));
	_sender = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Sender"));
	_status = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Status"));
	_statusIcon = dynamic_cast<BitmapIcon^>(GetTemplateChild(L"PART_StatusIcon"));
	_statusImage = dynamic_cast<Image^>(GetTemplateChild(L"PART_StatusImage"));
	_media = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Media"));
	_mediaIcon = dynamic_cast<BitmapIcon^>(GetTemplateChild(L"PART_MediaIcon"));
	_mediaImage = dynamic_cast<Image^>(GetTemplateChild(L"PART_MediaImage"));
	_preview = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Preview"));
	_muted = dynamic_cast<BitmapIcon^>(GetTemplateChild(L"PART_Muted"));
	_pinned = dynamic_cast<BitmapIcon^>(GetTemplateChild(L"PART_Pinned"));
	_unread = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Unread"));
	_picture = nullptr;
	_statusPath = _mediaPath = nullptr;
	Show();
}

void ChatItemControl::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	auto self = safe_cast<ChatItemControl^>(target);
	self->Listen(dynamic_cast<ChatItem^>(e->NewValue));
	self->Show();
}

void ChatItemControl::Listen(ChatItem^ item)
{
	if (_item != nullptr)
	{
		_item->PropertyChanged -= _token;
	}
	_item = item;
	if (_item != nullptr)
	{
		WeakReference weak(this);
		_token = _item->PropertyChanged += ref new PropertyChangedEventHandler([weak](Object^, PropertyChangedEventArgs^)
		{
			if (ChatItemControl^ self = weak.Resolve<ChatItemControl>())
			{
				self->Show();
			}
		});
	}
}

void ChatItemControl::Show()
{
	ChatItem^ item = _item;
	if (item == nullptr || _title == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	ShowPicture(item);
	_title->Text = item->Title;
	// Not read: the name by its weight (modern Metro §6.1), Light otherwise.
	_title->FontFamily = safe_cast<Windows::UI::Xaml::Media::FontFamily^>(Application::Current->Resources->Lookup(
		item->HasUnread ? L"WaSemiboldTextFontFamily" : L"WaDisplayFontFamily"));
	_time->Text = item->Time;

	// SubtitleBrush: the accent (Sup's, spec §8.2) while the chat is not
	// read, else subtle - the author, the preview, its icons, the count.
	Brush^ subtitle = item->HasUnread ? Resource(L"WaAccentTextBrush") : Resource(L"WaSubtleBrush");
	// Someone typing takes the whole preview line, in the accent.
	const bool typing = item->Typing != nullptr;
	_sender->Text = item->Sender;
	_sender->Foreground = subtitle;
	_sender->Visibility = Shown(!typing && !item->Sender->IsEmpty());
	ShowStatus(item);
	ShowMedia(item, subtitle);
	if (typing)
	{
		_status->Visibility = Shown(false);
		_media->Visibility = Shown(false);
	}
	_preview->Text = typing ? item->Typing : item->Preview;
	_preview->Foreground = typing ? Resource(L"WaAccentTextBrush") : subtitle;
	_muted->Foreground = subtitle;
	_muted->Visibility = Shown(item->Muted);
	_pinned->Foreground = subtitle;
	_pinned->Visibility = Shown(item->Pinned);
	_unread->Text = item->Unread > 0 ? item->Unread.ToString() : L"";
	_unread->Foreground = subtitle;
	_unread->Visibility = Shown(item->Unread > 0);
}

void ChatItemControl::ShowPicture(ChatItem^ item)
{
	// The picture once the core has it, else WhatsApp's default for the kind
	// of chat (AssetStore.GetDefaultChatIcon); a row shown without a picture
	// asked for yet asks now.
	String^ uri = item->AvatarUri;
	if (uri->IsEmpty())
	{
		uri = ref new String(kAssets) + (item->IsGroup ? L"default-group-icon.png" : L"default-contact-icon.png");
	}
	if (!item->AvatarKnown)
	{
		Sup::Services::AppHost::Current().Chats().RequestAvatar(sup::data::utf8(item->Jid->Data(), item->Jid->Length()));
	}
	if (_picture != nullptr && uri == _picture)
	{
		return;
	}
	_picture = uri;
	if (_decodeWidth == 0)
	{
		// 54.4 DIP (WhatsApp's 68 x 0.8) in the screen's pixels: a picture
		// decoded at that size, not at the file's 640.
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		_decodeWidth = static_cast<int>(std::ceil(54.4 * scale));
	}
	auto bitmap = ref new BitmapImage();
	bitmap->DecodePixelWidth = _decodeWidth;
	bitmap->UriSource = ref new Uri(uri);
	_pictureImage->Source = bitmap;
}

void ChatItemControl::ShowStatus(ChatItem^ item)
{
	// ChatItemViewModel.GetStatusIconSource: ours only, not on a message
	// deleted for everyone; read and played are the blue checks as they are,
	// the rest WhatsApp's white icons in PhoneSubtleBrush.
	const bool shown = item->HasTicks;
	_status->Visibility = Shown(shown);
	if (!shown)
	{
		return;
	}
	const int status = item->LastStatus;
	const bool blue = status >= kRead;
	_statusImage->Visibility = Shown(blue);
	_statusIcon->Visibility = Shown(!blue);
	if (blue)
	{
		return;
	}
	const wchar_t *icon = status == kError ? L"inline-error.png"
		: status == kPending ? L"inline-clock.png"
		: status == kServerAck ? L"inline-check.png"
		: L"inline-double-check.png";
	if (icon != _statusPath)
	{
		_statusIcon->UriSource = Asset(icon);
		_statusPath = icon;
	}
	_statusIcon->Foreground = Resource(L"WaSubtleBrush");
}

void ChatItemControl::ShowMedia(ChatItem^ item, Brush^ subtitle)
{
	const PreviewIcon icon = static_cast<PreviewIcon>(item->PreviewIcon);
	_media->Visibility = Shown(icon != PreviewIcon::None);
	if (icon == PreviewIcon::None)
	{
		return;
	}
	// The microphone: blue once ours was played, green when someone else's -
	// coloured PNGs; ours not played yet, the white one in subtle.
	const sup::data::MicColor mic = static_cast<sup::data::MicColor>(item->MicColor);
	const bool coloured = icon == PreviewIcon::Mic && mic != sup::data::MicColor::Subtle;
	_mediaImage->Visibility = Shown(coloured);
	_mediaIcon->Visibility = Shown(!coloured);
	if (coloured)
	{
		_mediaImage->Source = ref new BitmapImage(Asset(mic == sup::data::MicColor::Blue ? L"inline-blue-mic.png"
			: L"inline-green-mic.png"));
		return;
	}
	const wchar_t *path = MediaIcon(icon);
	if (path != _mediaPath)
	{
		_mediaIcon->UriSource = Asset(path);
		_mediaPath = path;
	}
	_mediaIcon->Foreground = icon == PreviewIcon::Mic ? Resource(L"WaSubtleBrush") : subtitle;
}
