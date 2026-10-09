#include "pch.h"
#include "media/imageloader.h"

#include <robuffer.h>

#include <deque>
#include <exception>
#include <list>
#include <map>
#include <string>
#include <vector>

#include "media/bitmap.h"

#include "media/imagesize.h"
#include "media/lovit.h"
#include "media/webp.h"
#include "log/log.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace WhatsApp {
namespace {

const size_t kBudgetBytes = 24 * 1024 * 1024;

struct Entry {
    std::wstring key;
    std::wstring path;
    ImageSource ^image;
    size_t bytes;
};

struct Request {
    std::wstring key;           // пусто - картинка из байтов, без кэша
    String ^path;
    int side;
    int pixelWidth;             // DecodePixelWidth BitmapImage (0 - не задавать)
    int pixelHeight;            // DecodePixelHeight (0 - не задавать)
    QByteArray bytes;
    ImageLoader::Done done;     // у картинки из байтов - свой ответ

    Request() : side(0), pixelWidth(0), pixelHeight(0) {}
};

struct State {
    std::list<Entry> lru;      // спереди - свежие
    std::map<std::wstring, std::list<Entry>::iterator> index;
    std::map<std::wstring, std::vector<ImageLoader::Done> > waiting;
    std::deque<Request> queue;
    size_t bytes;
    bool busy;

