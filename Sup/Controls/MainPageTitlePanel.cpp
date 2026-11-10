//
// MainPageTitlePanel.cpp
//

#include "pch.h"
#include "Controls\MainPageTitlePanel.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

MainPageTitlePanel::MainPageTitlePanel()
	: _unread(0), _missed(0)
{
	DefaultStyleKey = L"Sup.Controls.MainPageTitlePanel";
}

void MainPageTitlePanel::UnreadChats::set(int value)
{
	if (value == _unread)
	{
		return;
	}
	_unread = value;
	Show();
}

void MainPageTitlePanel::MissedCalls::set(int value)
{
	if (value == _missed)
	{
		return;
	}
	_missed = value;
	Show();
}

void MainPageTitlePanel::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_icon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Icon"));
	_count = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Count"));
	_callIcon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_CallIcon"));
	_callCount = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_CallCount"));
	Show();
}

void MainPageTitlePanel::Show()
{
	if (_icon == nullptr || _count == nullptr || _callIcon == nullptr || _callCount == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	// MainPageTitlePanel.UpdateUI: both parts shown while unreadChats > 0.
	const Windows::UI::Xaml::Visibility shown = _unread > 0
		? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_icon->Visibility = shown;
	_count->Visibility = shown;
	_count->Text = _unread > 0 ? _unread.ToString() : L"";
	const Windows::UI::Xaml::Visibility missed = _missed > 0
		? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_callIcon->Visibility = missed;
	_callCount->Visibility = missed;
	_callCount->Text = _missed > 0 ? _missed.ToString() : L"";
}
