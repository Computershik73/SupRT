//
// SetupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\SetupPage.xaml.h"

#include <robuffer.h>
#include <wrl\client.h>

#include "Controls\Motion.h"
#include "Data\languages.h"
#include "Data\phoneformat.h"
#include "Data\qr.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Injector.h"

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
	const int kOffline = 7;            // the "no network" step
	const double kCheckSeconds = 1.2;  // the ring turns at least this long
	const double kLeaveSeconds = 0.12; // a step change: the old step goes, then
	const double kLeaveShift = 40;     // the new one comes in (taps wait it out)
	const double kStepSeconds = 0.35;
	const double kStepShift = 60;      // DIPs
	const int kPhoneDigits = 7;        // "get code" waits for a number this long (Sup for MeeGo)
	const double kEnterAt = 0.48;      // the first step enters at 60 % of the reveal
	const double kEnterSeconds = 0.5;
	const double kQrSide = 260;        // the white square, DIPs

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
}

SetupPage::SetupPage()
	: _subscription(0), _networkListener(0), _started(false), _shown(false), _busy(false), _finishing(false),
	  _step(0), _resumeStep(0), _probe(0), _formattingPhone(false)
{
	InitializeComponent();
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
	Wizard->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->Title->Fit(self->Wizard);
		}
	});
}

void SetupPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	const int language = sup::data::languageIndex(Utf8(host.Localizer().Language()));
	LanguageBox->SelectedIndex = language >= 0 ? language : 1;  // en-US
	StyleBox->SelectedIndex = host.Settings().MainStyle();
	ShowStyleAbout();
	Title->SetSmall(StyleBox->SelectedIndex == 1, false);
	ShowPhone();
	_step = int(sup::data::firstStep(host.Settings().PrefsDone()));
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
	// Loaded, which may come before this Unloaded - a ShowAsync here put the
	// bar back over the Zune main page and moved its "Sup" down.
}

// Intro: "Sup" flies in, then the ring shows while the network is checked.
void SetupPage::OnLoaded()
{
	Title->Fit(Wizard);
	Attach();
	if (_started)
	{
		return;
	}
	_started = true;
	// The step's header is the pivot's (its template is applied only now);
	// hidden, like the step itself (Steps, Opacity 0 in XAML), until it enters.
	_header = SupTitle::TemplatePart(Wizard, L"Header");
	if (_header != nullptr)
	{
		_header->Opacity = 0;
	}
	auto board = ref new Storyboard();
	Motion::AddFlyIn(board, Title, ShiftX(), 0);
	board->Begin();
	After(0.8, [this]() { Check(false); });
}

void SetupPage::Check(bool retry)
{
	Spinner->IsActive = true;
	Fade(Spinner, 0, 1, 0, 0.2);
	After(kCheckSeconds, [this, retry]() { AfterCheck(NetworkMonitor::HasInternet(), retry); });
}

void SetupPage::AfterCheck(bool up, bool retry)
{
	Fade(Spinner, 1, 0, 0, 0.25);
	After(0.25, [this]() { Spinner->IsActive = false; });
	_flow.onNetwork(up);
	if (retry)
	{
		if (up)
		{
			Noise->SetPalette(false, true);
			GoTo(_resumeStep);
		}
		return;
	}
	// First check: the background grows from the ring; the wizard (or "no
	// network") slides in at 60 % of the way.
	if (!up)
	{
		_resumeStep = _step;
		_step = kOffline;
	}
	Noise->SetPalette(!up, false);
	const Point center = Spinner->TransformToVisual(Stage)->TransformPoint(
		Point(float(Spinner->ActualWidth / 2), float(Spinner->ActualHeight / 2)));
	Noise->Reveal(center, nullptr);
	Show(_step);
	Steps->Opacity = 1;  // the step itself fades in (Enter)
	Enter(1, kEnterAt, kEnterSeconds);
	Wizard->IsHitTestVisible = true;
	_shown = true;
	if (up && (Step() == int(sup::data::SetupStep::Qr) || Step() == int(sup::data::SetupStep::Phone)))
	{
		EnterLoginStep();
	}
}

int SetupPage::Step() const
{
	return _step;
}

FrameworkElement^ SetupPage::StepAt(int index)
{
	return safe_cast<FrameworkElement^>(Steps->Children->GetAt(unsigned(index)));
}

