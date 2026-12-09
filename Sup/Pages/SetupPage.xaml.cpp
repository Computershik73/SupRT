//
// SetupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\SetupPage.xaml.h"

#include <algorithm>
#include <robuffer.h>
#include <wrl\client.h>

#include "Controls\Motion.h"
#include "Data\languages.h"
#include "Data\noisemath.h"
#include "Data\phoneformat.h"
#include "Data\qr.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Injector.h"
#include "Services\UiScheduler.h"
#include "Controls\Overlay.h"
#include "Controls\BarRoom.h"

using namespace Sup::Pages;
using namespace Sup::Controls;
using namespace Sup::Services;

using Microsoft::WRL::ComPtr;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::UI::Input;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	const double kLeaveSeconds = 0.12; // a step change: the old step goes, then
	const double kLeaveShift = 40;     // the new one comes in (WizardFlow::kSlideMs in all)
	const double kStepSeconds = 0.35;
	const double kStepShift = 60;      // DIPs
	const int kPhoneDigits = 7;        // "get code" waits for a number this long (Sup for MeeGo)
	const double kEnterAt = 0.48;      // the first step enters at 60 % of the reveal
	const double kEnterSeconds = 0.5;
	const double kQrSide = 260;        // the white square, DIPs
	const double kHeaderGap = 16;      // between headers (SDK 8.1 PivotHeaderItemMargin)
	const double kHeaderGrey = 0.4;    // a header not selected (PhonePivotUnselectedItemOpacity)

	// The steps after `step` on the way to signing in; none for "no network".
	std::vector<int> Ahead(int step)
	{
		std::vector<int> ahead;
		if (step <= int(sup::data::SetupStep::Phone))
		{
			for (sup::data::SetupStep next : sup::data::nextSteps(sup::data::SetupStep(step)))
			{
				ahead.push_back(int(next));
			}
		}
		return ahead;
	}

	String^ Utf16(const std::string &s)
	{
		return ref new String(sup::data::utf16(s).c_str());
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	// A function, not a String^ global: no WinRT object at static init.
	String^ ShiftX()
	{
		return ref new String(L"(UIElement.RenderTransform).(TranslateTransform.X)");
	}

	// WizardFlow's ports: the page's, through a weak reference (the page owns the machine).
	struct WizardPortsImpl : sup::data::WizardPorts
	{
		WeakReference page;
		explicit WizardPortsImpl(SetupPage^ p) : page(p) {}
		SetupPage^ P() { return page.Resolve<SetupPage>(); }
		virtual void intro() override { if (SetupPage^ p = P()) p->Intro(); }
		virtual void spinner(bool on) override { if (SetupPage^ p = P()) p->Spin(on); }
		virtual bool online() override { SetupPage^ p = P(); return p != nullptr && p->Online(); }
		virtual void reveal(bool up, int step) override { if (SetupPage^ p = P()) p->Reveal(up, step); }
		virtual void palette(bool up) override { if (SetupPage^ p = P()) p->Palette(up); }
		virtual void slide(int from, int to) override { if (SetupPage^ p = P()) p->Slide(from, to); }
		virtual void enterLogin() override { if (SetupPage^ p = P()) p->EnterLoginStep(); }
		virtual void probeInjector() override { if (SetupPage^ p = P()) p->ProbeInjector(); }
		virtual void saveLanguage() override { if (SetupPage^ p = P()) p->SaveLanguage(); }
		virtual void beginBackground() override { if (SetupPage^ p = P()) p->BeginBackground(); }
		virtual void leaveBackground() override { if (SetupPage^ p = P()) p->LeaveBackground(); }
		virtual void skipBackground() override
		{
			Settings &settings = AppHost::Current().Settings();
			settings.SetBackground(false);
			settings.SetPrefsDone(true);
		}
		virtual void backgroundDone() override { AppHost::Current().Settings().SetPrefsDone(true); }
		virtual void finish() override { if (SetupPage^ p = P()) p->Finish(); }
	};
}

