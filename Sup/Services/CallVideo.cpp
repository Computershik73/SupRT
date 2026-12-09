//
// CallVideo.cpp
//

#include "pch.h"
#include "Services\CallVideo.h"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <robuffer.h>
#include <windows.media.h>
#include <wrl\implements.h>

#include <deque>
#include <vector>

#include "Data\annexb.h"
#include "Services\CallAudio.h"
#include "Services\UiScheduler.h"
#include "sup_core.h"

using namespace Sup::Services;

using namespace Microsoft::WRL;
using namespace Platform;
using namespace Windows::Devices::Enumeration;
using namespace Windows::Foundation;
using namespace Windows::Media::Capture;
using namespace Windows::Media::Core;
using namespace Windows::Media::MediaProperties;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Core;

namespace
{
	// What we send. Kept low: baileys queues what its SCTP link to the relay
	// cannot pass yet, up to 4 MiB with no lifetime, and we do not adapt as
	// WhatsApp does (it sent us 320x180) - VGA at 30 fps put the peer a minute
	// behind (Lumia 930). The record stream nearest this size, then this rate.
	const unsigned kWidth = 320, kHeight = 240;
	const unsigned kFps = 15;
	const unsigned kBitrate = 250000;             // bit/s
	const size_t kRemoteQueue = 8;                // the peer's frames waiting for the decoder

	void Note(const char *what, HRESULT hr)
	{
		char line[160];
		sprintf_s(line, "CallVideo: %s (0x%08X)", what, static_cast<unsigned>(hr));
		CallAudio::Note(line);
	}

	// timeHns: the sample's presentation time, -1 when it has none.
	typedef std::function<void(const BYTE *data, DWORD size, bool cleanPoint, LONGLONG timeHns, LONGLONG durationHns,
		const std::vector<uint8_t> &sequenceHeader)> SampleFn;

