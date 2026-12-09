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
// What comes after what - the choice, the core onto the pipe, the run, the
// wait for supd, the rollback, the commands by hand, Back at any step - is
// Data/supdflow's state machine (SupdFlow, host-tested in tst_supdflow); every
// operation's answer is its event. It was a Phase and three flags read again
// in every callback. Here: the operations, the texts and the buttons.
//
// UI thread only. The Injector's and AppHost's callbacks hold the view until
// they run; each run ends in a callback, so nothing is left pending at
// Finished.
//

#pragma once

#include <memory>
#include <vector>

#include "Data\cmdconsole.h"
#include "Data\supdflow.h"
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

		internal:
			// SupdFlow's ports.
			void Show(sup::data::SupdLook look, const wchar_t *hint, const wchar_t *problem);
			bool CanInstall();
			void ToPipe();
			void ToCore();
			void RunInstall();
			void RunRemove();
			void StopRun();
			void WaitUp();
			void WaitGone();
			void ByHand(bool remove);
			void ShowCommands();
			bool Copied() const { return _next > 0; }
			void End(bool ok);  // Finished, raised (only the class may)

		private:

			void OnAuto(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnManual(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnStop(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnDone(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnRetry(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			void OnCopy(size_t index);
			void Say(const std::string &line);
			void ScrollToEnd();
			void Run(const std::vector<sup::data::Command> &script, std::function<void(bool ok, bool connected)> done);
			std::vector<sup::data::Command> InstallCommands() const;

			std::shared_ptr<sup::data::SupdPorts> _ports;
			std::shared_ptr<sup::data::SupdFlow> _flow;  // after its ports: gone before them
			std::shared_ptr<Services::Injector> _injector;  // the run, while it runs
			std::vector<sup::data::Command> _manual;  // ByHand / RemoveByHand: the commands
			size_t _next;    // the first command not copied yet
		};
	}
}
