#include "pch.h"
#include "media/remotestream.h"

#include <robuffer.h>

#include <cstring>

#include "wa/corecall.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::Storage::Streams;

namespace WhatsApp {
namespace {

// Байты - в буфер проигрывателя; Length - сколько положили.
IBuffer ^put(IBuffer ^buffer, const QByteArray &data)
{
    if (buffer == nullptr)
        buffer = ref new Buffer(unsigned(qMax(1, data.size())));
    const unsigned n = qMin(unsigned(data.size()), buffer->Capacity);
    if (n > 0) {
        IBufferByteAccess *access = nullptr;
        if (SUCCEEDED(reinterpret_cast<IUnknown *>(buffer)->QueryInterface(__uuidof(IBufferByteAccess),
                                                                             reinterpret_cast<void **>(&access)))) {
            byte *target = nullptr;
            if (SUCCEEDED(access->Buffer(&target)) && target != nullptr) {
                memcpy(target, data.constData(), n);
                buffer->Length = n;
            } else {
                buffer->Length = 0;
            }
            access->Release();
            return buffer;
        }
    }
    buffer->Length = 0;
    return buffer;
}

} // namespace

IRandomAccessStream ^RemoteStream::create(const std::shared_ptr<wa::StreamSource> &source)
{
    return ref new RemoteStream(source, 0);
}

RemoteStream::RemoteStream(const std::shared_ptr<wa::StreamSource> &source, unsigned long long position)
    : reader_(std::make_shared<wa::StreamReader>(source, position))
{
}

RemoteStream::~RemoteStream()
{
    if (reader_)
        reader_->drop();
}

bool RemoteStream::CanRead::get()
{
    return true;
}

bool RemoteStream::CanWrite::get()
{
    return false;
}

unsigned long long RemoteStream::Position::get()
{
    return reader_ ? reader_->position() : 0;
}

unsigned long long RemoteStream::Size::get()
{
    return reader_ && reader_->source() ? reader_->source()->size() : 0;
}

void RemoteStream::Size::set(unsigned long long)
{
    // Размер файла - у ядра; проигрыватель его не меняет.
}

void RemoteStream::Seek(unsigned long long position)
{
    if (reader_)
        reader_->seek(position);
}

IRandomAccessStream ^RemoteStream::CloneStream()
{
    // Запас кусков у каждой копии свой, а поток в ядре общий.
    if (!reader_)
        throw ref new ObjectDisposedException();
    return ref new RemoteStream(reader_->source(), reader_->position());
}

IInputStream ^RemoteStream::GetInputStreamAt(unsigned long long position)
{
    if (!reader_)
        throw ref new ObjectDisposedException();
    return ref new RemoteStream(reader_->source(), position);
}

IOutputStream ^RemoteStream::GetOutputStreamAt(unsigned long long)
{
    throw ref new NotImplementedException(L"Поток только для чтения.");
}

IAsyncOperationWithProgress<IBuffer ^, unsigned int> ^RemoteStream::ReadAsync(IBuffer ^buffer, unsigned int count,
                                                                             InputStreamOptions)
{
    // Позиция - в момент вызова, как в C# (AsyncInfo.Run начинал сразу).
    std::shared_ptr<wa::StreamReader> reader = reader_;
    const unsigned long long at = reader ? reader->position() : 0;
    return create_async([reader, buffer, count, at](progress_reporter<unsigned int>) -> task<IBuffer ^> {
        task_completion_event<QByteArray> got;
        if (!reader) {
            got.set(QByteArray());
        } else {
            wa::streamLane()->post([reader, count, at, got]() {
                bool failed = false;
                got.set(reader->read(at, count, &failed));
            });
        }
        return create_task(got).then([buffer](QByteArray data) {
            return put(buffer, data);
        });
    });
}

IAsyncOperationWithProgress<unsigned int, unsigned int> ^RemoteStream::WriteAsync(IBuffer ^)
{
    throw ref new NotImplementedException(L"Поток только для чтения.");
}

IAsyncOperation<bool> ^RemoteStream::FlushAsync()
{
    throw ref new NotImplementedException(L"Поток только для чтения.");
}

} // namespace WhatsApp