SetupPage::SetupPage()
	: _subscription(0), _networkListener(0), _started(false), _probe(0), _formattingPhone(false), _step(0)
{
	InitializeComponent();
	_ports = std::make_shared<WizardPortsImpl>(this);
	_wizard = std::make_shared<sup::data::WizardFlow>(*_ports);
	_wizard->setScheduler(UiScheduler());
	_wizard->setTrace([](const std::string &line) { OutputDebugStringA(("hsm setup: " + line + "\n").c_str()); });
	// "SUP" as the main page's "connecting...": the line's text, no ring.
	Title->SetNamed(false);
	Title->SetRinged(false);
	Title->Status = L"SUP";
	// The step names, a strip of the page's own in the pivot's header place.
	_strip = ref new StackPanel();
	_strip->Orientation = Orientation::Horizontal;
	_strip->RenderTransform = ref new TranslateTransform();
	StepItem->Header = _strip;
	// Each step slides by a transform of its own: two are on screen while one
	// replaces the other.
	for (unsigned i = 0; i < Steps->Children->Size; ++i)
	{
		Steps->Children->GetAt(i)->RenderTransform = ref new TranslateTransform();
	}
	for (int i = 0; i < sup::data::kLanguageCount; ++i)
	{
		LanguageBox->Items->Append(Utf16(sup::data::kLanguages[i].nativeName));
	}
	WeakReference weak(this);
	SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->FitPivot();  // the navigation bar went or came (BarRoom)
		}
	});
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->OnLoaded();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->Detach();
		}
	});
	BgSetup->Finished += ref new EventHandler<bool>([weak](Object^, bool ok)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->OnBgFinished(ok);
		}
	});
}

void SetupPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	const int language = sup::data::languageIndex(Utf8(host.Localizer().Language()));
	LanguageBox->SelectedIndex = language >= 0 ? language : 1;  // en-US
	ShowPhone();
	_wizard->open(int(sup::data::firstStep(host.Settings().PrefsDone())));
	_flow.onState(host.Client().CurrentState());
}

// On screen: the core's state, the network and the back key are heard, the
// status bar is away. From Loaded to Unloaded, not OnNavigatedTo/From:
// Frame::GetNavigationState (SuspensionManager::SaveAsync, at every
// suspension) calls OnNavigatedFrom and nothing calls OnNavigatedTo on
// resume - the status bar came back over a black strip and the page heard
// the core no more.
void SetupPage::Attach()
{
	if (_subscription != 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	WeakReference weak(this);
	_subscription = host.Client().Subscribe([weak]()
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->OnState();
		}
	});
	_networkListener = host.Network().Subscribe([weak](bool up)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->OnNetwork(up);
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->OnBackPressed(args);
		}
	});
	concurrency::create_task(StatusBar::GetForCurrentView()->HideAsync()).then([](concurrency::task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	});
	OnState();  // what changed while away
}

void SetupPage::Detach()
{
	if (_subscription == 0)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	host.Client().Unsubscribe(_subscription);
	host.Network().Unsubscribe(_networkListener);
	HardwareButtons::BackPressed -= _backToken;
	_subscription = _networkListener = 0;
	// The status bar is left as it is: the next screen sets it in its own
	// Loaded, which may come before this Unloaded.
}

void SetupPage::OnTitleSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	FitPivot();
}

// The pivot's room: above, the title line's, as MetroMainView's Title; below,
// the hidden navigation bar's strip (BarRoom::HiddenNav), so the buttons at the
// foot are pressed, not only clicked; the noise goes on to the screen's edge.
void SetupPage::FitPivot()
{
	Wizard->Margin = Thickness(0, Title->ActualHeight, 0, BarRoom::HiddenNav());
}

// Intro: the title flies in, then the ring shows while the network is
// checked (WizardFlow's Intro, Checking).
void SetupPage::OnLoaded()
{
	if (!_started)
	{
		_started = true;
		_wizard->start();
	}
	Attach();  // after: the core may be Open already, and Finishing needs the intro's header
}

