//
// MainPageTitlePanel.cpp
//

#include "pch.h"
#include "Controls\MainPageTitlePanel.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;

MainPageTitlePanel::MainPageTitlePanel()
	: _named(true), _statusShown(false), _ringed(true)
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
	ShowStatus();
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
	ShowStatus();
}

void MainPageTitlePanel::SetNamed(bool named)
{
	_named = named;
	ShowName();
}

void MainPageTitlePanel::SetRinged(bool ringed)
{
	_ringed = ringed;
	_statusShown = !_statusShown;  // shown again as it is
	ShowStatus();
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

// The line's text changes in place; the line itself comes and goes at once,
// the ring turning only while shown.
void MainPageTitlePanel::ShowStatus()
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
	_ring->IsActive = on && _ringed;
	if (auto box = dynamic_cast<FrameworkElement^>(_ring->Parent))
	{
		box->Visibility = _ringed ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
	_statusText->Margin = Thickness(_ringed ? 6.4 : 0, 0, 0, 3);  // the template's 6.4 from the ring
	// Shown or gone at once (modern Metro §5: opacity is a switch, not a fade);
	// through the page all the same: the headers under the title slide to
	// their new place (Reflow).
	FrameworkElement^ panel = _statusPanel;
	Change([panel, on]()
	{
		panel->Visibility = on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	});
}
