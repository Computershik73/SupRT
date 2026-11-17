//
// AudioMessageView.h
// A voice message or an audio file - WhatsApp 2.16's AudioMessageViewPanel,
// the bubble's content width + 9.6 wide, in three columns:
// - a voice message (PTT): the sender's picture 64 (80 x 0.8) with the
//   microphone at its corner - grey ours unplayed, blue played, green
//   theirs (PttMessageViewModel.PttMicIconSource) - on the right of theirs,
//   on the left of ours; the round button 38.4; the playback bar and the
//   duration;
// - an audio file: WhatsApp's audio picture on the panel's white at 51/255,
//   the button, the size until downloaded, then the bar.
// The round button downloads, then plays here (Services/VoicePlayer, which
// makes Opus playable): the button pauses while it plays, the bar fills and
// the duration counts the position, as 2.16's PlaybackSlider did. The picture is the chat's for
// someone else's voice message in a one-to-one chat, else the default one
// (Sup knows no pictures of group members yet).
//
// Template in Themes/Messages.xaml. UI thread only.
//

#pragma once

#include "ViewModels\MessageItem.h"

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class AudioMessageView sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			AudioMessageView();
			virtual ~AudioMessageView();

		internal:
			void Show(ViewModels::MessageItem^ item);
			void ShowProgress();
			// AudioMessageViewModel.FooterMargin's right: past the picture on the right.
			double FooterRight() const;

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill();
			void ShowPlayback();
			void OnClick(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMediaButton(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			bool IsFile() const;  // an audio file, not a voice note: the new button

			ViewModels::MessageItem^ _item;
			Windows::UI::Xaml::Controls::Grid^ _root;
			Windows::UI::Xaml::Shapes::Rectangle^ _thumbBack;
			Windows::UI::Xaml::Controls::Image^ _thumb;
			Windows::UI::Xaml::Controls::Image^ _mic;
			Windows::UI::Xaml::FrameworkElement^ _button;
			Windows::UI::Xaml::Controls::BitmapIcon^ _buttonIcon;
			Windows::UI::Xaml::UIElement^ _pause;
			Windows::UI::Xaml::Controls::Button^ _mediaButton;  // an audio file's (WaMediaButtonStyle)
			Windows::UI::Xaml::FrameworkElement^ _barFill;
			int _voiceSubscription;
			Windows::UI::Xaml::FrameworkElement^ _bar;
			Windows::UI::Xaml::Controls::TextBlock^ _duration;
			Windows::UI::Xaml::Controls::TextBlock^ _info;
			Windows::UI::Xaml::Controls::ProgressBar^ _progress;
			Platform::String^ _thumbUri;  // as set
			const wchar_t *_icon;
		};
	}
}