void SetupPage::Intro()
{
	// The step's header is the pivot's (its template is applied only now);
	// hidden, like the step itself (Steps, Opacity 0 in XAML), until it enters.
	_header = Motion::TemplatePart(Wizard, L"Header");
	if (_header != nullptr)
	{
		_header->Opacity = 0;
	}
	auto board = ref new Storyboard();
	Motion::AddFlyIn(board, Title, ShiftX(), 0);
	board->Begin();
}

void SetupPage::Spin(bool on)
{
	if (on)
	{
		Spinner->IsActive = true;
		Fade(Spinner, 0, 1, 0, 0.2);
		return;
	}
	Fade(Spinner, 1, 0, 0, 0.25);
	After(0.25, [this]() { Spinner->IsActive = false; });
}

// The network as the wizard reads it, told to the login steps too.
bool SetupPage::Online()
{
	const bool up = NetworkMonitor::HasInternet();
	_flow.onNetwork(up);
	return up;
}

// The first check's end: the background grows from the ring; the first step
// (or "no network") slides in at 60 % of the way.
void SetupPage::Reveal(bool up, int step)
{
	Noise->SetPalette(up ? sup::data::kSupPalette : sup::data::kErrorPalette, false);
	const Point center = Spinner->TransformToVisual(Stage)->TransformPoint(
		Point(float(Spinner->ActualWidth / 2), float(Spinner->ActualHeight / 2)));
	Noise->Reveal(center, nullptr);
	Show(step);
	ShowHeader(step);
	Steps->Opacity = 1;  // the step itself fades in (Enter)
	Enter(step, 1, kEnterAt, kEnterSeconds);
	if (_header != nullptr)
	{
		_header->Opacity = 1;  // the end value before Begin
		Fade(_header, 0, 1, kEnterAt, kEnterSeconds / 2);  // with the first step, only this once
	}
	Wizard->IsHitTestVisible = true;
}

void SetupPage::Palette(bool up)
{
	Noise->SetPalette(up ? sup::data::kSupPalette : sup::data::kErrorPalette, true);
}

FrameworkElement^ SetupPage::StepAt(int index)
{
	return safe_cast<FrameworkElement^>(Steps->Children->GetAt(unsigned(index)));
}

// One step visible, its header on the pivot's one item. The heads are set
// here, not by Loc.Key: in lower case, as every head of the app, and in the
// language picked on the first step.
void SetupPage::Show(int index)
{
	Localizer &localizer = AppHost::Current().Localizer();
	PhoneHead->Text = localizer.GetLower(L"SupSetupPhoneLabel");
	CodeHead->Text = localizer.GetLower(L"SupSetupCodeLabel");
	const unsigned n = Steps->Children->Size;
	for (unsigned i = 0; i < n; ++i)
	{
		StepAt(int(i))->Visibility = int(i) == index ? Windows::UI::Xaml::Visibility::Visible
			: Windows::UI::Xaml::Visibility::Collapsed;
	}
	_step = index;
}

// The strip at rest: the step's name, then the steps still ahead, greyed.
void SetupPage::ShowHeader(int index)
{
	std::vector<int> row(1, index);
	const std::vector<int> ahead = Ahead(index);
	row.insert(row.end(), ahead.begin(), ahead.end());
	BuildHeader(row);
	safe_cast<TranslateTransform^>(_strip->RenderTransform)->X = 0;
}

// The names of `steps`, by each step's header key (Tag), as the main page's
// tabs (WaPivotHeaderTemplate: Light 32, 0.8 down) 16 apart, the first white,
// the rest the pivot's grey.
void SetupPage::BuildHeader(const std::vector<int> &steps)
{
	Localizer &localizer = AppHost::Current().Localizer();
	_strip->Children->Clear();
	for (size_t i = 0; i < steps.size(); ++i)
	{
		auto name = ref new TextBlock();
		name->Text = localizer.Get(safe_cast<String^>(StepAt(steps[i])->Tag));
		name->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily(L"ms-appx:///Assets/Fonts/SegoeWP.ttc#Segoe WP L");
		name->FontSize = 32;
		name->Foreground = ref new SolidColorBrush(Windows::UI::Colors::White);
		name->Margin = Thickness(i == 0 ? 0 : kHeaderGap, 0.8, 0, 0);
		name->Opacity = i == 0 ? 1 : kHeaderGrey;
		_strip->Children->Append(name);
	}
}

