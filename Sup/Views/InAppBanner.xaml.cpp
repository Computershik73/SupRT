//
// InAppBanner.xaml.cpp
//

#include "pch.h"
#include "Views\InAppBanner.xaml.h"
#include "Controls\Motion.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Pages\CallScreenPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Pages\SetupPage.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Controls::Primitives;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	const int64_t kTimeoutTicks = 50000000;   // 5 s
	const int64_t kDragLostTicks = 25000000;  // 2.5 s
	const double kDismissZone = 0.33;         // DimissZoneStart
	const double kFlickSpeed = 300;           // SwipingSpeedThreshold, DIP/s

	// The storyboards in InAppBanner.xaml, by index (InAppBanner::Board).
	const wchar_t *const kBoards[] = { L"AppearAnimation", L"TimeoutDismissAnimation", L"UserDismissAnimation",
		L"UserRestoreAnimation" };

	// UI thread only.
	InAppBanner ^g_shown;
	InAppBanner ^g_call;  // the staying one of a running call (UpdateCall)
	bool g_active = true;

	TimeSpan Ticks(int64_t ticks)
	{
		TimeSpan t;
		t.Duration = ticks;
		return t;
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	// NotificationString.GetForMessage over the chat list's row: the first line.
	String^ LineOf(ChatItem^ chat)
	{
		std::wstring text(chat->Preview->Data(), chat->Preview->Length());
		const size_t newline = text.find(L'\n');
		if (newline != std::wstring::npos)
		{
			text.erase(newline);
		}
		switch (static_cast<sup::data::PreviewIcon>(chat->PreviewIcon))
		{
		case sup::data::PreviewIcon::Picture: text = L"\U0001F4F7 " + text; break;
		case sup::data::PreviewIcon::Video: text = L"\U0001F3A5 " + text; break;
		case sup::data::PreviewIcon::Document: text = L"\U0001F4C4 " + text; break;
		case sup::data::PreviewIcon::Location: text = L"\U0001F4CD " + text; break;
		default: break;
		}
		std::wstring who(chat->Title->Data(), chat->Title->Length());
		const sup::data::ChatRow &row = chat->Row();
		if (row.kind == sup::data::ChatKind::Group && !row.lastSender.empty())
		{
			who = sup::data::utf16(row.lastSender) + L" @ " + who;
		}
		const std::wstring line = who + L": " + text;
		return ref new String(line.c_str(), static_cast<unsigned>(line.size()));
	}

	// The chat on screen, "" if none.
	std::string ChatOnScreen()
	{
		auto frame = dynamic_cast<Frame^>(Window::Current->Content);
		if (frame == nullptr || dynamic_cast<Sup::Pages::ChatPage^>(frame->Content) == nullptr)
		{
			return std::string();
		}
		return AppHost::Current().Messages().Jid();
	}
}

InAppBanner::InAppBanner()
	: _playing(-1), _tapped(false)
{
	InitializeComponent();
	WeakReference weak(this);
	for (int i = 0; i < kBoardCount; ++i)
	{
		_boards[i] = safe_cast<Storyboard^>(Resources->Lookup(ref new String(kBoards[i])));
		_boards[i]->Completed += ref new EventHandler<Object^>([weak, i](Object^, Object^)
		{
			InAppBanner^ self = weak.Resolve<InAppBanner>();
			if (self == nullptr || self->_playing != i)
			{
				return;
			}
			self->_playing = -1;
			std::function<void()> done;
			done.swap(self->_done);
			if (done)
			{
				done();
			}
		});
	}
	_timeout = ref new DispatcherTimer();
	_timeout->Interval = Ticks(kTimeoutTicks);
	_timeout->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (InAppBanner^ self = weak.Resolve<InAppBanner>())
		{
			self->TimedOut();
		}
	});
	_dragLost = ref new DispatcherTimer();
	_dragLost->Interval = Ticks(kDragLostTicks);
	_dragLost->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (InAppBanner^ self = weak.Resolve<InAppBanner>())
		{
			self->DragEnded(0);
		}
	});
	LayoutRoot->ManipulationStarted += ref new ManipulationStartedEventHandler(this, &InAppBanner::OnDragStarted);
	LayoutRoot->ManipulationDelta += ref new ManipulationDeltaEventHandler(this, &InAppBanner::OnDragDelta);
	LayoutRoot->ManipulationCompleted += ref new ManipulationCompletedEventHandler(this, &InAppBanner::OnDragCompleted);
	LayoutRoot->Tapped += ref new TappedEventHandler(this, &InAppBanner::OnTapped);
}

