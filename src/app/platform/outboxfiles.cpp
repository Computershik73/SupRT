#include "pch.h"
#include "platform/outboxfiles.h"

#include "log/log.h"
#include "media/outbox.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::Storage;
using namespace Windows::Storage::FileProperties;
using namespace Windows::Storage::Streams;

namespace WhatsApp { namespace Outbox {
namespace {

const unsigned kThumbSide = 320;

QString failure()
{
    return QStringLiteral("Файл не прочитался.");
}

// LocalState\wa\outbox - создаётся по первой надобности.
task<StorageFolder ^> folder()
{
    return create_task(ApplicationData::Current->LocalFolder->CreateFolderAsync(
                           L"wa", CreationCollisionOption::OpenIfExists))
        .then([](StorageFolder ^wa) {
            return wa->CreateFolderAsync(L"outbox", CreationCollisionOption::OpenIfExists);
        });
}

typedef std::function<void (const QString &path)> ThumbDone;

void thumbFailed(const QString &why, const ThumbDone &done)
{
    wa::Log::write(QStringLiteral("chat"), QStringLiteral("превью видео: ") + why);
    done(QString());
}

// JPEG как есть - в файл (так делал C#).
void copyJpeg(StorageItemThumbnail ^thumb, StorageFile ^target, const ThumbDone &done)
{
    task<unsigned long long> copied;
    try {
        copied = create_task(target->OpenAsync(FileAccessMode::ReadWrite))
            .then([thumb](IRandomAccessStream ^output) {
                return RandomAccessStream::CopyAndCloseAsync(thumb->GetInputStreamAt(0), output->GetOutputStreamAt(0));
            });
    } catch (Exception ^e) {
        thumbFailed(message(e), done);
        return;
    }
    copied.then([target, done](task<unsigned long long> t) {
        QString path;
        QString error;
        try {
            t.get();
            path = qx::str(target->Path);
        } catch (Exception ^e) {
            error = message(e);
        } catch (...) {
            error = failure();
        }
        if (path.isEmpty())
            thumbFailed(error, done);
        else
            done(path);
    }, task_continuation_context::use_current());
}

// Что разобрано из превью - для кодировщика JPEG.
struct Pixels
{
    unsigned width;
    unsigned height;
    Array<unsigned char> ^data;
    IRandomAccessStream ^output;

    Pixels() : width(0), height(0) {}
};

// Не JPEG (на столе система отдаёт BMP) - разобрать и сжать в JPEG не
// больше 320 точек по длинной стороне.
void encodeJpeg(StorageItemThumbnail ^thumb, StorageFile ^target, const ThumbDone &done)
{
    using namespace Windows::Graphics::Imaging;
    std::shared_ptr<Pixels> px = std::make_shared<Pixels>();
    task<void> written;
    try {
        written = create_task(BitmapDecoder::CreateAsync(thumb))
            .then([px](BitmapDecoder ^decoder) {
                const unsigned w = decoder->PixelWidth;
                const unsigned h = decoder->PixelHeight;
                const unsigned longest = w > h ? w : h;
                px->width = w;
                px->height = h;
                if (longest > kThumbSide) {
                    px->width = qMax(1u, unsigned(qint64(w) * kThumbSide / longest));
                    px->height = qMax(1u, unsigned(qint64(h) * kThumbSide / longest));
                }
                BitmapTransform ^transform = ref new BitmapTransform();
                transform->ScaledWidth = px->width;
                transform->ScaledHeight = px->height;
                transform->InterpolationMode = BitmapInterpolationMode::Fant;
                return decoder->GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, transform,
                                                  ExifOrientationMode::IgnoreExifOrientation,
                                                  ColorManagementMode::DoNotColorManage);
            })
            .then([px, target](PixelDataProvider ^pixels) {
                px->data = pixels->DetachPixelData();
                return target->OpenAsync(FileAccessMode::ReadWrite);
            })
            .then([px](IRandomAccessStream ^output) {
                px->output = output;
                return BitmapEncoder::CreateAsync(BitmapEncoder::JpegEncoderId, output);
            })
            .then([px](BitmapEncoder ^encoder) {
                encoder->SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, px->width, px->height,
                                      96.0, 96.0, px->data);
                return encoder->FlushAsync();
            });
    } catch (Exception ^e) {
        thumbFailed(message(e), done);
        return;
    }
    written.then([px, target, done](task<void> t) {
        QString error;
        try {
            t.get();
        } catch (Exception ^e) {
            error = message(e);
        } catch (...) {
            error = failure();
        }
        // Файл закрыть до того, как его прочтёт ядро.
        if (px->output != nullptr) {
            delete px->output;
            px->output = nullptr;
        }
        if (!error.isEmpty()) {
            thumbFailed(error, done);
            return;
        }
        wa::Log::write(QStringLiteral("chat"), QStringLiteral("превью видео: JPEG ") + QString::number(px->width)
                       + QLatin1Char('x') + QString::number(px->height));
        done(qx::str(target->Path));
    }, task_continuation_context::use_current());
}

// Превью видео - в .jpg рядом; пусто - не вышло (отправится без превью).
// WhatsApp ждёт превью именно JPEG (jpegThumbnail): что система отдаёт
// JPEG - кладётся как есть, иначе перекодируется. В C# в .jpg ложилось что
// угодно - на столе это был BMP на полмегабайта (проверено на Windows 10:
// image/bmp 400x274).
void thumbnail(StorageFile ^file, const ThumbDone &done)
{
    task<StorageItemThumbnail ^> made;
    try {
        made = create_task(file->GetThumbnailAsync(ThumbnailMode::VideosView, kThumbSide));
    } catch (Exception ^e) {
        thumbFailed(message(e), done);
        return;
    }
    made.then([done](task<StorageItemThumbnail ^> t) {
        StorageItemThumbnail ^thumb = nullptr;
        QString error;
        try {
            thumb = t.get();
        } catch (Exception ^e) {
            error = message(e);
        } catch (...) {
            error = failure();
        }
        if (thumb == nullptr) {
            if (error.isEmpty())
                done(QString());
            else
                thumbFailed(error, done);
            return;
        }
        const bool jpeg = qx::str(thumb->ContentType).compare(QStringLiteral("image/jpeg"), Qt::CaseInsensitive) == 0;
        wa::Log::write(QStringLiteral("chat"), QStringLiteral("превью видео: ") + qx::str(thumb->ContentType)
                       + QLatin1Char(' ') + QString::number(thumb->OriginalWidth) + QLatin1Char('x')
                       + QString::number(thumb->OriginalHeight));
        create(QStringLiteral(".jpg"), [thumb, jpeg, done](StorageFile ^target, const QString &error) {
            if (target == nullptr) {
                thumbFailed(error, done);
                return;
            }
            if (jpeg)
                copyJpeg(thumb, target, done);
            else
                encodeJpeg(thumb, target, done);
        });
    }, task_continuation_context::use_current());
}

} // namespace

