//
// InfoField.h
// A field of an info page, "label over value" (modern Metro M4; spec §6.4
// after the People card). The label is a head as the main page's tabs are
// (WaTabHeaderTemplate: Segoe WP Light 32 in lower case, a count after it
// Semibold 14.4 in the accent's text colour) - the mock-up's small capitals,
// Semibold 12.8 spaced, read as captions of another app beside the pivot's
// headers. Under it the value, the second line of a row: Segoe WP 18.14,
// subtle (WaFieldValueStyle). Made in code: the fields come and go with the
// model (a person's about, their groups in common) and Services/BookFooter
// adds the address book's own - one maker keeps them alike. With a tap the
// whole field is a bare button (tilt only, spec rule 4). Head alone is a
// section's ("media 12", "participants 7").
//
// The label is put in lower case here, in the app's language
// (Localizer::Lower): TextBlock has no text transform on 8.1. UI thread only.
//

#pragma once

#include <functional>

namespace Sup
{
	namespace Controls
	{
		class InfoField
		{
		public:
			// A head: the title and, not nullptr or "", a count after it.
			static Windows::UI::Xaml::FrameworkElement^ Head(Platform::String^ title, Platform::String^ count);
			// value nullptr or "": the label only. tap empty: not a button.
			static Windows::UI::Xaml::FrameworkElement^ Make(Platform::String^ label, Platform::String^ value,
				std::function<void()> tap, Platform::String^ count = nullptr);
		};
	}
}
