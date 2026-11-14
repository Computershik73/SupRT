//
// TabHeader.h
// A main-page tab's header with its count (modern Metro §6.1: "chats³",
// "calls¹" - the counts moved there from the title). Immutable: a new count
// is a new header object for PivotItem::Header (MetroMainView::ShowHeaders),
// so nothing here notifies; the template is WaTabHeaderTemplate.
//

#pragma once

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class TabHeader sealed
		{
		public:
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Platform::String^ Count { Platform::String^ get() { return _count; } }  // "" none
			property Windows::UI::Xaml::Visibility CountVisibility
			{
				Windows::UI::Xaml::Visibility get()
				{
					return _count->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
				}
			}

		internal:
			TabHeader(Platform::String^ title, int count)
				: _title(title), _count(count > 0 ? count.ToString() : L"") {}

		private:
			Platform::String^ _title;
			Platform::String^ _count;
		};
	}
}
