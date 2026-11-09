//
// CallAudio.cpp
//

#include "pch.h"
#include "Services\CallAudio.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl\implements.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>
#include <vector>

#include "Data\resample.h"
#include "Data\tones.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Microsoft::WRL;
using namespace Platform;
using namespace Windows::Media::Devices;
using namespace Windows::Phone::Media::Devices;

namespace
{
	const unsigned kFrame = 960;      // 60 ms at 16 kHz, the call's frame
	const unsigned kRate = 16000;
	const size_t kPlaybackFrames = 8; // the earpiece's queue: more is lag, not smoothness

	// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, spelled out: ksmedia.h wants initguid tricks.
	const GUID kFloatSubtype = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

	// The last lines logged, for the self-test: the phone has no debugger attached.
	const size_t kRecentLines = 40;
	std::mutex g_recentLock;
	std::deque<std::string> g_recent;

	void Log(const char *what, HRESULT hr)
	{
		char line[160];
		sprintf_s(line, "CallAudio: %s (0x%08X)\n", what, static_cast<unsigned>(hr));
		OutputDebugStringA(line);
		std::lock_guard<std::mutex> hold(g_recentLock);
		if (g_recent.size() >= kRecentLines)
		{
			g_recent.pop_front();
		}
		g_recent.push_back(line);
	}

	typedef std::function<void(ComPtr<IAudioClient2> client, HRESULT hr)> Activated;

	// ActivateAudioInterfaceAsync's answer, on an MTA thread.
	class Activation : public RuntimeClass<RuntimeClassFlags<ClassicCom>, FtmBase, IActivateAudioInterfaceCompletionHandler>
	{
	public:
		explicit Activation(Activated done) : _done(done) {}
		STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation *op)
		{
			HRESULT hr = S_OK;
			ComPtr<IUnknown> unknown;
			HRESULT got = op->GetActivateResult(&hr, &unknown);
			ComPtr<IAudioClient2> client;
			if (SUCCEEDED(got) && SUCCEEDED(hr) && unknown)
			{
				unknown.As(&client);
			}
			_done(client, FAILED(got) ? got : hr);
			return S_OK;
		}

	private:
		Activated _done;
	};

	void Activate(String^ deviceId, Activated done)
	{
		ComPtr<IActivateAudioInterfaceAsyncOperation> op;
		ComPtr<Activation> handler = Make<Activation>(done);
		HRESULT hr = ActivateAudioInterfaceAsync(deviceId->Data(), __uuidof(IAudioClient2), nullptr, handler.Get(), &op);
		if (FAILED(hr))
		{
			done(nullptr, hr);
		}
	}
}

struct CallAudio::Session
{
	std::string callId;
	InProcCoreLink *link;
	std::atomic<bool> stop;
	std::atomic<bool> muted;
	std::atomic<bool> ringback;
	std::atomic<bool> speaker;    // both streams as media (the loudspeaker), not as a call
	std::atomic<int> renderGen;   // device threads of an older generation stop: reopened streams took over
	HANDLE wake;  // manual reset: set once, on Stop, to wake both device threads
	std::mutex lock;  // threads, playback
	std::vector<std::thread> threads;
	std::deque<std::vector<int16_t> > playback;  // the peer's frames for the earpiece

	Session(const std::string &id, InProcCoreLink *l)
		: callId(id), link(l), stop(false), muted(false), ringback(false), speaker(false), renderGen(0),
		  wake(CreateEventEx(nullptr, nullptr, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS))
	{
	}
	~Session()
	{
		if (wake != nullptr)
		{
			CloseHandle(wake);
		}
	}
};

namespace
{
	typedef CallAudio::Session Session;

