//
// BackgroundSetupView.xaml.cpp
//

#include "pch.h"
#include "Views\BackgroundSetupView.xaml.h"
#include "Data\supdscript.h"
#include "Data\utf.h"
#include "Platform\Clipboard.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	String^ Text(const wchar_t *key)
	{
		return AppHost::Current().Localizer().Get(ref new String(key));
	}

	String^ ToPlatform(const std::string &s)
	{
		return ref new String(sup::data::utf16(s).c_str());
	}

	Visibility Vis(bool on)
	{
		return on ? Visibility::Visible : Visibility::Collapsed;
	}

	void ShowKey(TextBlock^ block, const wchar_t *key)
	{
		block->Visibility = Vis(key != nullptr);
		if (key != nullptr)
		{
			block->Text = Text(key);
		}
	}
}

BackgroundSetupView::BackgroundSetupView()
	: _phase(Idle), _install(true), _leaving(false), _stopped(false), _problem(nullptr), _next(0)
{
	InitializeComponent();
}

void BackgroundSetupView::Begin(bool install)
{
	if (_phase != Idle)
	{
		return;  // a run is going: Finished comes first
	}
	_install = install;
	_leaving = false;
	_stopped = false;
	_problem = nullptr;
	_manual.clear();
	_next = 0;
	Commands->Children->Clear();
	Output->Text = L"";
	if (install)
	{
		Show(Choose, L"SupBgInstallHint", nullptr);
		return;
	}
	RollBack(nullptr, true);  // the removal is the rollback's, ending in Finished(true)
}

void BackgroundSetupView::Leave()
{
	switch (_phase)
	{
	case Choose:
		End(false);
		break;
	case Installing:
		_leaving = true;
		_stopped = true;
		if (_injector)
		{
			std::shared_ptr<Injector> run = _injector;  // its done drops _injector, and rolls back
			run->Stop();
		}
		break;  // no run yet: UseBackground's callback sees _leaving
	case Waiting:
	case RollingBack:
		_leaving = true;  // their callbacks see it
		break;
	case ByHand:
		_leaving = true;
		RollBack(nullptr, _next > 0);
		break;
	case RemoveByHand:
		_leaving = true;
		if (_install)
		{
			RollBack(_problem, true);  // what the install left must go before the app's own core opens
		}
		else
		{
			End(false);  // the removal did not happen: the background stays on
		}
		break;
	default:
		break;
	}
}

void BackgroundSetupView::OnAuto(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_phase == Choose)
	{
		Install(false);
	}
}

void BackgroundSetupView::OnManual(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_phase == Choose)
	{
		Install(true);
	}
}

void BackgroundSetupView::OnStop(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_phase != Installing)
	{
		return;
	}
	_stopped = true;
	if (_injector)
	{
		std::shared_ptr<Injector> run = _injector;
		run->Stop();
	}
}

void BackgroundSetupView::OnDone(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	BackgroundSetupView^ self = this;
	if (_phase == ByHand)
	{
		Show(Waiting, L"SupBgWaiting", nullptr);
		AppHost::Current().WaitForDaemon(true, [self](bool up)
		{
			if (self->_leaving)
			{
				self->RollBack(nullptr, true);
			}
			else if (up)
			{
				self->Installed();
			}
			else
			{
				self->Show(ByHand, L"SupBgManualHint", L"SupBgNoDaemon");
				self->ShowCommands();
			}
		});
	}
	else if (_phase == RemoveByHand)
	{
		WaitGone();
	}
}

void BackgroundSetupView::OnRetry(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_phase == ByHand || _phase == RemoveByHand)
	{
		_next = 0;  // from the first command again
		ShowCommands();
	}
}

void BackgroundSetupView::Install(bool manual)
{
	const std::vector<sup::data::Command> script = InstallCommands();
	if (script.empty())
	{
		Say("the package's path is not ASCII: CMD Injector's console cannot take it");
		Show(Choose, L"SupBgInstallHint", L"SupBgCommandFailed");
		return;
	}
	_stopped = false;
	_problem = nullptr;
	Output->Text = L"";  // this attempt's lines only
	Show(Installing, nullptr, nullptr);
	BackgroundSetupView^ self = this;
	// The app onto the pipe first: supd starts with no other core on sup.db.
	AppHost::Current().UseBackground(true, [self, manual, script](bool ok)
	{
		if (!ok || self->_stopped || self->_leaving)
		{
			self->RollBack(ok ? nullptr : L"SupBgNoDaemon", false);
			return;
		}
		if (manual)
		{
			self->_manual = script;
			self->_next = 0;
			self->Show(ByHand, L"SupBgManualHint", nullptr);
			self->ShowCommands();
			return;
		}
		self->Run(script, [self](bool ok, bool connected)
		{
			if (!ok || self->_leaving)
			{
				self->RollBack(self->_stopped ? nullptr : connected ? L"SupBgCommandFailed" : L"SupBgNoInjector", connected);
				return;
			}
			self->Show(Waiting, L"SupBgWaiting", nullptr);
			AppHost::Current().WaitForDaemon(true, [self](bool up)
			{
				if (up && !self->_leaving)
				{
					self->Installed();
				}
				else
				{
					self->RollBack(self->_leaving ? nullptr : L"SupBgNoDaemon", true);
				}
			});
		});
	});
}

void BackgroundSetupView::Installed()
{
	AppHost::Current().Settings().SetBackground(true);
	End(true);
}

