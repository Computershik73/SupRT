//
// CallScreenPage.xaml.cpp
//

#include "pch.h"
#include "App.xaml.h"
#include "Pages\CallScreenPage.xaml.h"

#include <cmath>
#include <string.h>

#include "Controls\Messages\MessageMedia.h"
#include "Controls\Motion.h"
#include "Data\callpalette.h"
#include "Data\noisemath.h"
#include "Data\queries.h"
#include "Data\rows.h"
#include "Data\utf.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Services\AppHost.h"
#include "Services\CallAudio.h"
#include "Services\UiScheduler.h"
#include "Controls\Overlay.h"
#include "Views\InAppBanner.xaml.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::Devices::Notification;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// The M5 spec's numbers (the artifact's x1.6).
	const double kMargin = 19.2;
	const double kGap = 6.4;
	const double kTileRatio = 1.76;      // a voice tile's width to its height
	const double kSelfW = 89.6, kSelfH = 150.4;
	const double kSelfMagnet = 70.4;
	const double kSelfGap = 12.8;        // over the controls
	const int kPaletteSide = 48;         // the picture's pixels the palette is read from
	const double kSelfThrowMs = 120;     // how far a throw carries the window: its speed for this long
	const double kSelfStiffness = 0.014; // its spring per ms: from rest it settles in about half a second
	const double kSelfFrameMs = 1000.0 / 60;

	String^ Utf16(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	TimeSpan Seconds(double s)
	{
		TimeSpan t;
		t.Duration = static_cast<int64_t>(s * 10000000);
		return t;
	}

	TimeSpan MsSpan(int ms)
	{
		TimeSpan t;
		t.Duration = ms * 10000LL;
		return t;
	}

	// The square's pixels on this screen.
	int AvatarPixels()
	{
		return static_cast<int>(std::ceil(92.8 * DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel));
	}

	SolidColorBrush^ Argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
	{
		return ref new SolidColorBrush(Windows::UI::ColorHelper::FromArgb(a, r, g, b));
	}

	// One move, from where it is: the end value is written before the board
	// begins (on the phone a write at a board's end does not show).
	void Ease(Storyboard^ board, DependencyObject^ target, String^ path, double from, double to, int ms,
		EasingMode mode, double exponent)
	{
		auto a = ref new DoubleAnimation();
		a->From = from;
		a->To = to;
		a->Duration = DurationHelper::FromTimeSpan(MsSpan(ms));
		auto e = ref new ExponentialEase();
		e->EasingMode = mode;
		e->Exponent = exponent;
		a->EasingFunction = e;
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, path);
		board->Children->Append(a);
	}

	// The window's way (Data/selfwindow selfGlide) as key frames, one a frame:
	// no easing function goes on at a thrown speed and stops without a bounce.
	void Glide(Storyboard^ board, DependencyObject^ target, const sup::data::SelfGlide &g)
	{
		auto ax = ref new DoubleAnimationUsingKeyFrames();
		auto ay = ref new DoubleAnimationUsingKeyFrames();
		// Where it starts, at 0: before its first key frame an animation runs from
		// the base value - PlaceSelf's end, set before Begin - so the window was
		// drawn at the side it goes to for a frame or two, then back (the phone,
		// 2026-12-09).
		auto x0 = ref new DiscreteDoubleKeyFrame();
		x0->KeyTime = KeyTimeHelper::FromTimeSpan(MsSpan(0));
		x0->Value = g.fromX;
		ax->KeyFrames->Append(x0);
		auto y0 = ref new DiscreteDoubleKeyFrame();
		y0->KeyTime = KeyTimeHelper::FromTimeSpan(MsSpan(0));
		y0->Value = g.fromY;
		ay->KeyFrames->Append(y0);
		const double end = sup::data::selfGlideEnd(g);
		for (double t = kSelfFrameMs;; t += kSelfFrameMs)
		{
			const bool last = t >= end;
			double x = g.toX, y = g.toY;
			if (!last)
			{
				sup::data::selfGlideAt(g, t, &x, &y);
			}
			const KeyTime at = KeyTimeHelper::FromTimeSpan(MsSpan(static_cast<int>(t)));
			auto kx = ref new LinearDoubleKeyFrame();
			kx->KeyTime = at;
			kx->Value = x;
			ax->KeyFrames->Append(kx);
			auto ky = ref new LinearDoubleKeyFrame();
			ky->KeyTime = at;
			ky->Value = y;
			ay->KeyFrames->Append(ky);
			if (last)
			{
				break;
			}
		}
		Storyboard::SetTarget(ax, target);
		Storyboard::SetTargetProperty(ax, L"X");
		Storyboard::SetTarget(ay, target);
		Storyboard::SetTargetProperty(ay, L"Y");
		board->Children->Append(ax);
		board->Children->Append(ay);
	}

	void Fade(Storyboard^ board, UIElement^ e, double to, int ms)
	{
		const double from = e->Opacity;
		e->Opacity = to;
		Ease(board, e, L"Opacity", from, to, ms, EasingMode::EaseOut, 6);
	}

	const double kRecede = 0.9, kDim = 0.7;  // the page under the call

	struct Palette
	{
		bool ok;
		uint32_t rgb[4];
	};

	// ScreenFlow's ports: the page's, through a weak reference (the page owns the machine).
	struct ScreenPortsImpl : sup::data::ScreenPorts
	{
		WeakReference page;
		explicit ScreenPortsImpl(CallScreenPage^ p) : page(p) {}
		virtual void ring(bool on) override
		{
			if (CallScreenPage^ p = page.Resolve<CallScreenPage>())
			{
				p->Ring(on);
			}
		}
		virtual void showBars(bool show) override
		{
			if (CallScreenPage^ p = page.Resolve<CallScreenPage>())
			{
				p->ShowControls(show);
			}
		}
		virtual void endLook(bool ended) override
		{
			if (CallScreenPage^ p = page.Resolve<CallScreenPage>())
			{
				p->EndLook(ended);
			}
		}
		virtual void leave() override
		{
			if (CallScreenPage^ p = page.Resolve<CallScreenPage>())
			{
				p->Leave();
			}
		}
		virtual void backUnder() override
		{
			if (CallScreenPage^ p = page.Resolve<CallScreenPage>())
			{
				p->BackUnder();
			}
		}
	};
}