	// One encoded stream into SampleFn: IMFStreamSink with its event queue and
	// media type handler. It takes any H.264 type the encoder sets.
	class StreamSink : public RuntimeClass<RuntimeClassFlags<ClassicCom>, ChainInterfaces<IMFStreamSink, IMFMediaEventGenerator>,
		IMFMediaTypeHandler, FtmBase>
	{
	public:
		HRESULT RuntimeClassInitialize(IMFMediaSink *parent, IMFMediaType *type, SampleFn fn)
		{
			_parent = parent;
			_type = type;
			_fn = fn;
			return MFCreateEventQueue(&_queue);
		}

		// IMFMediaEventGenerator
		IFACEMETHODIMP GetEvent(DWORD flags, IMFMediaEvent **event)
		{
			ComPtr<IMFMediaEventQueue> q = Queue();
			return q ? q->GetEvent(flags, event) : MF_E_SHUTDOWN;
		}
		IFACEMETHODIMP BeginGetEvent(IMFAsyncCallback *callback, IUnknown *state)
		{
			ComPtr<IMFMediaEventQueue> q = Queue();
			return q ? q->BeginGetEvent(callback, state) : MF_E_SHUTDOWN;
		}
		IFACEMETHODIMP EndGetEvent(IMFAsyncResult *result, IMFMediaEvent **event)
		{
			ComPtr<IMFMediaEventQueue> q = Queue();
			return q ? q->EndGetEvent(result, event) : MF_E_SHUTDOWN;
		}
		IFACEMETHODIMP QueueEvent(MediaEventType type, REFGUID ext, HRESULT status, const PROPVARIANT *value)
		{
			ComPtr<IMFMediaEventQueue> q = Queue();
			return q ? q->QueueEventParamVar(type, ext, status, value) : MF_E_SHUTDOWN;
		}

		// IMFStreamSink
		IFACEMETHODIMP GetMediaSink(IMFMediaSink **sink)
		{
			if (sink == nullptr)
			{
				return E_POINTER;
			}
			*sink = _parent;
			_parent->AddRef();
			return S_OK;
		}
		IFACEMETHODIMP GetIdentifier(DWORD *id)
		{
			*id = 0;
			return S_OK;
		}
		IFACEMETHODIMP GetMediaTypeHandler(IMFMediaTypeHandler **handler)
		{
			return QueryInterface(IID_PPV_ARGS(handler));
		}
		IFACEMETHODIMP ProcessSample(IMFSample *sample)
		{
			ComPtr<IMFMediaBuffer> buffer;
			HRESULT hr = sample->ConvertToContiguousBuffer(&buffer);
			if (SUCCEEDED(hr))
			{
				BYTE *data = nullptr;
				DWORD size = 0;
				hr = buffer->Lock(&data, nullptr, &size);
				if (SUCCEEDED(hr))
				{
					UINT32 clean = 0;
					sample->GetUINT32(MFSampleExtension_CleanPoint, &clean);
					LONGLONG time = -1, duration = 0;
					if (FAILED(sample->GetSampleTime(&time)))
					{
						time = -1;
					}
					sample->GetSampleDuration(&duration);
					_fn(data, size, clean != 0, time, duration, SequenceHeader());
					buffer->Unlock();
				}
			}
			if (FAILED(hr))
			{
				Note("a sample could not be read", hr);
			}
			return QueueEvent(MEStreamSinkRequestSample, GUID_NULL, S_OK, nullptr);
		}
		IFACEMETHODIMP PlaceMarker(MFSTREAMSINK_MARKER_TYPE type, const PROPVARIANT *marker, const PROPVARIANT *context)
		{
			(void) marker;
			Note("sink marker", static_cast<HRESULT>(type));
			return QueueEvent(MEStreamSinkMarker, GUID_NULL, S_OK, context);
		}
		IFACEMETHODIMP Flush()
		{
			return S_OK;
		}

		// IMFMediaTypeHandler
		IFACEMETHODIMP IsMediaTypeSupported(IMFMediaType *type, IMFMediaType **closest)
		{
			if (closest != nullptr)
			{
				*closest = nullptr;
			}
			GUID major = GUID_NULL, sub = GUID_NULL;
			type->GetGUID(MF_MT_MAJOR_TYPE, &major);
			type->GetGUID(MF_MT_SUBTYPE, &sub);
			if (major == MFMediaType_Video && sub == MFVideoFormat_H264)
			{
				return S_OK;
			}
			char line[96];
			sprintf_s(line, "CallVideo: sink refused a type, subtype %08X", static_cast<unsigned>(sub.Data1));
			CallAudio::Note(line);
			return MF_E_INVALIDMEDIATYPE;
		}
		IFACEMETHODIMP GetMediaTypeCount(DWORD *count)
		{
			*count = 1;
			return S_OK;
		}
		IFACEMETHODIMP GetMediaTypeByIndex(DWORD index, IMFMediaType **type)
		{
			if (index != 0)
			{
				return MF_E_NO_MORE_TYPES;
			}
			return GetCurrentMediaType(type);
		}
		IFACEMETHODIMP SetCurrentMediaType(IMFMediaType *type)
		{
			HRESULT hr = IsMediaTypeSupported(type, nullptr);
			UINT32 w = 0, h = 0;
			MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
			char line[96];
			sprintf_s(line, "CallVideo: sink type set %ux%u", w, h);
			Note(line, hr);
			if (SUCCEEDED(hr))
			{
				std::lock_guard<std::mutex> hold(_lock);
				_type = type;
			}
			return hr;
		}
		IFACEMETHODIMP GetCurrentMediaType(IMFMediaType **type)
		{
			std::lock_guard<std::mutex> hold(_lock);
			*type = _type.Get();
			(*type)->AddRef();
			return S_OK;
		}
		IFACEMETHODIMP GetMajorType(GUID *major)
		{
			*major = MFMediaType_Video;
			return S_OK;
		}

		// The clock's (CaptureSink).
		void Started()
		{
			QueueEvent(MEStreamSinkStarted, GUID_NULL, S_OK, nullptr);
			QueueEvent(MEStreamSinkRequestSample, GUID_NULL, S_OK, nullptr);
		}
		void Stopped()
		{
			QueueEvent(MEStreamSinkStopped, GUID_NULL, S_OK, nullptr);
		}
		void Paused()
		{
			QueueEvent(MEStreamSinkPaused, GUID_NULL, S_OK, nullptr);
		}
		void Shutdown()
		{
			std::lock_guard<std::mutex> hold(_lock);
			if (_queue)
			{
				_queue->Shutdown();
				_queue.Reset();
			}
		}

	private:
		ComPtr<IMFMediaEventQueue> Queue()
		{
			std::lock_guard<std::mutex> hold(_lock);
			return _queue;
		}

		// The encoder's SPS/PPS when it keeps them in the media type.
		std::vector<uint8_t> SequenceHeader()
		{
			std::lock_guard<std::mutex> hold(_lock);
			std::vector<uint8_t> header;
			UINT32 size = 0;
			if (SUCCEEDED(_type->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &size)) && size > 0)
			{
				header.resize(size);
				if (FAILED(_type->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, header.data(), size, nullptr)))
				{
					header.clear();
				}
			}
			return header;
		}

		IMFMediaSink *_parent;  // owns this stream: no reference back
		std::mutex _lock;
		ComPtr<IMFMediaEventQueue> _queue;
		ComPtr<IMFMediaType> _type;
		SampleFn _fn;
	};

	// The sink MediaCapture records into: one fixed stream, rateless.
	class CaptureSink : public RuntimeClass<RuntimeClassFlags<RuntimeClassType::WinRtClassicComMix>,
		ABI::Windows::Media::IMediaExtension, IMFMediaSink, IMFClockStateSink, FtmBase>
	{
		InspectableClass(L"Sup.Services.CaptureSink", BaseTrust)

	public:
		HRESULT RuntimeClassInitialize(IMFMediaType *type, SampleFn fn)
		{
			return MakeAndInitialize<StreamSink>(&_stream, this, type, fn);
		}

		// IMediaExtension
		IFACEMETHODIMP SetProperties(ABI::Windows::Foundation::Collections::IPropertySet *)
		{
			return S_OK;
		}

		// IMFMediaSink
		IFACEMETHODIMP GetCharacteristics(DWORD *flags)
		{
			*flags = MEDIASINK_FIXED_STREAMS | MEDIASINK_RATELESS;
			return S_OK;
		}
		IFACEMETHODIMP AddStreamSink(DWORD, IMFMediaType *, IMFStreamSink **)
		{
			return MF_E_STREAMSINKS_FIXED;
		}
		IFACEMETHODIMP RemoveStreamSink(DWORD)
		{
			return MF_E_STREAMSINKS_FIXED;
		}
		IFACEMETHODIMP GetStreamSinkCount(DWORD *count)
		{
			*count = 1;
			return S_OK;
		}
		IFACEMETHODIMP GetStreamSinkByIndex(DWORD index, IMFStreamSink **stream)
		{
			if (index != 0)
			{
				return MF_E_INVALIDINDEX;
			}
			return _stream.CopyTo(stream);
		}
		IFACEMETHODIMP GetStreamSinkById(DWORD id, IMFStreamSink **stream)
		{
			if (id != 0)
			{
				return MF_E_INVALIDSTREAMNUMBER;
			}
			return _stream.CopyTo(stream);
		}
		IFACEMETHODIMP SetPresentationClock(IMFPresentationClock *clock)
		{
			std::lock_guard<std::mutex> hold(_lock);
			if (_clock)
			{
				_clock->RemoveClockStateSink(this);
			}
			_clock = clock;
			const HRESULT hr = _clock ? _clock->AddClockStateSink(this) : S_OK;
			Note(clock != nullptr ? "sink clock set" : "sink clock cleared", hr);
			return hr;
		}
		IFACEMETHODIMP GetPresentationClock(IMFPresentationClock **clock)
		{
			std::lock_guard<std::mutex> hold(_lock);
			if (!_clock)
			{
				return MF_E_NO_CLOCK;
			}
			return _clock.CopyTo(clock);
		}
		IFACEMETHODIMP Shutdown()
		{
			Note("sink shut down", S_OK);
			std::lock_guard<std::mutex> hold(_lock);
			if (_clock)
			{
				_clock->RemoveClockStateSink(this);
				_clock.Reset();
			}
			_stream->Shutdown();
			return S_OK;
		}

		// IMFClockStateSink
		IFACEMETHODIMP OnClockStart(MFTIME, LONGLONG)
		{
			Note("sink clock started", S_OK);
			_stream->Started();
			return S_OK;
		}
		IFACEMETHODIMP OnClockStop(MFTIME)
		{
			Note("sink clock stopped", S_OK);
			_stream->Stopped();
			return S_OK;
		}
		IFACEMETHODIMP OnClockPause(MFTIME)
		{
			_stream->Paused();
			return S_OK;
		}
		IFACEMETHODIMP OnClockRestart(MFTIME)
		{
			_stream->Started();
			return S_OK;
		}
		IFACEMETHODIMP OnClockSetRate(MFTIME, float)
		{
			return S_OK;
		}

	private:
		std::mutex _lock;
		ComPtr<StreamSink> _stream;
		ComPtr<IMFPresentationClock> _clock;
	};

	Windows::Media::IMediaExtension^ AsExtension(const ComPtr<CaptureSink> &sink)
	{
		ABI::Windows::Media::IMediaExtension *abi = sink.Get();
		return reinterpret_cast<Windows::Media::IMediaExtension^>(abi);
	}

	IBuffer^ MakeBuffer(const uint8_t *data, size_t size)
	{
		Buffer^ buffer = ref new Buffer(static_cast<unsigned>(size));
		buffer->Length = static_cast<unsigned>(size);
		ComPtr<IInspectable> inspectable(reinterpret_cast<IInspectable *>(buffer));
		ComPtr<IBufferByteAccess> bytes;
		if (SUCCEEDED(inspectable.As(&bytes)))
		{
			byte *p = nullptr;
			bytes->Buffer(&p);
			memcpy(p, data, size);
		}
		return buffer;
	}

	TimeSpan Ticks(int64_t hns)
	{
		TimeSpan t;
		t.Duration = hns;
		return t;
	}

	// UI thread: fn(hr) back on the UI thread when op ends. No task: a failed
	// one throws its HRESULT, and the debugger stopped at every camera stop.
	void Then(IAsyncAction^ op, std::function<void(HRESULT)> fn)
	{
		CoreDispatcher^ dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
		op->Completed = ref new AsyncActionCompletedHandler([dispatcher, fn](IAsyncAction^ a, Windows::Foundation::AsyncStatus status)
		{
			const HRESULT hr = status == Windows::Foundation::AsyncStatus::Completed ? S_OK
				: status == Windows::Foundation::AsyncStatus::Error ? static_cast<HRESULT>(a->ErrorCode.Value) : E_ABORT;
			dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([fn, hr]() { fn(hr); }));
		});
	}

	// The profile's video type as Media Foundation attributes: its Properties
	// are those attributes (MFCreateMediaTypeFromProperties does this; the
	// phone's mfplat does not export it). A type made by hand lacked what the
	// encoder needed and no sample ever came (Lumia 930).
	HRESULT TypeFromProperties(VideoEncodingProperties^ props, IMFMediaType **out)
	{
		ComPtr<IMFMediaType> type;
		HRESULT hr = MFCreateMediaType(&type);
		if (FAILED(hr))
		{
			return hr;
		}
		auto it = props->Properties->First();
		for (; it->HasCurrent; it->MoveNext())
		{
			const GUID key = it->Current->Key;
			Windows::Foundation::IPropertyValue^ v = dynamic_cast<Windows::Foundation::IPropertyValue^>(it->Current->Value);
			if (v == nullptr)
			{
				continue;
			}
			switch (v->Type)
			{
			case PropertyType::UInt32: type->SetUINT32(key, v->GetUInt32()); break;
			case PropertyType::Int32: type->SetUINT32(key, static_cast<UINT32>(v->GetInt32())); break;
			case PropertyType::UInt64: type->SetUINT64(key, v->GetUInt64()); break;
			case PropertyType::Int64: type->SetUINT64(key, static_cast<UINT64>(v->GetInt64())); break;
			case PropertyType::Double: type->SetDouble(key, v->GetDouble()); break;
			case PropertyType::Guid: type->SetGUID(key, v->GetGuid()); break;
			case PropertyType::String: type->SetString(key, v->GetString()->Data()); break;
			case PropertyType::UInt8Array:
				{
					Platform::Array<uint8>^ bytes = nullptr;
					v->GetUInt8Array(&bytes);
					if (bytes != nullptr && bytes->Length > 0)
					{
						type->SetBlob(key, bytes->Data, bytes->Length);
					}
					break;
				}
			default: break;
			}
		}
		GUID g = GUID_NULL;
		if (FAILED(type->GetGUID(MF_MT_MAJOR_TYPE, &g)))
		{
			type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		}
		if (FAILED(type->GetGUID(MF_MT_SUBTYPE, &g)))
		{
			type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		}
		*out = type.Detach();
		return S_OK;
	}
}