void BackgroundSetupView::RollBack(const wchar_t *problem, bool changed)
{
	_problem = problem;
	Show(RollingBack, changed ? L"SupBgRemoving" : nullptr, nullptr);
	if (!changed)
	{
		Removed();
		return;
	}
	BackgroundSetupView^ self = this;
	Run(sup::data::removeScript(), [self](bool ok, bool connected)
	{
		(void) connected;
		if (!ok)
		{
			self->ShowRemoveByHand();
			return;
		}
		AppHost::Current().WaitForDaemon(false, [self](bool gone)
		{
			if (gone)
			{
				self->Removed();
			}
			else
			{
				self->ShowRemoveByHand();
			}
		});
	});
}

void BackgroundSetupView::Removed()
{
	BackgroundSetupView^ self = this;
	AppHost::Current().UseBackground(false, [self](bool ok)
	{
		if (!ok)
		{
			self->ShowRemoveByHand();  // a daemon came on the pipe after all
			return;
		}
		if (!self->_install)
		{
			AppHost::Current().Settings().SetBackground(false);
			self->End(true);
		}
		else if (self->_leaving)
		{
			self->End(false);
		}
		else
		{
			self->Show(Choose, L"SupBgInstallHint", self->_problem);
		}
	});
}

void BackgroundSetupView::ShowRemoveByHand()
{
	_manual = sup::data::removeScript();
	_next = 0;
	Show(RemoveByHand, nullptr, L"SupBgRemoveFailed");
	ShowCommands();
}

void BackgroundSetupView::WaitGone()
{
	Show(Waiting, L"SupBgRemoving", nullptr);
	BackgroundSetupView^ self = this;
	AppHost::Current().WaitForDaemon(false, [self](bool gone)
	{
		if (gone)
		{
			self->Removed();
		}
		else if (self->_leaving && !self->_install)
		{
			self->End(false);
		}
		else
		{
			self->ShowRemoveByHand();
		}
	});
}

void BackgroundSetupView::End(bool ok)
{
	_phase = Idle;
	Finished(this, ok);
}

void BackgroundSetupView::Show(Phase phase, const wchar_t *hint, const wchar_t *problem)
{
	_phase = phase;
	ShowKey(Hint, hint);
	ShowKey(Problem, problem);
	const bool byHand = phase == ByHand || phase == RemoveByHand;
	AutoButton->Visibility = Vis(phase == Choose);
	ManualButton->Visibility = Vis(phase == Choose);
	StopButton->Visibility = Vis(phase == Installing);
	Commands->Visibility = Vis(byHand);
	DoneButton->Visibility = Vis(byHand && _next >= _manual.size());
	RetryButton->Visibility = Vis(byHand && problem != nullptr && _next > 0);
}

void BackgroundSetupView::ShowCommands()
{
	// Copied commands stay, dimmed, and copy again; the next one follows a copy.
	Commands->Children->Clear();
	const size_t shown = std::min(_next + 1, _manual.size());
	WeakReference weak(this);
	for (size_t i = 0; i < shown; ++i)
	{
		StackPanel^ row = ref new StackPanel();
		row->Opacity = i < _next ? 0.5 : 1.0;
		TextBlock^ line = ref new TextBlock();
		line->Text = ToPlatform(_manual[i].line);
		line->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily(L"ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP");
		line->FontSize = 15;
		line->TextWrapping = TextWrapping::Wrap;
		line->Margin = Thickness(19, 10, 19, 0);
		row->Children->Append(line);
		Controls::FlowButton^ copy = ref new Controls::FlowButton();
		copy->Content = Text(L"SupBgCopy");
		copy->Icon = ref new SymbolIcon(Symbol::Copy);
		copy->Click += ref new RoutedEventHandler([weak, i](Object^, RoutedEventArgs^)
		{
			BackgroundSetupView^ self = weak.Resolve<BackgroundSetupView>();
			if (self != nullptr)
			{
				self->OnCopy(i);
			}
		});
		row->Children->Append(copy);
		Commands->Children->Append(row);
	}
	DoneButton->Visibility = Vis(_next >= _manual.size());
	RetryButton->Visibility = Vis(Problem->Visibility == Windows::UI::Xaml::Visibility::Visible && _next > 0);
	ScrollToEnd();
}

void BackgroundSetupView::OnCopy(size_t index)
{
	if (index >= _manual.size())
	{
		return;
	}
	const std::wstring text = sup::data::utf16(_manual[index].line);
	unsigned long error = 0;
	if (!Native::SetClipboardText(text.c_str(), error))
	{
		Say("not copied: error " + std::to_string(error));  // still on screen to type by hand
	}
	if (index == _next)
	{
		++_next;
		ShowCommands();
	}
}

void BackgroundSetupView::Say(const std::string &line)
{
	Output->Text = Output->Text + ToPlatform(line) + L"\n";
	ScrollToEnd();
}

void BackgroundSetupView::ScrollToEnd()
{
	Scroll->UpdateLayout();
	Scroll->ChangeView(nullptr, ref new Box<double>(Scroll->ScrollableHeight), nullptr);
}

void BackgroundSetupView::Run(const std::vector<sup::data::Command> &script, std::function<void(bool ok, bool connected)> done)
{
	BackgroundSetupView^ self = this;  // held by the run until its done: the cycle ends there
	_injector = std::make_shared<Injector>(script, [self](const std::string &line)
	{
		self->Say(line);
	}, [self, done](bool ok)
	{
		std::shared_ptr<Injector> run = self->_injector;
		self->_injector = nullptr;
		done(ok, run && run->Connected());
	});
	_injector->Start();
}

std::vector<sup::data::Command> BackgroundSetupView::InstallCommands() const
{
	const std::string package = sup::data::utf8(std::wstring(Package::Current->InstalledLocation->Path->Data()));
	return sup::data::installScript(package, AppHost::Current().LocalFolder() + "\\sup");
}