CallScreenPage::CallScreenPage()
	: _callSub(0), _profileSub(0), _attached(false), _speaker(false), _muted(false),
	  _overVideo(false), _arrived(false),
	  _tinted(false), _tint(sup::data::CallTint::Keep), _hasPhotoPalette(false), _selfStick(sup::data::selfStart()), _selfGlideStart(0),
	  _job(sup::data::newJobToken())
{
	InitializeComponent();
	_ports = std::make_shared<ScreenPortsImpl>(this);
	_flow = std::make_shared<sup::data::ScreenFlow>(*_ports);
	_flow->setScheduler(UiScheduler());
	_flow->setTrace([](const std::string &line) { CallAudio::Note("hsm screen: " + line); });
	_flow->start();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	memset(_photoPalette, 0, sizeof(_photoPalette));
	_row = VoiceTiles;

	Localizer &loc = AppHost::Current().Localizer();
	SpeakerText->Text = loc.GetLower(L"CallScreenButtonSpeaker");
	MuteText->Text = loc.GetLower(L"CallScreenButtonMute");
	VideoText->Text = loc.GetLower(L"MediaVideo");
	EndText->Text = loc.GetLower(L"CallScreenButtonEndCall");
	AnswerText->Text = loc.GetLower(L"CallScreenButtonAnswer");
	IgnoreText->Text = loc.GetLower(L"CallScreenButtonIgnore");
	TextReplyText->Text = loc.GetLower(L"CallScreenButtonTextReply");
	UpgradeConfirmText->Text = loc.GetLower(L"SupCallUpgradeAccept");
	UpgradeDenyText->Text = loc.GetLower(L"SupCallUpgradeDecline");
	// The video row shows no words: they are the tiles' names for the screen reader.
	Automation::AutomationProperties::SetName(CameraMini, loc.Get(L"CallScreenSwitchCamera"));
	Automation::AutomationProperties::SetName(MuteMini, loc.Get(L"CallScreenButtonMute"));
	Automation::AutomationProperties::SetName(VideoMini, loc.Get(L"MediaVideo"));
	Automation::AutomationProperties::SetName(EndMini, loc.Get(L"CallScreenButtonEndCall"));

	WeakReference weak(this);
	_tick = ref new DispatcherTimer();
	_tick->Interval = Seconds(1);
	_tick->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->Update();
		}
	});
	_vibe = ref new DispatcherTimer();
	_vibe->Interval = Seconds(2);
	_vibe->Tick += ref new EventHandler<Object^>([](Object^, Object^)
	{
		VibrationDevice::GetDefault()->Vibrate(Seconds(1));
	});

	// A voice tile is its width / 1.76 high, on any screen (the user's screenshot).
	VoiceTiles->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^ e)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			const double w = (e->NewSize.Width - 2 * kGap) / 3;
			if (w > 0)
			{
				self->VoiceTileRow->Height = GridLength(w / kTileRatio);
			}
		}
	});
	RemoteHost->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->Update();  // the peer's picture is sized to the page
			self->PlaceSelf(false, self->SelfMove->X, self->SelfMove->Y);
		}
	});
	// The room of our camera's window changes with the controls and the note
	// over them, and with the head over it (the name and the square, or the
	// video's line).
	SizeChangedEventHandler^ roomChanged = ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->PlaceSelf(true, self->SelfMove->X, self->SelfMove->Y);
		}
	});
	Controls->SizeChanged += roomChanged;
	CameraOffNote->SizeChanged += roomChanged;
	HeadPanel->SizeChanged += roomChanged;
	VideoHead->SizeChanged += roomChanged;

	SelfHost->Tapped += ref new Input::TappedEventHandler([](Object^, Input::TappedRoutedEventArgs^ e)
	{
		e->Handled = true;  // not a tap on the video
	});
	SelfHost->ManipulationStarted += ref new Input::ManipulationStartedEventHandler([weak](Object^, Input::ManipulationStartedRoutedEventArgs^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->StopSelf();
			self->_flow->drag(true);  // the controls stay while it is held
		}
	});
	SelfHost->ManipulationDelta += ref new Input::ManipulationDeltaEventHandler([weak](Object^, Input::ManipulationDeltaRoutedEventArgs^ e)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			const sup::data::SelfRoom r = self->SelfRoomNow();
			const double x = self->SelfMove->X + e->Delta.Translation.X;
			const double y = self->SelfMove->Y + e->Delta.Translation.Y;
			self->SelfMove->X = (std::max)(r.left, (std::min)(r.right, x));
			self->SelfMove->Y = (std::max)(r.top, (std::min)(r.bottom, y));
		}
	});
	SelfHost->ManipulationCompleted += ref new Input::ManipulationCompletedEventHandler([weak](Object^, Input::ManipulationCompletedRoutedEventArgs^ e)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			// Let go, the window goes on the way the finger threw it, at its
			// speed, and stops at the side nearest where that would carry it -
			// the throw decides, not only the place it was let go at (a snap
			// from there felt sharp: the user, 2026-11-18).
			self->_flow->drag(false);  // and another 3 s once let go
			const double vx = e->Velocities.Linear.X, vy = e->Velocities.Linear.Y;
			const double aimX = self->SelfMove->X + vx * kSelfThrowMs;
			const double aimY = self->SelfMove->Y + vy * kSelfThrowMs;
			self->_selfStick = sup::data::selfStick(aimX, aimY, self->SelfRoomNow(), kSelfMagnet);
			self->PlaceSelf(true, aimX, aimY, vx, vy);
		}
	});

	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self == nullptr || self->_attached)
		{
			return;
		}
		self->_attached = true;
		// The page keeps its own top (App's BarRoom ownTop): the noise goes
		// under the status bar, the words below it.
		double top = AppHost::Current().Settings().StatusBarHeight();
		if (top <= 0)
		{
			top = (std::max)(0.0, static_cast<double>(Windows::UI::ViewManagement::ApplicationView::GetForCurrentView()->VisibleBounds.Y
				- Window::Current->Bounds.Y));
		}
		self->Content->Margin = Thickness(kMargin, top, kMargin, kMargin);
		// The page is always dark: the status bar's words white over the noise,
		// in the light theme too (its own colour again when the page goes).
		Windows::UI::ViewManagement::StatusBar::GetForCurrentView()->ForegroundColor = Windows::UI::Colors::White;
		self->Arrive();
		self->_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
		{
			CallScreenPage^ page = weak.Resolve<CallScreenPage>();
			if (page != nullptr && Sup::Controls::Overlay::Top() == page)
			{
				args->Handled = true;  // ScreenFlow decides (a ringing call keeps the page)
				page->_flow->back();
			}
		});
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self != nullptr && self->_attached)
		{
			self->_attached = false;
			HardwareButtons::BackPressed -= self->_backToken;
			Windows::UI::ViewManagement::StatusBar::GetForCurrentView()->ForegroundColor = nullptr;
		}
	});
}

