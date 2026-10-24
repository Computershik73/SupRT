//
// MessageFooter.cpp
//

#include "pch.h"
#include "Controls\MessageFooter.h"
#include "Services\AppHost.h"

#include <limits>

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	// sup::data::MsgStatus.
	const int kError = 0, kPending = 1, kServerAck = 2, kDelivered = 3;
	const int64_t kFadeTicks = 3000000;  // 300 ms

	DoubleAnimation^ Fade(UIElement^ target, double to)
	{
		auto a = ref new DoubleAnimation();
		a->To = to;
		TimeSpan t;
		t.Duration = kFadeTicks;
		a->Duration = Duration(t);
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, L"Opacity");
		return a;
	}
}

MessageFooter::MessageFooter()
	: _shownId(0), _shownIcon(nullptr)
{
	DefaultStyleKey = L"Sup.Controls.MessageFooter";
}

void MessageFooter::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_edited = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Edited"));
	_time = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Time"));
	_status = dynamic_cast<Image^>(GetTemplateChild(L"PART_Status"));
	_shownId = 0;
	_shownIcon = nullptr;
	Fill(false);
}

void MessageFooter::Show(MessageItem^ item)
{
	_item = item;
	Fill(item != nullptr && item->Id() == _shownId);
}

double MessageFooter::Width()
{
	ApplyTemplate();
	const float inf = std::numeric_limits<float>::infinity();
	Measure(Size(inf, inf));
	return DesiredSize.Width;
}

const wchar_t *MessageFooter::StatusIcon() const
{
	// MessageViewModel.StatusIconSourceType: WhatsApp's white icons as they
	// are on a bubble, the blue checks once read or played.
	switch (_item->Status)
	{
	case kError: return L"ms-appx:///Assets/Wa/inline-error.png";
	case kPending: return L"ms-appx:///Assets/Wa/inline-clock.png";
	case kServerAck: return L"ms-appx:///Assets/Wa/inline-check.png";
	case kDelivered: return L"ms-appx:///Assets/Wa/inline-double-check.png";
	default: return L"ms-appx:///Assets/Wa/inline-blue-checks.png";
	}
}

void MessageFooter::Fill(bool animate)
{
	if (_item == nullptr || _time == nullptr)
	{
		return;  // no template yet: OnApplyTemplate fills it
	}
	_time->Text = _item->Time;
	const bool edited = _item->Edited;
	_edited->Visibility = edited ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (edited)
	{
		_edited->Text = Sup::Services::AppHost::Current().Localizer().Get(L"SupEdited");
	}
	if (!_item->FromMe)
	{
		if (_fade != nullptr)
		{
			_fade->Stop();
			_fade = nullptr;
		}
		_status->Opacity = 1;
		_status->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		_shownId = _item->Id();
		_shownIcon = nullptr;
		return;
	}
	_status->Visibility = Windows::UI::Xaml::Visibility::Visible;
	const wchar_t *icon = StatusIcon();
	if (icon == _shownIcon && _item->Id() == _shownId)
	{
		return;
	}
	_shownId = _item->Id();
	_shownIcon = icon;
	auto source = ref new BitmapImage(ref new Uri(ref new String(icon)));
	if (_fade != nullptr)
	{
		_fade->Stop();
		_fade = nullptr;
	}
	if (!animate)
	{
		_status->Opacity = 1;
		_status->Source = source;
		return;
	}
	// PerformAnimatedStatusUpdate: out 300 ms, the new icon, in 300 ms.
	_fade = ref new Storyboard();
	_fade->Children->Append(Fade(_status, 0.0));
	WeakReference weak(this);
	_fade->Completed += ref new EventHandler<Object^>([weak, source](Object^, Object^)
	{
		MessageFooter^ self = weak.Resolve<MessageFooter>();
		if (self == nullptr)
		{
			return;
		}
		self->_status->Source = source;
		self->_fade = ref new Storyboard();
		self->_fade->Children->Append(Fade(self->_status, 1.0));
		self->_fade->Begin();
	});
	_fade->Begin();
}
