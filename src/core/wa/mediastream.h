#pragma once

// Вложение кусками - для видео, не дожидаясь закачки (Core/Media/
// RemoteStream.cs C#-приложения, оттуда - из Lovit-WP).
//
// Снаружи проигрыватель видит обычный файл (app/media/remotestream -
// IRandomAccessStream), а внутри - докачка кусками по мере надобности: кусок
// берёт ядро (wa_stream_read), оно само просит у CDN нужный диапазон вместе
// с предыдущим блоком (вектором для расшифровки AES-CBC) и отдаёт уже
// открытые байты. Тем же путём идут TLS (LovitTls) и прокси. Отдать
// проигрывателю ссылку нельзя: до CDN он не дошёл бы своей проверкой
// сертификатов, а расшифровать не смог бы вовсе. Перемотка - просто чтение с
// другого места; разбор MP4 остаётся на проигрывателе.
//
// Здесь - всё, что не WinRT:
//   * StreamSource - открытый в ядре поток, один на все копии: проигрыватель
//     вправе читать из нескольких мест сразу (CloneStream), а поток ядра
//     общий, и чтения идут по одному (ядро и само читает один поток по
//     одному). Закрывает его владелец (страница видео) один раз; после
//     закрытия чтение отдаёт «конец»;
//   * StreamReader - позиция и запас одной копии: берём не меньше 512 КБ за
//     раз, и подряд идущие чтения бьют в уже взятый кусок. Каждый кусок -
//     новое соединение с рукопожатием, поэтому мелкие куски дороги; слишком
//     крупные задерживают начало показа. Запрошенное за концом файла
//     обрезается.
//   * streamLane() - свои рабочие потоки для чтений: wa_stream_read ждёт
//     сети, а поток окна не ждёт никогда. Свои, а не общая очередь загрузок
//     ядра: скачивание голосового или стикера не должно останавливать
//     идущее видео. Два потока: зависшее чтение одного ролика не держит
//     следующий. Очередь живёт до конца процесса (в куче: проигрыватель
//     может спросить кусок и после ухода страницы).
//
// Закрытие не ждёт идущего чтения. Чтение кусок держит в ядре долго (сеть,
// а у просроченного вложения - ещё и просьба к телефону выложить заново), и
// ждущее его закрытие заняло бы второй поток чтений как раз тогда, когда он
// нужен следующему ролику. Поэтому close() только ставит отметку «закрыт»:
// новые чтения сразу отдают «конец», ждущие своей очереди к ядру
// отпускаются тут же, а сам wa_stream_close делает тот, кто последним
// выходит из ядра, - идущее чтение, вернувшись, или close(), если чтения
// нет. Так wa_stream_close зовётся ровно один раз и никогда - одновременно
// с wa_stream_read. Зовут close() всё же не на потоке окна (в ядро на нём
// не ходят), а через closeSource(): свой поток закрытий, который никогда
// ничего не ждёт. Деструктор закрывает поток, если владелец не успел, - к
// тому времени чтений нет (каждое держит источник), так что закрытие
// мгновенно.

#include <QtCore/QByteArray>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QWaitCondition>

#include <memory>

#include "wa_core.h"

namespace wa {

class CallLane;

class StreamSource
{
public:
    // stream - открытый wa_stream_open; источник закроет его сам.
    StreamSource(wa_stream *stream, quint64 size, const QString &mime);
    virtual ~StreamSource();

    // Размер и тип из wa_stream_info.
    quint64 size() const { return size_; }
    QString mime() const { return mime_; }

    // Рабочий поток. Байт прочитано; 0 - поток закрыт; < 0 - сбой (error).
    // Чтения - по одному: следующее ждёт, пока идущее не выйдет из ядра (или
    // пока поток не закроют - тогда сразу 0).
    int read(quint64 at, char *buffer, int count, QString *error);
    // Закрыть (один раз; дальше read() отдаёт 0). Не ждёт: если чтение сейчас
    // в ядре, поток в ядре закроет оно, вернувшись. Рабочий поток
    // (closeSource()).
    void close();
    // Закрытие уже попросили (даже если идущее чтение ещё не вернулось).
    bool isClosed() const;

protected:
    // Для подделок в тестах: источник без ядра.
    StreamSource(quint64 size, const QString &mime);
    // Само чтение и само закрытие (в тестах - подделка). Зовутся не под
    // замком и никогда одновременно: readStream - только пока поток не
    // закрыт, closeStream - один раз, когда чтения в ядре нет.
    virtual int readStream(quint64 at, char *buffer, int count, QString *error);
    virtual void closeStream();

private:
    // Короткий замок состояния: под ним только отметки, не вызовы ядра.
    mutable QMutex mutex_;
    QWaitCondition idle_;
    bool reading_;      // чтение сейчас в ядре
    bool closing_;      // close() позвали: новых чтений нет
    bool closed_;       // поток в ядре закрыт (или его не было)

    wa_stream *stream_;
    quint64 size_;
    QString mime_;

    StreamSource(const StreamSource &);
    StreamSource &operator=(const StreamSource &);
};

class StreamReader
{
public:
    enum { kBlock = 512 * 1024 };

    explicit StreamReader(const std::shared_ptr<StreamSource> &source, quint64 position = 0);

    const std::shared_ptr<StreamSource> &source() const { return source_; }
    quint64 position() const;
    void seek(quint64 position);

    // Рабочий поток. До count байт с at (за концом файла - обрезано), из
    // запаса или новым куском; позиция встаёт за прочитанным. Пусто - конец
    // файла или сбой (тогда failed = true, причина - в журнале).
    QByteArray read(quint64 at, quint32 count, bool *failed);

    // Копия ушла (Close у IRandomAccessStream): запас больше не нужен.
    void drop();

private:
    QByteArray fromWindow(quint64 at, quint32 count) const;

    std::shared_ptr<StreamSource> source_;
    mutable QMutex mutex_;
    quint64 position_;
    QByteArray window_;
    quint64 windowAt_;
};

// Источник из ответа wa_stream_info ({"size","mime"}); тип по умолчанию -
// video/mp4, как у ядра.
std::shared_ptr<StreamSource> streamSourceFrom(wa_stream *stream, const QByteArray &info);

// Рабочие потоки чтений (см. выше); с любого потока.
CallLane *streamLane();
// Закрыть источник не на этом потоке, а на своём потоке закрытий (один,
// до конца процесса): close() ничего не ждёт, так что этот поток не
// занимается надолго, и закрытие не встаёт в очередь за чтениями. С любого
// потока; пустой - ничего.
void closeSource(const std::shared_ptr<StreamSource> &source);

} // namespace wa