namespace
{
	WeakReference g_screen;  // the call screen up now
}

bool CallScreenPage::Shown()
{
	return g_screen.Resolve<CallScreenPage>() != nullptr;
}

void CallScreenPage::Show()
{
	if (Shown())
	{
		return;
	}
	auto page = ref new CallScreenPage();
	g_screen = WeakReference(page);
	// The page under recedes and dims before the first frame: under the noise
	// as it was, seen again as the call goes (Leave).
	if (FrameworkElement^ pages = Sup::Controls::Overlay::Pages())
	{
		auto recede = ref new CompositeTransform();
		recede->ScaleX = kRecede;
		recede->ScaleY = kRecede;
		pages->RenderTransformOrigin = Point(0.5f, 0.5f);
		pages->RenderTransform = recede;
	}
	page->Dim->Opacity = kDim;
	page->Attach();
	WeakReference weak(page);
	Sup::Controls::Overlay::Push(page, [weak]()
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->Gone();
		}
	});
	Views::InAppBanner::UpdateCall(true);
}

void CallScreenPage::Attach()
{
	WeakReference weak(this);
	AppHost &host = AppHost::Current();
	_callSub = host.Calls().Subscribe([weak]()
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->Update();
		}
	});
	host.Calls().Video().AttachPreview(Preview);
	_profileSub = host.Client().SubscribeProfile([weak](const sup::wire::Profile &p)
	{
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self == nullptr || p.jid != self->_peer || p.photo.empty())
		{
			return;
		}
		String^ uri = Sup::Controls::LocalUri(p.photo);
		Sup::Controls::DecodePicture(uri, AvatarPixels(), [weak](ImageSource^ image)
		{
			CallScreenPage^ page = weak.Resolve<CallScreenPage>();
			if (page != nullptr && image != nullptr)
			{
				page->AvatarImage->Source = image;
			}
		});
		self->LoadPalette(uri);
	});
	Update();
}

