//
// VoicePlayer.cpp
//

#include "pch.h"
#include "Services\VoicePlayer.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <cwctype>

#include "sup_core.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Media;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	bool Exists(const std::wstring &path)
	{
		WIN32_FILE_ATTRIBUTE_DATA data;
		return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) != 0;
	}

	// WinRT 8.1 plays no Opus: these go through sup_voice_decode first.
	bool NeedsDecode(const std::wstring &path)
	{
		const size_t dot = path.rfind(L'.');
		std::wstring ext = dot == std::wstring::npos ? std::wstring() : path.substr(dot);
		for (size_t i = 0; i < ext.size(); ++i)
		{
			ext[i] = static_cast<wchar_t>(std::towlower(ext[i]));
		}
		return ext == L".ogg" || ext == L".opus" || ext == L".oga";
	}

	double Seconds(TimeSpan t)
	{
		return t.Duration / 1e7;
	}
}

VoicePlayer::VoicePlayer()
	: _msgId(0), _playing(false), _seekMsg(0), _seekFraction(0), _generation(0), _nextId(1)
{
}

void VoicePlayer::SetElement(MediaElement^ element)
{
	MediaElement^ old = _element.Resolve<MediaElement>();
	if (old != nullptr)
	{
		old->Stop();
		old->Source = nullptr;  // the page is cached: back in the tree, it would open (and play) it again
		old->MediaEnded -= _endedToken;
		old->MediaFailed -= _failedToken;
		old->MediaOpened -= _openedToken;
	}
	if (_timer == nullptr)
	{
		_timer = ref new DispatcherTimer();
		TimeSpan tick;
		tick.Duration = 1000000;  // 0.1 s
		_timer->Interval = tick;
		_timer->Tick += ref new EventHandler<Object^>([this](Object^, Object^) { Notify(); });
	}
	// WeakReference of nullptr throws E_INVALIDARG: none is the empty one.
	_element = element != nullptr ? WeakReference(element) : WeakReference();
	Stop();
	if (element == nullptr)
	{
		return;
	}
	// Played only when a tap opened it (MediaOpened below): with AutoPlay the
	// cached chat page's element played its last note again whenever it came
	// back into the tree - any chat, and no bubble knew to stop it.
	element->AutoPlay = false;
	element->AudioCategory = Windows::UI::Xaml::Media::AudioCategory::ForegroundOnlyMedia;
	// The player lives as long as the app (AppHost): `this` outlives the element.
	_endedToken = element->MediaEnded += ref new RoutedEventHandler([this](Object^, RoutedEventArgs^) { Stop(); });
	_failedToken = element->MediaFailed += ref new ExceptionRoutedEventHandler([this](Object^, ExceptionRoutedEventArgs^ e)
	{
		OutputDebugStringW((L"VoicePlayer: " + e->ErrorMessage + L"\n")->Data());
		Stop();
	});
	_openedToken = element->MediaOpened += ref new RoutedEventHandler([this](Object^ sender, RoutedEventArgs^)
	{
		auto opened = dynamic_cast<MediaElement^>(sender);
		if (opened != nullptr && _msgId != 0 && _msgId == _seekMsg)
		{
			// The place the bar was moved to before it played (Seek).
			Duration natural = opened->NaturalDuration;
			if (DurationHelper::GetHasTimeSpan(natural))
			{
				TimeSpan at;
				at.Duration = static_cast<int64_t>(natural.TimeSpan.Duration * _seekFraction);
				opened->Position = at;
			}
			_seekMsg = 0;
		}
		if (opened != nullptr && _msgId != 0 && _playing)
		{
			opened->Play();
		}
		Notify();
	});
}

void VoicePlayer::Toggle(int64_t msgId, const std::string &path)
{
	MediaElement^ element = _element.Resolve<MediaElement>();
	if (element == nullptr || msgId == 0 || path.empty())
	{
		return;
	}
	if (msgId == _msgId)
	{
		_playing = !_playing;
		if (_playing)
		{
			element->Play();
			_timer->Start();
		}
		else
		{
			element->Pause();
			_timer->Stop();
		}
		Notify();
		return;
	}
	element->Stop();
	_msgId = msgId;
	_playing = true;
	const unsigned generation = ++_generation;
	Notify();

	const std::wstring file = sup::data::utf16(path);
	if (!NeedsDecode(file))
	{
		Open(msgId, ref new String(file.c_str()));
		return;
	}
	// shortcut: the cache is never trimmed (a voice note's WAV is 32 KB a
	// second); trim it by age when it shows in the phone's storage.
	const std::wstring dir = sup::data::utf16(AppHost::Current().LocalFolder()) + L"\\sup\\voicecache";
	const std::wstring wav = dir + L"\\" + std::to_wstring(msgId) + L".wav";
	create_task([file, dir, wav]() -> bool
	{
		if (Exists(wav))
		{
			return true;
		}
		CreateDirectoryW(dir.c_str(), nullptr);
		return sup_voice_decode(file.c_str(), wav.c_str()) == SUP_OK;
	}).then([this, msgId, generation, wav](task<bool> t)
	{
		bool ok = false;
		try
		{
			ok = t.get();
		}
		catch (...)
		{
		}
		if (generation != _generation)
		{
			return;  // another message was tapped meanwhile
		}
		if (!ok)
		{
			OutputDebugStringW(L"VoicePlayer: the voice note could not be decoded\n");
			Stop();
			return;
		}
		Open(msgId, ref new String(wav.c_str()));
	}, task_continuation_context::use_current());
}