    State() : bytes(0), busy(false) {}
};

// В куче и навсегда: статические деструкторы на WP8.1 не выполняются, а на
// столе отпустили бы картинки после разбора XAML.
State *g_state = new State();

std::wstring keyFor(String ^path, int side)
{
    return std::wstring(path->Data(), path->Length()) + L"|" + std::to_wstring(side);
}

size_t weightOf(int side)
{
    // Неизвестный размер (0) считаем как 480: худшее, что бывает у аватарок.
    const size_t s = side > 0 ? size_t(side) : 480;
    return s * s * 4;
}

void evictTo(size_t budget)
{
    State &st = *g_state;
    while (st.bytes > budget && !st.lru.empty()) {
        const Entry &last = st.lru.back();
        st.bytes -= last.bytes;
        st.index.erase(last.key);
        st.lru.pop_back();
    }
}

void remember(const std::wstring &key, String ^path, int side, ImageSource ^image)
{
    State &st = *g_state;
    if (st.index.count(key))
        return;
    Entry e;
    e.key = key;
    e.path.assign(path->Data(), path->Length());
    e.image = image;
    e.bytes = weightOf(side);
    st.lru.push_front(e);
    st.index[key] = st.lru.begin();
    st.bytes += e.bytes;
    evictTo(kBudgetBytes);
}

void next();
void finish(const Request &r, ImageSource ^image);

// BitmapImage из потока в начале (JPEG, PNG, GIF - всё, что знает система).
void bitmapFrom(const Request &r, IRandomAccessStream ^stream)
{
    BitmapImage ^bitmap = ref new BitmapImage();
    if (r.pixelWidth > 0)
        bitmap->DecodePixelWidth = r.pixelWidth;
    if (r.pixelHeight > 0)
        bitmap->DecodePixelHeight = r.pixelHeight;
    task<void> decoding;
    try {
        decoding = create_task(bitmap->SetSourceAsync(stream));
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    decoding.then([r, bitmap, stream](task<void> decoded) {
        try {
            decoded.get();
            finish(r, bitmap);
        } catch (Exception ^) {
            finish(r, nullptr);  // не картинка
        }
    }, task_continuation_context::use_current());
}

// WebP: разбор - на рабочем потоке (LovitWebP, сразу в размер), картинка -
// на потоке окна (WriteableBitmap). Библиотеки нет - пусто, как у C#.
// Продолжение - от задачи, а не от значения: что бы ни сорвалось (нет памяти
// на разбор или на WriteableBitmap), finish() вызывается, и очередь
// картинок не встаёт навсегда.
void decodeWebP(const Request &r, const QByteArray &data)
{
    const wa::media::WebPApi *api = wa::media::webpApi();
    if (api == nullptr) {
        finish(r, nullptr);
        return;
    }
    const int side = r.side;
    task<wa::media::Pixels> decoding;
    try {
        decoding = create_task([api, data, side]() {
            return wa::media::decodeWebP(api, data, side);
        });
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    decoding.then([r](task<wa::media::Pixels> decoded) {
        ImageSource ^image = nullptr;
        try {
            image = Bitmaps::fromPixels(decoded.get());
        } catch (Exception ^e) {
            wa::Log::write(QStringLiteral("mem"), QStringLiteral("WebP не показать: ") + qx::str(e->Message).simplified());
        } catch (const std::exception &) {
            wa::Log::write(QStringLiteral("mem"), QStringLiteral("WebP не показать: нет памяти"));
        }
        finish(r, image);
    }, task_continuation_context::use_current());
}

// Байты - в поток в памяти, оттуда - BitmapImage (как DecodeAsync в C#).
void decodeBytes(const Request &r)
{
    if (wa::media::isWebP(r.bytes)) {
        decodeWebP(r, r.bytes);
        return;
    }
    InMemoryRandomAccessStream ^stream = ref new InMemoryRandomAccessStream();
    DataWriter ^writer = ref new DataWriter(stream);
    task<unsigned int> stored;
    try {
        writer->WriteBytes(ArrayReference<unsigned char>(
            reinterpret_cast<unsigned char *>(const_cast<char *>(r.bytes.constData())), unsigned(r.bytes.size())));
        stored = create_task(writer->StoreAsync());
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    stored.then([r, writer, stream](task<unsigned int> done) {
        try {
            done.get();
            writer->DetachStream();
            stream->Seek(0);
        } catch (Exception ^) {
            finish(r, nullptr);
            return;
        }
        bitmapFrom(r, stream);
    }, task_continuation_context::use_current());
}

// Байты буфера - копией (буфер WinRT на рабочий поток не отдаём).
QByteArray bufferBytes(IBuffer ^buffer, unsigned int limit)
{
    IBufferByteAccess *access = nullptr;
    if (buffer == nullptr || FAILED(reinterpret_cast<IUnknown *>(buffer)->QueryInterface(
                                 __uuidof(IBufferByteAccess), reinterpret_cast<void **>(&access))))
        return QByteArray();
    byte *bytes = nullptr;
    QByteArray copy;
    if (SUCCEEDED(access->Buffer(&bytes)) && bytes != nullptr)
        copy = QByteArray(reinterpret_cast<const char *>(bytes), int(qMin(buffer->Length, limit)));
    access->Release();
    return copy;
}

// Файл прочитан целиком (как FromFileAsync в C#): WebP - своим разбором,
// остальное - системным.
void decodeFile(const Request &r, IBuffer ^buffer)
{
    if (wa::media::isWebP(bufferBytes(buffer, 12))) {
        decodeWebP(r, bufferBytes(buffer, buffer->Length));
        return;
    }
    InMemoryRandomAccessStream ^stream = ref new InMemoryRandomAccessStream();
    task<unsigned int> written;
    try {
        written = create_task(stream->WriteAsync(buffer));
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    written.then([r, stream](task<unsigned int> done) {
        try {
            done.get();
            stream->Seek(0);
        } catch (Exception ^) {
            finish(r, nullptr);
            return;
        }
        bitmapFrom(r, stream);
    }, task_continuation_context::use_current());
}

void finish(const Request &r, ImageSource ^image)
{
    State &st = *g_state;
    if (r.key.empty()) {
        st.busy = false;
        if (r.done)
            r.done(image);
        next();
        return;
    }
    if (image != nullptr)
        remember(r.key, r.path, r.side, image);
    std::vector<ImageLoader::Done> callbacks;
    std::map<std::wstring, std::vector<ImageLoader::Done> >::iterator it = st.waiting.find(r.key);
    if (it != st.waiting.end()) {
        callbacks.swap(it->second);
        st.waiting.erase(it);
    }
    st.busy = false;
    for (size_t i = 0; i < callbacks.size(); ++i)
        callbacks[i](image);
    next();
}

void next()
{
    State &st = *g_state;
    if (st.busy || st.queue.empty())
        return;
    const Request r = st.queue.front();
    st.queue.pop_front();
    st.busy = true;

    if (r.key.empty()) {
        decodeBytes(r);
        return;
    }

    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(r.path));
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    open.then([](StorageFile ^file) {
        return FileIO::ReadBufferAsync(file);
    }).then([r](task<IBuffer ^> read) {
        IBuffer ^buffer = nullptr;
        try {
            buffer = read.get();
        } catch (Exception ^) {
            finish(r, nullptr);     // файла нет или не прочитать
            return;
        }
        decodeFile(r, buffer);
    }, task_continuation_context::use_current());
}

} // namespace

void ImageLoader::load(String ^path, int side, const Done &done)
{
    if (path == nullptr || path->IsEmpty()) {
        if (done)
            done(nullptr);
        return;
    }
    State &st = *g_state;
    const std::wstring key = keyFor(path, side);
    std::map<std::wstring, std::list<Entry>::iterator>::iterator hit = st.index.find(key);
    if (hit != st.index.end()) {
        st.lru.splice(st.lru.begin(), st.lru, hit->second);     // свежая
        if (done)
            done(hit->second->image);
        return;
    }
    std::map<std::wstring, std::vector<Done> >::iterator pending = st.waiting.find(key);
    if (pending != st.waiting.end()) {
        if (done)
            pending->second.push_back(done);
        return;
    }
    std::vector<Done> callbacks;
    if (done)
        callbacks.push_back(done);
    st.waiting[key] = callbacks;
    Request r;
    r.key = key;
    r.path = path;
    r.side = side;
    r.pixelWidth = side;
    st.queue.push_back(r);
    next();
}

void ImageLoader::fromBytes(const QByteArray &data, int side, const Done &done)
{
    if (data.isEmpty()) {
        if (done)
            done(nullptr);
        return;
    }
    // Размер, заявленный отправителем, - до разбора (core/media/imagesize):
    // маленькое - как есть, большое - в side по большей стороне,
    // невозможное - не разбираем.
    const wa::media::DecodeBox box = wa::media::previewBox(data, side);
    if (box.refused) {
        wa::Log::write(QStringLiteral("mem"), QStringLiteral("превью не разобрано: заявлено %1×%2")
                       .arg(box.width).arg(box.height));
        if (done)
            done(nullptr);
        return;
    }
    Request r;
    r.side = side;
    r.pixelWidth = box.pixelWidth;
    r.pixelHeight = box.pixelHeight;
    r.bytes = data;
    r.done = done;
    g_state->queue.push_back(r);
    next();
}

void ImageLoader::forget(String ^path)
{
    if (path == nullptr)
        return;
    State &st = *g_state;
    const std::wstring p(path->Data(), path->Length());
    for (std::list<Entry>::iterator it = st.lru.begin(); it != st.lru.end();) {
        if (it->path == p) {
            st.bytes -= it->bytes;
            st.index.erase(it->key);
            it = st.lru.erase(it);
        } else {
            ++it;
        }
    }
}

void ImageLoader::trim()
{
    // Система сказала, что памяти в обрез: половину записей - сразу, самые
    // давние (TrimForMemoryPressure в C#).
    State &st = *g_state;
    const size_t keep = st.lru.size() / 2;
    while (st.lru.size() > keep) {
        const Entry &last = st.lru.back();
        st.bytes -= last.bytes;
        st.index.erase(last.key);
        st.lru.pop_back();
    }
    wa::Log::write(QStringLiteral("mem"), QStringLiteral("кэш картинок урезан до ") + QString::number(st.lru.size())
                   + QStringLiteral(", ") + QString::number(st.bytes / 1024) + QStringLiteral(" КБ"));
}

} // namespace WhatsApp
