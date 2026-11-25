//
// VoiceRecorder.cpp
//

#include "pch.h"
#include "Services\VoiceRecorder.h"
#include "Services\Format.h"

#include "sup_core.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Media::Capture;
using namespace Windows::Media::MediaProperties;
using namespace Windows::Storage;

struct VoiceRecorder::State
{
	State() : began(0), starting(false), recording(false), stopPending(false), pendingSend(false) {}

	Platform::Agile<MediaCapture^> capture;  // not agile itself: used from the thread pool's continuations
	StorageFile^ file;
	ULONGLONG began;      // GetTickCount64 when the capture began
	bool starting;
	bool recording;
	bool stopPending;     // Stop came while starting: done once started
	bool pendingSend;
	std::function<void(const std::wstring &)> pendingDone;
};

namespace
{
	typedef std::shared_ptr<VoiceRecorder::State> StatePtr;

	void Release(const StatePtr &s)
	{
		if (s->capture != nullptr)
		{
			delete s->capture.Get();  // IClosable: the microphone goes back
			s->capture = nullptr;
		}
	}

	void DoStop(const StatePtr &s, bool send, std::function<void(const std::wstring &)> done)
	{
		if (!s->recording)
		{
			done(std::wstring());
			return;
		}
		s->recording = false;
		const ULONGLONG ms = GetTickCount64() - s->began;
		StorageFile^ file = s->file;
		s->file = nullptr;
		create_task(s->capture->StopRecordAsync()).then([s, file, send, ms, done](task<void> t)
		{
			bool ok = true;
			try
			{
				t.get();
			}
			catch (Exception^)
			{
				ok = false;
			}
			Release(s);
			if (file == nullptr)
			{
				done(std::wstring());
				return;
			}
			const std::wstring wav(file->Path->Data(), file->Path->Length());
			if (!ok || !send || ms < 1000)
			{
				DeleteFileW(wav.c_str());
				done(std::wstring());
				return;
			}
			const std::wstring ogg = wav.substr(0, wav.size() - 4) + L".ogg";
			create_task([wav, ogg]() -> bool
			{
				const bool encoded = sup_voice_encode(wav.c_str(), ogg.c_str()) == SUP_OK;
				DeleteFileW(wav.c_str());
				return encoded;
			}).then([ogg, done](task<bool> encoded)
			{
				bool good = false;
				try
				{
					good = encoded.get();
				}
				catch (...)
				{
				}
				done(good ? ogg : std::wstring());
			}, task_continuation_context::use_current());
		}, task_continuation_context::use_current());
	}
}

VoiceRecorder::VoiceRecorder()
	: _state(std::make_shared<State>())
{
}

void VoiceRecorder::Start(std::function<void(bool started)> started)
{
	StatePtr s = _state;
	if (s->starting || s->recording)
	{
		started(false);
		return;
	}
	s->starting = true;
	s->stopPending = false;
	Platform::Agile<MediaCapture^> capture(ref new MediaCapture());
	s->capture = capture;
	auto settings = ref new MediaCaptureInitializationSettings();
	settings->StreamingCaptureMode = StreamingCaptureMode::Audio;
	String^ name = L"voice-" + Format::NowMs().ToString() + L".wav";
	create_task(capture->InitializeAsync(settings)).then([]()
	{
		return ApplicationData::Current->LocalFolder->CreateFolderAsync(L"sup", CreationCollisionOption::OpenIfExists);
	}).then([](StorageFolder^ sup)
	{
		return sup->CreateFolderAsync(L"outbox", CreationCollisionOption::OpenIfExists);
	}).then([name](StorageFolder^ outbox)
	{
		return outbox->CreateFileAsync(name, CreationCollisionOption::GenerateUniqueName);
	}).then([s, capture](StorageFile^ file)
	{
		s->file = file;
		// WhatsApp's own rate, so the core need not resample.
		MediaEncodingProfile^ profile = MediaEncodingProfile::CreateWav(AudioEncodingQuality::Medium);
		profile->Audio = AudioEncodingProperties::CreatePcm(16000, 1, 16);
		return capture->StartRecordToStorageFileAsync(profile, file);
	}).then([s, started](task<void> t)
	{
		bool ok = true;
		try
		{
			t.get();
		}
		catch (Exception^ ex)
		{
			OutputDebugStringW((L"VoiceRecorder: " + ex->Message + L"\n")->Data());
			ok = false;
		}
		s->starting = false;
		if (!ok)
		{
			Release(s);
			if (s->file != nullptr)
			{
				s->file->DeleteAsync();
				s->file = nullptr;
			}
			started(false);
			if (s->stopPending)
			{
				s->stopPending = false;
				s->pendingDone(std::wstring());
			}
			return;
		}
		s->recording = true;
		s->began = GetTickCount64();
		started(true);
		if (s->stopPending)
		{
			s->stopPending = false;
			DoStop(s, s->pendingSend, s->pendingDone);
		}
	}, task_continuation_context::use_current());
}

void VoiceRecorder::Stop(bool send, std::function<void(const std::wstring &ogg)> done)
{
	if (_state->starting)
	{
		_state->stopPending = true;
		_state->pendingSend = send;
		_state->pendingDone = done;
		return;
	}
	DoStop(_state, send, done);
}

bool VoiceRecorder::Active() const
{
	return _state->starting || _state->recording;
}

int VoiceRecorder::Seconds() const
{
	return _state->recording ? static_cast<int>((GetTickCount64() - _state->began) / 1000) : 0;
}
