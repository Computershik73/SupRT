//
// AudioMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\AudioMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\MessageBubble.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <cmath>

using namespace Sup::Controls;
using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	String^ Str(const std::string &utf8)
	{
		const std::wstring s = utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}

	const double kThumb = 64;  // GetTargetThumbnailSizeImpl: 80 x 0.8
}

AudioMessageView::AudioMessageView()
	: _voiceSubscription(0), _placing(false), _dragging(false)
{
	DefaultStyleKey = L"Sup.Controls.AudioMessageView";
	WeakReference weak(this);
	_voiceSubscription = Sup::Services::AppHost::Current().Voice().Subscribe([weak]()
	{
		if (AudioMessageView^ self = weak.Resolve<AudioMessageView>())
		{
			self->ShowPlayback();
		}
	});
}

AudioMessageView::~AudioMessageView()
{
	Sup::Services::AppHost::Current().Voice().Unsubscribe(_voiceSubscription);
}

void AudioMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_root = dynamic_cast<Grid^>(GetTemplateChild(L"PART_Root"));
	_thumbBack = dynamic_cast<Windows::UI::Xaml::Shapes::Rectangle^>(GetTemplateChild(L"PART_ThumbBack"));
	_thumb = dynamic_cast<Image^>(GetTemplateChild(L"PART_Thumb"));
	_mic = dynamic_cast<Image^>(GetTemplateChild(L"PART_Mic"));
	_button = dynamic_cast<Button^>(GetTemplateChild(L"PART_Button"));
	_bar = dynamic_cast<Slider^>(GetTemplateChild(L"PART_Bar"));
	_duration = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Duration"));
	_info = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Info"));
	_progress = dynamic_cast<ProgressBar^>(GetTemplateChild(L"PART_Progress"));
	_button->Click += ref new RoutedEventHandler(this, &AudioMessageView::OnClick);
	SwipeWithBubble(_button);  // a reply's swipe begun on the button is the bubble's
	_bar->ValueChanged += ref new Windows::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventHandler(
		this, &AudioMessageView::OnSeek);
	// A finger on the bar: the player's ticks leave it where the finger has it.
	// Handled presses too: the slider and its thumb take theirs.
	WeakReference weak(this);
	auto down = ref new PointerEventHandler([weak](Object^, PointerRoutedEventArgs^)
	{
		if (AudioMessageView^ self = weak.Resolve<AudioMessageView>())
		{
			self->_dragging = true;
		}
	});
	auto up = ref new PointerEventHandler([weak](Object^, PointerRoutedEventArgs^)
	{
		if (AudioMessageView^ self = weak.Resolve<AudioMessageView>())
		{
			self->_dragging = false;
			self->ShowPlayback();
		}
	});
	_bar->AddHandler(UIElement::PointerPressedEvent, down, true);
	_bar->AddHandler(UIElement::PointerReleasedEvent, up, true);
	_bar->AddHandler(UIElement::PointerCaptureLostEvent, up, true);
	_bar->AddHandler(UIElement::PointerCanceledEvent, up, true);
	_thumbUri = nullptr;
	Fill();
}

void AudioMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

double AudioMessageView::FooterRight() const
{
	// FooterMargin: an audio file 9 x 0.8; theirs voice past the picture
	// (18 x 0.8 + the picture); ours the bubble's 6 x 0.8.
	if (_item == nullptr || _item->KindOf() != MessageKind::Voice)
	{
		return 7.2;
	}
	return _item->FromMe ? 4.8 : 14.4 + kThumb;
}

