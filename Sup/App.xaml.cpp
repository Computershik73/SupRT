//
// App.xaml.cpp
// Implementation of the App class: the template's launch and suspension, plus
// AppHost (the core and the control client) started once per process.
//

#include "pch.h"
#include "Controls\BarRoom.h"
#include "Controls\Loc.h"
#include "Controls\Motion.h"
#include "Controls\Overlay.h"
#include "Pages\CallScreenPage.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Pages\MediaListPage.xaml.h"
#include "Pages\NewGroupPage.xaml.h"
#include "Pages\SetupPage.xaml.h"
#include "Services\AppHost.h"
#include "Services\PickerContinuation.h"
#include "Views\InAppBanner.xaml.h"

using namespace Sup;
using namespace Sup::Common;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// The launch's splash screen (App::WhenSplashGone). UI thread only.
	bool g_splashGone = false;
	std::vector<std::function<void()>> *g_splashWaiters = nullptr;

	int g_quiet = 0;        // Quietly's last run: an older one's timer puts nothing back

	// navigate() with no transition of the frame's (its NavigationThemeTransition,
	// which also runs the pages' own): for a step the pages animate themselves.
	// The transitions come back half a second after the new page is loaded:
	// they are read when the new content is laid out, after Navigate returns -
	// and on Windows 10 Mobile later than Loaded: put back right there, the
	// turnstile turned the page in after all. back: what to
	// put back - the App's, not the frame's of the moment, which is null while
	// an earlier quiet navigation still waits for its page. 8.1 has no
	// SuppressNavigationTransitionInfo, and an info of one's own cannot hand
	// the frame empty storyboards (no CreateStoryboards in its overrides).
	//
	// The two pages' own Transitions are taken off for the step as well, and
	// put back with the frame's: a page's NavigationThemeTransition is its own
	// (ChatPage's and ChatInfoPage's continuum), and a quiet step from such a
	// page to the viewer died with E_FAIL (the phone, 2026-11-17 - the first
	// quiet step from a page with transitions of its own; ChatInfoPage took its
	// own off by hand before). Each page's are kept once, until the last step's
	// timer: a step back within the half second must not keep its null.
	std::vector<std::pair<WeakReference, TransitionCollection^>> *g_suspended = nullptr;

	void Suspend(UIElement^ page)
	{
		if (page == nullptr)
		{
			return;
		}
		if (g_suspended == nullptr)
		{
			g_suspended = new std::vector<std::pair<WeakReference, TransitionCollection^>>();  // never freed: lives as the app
		}
		for (auto &kept : *g_suspended)
		{
			if (Object::ReferenceEquals(kept.first.Resolve<UIElement>(), page))
			{
				return;  // already off: its own are kept
			}
		}
		g_suspended->push_back(std::make_pair(WeakReference(page), page->Transitions));
		page->Transitions = nullptr;
	}

	void Resume()
	{
		if (g_suspended == nullptr)
		{
			return;
		}
		for (auto &kept : *g_suspended)
		{
			if (UIElement^ page = kept.first.Resolve<UIElement>())
			{
				page->Transitions = kept.second;
			}
		}
		g_suspended->clear();
	}

	void Quietly(Frame^ frame, TransitionCollection^ back, const std::function<void()> &navigate)
	{
		Object^ before = frame->Content;
		const int run = ++g_quiet;
		frame->ContentTransitions = nullptr;
		Suspend(dynamic_cast<UIElement^>(before));
		navigate();
		auto page = dynamic_cast<FrameworkElement^>(frame->Content);
		if (page == nullptr || Object::ReferenceEquals(page, before))
		{
			frame->ContentTransitions = back;  // nowhere new: no Loaded to wait for
			Resume();
			return;
		}
		Suspend(page);  // read when it is laid out, after Navigate returns: in time
		auto token = std::make_shared<EventRegistrationToken>();
		*token = page->Loaded += ref new RoutedEventHandler([frame, back, token, run](Object^ sender, RoutedEventArgs^)
		{
			safe_cast<FrameworkElement^>(sender)->Loaded -= *token;
			auto timer = ref new DispatcherTimer();
			timer->Interval = Sup::Controls::Motion::Seconds(0.5);
			timer->Tick += ref new EventHandler<Object^>([frame, back, run](Object^ ticked, Object^)
			{
				safe_cast<DispatcherTimer^>(ticked)->Stop();
				if (run == g_quiet)  // not while a later quiet step is still coming in
				{
					frame->ContentTransitions = back;
					Resume();
				}
			});
			timer->Start();
		});
	}

	void SplashGone()
	{
		if (g_splashGone)
		{
			return;
		}
		g_splashGone = true;
		if (g_splashWaiters != nullptr)
		{
			std::vector<std::function<void()>> waiters;
			waiters.swap(*g_splashWaiters);
			for (auto &fn : waiters)
			{
				fn();
			}
		}
	}
}

