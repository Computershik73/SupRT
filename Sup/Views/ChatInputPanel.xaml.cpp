//
// ChatInputPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatInputPanel.xaml.h"
#include "Controls\Motion.h"
#include "Data\preview.h"
#include "Services\AppHost.h"

#include <algorithm>
#include <limits>

using namespace Sup::Views;
using namespace Sup::Controls;
using Windows::UI::Xaml::Media::Animation::Storyboard;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Input;

namespace
{
	const double kSlideCancel = 200;  // the finger's way left that cancels (the microphone goes along)
	const double kSlide = 0.25;       // s: the reply line and the attach room, in and out
	const wchar_t kMoveY[] = L"(UIElement.RenderTransform).(TranslateTransform.Y)";
	const double kLock = 60;          // its way up that locks
	const int kFadeMs = 220;

	TimeSpan Ms(int ms)
	{
		TimeSpan t;
		t.Duration = ms * 10000LL;
		return t;
	}

	using Sup::Controls::Motion::Buzz;  // instead of 2.16's tones: felt in silent mode too

	// One property from `from` to `to`, ExponentialEase 6 out (modern Metro §5).
	// set() puts the end value in place before the board begins, and the board
	// holds `from` over it from its first frame; at its end it is only stopped:
	// a value written at a board's end does not show on the phone (spec M §8.3).
	// after: what may only happen once it is over (a panel leaving the layout).
	// dependent: Width, which only the UI thread animates.
	void Animate(DependencyObject^ target, String^ property, double from, double to, int ms, bool dependent,
		std::function<void(double)> set, std::function<void()> after = nullptr)
	{
		auto a = ref new Media::Animation::DoubleAnimation();
		a->From = from;
		a->To = to;
		a->Duration = Duration(Ms(ms));
		a->EnableDependentAnimation = dependent;
		auto ease = ref new Media::Animation::ExponentialEase();
		ease->EasingMode = Media::Animation::EasingMode::EaseOut;
		ease->Exponent = 6;
		a->EasingFunction = ease;
		auto board = ref new Media::Animation::Storyboard();
		Media::Animation::Storyboard::SetTarget(a, target);
		Media::Animation::Storyboard::SetTargetProperty(a, property);
		board->Children->Append(a);
		board->Completed += ref new EventHandler<Object^>([board, after](Object^, Object^)
		{
			board->Stop();
			if (after)
			{
				after();
			}
		});
		set(to);
		Sup::Controls::Motion::Begin(board);
	}
}

ChatInputPanel::ChatInputPanel()
	: _attach(false), _pressX(0), _pressY(0), _pressed(false), _cancelled(false), _recording(false), _locked(false),
	  _lockingPress(false), _hinting(false), _ticks(0), _slideRun(0), _attachLeaving(false)
{
	InitializeComponent();
	RenderTransform = ref new Media::TranslateTransform();  // the attach room's slide moves all of it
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
	const bool was = _reply != nullptr;
	_reply = item;
	if (item != nullptr)
	{
		ReplyAuthor->Text = author;
		ReplyText->Text = item->Preview();
	}
	if ((item != nullptr) == was)
	{
		return;  // another message answered: the line stays (as high as its text now)
	}
	EndSlide();
	// The line's body, the layer's edge and the list go together: with the layer
	// left where it was, the body went and its bare rectangle stood until the end.
	std::vector<UIElement^> parts;
	parts.push_back(ReplyPanel);
	parts.push_back(Layer);
	if (item != nullptr)
	{
		// As high as its text: measured now, before the layout pass.
		ReplyRow->Visibility = Windows::UI::Xaml::Visibility::Visible;
		ReplyRow->Measure(Size(static_cast<float>(ActualWidth), std::numeric_limits<float>::infinity()));
		Slide(ReplyRow->DesiredSize.Height, true, parts, nullptr);
		return;
	}
	WeakReference weak(this);
	Slide(ReplyRow->ActualHeight, false, parts, [weak]()
	{
		if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
		{
			self->ReplyRow->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	});
}

// Probe D4: the height at once (one layout pass), the eye's move after it on
// transforms - what grew (in) starts `by` lower and comes up, the list, which
// jumped up by it, with it; what goes (out) slides down and only then leaves
// the layout (gone). The end values are the local ones: the board holds the
// start from its first frame (spec M §8.3); its end only stops it.
void ChatInputPanel::Slide(double by, bool in, const std::vector<UIElement^> &parts, std::function<void()> gone)
{
	auto board = ref new Storyboard();
	std::vector<UIElement^> all(parts);
	if (MovesWith != nullptr)
	{
		all.push_back(MovesWith);
	}
	for (size_t i = 0; i < all.size(); ++i)
	{
		if (in)
		{
			Motion::AddSlide(board, all[i], ref new String(kMoveY), by, 0, 0, kSlide);
		}
		else
		{
			Motion::AddSlideAway(board, all[i], ref new String(kMoveY), 0, by, 0, kSlide);
		}
	}
	const unsigned run = ++_slideRun;
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, run](Object^, Object^)
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && self->_slideRun == run)
		{
			self->EndSlide();
		}
	});
	_slideBoard = board;
	_slideGone = gone;
	board->Begin();
}