	// One device's loop, on its own thread, until Stop: the microphone to the
	// core in 16 kHz frames, or the core's frames (or the ringback) to the
	// earpiece at the device's rate.
	void RunDevice(std::shared_ptr<Session> s, ComPtr<IAudioClient2> client, bool capture, int gen, bool media)
	{
		CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		AudioClientProperties props = {};
		props.cbSize = sizeof props;
		props.bIsOffload = FALSE;
		// The loudspeaker without AudioRoutingManager (probe P2: not for this
		// app): the call's sound played as media, which the phone sends there.
		// Both streams leave the call category: while one stream of it is open the
		// phone keeps media muted, as it pauses music in a call (seen on a 930).
		props.eCategory = !media ? AudioCategory_Communications
			: capture ? AudioCategory_Other : AudioCategory_ForegroundOnlyMedia;
		HRESULT hr = client->SetClientProperties(&props);
		if (FAILED(hr))
		{
			Log("no Communications category", hr);  // probe P1: plain audio then
		}
		WAVEFORMATEX *fmt = nullptr;
		hr = client->GetMixFormat(&fmt);
		if (FAILED(hr) || fmt == nullptr)
		{
			Log(capture ? "capture: no mix format" : "render: no mix format", hr);
			CoUninitialize();
			return;
		}
		const bool isFloat = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
			(fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
			 reinterpret_cast<WAVEFORMATEXTENSIBLE *>(fmt)->SubFormat == kFloatSubtype);
		const bool isInt16 = !isFloat && fmt->wBitsPerSample == 16;
		const unsigned channels = fmt->nChannels;
		const int rate = static_cast<int>(fmt->nSamplesPerSec);
		HANDLE ready = CreateEventEx(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
		ComPtr<IAudioCaptureClient> captureClient;
		ComPtr<IAudioRenderClient> renderClient;
		UINT32 bufferFrames = 0;
		if (!isFloat && !isInt16)
		{
			hr = E_NOTIMPL;
		}
		else
		{
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 400000, 0, fmt, nullptr);
		}
		if (SUCCEEDED(hr)) hr = client->SetEventHandle(ready);
		if (SUCCEEDED(hr)) hr = client->GetBufferSize(&bufferFrames);
		if (SUCCEEDED(hr))
		{
			hr = capture ? client->GetService(IID_PPV_ARGS(&captureClient)) : client->GetService(IID_PPV_ARGS(&renderClient));
		}
		if (SUCCEEDED(hr)) hr = client->Start();
		if (FAILED(hr))
		{
			Log(capture ? "capture: not started" : "render: not started", hr);
		}

		sup::data::Resampler resampler(capture ? rate : static_cast<int>(kRate), capture ? static_cast<int>(kRate) : rate);
		sup::data::Ringback tone;
		std::vector<float> pending;  // capture: 16 kHz samples not yet a frame; render: device-rate samples
		std::vector<float> mono;
		int16_t frame[kFrame];
		HANDLE waits[2] = { s->wake, ready };
		while (SUCCEEDED(hr) && !s->stop && s->renderGen == gen)
		{
			WaitForMultipleObjectsEx(2, waits, FALSE, 200, FALSE);
			if (s->stop || s->renderGen != gen)
			{
				break;
			}
			if (capture)
			{
				UINT32 packet = 0;
				while (SUCCEEDED(captureClient->GetNextPacketSize(&packet)) && packet > 0)
				{
					BYTE *data = nullptr;
					UINT32 frames = 0;
					DWORD flags = 0;
					if (FAILED(captureClient->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
					{
						break;
					}
					mono.assign(frames, 0.0f);
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
					{
						for (UINT32 i = 0; i < frames; ++i)
						{
							float sum = 0;
							for (unsigned c = 0; c < channels; ++c)
							{
								sum += isFloat ? reinterpret_cast<const float *>(data)[i * channels + c]
									: reinterpret_cast<const int16_t *>(data)[i * channels + c] / 32768.0f;
							}
							mono[i] = sum / channels;
						}
					}
					captureClient->ReleaseBuffer(frames);
					resampler.process(mono.data(), mono.size(), pending);
					while (pending.size() >= kFrame)
					{
						const bool silent = s->muted;
						for (unsigned i = 0; i < kFrame; ++i)
						{
							const float x = silent ? 0.0f : (std::max)(-1.0f, (std::min)(1.0f, pending[i]));
							frame[i] = static_cast<int16_t>(x * 32767.0f);
						}
						pending.erase(pending.begin(), pending.begin() + kFrame);
						s->link->PostMedia(SUP_MEDIA_AUDIO, s->callId, reinterpret_cast<const unsigned char *>(frame),
							sizeof frame, 0);
					}
				}
			}
			else
			{
				UINT32 padding = 0;
				if (FAILED(client->GetCurrentPadding(&padding)))
				{
					break;
				}
				const UINT32 want = bufferFrames - padding;
				while (pending.size() < want)
				{
					bool have = false;
					if (s->ringback)
					{
						tone.next(frame);
						have = true;
					}
					else
					{
						std::lock_guard<std::mutex> hold(s->lock);
						if (!s->playback.empty())
						{
							std::copy(s->playback.front().begin(), s->playback.front().end(), frame);
							s->playback.pop_front();
							have = true;
						}
					}
					if (!have)
					{
						memset(frame, 0, sizeof frame);
					}
					mono.resize(kFrame);
					for (unsigned i = 0; i < kFrame; ++i)
					{
						mono[i] = frame[i] / 32768.0f;
					}
					resampler.process(mono.data(), mono.size(), pending);
				}
				BYTE *data = nullptr;
				if (want > 0 && SUCCEEDED(renderClient->GetBuffer(want, &data)))
				{
					for (UINT32 i = 0; i < want; ++i)
					{
						for (unsigned c = 0; c < channels; ++c)
						{
							if (isFloat)
							{
								reinterpret_cast<float *>(data)[i * channels + c] = pending[i];
							}
							else
							{
								const float x = (std::max)(-1.0f, (std::min)(1.0f, pending[i]));
								reinterpret_cast<int16_t *>(data)[i * channels + c] = static_cast<int16_t>(x * 32767.0f);
							}
						}
					}
					renderClient->ReleaseBuffer(want, 0);
					pending.erase(pending.begin(), pending.begin() + want);
				}
			}
		}
		client->Stop();
		CloseHandle(ready);
		CoTaskMemFree(fmt);
		CoUninitialize();
	}
}

CallAudio::CallAudio(InProcCoreLink &link) : _link(link)
{
}

CallAudio::~CallAudio()
{
	Stop();
}

namespace
{
	// Opens one device for the session and runs it on its own thread once
	// activated; the render stream as the call (earpiece) or as media (speaker).
	void OpenDevice(std::shared_ptr<Session> s, bool capture)
	{
		const bool media = s->speaker;
		const int gen = s->renderGen;
		String^ id;
		try
		{
			id = capture ? MediaDevice::GetDefaultAudioCaptureId(media ? AudioDeviceRole::Default : AudioDeviceRole::Communications)
				: MediaDevice::GetDefaultAudioRenderId(media ? AudioDeviceRole::Default : AudioDeviceRole::Communications);
		}
		catch (Exception^ e)
		{
			Log(capture ? "no capture device" : "no render device", e->HResult);
			return;
		}
		if (id == nullptr || id->IsEmpty())
		{
			Log(capture ? "no capture device" : "no render device", E_FAIL);
			return;
		}
		Activate(id, [s, capture, gen, media](ComPtr<IAudioClient2> client, HRESULT hr)
		{
			if (!client)
			{
				Log(capture ? "capture: not activated" : "render: not activated", hr);
				return;
			}
			std::lock_guard<std::mutex> hold(s->lock);
			if (!s->stop && s->renderGen == gen)
			{
				s->threads.push_back(std::thread(RunDevice, s, client, capture, gen, media));
			}
		});
	}
}

void CallAudio::Start(const std::string &callId)
{
	Stop();
	std::shared_ptr<Session> s = std::make_shared<Session>(callId, &_link);
	_session = s;
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		_media = s;
	}
	OpenDevice(s, true);
	OpenDevice(s, false);
}

void CallAudio::Stop()
{
	std::shared_ptr<Session> s = _session;
	if (!s)
	{
		return;
	}
	_session.reset();
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		_media.reset();
	}
	s->stop = true;
	SetEvent(s->wake);
	create_task([s]()
	{
		std::vector<std::thread> threads;
		{
			std::lock_guard<std::mutex> hold(s->lock);
			threads.swap(s->threads);
		}
		for (size_t i = 0; i < threads.size(); ++i)
		{
			threads[i].join();
		}
	});
}