// What the camera's threads share. capture, profile and sink are the UI
// thread's (where it stands is CameraFlow's); the rest is under lock.
struct CallVideo::Camera
{
	std::string callId;
	bool front;
	Platform::Agile<MediaCapture^> capture;  // not agile itself: its continuations run on the thread pool
	MediaEncodingProfile^ profile;
	ComPtr<CaptureSink> sink;

	std::mutex lock;
	bool keyWanted;     // baileys waits for an IDR (it asks once per wait)
	// What went to the core, for the log: the phone shows no debugger.
	bool described;
	unsigned sent, idrs, refused;
	unsigned long long bytes, reportedBytes;
	ULONGLONG lastReport;

	Camera() : front(false), keyWanted(false), described(false), sent(0), idrs(0), refused(0), bytes(0), reportedBytes(0),
		lastReport(0) {}
};

// What the peer's video shares between the media thread, the decoder's
// SampleRequested and the UI thread.
struct CallVideo::Remote
{
	struct Frame
	{
		std::vector<uint8_t> data;
		bool key;
	};

	std::string callId;
	std::mutex lock;
	std::deque<Frame> frames;
	MediaStreamSourceSampleRequest^ request;            // waiting for a frame
	MediaStreamSourceSampleRequestDeferral^ deferral;
	bool needKey;
	bool opening;   // the UI thread was asked to make the source
	bool closed;
	int turns;
	ULONGLONG start;