void ChatInputPanel::Shift(double from)
{
	EndSlide();
	Slide(from, true, std::vector<UIElement^>(1, this), nullptr);
}

void ChatInputPanel::EndSlide()
{
	++_slideRun;
	if (_slideBoard != nullptr)
	{
		_slideBoard->Stop();  // back to the local 0
		_slideBoard = nullptr;
	}
	if (_slideGone)
	{
		std::function<void()> gone = _slideGone;
		_slideGone = nullptr;
		gone();
	}
}

void ChatInputPanel::OnReplySized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	ReplyClip->Rect = Rect(0, 0, e->NewSize.Width, e->NewSize.Height);
}

void ChatInputPanel::ShowAttach(double height, bool slide)
{
	const bool on = height > 0;
	const bool leaving = _attachLeaving;  // its room is still up, on its way out: another panel takes it as it is
	EndSlide();
	if (on)
	{
		AttachHost->Height = height;
		AttachHost->Visibility = Windows::UI::Xaml::Visibility::Visible;
	}
	if (on == _attach)
	{
		return;
	}
	_attach = on;
	std::vector<UIElement^> parts(1, this);
	if (!slide || (on && leaving))
	{
		if (!on)
		{
			AttachHost->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	}
	else if (on)
	{
		Slide(height, true, parts, nullptr);
	}
	else
	{
		_attachLeaving = true;
		WeakReference weak(this);
		Slide(AttachHost->Height, false, parts, [weak]()
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->_attachLeaving = false;
				self->AttachHost->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			}
		});
	}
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
	e->Handled = true;
	if (_pressed || (!_locked && _recorder.Active()))
	{
		return;
	}
	MicButton->CapturePointer(e->Pointer);
	_pressed = true;
	_cancelled = false;
	const Point at = e->GetCurrentPoint(this)->Position;
	_pressX = at.X;
	_pressY = at.Y;
	if (_locked)
	{
		return;  // "send": a tap sends, a slide right cancels (OnMicMoved, OnMicLost)
	}
	// 2.16 began 0.25 s after the press: a tap is no message.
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
}

void ChatInputPanel::BeginRecording()
{
	Buzz(30);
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
	if (!_pressed || _cancelled || !_recording || _lockingPress)
	{
		return;
	}
	const Point at = e->GetCurrentPoint(this)->Position;
	const double dx = _pressX - at.X, dy = at.Y - _pressY;  // dx: the way left
	if (!_locked)
	{
		if (dy < -kLock && -dy > dx)
		{
			Lock();
			return;
		}
		// The tile follows the finger up to the lock, the arrow fading.
		const double up = dy < 0 ? (std::min)(-dy, kLock) : 0;
		LockMove->Y = -55 - up;
		Chevron->Opacity = 1.0 - up / kLock;
	}
	if (dx > kSlideCancel)
	{
		_cancelled = true;
		EndRecording(false);
		return;
	}
	// The microphone and its words go along with the finger.
	const double x = dx > 0 ? dx : 0;
	MicShift->X = -x;
	SlideShift->X = -x;
	SlideText->Opacity = 1.0 - x / kSlideCancel;
}

void ChatInputPanel::Lock()
{
	_locked = true;
	_lockingPress = true;
	Buzz(30);
	MicShift->X = 0;
	SlideShift->X = 0;
	SlideText->Opacity = 1;
	MicImage->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	SendIcon->Visibility = Windows::UI::Xaml::Visibility::Visible;
	// Locked, and it shows: the ring at its place, filled with the accent, the lock alone.
	LockMove->Y = -55;
	Chevron->Opacity = 0;
	LockRing->Fill = safe_cast<Windows::UI::Xaml::Media::Brush^>(
		Application::Current->Resources->Lookup(L"PhoneAccentBrush"));
	if (_bob != nullptr)
	{
		_bob->Stop();
	}
}