QString message(Exception ^e)
{
    const QString text = qx::str(e->Message).simplified();
    return text.isEmpty() ? QStringLiteral("0x") + QString::number(quint32(e->HResult), 16) : text;
}

void copy(StorageFile ^file, const Copied &done)
{
    task<StorageFile ^> copied;
    try {
        String ^name = qx::str(wa::media::outboxName(qx::str(file->FileType)));
        copied = folder().then([file, name](StorageFolder ^dir) {
            return file->CopyAsync(dir, name, NameCollisionOption::ReplaceExisting);
        });
    } catch (Exception ^e) {
        done(QString(), message(e));
        return;
    }
    copied.then([done](task<StorageFile ^> t) {
        QString path;
        QString error;
        try {
            path = qx::str(t.get()->Path);
        } catch (Exception ^e) {
            error = message(e);
        } catch (...) {
            error = failure();
        }
        if (path.isEmpty() && error.isEmpty())
            error = failure();
        done(path, error);
    }, task_continuation_context::use_current());
}

void create(const QString &extension, const Created &done)
{
    task<StorageFile ^> created;
    try {
        String ^name = qx::str(wa::media::outboxName(extension));
        created = folder().then([name](StorageFolder ^dir) {
            return dir->CreateFileAsync(name, CreationCollisionOption::ReplaceExisting);
        });
    } catch (Exception ^e) {
        done(nullptr, message(e));
        return;
    }
    created.then([done](task<StorageFile ^> t) {
        StorageFile ^file = nullptr;
        QString error;
        try {
            file = t.get();
        } catch (Exception ^e) {
            error = message(e);
        } catch (...) {
            error = failure();
        }
        done(file, error);
    }, task_continuation_context::use_current());
}

void videoInfo(StorageFile ^file, const VideoDone &done)
{
    task<VideoProperties ^> read;
    try {
        read = create_task(file->Properties->GetVideoPropertiesAsync());
    } catch (Exception ^e) {
        VideoInfo info;
        info.error = message(e);
        done(info);
        return;
    }
    read.then([file, done](task<VideoProperties ^> t) {
        VideoInfo info;
        try {
            VideoProperties ^p = t.get();
            // TimeSpan - сотни наносекунд; секунды - целые, отброшенным
            // остатком (как (long)Duration.TotalSeconds в C#).
            info.seconds = p->Duration.Duration / 10000000;
            info.width = int(p->Width);
            info.height = int(p->Height);
        } catch (Exception ^e) {
            info.error = message(e);
        } catch (...) {
            info.error = failure();
        }
        if (!info.error.isEmpty()) {
            done(info);
            return;
        }
        thumbnail(file, [info, done](const QString &path) {
            VideoInfo ready = info;
            ready.thumbPath = path;
            done(ready);
        });
    }, task_continuation_context::use_current());
}

}} // namespace WhatsApp::Outbox
