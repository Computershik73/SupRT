#include "pch.h"
#include "media/imageloader.h"

#include <deque>
#include <list>
#include <map>
#include <string>
#include <vector>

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
    std::wstring key;
    String ^path;
    int side;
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

void finish(const Request &r, ImageSource ^image)
{
    State &st = *g_state;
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

    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(r.path));
    } catch (Exception ^) {
        finish(r, nullptr);
        return;
    }
    open.then([](StorageFile ^file) {
        return file->OpenReadAsync();
    }).then([r](task<IRandomAccessStreamWithContentType ^> opened) {
        IRandomAccessStreamWithContentType ^stream = nullptr;
        try {
            stream = opened.get();
        } catch (Exception ^) {
            finish(r, nullptr);     // файла нет или не прочитать
            return;
        }
        BitmapImage ^bitmap = ref new BitmapImage();
        if (r.side > 0)
            bitmap->DecodePixelWidth = r.side;
        create_task(bitmap->SetSourceAsync(stream)).then([r, bitmap](task<void> decoded) {
            try {
                decoded.get();
                finish(r, bitmap);
            } catch (Exception ^) {
                finish(r, nullptr);  // не картинка (или WebP - третья очередь)
            }
        }, task_continuation_context::use_current());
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
    st.queue.push_back(r);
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
    evictTo(g_state->bytes / 2);
}

} // namespace WhatsApp