void CallScreenPage::Gone()
{
	if (g_screen.Resolve<CallScreenPage>() == this)
	{
		g_screen = WeakReference();
	}
	if (FrameworkElement^ pages = Sup::Controls::Overlay::Pages())
	{
		pages->RenderTransform = nullptr;  // the page under where it stands
	}
	Views::InAppBanner::UpdateCall(true);  // a call going on: the banner leads here again
	AppHost &host = AppHost::Current();
	host.Calls().Unsubscribe(_callSub);
	host.Calls().Video().AttachPreview(nullptr);
	host.Client().UnsubscribeProfile(_profileSub);
	sup::data::cancelJob(_job);
	_tick->Stop();
	Ring(false);
	if (_picker != nullptr)
	{
		_picker->Hide();
	}
}

void CallScreenPage::Update()
{
	const sup::wire::CallState *s = AppHost::Current().Calls().Current();
	if (s == nullptr)
	{
		return;
	}
	if (s->jid != _peer)
	{
		LoadPeer(s->jid);
	}
	const sup::data::CallView v = sup::data::callView(*s, Format::NowMs());
	Localizer &loc = AppHost::Current().Localizer();
	StateBlock->Text = v.labelKey.empty() ? Utf16(v.duration) : loc.GetLower(Utf16(v.labelKey));
	const bool idKnown = !s->callId.empty();
	AnswerTile->IsEnabled = idKnown;
	IgnoreTile->IsEnabled = idKnown;
	TextReplyTile->IsEnabled = idKnown;
	MuteTile->IsEnabled = idKnown;
	MuteMini->IsEnabled = idKnown;
	_muted = s->muted;
	_speaker = AppHost::Current().Calls().Speaker();
	ApplyTint(v.tint);
	const bool video = UpdateVideo(*s, v);
	if (s->phase == sup::wire::CallPhase::Active)
	{
		if (!_tick->IsEnabled)
		{
			_tick->Start();
		}
	}
	else
	{
		_tick->Stop();
	}
	_flow->sync(v.screen, video);
}

void CallScreenPage::EndLook(bool ended)
{
	if (ended)
	{
		if (_picker != nullptr)
		{
			_picker->Hide();
		}
		// The tiles stay, quiet, for the two seconds before going back.
		_row->Opacity = 0.5;
		_row->IsHitTestVisible = false;
		EndTone->Play();
		return;
	}
	// A new call while this page still showed the last one's end.
	_row->Opacity = 1;
	_row->IsHitTestVisible = true;
	EndTile->IsEnabled = true;
	EndMini->IsEnabled = true;
}

void CallScreenPage::BackUnder()
{
	// 2.18: the call goes on, the page under comes back, a banner leads here again (InAppBanner).
	Sup::Controls::Overlay::Remove(this);
}