// A step change as a pivot moves its headers, over the content's whole leave
// and enter. Forward: [from, to, ahead...] slides left by from's room, from
// fading out (done, never back), to whitening. Back: [to, from, ahead...]
// comes from the left, to whitening in, from greying - or fading, when it is
// not ahead of to (back from the QR code to sign in). The end values are set
// before Begin; at the end the strip is rebuilt at rest, the same picture.
void SetupPage::MoveHeader(int from, int to, int direction)
{
	if (_headerBoard != nullptr)
	{
		_headerBoard->Stop();  // a step change before the last one's slide ended
		_headerBoard = nullptr;
	}
	const std::vector<int> ahead = Ahead(to);
	std::vector<int> row;
	row.push_back(direction > 0 ? from : to);
	row.push_back(direction > 0 ? to : from);
	for (int step : ahead)
	{
		if (step != from && step != to)
		{
			row.push_back(step);
		}
	}
	BuildHeader(row);
	_strip->UpdateLayout();  // the names' widths
	auto first = safe_cast<FrameworkElement^>(_strip->Children->GetAt(0));
	auto second = safe_cast<FrameworkElement^>(_strip->Children->GetAt(1));
	const double room = first->ActualWidth + kHeaderGap;
	auto shift = safe_cast<TranslateTransform^>(_strip->RenderTransform);
	const double seconds = kLeaveSeconds + kStepSeconds;
	auto board = ref new Storyboard();
	if (direction > 0)
	{
		shift->X = -room;
		first->Opacity = 0;
		second->Opacity = 1;
		Motion::AddSlide(board, shift, L"X", 0, -room, 0, seconds);
		Motion::AddFade(board, first, 1, 0, 0, seconds);
		Motion::AddFade(board, second, kHeaderGrey, 1, 0, seconds);
	}
	else
	{
		const double fromEnd = std::find(ahead.begin(), ahead.end(), from) != ahead.end() ? kHeaderGrey : 0;
		shift->X = 0;
		first->Opacity = 1;
		second->Opacity = fromEnd;
		Motion::AddSlide(board, shift, L"X", -room, 0, 0, seconds);
		Motion::AddFade(board, first, 0, 1, 0, seconds);
		Motion::AddFade(board, second, 1, fromEnd, 0, seconds);
	}
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, to](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->_headerBoard = nullptr;
			self->ShowHeader(to);
		}
	});
	_headerBoard = board;
	board->Begin();
}

// A step change as a pivot's on 8.1, one step at a time: the old step speeds
// away (direction 1: to the left) and fades, then step `to` comes in (Enter);
// the header moves by itself meanwhile (MoveHeader). Not both steps at once:
// the two steps' texts crossed.
// Not the old one gone at the tap either: the button just tapped is on it,
// and its tilt and release were never seen. All in one handler, no frame
// between the old step's last and the new one's first.
void SetupPage::Leave(FrameworkElement^ step, int to, int direction)
{
	auto board = ref new Storyboard();
	Motion::AddFade(board, step, 1, 0, 0, kLeaveSeconds);
	Motion::AddSlideAway(board, step->RenderTransform, L"X", 0, -direction * kLeaveShift, 0, kLeaveSeconds);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, to, direction](Object^ sender, Object^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->Show(to);
			self->Enter(to, direction, 0, kStepSeconds);
		}
		safe_cast<Storyboard^>(sender)->Stop();  // its own values back: opaque, in place
	});
	board->Begin();
}

