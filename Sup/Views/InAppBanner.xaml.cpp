//
// InAppBanner.xaml.cpp
//

#include "pch.h"
#include <algorithm>
#include <cmath>
#include "Views\InAppBanner.xaml.h"
#include "Controls\Motion.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Pages\CallScreenPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Pages\SetupPage.xaml.h"
#include "Services\AppHost.h"
#include "Services\UiScheduler.h"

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
	const double kDismissZone = 0.33;         // DimissZoneStart (the fade; the decision is BannerFlow's)

	// The storyboards in InAppBanner.xaml, by index (sup::data::BannerBoard).
	const wchar_t *const kBoards[] = { L"AppearAnimation", L"TimeoutDismissAnimation", L"UserDismissAnimation",
		L"UserRestoreAnimation" };

	// UI thread only.
	InAppBanner ^g_shown;
	InAppBanner ^g_call;  // the staying one of a running call (UpdateCall)
	bool g_active = true;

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

	// BannerFlow's ports: the banner's, through a weak reference (the banner owns the machine).
	struct BannerPortsImpl : sup::data::BannerPorts
	{
		WeakReference banner;
		explicit BannerPortsImpl(InAppBanner^ b) : banner(b) {}
		InAppBanner^ B() { return banner.Resolve<InAppBanner>(); }
		virtual void play(sup::data::BannerBoard board) override { if (InAppBanner^ b = B()) b->Play(board); }
		virtual void grab() override { if (InAppBanner^ b = B()) b->Grab(); }
		virtual double share() override { InAppBanner^ b = B(); return b != nullptr ? b->Share() : 0; }
		virtual void restored() override { if (InAppBanner^ b = B()) b->Restored(); }
		virtual void close() override { if (InAppBanner^ b = B()) b->Shut(); }
		virtual void openChat() override { if (InAppBanner^ b = B()) b->OpenChat(); }
		virtual void openCall() override { AppHost::Current().Calls().ShowScreen(); }
	};
}

InAppBanner::InAppBanner()
	: _playing(-1), _axis(0)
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
				return;  // stopped for another: not its end
			}
			self->_playing = -1;
			if (self->_flow)
			{
				self->_flow->done(static_cast<sup::data::BannerBoard>(i));
			}
		});
	}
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
		&& !Sup::Pages::CallScreenPage::Shown();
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
	banner->Open(nullptr, AppHost::Current().Localizer().Get(L"SupReturnToCall"), true);  // a message's banner goes: the same place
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
	banner->Open(chat->Jid, LineOf(chat), false);
}

void InAppBanner::Dismiss()
{
	if (g_shown != nullptr)
	{
		g_shown->Close();
	}
}

void InAppBanner::Open(String^ jid, String^ line, bool staying)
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
	Play(sup::data::BannerBoard::Appear);
	_ports = std::make_shared<BannerPortsImpl>(this);
	_flow = std::make_shared<sup::data::BannerFlow>(*_ports, staying);
	_flow->setScheduler(UiScheduler());
	_flow->setTrace([](const std::string &line) { OutputDebugStringA(("hsm banner: " + line + "\n").c_str()); });
	_flow->start();
}

void InAppBanner::Close()
{
	if (_flow)
	{
		_flow->close();
	}
	else
	{
		Shut();
	}
}

void InAppBanner::Shut()
{
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();
		_playing = -1;
	}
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

void InAppBanner::Play(sup::data::BannerBoard board)
{
	const int which = static_cast<int>(board);
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();  // StopAllAnimations
	}
	Storyboard^ sb = _boards[which];
	if (board == sup::data::BannerBoard::UserDismiss || board == sup::data::BannerBoard::UserRestore)
	{
		// Along the drag's way: sideways, or up.
		auto shift = safe_cast<DoubleAnimation^>(sb->Children->GetAt(0));
		const bool up = _axis == 2;
		Storyboard::SetTargetProperty(shift, up ? L"Y" : L"X");
		const double at = up ? Shift->Y : Shift->X;
		shift->From = at;
		if (board == sup::data::BannerBoard::UserDismiss)
		{
			// Away by its own size from where the finger left it.
			shift->To = up ? at - LayoutRoot->ActualHeight : at + (at < 0 ? -1 : 1) * LayoutRoot->ActualWidth;
		}
		safe_cast<DoubleAnimation^>(sb->Children->GetAt(1))->From = LayoutRoot->Opacity;
	}
	_playing = which;
	Sup::Controls::Motion::Begin(sb);
}


// Back in place after a drag let go short (UserRestore's end).
void InAppBanner::Restored()
{
	Shift->X = 0;
	Shift->Y = 0;
	LayoutRoot->Opacity = 1;
	_axis = 0;
}

double InAppBanner::Share()
{
	if (_axis == 2)
	{
		return LayoutRoot->ActualHeight > 0 ? -Shift->Y / LayoutRoot->ActualHeight : 0;
	}
	return LayoutRoot->ActualWidth > 0 ? std::fabs(Shift->X) / LayoutRoot->ActualWidth : 0;
}

void InAppBanner::OnDragStarted(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->drag();  // InAppToast.OnContentDraggingStarted
}

// A drag begins: the board under way stops where it is, the first move picks the way.
void InAppBanner::Grab()
{
	_axis = 0;
	if (_playing >= 0)
	{
		_boards[_playing]->Stop();
		_playing = -1;
		LayoutRoot->Opacity = 1;
	}
}

void InAppBanner::OnDragDelta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	const double dx = e->Delta.Translation.X, dy = e->Delta.Translation.Y;
	if (_axis == 0 && (dx != 0 || dy != 0))
	{
		_axis = dy < 0 && -dy > std::fabs(dx) ? 2 : 1;  // up, or sideways
	}
	if (_axis == 2)
	{
		Shift->Y = (std::min)(0.0, Shift->Y + dy);
	}
	else
	{
		Shift->X += dx;
	}
	const double share = Share();
	LayoutRoot->Opacity = share < kDismissZone ? 1.0 : 1.0 - share;
	_flow->move();
}

void InAppBanner::OnDragCompleted(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	// Along the way it goes (DIP per ms -> per s): sideways towards where it is, or up.
	const double v = _axis == 2 ? -e->Velocities.Linear.Y : (Shift->X < 0 ? -1 : 1) * e->Velocities.Linear.X;
	_flow->release(v * 1000);
}

void InAppBanner::OnTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) sender;
	e->Handled = true;
	_flow->tap();
}

// Tapped, and gone: its chat, unless that is on screen already.
void InAppBanner::OpenChat()
{
	if (_jid != nullptr && ChatOnScreen() != Utf8(_jid))
	{
		Sup::App::ShowChat(_jid);
	}
}