bool CallScreenPage::UpdateVideo(const sup::wire::CallState &s, const sup::data::CallView &v)
{
	using Windows::UI::Xaml::Visibility;
	CallService &calls = AppHost::Current().Calls();
	Localizer &loc = AppHost::Current().Localizer();
	const bool live = s.phase != sup::wire::CallPhase::Ended;
	const bool active = s.phase == sup::wire::CallPhase::Active;

	// The peer's picture, upright, over the noise.
	Windows::Media::Core::MediaStreamSource^ source = calls.Video().RemoteSource();
	if (source != _remoteSource)
	{
		_remoteSource = source;
		if (source != nullptr)
		{
			RemoteVideo->SetMediaStreamSource(source);
		}
		else
		{
			RemoteVideo->Source = nullptr;
		}
	}
	const bool showRemote = live && source != nullptr && s.peerVideo;
	RemoteVideo->Visibility = showRemote ? Visibility::Visible : Visibility::Collapsed;
	// 2.18's VideoOrientationToDegrees: n is turned n quarter turns
	// counterclockwise. The pictures' own value first, else the call's.
	int turns = calls.Video().RemoteTurns();
	if (turns == 0)
	{
		turns = s.peerOrientation & 3;
	}
	RemoteRotate->Angle = -90.0 * turns;
	// On its side for a quarter turn, so that turned it covers the page.
	const double w = RemoteHost->ActualWidth, h = RemoteHost->ActualHeight;
	const double vw = (turns & 1) ? h : w, vh = (turns & 1) ? w : h;
	RemoteVideo->Width = vw;
	RemoteVideo->Height = vh;
	Canvas::SetLeft(RemoteVideo, (w - vw) / 2);
	Canvas::SetTop(RemoteVideo, (h - vh) / 2);

	// Over the video: no noise drawn, no square, the name in one line over a scrim.
	if (showRemote != _overVideo)
	{
		_overVideo = showRemote;
		Noise->SetCovered(showRemote);
	}
	const Visibility over = showRemote ? Visibility::Visible : Visibility::Collapsed;
	const Visibility notOver = showRemote ? Visibility::Collapsed : Visibility::Visible;
	HeadPanel->Visibility = notOver;
	VideoHead->Visibility = over;
	VideoName->Text = NameBlock->Text;
	ScrimTop->Visibility = over;
	ScrimBottom->Visibility = over;
	TapLayer->Visibility = over;
	SelfHost->Visibility = live && s.sendingVideo ? Visibility::Visible : Visibility::Collapsed;

	// The row of tiles: incoming, the peer's request, the video call's, the voice call's.
	const bool asked = active && s.upgradeRequested;
	if (v.screen != sup::data::CallScreen::Ended)
	{
		ShowRow(v.screen == sup::data::CallScreen::Incoming ? static_cast<UIElement^>(IncomingTiles)
			: asked ? static_cast<UIElement^>(UpgradeTiles)
			: v.videoCall ? static_cast<UIElement^>(VideoTiles) : static_cast<UIElement^>(VoiceTiles));
	}
	if (asked)
	{
		StateBlock->Text = loc.Format(L"CallPeerRequestedUpgrade", NameBlock->Text);
	}
	VideoState->Text = StateBlock->Text;
	const bool noteShown = v.peerCameraOff && !asked;
	CameraOffNote->Visibility = noteShown ? Visibility::Visible : Visibility::Collapsed;
	if (noteShown)
	{
		CameraOffNote->Text = loc.Format(L"CallScreenPeerVideoPaused", NameBlock->Text);
	}

	const bool videoReady = !s.callId.empty() && (active || s.phase == sup::wire::CallPhase::Connecting);
	VideoTile->IsEnabled = videoReady;
	VideoMini->IsEnabled = videoReady;
	CameraMini->IsEnabled = s.sendingVideo;
	SetTile(SpeakerTile, _speaker);
	SetTile(MuteTile, _muted);
	SetTile(VideoTile, s.sendingVideo);
	SetTile(CameraMini, false);
	SetTile(MuteMini, _muted);
	SetTile(VideoMini, s.sendingVideo);
	return showRemote;
}

void CallScreenPage::ShowRow(UIElement^ row)
{
	if (row == _row)
	{
		return;
	}
	using Windows::UI::Xaml::Visibility;
	UIElement^ rows[] = { VoiceTiles, VideoTiles, IncomingTiles, UpgradeTiles };
	for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i)
	{
		rows[i]->Visibility = rows[i] == row ? Visibility::Visible : Visibility::Collapsed;
	}
	_row = row;
	if (_arrived && Sup::Controls::Motion::Enabled())
	{
		// A new set of tiles came: a readerboard (modern Metro §5).
		auto board = ref new Storyboard();
		Sup::Controls::Motion::AddBoardIn(board, safe_cast<FrameworkElement^>(row), 0);
		std::vector<UIElement^> targets(1, row);
		Sup::Controls::Motion::BeginTurnstile(board, targets);
	}
}

void CallScreenPage::SetTile(Button^ tile, bool on)
{
	// On: filled white. Off: see-through white on the noise, darker over a
	// picture so it reads on any.
	tile->Background = on ? Argb(0xFF, 0xFF, 0xFF, 0xFF) : _overVideo ? Argb(0x61, 0, 0, 0) : Argb(0x24, 0xFF, 0xFF, 0xFF);
	tile->Foreground = on ? Argb(0xFF, 0, 0, 0) : Argb(0xFF, 0xFF, 0xFF, 0xFF);
}

void CallScreenPage::ApplyTint(sup::data::CallTint tint)
{
	if (tint == sup::data::CallTint::Keep)
	{
		return;  // an ordinary end: what is there stays
	}
	_tint = tint;
	const uint32_t *palette = tint == sup::data::CallTint::Error ? sup::data::kErrorPalette
		: tint == sup::data::CallTint::Photo && _hasPhotoPalette ? _photoPalette : sup::data::kSupPalette;
	Noise->SetPalette(palette, _tinted);
	_tinted = true;
}