// The step slides in from the side it comes from (direction 1: from the
// right) and fades in in the first half of it, as a pivot item enters on
// 8.1. The own values are the end values: the board stops when done (the
// sender, not a capture: a board holding a handler holding the board would
// never die).
void SetupPage::Enter(int index, int direction, double delay, double duration)
{
	auto board = ref new Storyboard();
	FrameworkElement^ step = StepAt(index);
	Motion::AddFade(board, step, 0, 1, delay, duration / 2);  // there early, as a pivot item; the slide eases on
	Motion::AddSlide(board, step->RenderTransform, L"X", direction * kStepShift, 0, delay, duration);
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
	});
	board->Begin();
}

// When a step changes and what comes with it is WizardFlow's; here only how.
void SetupPage::Slide(int from, int to)
{
	const int direction = to > from ? 1 : -1;
	MoveHeader(from, to, direction);
	Leave(StepAt(from), to, direction);
}

void SetupPage::ProbeInjector()
{
	BgButton->IsEnabled = false;
	Loc::SetKey(BgNote, L"SupBgChecking");
	const int probe = ++_probe;
	WeakReference weak(this);
	Injector::Probe([weak, probe](bool reachable)
	{
		SetupPage^ self = weak.Resolve<SetupPage>();
		if (self == nullptr || probe != self->_probe)
		{
			return;
		}
		self->BgButton->IsEnabled = reachable;
		Loc::SetKey(self->BgNote, reachable ? L"SupBgEnableNote" : L"SupBgNeedsInjector");
	});
}

void SetupPage::OnBgEnable(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->enableBackground();
}

// supd's install, begun and rolled back (BackgroundSetupView).
void SetupPage::BeginBackground()
{
	BgSetup->Begin(true);
}

void SetupPage::LeaveBackground()
{
	BgSetup->Leave();  // Finished(false) leads back, once rolled back
}

void SetupPage::OnBgSkip(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->skipBackground();
}

// Installed (the core is supd's now): on to sign in. Not: back to the choice,
// the app's own core open again. While a step slides it waits (WizardFlow).
void SetupPage::OnBgFinished(bool ok)
{
	_wizard->backgroundFinished(ok);
}

void SetupPage::EnterLoginStep()
{
	if (_flow.shouldLoginOnEnter())
	{
		AppHost::Current().Client().Login();
		_flow.onLoginSent();
	}
	Render();
}

void SetupPage::OnState()
{
	_flow.onState(AppHost::Current().Client().CurrentState());
	Render();
	if (_flow.view().finished)
	{
		_wizard->signedIn();
	}
}

void SetupPage::OnNetwork(bool up)
{
	if (_wizard->shown())
	{
		_flow.onNetwork(up);  // before, the intro's own check decides
	}
	_wizard->network(up);
}

void SetupPage::Render()
{
	const sup::data::LoginView view = _flow.view();
	String^ status = view.statusKey != nullptr ? AppHost::Current().Localizer().Get(ref new String(sup::data::utf16(view.statusKey).c_str()))
		: Utf16(view.statusRaw);
	QrStatus->Text = status;
	PhoneStatus->Text = status;
	QrRing->IsActive = view.waiting;
	QrRing->Visibility = view.waiting ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	DrawQr(view.tapToRetry ? std::string() : view.qr);
	const bool code = !view.pairingCode.empty();
	NumberEntry->Visibility = code ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	CodePanel->Visibility = code ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	ShowCode(view.pairingCode);
}

// The pairing code a character at a time, each rising into place (Sup for
// MeeGo); only when it changes.
void SetupPage::ShowCode(const std::string &code)
{
	if (code == _codeShown)
	{
		return;
	}
	_codeShown = code;
	CodeChars->Children->Clear();
	auto board = ref new Storyboard();
	const std::wstring chars = sup::data::utf16(code);
	for (size_t i = 0; i < chars.size(); ++i)
	{
		auto ch = ref new TextBlock();
		ch->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"SupCodeCharStyle"));
		ch->Text = ref new String(chars.c_str() + i, 1);
		ch->Opacity = chars[i] == L'-' ? 0.6 : 1;
		ch->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
		ch->RenderTransform = ref new TranslateTransform();
		CodeChars->Children->Append(ch);
		Motion::AddFade(board, ch, 0, ch->Opacity, 0.08 * i, 0.25);
		Motion::AddSlide(board, ch->RenderTransform, L"Y", 20, 0, 0.08 * i, 0.25);
	}
	board->Begin();
}