void InAppBanner::Watch(Frame^ frame)
{
	AppHost::Current().Chats().Incoming = [](ChatItem^ chat)
	{
		OnIncoming(chat);
	};
	Window::Current->Activated += ref new WindowActivatedEventHandler([](Object^, WindowActivatedEventArgs^ e)
	{
		g_active = e->WindowActivationState != CoreWindowActivationState::Deactivated;
	});
	AppHost::Current().Calls().Subscribe([]() { UpdateCall(false); });
	frame->Navigated += ref new Windows::UI::Xaml::Navigation::NavigatedEventHandler(
		[](Object^, Windows::UI::Xaml::Navigation::NavigationEventArgs^) { UpdateCall(true); });
}

void InAppBanner::UpdateCall(bool navigated)
{
	auto frame = dynamic_cast<Frame^>(Window::Current->Content);
	const bool wanted = frame != nullptr && AppHost::Current().Calls().Live()
		&& dynamic_cast<Sup::Pages::CallScreenPage^>(frame->Content) == nullptr;
	if (wanted == (g_call != nullptr))
	{
		return;
	}
	if (!wanted)
	{
		InAppBanner^ banner = g_call;
		g_call = nullptr;
		banner->Close();
		return;
	}
	if (!navigated)
	{
		return;  // a call beginning: its screen is on its way, no banner flashes before it
	}
	auto banner = ref new InAppBanner();
	banner->Open(nullptr, AppHost::Current().Localizer().Get(L"SupReturnToCall"));  // a message's banner goes: the same place
	banner->_timeout->Stop();
	banner->LayoutRoot->ManipulationMode = ManipulationModes::None;
	g_shown = nullptr;  // not a message's: the next message's banner does not close it
	g_call = banner;
}

void InAppBanner::OnIncoming(ChatItem^ chat)
{
	auto frame = dynamic_cast<Frame^>(Window::Current->Content);
	if (!g_active || frame == nullptr || dynamic_cast<Sup::Pages::MainPage^>(frame->Content) != nullptr
		|| dynamic_cast<Sup::Pages::SetupPage^>(frame->Content) != nullptr || ChatOnScreen() == Utf8(chat->Jid))
	{
		return;
	}
	auto banner = ref new InAppBanner();
	banner->Open(chat->Jid, LineOf(chat));
}

void InAppBanner::Dismiss()
{
	if (g_shown != nullptr)
	{
		g_shown->Close();
	}
}

void InAppBanner::Open(String^ jid, String^ line)
{
	Dismiss();  // InAppFloatingBanner.OnOpened: the new one replaces it
	_jid = jid;
	Line->Text = line;
	Width = Window::Current->Bounds.Width;
	_popup = ref new Popup();
	_popup->Child = this;
	_popup->IsOpen = true;
	// Under the status bar: at the visible bounds' top, less wherever the
	// popup itself starts. Measured on a phone: the popup, the frame and the
	// page all start at the window's corner and only a page's content is
	// moved under the bar - so the page's own top says nothing.
	double top = Windows::UI::ViewManagement::ApplicationView::GetForCurrentView()->VisibleBounds.Top
		- Window::Current->Bounds.Top;
	try
	{
		UpdateLayout();
		top -= TransformToVisual(nullptr)->TransformPoint(Windows::Foundation::Point(0, 0)).Y;
	}
	catch (Exception^)
	{
	}
	_popup->VerticalOffset = top;
	g_shown = this;
	Play(Appear, nullptr);
	_timeout->Start();
}

