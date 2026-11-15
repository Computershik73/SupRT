//
// InfoField.h
// A field of an info page, "label over value" (modern Metro M4, the mock-up's
// .fv; spec §6.4 after the People card): the label in capitals, Semibold 12.8
// spaced, subtle (WaFieldLabelStyle), over the value in Light 24
// (WaFieldValueStyle), 9.6 over it. Made in code: the fields come and go with
// the model (a person's about, their groups in common) and Services/BookFooter
// adds the address book's own - one maker keeps them alike. With a tap the
// whole field is a bare button (tilt only, spec rule 4); the label alone, with
// no value, is a section's head ("MEDIA - 12").
//
// The label is put in capitals here, in the app's language (Localizer::Upper):
// TextBlock has no text transform on 8.1. UI thread only.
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
			// value nullptr or "": the label only. tap empty: not a button.
			static Windows::UI::Xaml::FrameworkElement^ Make(Platform::String^ label, Platform::String^ value,
				std::function<void()> tap);
		};
	}
}
