//
// CallScreenPage.xaml.cpp
//

#include "pch.h"
#include "App.xaml.h"
#include "Pages\CallScreenPage.xaml.h"

#include <cmath>

#include "Controls\Messages\MessageMedia.h"
#include "Data\callview.h"
#include "Data\queries.h"
#include "Data\rows.h"
#include "Data\utf.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\MainPage.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::Devices::Notification;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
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

	// The picture's pixels: the top row's width on this screen.
	int PhotoPixels()
	{
		return static_cast<int>(std::ceil(480 * DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel));
	}
}

CallScreenPage::CallScreenPage()
	: _callSub(0), _profileSub(0), _attached(false), _ended(false), _ringing(false), _speaker(false), _muted(false),
	  _videoMode(false), _arrived(false), _leaving(false), _barsShown(true),
	  _job(sup::data::newJobToken())
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;

	Localizer &loc = AppHost::Current().Localizer();
	TitleBlock->Text = loc.Get(L"SupCallHeader");  // WhatsAppCallHeader with the app's own name
	AnswerText->Text = loc.Get(L"CallScreenButtonAnswer");
	IgnoreText->Text = loc.Get(L"CallScreenButtonIgnore");
	TextReplyText->Text = loc.Get(L"CallScreenButtonTextReply");
	SpeakerText->Text = loc.Get(L"CallScreenButtonSpeaker");
	MuteText->Text = loc.Get(L"CallScreenButtonMute");
	EndCallText->Text = loc.Get(L"CallScreenButtonEndCall");
	SwitchCameraText->Text = loc.Get(L"CallScreenSwitchCamera");
	BarSpeakerText->Text = loc.GetLower(L"CallScreenButtonSpeaker");
	BarSwitchText->Text = loc.GetLower(L"CallScreenSwitchCamera");
	BarMuteText->Text = loc.GetLower(L"CallScreenButtonMute");
	BarEndText->Text = loc.GetLower(L"CallScreenButtonEndCall");
	UpgradeConfirmText->Text = loc.Get(L"CallScreenButtonAnswer");
	UpgradeDenyText->Text = loc.Get(L"CallScreenButtonIgnore");

	WeakReference weak(this);
	_barsTimer = ref new DispatcherTimer();
	_barsTimer->Interval = Seconds(4);
	_barsTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->ShowBars(false);
		}
	});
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
	_leaveTimer = ref new DispatcherTimer();
	_leaveTimer->Interval = Seconds(2);
	_leaveTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->_leaveTimer->Stop();
			self->Leave();
		}
	});

	RemoteHost->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->Update();  // the peer's picture is sized to the page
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
		self->Arrive();
		self->_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
		{
			if (CallScreenPage^ page = weak.Resolve<CallScreenPage>())
			{
				args->Handled = true;  // a ringing call keeps the page
				if (page->_ended)
				{
					page->_leaveTimer->Stop();
					page->Leave();
				}
				else if (!page->_ringing && page->Frame != nullptr && page->Frame->CanGoBack)
				{
					// 2.18: the call goes on, the page under comes back, a banner leads here again (InAppBanner).
					Sup::App::GoBackQuietly();
				}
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
		}
	});
}

void CallScreenPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	(void) e;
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
		Sup::Controls::DecodePicture(Sup::Controls::LocalUri(p.photo), PhotoPixels(), [weak](ImageSource^ image)
		{
			CallScreenPage^ page = weak.Resolve<CallScreenPage>();
			if (page != nullptr && image != nullptr)
			{
				page->Photo->Source = image;
			}
		});
	});
	Update();
}

void CallScreenPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	(void) e;
	AppHost &host = AppHost::Current();
	host.Calls().Unsubscribe(_callSub);
	host.Calls().Video().AttachPreview(nullptr);
	host.Client().UnsubscribeProfile(_profileSub);
	sup::data::cancelJob(_job);
	_tick->Stop();
	_leaveTimer->Stop();
	_barsTimer->Stop();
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
	if (v.screen != sup::data::CallScreen::Ended && _ended)
	{
		// A new call while this page still showed the last one's end.
		_ended = false;
		_leaveTimer->Stop();
		EndCallButton->IsEnabled = true;
	}
	IncomingButtons->Visibility = v.screen == sup::data::CallScreen::Incoming ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	InCallButtons->Visibility = v.screen == sup::data::CallScreen::InCall ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	StateBlock->Text = v.labelKey.empty() ? Utf16(v.duration)
		: AppHost::Current().Localizer().Get(Utf16(v.labelKey));
	const bool idKnown = !s->callId.empty();
	AnswerButton->IsEnabled = idKnown;
	IgnoreButton->IsEnabled = idKnown;
	TextReplyButton->IsEnabled = idKnown;
	MuteButton->IsEnabled = idKnown;
	_muted = s->muted;
	SetToggle(MuteFace, _muted);
	_speaker = AppHost::Current().Calls().Speaker();
	SetToggle(SpeakerFace, _speaker);
	UpdateVideo(*s);
	Ring(v.ringtone);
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
	if (v.screen == sup::data::CallScreen::Ended && !_ended)
	{
		_ended = true;
		if (_picker != nullptr)
		{
			_picker->Hide();
		}
		EndTone->Play();
		_leaveTimer->Start();
	}
}

