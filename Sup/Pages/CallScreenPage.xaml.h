//
// CallScreenPage.xaml.h
// 2.16's call screen (voip plan V2): shows CallService's call as
// Data/callview says and hands the taps back to it. It owns no call: an
// incoming one brings it up (CallService's show hook, App), Place brings it up
// for an outgoing one, and when the call has ended it shows "ended" for two
// seconds, plays end_call.wav and goes back to the page it covered.
//
// Back: nothing while a call rings or runs - with no banner yet (V4) a call
// left here could not be found again - and back at once once it ended.
// "Reply with a message" is 2.16's picker: two canned texts sent before the
// call is declined, or "type a message", which declines and opens the chat
// (this page then leaves the back stack instead of going back).
//
// Video (voip plan V3): CallService's CallVideo gives the peer's source (set
// on the MediaElement once it exists) and how to turn it; our preview goes
// into the CaptureElement while the page is shown. While either side sends
// video the page is in its video mode (CallScreenPage.xaml says how it
// looks): SetVideoMode plays the parts apart or back together, ShowBars the
// see-through bars in or out (a tap, or 4 s without one).
//
// The name and the small picture come from sup.db (readChatHeader on the
// Reader's thread), the full picture from the core's Profile, as the contact
// page gets it. UI thread only.
//

#pragma once

#include "Pages\CallScreenPage.g.h"
#include "Data\reader.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Pages
	{
		public ref class CallScreenPage sealed
		{
		public:
			CallScreenPage();

		protected:
			virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;
			virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs^ e) override;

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
			void UpdateVideo(const sup::wire::CallState &s);
			void SetVideoMode(bool on);
			void ShowBars(bool show);
			void KeepBars();
			void LoadPeer(const std::string &jid);
			void Ring(bool on);
			void Leave();
			void Arrive();
			void GoAway();  // the frame back (or to the main page)
			void SetToggle(Windows::UI::Xaml::Controls::Grid^ face, bool on);

			int _callSub;
			int _profileSub;
			Windows::Foundation::EventRegistrationToken _backToken;
			bool _attached;
			std::string _peer;
			bool _ended;
			bool _ringing;
			bool _speaker;
			bool _muted;
			bool _videoMode;
			bool _arrived;    // the parts fell in once
			bool _leaving;    // they are sliding out
			bool _barsShown;
			Windows::UI::Xaml::DispatcherTimer^ _barsTimer;  // the bars go after 4 s without a tap
			Windows::Media::Core::MediaStreamSource^ _remoteSource;  // the one set on RemoteVideo
			sup::data::JobToken _job;
			Windows::UI::Xaml::DispatcherTimer^ _tick;   // the duration, every second while Active
			Windows::UI::Xaml::DispatcherTimer^ _vibe;   // 1 s of vibration every 2 s while ringing
			Windows::UI::Xaml::DispatcherTimer^ _leaveTimer;  // 2 s after the end
			Windows::UI::Xaml::Controls::ListPickerFlyout^ _picker;
		};
	}
}