void CallScreenPage::LoadPalette(String^ uri)
{
	if (uri == nullptr)
	{
		return;
	}
	using namespace Windows::Graphics::Imaging;
	using namespace Windows::Storage;
	const std::string jid = _peer;
	WeakReference weak(this);
	create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri)))
		.then([](StorageFile^ file)
	{
		return file->OpenReadAsync();
	}).then([](Streams::IRandomAccessStreamWithContentType^ stream)
	{
		return BitmapDecoder::CreateAsync(stream);
	}).then([](BitmapDecoder^ decoder)
	{
		auto transform = ref new BitmapTransform();
		transform->ScaledWidth = kPaletteSide;
		transform->ScaledHeight = kPaletteSide;
		transform->InterpolationMode = BitmapInterpolationMode::Fant;
		return decoder->GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight, transform,
			ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::DoNotColorManage);
	}).then([](PixelDataProvider^ pixels)
	{
		Array<uint8_t>^ data = pixels->DetachPixelData();
		Palette p;
		p.ok = data->Length >= static_cast<unsigned>(kPaletteSide * kPaletteSide * 4)
			&& sup::data::callPalette(data->Data, kPaletteSide, kPaletteSide, p.rgb);
		return p;
	}, task_continuation_context::use_arbitrary()).then([weak, jid](task<Palette> t)
	{
		Palette p;
		try
		{
			p = t.get();  // done already: a continuation, nothing waits
		}
		catch (Exception^)
		{
			return;  // no picture to read: the palette stays emerald
		}
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self == nullptr || !p.ok || self->_peer != jid || self->_flow->ended())
		{
			return;
		}
		memcpy(self->_photoPalette, p.rgb, sizeof(self->_photoPalette));
		self->_hasPhotoPalette = true;
		if (self->_tint == sup::data::CallTint::Photo)
		{
			self->ApplyTint(sup::data::CallTint::Photo);
		}
	}, task_continuation_context::use_current());
}

void CallScreenPage::ShowControls(bool show)
{
	// When they go is ScreenFlow's (Bars, NoBars); here only how.
	const bool shown = Controls->IsHitTestVisible;
	if (show == shown)
	{
		// Bars entered again (a tap on a tile, our window let go): the room is
		// the same, so the window stays. Placing it here ran a glide to the
		// side it held before the throw, stopped at once by the throw's own -
		// two boards on SelfMove in one tick, the window flickering between
		// the finger's place and that side on the phone.
		return;
	}
	Controls->IsHitTestVisible = show;
	const double down = show ? 0 : Controls->ActualHeight + kMargin;
	const double from = ControlsMove->Y;
	ControlsMove->Y = down;
	auto board = ref new Storyboard();
	const int ms = Sup::Controls::Motion::Enabled() ? 300 : 0;
	Ease(board, ControlsMove, L"Y", from, down, ms, EasingMode::EaseOut, 6);
	Fade(board, Controls, show ? 1 : 0, ms);
	Fade(board, VideoHead, show ? 1 : 0, ms);
	Fade(board, ScrimTop, show ? 1 : 0, ms);
	Fade(board, ScrimBottom, show ? 1 : 0, ms);
	board->Begin();
	PlaceSelf(true, SelfMove->X, SelfMove->Y);
}

void CallScreenPage::KeepBars()
{
	_flow->keep();  // a tap on a tile: in video they stay another 3 s
}

void CallScreenPage::OnStageTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_flow->tap();
}

sup::data::SelfRoom CallScreenPage::SelfRoomNow()
{
	// Never over the head (the user, 2026-11-23): below the name, the square
	// and the call's time while they show, below the video's line while the
	// bars do; with the bars gone over the peer's video, the whole page.
	double top = Content->Margin.Top + kMargin;
	const bool barsShown = _flow->barsShown();
	FrameworkElement^ head = HeadPanel->Visibility == Windows::UI::Xaml::Visibility::Visible ? static_cast<FrameworkElement^>(HeadPanel)
		: barsShown ? static_cast<FrameworkElement^>(VideoHead) : nullptr;
	if (head != nullptr && head->ActualHeight > 0)
	{
		top = head->TransformToVisual(Call)->TransformPoint(Point(0, 0)).Y + head->ActualHeight + kSelfGap;
	}
	// The controls sit at the content's foot (its last row): their top, and
	// the note's over them, from the layout - not from their moving transform.
	double controlsTop = -1;
	if (barsShown)
	{
		controlsTop = Call->ActualHeight - Content->Margin.Bottom - Controls->ActualHeight;
		if (CameraOffNote->Visibility == Windows::UI::Xaml::Visibility::Visible)
		{
			controlsTop -= CameraOffNote->ActualHeight + CameraOffNote->Margin.Bottom;
		}
	}
	return sup::data::selfRoom(Call->ActualWidth, Call->ActualHeight, kSelfW, kSelfH, kMargin,
		top, controlsTop, kSelfGap);
}