namespace
{
	Sup::Services::UiTheme g_launchTheme = Sup::Services::UiTheme::Dark;
}

Sup::Services::UiTheme App::LaunchTheme()
{
	return g_launchTheme;
}

App::App()
{
	// What was not handled, into the debugger's output before the generated
	// handler breaks (or the phone closes the app): a crash report without
	// this had the breakpoint and nothing of the error.
	UnhandledException += ref new UnhandledExceptionEventHandler([](Object^, UnhandledExceptionEventArgs^ e)
	{
		wchar_t code[16];
		swprintf_s(code, L"%08X", static_cast<unsigned>(e->Exception.Value));
		OutputDebugStringW((std::wstring(L"Sup unhandled: 0x") + code + L" " + e->Message->Data() + L"\n").c_str());
	});

	// The theme before any XAML: Application::RequestedTheme throws once the
	// constructor is over, and a live switch would mean building every page
	// anew - so a new choice shows from the next launch (Settings). AppHost
	// does not exist yet: a Settings of our own, over the same values.
	{
		Services::Settings settings;
		g_launchTheme = settings.Theme();
	}
	if (g_launchTheme == Services::UiTheme::Light)
	{
		RequestedTheme = ApplicationTheme::Light;
	}
	else if (g_launchTheme != Services::UiTheme::System)
	{
		RequestedTheme = ApplicationTheme::Dark;
	}
	// Our dependency properties, before any XAML can use them.
	Controls::Loc::Register();
	Controls::FlowButton::Register();
	Controls::ChatItemControl::Register();
	Controls::UserItemControl::Register();
	Controls::MediaCell::Register();
	Controls::MessageBubble::Register();
	InitializeComponent();
	if (g_launchTheme == Services::UiTheme::Black)
	{
		// Sup's chrome black as the page (the phone's own bars and menus keep
		// theirs). One brush object for the whole app: XAML and code see it.
		safe_cast<Windows::UI::Xaml::Media::SolidColorBrush^>(Resources->Lookup(L"WaChromeBrush"))->Color =
			Windows::UI::Colors::Black;
	}
	Suspending += ref new SuspendingEventHandler(this, &App::OnSuspending);
	Resuming += ref new EventHandler<Object^>(this, &App::OnResuming);
}

void App::OnLaunched(LaunchActivatedEventArgs^ e)
{
#if _DEBUG
	if (IsDebuggerPresent())
	{
		DebugSettings->EnableFrameRateCounter = true;
	}
#endif
	Open(e, e->Arguments, L"");
}

void App::OnActivated(IActivatedEventArgs^ e)
{
	Application::OnActivated(e);
	if (e->Kind != ActivationKind::PickFileContinuation)
	{
		return;
	}
	auto picked = safe_cast<FileOpenPickerContinuationEventArgs^>(e);
	// The services first (a cold start brings them up here): the send queues
	// in the control client until the core is open.
	// A photo for our status (the statuses tab, Views/StatusGrid) is no chat to come back to.
	String^ chat = Services::PickerContinuation::JidOf(picked);
	Open(e, L"", chat == L"status@broadcast" ? L"" : chat);
	Services::PickerContinuation::Continue(picked);
}

