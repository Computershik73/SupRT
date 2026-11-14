//
// MessageFooter.h
// A bubble's footer - WhatsApp 2.16's MessageFooterPanel: "edited" (Sup's,
// spec UI §7), the time (FormatCompact, TimeDisplay.Always) and our status
// icon - the clock, a check, two, the blue checks once read, the error. A
// status that changes while the bubble is shown fades out and in (300 ms
// each, PerformAnimatedStatusUpdate); a bubble filled for another message
// shows it at once.
//
// Over a picture (a photo or video without a caption: ShouldUseFooterProtection)
// the time is white and the icons are WhatsApp's solid ones (InlineSolidWhite*),
// on the picture's shade.
//
// Modern Metro (M3): only a run's last bubble shows it (or one tapped), its
// text 12.8 at 0.7 in the bubble's text colour, a starred message's star
// before the time.
//
// The text before it keeps room for it at the end of its last line (spec UI
// §6.3): Width() measures the footer as filled, once its template is there.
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
		public ref class MessageFooter sealed : Windows::UI::Xaml::Controls::Control
		{
		public:
			MessageFooter();

		internal:
			void Show(ViewModels::MessageItem^ item, bool onPicture);
			// Its width as filled now (DIP).
			double Width();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill(bool animate);
			const wchar_t *StatusIcon() const;

			ViewModels::MessageItem^ _item;
			bool _onPicture;
			int64_t _shownId;            // the message the status icon shows
			const wchar_t *_shownIcon;   // and which icon it has
			Windows::UI::Xaml::Controls::TextBlock^ _star;
			Windows::UI::Xaml::Controls::TextBlock^ _edited;
			Windows::UI::Xaml::Controls::TextBlock^ _time;
			Windows::UI::Xaml::Controls::Image^ _status;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fade;
		};
	}
}
