//
// MessageFooter.h
// A bubble's footer - WhatsApp 2.16's MessageFooterPanel: "edited" (Sup's,
// spec UI §7), the time (FormatCompact, TimeDisplay.Always) and our status
// icon - the clock, a check, two, the blue checks once read, the error. A
// status that changes while the bubble is shown fades out and in (300 ms
// each, PerformAnimatedStatusUpdate); a bubble filled for another message
// shows it at once.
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
			void Show(ViewModels::MessageItem^ item);
			// Its width as filled now (DIP).
			double Width();

		protected:
			virtual void OnApplyTemplate() override;

		private:
			void Fill(bool animate);
			const wchar_t *StatusIcon() const;

			ViewModels::MessageItem^ _item;
			int64_t _shownId;            // the message the status icon shows
			const wchar_t *_shownIcon;   // and which icon it has
			Windows::UI::Xaml::Controls::TextBlock^ _edited;
			Windows::UI::Xaml::Controls::TextBlock^ _time;
			Windows::UI::Xaml::Controls::Image^ _status;
			Windows::UI::Xaml::Media::Animation::Storyboard^ _fade;
		};
	}
}
