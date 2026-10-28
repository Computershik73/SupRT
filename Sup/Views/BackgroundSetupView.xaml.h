//
// BackgroundSetupView.xaml.h
// Installs or removes supd from inside Sup (background setup design §3.2,
// §3.3, §4.2): automatically, typing installScript / removeScript into CMD
// Injector (Services/Injector), every command and answer shown as it came;
// or by hand, the same commands one at a time to copy and paste. The wizard's
// "background" step and Pages/BackgroundPage host the same view.
//
// One core on sup.db at any moment: installing first moves the app onto the
// pipe (AppHost::UseBackground(true) - the in-process core closed), so supd
// starts with no other core on the database; the app's own core opens again
// only once no daemon is on the pipe (UseBackground(false) refuses before).
//
// Going back is a full removal, not a stop: supd is an AUTO_START service, and
// a stopped one would come up next to the in-process core after a reboot. So a
// failed install, "stop", and Leave() all roll back through removeScript
// (shown too); a run that never reached CMD Injector, or a manual install
// with nothing copied, changed nothing and only moves the core back. If the
// removal fails, the app stays on the pipe and shows removeScript to type by
// hand: until supd is gone, the in-process core must not open.
//
// Finished(true): the background is on (install) or off (removal), Settings
// written. Finished(false): the host may go back - after Leave(), once the
// rollback is over (Back meanwhile only waits), or after a removal that did
// not happen (the background stays on). Begin starts again after Finished.
//
// UI thread only. The Injector's and AppHost's callbacks hold the view until
// they run; each run ends in a callback, so nothing is left pending at
// Finished.
//

#pragma once

#include <memory>
#include <vector>

#include "Data\cmdconsole.h"
#include "Services\Injector.h"
#include "Views\BackgroundSetupView.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class BackgroundSetupView sealed
		{
		public:
			BackgroundSetupView();

			// install: the choice of auto or manual; !install: removal at once, automatically.
			void Begin(bool install);
			// Back: stops a run and rolls back (above); Finished(false) when it is over.
			void Leave();
			event Windows::Foundation::EventHandler<bool>^ Finished;

		private:
			enum Phase
			{
				Idle,          // not begun, or finished
				Choose,        // auto or manual; the in-process core is open
				Installing,    // moving to the pipe, or installScript running
				Waiting,       // for supd on the pipe (install) or gone (after a removal by hand)
				ByHand,        // the manual install's commands
				RollingBack,   // removeScript running, then the core moving back
				RemoveByHand,  // removeScript by hand: the removal failed
			};

			void OnAuto(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnManual(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnStop(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDone(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnRetry(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			void Install(bool manual);
			void Installed();
			void RollBack(const wchar_t *problem, bool changed);
			void Removed();
			void ShowRemoveByHand();
			void WaitGone();
			void End(bool ok);

			// Which buttons and texts show; hint and problem are string keys (literals), nullptr hides.
			void Show(Phase phase, const wchar_t *hint, const wchar_t *problem);
			void ShowCommands();
			void OnCopy(size_t index);
			void Say(const std::string &line);
			void ScrollToEnd();
			void Run(const std::vector<sup::data::Command> &script, std::function<void(bool ok, bool connected)> done);
			std::vector<sup::data::Command> InstallCommands() const;

			Phase _phase;
			bool _install;   // Begin's
			bool _leaving;   // Leave came: Finished(false) once rolled back
			bool _stopped;   // "stop": the rollback says no problem
			const wchar_t *_problem;  // key: why the install rolled back, shown after; or nullptr
			std::shared_ptr<Services::Injector> _injector;  // the run, while it runs
			std::vector<sup::data::Command> _manual;  // ByHand / RemoveByHand: the commands
			size_t _next;    // the first command not copied yet
		};
	}
}