void ChatInputPanel::OnMicReleased(Object^ sender, PointerRoutedEventArgs^ e)
{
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
	if (_lockingPress)
	{
		_lockingPress = false;  // the lock's own finger: it records on
		return;
	}
	if (_delay != nullptr && _delay->IsEnabled)
	{
		_delay->Stop();
		// Let go before it began: the microphone shakes, a buzz, and the hint.
		auto shake = ref new Media::Animation::DoubleAnimationUsingKeyFrames();
		const double keys[][2] = { { 0, 0 }, { 50, -6 }, { 100, 6 }, { 150, -4 }, { 200, 4 }, { 260, 0 } };
		for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
		{
			auto key = ref new Media::Animation::LinearDoubleKeyFrame();
			key->KeyTime = Media::Animation::KeyTimeHelper::FromTimeSpan(Ms(static_cast<int>(keys[i][0])));
			key->Value = keys[i][1];
			shake->KeyFrames->Append(key);
		}
		auto board = ref new Media::Animation::Storyboard();
		Media::Animation::Storyboard::SetTarget(shake, MicShift);
		Media::Animation::Storyboard::SetTargetProperty(shake, L"X");
		board->Children->Append(shake);
		board->Completed += ref new EventHandler<Object^>([board](Object^, Object^) { board->Stop(); });
		board->Begin();
		Buzz(40);
		ShowHint(true);
		return;
	}
	if (_locked)
	{
		// The "send" let go: a tap sends; slid short of cancelling, back it goes.
		if (!_cancelled && MicShift->X > -12)
		{
			EndRecording(true);
		}
		else if (!_cancelled)
		{
			MicShift->X = 0;
			SlideShift->X = 0;
			SlideText->Opacity = 1;
		}
		return;
	}
	if (!_cancelled && _recording)
	{
		EndRecording(true);
	}
}

void ChatInputPanel::EndRecording(bool send)
{
	if (send)
	{
		Buzz(30);
	}
	ShowRecording(false);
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
	_lockingPress = false;
	if (_delay != nullptr)
	{
		_delay->Stop();
	}
	if (_recorder.Active())
	{
		EndRecording(false);
	}
	ShowRecording(false);
	ShowHint(false);
}

// The box draws back to the left (its width, from the right edge, the
// microphone's) over the hint, 1.5 s, and comes back the same way.
void ChatInputPanel::ShowHint(bool on)
{
	if (on == _hinting)
	{
		if (on)
		{
			_hintTimer->Stop();
			_hintTimer->Start();  // tapped again: 1.5 s more
		}
		return;
	}
	_hinting = on;
	if (_hintTimer == nullptr)
	{
		_hintTimer = ref new DispatcherTimer();
		_hintTimer->Interval = Ms(1500);
		WeakReference weak(this);
		_hintTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->ShowHint(false);
			}
		});
	}
	const double full = Box->ActualWidth;
	WeakReference weak(this);
	if (on)
	{
		HoldHint->Text = Sup::Services::AppHost::Current().Localizer().GetUpper(L"HoldToRecord");
		HoldHint->Measure(Size(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()));
		const double room = (std::min)(static_cast<double>(HoldHint->DesiredSize.Width) + 14.4, full * 0.7);
		HoldHint->MaxWidth = room;
		// The box draws back by its clip's edge, not its Width: a Width
		// animation lays the row out on the UI thread every frame and stuttered
		// whenever that thread was busy (plan 2026-12-08 D5). The box is a
		// plain rectangle, so a clipped one looks as a narrower one; the hint
		// lies under it. Dependent allowed: should 8.1 not take a clip's
		// transform off the UI thread (probe P4), it still runs.
		auto clip = ref new Media::RectangleGeometry();
		clip->Rect = Rect(0, 0, static_cast<float>(full), static_cast<float>(Box->ActualHeight));
		auto cut = ref new Media::TranslateTransform();
		clip->Transform = cut;
		Box->Clip = clip;
		Animate(cut, L"X", 0, -room, kFadeMs, true, [cut](double x) { cut->X = x; });
		Animate(HoldHint, L"Opacity", HoldHint->Opacity, 1, kFadeMs, false, [weak](double o)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->HoldHint->Opacity = o;
			}
		});
		_hintTimer->Start();
		return;
	}
	_hintTimer->Stop();
	Media::RectangleGeometry^ clip = Box->Clip;
	auto cut = clip != nullptr ? dynamic_cast<Media::TranslateTransform^>(clip->Transform) : nullptr;
	if (cut != nullptr)
	{
		Animate(cut, L"X", cut->X, 0, kFadeMs, true, [cut](double x) { cut->X = x; }, [weak]()
		{
			ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
			if (self != nullptr && !self->_hinting)
			{
				self->Box->Clip = nullptr;  // whole again: it grows with its lines
			}
		});
	}
	Animate(HoldHint, L"Opacity", HoldHint->Opacity, 0, kFadeMs, false, [weak](double o)
	{
		if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
		{
			self->HoldHint->Opacity = o;
		}
	});
}