	Remote() : needKey(true), opening(false), closed(false), turns(0), start(0) {}

	// Under lock: frame -> the request.
	void Give(Frame &f)
	{
		const ULONGLONG now = GetTickCount64();
		if (start == 0)
		{
			start = now;
		}
		MediaStreamSample^ sample = MediaStreamSample::CreateFromBuffer(MakeBuffer(f.data.data(), f.data.size()),
			Ticks(static_cast<int64_t>(now - start) * 10000));
		sample->KeyFrame = f.key;
		request->Sample = sample;
		deferral->Complete();
		request = nullptr;
		deferral = nullptr;
	}
};

namespace
{
	// UI thread: a new sink and a recording into it (the first, or after a
	// keyframe request: a new encoder starts with an IDR); done(hr) once it
	// started or did not.
	void Record(std::shared_ptr<CallVideo::Camera> cam, InProcCoreLink *link, std::function<void(HRESULT)> done)
	{
		const std::string callId = cam->callId;
		// A frame's duration is what moves baileys' RTP clock, and the peer plays
		// by that clock: a duration longer than the camera's real pace (the
		// encoder's nominal one, or 66 ms for none, against 30 fps; fewer frames
		// in the dark) made the peer fall behind by a minute (Lumia 930). So the
		// pace is the gap between the samples' own times; the profile's rate only
		// for the first sample.
		Windows::Media::MediaProperties::MediaRatio^ rate = cam->profile->Video->FrameRate;
		const LONGLONG nominal = rate->Numerator > 0 ? 10000000LL * rate->Denominator / rate->Numerator : 333333;
		std::shared_ptr<LONGLONG> lastTime = std::make_shared<LONGLONG>(-1);
		SampleFn onSample = [cam, link, callId, nominal, lastTime](const BYTE *data, DWORD size, bool clean, LONGLONG time,
			LONGLONG duration, const std::vector<uint8_t> &header)
		{
			// Media Foundation's thread, one sample at a time.
			LONGLONG step = duration > 0 ? duration : nominal;
			if (time >= 0 && *lastTime >= 0 && time > *lastTime && time - *lastTime < 10000000)
			{
				step = time - *lastTime;
			}
			*lastTime = time;
			std::vector<uint8_t> au;
			bool idr = false;
			const bool ok = sup::data::toSendableAccessUnit(data, size, header, au, &idr);
			const bool posted = ok && link->PostMedia(SUP_MEDIA_VIDEO, callId, au.data(), static_cast<unsigned>(au.size()),
				static_cast<unsigned>(step / 10));
			std::string line;
			{
				std::lock_guard<std::mutex> hold(cam->lock);
				if (idr)
				{
					cam->keyWanted = false;
					++cam->idrs;
				}
				++cam->sent;
				cam->bytes += au.size();
				cam->refused += posted ? 0 : 1;
				const ULONGLONG now = GetTickCount64();
				if (!cam->described)
				{
					cam->reportedBytes = cam->bytes;
					// The encoder's first unit as it came: the form and the NAL types.
					cam->described = true;
					cam->lastReport = now;
					char head[96];
					sprintf_s(head, "CallVideo: first unit %u bytes, %s, header %u bytes, clean %d, NALs",
						static_cast<unsigned>(size), sup::data::isAnnexB(data, size) ? "Annex B" : "not Annex B",
						static_cast<unsigned>(header.size()), clean ? 1 : 0);
					line = head;
					const std::vector<sup::data::Nal> nals = sup::data::annexBNals(au.data(), au.size());
					for (size_t i = 0; i < nals.size() && i < 12; ++i)
					{
						line += " " + std::to_string(nals[i].type);
					}
				}
				else if (now - cam->lastReport >= 5000)
				{
					const unsigned kbps = static_cast<unsigned>((cam->bytes - cam->reportedBytes) * 8 / (now - cam->lastReport));
					cam->lastReport = now;
					cam->reportedBytes = cam->bytes;
					char counts[160];
					sprintf_s(counts, "CallVideo: sent %u units, %u IDR, %u refused; %u kbit/s; frame %u us (encoder said %u)",
						cam->sent, cam->idrs, cam->refused, kbps, static_cast<unsigned>(step / 10),
						static_cast<unsigned>(duration / 10));
					line = counts;
				}
			}
			if (!line.empty())
			{
				CallAudio::Note(line);
			}
		};
		ComPtr<IMFMediaType> type;
		ComPtr<CaptureSink> sink;
		HRESULT hr = TypeFromProperties(cam->profile->Video, &type);
		if (SUCCEEDED(hr))
		{
			hr = MakeAndInitialize<CaptureSink>(&sink, type.Get(), onSample);
		}
		if (FAILED(hr))
		{
			Note("the sink was not made", hr);
			done(hr);
			return;
		}
		cam->sink = sink;
		Then(cam->capture->StartRecordToCustomSinkAsync(cam->profile, AsExtension(sink)), [cam, done](HRESULT started)
		{
			Note(SUCCEEDED(started) ? "recording" : "the recording did not start", started);
			{
				std::lock_guard<std::mutex> hold(cam->lock);
				cam->keyWanted = false;  // a new encoder: its first unit is an IDR
			}
			done(started);
		});
	}
}

