//
// App.xaml.cpp
// Implementation of the App class: the template's launch and suspension, plus
// AppHost (the core and the control client) started once per process.
//

#include "pch.h"
#include "Controls\Loc.h"
#include "Pages\CallScreenPage.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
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

App::App()
{
	// Our dependency properties, before any XAML can use them.
	Controls::Loc::Register();
	Controls::FlowButton::Register();
	Controls::ChatItemControl::Register();
	Controls::UserItemControl::Register();
	Controls::MediaCell::Register();
	Controls::MessageBubble::Register();
	InitializeComponent();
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
	Open(e, L"", Services::PickerContinuation::JidOf(picked));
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
			frame->Navigate(Pages::CallScreenPage::typeid);
		}
	});

	rootFrame = ref new Frame();
	SuspensionManager::RegisterFrame(rootFrame, "AppFrame");
	Views::InAppBanner::Watch();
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
	// From the wizard to Zune: no turnstile - "Sup" stays where the wizard
	// left it and the main page's own takes its place (SetupPage::Finish).
	// The transitions come back once the main page is loaded: they are read
	// when the new content is laid out, after Navigate returns.
	TransitionCollection^ transitions = rootFrame->ContentTransitions;
	const bool still = fromSetup && Services::AppHost::Current().Settings().MainStyle() == 0;
	if (still)
	{
		rootFrame->ContentTransitions = nullptr;
	}
	rootFrame->Navigate(Pages::MainPage::typeid, ref new String(fromSetup ? L"setup" : L""));
	rootFrame->BackStack->Clear();
	auto page = dynamic_cast<FrameworkElement^>(rootFrame->Content);
	if (still && page != nullptr)
	{
		auto token = std::make_shared<EventRegistrationToken>();
		*token = page->Loaded += ref new RoutedEventHandler([rootFrame, transitions, token](Object^ sender, RoutedEventArgs^)
		{
			safe_cast<FrameworkElement^>(sender)->Loaded -= *token;
			rootFrame->ContentTransitions = transitions;
		});
	}
	else if (still)
	{
		rootFrame->ContentTransitions = transitions;
	}
}