void CallAudio::SetMuted(bool muted)
{
	if (_session)
	{
		_session->muted = muted;
	}
}

void CallAudio::SetRingback(bool on)
{
	if (_session)
	{
		_session->ringback = on;
	}
}

bool CallAudio::SpeakerAvailable() const
{
	return true;  // AudioRoutingManager, or the render stream reopened as media (SetSpeaker)
}

bool CallAudio::SetSpeaker(bool on)
{
	try
	{
		AudioRoutingManager::GetDefault()->SetAudioEndpoint(on ? AudioRoutingEndpoint::Speakerphone : AudioRoutingEndpoint::Earpiece);
		return true;
	}
	catch (Exception^ e)
	{
		Log("no audio routing, the speaker by a media stream", e->HResult);  // probe P2 on a Lumia 930
	}
	std::shared_ptr<Session> s = _session;
	if (!s)
	{
		return false;
	}
	s->speaker = on;
	++s->renderGen;  // the running device threads see it and stop
	OpenDevice(s, true);
	OpenDevice(s, false);
	return true;
}

void CallAudio::OnMedia(unsigned kind, const char *callId, const unsigned char *data, unsigned len, unsigned arg)
{
	(void) arg;
	if (kind != SUP_MEDIA_AUDIO || len != kFrame * sizeof(int16_t))
	{
		return;  // video and keyframe requests are V3's
	}
	std::shared_ptr<Session> s;
	{
		std::lock_guard<std::mutex> hold(_mediaLock);
		s = _media;
	}
	if (!s || s->callId != callId)
	{
		return;
	}
	std::vector<int16_t> frame(kFrame);
	memcpy(frame.data(), data, len);
	std::lock_guard<std::mutex> hold(s->lock);
	if (s->playback.size() >= kPlaybackFrames)
	{
		s->playback.pop_front();
	}
	s->playback.push_back(frame);
}

