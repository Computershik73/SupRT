#pragma once

// Видео потоком - IRandomAccessStream над wa_stream_* (Core/Media/
// RemoteStream.cs C#-приложения, оттуда - из Lovit-WP). Зачем вообще так и
// как берутся куски - в core/wa/mediastream.h; здесь - только сторона WinRT.
//
// Для проигрывателя это обычный файл: он сам просит те отрезки, которые ему
// нужны (ReadAsync), спрашивает размер, перематывает (Seek) и читает из
// нескольких мест сразу (CloneStream, GetInputStreamAt) - у каждой копии
// своя позиция и свой запас (wa::StreamReader), а поток ядра общий
// (wa::StreamSource, под одним замком).
//
// ReadAsync не ждёт ни на каком потоке: чтение уходит в рабочую очередь
// потоков (wa::streamLane(), wa_stream_read ждёт сети), а операция
// завершается из неё, когда кусок пришёл. Проигрыватель зовёт ReadAsync со
// своих потоков, но и с потока окна это было бы безопасно - он не
// блокируется. Байты кладутся в буфер, который дал проигрыватель.
//
// Писать нельзя (WriteAsync, FlushAsync, GetOutputStreamAt - исключение, как
// NotSupportedException в C#). Close (деструктор) отпускает запас копии; сам
// поток ядра закрывает владелец - страница видео (wa::MediaView::close).
//
// Класс не публичный: XAML его не называет, а наружу он выходит только
// интерфейсом IRandomAccessStream (MediaElement::SetSource).

#include <memory>

#include "wa/mediastream.h"

namespace WhatsApp {

ref class RemoteStream sealed : Windows::Storage::Streams::IRandomAccessStream
{
internal:
    // Поток для проигрывателя над открытым источником.
    static Windows::Storage::Streams::IRandomAccessStream ^create(const std::shared_ptr<wa::StreamSource> &source);

public:
    virtual ~RemoteStream();

    virtual property bool CanRead { bool get(); }
    virtual property bool CanWrite { bool get(); }
    virtual property unsigned long long Position { unsigned long long get(); }
    virtual property unsigned long long Size
    {
        unsigned long long get();
        void set(unsigned long long value);
    }

    virtual Windows::Storage::Streams::IInputStream ^GetInputStreamAt(unsigned long long position);
    virtual Windows::Storage::Streams::IOutputStream ^GetOutputStreamAt(unsigned long long position);
    virtual void Seek(unsigned long long position);
    virtual Windows::Storage::Streams::IRandomAccessStream ^CloneStream();

    virtual Windows::Foundation::IAsyncOperationWithProgress<Windows::Storage::Streams::IBuffer ^, unsigned int> ^
    ReadAsync(Windows::Storage::Streams::IBuffer ^buffer, unsigned int count,
              Windows::Storage::Streams::InputStreamOptions options);
    virtual Windows::Foundation::IAsyncOperationWithProgress<unsigned int, unsigned int> ^
    WriteAsync(Windows::Storage::Streams::IBuffer ^buffer);
    virtual Windows::Foundation::IAsyncOperation<bool> ^FlushAsync();

private:
    RemoteStream(const std::shared_ptr<wa::StreamSource> &source, unsigned long long position);

    std::shared_ptr<wa::StreamReader> reader_;
};

} // namespace WhatsApp
