//
// ChatInputPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatInputPanel.xaml.h"
#include "Data\preview.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Input;

namespace
{
	const double kSlideStart = 60;    // 75 x 0.8: the hint starts to follow the finger
	const double kSlideCancel = 280;  // 350 x 0.8: cancelled

	TimeSpan Ms(int ms)
	{
		TimeSpan t;
		t.Duration = ms * 10000LL;
		return t;
	}
}

ChatInputPanel::ChatInputPanel()
	: _attach(false), _pressX(0), _pressed(false), _cancelled(false), _ticks(0)
{
	InitializeComponent();
	WeakReference weak(this);
	Box->TextChanged = [weak]()
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && self->TextChanged)
		{
			self->TextChanged();
		}
	};
}

void ChatInputPanel::SetReply(MessageItem^ item, String^ author)
{
	_reply = item;
	ReplyPanel->Visibility = item != nullptr ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (item == nullptr)
	{
		return;
	}
	ReplyAuthor->Text = author;
	ReplyText->Text = item->Text;
}

void ChatInputPanel::ShowAttach(double height)
{
	_attach = height > 0;
	AttachHost->Height = height;
	AttachHost->Visibility = _attach ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void ChatInputPanel::OnDismissReply(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SetReply(nullptr, nullptr);
}

void ChatInputPanel::OnMicPressed(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	if (_pressed || _recorder.Active())
	{
		return;
	}
	MicButton->CapturePointer(e->Pointer);
	_pressed = true;
	_cancelled = false;
	_pressX = e->GetCurrentPoint(this)->Position.X;
	StartTone->Position = Ms(0);
	StartTone->Play();
	// 2.16 began 0.25 s after the press: the tone is not recorded, a tap is no message.
	if (_delay == nullptr)
	{
		_delay = ref new DispatcherTimer();
		_delay->Interval = Ms(250);
		WeakReference weak(this);
		_delay->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->_delay->Stop();
				if (self->_pressed)
				{
					self->BeginRecording();
				}
			}
		});
	}
	_delay->Start();
	e->Handled = true;
}

void ChatInputPanel::BeginRecording()
{
	ShowRecording(true);
	WeakReference weak(this);
	_recorder.Start([weak](bool started)
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && !started)
		{
			self->ShowRecording(false);  // the microphone is taken (a call), or not allowed
		}
	});
}

void ChatInputPanel::OnMicMoved(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	if (!_pressed || _cancelled || RecordPanel->Visibility != Windows::UI::Xaml::Visibility::Visible)
	{
		return;
	}
	const double dx = e->GetCurrentPoint(this)->Position.X - _pressX;
	if (dx > kSlideCancel)
	{
		_cancelled = true;
		EndRecording(false);
		return;
	}
	const bool sliding = dx > kSlideStart;
	SlideShift->X = sliding ? (dx - kSlideStart) * 0.6 : 0;
	SlideText->Opacity = sliding ? 1.0 - (dx - kSlideStart) / (kSlideCancel - kSlideStart) : 1.0;
}

void ChatInputPanel::OnMicReleased(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	MicButton->ReleasePointerCapture(e->Pointer);
	OnMicLost(sender, e);
}

void ChatInputPanel::OnMicLost(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (!_pressed)
	{
		return;
	}
	_pressed = false;
	if (_delay != nullptr && _delay->IsEnabled)
	{
		// Let go before it began: 2.16's warning, for a moment.
		_delay->Stop();
		ShowRecording(true);
		SlideText->Text = Sup::Services::AppHost::Current().Localizer().GetUpper(L"HoldToRecord");
		DurationText->Text = L"";
		RedMic->Opacity = 0;
		_ticks = -3;  // OnTick hides it after 1.5 s
		return;
	}
	if (!_cancelled)
	{
		EndRecording(true);
	}
}

void ChatInputPanel::EndRecording(bool send)
{
	ShowRecording(false);
	if (send)
	{
		StopTone->Position = Ms(0);
		StopTone->Play();
	}
	WeakReference weak(this);
	_recorder.Stop(send, [weak](const std::wstring &ogg)
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && !ogg.empty() && self->VoiceReady)
		{
			self->VoiceReady(ogg);
		}
	});
}

void ChatInputPanel::CancelRecording()
{
	_pressed = false;
	if (_delay != nullptr)
	{
		_delay->Stop();
	}
	if (_recorder.Active())
	{
		EndRecording(false);
	}
	ShowRecording(false);
}

void ChatInputPanel::ShowRecording(bool on)
{
	RecordPanel->Visibility = on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (_timer == nullptr)
	{
		_timer = ref new DispatcherTimer();
		_timer->Interval = Ms(500);
		WeakReference weak(this);
		_timer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->OnTick();
			}
		});
	}
	if (!on)
	{
		_timer->Stop();
		return;
	}
	SlideText->Text = Sup::Services::AppHost::Current().Localizer().GetUpper(L"SlideToCancel");
	SlideText->Opacity = 1;
	SlideShift->X = 0;
	DurationText->Text = L"0:00";
	RedMic->Opacity = 1;
	_ticks = 0;
	_timer->Start();
}

// Twice a second: the duration, the red microphone blinking; or the warning's end.
void ChatInputPanel::OnTick()
{
	if (_ticks < 0)
	{
		if (++_ticks == 0)
		{
			ShowRecording(false);
		}
		return;
	}
	++_ticks;
	const std::string d = sup::data::formatDuration(_recorder.Seconds());
	DurationText->Text = ref new String(std::wstring(d.begin(), d.end()).c_str());
	RedMic->Opacity = _ticks % 2 ? 0.3 : 1.0;
}