void CallScreenPage::UpdateVideo(const sup::wire::CallState &s)
{
	using Windows::UI::Xaml::Visibility;
	CallService &calls = AppHost::Current().Calls();
	Localizer &loc = AppHost::Current().Localizer();
	const bool live = s.phase != sup::wire::CallPhase::Ended;
	const bool active = s.phase == sup::wire::CallPhase::Active;

	// The peer's picture, upright, over the photo.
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
	StagePhoto->Source = Photo->Source;  // the stage's picture while the peer sends none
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

	// Ours: the preview, the camera button in the speaker's place, camera on / off.
	Preview->Visibility = live && s.sendingVideo ? Visibility::Visible : Visibility::Collapsed;
	SpeakerButton->Visibility = s.sendingVideo ? Visibility::Collapsed : Visibility::Visible;
	SwitchCameraButton->Visibility = s.sendingVideo ? Visibility::Visible : Visibility::Collapsed;
	VideoButton->IsEnabled = !s.callId.empty() && (active || s.phase == sup::wire::CallPhase::Connecting);
	String^ videoKey = s.sendingVideo ? L"CallScreenButtonVideoOff" : s.video ? L"CallScreenButtonVideoOn" : L"MediaVideo";
	VideoText->Text = loc.Get(videoKey);
	BarVideoText->Text = loc.GetLower(videoKey);
	VideoSlash->Visibility = s.sendingVideo ? Visibility::Visible : Visibility::Collapsed;

	// The peer asks to make it video: its buttons over the in-call ones, its
	// words in the state line.
	const bool asked = active && s.upgradeRequested;
	UpgradeButtons->Visibility = asked ? Visibility::Visible : Visibility::Collapsed;
	if (asked)
	{
		InCallButtons->Visibility = Visibility::Collapsed;
		StateBlock->Text = loc.Format(L"CallPeerRequestedUpgrade", NameBlock->Text);
	}

	// The video mode's bars: the same call, the same buttons in small.
	Brush^ accent = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneAccentBrush"));
	Brush^ clear = ref new SolidColorBrush(Windows::UI::Colors::Transparent);
	BarName->Text = NameBlock->Text;
	BarState->Text = StateBlock->Text;
	BarSpeaker->Visibility = SpeakerButton->Visibility;
	BarSwitchCamera->Visibility = SwitchCameraButton->Visibility;
	BarSpeakerRing->Fill = _speaker ? accent : clear;
	BarMuteRing->Fill = _muted ? accent : clear;
	BarMute->IsEnabled = MuteButton->IsEnabled;
	BarVideo->IsEnabled = VideoButton->IsEnabled;
	BarVideoSlash->Visibility = VideoSlash->Visibility;
	BarEnd->IsEnabled = EndCallButton->IsEnabled;

	SetVideoMode(live && (s.sendingVideo || s.peerVideo));
}

namespace
{
	// One part of a move: target.path to `to` in ms, eased as the phone's own.
	void Animate(Windows::UI::Xaml::Media::Animation::Storyboard^ board, DependencyObject^ target, String^ path,
		double to, int ms)
	{
		using namespace Windows::UI::Xaml::Media::Animation;
		auto a = ref new DoubleAnimation();
		a->To = to;
		TimeSpan t;
		t.Duration = static_cast<int64_t>(ms) * 10000;
		a->Duration = DurationHelper::FromTimeSpan(t);
		auto ease = ref new ExponentialEase();
		ease->EasingMode = EasingMode::EaseInOut;
		ease->Exponent = 6;
		a->EasingFunction = ease;
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, path);
		board->Children->Append(a);
	}
}

namespace
{
	using namespace Windows::UI::Xaml::Media::Animation;

	TimeSpan MsSpan(int ms)
	{
		TimeSpan t;
		t.Duration = ms * 10000LL;
		return t;
	}

	EasingFunctionBase^ Quad(EasingMode mode)
	{
		auto e = ref new QuadraticEase();
		e->EasingMode = mode;
		return e;
	}