namespace
{
	std::string ProbeLine(const char *name, bool ok, const char *detail)
	{
		return std::string(name) + (ok ? " ok " : " FAIL ") + detail + "\n";
	}

	// What RunDevice does up to Start, on the activation's MTA thread.
	std::string ProbeStream(ComPtr<IAudioClient2> client, HRESULT hr, bool capture)
	{
		const char *name = capture ? "call-capture" : "call-render";
		char detail[160];
		if (!client)
		{
			sprintf_s(detail, "not activated 0x%08X", static_cast<unsigned>(hr));
			return ProbeLine(name, false, detail);
		}
		AudioClientProperties props = {};
		props.cbSize = sizeof props;
		props.eCategory = AudioCategory_Communications;
		const HRESULT category = client->SetClientProperties(&props);
		WAVEFORMATEX *fmt = nullptr;
		HRESULT init = client->GetMixFormat(&fmt);
		if (SUCCEEDED(init))
		{
			init = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 400000, 0, fmt, nullptr);
		}
		sprintf_s(detail, "Communications 0x%08X, Initialize 0x%08X, %u Hz x%u", static_cast<unsigned>(category),
			static_cast<unsigned>(init), fmt != nullptr ? static_cast<unsigned>(fmt->nSamplesPerSec) : 0u,
			fmt != nullptr ? static_cast<unsigned>(fmt->nChannels) : 0u);
		CoTaskMemFree(fmt);
		return ProbeLine(name, SUCCEEDED(category) && SUCCEEDED(init), detail);
	}

	std::string ProbeRouting()
	{
		char detail[160];
		try
		{
			AudioRoutingManager^ routing = AudioRoutingManager::GetDefault();
			sprintf_s(detail, "endpoint %d, available 0x%X", static_cast<int>(routing->GetAudioEndpoint()),
				static_cast<unsigned>(routing->AvailableAudioEndpoints));
			return ProbeLine("audio-routing", true, detail);
		}
		catch (Exception^ e)
		{
			sprintf_s(detail, "0x%08X", static_cast<unsigned>(e->HResult));
			return ProbeLine("audio-routing", false, detail);
		}
	}

	struct ProbeState
	{
		std::mutex lock;
		std::condition_variable answered;
		int pending;
		std::string lines;
		ProbeState() : pending(0) {}
	};

	void ProbeDevice(std::shared_ptr<ProbeState> state, bool capture)
	{
		String^ id;
		try
		{
			id = capture ? MediaDevice::GetDefaultAudioCaptureId(AudioDeviceRole::Communications)
				: MediaDevice::GetDefaultAudioRenderId(AudioDeviceRole::Communications);
		}
		catch (Exception^)
		{
		}
		if (id == nullptr || id->IsEmpty())
		{
			std::lock_guard<std::mutex> hold(state->lock);
			state->lines += ProbeLine(capture ? "call-capture" : "call-render", false, "no device");
			return;
		}
		{
			std::lock_guard<std::mutex> hold(state->lock);
			++state->pending;
		}
		Activate(id, [state, capture](ComPtr<IAudioClient2> client, HRESULT hr)
		{
			std::string line = ProbeStream(client, hr, capture);
			std::lock_guard<std::mutex> hold(state->lock);
			state->lines += line;
			--state->pending;
			state->answered.notify_all();
		});
	}
}

std::function<std::string()> CallAudio::Probe()
{
	std::shared_ptr<ProbeState> state = std::make_shared<ProbeState>();
	ProbeDevice(state, true);
	ProbeDevice(state, false);
	return [state]() -> std::string
	{
		std::string lines = ProbeRouting();
		std::unique_lock<std::mutex> hold(state->lock);
		if (!state->answered.wait_for(hold, std::chrono::seconds(3), [state]() { return state->pending == 0; }))
		{
			lines += ProbeLine("call-audio", false, "a stream did not answer in 3 s");
		}
		return lines + state->lines;
	};
}

std::string CallAudio::RecentLog()
{
	std::lock_guard<std::mutex> hold(g_recentLock);
	if (g_recent.empty())
	{
		return "call-log ok nothing logged\n";
	}
	std::string lines;
	for (size_t i = 0; i < g_recent.size(); ++i)
	{
		lines += "call-log " + g_recent[i];
	}
	return lines;
}