void SetupPage::DrawQr(const std::string &qr)
{
	if (qr == _qrDrawn)
	{
		return;  // the same code: no new bitmap
	}
	_qrDrawn = qr;
	sup::data::QrModules modules;
	if (qr.empty() || !sup::data::encodeQr(qr, &modules))
	{
		QrImage->Source = nullptr;
		Fade(QrPlate, QrPlate->Opacity, 0.15, 0, 0.4);
		return;
	}
	// At the final pixel size, whole pixels a module (Data/qr.h).
	const double scale = DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	std::vector<uint32_t> pixels;
	int side = 0;
	sup::data::rasterizeQr(modules, int(kQrSide * scale), 2, &pixels, &side);
	auto bitmap = ref new WriteableBitmap(side, side);
	ComPtr<IBufferByteAccess> access;
	if (FAILED(reinterpret_cast<IInspectable *>(bitmap->PixelBuffer)->QueryInterface(IID_PPV_ARGS(&access))))
	{
		return;
	}
	byte *bytes = nullptr;
	access->Buffer(&bytes);
	memcpy(bytes, pixels.data(), pixels.size() * sizeof(uint32_t));
	bitmap->Invalidate();
	// The bitmap's own size would be side DIPs (a bitmap pixel is a DIP to
	// XAML): at scale 2.4 the code overflowed its plate and was cut. Stretched
	// to side / scale DIPs, each of its pixels is one of the screen's.
	QrImage->Source = bitmap;
	QrImage->Width = side / scale;
	QrImage->Height = side / scale;
	Fade(QrPlate, QrPlate->Opacity, 1, 0, 0.4);
}

// Signed in: the step and its header fade and the background closes onto the
// ring's place, as it opened from it, leaving the title alone on the main
// page's own background (PhoneBackgroundBrush of the app's dark theme). Then
// the status bar comes back (the pivot keeps its title where it is) and the
// main page takes over with no transition of the frame's: its title stands in
// the same spot, its headers and chats come in as one more step
// (App::ShowMain, MetroMainView::IntroFromSetup).
void SetupPage::Finish()
{
	Stage->Background = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneBackgroundBrush"));
	Wizard->IsHitTestVisible = false;
	auto board = ref new Storyboard();
	if (_header != nullptr)
	{
		Motion::AddFade(board, _header, _header->Opacity, 0, 0, 0.3);
	}
	Motion::AddFade(board, Steps, Steps->Opacity, 0, 0, 0.3);
	board->Begin();
	const Point center = Spinner->TransformToVisual(Stage)->TransformPoint(
		Point(float(Spinner->ActualWidth / 2), float(Spinner->ActualHeight / 2)));
	WeakReference weak(this);
	Noise->Conceal(center, [weak]()
	{
		if (weak.Resolve<SetupPage>() == nullptr)
		{
			return;
		}
		Settings &settings = AppHost::Current().Settings();
		settings.SetSetupDone(true);
		settings.SetFirstSync(true);  // the main page says the chats are still coming
		concurrency::create_task(StatusBar::GetForCurrentView()->ShowAsync()).then([](concurrency::task<void> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
			Sup::App::ShowMain(true);
		}, concurrency::task_continuation_context::use_current());
	});
}

void SetupPage::After(double seconds, std::function<void()> fn)
{
	auto timer = ref new DispatcherTimer();
	timer->Interval = Motion::Seconds(seconds);
	WeakReference weak(this);
	timer->Tick += ref new EventHandler<Object^>([weak, fn](Object^ sender, Object^)
	{
		safe_cast<DispatcherTimer^>(sender)->Stop();
		SetupPage^ self = weak.Resolve<SetupPage>();  // held through the call
		if (self != nullptr)
		{
			fn();
		}
	});
	timer->Start();
}