	// A part falling onto the seam from `from` and bouncing off it twice,
	// small (16 then 5, away from the seam: sign of from).
	void Fall(Storyboard^ board, DependencyObject^ target, double from)
	{
		const double away = from < 0 ? -1 : 1;
		const struct { int ms; double y; EasingMode mode; } keys[] = {
			{ 0, from, EasingMode::EaseIn }, { 420, 0, EasingMode::EaseIn }, { 530, 16 * away, EasingMode::EaseOut },
			{ 640, 0, EasingMode::EaseIn }, { 720, 5 * away, EasingMode::EaseOut }, { 800, 0, EasingMode::EaseIn }
		};
		auto a = ref new DoubleAnimationUsingKeyFrames();
		for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
		{
			auto key = ref new EasingDoubleKeyFrame();
			key->KeyTime = KeyTimeHelper::FromTimeSpan(MsSpan(keys[i].ms));
			key->Value = keys[i].y;
			key->EasingFunction = Quad(keys[i].mode);
			a->KeyFrames->Append(key);
		}
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, L"Y");
		board->Children->Append(a);
	}

	void Ease(Storyboard^ board, DependencyObject^ target, String^ path, double to, int ms, EasingMode mode)
	{
		auto a = ref new DoubleAnimation();
		a->To = to;
		a->Duration = DurationHelper::FromTimeSpan(MsSpan(ms));
		auto e = ref new ExponentialEase();
		e->EasingMode = mode;
		e->Exponent = 4;
		a->EasingFunction = e;
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, path);
		board->Children->Append(a);
	}

	const double kRecede = 0.9, kDim = 0.7;  // the page under the call
}

// No new page to the eye (App::Seamless): the page the call came over, as a
// picture, recedes and dims; the picture part falls from above and the
// buttons rise from below onto it, bouncing off each other twice, small.
// Each time the page comes (it is not cached: back from the chat too).
void CallScreenPage::Arrive()
{
	if (_arrived)
	{
		return;
	}
	_arrived = true;
	double h = Root->ActualHeight;
	if (h <= 0)
	{
		h = Window::Current->Bounds.Height;
	}
	Windows::UI::Xaml::Media::ImageSource^ under = App::TakeBackdrop();
	auto board = ref new Storyboard();
	if (under != nullptr)
	{
		Backdrop->Source = under;
		Backdrop->Stretch = Windows::UI::Xaml::Media::Stretch::Fill;
		Backdrop->Width = Root->ActualWidth;
		Backdrop->Height = Root->ActualHeight;
		Ease(board, BackdropMove, L"ScaleX", kRecede, 450, EasingMode::EaseOut);
		Ease(board, BackdropMove, L"ScaleY", kRecede, 450, EasingMode::EaseOut);
		Ease(board, Dim, L"Opacity", kDim, 450, EasingMode::EaseOut);
	}
	Fall(board, TopMove, -h);
	Fall(board, BottomMove, h);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, board](Object^, Object^)
	{
		board->Stop();
		if (CallScreenPage^ self = weak.Resolve<CallScreenPage>())
		{
			self->BackdropMove->ScaleX = kRecede;
			self->BackdropMove->ScaleY = kRecede;
			self->Dim->Opacity = self->Backdrop->Source != nullptr ? kDim : 0;
		}
	});
	board->Begin();
}

void CallScreenPage::SetVideoMode(bool on)
{
	if (on == _videoMode)
	{
		return;
	}
	_videoMode = on;
	using Windows::UI::Xaml::Visibility;
	double h = Root->ActualHeight;
	if (h <= 0)
	{
		h = Window::Current->Bounds.Height;
	}
	const double seam = 444;  // the picture part's height: the buttons are under it
	Stage->Visibility = Visibility::Visible;
	Top->IsHitTestVisible = !on;
	Bottom->IsHitTestVisible = !on;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	Animate(board, TopMove, L"Y", on ? -(seam + 32) : 0, 500);
	Animate(board, BottomMove, L"Y", on ? h - seam + 32 : 0, 500);
	// The stage comes forward from afar: full size, at 0.8 and faded out.
	Animate(board, StageScale, L"ScaleX", on ? 1 : 0.8, 500);
	Animate(board, StageScale, L"ScaleY", on ? 1 : 0.8, 500);
	Animate(board, Stage, L"Opacity", on ? 1 : 0, 500);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, on](Object^, Object^)
	{
		CallScreenPage^ self = weak.Resolve<CallScreenPage>();
		if (self != nullptr && !on && !self->_videoMode)
		{
			self->Stage->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
	});
	board->Begin();
	if (on)
	{
		ShowBars(true);
	}
	else
	{
		_barsTimer->Stop();
	}
}

void CallScreenPage::ShowBars(bool show)
{
	_barsShown = show;
	BottomBar->IsHitTestVisible = show;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	// Hidden is out of sight and faded out: moved by its own height alone the
	// top bar lay under the see-through status bar and showed there (Lumia 930).
	Animate(board, TopBarMove, L"Y", show ? 0 : -TopBar->ActualHeight - 64, 300);
	Animate(board, BottomBarMove, L"Y", show ? 0 : BottomBar->ActualHeight + 64, 300);
	Animate(board, TopBar, L"Opacity", show ? 1 : 0, 300);
	Animate(board, BottomBar, L"Opacity", show ? 1 : 0, 300);
	board->Begin();
	_barsTimer->Stop();
	if (show && _videoMode)
	{
		_barsTimer->Start();
	}
}

