//
// CallScreenPage.xaml.h
// The call screen on the wizard's living background (M5 spec,
// docs/superpowers/specs/2026-11-17-m5-call-screen-design.md; voip plan V2
// for what it does): shows CallService's call as Data/callview says and hands
// the taps back to it. It owns no call: an incoming one brings it up
// (CallService's show hook, App), Place brings it up for an outgoing one, and
// when the call has ended it shows "ended" for two seconds, plays end_call.wav
// and goes back to the page it covered. A layer over the live page
// (Controls/Overlay), not a page of the frame's: that page recedes and dims
// under it (Overlay::Pages) and is not drawn while the noise covers it whole;
// as the call goes it slides down and the page comes back up and light. As a
// page it came over a picture of the one it left (App::Seamless), a little
// smaller and higher than that page stood - the chat shrank under the call.
//
// Back: nothing while a call rings; while it runs the page under comes back
// and the banner leads here again (InAppBanner); back at once once it ended.
// These modes - ringing, voice, video with its controls going after 3 s,
// ended for 2 s, leaving - are Data/screenflow's state machine (ScreenFlow,
// host-tested); the page is its ports (Ring, ShowControls, EndLook, Leave,
// BackUnder) and tells it the call's face on every Update.
// "Reply with a message" is 2.16's picker: two canned texts sent before the
// call is declined, or "type a message", which declines and opens the chat
// (the frame going there takes the layer off).
//
// The background's palette: callview's tint - Sup's emerald, red, or the
// peer's picture's (Data/callpalette over its pixels, decoded off the UI
// thread from the small picture in sup.db and then the Profile's), kept
// for this peer only: a picture that comes after the call ended or for
// another peer is dropped.
//
// Video (voip plan V3; the look M5's): CallService's CallVideo gives the
// peer's source (set on the MediaElement once it exists) and how to turn it;
// our preview goes into the CaptureElement while the page is shown. While
// the peer's picture shows, the noise stops drawing under it and the
// controls hide after 3 s without a tap (ScreenFlow's Bars). Our camera's window
// is dragged by its manipulation events and placed by Data/selfwindow:
// _selfStick says which sides hold it; every change of the room (controls in
// or out, the note above them, the head over it, a new size) moves it by
// that. Let go, it glides on at the throw's speed and stops without a bounce
// (selfGlide as key frames, one a frame: no easing function starts at a speed).
//
// The name and the small picture come from sup.db (readChatHeader on the
// Reader's thread), the full picture from the core's Profile, as the contact
// page gets it. UI thread only.
//

#pragma once

#include <memory>

#include "Pages\CallScreenPage.g.h"
#include "Data\callview.h"
#include "Data\reader.h"
#include "Data\screenflow.h"
#include "Data\selfwindow.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Pages
	{
		public ref class CallScreenPage sealed
		{
		public:
			CallScreenPage();

		internal:
			// Over the page on screen, unless the call screen is up already.
			static void Show();
			static bool Shown();

			// ScreenFlow's ports.
			void Ring(bool on);
			void ShowControls(bool show);
			void EndLook(bool ended);
			void Leave();
			void BackUnder();

		private:
			void OnAnswer(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnIgnore(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnTextReply(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSpeaker(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnMute(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnEndCall(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnVideo(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnSwitchCamera(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnUpgradeConfirm(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnUpgradeDeny(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnStageTapped(Platform::Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e);

			void Update();
			bool UpdateVideo(const sup::wire::CallState &s, const sup::data::CallView &v);  // true: the peer's picture shows
			void ShowRow(Windows::UI::Xaml::UIElement^ row);
			void KeepBars();
			void ApplyTint(sup::data::CallTint tint);
			void LoadPalette(Platform::String^ uri);
			// To where _selfStick holds it; a free axis aims at aim (where a throw
			// would carry it). ms: the glide (0: at once).
			// animate: it glides there (at vx, vy px per ms: a throw); else it is put there.
			void PlaceSelf(bool animate, double aimX, double aimY, double vx = 0, double vy = 0);
			void StopSelf();  // a glide stopped where it has got to
			sup::data::SelfRoom SelfRoomNow();
			void LoadPeer(const std::string &jid);
			void Arrive();
			void Attach();  // what OnNavigatedTo did: the call, the preview, the profile
			void Gone();    // the layer taken off: what OnNavigatedFrom did
			void GoAway();  // the layer off
			void SetTile(Windows::UI::Xaml::Controls::Button^ tile, bool on);

			int _callSub;
			int _profileSub;
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _attached;
			std::string _peer;
			std::shared_ptr<sup::data::ScreenPorts> _ports;
			std::shared_ptr<sup::data::ScreenFlow> _flow;
			bool _speaker;
			bool _muted;
			bool _overVideo;  // the peer's picture shows: tiles darker, the noise covered
			bool _arrived;    // the parts came in once
			bool _tinted;     // a palette was set on this page: the next ones cross-fade
			sup::data::CallTint _tint;
			bool _hasPhotoPalette;
			uint32_t _photoPalette[4];
			sup::data::SelfStick _selfStick;
			Windows::UI::Xaml::UIElement^ _row;  // the row of tiles shown
			Windows::UI::Xaml::Media::Animation::Storyboard^ _selfBoard;
			sup::data::SelfGlide _selfGlide;  // _selfBoard's way, begun at _selfGlideStart (GetTickCount64)
			ULONGLONG _selfGlideStart;
			Windows::Media::Core::MediaStreamSource^ _remoteSource;  // the one set on RemoteVideo
			sup::data::JobToken _job;
			Windows::UI::Xaml::DispatcherTimer^ _tick;   // the duration, every second while Active
			Windows::UI::Xaml::DispatcherTimer^ _vibe;   // 1 s of vibration every 2 s while ringing
			Windows::UI::Xaml::Controls::ListPickerFlyout^ _picker;
		};
	}
}