// One step visible, its header on the pivot's one item.
void SetupPage::Show(int index)
{
	const unsigned n = Steps->Children->Size;
	for (unsigned i = 0; i < n; ++i)
	{
		StepAt(int(i))->Visibility = int(i) == index ? Windows::UI::Xaml::Visibility::Visible
			: Windows::UI::Xaml::Visibility::Collapsed;
	}
	Loc::SetKey(StepItem, safe_cast<String^>(StepAt(index)->Tag));
}

// A step change as a pivot's on 8.1, one step at a time: the old step and its
// header speed away (direction 1: to the left) and fade, then the step now
// in _step comes in (Enter). Not both at once: the two steps' texts crossed.
// Not the old one gone at the tap either: the button just tapped is on it,
// and its tilt and release were never seen. All in one handler, no frame
// between the old step's last and the new one's first.
void SetupPage::Leave(FrameworkElement^ step, int direction)
{
	auto board = ref new Storyboard();
	Motion::AddFade(board, step, 1, 0, 0, kLeaveSeconds);
	Motion::AddSlideAway(board, step->RenderTransform, L"X", 0, -direction * kLeaveShift, 0, kLeaveSeconds);
	if (_header != nullptr)
	{
		Motion::AddFade(board, _header, 1, 0, 0, kLeaveSeconds);
	}
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, direction](Object^ sender, Object^)
	{
		if (SetupPage^ self = weak.Resolve<SetupPage>())
		{
			self->Show(self->_step);
			self->Enter(direction, 0, kStepSeconds);
		}
		safe_cast<Storyboard^>(sender)->Stop();  // its own values back: opaque, in place
	});
	board->Begin();
}

// The step slides in from the side it comes from (direction 1: from the
// right) and fades in with its header in the first half of it, as a pivot
// item enters on 8.1. The
// header only fades: moving the pivot's own HeaderTranslateTransform hid the
// header until the board stopped. The own values are the end values: the
// board stops when done (the sender, not a capture: a board holding a
// handler holding the board would never die).
void SetupPage::Enter(int direction, double delay, double duration)
{
	auto board = ref new Storyboard();
	if (_header != nullptr)
	{
		_header->Opacity = 1;
		Motion::AddFade(board, _header, 0, 1, delay, duration / 2);
	}
	FrameworkElement^ step = StepAt(_step);
	Motion::AddFade(board, step, 0, 1, delay, duration / 2);  // there early, as a pivot item; the slide eases on
	Motion::AddSlide(board, step->RenderTransform, L"X", direction * kStepShift, 0, delay, duration);
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
	});
	board->Begin();
}

void SetupPage::GoTo(int index)
{
	if (_busy || _finishing || index == Step())
	{
		return;
	}
	_busy = true;
	const int direction = index > Step() ? 1 : -1;
	FrameworkElement^ leaving = StepAt(Step());
	_step = index;
	Leave(leaving, direction);
	After(kLeaveSeconds + kStepSeconds, [this]() { _busy = false; });
	if (index == int(sup::data::SetupStep::Qr) || index == int(sup::data::SetupStep::Phone))
	{
		EnterLoginStep();
	}
	else if (index == int(sup::data::SetupStep::Notifications))
	{
		ProbeInjector();
	}
}

// A step change the view asked for may come while one is sliding: it waits.
void SetupPage::GoToWhenFree(int index)
{
	if (_busy)
	{
		After(0.1, [this, index]() { GoToWhenFree(index); });
		return;
	}
	GoTo(index);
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
	if (_busy)
	{
		return;
	}
	GoTo(int(sup::data::SetupStep::BackgroundInstall));
	BgSetup->Begin(true);
}

void SetupPage::OnBgSkip(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_busy)
	{
		return;
	}
	Settings &settings = AppHost::Current().Settings();
	settings.SetBackground(false);
	settings.SetPrefsDone(true);
	GoTo(int(sup::data::SetupStep::Signin));
}

// Installed (the core is supd's now): on to sign in. Not: back to the choice,
// the app's own core open again.
void SetupPage::OnBgFinished(bool ok)
{
	if (ok)
	{
		AppHost::Current().Settings().SetPrefsDone(true);
		GoToWhenFree(int(sup::data::SetupStep::Signin));
	}
	else
	{
		GoToWhenFree(int(sup::data::SetupStep::Notifications));
	}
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
		Finish();
	}
}

