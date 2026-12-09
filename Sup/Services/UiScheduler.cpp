//
// UiScheduler.cpp
//

#include "pch.h"
#include "Services\UiScheduler.h"

using namespace Windows::UI::Core;

sup::hsm::Scheduler Sup::Services::UiScheduler()
{
	return [](int ms, std::function<void()> fire)
	{
		CoreDispatcher^ dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
		Windows::Foundation::TimeSpan delay;
		delay.Duration = (ms > 0 ? ms : 0) * 10000LL;
		Windows::System::Threading::ThreadPoolTimer::CreateTimer(ref new Windows::System::Threading::TimerElapsedHandler(
			[dispatcher, fire](Windows::System::Threading::ThreadPoolTimer^)
		{
			dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([fire]() { fire(); }));
		}), delay);
	};
}