CallVideo::CallVideo(InProcCoreLink &link)
	: _link(link), _flow(*this), _wanted(false), _front(true)
{
	_flow.setScheduler(UiScheduler());
	_flow.setTrace([](const std::string &line) { CallAudio::Note("hsm camera: " + line); });
	_flow.start();
}

CallVideo::~CallVideo()
{
}

void CallVideo::StartCamera(const std::string &callId, bool front)
{
	if (_wanted && _wantedCall == callId && _front == front)
	{
		return;  // asked already: the machine knows (Apply asks on every state)
	}
	_wanted = true;
	_wantedCall = callId;
	_front = front;
	_dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
	_flow.startCamera(callId, front);
}

void CallVideo::StopCamera()
{
	if (!_wanted)
	{
		return;
	}
	_wanted = false;
	_flow.stopCamera();
}

void CallVideo::AttachPreview(Windows::UI::Xaml::Controls::CaptureElement^ element)
{
	if (element == _preview)
	{
		return;
	}
	if (_preview != nullptr)
	{
		Windows::UI::Xaml::Controls::CaptureElement^ old = _preview;
		const bool shown = old == _shownIn;
		_flow.element(false);  // a preview in it stops before it lets go (detachPreview)
		if (!shown)
		{
			old->Source = nullptr;
		}
	}
	_preview = element;
	if (element != nullptr)
	{
		_flow.element(true);
	}
}

// ---- CameraFlow's ports. Each asynchronous step answers on the UI thread.

