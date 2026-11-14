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
	: _named(true), _statusShown(false), _fadeRun(0)
{
	DefaultStyleKey = L"Sup.Controls.MainPageTitlePanel";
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
	_name = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Name"));
	_statusPanel = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Status"));
	ShowName();
	_ring = dynamic_cast<ProgressRing^>(GetTemplateChild(L"PART_Ring"));
	_statusText = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_StatusText"));
	_statusShown = false;
	ShowStatus(false);
}

void MainPageTitlePanel::SetNamed(bool named)
{
	_named = named;
	ShowName();
}

void MainPageTitlePanel::ShowName()
{
	if (_name == nullptr || _statusPanel == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	_name->Visibility = _named ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_statusPanel->Margin = Thickness(_named ? 9.6 : 0, 0, 0, 0);  // 9.6 from "SUP"
}

void MainPageTitlePanel::Change(std::function<void()> change)
{
	if (Reflow)
	{
		Reflow(change);
	}
	else
	{
		change();
	}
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
	_statusPanel->Opacity = on ? 1 : 0;
	if (!animate)
	{
		// Through the page all the same: what is under the title gets its room.
		FrameworkElement^ panel = _statusPanel;
		Change([panel, on]()
		{
			panel->Visibility = on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
		});
		return;
	}
	if (on && _statusPanel->Visibility != Windows::UI::Xaml::Visibility::Visible)
	{
		// Laid out first (the page moves the headers down), then faded in.
		FrameworkElement^ panel = _statusPanel;
		Change([panel]() { panel->Visibility = Windows::UI::Xaml::Visibility::Visible; });
	}
	_fade = ref new Storyboard();
	Motion::AddFade(_fade, _statusPanel, on ? 0 : 1, on ? 1 : 0, 0, 0.2);
	// Which fade ended is told by a count, not by the sender: Completed's
	// sender need not be the same interface pointer as _fade, and with
	// ReferenceEquals the line faded out but kept its room (the phone,
	// 2026-11-14).
	const unsigned run = ++_fadeRun;
	WeakReference weak(this);
	_fade->Completed += ref new EventHandler<Object^>([weak, run](Object^, Object^)
	{
		MainPageTitlePanel^ self = weak.Resolve<MainPageTitlePanel>();
		if (self == nullptr || self->_fadeRun != run || self->_fade == nullptr)
		{
			return;  // a newer fade took over
		}
		self->_fade->Stop();  // the panel's own opacity is the end value
		self->_fade = nullptr;
		if (!self->_statusShown)
		{
			// Faded out: now out of the layout (the page moves the headers up).
			FrameworkElement^ panel = self->_statusPanel;
			self->Change([panel]() { panel->Visibility = Windows::UI::Xaml::Visibility::Collapsed; });
		}
	});
	_fade->Begin();
}