void CallScreenPage::KeepBars()
{
	if (_videoMode)
	{
		ShowBars(true);  // a tap on a bar's button: they stay another 4 s
	}
}

void CallScreenPage::OnStageTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ShowBars(!_barsShown);
}

void CallScreenPage::LoadPeer(const std::string &jid)
{
	_peer = jid;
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
			}
			if (!h.avatarPath.empty() && self->Photo->Source != nullptr)
			{
				Sup::Controls::DecodePicture(Sup::Controls::LocalUri(h.avatarPath), PhotoPixels(), [weak](ImageSource^ image)
				{
					CallScreenPage^ page = weak.Resolve<CallScreenPage>();
					if (page != nullptr && image != nullptr)
					{
						page->Photo->Source = image;  // the small one until the Profile's arrives
					}
				});
			}
		};
	}, std::function<void()>());
}

void CallScreenPage::Ring(bool on)
{
	if (on == _ringing)
	{
		return;
	}
	_ringing = on;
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

void CallScreenPage::SetToggle(Grid^ face, bool on)
{
	// Off: the dark theme's chrome, fixed - the page is always dark, and a
	// lookup gives the app's theme (light chrome in the light one).
	face->Background = on ? safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneAccentBrush"))
		: ref new SolidColorBrush(Windows::UI::ColorHelper::FromArgb(0xFF, 0x1F, 0x1F, 0x1F));
}

void CallScreenPage::Leave()
{
	if (Frame == nullptr)
	{
		return;
	}
	if (Frame->Content != this)
	{
		// Left for the chat: this page goes from the back stack instead.
		for (unsigned i = Frame->BackStack->Size; i-- > 0;)
		{
			if (Frame->BackStack->GetAt(i)->SourcePageType.Name == CallScreenPage::typeid->FullName)
			{
				Frame->BackStack->RemoveAt(i);
			}
		}
		return;
	}
	// The two parts slide apart out of the screen and the page under comes
	// back up and light, then the frame goes back to it - to the eye no step.
	if (!_leaving)
	{
		_leaving = true;
		double h = Root->ActualHeight;
		if (h <= 0)
		{
			h = Window::Current->Bounds.Height;
		}
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		if (!_videoMode)
		{
			Ease(board, TopMove, L"Y", -h, 400, Windows::UI::Xaml::Media::Animation::EasingMode::EaseIn);
			Ease(board, BottomMove, L"Y", h, 400, Windows::UI::Xaml::Media::Animation::EasingMode::EaseIn);
		}
		else
		{
			Ease(board, Stage, L"Opacity", 0, 300, Windows::UI::Xaml::Media::Animation::EasingMode::EaseIn);
		}
		Ease(board, BackdropMove, L"ScaleX", 1, 400, Windows::UI::Xaml::Media::Animation::EasingMode::EaseInOut);
		Ease(board, BackdropMove, L"ScaleY", 1, 400, Windows::UI::Xaml::Media::Animation::EasingMode::EaseInOut);
		Ease(board, Dim, L"Opacity", 0, 400, Windows::UI::Xaml::Media::Animation::EasingMode::EaseInOut);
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
	if (Frame == nullptr || Frame->Content != this)
	{
		return;
	}
	if (Frame->CanGoBack)
	{
		App::GoBackQuietly();
	}
	else
	{
		Frame->Navigate(MainPage::typeid);
	}
}

void CallScreenPage::OnAnswer(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AnswerButton->IsEnabled = false;
	IgnoreButton->IsEnabled = false;
	AppHost::Current().Calls().Answer();
}

void CallScreenPage::OnIgnore(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AnswerButton->IsEnabled = false;
	IgnoreButton->IsEnabled = false;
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
		if (self == nullptr || self->_ended)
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
			self->Frame->Navigate(ChatPage::typeid, Utf16(jid));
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
		SetToggle(SpeakerFace, _speaker);
		BarSpeakerRing->Fill = _speaker ? SpeakerFace->Background : ref new SolidColorBrush(Windows::UI::Colors::Transparent);
	}
	KeepBars();
}

void CallScreenPage::OnMute(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_muted = !_muted;
	SetToggle(MuteFace, _muted);
	BarMuteRing->Fill = _muted ? MuteFace->Background : ref new SolidColorBrush(Windows::UI::Colors::Transparent);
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
	EndCallButton->IsEnabled = false;
	AppHost::Current().Calls().Hangup();
}