void CallScreenPage::PlaceSelf(bool animate, double aimX, double aimY, double vx, double vy)
{
	if (_flow->dragging() || Call->ActualWidth <= 0)
	{
		return;
	}
	double x = 0, y = 0;
	sup::data::selfPlace(_selfStick, aimX, aimY, SelfRoomNow(), &x, &y);
	if (x == SelfMove->X && y == SelfMove->Y)
	{
		return;
	}
	StopSelf();
	const double fromX = SelfMove->X, fromY = SelfMove->Y;
	SelfMove->X = x;
	SelfMove->Y = y;
	if (!animate || SelfHost->Visibility != Windows::UI::Xaml::Visibility::Visible || !Sup::Controls::Motion::Enabled())
	{
		return;
	}
	_selfGlide = sup::data::selfGlide(fromX, fromY, x, y, vx, vy, kSelfStiffness);
	_selfGlideStart = GetTickCount64();
	_selfBoard = ref new Storyboard();
	Glide(_selfBoard, SelfMove, _selfGlide);
	_selfBoard->Begin();
}

void CallScreenPage::StopSelf()
{
	if (_selfBoard == nullptr)
	{
		return;
	}
	// Stopped, the window would jump to the glide's end (its base value): it
	// stays where the glide has carried it, from the glide's own clock.
	_selfBoard->Stop();
	_selfBoard = nullptr;
	double x = 0, y = 0;
	sup::data::selfGlideAt(_selfGlide, static_cast<double>(GetTickCount64() - _selfGlideStart), &x, &y);
	SelfMove->X = x;
	SelfMove->Y = y;
}