void InAppBanner::Close()
{
	_timeout->Stop();
	_dragLost->Stop();
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();
		_playing = -1;
	}
	_done = nullptr;
	if (_popup != nullptr)
	{
		_popup->IsOpen = false;
		_popup->Child = nullptr;
		_popup = nullptr;
	}
	if (g_shown == this)
	{
		g_shown = nullptr;
	}
}

void InAppBanner::Play(Board which, std::function<void()> done)
{
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();  // StopAllAnimations
	}
	Storyboard^ board = _boards[which];
	if (which == UserDismiss)
	{
		// Away by its own width from where the finger left it.
		auto shift = safe_cast<DoubleAnimation^>(board->Children->GetAt(0));
		shift->From = Shift->X;
		shift->To = Shift->X + LayoutRoot->ActualWidth;
		safe_cast<DoubleAnimation^>(board->Children->GetAt(1))->From = LayoutRoot->Opacity;
	}
	else if (which == UserRestore)
	{
		safe_cast<DoubleAnimation^>(board->Children->GetAt(0))->From = Shift->X;
		safe_cast<DoubleAnimation^>(board->Children->GetAt(1))->From = LayoutRoot->Opacity;
	}
	_playing = which;
	_done = done;
	Sup::Controls::Motion::Begin(board);
}

void InAppBanner::TimedOut()
{
	_timeout->Stop();
	WeakReference weak(this);
	Play(TimeoutDismiss, [weak]()
	{
		if (InAppBanner^ self = weak.Resolve<InAppBanner>())
		{
			self->Close();
		}
	});
}

void InAppBanner::DragEnded(double velocity)
{
	// InAppNotificationPanel.HandleDragCompleted; the timeout starts again.
	_dragLost->Stop();
	_timeout->Start();
	const double share = LayoutRoot->ActualWidth > 0 ? Shift->X / LayoutRoot->ActualWidth : 0;
	WeakReference weak(this);
	if (velocity > kFlickSpeed || (velocity > -kFlickSpeed && share > kDismissZone))
	{
		_timeout->Stop();
		Play(UserDismiss, [weak]()
		{
			if (InAppBanner^ self = weak.Resolve<InAppBanner>())
			{
				self->Close();
			}
		});
	}
	else
	{
		Play(UserRestore, [weak]()
		{
			if (InAppBanner^ self = weak.Resolve<InAppBanner>())
			{
				self->Shift->X = 0;
				self->LayoutRoot->Opacity = 1;
			}
		});
	}
}

void InAppBanner::OnDragStarted(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_timeout->Stop();  // InAppToast.OnContentDraggingStarted
	_dragLost->Start();
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();
		_playing = -1;
		_done = nullptr;
		LayoutRoot->Opacity = 1;
	}
}

void InAppBanner::OnDragDelta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	double x = Shift->X + e->Delta.Translation.X;
	if (x < 0)
	{
		x = 0;
	}
	Shift->X = x;
	const double share = ActualWidth > 0 ? x / ActualWidth : 0;
	LayoutRoot->Opacity = share < kDismissZone ? 1.0 : 1.0 - share;
	_dragLost->Stop();
	_dragLost->Start();
}

void InAppBanner::OnDragCompleted(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	DragEnded(e->Velocities.Linear.X * 1000);  // DIP per ms -> per s
}

void InAppBanner::OnTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) sender;
	e->Handled = true;
	if (_tapped)
	{
		return;
	}
	if (g_call == this)
	{
		AppHost::Current().Calls().ShowScreen();  // the navigation takes this banner away (UpdateCall)
		return;
	}
	_tapped = true;
	_timeout->Stop();
	String^ jid = _jid;
	WeakReference weak(this);
	Play(TimeoutDismiss, [weak, jid]()
	{
		if (InAppBanner^ self = weak.Resolve<InAppBanner>())
		{
			self->Close();
		}
		if (ChatOnScreen() != Utf8(jid))
		{
			Sup::App::ShowChat(jid);
		}
	});
}