// The box slides away to the left and the recording panel fades in where it
// was; and back.
void ChatInputPanel::ShowRecording(bool on)
{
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
	if (on == _recording)
	{
		return;
	}
	_recording = on;
	if (RecordingChanged)
	{
		RecordingChanged();
	}
	WeakReference weak(this);
	auto setShift = [weak](double x)
	{
		if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
		{
			self->BoxShift->X = x;
		}
	};
	auto setBox = [weak](double o)
	{
		if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
		{
			self->Box->Opacity = o;
		}
	};
	if (on)
	{
		ShowHint(false);
		RecordPanel->Height = Box->ActualHeight;  // the row keeps the box's height
		Box->IsHitTestVisible = false;
		Animate(BoxShift, L"X", BoxShift->X, -(Box->ActualWidth + 19.2), kFadeMs, false, setShift);
		Animate(Box, L"Opacity", Box->Opacity, 0, kFadeMs, false, setBox);
		SlideText->Text = Sup::Services::AppHost::Current().Localizer().GetUpper(L"SlideToCancel");
		SlideText->Opacity = 1;
		SlideShift->X = 0;
		DurationText->Text = L"0:00";
		RedMic->Opacity = 1;
		RecordPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
		Animate(RecordPanel, L"Opacity", RecordPanel->Opacity, 1, kFadeMs, false, [weak](double o)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->RecordPanel->Opacity = o;
			}
		});
		// The lock's ring comes up out of the microphone.
		LockHint->Visibility = Windows::UI::Xaml::Visibility::Visible;
		LockRing->Fill = safe_cast<Windows::UI::Xaml::Media::Brush^>(
			Application::Current->Resources->Lookup(L"WaChromeBrush"));
		LockMove->Y = 0;
		LockHint->Opacity = 0;
		Animate(LockMove, L"Y", 0, -55, kFadeMs, false, [weak](double y)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->LockMove->Y = y;
			}
		});
		Animate(LockHint, L"Opacity", 0, 1, kFadeMs, false, [weak](double o)
		{
			if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
			{
				self->LockHint->Opacity = o;
			}
		});
		Chevron->Opacity = 1;
		if (_bob == nullptr)
		{
			auto up = ref new Media::Animation::DoubleAnimation();
			up->From = 0.0;
			up->To = -6.0;
			up->Duration = Duration(Ms(500));
			up->AutoReverse = true;
			auto ease = ref new Media::Animation::SineEase();
			ease->EasingMode = Media::Animation::EasingMode::EaseInOut;
			up->EasingFunction = ease;
			_bob = ref new Media::Animation::Storyboard();
			_bob->RepeatBehavior = Media::Animation::RepeatBehaviorHelper::Forever;
			Media::Animation::Storyboard::SetTarget(up, ChevronMove);
			Media::Animation::Storyboard::SetTargetProperty(up, L"Y");
			_bob->Children->Append(up);
		}
		_bob->Begin();
		_ticks = 0;
		_timer->Start();
		return;
	}
	_timer->Stop();
	_locked = false;
	_lockingPress = false;
	MicShift->X = 0;
	MicImage->Visibility = Windows::UI::Xaml::Visibility::Visible;
	SendIcon->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	LockHint->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	if (_bob != nullptr)
	{
		_bob->Stop();
	}
	Box->IsHitTestVisible = true;
	Animate(BoxShift, L"X", BoxShift->X, 0, kFadeMs, false, setShift);
	Animate(Box, L"Opacity", Box->Opacity, 1, kFadeMs, false, setBox);
	Animate(RecordPanel, L"Opacity", RecordPanel->Opacity, 0, kFadeMs, false, [weak](double o)
	{
		if (ChatInputPanel^ self = weak.Resolve<ChatInputPanel>())
		{
			self->RecordPanel->Opacity = o;
		}
	}, [weak]()
	{
		ChatInputPanel^ self = weak.Resolve<ChatInputPanel>();
		if (self != nullptr && !self->_recording)
		{
			self->RecordPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	});
}

// Twice a second: the duration, the red microphone blinking.
void ChatInputPanel::OnTick()
{
	++_ticks;
	const std::string d = sup::data::formatDuration(_recorder.Seconds());
	DurationText->Text = ref new String(std::wstring(d.begin(), d.end()).c_str());
	RedMic->Opacity = _ticks % 2 ? 0.3 : 1.0;
}