void SetupPage::Fade(UIElement^ target, double from, double to, double delay, double duration)
{
	auto board = ref new Storyboard();
	Motion::AddFade(board, target, from, to, delay, duration);
	board->Begin();
}

void SetupPage::OnNext(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->next();
}

void SetupPage::SaveLanguage()
{
	AppHost::Current().Settings().SetLanguage(AppHost::Current().Localizer().Language());
}

void SetupPage::OnBack(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->back();
}

// Not the wizard's (before it shows, on the first step, on "no network",
// finishing): the system's - the app closes.
void SetupPage::OnBackPressed(BackPressedEventArgs^ e)
{
	if (_wizard->back())
	{
		e->Handled = true;
	}
}

void SetupPage::OnByQr(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->go(int(sup::data::SetupStep::Qr));
}

void SetupPage::OnByPhone(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->go(int(sup::data::SetupStep::Phone));
}

void SetupPage::OnGetCode(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	GetCodeButton->Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard goes
	_flow.onLoginSent();
	WeakReference weak(this);
	AppHost::Current().Client().RequestPairingCode(Utf8(PhoneBox->Text), [weak](const sup::wire::Reply &reply)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->_flow.onPairingReply(reply);
			self->Render();
		}
	});
	Render();
}

// As typed, the number is written as the country of its calling code
// writes it (Data/phoneformat), the caret on the same digit; a deleted
// separator takes the digit before it.
void SetupPage::OnPhoneChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_formattingPhone)
	{
		return;  // our own reformat
	}
	const std::string typed = Utf8(PhoneBox->Text);
	size_t caret = size_t(PhoneBox->SelectionStart);
	const std::string digits = sup::data::phoneDigitsAfterEdit(_phoneText, typed, &caret);
	const sup::data::PhoneEntry entry = sup::data::formatPhone(digits, PhoneRegion());
	const std::string shown = entry.text.empty() ? std::string() : "+" + entry.text;  // "+" too drawn by the TextBox
	if (shown != typed)
	{
		_formattingPhone = true;
		PhoneBox->Text = Utf16(shown);
		PhoneBox->SelectionStart = int(sup::data::caretAfterDigits(shown, caret));
		_formattingPhone = false;
	}
	_phoneText = shown;
	ShowGhost(entry);
	GetCodeButton->IsEnabled = int(digits.size()) >= kPhoneDigits;
}

// The language's country: the example in the placeholder, and the ghost
// while no other country's code is typed.
std::string SetupPage::PhoneRegion()
{
	return sup::data::regionOfTag(Utf8(AppHost::Current().Localizer().Language()));
}

void SetupPage::ShowPhone()
{
	ShowGhost(sup::data::formatPhone(_phoneText, PhoneRegion()));
}

// PhoneGhost, the grey read-only TextBox under the field: the example while
// the field is empty, else the number typed (the field's white one covers
// it) and the rest of the example.
void SetupPage::ShowGhost(const sup::data::PhoneEntry &entry)
{
	PhoneGhost->Text = Utf16("+" + (entry.text.empty() ? sup::data::phoneExample(PhoneRegion()) : entry.text + entry.ghost));
}

void SetupPage::OnRetry(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_wizard->retry();
}

void SetupPage::OnQrTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_flow.view().tapToRetry)
	{
		AppHost::Current().Client().Login();
		_flow.onLoginSent();
		Render();
	}
}

void SetupPage::OnLanguageChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const int index = LanguageBox->SelectedIndex;
	if (index < 0 || index >= sup::data::kLanguageCount)
	{
		return;
	}
	Localizer &localizer = AppHost::Current().Localizer();
	String^ tag = Utf16(sup::data::kLanguages[index].tag);
	if (tag != localizer.Language())
	{
		localizer.SetLanguage(tag);  // every Loc.Key at once
		ShowHeader(_step);           // the header is no Loc.Key (StepHeader)
		Render();                    // the status line is set from code
		ShowPhone();                 // the new language's country
	}
}