void CallScreenPage::LoadPeer(const std::string &jid)
{
	_peer = jid;
	_hasPhotoPalette = false;
	_selfStick = sup::data::selfStart();  // the window starts in its corner for every call
	NameBlock->Text = Utf16(sup::data::phoneTitle(jid));
	NumberBlock->Text = Utf16(sup::data::phoneTitle(jid));
	AppHost &host = AppHost::Current();
	host.Client().FetchProfile(jid);
	sup::data::cancelJob(_job);
	_job = sup::data::newJobToken();
	const std::string me = host.Client().CurrentState().me;
	WeakReference weak(this);
	host.Reader().run(_job, [weak, jid, me](sqlite3 *db) -> std::function<void()>
	{
		sup::data::ChatHeader h;
		std::string error;
		if (!sup::data::readChatHeader(db, jid, me, &h, &error))
		{
			OutputDebugStringA(("CallScreenPage: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, h, jid]()
		{
			CallScreenPage^ self = weak.Resolve<CallScreenPage>();
			if (self == nullptr || self->_peer != jid)
			{
				return;
			}
			if (!h.title.empty())
			{
				self->NameBlock->Text = Utf16(h.title);
				self->VideoName->Text = self->NameBlock->Text;
			}
			if (!h.avatarPath.empty())
			{
				String^ uri = Sup::Controls::LocalUri(h.avatarPath);
				Sup::Controls::DecodePicture(uri, AvatarPixels(), [weak](ImageSource^ image)
				{
					CallScreenPage^ page = weak.Resolve<CallScreenPage>();
					if (page != nullptr && image != nullptr)
					{
						page->AvatarImage->Source = image;  // the small one until the Profile's arrives
					}
				});
				self->LoadPalette(uri);
			}
		};
	}, std::function<void()>());
}

void CallScreenPage::Ring(bool on)
{
	// On by ScreenFlow's Ringing, once; off when it is left and as the page goes.
	if (on)
	{
		Ringer->Play();
		VibrationDevice::GetDefault()->Vibrate(Seconds(1));
		_vibe->Start();
	}
	else
	{
		Ringer->Stop();
		_vibe->Stop();
		VibrationDevice::GetDefault()->Cancel();
	}
}

// A layer over the live page (Show receded and dimmed it), covered whole by
// the noise from here on; the name and the tiles come in as a readerboard
// (modern Metro §5). Each time the layer comes.
void CallScreenPage::Arrive()
{
	if (_arrived)
	{
		return;
	}
	_arrived = true;
	Noise->ShowAll();
	Sup::Controls::Overlay::Cover(true);
	if (!Sup::Controls::Motion::Enabled())
	{
		return;
	}
	auto board = ref new Storyboard();
	FrameworkElement^ parts[] = { HeadPanel, Controls };
	std::vector<UIElement^> targets;
	for (int i = 0; i < 2; ++i)
	{
		Sup::Controls::Motion::AddBoardIn(board, parts[i], 0.05 * i);
		targets.push_back(parts[i]);
	}
	Sup::Controls::Motion::BeginTurnstile(board, targets);
}

void CallScreenPage::Leave()
{
	if (Sup::Controls::Overlay::Top() != this)
	{
		return;  // off already: the frame went elsewhere (a chat from the picker)
	}
	// The call slides down out of the screen and the page under comes back up
	// and light, then the layer goes. Once: ScreenFlow's Leaving is entered once.
	Sup::Controls::Overlay::Cover(false);
	{
		double h = Root->ActualHeight;
		if (h <= 0)
		{
			h = Window::Current->Bounds.Height;
		}
		auto board = ref new Storyboard();
		Ease(board, CallMove, L"Y", 0, h, 400, EasingMode::EaseIn, 4);
		if (FrameworkElement^ pages = Sup::Controls::Overlay::Pages())
		{
			if (auto recede = dynamic_cast<CompositeTransform^>(pages->RenderTransform))
			{
				Ease(board, recede, L"ScaleX", recede->ScaleX, 1, 400, EasingMode::EaseInOut, 4);
				Ease(board, recede, L"ScaleY", recede->ScaleY, 1, 400, EasingMode::EaseInOut, 4);
			}
		}
		Ease(board, Dim, L"Opacity", Dim->Opacity, 0, 400, EasingMode::EaseInOut, 4);
		WeakReference weak(this);
		board->Completed += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
			{
				self->GoAway();
			}
		});
		board->Begin();
	}
}

void CallScreenPage::GoAway()
{
	Sup::Controls::Overlay::Remove(this);
}

void CallScreenPage::OnAnswer(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AnswerTile->IsEnabled = false;
	IgnoreTile->IsEnabled = false;
	AppHost::Current().Calls().Answer();
}

void CallScreenPage::OnIgnore(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AnswerTile->IsEnabled = false;
	IgnoreTile->IsEnabled = false;
	AppHost::Current().Calls().Decline();
}

void CallScreenPage::OnTextReply(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Localizer &loc = AppHost::Current().Localizer();
	_picker = ref new ListPickerFlyout();
	String^ header = loc.Get(L"CallScreenTextReplyPickerHeader");
	std::wstring title(header->Data());
	const size_t at = title.find(L"{0}");
	if (at != std::wstring::npos)
	{
		title.replace(at, 3, NameBlock->Text->Data());
	}
	Primitives::PickerFlyoutBase::SetTitle(_picker, ref new String(title.c_str()));
	auto items = ref new Vector<String^>();
	items->Append(L"\"" + loc.Get(L"IgnoreCallTextReply0") + L"\"");
	items->Append(L"\"" + loc.Get(L"IgnoreCallTextReply1") + L"\"");
	items->Append(loc.Get(L"IgnoreCallTypeAMessage"));
	_picker->ItemsSource = items;
	WeakReference weak(this);
	_picker->ItemsPicked += ref new TypedEventHandler<ListPickerFlyout^, ItemsPickedEventArgs^>([weak](ListPickerFlyout^ picker, ItemsPickedEventArgs^)
	{
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self == nullptr || self->_flow->ended())
		{
			return;
		}
		Localizer &l = AppHost::Current().Localizer();
		CallService &calls = AppHost::Current().Calls();
		const int index = picker->SelectedIndex;
		if (index == 0 || index == 1)
		{
			calls.ReplyWithText(Utf8(l.Get(index == 0 ? L"IgnoreCallTextReply0" : L"IgnoreCallTextReply1")));
		}
		else if (index == 2)
		{
			const std::string jid = calls.PeerJid();
			calls.Decline();
			if (auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content))
			{
				frame->Navigate(ChatPage::typeid, Utf16(jid));  // the layer goes as the frame does (Overlay)
			}
		}
	});
	_picker->ShowAt(this);
}

void CallScreenPage::OnSpeaker(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (AppHost::Current().Calls().SetSpeaker(!_speaker))
	{
		_speaker = !_speaker;
		SetTile(SpeakerTile, _speaker);
	}
	KeepBars();
}

void CallScreenPage::OnMute(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_muted = !_muted;
	SetTile(MuteTile, _muted);
	SetTile(MuteMini, _muted);
	AppHost::Current().Calls().SetMuted(_muted);
	KeepBars();
}

void CallScreenPage::OnVideo(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	CallService &calls = AppHost::Current().Calls();
	if (const sup::wire::CallState *s = calls.Current())
	{
		calls.SetVideo(!s->sendingVideo);
	}
	KeepBars();
}

void CallScreenPage::OnSwitchCamera(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().SwitchCamera();
	KeepBars();
}

void CallScreenPage::OnUpgradeConfirm(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().AnswerUpgrade(true);
}

void CallScreenPage::OnUpgradeDeny(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().AnswerUpgrade(false);
}

void CallScreenPage::OnEndCall(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	EndTile->IsEnabled = false;
	EndMini->IsEnabled = false;
	AppHost::Current().Calls().Hangup();
}
