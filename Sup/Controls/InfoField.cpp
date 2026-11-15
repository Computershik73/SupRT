//
// InfoField.cpp
//

#include "pch.h"
#include "Controls\InfoField.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

FrameworkElement^ InfoField::Make(String^ label, String^ value, std::function<void()> tap)
{
	auto resources = Application::Current->Resources;
	auto lines = ref new StackPanel();
	auto head = ref new TextBlock();
	head->Style = safe_cast<Windows::UI::Xaml::Style^>(resources->Lookup(L"WaFieldLabelStyle"));
	head->Text = Sup::Services::AppHost::Current().Localizer().Upper(label);
	lines->Children->Append(head);
	if (value != nullptr && !value->IsEmpty())
	{
		auto body = ref new TextBlock();
		body->Style = safe_cast<Windows::UI::Xaml::Style^>(resources->Lookup(L"WaFieldValueStyle"));
		body->Text = value;
		lines->Children->Append(body);
	}
	const Thickness top(0, 9.6, 0, 0);  // .fv padding-top 6px
	if (!tap)
	{
		lines->Margin = top;
		return lines;
	}
	auto button = ref new Button();
	button->Style = safe_cast<Windows::UI::Xaml::Style^>(resources->Lookup(L"WaBareButtonStyle"));
	button->HorizontalAlignment = HorizontalAlignment::Stretch;
	button->HorizontalContentAlignment = HorizontalAlignment::Left;
	button->Margin = top;
	button->Content = lines;
	button->Click += ref new RoutedEventHandler([tap](Object^, RoutedEventArgs^) { tap(); });
	return button;
}
