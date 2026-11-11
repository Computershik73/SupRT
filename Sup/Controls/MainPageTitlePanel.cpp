//
// MainPageTitlePanel.cpp
//

#include "pch.h"
#include "Controls\MainPageTitlePanel.h"
#include "Controls\Motion.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;

MainPageTitlePanel::MainPageTitlePanel()
	: _unread(0), _missed(0), _statusShown(false)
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

void MainPageTitlePanel::Status::set(String^ value)
{
	if (value == _status)
	{
		return;
	}
	_status = value;
	ShowStatus(true);
}

void MainPageTitlePanel::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_icon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Icon"));
	_count = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Count"));
	_callIcon = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_CallIcon"));
	_callCount = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_CallCount"));
	_statusPanel = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Status"));
	_ring = dynamic_cast<ProgressRing^>(GetTemplateChild(L"PART_Ring"));
	_statusText = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_StatusText"));
	_statusShown = false;
	Show();
	ShowStatus(false);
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

// The line's text changes in place; the line itself comes and goes by a fade
// (the last text stays through the fade out), the ring turning only while shown.
void MainPageTitlePanel::ShowStatus(bool animate)
{
	if (_statusPanel == nullptr || _ring == nullptr || _statusText == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	const bool on = !_status->IsEmpty();
	if (on)
	{
		_statusText->Text = _status;
	}
	if (on == _statusShown)
	{
		return;
	}
	_statusShown = on;
	if (_fade != nullptr)
	{
		_fade->Stop();
		_fade = nullptr;
	}
	_ring->IsActive = on;
	_statusPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
	_statusPanel->Opacity = on ? 1 : 0;
	if (!animate)
	{
		_statusPanel->Visibility = on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
		return;
	}
	_fade = ref new Storyboard();
	Motion::AddFade(_fade, _statusPanel, on ? 0 : 1, on ? 1 : 0, 0, 0.2);
	WeakReference weak(this);
	_fade->Completed += ref new EventHandler<Object^>([weak](Object^ sender, Object^)
	{
		MainPageTitlePanel^ self = weak.Resolve<MainPageTitlePanel>();
		if (self == nullptr || !Object::ReferenceEquals(self->_fade, sender))
		{
			return;  // a newer fade took over
		}
		self->_fade->Stop();  // the panel's own opacity is the end value
		self->_fade = nullptr;
		if (!self->_statusShown)
		{
			self->_statusPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	});
	_fade->Begin();
}