void AudioMessageView::Fill()
{
	if (_item == nullptr || _root == nullptr)
	{
		return;
	}
	const MessageRow &row = _item->Row();
	const bool voice = _item->KindOf() == MessageKind::Voice;
	const bool right = voice && !row.fromMe;  // ShouldShowThumbnailOnRight
	_root->Width = BubbleContentWidth() + 9.6;
	_root->Background = voice ? nullptr
		: safe_cast<Windows::UI::Xaml::Media::Brush^>(Application::Current->Resources->Lookup(L"WaPanelBrush"));

	// Columns: picture, button, bar - mirrored for their voice messages.
	_root->ColumnDefinitions->GetAt(1)->Width = right ? GridLength(1, GridUnitType::Star) : GridLength(0, GridUnitType::Auto);
	_root->ColumnDefinitions->GetAt(2)->Width = right ? GridLength(0, GridUnitType::Auto) : GridLength(1, GridUnitType::Star);
	const int thumbColumn = right ? 2 : 0;
	const int barColumn = right ? 1 : 2;
	Grid::SetColumn(_thumbBack, thumbColumn);
	Grid::SetColumn(_thumb, thumbColumn);
	Grid::SetColumn(_mic, thumbColumn);
	Grid::SetColumn(_button, right ? 0 : 1);
	Grid::SetColumn(_bar, barColumn);
	Grid::SetColumn(_duration, barColumn);
	Grid::SetColumn(_info, barColumn);
	Grid::SetColumn(_progress, barColumn);

	// The picture: voice - the sender's, the microphone at its inner corner;
	// audio - WhatsApp's audio picture at 0.8 on the panel's white.
	_thumbBack->Visibility = Shown(!voice);
	_mic->Visibility = Shown(voice);
	String^ uri = L"ms-appx:///Assets/Wa/audio.png";
	if (voice)
	{
		const ChatHeader &header = Sup::Services::AppHost::Current().Messages().Header();
		const std::string avatar = !row.fromMe && header.kind == ChatKind::User && !header.avatarPath.empty()
			? localFileUri(Sup::Services::AppHost::Current().LocalFolder(), header.avatarPath) : std::string();
		uri = avatar.empty() ? ref new String(L"ms-appx:///Assets/Wa/default-contact-icon.png") : Str(avatar);
		_mic->HorizontalAlignment = right ? Windows::UI::Xaml::HorizontalAlignment::Left : Windows::UI::Xaml::HorizontalAlignment::Right;
		_mic->Source = ref new BitmapImage(ref new Uri(!row.fromMe ? L"ms-appx:///Assets/Wa/mic-green.png"
			: row.status == MsgStatus::Played ? L"ms-appx:///Assets/Wa/mic-blue.png" : L"ms-appx:///Assets/Wa/mic-grey.png"));
	}
	_thumb->Width = voice ? kThumb : kThumb * 0.8;
	_thumb->Height = _thumb->Width;
	if (uri != _thumbUri)
	{
		auto bitmap = ref new BitmapImage();
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		bitmap->DecodePixelWidth = static_cast<int>(std::ceil(kThumb * scale));
		bitmap->UriSource = ref new Uri(uri);
		_thumb->Source = bitmap;
		_thumbUri = uri;
	}

	// The button (Data/mediabutton): download, cancel while it moves, retry,
	// then play / pause (ShowPlayback); its colour the bubble's text.
	const bool here = MediaHere(row);
	const bool moving = MediaMoving(_item);
	_button->Margin = Thickness(right ? 8 : 12.8, 0, 0, 0);
	_button->Foreground = SideText(_item);

	// The bar and the duration once the file is here (ShouldShowPlaybackBar);
	// before, an audio file's size (MediaInfoStr), a voice message's duration.
	const bool bar = here && !moving;
	_bar->Visibility = Shown(bar || voice && !moving);
	_bar->IsEnabled = bar;  // nothing to seek before the file is here: a press there is the bubble's
	_bar->Foreground = SideText(_item);
	_duration->Visibility = Shown(voice && !moving);
	_duration->Text = Str(formatDuration(row.duration));
	const bool info = !voice && !here && !moving;
	_info->Visibility = Shown(info);
	if (info)
	{
		_info->Text = Sup::Services::AppHost::Current().Format().FileSize(row.size);
	}
	ShowProgress();
	ShowPlayback();
}

// The button by the message's state (pause while this one plays), the bar at
// the position - the player's, or the place kept for it (Seek) - unless a
// finger holds it, and the duration counting that position.
void AudioMessageView::ShowPlayback()
{
	if (_item == nullptr || _bar == nullptr)
	{
		return;
	}
	const Sup::Services::VoicePlayer &player = Sup::Services::AppHost::Current().Voice();
	const MessageRow &row = _item->Row();
	const bool current = player.Current() == row.id;
	const bool playing = current && player.Playing();
	const MediaButton which = ShowMediaButton(_button, _item);
	if (which == MediaButton::None)
	{
		// Keeps its room, as WhatsApp's (ours, being sent).
		_button->Visibility = Windows::UI::Xaml::Visibility::Visible;
		_button->Opacity = 0;
		_button->IsHitTestVisible = false;
	}
	else
	{
		_button->Opacity = 1;
		_button->IsHitTestVisible = true;
		if (which == MediaButton::Play && playing)
		{
			safe_cast<SymbolIcon^>(_button->Content)->Symbol = Symbol::Pause;
		}
	}
	const double fraction = current ? player.Fraction() : player.PendingFraction(row.id);
	if (!_dragging)
	{
		_placing = true;
		_bar->Value = fraction;
		_placing = false;
	}
	if (_item->KindOf() == MessageKind::Voice)
	{
		const int at = current ? player.PositionSeconds() : static_cast<int>(row.duration * fraction);
		_duration->Text = Str(formatDuration(current || fraction > 0 ? at : row.duration));
	}
}

void AudioMessageView::OnSeek(Object^ sender, Windows::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs^ e)
{
	(void) sender;
	if (_placing || _item == nullptr || !MediaHere(_item->Row()))
	{
		return;  // the player's own tick, or nothing to play yet
	}
	Sup::Services::AppHost::Current().Voice().Seek(_item->Row().id, e->NewValue);
}

void AudioMessageView::ShowProgress()
{
	if (_item == nullptr || _progress == nullptr)
	{
		return;
	}
	const bool moving = MediaMoving(_item);
	ShowPlayback();  // the button: "cancel" while it moves
	_progress->Visibility = Shown(moving);
	if (moving)
	{
		const double p = _item->Progress;
		_progress->IsIndeterminate = p <= 0;
		_progress->Value = p > 0 ? p : 0;
	}
}

void AudioMessageView::OnClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_item == nullptr || MessageBubble::JustSwiped())
	{
		return;  // nothing shown, or the end of a swipe
	}
	const MessageRow &row = _item->Row();
	if (mediaButton(row, MediaMoving(_item)) == MediaButton::Play && !row.mediaPath.empty())
	{
		Sup::Services::AppHost::Current().Voice().Toggle(row.id, row.mediaPath);  // here: play or pause in place
		return;
	}
	ActMediaButton(_item, nullptr);  // download, cancel, retry
}