void CallVideo::open(const std::string &callId, bool front)
{
	std::shared_ptr<Camera> cam = std::make_shared<Camera>();
	cam->callId = callId;
	cam->front = front;
	_camera = cam;
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		_mediaCamera = cam;
	}
	CallVideo *self = this;  // lives as long as the process (CallService, AppHost)
	const Panel panel = front ? Panel::Front : Panel::Back;

	concurrency::create_task(DeviceInformation::FindAllAsync(DeviceClass::VideoCapture))
		.then([cam, panel](DeviceInformationCollection^ devices) -> concurrency::task<void>
	{
		if (devices->Size == 0)
		{
			Note("no camera", E_FAIL);
			return concurrency::task_from_result();
		}
		DeviceInformation^ chosen = devices->GetAt(0);
		for (unsigned i = 0; i < devices->Size; ++i)
		{
			DeviceInformation^ d = devices->GetAt(i);
			if (d->EnclosureLocation != nullptr && d->EnclosureLocation->Panel == panel)
			{
				chosen = d;
			}
		}
		auto settings = ref new MediaCaptureInitializationSettings();
		settings->VideoDeviceId = chosen->Id;
		settings->StreamingCaptureMode = StreamingCaptureMode::Video;
		cam->capture = ref new MediaCapture();
		return concurrency::create_task(cam->capture->InitializeAsync(settings));
	}).then([cam]() -> concurrency::task<void>
	{
		if (cam->capture == nullptr)
		{
			return concurrency::task_from_result();
		}
		// The record stream nearest VGA, landscape (the sensor's).
		Platform::Agile<Windows::Media::Devices::VideoDeviceController^> controller(cam->capture->VideoDeviceController);
		auto all = controller->GetAvailableMediaStreamProperties(MediaStreamType::VideoRecord);
		VideoEncodingProperties^ best = nullptr;
		long long bestCost = 0;
		for (unsigned i = 0; i < all->Size; ++i)
		{
			VideoEncodingProperties^ p = dynamic_cast<VideoEncodingProperties^>(all->GetAt(i));
			if (p == nullptr || p->Width < p->Height)
			{
				continue;
			}
			// The size first, then the frame rate nearest kFps.
			const long long fps = p->FrameRate->Denominator > 0 ? p->FrameRate->Numerator / p->FrameRate->Denominator : 30;
			const long long cost = std::abs(static_cast<long long>(p->Width) * p->Height - kWidth * kHeight) * 1000 +
				std::abs(fps - static_cast<long long>(kFps));
			if (best == nullptr || cost < bestCost)
			{
				best = p;
				bestCost = cost;
			}
		}
		auto profile = MediaEncodingProfile::CreateMp4(VideoEncodingQuality::Vga);
		profile->Audio = nullptr;
		profile->Container = nullptr;
		profile->Video->Bitrate = kBitrate;
		profile->Video->ProfileId = H264ProfileIds::ConstrainedBaseline;  // no B-frames: what call_bot sent
		cam->profile = profile;
		cam->capture->SetPreviewRotation(cam->front ? VideoRotation::Clockwise270Degrees : VideoRotation::Clockwise90Degrees);
		if (best == nullptr)
		{
			return concurrency::task_from_result();
		}
		profile->Video->Width = best->Width;
		profile->Video->Height = best->Height;
		profile->Video->FrameRate->Numerator = best->FrameRate->Numerator;
		profile->Video->FrameRate->Denominator = best->FrameRate->Denominator;
		char line[96];
		sprintf_s(line, "CallVideo: record stream %ux%u at %u/%u fps", best->Width, best->Height,
			best->FrameRate->Numerator, best->FrameRate->Denominator);
		CallAudio::Note(line);
		const double aspect = static_cast<double>(best->Width) / best->Height;
		return concurrency::create_task(controller->SetMediaStreamPropertiesAsync(MediaStreamType::VideoRecord, best))
			.then([controller, aspect]() -> concurrency::task<void>
		{
			// The preview stream too: left to its default, the back camera's
			// came in another shape with bars at the sides and, at times, a green
			// edge - a 1080-line frame padded to 1088 (the user's Lumia,
			// 2026-11-18). The record's shape, whole macroblocks (height a
			// multiple of 16), the size nearest what the small window shows.
			auto all = controller->GetAvailableMediaStreamProperties(MediaStreamType::VideoPreview);
			VideoEncodingProperties^ pick = nullptr;
			long long pickCost = 0;
			for (unsigned i = 0; i < all->Size; ++i)
			{
				VideoEncodingProperties^ p = dynamic_cast<VideoEncodingProperties^>(all->GetAt(i));
				if (p == nullptr || p->Width < p->Height || p->Height % 16 != 0 ||
					std::abs(static_cast<double>(p->Width) / p->Height - aspect) > 0.02)
				{
					continue;
				}
				const long long cost = std::abs(static_cast<long long>(p->Width) * p->Height - 640LL * 480);
				if (pick == nullptr || cost < pickCost)
				{
					pick = p;
					pickCost = cost;
				}
			}
			if (pick == nullptr)
			{
				return concurrency::task_from_result();
			}
			char line[96];
			sprintf_s(line, "CallVideo: preview stream %ux%u", pick->Width, pick->Height);
			CallAudio::Note(line);
			return concurrency::create_task(controller->SetMediaStreamPropertiesAsync(MediaStreamType::VideoPreview, pick))
				.then([](concurrency::task<void> t)
			{
				try
				{
					t.get();
				}
				catch (Exception^ e)
				{
					Note("the preview's size was refused", e->HResult);  // the default stays: not worth the call
				}
			});
		});
	}).then([cam, self](concurrency::task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^ e)
		{
			Note("the camera did not open", e->HResult);
			cam->capture = nullptr;
		}
		if (cam->capture == nullptr || cam->profile == nullptr)
		{
			self->_flow.openFailed();
			return;
		}
		self->_flow.opened();
	}, concurrency::task_continuation_context::use_current());
}

