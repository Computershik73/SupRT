#include "pch.h"
#include "media/voicerecorder.h"

#include "platform/outboxfiles.h"

#include "log/log.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Media::Capture;
using namespace Windows::Media::MediaProperties;
using namespace Windows::Storage;

namespace
{
    // Микрофон не дали (UnauthorizedAccessException в C#).
    bool isDenied(Exception ^e)
    {
        return e->HResult == E_ACCESSDENIED;
    }

    typedef VoiceRecorder::Capture Capture;

    // Dispose() в C#: у MediaCapture это Close().
    void dispose(Capture capture)
    {
        if (MediaCapture ^c = capture.Get())
            delete c;
    }

    // Не страшно, если не вышло: папка исходящих чистится вместе с кэшем.
    void deleteFile(StorageFile ^file)
    {
        if (file == nullptr)
            return;
        try {
            create_task(file->DeleteAsync()).then([](task<void> t) {
                try {
                    t.get();
                } catch (...) {
                }
            });
        } catch (Exception ^) {
        }
    }

    // Остановить запись и выбросить её.
    void discard(Capture capture, StorageFile ^file)
    {
        if (capture.Get() == nullptr) {
            deleteFile(file);
            return;
        }
        try {
            create_task(capture.Get()->StopRecordAsync()).then([capture, file](task<void> t) {
                try {
                    t.get();
                } catch (Exception ^e) {
                    wa::Log::write(QStringLiteral("chat"), QStringLiteral("запись не остановилась: ")
                                                           + Outbox::message(e));
                } catch (...) {
                }
                dispose(capture);
                deleteFile(file);
            }, task_continuation_context::use_current());
        } catch (Exception ^e) {
            wa::Log::write(QStringLiteral("chat"), QStringLiteral("запись не остановилась: ") + Outbox::message(e));
            dispose(capture);
            deleteFile(file);
        }
    }
}

VoiceRecorder::VoiceRecorder()
    : wav_(false)
    , starting_(false)
    , cancelled_(false)
{
}

void VoiceRecorder::start(const Started &done)
{
    if (starting_ || capture_.Get() != nullptr)
        return;
    starting_ = true;
    VoiceRecorder ^self = this;
    Capture capture;
    task<void> init;
    try {
        capture = Capture(ref new MediaCapture());
        MediaCaptureInitializationSettings ^settings = ref new MediaCaptureInitializationSettings();
        settings->StreamingCaptureMode = StreamingCaptureMode::Audio;
        init = create_task(capture.Get()->InitializeAsync(settings));
    } catch (Exception ^e) {
        failed(capture, Outbox::message(e), isDenied(e), done);
        return;
    }
    init.then([self, capture, done](task<void> t) {
        try {
            t.get();
        } catch (Exception ^e) {
            self->failed(capture, Outbox::message(e), isDenied(e), done);
            return;
        } catch (...) {
            self->failed(capture, QStringLiteral("Микрофон не включился."), false, done);
            return;
        }
        self->recordWav(capture, done);
    }, task_continuation_context::use_current());
}

void VoiceRecorder::recordWav(Capture capture, const Started &done)
{
    if (cancelled_) {
        failed(capture, QString(), false, done);
        return;
    }
    MediaEncodingProfile ^wav = nullptr;
    try {
        wav = MediaEncodingProfile::CreateWav(AudioEncodingQuality::Low);
        wav->Audio = AudioEncodingProperties::CreatePcm(16000, 1, 16);
    } catch (Exception ^e) {
        recordM4a(capture, Outbox::message(e), done);
        return;
    }
    VoiceRecorder ^self = this;
    Outbox::create(QStringLiteral(".wav"), [self, capture, wav, done](StorageFile ^file, const QString &error) {
        if (file == nullptr) {
            self->recordM4a(capture, error, done);
            return;
        }
        self->file_ = file;
        task<void> recording;
        try {
            recording = create_task(capture.Get()->StartRecordToStorageFileAsync(wav, file));
        } catch (Exception ^e) {
            self->recordM4a(capture, Outbox::message(e), done);
            return;
        }
        recording.then([self, capture, done](task<void> t) {
            try {
                t.get();
            } catch (Exception ^e) {
                self->recordM4a(capture, Outbox::message(e), done);
                return;
            } catch (...) {
                self->recordM4a(capture, QString(), done);
                return;
            }
            self->started(capture, true, done);
        }, task_continuation_context::use_current());
    });
}

