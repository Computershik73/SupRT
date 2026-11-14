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
	: _statusShown(false)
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
	_statusPanel = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Status"));
	_ring = dynamic_cast<ProgressRing^>(GetTemplateChild(L"PART_Ring"));
	_statusText = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_StatusText"));
	_statusShown = false;
	ShowStatus(false);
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