void CallVideo::startRecord()
{
	CallVideo *self = this;
	Record(_camera, &_link, [self](HRESULT hr) { self->_flow.recordStarted(SUCCEEDED(hr)); });
}

void CallVideo::stopRecord()
{
	CallVideo *self = this;
	Then(_camera->capture->StopRecordAsync(), [self](HRESULT hr)
	{
		Note("recording stopped", hr);
		self->_flow.recordStopped();
	});
}

bool CallVideo::startPreview()
{
	if (!_camera || _camera->capture == nullptr || _preview == nullptr)
	{
		return false;
	}
	_preview->Source = _camera->capture.Get();
	_preview->FlowDirection = _camera->front ? Windows::UI::Xaml::FlowDirection::RightToLeft
		: Windows::UI::Xaml::FlowDirection::LeftToRight;  // a selfie is shown mirrored
	_shownIn = _preview;
	try
	{
		Then(_camera->capture->StartPreviewAsync(), [](HRESULT hr)
		{
			if (FAILED(hr))
			{
				Note("the preview did not start", hr);
			}
		});
	}
	catch (Exception^ e)
	{
		Note("the preview did not start", e->HResult);
		return false;
	}
	return true;
}

void CallVideo::stopPreview()
{
	// The element lets go only once the preview stopped: the other order
	// failed every stop with E_INVALIDARG.
	CallVideo *self = this;
	Windows::UI::Xaml::Controls::CaptureElement^ shownIn = _shownIn;
	_shownIn = nullptr;
	std::shared_ptr<Camera> cam = _camera;
	std::function<void(HRESULT)> done = [self, shownIn, cam](HRESULT hr)
	{
		(void) hr;
		if (shownIn != nullptr && shownIn->Source == cam->capture.Get())
		{
			shownIn->Source = nullptr;
		}
		self->_flow.previewStopped();
	};
	try
	{
		Then(cam->capture->StopPreviewAsync(), done);
	}
	catch (Exception^ e)
	{
		done(e->HResult);
	}
}

void CallVideo::detachPreview()
{
	Windows::UI::Xaml::Controls::CaptureElement^ shownIn = _shownIn;
	_shownIn = nullptr;
	std::shared_ptr<Camera> cam = _camera;
	if (shownIn == nullptr || !cam || cam->capture == nullptr)
	{
		return;
	}
	try
	{
		Then(cam->capture->StopPreviewAsync(), [shownIn, cam](HRESULT hr)
		{
			(void) hr;
			if (shownIn->Source == cam->capture.Get())
			{
				shownIn->Source = nullptr;
			}
		});
	}
	catch (Exception^ e)
	{
		Note("the preview did not stop", e->HResult);
		shownIn->Source = nullptr;
	}
}

void CallVideo::release()
{
	if (_shownIn != nullptr)
	{
		_shownIn->Source = nullptr;
		_shownIn = nullptr;
	}
	if (_camera)
	{
		_camera->capture = nullptr;  // the last reference: the device is closed
		_camera->sink = nullptr;
		_camera = nullptr;
	}
	std::lock_guard<std::mutex> hold(_mediaLock);
	_mediaCamera = nullptr;
}

bool CallVideo::keyWanted()
{
	std::shared_ptr<Camera> cam = _camera;
	if (!cam)
	{
		return false;
	}
	std::lock_guard<std::mutex> hold(cam->lock);
	return cam->keyWanted;
}

uint64_t CallVideo::nowMs()
{
	return GetTickCount64();
}

void CallVideo::StartRemote(const std::string &callId)
{
	if (_remote && _remote->callId == callId)
	{
		return;
	}
	StopRemote();
	_dispatcher = CoreWindow::GetForCurrentThread()->Dispatcher;
	std::shared_ptr<Remote> remote = std::make_shared<Remote>();
	remote->callId = callId;
	_remote = remote;
	std::lock_guard<std::mutex> hold(_mediaLock);
	_mediaRemote = remote;
}

void CallVideo::StopRemote()
{
	if (!_remote)
	{
		return;
	}
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		_mediaRemote = nullptr;
	}
	{
		std::lock_guard<std::mutex> hold(_remote->lock);
		_remote->closed = true;
		_remote->frames.clear();
		if (_remote->deferral != nullptr)
		{
			_remote->request->Sample = nullptr;  // the end of the stream
			_remote->deferral->Complete();
			_remote->request = nullptr;
			_remote->deferral = nullptr;
		}
	}
	_remote = nullptr;
	if (_remoteSource != nullptr)
	{
		_remoteSource = nullptr;
		if (_changed)
		{
			_changed();
		}
	}
}