void App::Open(IActivatedEventArgs^ e, String^ arguments, String^ chat)
{
	// Dismissed comes on another thread: to the UI thread with it.
	if (!g_splashGone && e->SplashScreen != nullptr)
	{
		auto dispatcher = Window::Current->Dispatcher;
		e->SplashScreen->Dismissed += ref new TypedEventHandler<SplashScreen^, Object^>([dispatcher](SplashScreen^, Object^)
		{
			dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal,
				ref new Windows::UI::Core::DispatchedHandler([]() { SplashGone(); }));
		});
	}
	else
	{
		SplashGone();
	}

	// A toast's tap: launch is its chat's JID (SupDaemon/toastinfo). Running,
	// the chat comes over the main page now; a cold start opens it as a
	// picker's return does, below.
	auto rootFrame = dynamic_cast<Frame^>(Window::Current->Content);
	if (rootFrame != nullptr)
	{
		if (!arguments->IsEmpty() && Services::AppHost::Current().Settings().SetupDone())
		{
			ShowChat(arguments);
		}
		Window::Current->Activate();
		return;
	}
	if (chat->IsEmpty())
	{
		chat = arguments;
	}

	// The window's dispatcher exists from here on: the services start now, and
	// the core opens off the UI thread (AppHost::Start). The UI never waits for it.
	Services::AppHost::Start(Window::Current->Dispatcher);
	// An incoming call (or one just placed) brings the call screen up over
	// whatever page is open, once (voip plan V2).
	Services::AppHost::Current().Calls().SetShowScreen([]()
	{
		auto frame = dynamic_cast<Frame^>(Window::Current->Content);
		if (frame != nullptr && dynamic_cast<Pages::CallScreenPage^>(frame->Content) == nullptr)
		{
			// Over the page on screen, which dims and recedes (CallScreenPage).
			App::Seamless([frame]() { frame->Navigate(Pages::CallScreenPage::typeid); });
		}
	});

	rootFrame = ref new Frame();
	// generic.xaml's template with the layers over the pages (Controls/Overlay).
	rootFrame->Style = safe_cast<Windows::UI::Xaml::Style^>(Resources->Lookup(L"SupFrameStyle"));
	// 8.1's Segoe WP from the package for all text that names no font (App.xaml).
	rootFrame->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily("ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP");
	// Pages keep their place as app bars and the status bar come and go. The
	// wizard and the media viewer hide the status bar; the main page's Pivot,
	// and the media list's and the new group's, keeps its room itself.
	Controls::BarRoom::Watch(rootFrame, [](Page^ page)
	{
		return dynamic_cast<Pages::SetupPage^>(page) != nullptr || dynamic_cast<Pages::MainPage^>(page) != nullptr
			|| dynamic_cast<Pages::MediaListPage^>(page) != nullptr
			|| dynamic_cast<Pages::NewGroupPage^>(page) != nullptr
			|| dynamic_cast<Pages::ChatMediaPage^>(page) != nullptr
			|| dynamic_cast<Pages::CallScreenPage^>(page) != nullptr;  // the noise under the status bar (M5)
	});
	SuspensionManager::RegisterFrame(rootFrame, "AppFrame");
	Views::InAppBanner::Watch(rootFrame);
	Controls::Overlay::Watch(rootFrame);
	rootFrame->CacheSize = 1;

	auto prerequisite = task<void>([](){});
	if (e->PreviousExecutionState == ApplicationExecutionState::Terminated)
	{
		prerequisite = SuspensionManager::RestoreAsync();
	}

	prerequisite.then([=](task<void> restored)
	{
		try
		{
			restored.get();
		}
		catch (Exception^)
		{
			// No usable saved state: start from the first page.
		}

		if (rootFrame->Content == nullptr)
		{
			// No turnstile for the first page; restored after the first navigation.
			if (rootFrame->ContentTransitions != nullptr)
			{
				_transitions = ref new TransitionCollection();
				for (auto transition : rootFrame->ContentTransitions)
				{
					_transitions->Append(transition);
				}
			}
			rootFrame->ContentTransitions = nullptr;
			_firstNavigatedToken = rootFrame->Navigated += ref new NavigatedEventHandler(this, &App::RootFrame_FirstNavigated);

			// Signed in through the wizard before: the main page; else the wizard.
			const bool setupDone = Services::AppHost::Current().Settings().SetupDone();
			TypeName first = setupDone ? Pages::MainPage::typeid : Pages::SetupPage::typeid;
			if (!rootFrame->Navigate(first, arguments))
			{
				throw ref new FailureException("Failed to create initial page");
			}
		}
		// Back from a picker after the system closed the app: its chat over the
		// main page, unless the restored stack already ends in a chat.
		if (!chat->IsEmpty() && Services::AppHost::Current().Settings().SetupDone()
			&& dynamic_cast<Pages::ChatPage^>(rootFrame->Content) == nullptr)
		{
			rootFrame->Navigate(Pages::ChatPage::typeid, chat);
		}

		Window::Current->Content = rootFrame;
		Window::Current->Activate();
	}, task_continuation_context::use_current());
}

void App::RootFrame_FirstNavigated(Object^ sender, NavigationEventArgs^ e)
{
	(void) e;
	auto rootFrame = safe_cast<Frame^>(sender);

	TransitionCollection^ newTransitions;
	if (_transitions == nullptr)
	{
		newTransitions = ref new TransitionCollection();
		newTransitions->Append(ref new NavigationThemeTransition());
	}
	else
	{
		newTransitions = _transitions;
	}

	_transitions = newTransitions;  // kept: Quietly puts them back
	rootFrame->ContentTransitions = newTransitions;
	rootFrame->Navigated -= _firstNavigatedToken;
}

