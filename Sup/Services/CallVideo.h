//
// CallVideo.h
// A call's video (voip plan V3, spec §3.6, §4.4): the camera to the core as
// H.264, and the peer's H.264 to the screen.
//
// Ours: MediaCapture records into a media sink of our own
// (StartRecordToCustomSinkAsync) - the phone's hardware encoder does the H.264,
// and the sink hands each access unit over as baileys wants it (Data/annexb:
// Annex B, SPS/PPS before an IDR) through the media channel. WinRT 8.1 has no
// way to ask that encoder for an IDR, so a keyframe request restarts the
// recording (a new encoder starts with one) - at most once in 2 s; a request
// in those 2 s waits for them rather than being dropped, since baileys asks
// once and sends nothing until an IDR comes (seen on the Lumia 930: no
// picture at the peer). The frames are the sensor's, landscape: the peer
// turns them by the orientation we tell it (SetCallOrientation), in 2.18's
// sense - a value of n is turned n quarter turns counterclockwise
// (CallScreenViewModel.VideoOrientationToDegrees: 90 -> -90, 270 -> +90) -
// so 3 for the back camera held upright, 1 for the front one. The preview is
// turned here by MediaCapture, and the front one mirrored, as every phone
// shows a selfie. The preview stops before its element lets go of it: the
// other order failed every stop with E_INVALIDARG.
//
// Theirs: a MediaStreamSource with H.264 in a MediaElement (RealTimePlayback).
// The decoder wants the picture's size before the first sample, so the source
// is made on the first keyframe, from its SPS. Frames wait in a short queue;
// a full queue drops all and waits for the next keyframe (baileys asks the peer
// for one when a picture breaks). Each picture says how to turn it upright.
//
// The sink's media type is the profile's video properties as they are (they
// are Media Foundation's attributes): a type made by hand left the encoder
// without what it needed - recording "started" and no sample ever came
// (Lumia 930). Each step of the sink is logged, so the next failure says where.
//
// Our camera's steps are Data/cameraflow's state machine (CameraFlow: open,
// record, restart for an IDR, close - a stop or a switch deferred while a step
// is in flight; host-tested): this class is its ports over MediaCapture, and
// every transition is a "hsm camera:" line in the log. StartCamera / StopCamera
// only tell it what is wanted, once per change.
//
// Threads. Start/Stop and the getters are the UI thread's and never wait:
// MediaCapture's steps end in Completed handlers with their HRESULT, not in
// tasks - a failed task throws, and the debugger stopped at every camera stop
// (StopRecordAsync answered E_INVALIDARG). The sink runs on Media Foundation's
// threads, OnMedia on the core's media thread, the source's SampleRequested on
// the decoder's: what they share sits in sessions under a lock, so a late
// sample after Stop finds a stopped session. Failures are logged as
// "CallVideo: ..." lines in CallAudio's log (the self-test shows them); a
// camera that does not open leaves the call as a voice call.
//

#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "Data\cameraflow.h"
#include "Services\InProcCoreLink.h"

namespace Sup
{
	namespace Services
	{
		class CallVideo : private sup::data::CameraPorts
		{
		public:
			explicit CallVideo(InProcCoreLink &link);
			~CallVideo();

			// UI thread. Our camera for this call (front: the selfie one).
			void StartCamera(const std::string &callId, bool front);
			void StopCamera();
			bool CameraStarted() const { return _wanted; }
			bool Front() const { return _front; }
			// Our orientation for the peer (SetCallOrientation, 2.18's sense: see above).
			int CameraTurns() const { return _front ? 1 : 3; }
			// The preview goes into this element while the camera runs; nullptr: none.
			void AttachPreview(Windows::UI::Xaml::Controls::CaptureElement^ element);

			// UI thread. The peer's video of this call is taken from now on.
			void StartRemote(const std::string &callId);
			void StopRemote();
			// nullptr until the first keyframe came; a new one after StartRemote.
			Windows::Media::Core::MediaStreamSource^ RemoteSource() const { return _remoteSource; }
			// The peer's pictures' orientation (2.18's sense), 0 when they carry none.
			int RemoteTurns() const;

			// UI thread, after RemoteSource or RemoteTurns changed.
			void SetChanged(std::function<void()> fn) { _changed = fn; }

			// The core's media thread: VIDEO frames and KEYFRAME requests.
			void OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len, unsigned arg);

			struct Camera;
			struct Remote;

		private:
			CallVideo(const CallVideo &);
			CallVideo &operator=(const CallVideo &);

			void OpenRemote(std::shared_ptr<Remote> remote, int width, int height);

			// sup::data::CameraPorts: CameraFlow's steps over MediaCapture.
			virtual void open(const std::string &callId, bool front) override;
			virtual void startRecord() override;
			virtual void stopRecord() override;
			virtual bool startPreview() override;
			virtual void stopPreview() override;
			virtual void detachPreview() override;
			virtual void release() override;
			virtual bool keyWanted() override;
			virtual uint64_t nowMs() override;

			InProcCoreLink &_link;
			sup::data::CameraFlow _flow;
			bool _wanted;                             // StartCamera's, until StopCamera
			std::string _wantedCall;
			bool _front;
			std::shared_ptr<Camera> _camera;          // UI thread: the open one (CameraFlow's Opening to Off)
			Windows::UI::Xaml::Controls::CaptureElement^ _shownIn;  // the element the preview runs in
			std::shared_ptr<Remote> _remote;          // UI thread
			std::shared_ptr<Camera> _mediaCamera;     // the media thread's view of _camera
			std::shared_ptr<Remote> _mediaRemote;     // and of _remote
			std::mutex _mediaLock;                    // held only to copy or swap the two above
			Windows::Media::Core::MediaStreamSource^ _remoteSource;
			Windows::UI::Xaml::Controls::CaptureElement^ _preview;
			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			std::function<void()> _changed;
		};
	}
}