void VoicePlayer::Open(int64_t msgId, String^ file)
{
	const unsigned generation = _generation;
	create_task(StorageFile::GetFileFromPathAsync(file)).then([](StorageFile^ f)
	{
		return create_task(f->OpenAsync(FileAccessMode::Read)).then([f](IRandomAccessStream^ stream)
		{
			return std::make_pair(stream, f->ContentType);
		});
	}).then([this, msgId, generation](task<std::pair<IRandomAccessStream^, String^> > t)
	{
		std::pair<IRandomAccessStream^, String^> opened;
		try
		{
			opened = t.get();
		}
		catch (Exception^ ex)
		{
			OutputDebugStringW((L"VoicePlayer: " + ex->Message + L"\n")->Data());
			if (generation == _generation)
			{
				Stop();
			}
			return;
		}
		MediaElement^ element = _element.Resolve<MediaElement>();
		if (generation != _generation || element == nullptr || _msgId != msgId)
		{
			return;
		}
		element->SetSource(opened.first, opened.second);  // played once opened (MediaOpened)
		_timer->Start();
	}, task_continuation_context::use_current());
}

void VoicePlayer::Stop()
{
	MediaElement^ element = _element.Resolve<MediaElement>();
	if (element != nullptr)
	{
		element->Stop();
		element->Source = nullptr;  // nothing left to open again
	}
	if (_timer != nullptr)
	{
		_timer->Stop();
	}
	++_generation;
	const bool changed = _msgId != 0;
	_msgId = 0;
	_playing = false;
	if (changed)
	{
		Notify();
	}
}

void VoicePlayer::Seek(int64_t msgId, double fraction)
{
	fraction = fraction < 0 ? 0 : fraction > 1 ? 1 : fraction;
	MediaElement^ element = _element.Resolve<MediaElement>();
	Duration natural = element != nullptr ? element->NaturalDuration : Duration();
	if (element != nullptr && msgId == _msgId && DurationHelper::GetHasTimeSpan(natural) && natural.TimeSpan.Duration > 0)
	{
		TimeSpan at;
		at.Duration = static_cast<int64_t>(natural.TimeSpan.Duration * fraction);
		element->Position = at;
	}
	else
	{
		_seekMsg = msgId;  // opened later (or still opening): MediaOpened puts it there
		_seekFraction = fraction;
	}
	Notify();
}

double VoicePlayer::Fraction() const
{
	MediaElement^ element = _element.Resolve<MediaElement>();
	if (element == nullptr || _msgId == 0)
	{
		return 0;
	}
	Duration natural = element->NaturalDuration;
	if (!DurationHelper::GetHasTimeSpan(natural) || natural.TimeSpan.Duration <= 0)
	{
		return 0;
	}
	const double f = Seconds(element->Position) / Seconds(natural.TimeSpan);
	return f < 0 ? 0 : f > 1 ? 1 : f;
}

int VoicePlayer::PositionSeconds() const
{
	MediaElement^ element = _element.Resolve<MediaElement>();
	return element != nullptr && _msgId != 0 ? static_cast<int>(Seconds(element->Position)) : 0;
}

int VoicePlayer::Subscribe(std::function<void()> fn)
{
	const int id = _nextId++;
	_subscribers.push_back(std::make_pair(id, fn));
	return id;
}

void VoicePlayer::Unsubscribe(int id)
{
	for (size_t i = 0; i < _subscribers.size(); ++i)
	{
		if (_subscribers[i].first == id)
		{
			_subscribers.erase(_subscribers.begin() + i);
			return;
		}
	}
}

void VoicePlayer::Notify()
{
	// A copy: a subscriber may unsubscribe from inside.
	std::vector<std::pair<int, std::function<void()> > > subscribers = _subscribers;
	for (size_t i = 0; i < subscribers.size(); ++i)
	{
		subscribers[i].second();
	}
}
