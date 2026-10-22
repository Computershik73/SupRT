//
// SetupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\SetupPage.xaml.h"

#include <robuffer.h>
#include <wrl\client.h>

#include "Controls\Motion.h"
#include "Data\languages.h"
#include "Data\qr.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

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
	const int kOffline = 5;            // the pivot's "no network" item
	const double kCheckSeconds = 1.2;  // the ring turns at least this long
	const double kStepSeconds = 0.4;   // a step slide: taps wait it out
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
	  _resumeStep(0)
{
	InitializeComponent();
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
	Wizard->IsLocked = false;
	Wizard->SelectedIndex = int(sup::data::firstStep(host.Settings().PrefsDone()));
	Wizard->IsLocked = true;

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
	_flow.onState(host.Client().CurrentState());
}

void SetupPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	host.Client().Unsubscribe(_subscription);
	host.Network().Unsubscribe(_networkListener);
	HardwareButtons::BackPressed -= _backToken;
	_subscription = _networkListener = 0;
	concurrency::create_task(StatusBar::GetForCurrentView()->ShowAsync()).then([](concurrency::task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	});
}

// Intro: "Sup" flies in, then the ring shows while the network is checked.
void SetupPage::OnLoaded()
{
	Title->Fit(Wizard);
	if (_started)
	{
		return;
	}
	_started = true;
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
		_resumeStep = Wizard->SelectedIndex;
		Wizard->IsLocked = false;
		Wizard->SelectedIndex = kOffline;
		Wizard->IsLocked = true;
	}
	Noise->SetPalette(!up, false);
	const Point center = Spinner->TransformToVisual(Stage)->TransformPoint(
		Point(float(Spinner->ActualWidth / 2), float(Spinner->ActualHeight / 2)));
	Noise->Reveal(center, nullptr);
	auto board = ref new Storyboard();
	Motion::AddSlide(board, Wizard, ShiftX(), 60, 0, 0.48, 0.5);
	Motion::AddFade(board, Wizard, 0, 1, 0.48, 0.5);
	board->Begin();
	_shown = true;
	if (up && (Step() == int(sup::data::SetupStep::Qr) || Step() == int(sup::data::SetupStep::Phone)))
	{
		EnterLoginStep();
	}
}

int SetupPage::Step() const
{
	return Wizard->SelectedIndex;
}

void SetupPage::GoTo(int index)
{
	if (_busy || _finishing || index == Step())
	{
		return;
	}
	_busy = true;
	Wizard->IsLocked = false;
	Wizard->SelectedIndex = index;  // the pivot slides header and content the right way
	Wizard->IsLocked = true;
	After(kStepSeconds, [this]() { _busy = false; });
	if (index == int(sup::data::SetupStep::Qr) || index == int(sup::data::SetupStep::Phone))
	{
		EnterLoginStep();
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
	if (!up && Step() != kOffline)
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
	PairingCode->Text = Utf16(view.pairingCode);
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
	QrImage->Source = bitmap;
	QrImage->Width = side / scale;
	QrImage->Height = side / scale;
}

// Signed in: the wizard's content fades, the background dissolves into the
// phone theme's own (not black: no flash), and the main page takes over.
void SetupPage::Finish()
{
	if (_finishing)
	{
		return;
	}
	_finishing = true;
	Stage->Background = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneBackgroundBrush"));
	auto board = ref new Storyboard();
	Motion::AddFade(board, Wizard, 1, 0, 0, 0.3);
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
		settings.SetPrefsDone(true);
		GoTo(int(sup::data::SetupStep::Signin));
	}
}

void SetupPage::OnBack(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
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
	}
}