void SetupPage::OnNetwork(bool up)
{
	if (!_shown || _finishing)
	{
		return;  // the intro's own check decides
	}
	_flow.onNetwork(up);
	if (!up && Step() != kOffline && Step() != int(sup::data::SetupStep::BackgroundInstall))
	{
		_resumeStep = Step();
		Noise->SetPalette(true, true);
		_busy = false;
		GoTo(kOffline);
	}
	else if (up && Step() == kOffline)
	{
		Noise->SetPalette(false, true);
		_busy = false;
		GoTo(_resumeStep);
	}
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

// Signed in: the wizard fades, the background dissolves into the main
// page's own (PhoneBackgroundBrush of the app's dark theme), and the main
// page takes over. Zune keeps "Sup": the main page's own stands in the same
// spot (SupTitle), so only the step and its header go, and the page comes
// without the frame's turnstile (App::ShowMain).
void SetupPage::Finish()
{
	if (_finishing)
	{
		return;
	}
	_finishing = true;
	Stage->Background = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneBackgroundBrush"));
	Wizard->IsHitTestVisible = false;
	auto board = ref new Storyboard();
	if (AppHost::Current().Settings().MainStyle() == 0)
	{
		if (_header != nullptr)
		{
			Motion::AddFade(board, _header, _header->Opacity, 0, 0, 0.3);
		}
		Motion::AddFade(board, Steps, Steps->Opacity, 0, 0, 0.3);
	}
	else
	{
		Motion::AddFade(board, Wizard, 1, 0, 0, 0.3);
	}
	Motion::AddFade(board, Noise, 1, 0, 0.3, 0.8);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (weak.Resolve<SetupPage>() == nullptr)
		{
			return;
		}
		AppHost::Current().Settings().SetSetupDone(true);
		Sup::App::ShowMain(true);
	});
	board->Begin();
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
	if (_busy)
	{
		return;
	}
	Settings &settings = AppHost::Current().Settings();
	if (Step() == int(sup::data::SetupStep::Language))
	{
		settings.SetLanguage(AppHost::Current().Localizer().Language());
		GoTo(int(sup::data::SetupStep::Style));
	}
	else if (Step() == int(sup::data::SetupStep::Style))
	{
		settings.SetMainStyle(StyleBox->SelectedIndex >= 0 ? StyleBox->SelectedIndex : 0);
		GoTo(int(sup::data::SetupStep::Notifications));  // PrefsDone once it is chosen
	}
}

void SetupPage::OnBack(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (Step() == int(sup::data::SetupStep::BackgroundInstall))
	{
		if (!_busy)
		{
			BgSetup->Leave();  // Finished(false) leads back, once rolled back
		}
		return;
	}
	const int target = sup::data::backTarget(sup::data::SetupStep(Step()), Step() == kOffline);
	if (target >= 0)
	{
		GoTo(target);
	}
}

void SetupPage::OnBackPressed(BackPressedEventArgs^ e)
{
	if (!_shown || _finishing || Step() == kOffline)
	{
		return;  // the system's: the app closes
	}
	const int target = sup::data::backTarget(sup::data::SetupStep(Step()), false);
	if (target < 0)
	{
		return;
	}
	e->Handled = true;
	if (Step() == int(sup::data::SetupStep::BackgroundInstall))
	{
		if (!_busy)
		{
			BgSetup->Leave();
		}
		return;
	}
	GoTo(target);
}

void SetupPage::OnByQr(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	GoTo(int(sup::data::SetupStep::Qr));
}

void SetupPage::OnByPhone(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	GoTo(int(sup::data::SetupStep::Phone));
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

void SetupPage::OnStyleChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ShowStyleAbout();
	// The title takes the chosen style at once (Metro: the small "SUP"), the
	// steps moving into the room it gives.
	Title->SetSmall(StyleBox->SelectedIndex == 1, _shown);
}

void SetupPage::ShowStyleAbout()
{
	Loc::SetKey(StyleAbout, StyleBox->SelectedIndex == 1 ? L"SupSetupStyleMetroAbout" : L"SupSetupStyleZuneAbout");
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
	Check(true);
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
		Render();                    // the status line is set from code
		ShowPhone();                 // the new language's country
	}
}