void App::OnSuspending(Object^ sender, SuspendingEventArgs^ e)
{
	(void) sender;

	Views::InAppBanner::Dismiss();
	Services::AppHost::Current().Suspend();

	auto deferral = e->SuspendingOperation->GetDeferral();
	SuspensionManager::SaveAsync().then([=](task<void> saved)
	{
		try
		{
			saved.get();
		}
		catch (Exception^)
		{
		}
		deferral->Complete();
	});
}

void App::OnResuming(Object^ sender, Object^ e)
{
	(void) sender;
	(void) e;
	Services::AppHost::Current().Resume();
}

void App::WhenSplashGone(std::function<void()> fn)
{
	if (g_splashGone)
	{
		fn();
		return;
	}
	if (g_splashWaiters == nullptr)
	{
		g_splashWaiters = new std::vector<std::function<void()>>();  // process lifetime
	}
	g_splashWaiters->push_back(fn);
}

void App::ShowSetup()
{
	auto rootFrame = dynamic_cast<Frame^>(Window::Current->Content);
	if (rootFrame == nullptr)
	{
		return;
	}
	rootFrame->Navigate(Pages::SetupPage::typeid);
	rootFrame->BackStack->Clear();
}

void App::ShowChat(String^ jid)
{
	auto rootFrame = dynamic_cast<Frame^>(Window::Current->Content);
	if (rootFrame == nullptr || !rootFrame->Navigate(Pages::ChatPage::typeid, jid))
	{
		return;
	}
	// Everything after the main page goes (the picker, the chat it came from).
	auto stack = rootFrame->BackStack;
	unsigned keep = 0;
	while (keep < stack->Size && stack->GetAt(keep)->SourcePageType.Name != Pages::MainPage::typeid->FullName)
	{
		++keep;
	}
	keep = keep < stack->Size ? keep + 1 : 0;
	while (stack->Size > keep)
	{
		stack->RemoveAt(stack->Size - 1);
	}
}

void App::ShowMain(bool fromSetup)
{
	auto rootFrame = dynamic_cast<Frame^>(Window::Current->Content);
	if (rootFrame == nullptr)
	{
		return;
	}
	// From the wizard: no turnstile - the title stays where the wizard left it
	// and the main page's own takes its place (SetupPage::Finish).
	auto navigate = [rootFrame, fromSetup]()
	{
		rootFrame->Navigate(Pages::MainPage::typeid, ref new String(fromSetup ? L"setup" : L""));
		rootFrame->BackStack->Clear();
	};
	if (fromSetup)
	{
		Quietly(rootFrame, safe_cast<App^>(Application::Current)->_transitions, navigate);
	}
	else
	{
		navigate();
	}
}

namespace
{
	Windows::UI::Xaml::Media::ImageSource^ g_backdrop;  // Seamless' picture until taken; UI thread
	double g_backdropTop = 0;  // where that page stood, from the window's top
	bool g_shooting = false;  // Seamless is taking its picture: a second step waits its turn (none)
}

void App::Seamless(std::function<void()> navigate)
{
	auto frame = dynamic_cast<Frame^>(Window::Current->Content);
	if (frame == nullptr)
	{
		return;
	}
	TransitionCollection^ back = safe_cast<App^>(Application::Current)->_transitions;
	auto old = dynamic_cast<UIElement^>(frame->Content);
	if (g_shooting)
	{
		return;  // the first step's navigation is coming
	}
	g_backdrop = nullptr;
	if (old == nullptr)
	{
		Quietly(frame, back, navigate);
		return;
	}
	auto shot = ref new Windows::UI::Xaml::Media::Imaging::RenderTargetBitmap();
	g_backdropTop = old->TransformToVisual(nullptr)->TransformPoint(Windows::Foundation::Point(0, 0)).Y;
	g_shooting = true;
	create_task(shot->RenderAsync(old)).then([frame, back, navigate, shot](task<void> t)
	{
		g_shooting = false;
		try
		{
			t.get();
			g_backdrop = shot;
		}
		catch (Exception^)
		{
			g_backdrop = nullptr;  // no picture: the new page shows its own background
		}
		Quietly(frame, back, navigate);
	}, task_continuation_context::use_current());
}

double App::BackdropTop()
{
	return g_backdropTop;
}

Windows::UI::Xaml::Media::ImageSource^ App::TakeBackdrop()
{
	Windows::UI::Xaml::Media::ImageSource^ shot = g_backdrop;
	g_backdrop = nullptr;
	return shot;
}

void App::GoBackQuietly()
{
	auto frame = dynamic_cast<Frame^>(Window::Current->Content);
	if (frame == nullptr || !frame->CanGoBack)
	{
		return;
	}
	Quietly(frame, safe_cast<App^>(Application::Current)->_transitions, [frame]() { frame->GoBack(); });
}
