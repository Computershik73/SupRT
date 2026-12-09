//
// HoldGesture.cpp
//

#include "pch.h"
#include "Controls\HoldGesture.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Input;

namespace
{
	const double kSlop = 9.6;            // DIP
	const int64_t kHoldTicks = 8000000;  // 0.8 s
}

HoldGesture::HoldGesture(UIElement^ target, std::function<void(UIElement^, Point)> held)
	: _target(target), _held(held), _pointer(0), _fired(false)
{
	_timer = ref new DispatcherTimer();
	TimeSpan hold;
	hold.Duration = kHoldTicks;
	_timer->Interval = hold;
	_timer->Tick += ref new EventHandler<Object^>(this, &HoldGesture::OnTick);
	_pressed = ref new PointerEventHandler(this, &HoldGesture::OnPressed);
	_moved = ref new PointerEventHandler(this, &HoldGesture::OnMoved);
	_ended = ref new PointerEventHandler(this, &HoldGesture::OnEnded);
	target->AddHandler(UIElement::PointerPressedEvent, _pressed, true);
	target->AddHandler(UIElement::PointerMovedEvent, _moved, true);
	target->AddHandler(UIElement::PointerReleasedEvent, _ended, true);
	target->AddHandler(UIElement::PointerCaptureLostEvent, _ended, true);
	target->AddHandler(UIElement::PointerCanceledEvent, _ended, true);
}

void HoldGesture::Detach()
{
	Cancel();
	if (UIElement^ target = _target.Resolve<UIElement>())
	{
		target->RemoveHandler(UIElement::PointerPressedEvent, _pressed);
		target->RemoveHandler(UIElement::PointerMovedEvent, _moved);
		target->RemoveHandler(UIElement::PointerReleasedEvent, _ended);
		target->RemoveHandler(UIElement::PointerCaptureLostEvent, _ended);
		target->RemoveHandler(UIElement::PointerCanceledEvent, _ended);
	}
}

void HoldGesture::OnPressed(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	UIElement^ target = _target.Resolve<UIElement>();
	if (target == nullptr)
	{
		return;
	}
	if (_source != nullptr)
	{
		Cancel();  // a second finger: no hold
		return;
	}
	_fired = false;
	_source = dynamic_cast<UIElement^>(e->OriginalSource);
	_start = e->GetCurrentPoint(target)->Position;
	_pointer = e->Pointer->PointerId;
	_timer->Start();
}

void HoldGesture::OnMoved(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	UIElement^ target = _target.Resolve<UIElement>();
	if (_source == nullptr || target == nullptr || e->Pointer->PointerId != _pointer)
	{
		return;
	}
	const Point at = e->GetCurrentPoint(target)->Position;
	const double dx = at.X - _start.X, dy = at.Y - _start.Y;
	if (dx * dx + dy * dy > kSlop * kSlop)
	{
		Cancel();
	}
}

void HoldGesture::OnEnded(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	if (e->Pointer->PointerId == _pointer)
	{
		Cancel();
	}
}

void HoldGesture::OnTick(Object^ sender, Object^ e)
{
	(void) sender;
	(void) e;
	UIElement^ source = _source;
	const Point at = _start;
	Cancel();
	if (source != nullptr)
	{
		_fired = true;
		_held(source, at);
	}
}

void HoldGesture::Cancel()
{
	_timer->Stop();
	_source = nullptr;
}