int CallVideo::RemoteTurns() const
{
	if (!_remote)
	{
		return 0;
	}
	std::lock_guard<std::mutex> hold(_remote->lock);
	return _remote->turns;
}

void CallVideo::OpenRemote(std::shared_ptr<Remote> remote, int width, int height)
{
	if (remote != _remote)
	{
		return;  // that call is over
	}
	VideoEncodingProperties^ props = VideoEncodingProperties::CreateH264();
	props->Width = static_cast<unsigned>(width);
	props->Height = static_cast<unsigned>(height);
	MediaStreamSource^ source = ref new MediaStreamSource(ref new VideoStreamDescriptor(props));
	source->CanSeek = false;
	source->BufferTime = Ticks(0);
	source->Starting += ref new TypedEventHandler<MediaStreamSource^, MediaStreamSourceStartingEventArgs^>(
		[](MediaStreamSource^, MediaStreamSourceStartingEventArgs^ args)
	{
		args->Request->SetActualStartPosition(Ticks(0));
	});
	source->SampleRequested += ref new TypedEventHandler<MediaStreamSource^, MediaStreamSourceSampleRequestedEventArgs^>(
		[remote](MediaStreamSource^, MediaStreamSourceSampleRequestedEventArgs^ args)
	{
		std::lock_guard<std::mutex> hold(remote->lock);
		if (remote->closed)
		{
			args->Request->Sample = nullptr;
			return;
		}
		remote->request = args->Request;
		remote->deferral = args->Request->GetDeferral();
		if (!remote->frames.empty())
		{
			Remote::Frame f = remote->frames.front();
			remote->frames.pop_front();
			remote->Give(f);
		}
	});
	_remoteSource = source;
	char line[64];
	sprintf_s(line, "CallVideo: the peer's video %dx%d", width, height);
	CallAudio::Note(line);
	if (_changed)
	{
		_changed();
	}
}

void CallVideo::OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len, unsigned arg)
{
	if (kind == SUP_MEDIA_KEYFRAME)
	{
		std::shared_ptr<Camera> cam;
		{
			std::lock_guard<std::mutex> hold(_mediaLock);
			cam = _mediaCamera;
		}
		if (!cam || cam->callId != callId)
		{
			return;
		}
		// baileys asks once and sends nothing until an IDR comes: a request is
		// never dropped, only put off until the last restart is 2 s old
		// (CameraFlow's Recording and KeyHeld).
		{
			std::lock_guard<std::mutex> hold(cam->lock);
			if (cam->keyWanted)
			{
				return;  // a restart is on its way already
			}
			cam->keyWanted = true;
		}
		CallAudio::Note("CallVideo: keyframe asked");
		CoreDispatcher^ dispatcher = _dispatcher;
		if (dispatcher == nullptr)
		{
			return;
		}
		CallVideo *self = this;
		const std::string id = cam->callId;
		dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([self, id]()
		{
			self->_flow.key(id);
		}));
		return;
	}
	if (kind != SUP_MEDIA_VIDEO || len == 0)
	{
		return;
	}
	std::shared_ptr<Remote> remote;
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		remote = _mediaRemote;
	}
	if (!remote || remote->callId != callId)
	{
		return;
	}
	Remote::Frame f;
	f.key = (arg & SUP_MEDIA_VIDEO_KEY) != 0;
	f.data.assign(data, data + len);
	bool open = false, turned = false;
	int width = 0, height = 0;
	{
		std::lock_guard<std::mutex> hold(remote->lock);
		if (remote->closed)
		{
			return;
		}
		const int turns = static_cast<int>(arg & 3);
		turned = turns != remote->turns;
		remote->turns = turns;
		if (turned)
		{
			char line[64];
			sprintf_s(line, "CallVideo: the peer's pictures say %d quarter turns", turns);
			CallAudio::Note(line);
		}
		if (remote->needKey && !f.key)
		{
			return;
		}
		if (!remote->opening)
		{
			// The first keyframe: its SPS says the size the decoder is opened with.
			const std::vector<sup::data::Nal> nals = sup::data::annexBNals(f.data.data(), f.data.size());
			for (size_t i = 0; i < nals.size() && !open; ++i)
			{
				open = nals[i].type == sup::data::kNalSps &&
					sup::data::spsPictureSize(f.data.data() + nals[i].offset, nals[i].size, &width, &height);
			}
			if (!open)
			{
				return;
			}
			remote->opening = true;
		}
		remote->needKey = false;
		if (remote->deferral != nullptr)
		{
			remote->Give(f);
		}
		else if (remote->frames.size() >= kRemoteQueue)
		{
			remote->frames.clear();  // behind: start again at the next keyframe
			remote->needKey = !f.key;
			if (f.key)
			{
				remote->frames.push_back(f);
			}
		}
		else
		{
			remote->frames.push_back(f);
		}
	}
	CoreDispatcher^ dispatcher = _dispatcher;
	if ((open || turned) && dispatcher != nullptr)
	{
		CallVideo *self = this;
		dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([self, remote, open, width, height]()
		{
			if (open)
			{
				self->OpenRemote(remote, width, height);
			}
			else if (remote == self->_remote && self->_changed)
			{
				self->_changed();
			}
		}));
	}
}
