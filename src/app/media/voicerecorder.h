#pragma once

// Запись голосового с микрофона (Core/Media/VoiceRecorder.cs C#-приложения).
//
// Пишется WAV - PCM 16 кГц, моно, 16 бит - в папку исходящих: его ядро
// перекладывает в Ogg/Opus (wa_voice_encode), потому что голосовые WhatsApp
// только такие, а кодировать Opus система не умеет. Если WAV записать не
// дают (кодировщика нет, профиль не принят), пишется M4A (AAC): такое
// голосовое телефоны тоже играют, хоть оно и не «родное».
//
// MediaCapture - только звук. Первый раз система спрашивает, можно ли
// приложению микрофон (на Windows 10 - окном согласия, на 8.1 - по
// манифесту); отказ - E_ACCESSDENIED, его страница показывает своим текстом
// (denied).
//
// Палец могут отпустить, пока микрофон ещё заводится: cancel() тогда только
// отмечается, и запись выбрасывается сразу, как заведётся, - без ответа
// start() (страница о ней уже забыла). В C# такая запись при уходе со
// страницы оставалась идти.
//
// Всё асинхронно (WinRT), без ожиданий на потоке окна; ответы - на нём.
// MediaCapture - объект «не гибкий» (живёт в своём контексте): в членах и
// замыканиях он держится через Platform::Agile, иначе компилятор
// предупреждает о маршалинге (C4451), хотя все продолжения - на потоке окна.
// Время записи считает чат (ChatSession::recordStarted): с того мига, как
// микрофон завёлся, как Elapsed в C#.

#include <functional>

#include <QtCore/QString>

namespace WhatsApp
{
    ref class VoiceRecorder sealed
    {
    internal:
        // error пусто - пишется; denied - микрофон не дали.
        typedef std::function<void (const QString &error, bool denied)> Started;
        // file nullptr - не вышло (error).
        typedef std::function<void (Windows::Storage::StorageFile ^file, const QString &error)> Stopped;

        VoiceRecorder();

        void start(const Started &done);
        // Остановить; файл записи - отправлять.
        void stop(const Stopped &done);
        // Остановить и выбросить файл.
        void cancel();

        bool isRecording() { return capture_.Get() != nullptr; }
        // Записано WAV (иначе M4A).
        bool isWav() { return wav_; }

        typedef Platform::Agile<Windows::Media::Capture::MediaCapture ^> Capture;

    private:
        void recordWav(Capture capture, const Started &done);
        void recordM4a(Capture capture, const QString &why, const Started &done);
        void started(Capture capture, bool wav, const Started &done);
        void failed(Capture capture, const QString &error, bool denied, const Started &done);

        Capture capture_;                       // не пусто - пишется
        Windows::Storage::StorageFile ^file_;
        bool wav_;
        bool starting_;
        bool cancelled_;
    };
}
