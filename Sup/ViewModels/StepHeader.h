//
// StepHeader.h
// The setup wizard's header: the step's name and, greyed after it, the steps
// still ahead (Data/setupflow nextSteps) - the main page's other tabs, which
// a locked pivot of 8.1 hides (its headers' UnselectedLocked state takes them
// to opacity 0), so the wizard's one item carries them in its own header.
// Immutable, as TabHeader: a step change or a language switch is a new object
// for PivotItem::Header (SetupPage::ShowHeader); the template is SetupPage's
// StepHeaderTemplate.
//

#pragma once

#include <collection.h>

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class StepHeader sealed
		{
		public:
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			// The names ahead, a vector of String^ for an ItemsControl (Object^: the
			// binding takes it as a bindable vector without a type of its own).
			property Platform::Object^ Next { Platform::Object^ get() { return _next; } }

		internal:
			StepHeader(Platform::String^ title, Platform::Collections::Vector<Platform::String^>^ next)
				: _title(title), _next(next) {}

		private:
			Platform::String^ _title;
			Platform::Collections::Vector<Platform::String^>^ _next;
		};
	}
}
