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

	// SupdFlow's ports: the view's, through a weak reference (the view owns the
	// machine; the operations' callbacks hold the view until they run).
	struct SupdPortsImpl : sup::data::SupdPorts
	{
		WeakReference view;
		explicit SupdPortsImpl(Sup::Views::BackgroundSetupView^ v) : view(v) {}
		Sup::Views::BackgroundSetupView^ V() { return view.Resolve<Sup::Views::BackgroundSetupView>(); }
		virtual void show(sup::data::SupdLook look, const wchar_t *hint, const wchar_t *problem) override { if (auto v = V()) v->Show(look, hint, problem); }
		virtual bool canInstall() override { auto v = V(); return v != nullptr && v->CanInstall(); }
		virtual void toPipe() override { if (auto v = V()) v->ToPipe(); }
		virtual void toCore() override { if (auto v = V()) v->ToCore(); }
		virtual void runInstall() override { if (auto v = V()) v->RunInstall(); }
		virtual void runRemove() override { if (auto v = V()) v->RunRemove(); }
		virtual void stopRun() override { if (auto v = V()) v->StopRun(); }
		virtual void waitUp() override { if (auto v = V()) v->WaitUp(); }
		virtual void waitGone() override { if (auto v = V()) v->WaitGone(); }
		virtual void byHand(bool remove) override { if (auto v = V()) v->ByHand(remove); }
		virtual void showCommands() override { if (auto v = V()) v->ShowCommands(); }
		virtual bool copied() override { auto v = V(); return v != nullptr && v->Copied(); }
		virtual void background(bool on) override { AppHost::Current().Settings().SetBackground(on); }
		virtual void finished(bool ok) override { if (auto v = V()) v->End(ok); }
	};
}

BackgroundSetupView::BackgroundSetupView()
	: _next(0)
{
	InitializeComponent();
	_ports = std::make_shared<SupdPortsImpl>(this);
	_flow = std::make_shared<sup::data::SupdFlow>(*_ports);
	_flow->setTrace([](const std::string &line) { OutputDebugStringA(("hsm supd: " + line + "\n").c_str()); });
	_flow->start();
}

void BackgroundSetupView::Begin(bool install)
{
	if (!_flow->idle())
	{
		return;  // a run is going: Finished comes first
	}
	_manual.clear();
	_next = 0;
	Commands->Children->Clear();
	Output->Text = L"";
	_flow->begin(install);
}

void BackgroundSetupView::Leave()
{
	_flow->leave();
}

void BackgroundSetupView::OnAuto(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->autoInstall();
}

void BackgroundSetupView::OnManual(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->manualInstall();
}

void BackgroundSetupView::OnStop(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->stop();
}

void BackgroundSetupView::OnDone(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->done();
}

void BackgroundSetupView::OnRetry(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_flow->manual())
	{
		_next = 0;  // from the first command again
		ShowCommands();
	}
}

bool BackgroundSetupView::CanInstall()
{
	if (!InstallCommands().empty())
	{
		return true;
	}
	Say("the package's path is not ASCII: CMD Injector's console cannot take it");
	return false;
}

// The app onto the pipe first: supd starts with no other core on sup.db.
void BackgroundSetupView::ToPipe()
{
	Output->Text = L"";  // this attempt's lines only
	BackgroundSetupView^ self = this;
	AppHost::Current().UseBackground(true, [self](bool ok) { self->_flow->piped(ok); });
}

void BackgroundSetupView::ToCore()
{
	BackgroundSetupView^ self = this;
	AppHost::Current().UseBackground(false, [self](bool ok) { self->_flow->cored(ok); });
}

void BackgroundSetupView::RunInstall()
{
	BackgroundSetupView^ self = this;
	Run(InstallCommands(), [self](bool ok, bool connected) { self->_flow->ran(ok, connected); });
}

void BackgroundSetupView::RunRemove()
{
	BackgroundSetupView^ self = this;
	Run(sup::data::removeScript(), [self](bool ok, bool connected) { self->_flow->ran(ok, connected); });
}

void BackgroundSetupView::StopRun()
{
	if (_injector)
	{
		std::shared_ptr<Injector> run = _injector;  // its done drops _injector, and rolls back
		run->Stop();
	}
}

void BackgroundSetupView::WaitUp()
{
	BackgroundSetupView^ self = this;
	AppHost::Current().WaitForDaemon(true, [self](bool up) { self->_flow->waited(up); });
}

// The commands to copy one at a time, from the first: the install's or the removal's.
void BackgroundSetupView::ByHand(bool remove)
{
	_manual = remove ? sup::data::removeScript() : InstallCommands();
	_next = 0;
}

void BackgroundSetupView::WaitGone()
{
	BackgroundSetupView^ self = this;
	AppHost::Current().WaitForDaemon(false, [self](bool gone) { self->_flow->waited(gone); });
}

void BackgroundSetupView::End(bool ok)
{
	Finished(this, ok);
}

// Which buttons and texts show; hint and problem are string keys (literals), nullptr hides.
void BackgroundSetupView::Show(sup::data::SupdLook look, const wchar_t *hint, const wchar_t *problem)
{
	ShowKey(Hint, hint);
	ShowKey(Problem, problem);
	const bool byHand = look == sup::data::SupdLook::ByHand || look == sup::data::SupdLook::RemoveByHand;
	AutoButton->Visibility = Vis(look == sup::data::SupdLook::Choose);
	ManualButton->Visibility = Vis(look == sup::data::SupdLook::Choose);
	StopButton->Visibility = Vis(look == sup::data::SupdLook::Installing);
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
		line->Margin = Thickness(19.2, 9.6, 19.2, 0);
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
