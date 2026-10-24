//
// WaInputBox.cpp
//

#include "pch.h"
#include "Controls\WaInputBox.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

WaInputBox::WaInputBox()
	: _pending(L"")
{
	DefaultStyleKey = L"Sup.Controls.WaInputBox";
}

void WaInputBox::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_text = dynamic_cast<TextBox^>(GetTemplateChild(L"PART_Text"));
	_box = dynamic_cast<Border^>(GetTemplateChild(L"PART_Box"));
	_tail = dynamic_cast<Shapes::Polygon^>(GetTemplateChild(L"PART_Tail"));
	if (_text == nullptr)
	{
		return;
	}
	_text->Text = _pending;
	WeakReference weak(this);
	_text->TextChanged += ref new TextChangedEventHandler([weak](Object^, TextChangedEventArgs^)
	{
		WaInputBox^ self = weak.Resolve<WaInputBox>();
		if (self != nullptr && self->TextChanged)
		{
			self->TextChanged();
		}
	});
	_text->GotFocus += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (WaInputBox^ self = weak.Resolve<WaInputBox>())
		{
			self->ShowFocus(true);
		}
	});
	_text->LostFocus += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (WaInputBox^ self = weak.Resolve<WaInputBox>())
		{
			self->ShowFocus(false);
		}
	});
	ShowFocus(false);
}

String^ WaInputBox::Text()
{
	return _text != nullptr ? _text->Text : _pending;
}

void WaInputBox::SetText(String^ text)
{
	_pending = text;
	if (_text != nullptr)
	{
		_text->Text = text;
		_text->SelectionStart = text->Length();  // the caret after it, as the draft was left
	}
}

void WaInputBox::FocusText()
{
	if (_text != nullptr)
	{
		_text->Focus(Windows::UI::Xaml::FocusState::Programmatic);
	}
}

void WaInputBox::ShowFocus(bool focused)
{
	// EmojiTextBoxViewModel.TextBoxBrush: Colors.LightGray / Colors.White.
	auto brush = ref new SolidColorBrush(focused ? Colors::White : Colors::LightGray);
	_box->Background = brush;
	_tail->Fill = brush;
}