void VoiceRecorder::recordM4a(Capture capture, const QString &why, const Started &done)
{
    wa::Log::write(QStringLiteral("chat"), QStringLiteral("запись WAV не пошла, пишем M4A: ") + why);
    deleteFile(file_);
    file_ = nullptr;
    if (cancelled_) {
        failed(capture, QString(), false, done);
        return;
    }
    VoiceRecorder ^self = this;
    Outbox::create(QStringLiteral(".m4a"), [self, capture, done](StorageFile ^file, const QString &error) {
        if (file == nullptr) {
            self->failed(capture, error, false, done);
            return;
        }
        self->file_ = file;
        task<void> recording;
        try {
            recording = create_task(capture.Get()->StartRecordToStorageFileAsync(
                MediaEncodingProfile::CreateM4a(AudioEncodingQuality::Medium), file));
        } catch (Exception ^e) {
            self->failed(capture, Outbox::message(e), isDenied(e), done);
            return;
        }
        recording.then([self, capture, done](task<void> t) {
            try {
                t.get();
            } catch (Exception ^e) {
                self->failed(capture, Outbox::message(e), isDenied(e), done);
                return;
            } catch (...) {
                self->failed(capture, QStringLiteral("Микрофон не включился."), false, done);
                return;
            }
            self->started(capture, false, done);
        }, task_continuation_context::use_current());
    });
}

void VoiceRecorder::started(Capture capture, bool wav, const Started &done)
{
    starting_ = false;
    if (cancelled_) {
        // Палец отпустили (или ушли со страницы), пока микрофон заводился.
        StorageFile ^file = file_;
        file_ = nullptr;
        discard(capture, file);
        return;
    }
    capture_ = capture;
    wav_ = wav;
    if (done)
        done(QString(), false);
}

void VoiceRecorder::failed(Capture capture, const QString &error, bool denied, const Started &done)
{
    starting_ = false;
    dispose(capture);
    deleteFile(file_);
    file_ = nullptr;
    if (!cancelled_ && done)
        done(error.isEmpty() ? QStringLiteral("Микрофон не включился.") : error, denied);
}

void VoiceRecorder::stop(const Stopped &done)
{
    Capture capture = capture_;
    capture_ = Capture();
    StorageFile ^file = file_;
    if (capture.Get() == nullptr) {
        if (done)
            done(nullptr, QStringLiteral("Запись не идёт."));
        return;
    }
    task<void> stopped;
    try {
        stopped = create_task(capture.Get()->StopRecordAsync());
    } catch (Exception ^e) {
        dispose(capture);
        if (done)
            done(nullptr, Outbox::message(e));
        return;
    }
    stopped.then([capture, file, done](task<void> t) {
        QString error;
        try {
            t.get();
        } catch (Exception ^e) {
            error = Outbox::message(e);
        } catch (...) {
            error = QStringLiteral("Запись не остановилась.");
        }
        dispose(capture);
        if (done)
            done(error.isEmpty() ? file : nullptr, error);
    }, task_continuation_context::use_current());
}

void VoiceRecorder::cancel()
{
    cancelled_ = true;
    if (starting_)
        return;     // выбросит started()/failed(), когда микрофон заведётся или нет
    Capture capture = capture_;
    capture_ = Capture();
    StorageFile ^file = file_;
    file_ = nullptr;
    discard(capture, file);
}
