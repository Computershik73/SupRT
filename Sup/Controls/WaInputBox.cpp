//
// WaInputBox.cpp
//

#include "pch.h"
#include "Controls\WaInputBox.h"
#include "Data\emoji.h"
#include "Services\AppHost.h"

#include <algorithm>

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
	_hint = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Hint"));
	if (_text == nullptr)
	{
		return;
	}
	_text->Text = _pending;
	WeakReference weak(this);
	_text->TextChanged += ref new TextChangedEventHandler([weak](Object^, TextChangedEventArgs^)
	{
		WaInputBox^ self = weak.Resolve<WaInputBox>();
		if (self != nullptr)
		{
			self->ShowHint();
			if (self->TextChanged)
			{
				self->TextChanged();
			}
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

void WaInputBox::Insert(String^ text)
{
	if (_text == nullptr)
	{
		return;
	}
	const std::wstring now(_text->Text->Data(), _text->Text->Length());
	const size_t at = (std::min)(static_cast<size_t>(_text->SelectionStart), now.size());
	const size_t length = (std::min)(static_cast<size_t>(_text->SelectionLength), now.size() - at);
	const std::wstring next = now.substr(0, at) + std::wstring(text->Data(), text->Length()) + now.substr(at + length);
	_text->Text = ref new String(next.c_str(), static_cast<unsigned>(next.size()));
	_text->SelectionStart = static_cast<int>(at + text->Length());
}

void WaInputBox::Backspace()
{
	if (_text == nullptr)
	{
		return;
	}
	const std::wstring now(_text->Text->Data(), _text->Text->Length());
	size_t end = (std::min)(static_cast<size_t>(_text->SelectionStart), now.size());
	size_t start = end;
	if (_text->SelectionLength > 0)
	{
		end = (std::min)(start + static_cast<size_t>(_text->SelectionLength), now.size());
	}
	else if (end > 0)
	{
		start = sup::data::previousCharacter(now, end);
	}
	if (start == end)
	{
		return;
	}
	const std::wstring next = now.substr(0, start) + now.substr(end);
	_text->Text = ref new String(next.c_str(), static_cast<unsigned>(next.size()));
	_text->SelectionStart = static_cast<int>(start);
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
	// EmojiTextBoxViewModel.TextBoxBrush: white with the focus; without it the
	// artifact's white at .85 (2.16's light grey).
	_box->Background = ref new SolidColorBrush(focused ? Colors::White : Windows::UI::ColorHelper::FromArgb(0xD9, 0xFF, 0xFF, 0xFF));
	ShowHint();
}

void WaInputBox::ShowHint()
{
	// Read again at every focus change: the language may have been switched since.
	_hint->Text = Sup::Services::AppHost::Current().Localizer().Get(L"TextInputTooltip");
	_hint->Visibility = _text->Text->IsEmpty() ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}
