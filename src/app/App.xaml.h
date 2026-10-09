#pragma once

// Приложение: запуск Qt и ядра, первая страница, кнопка «назад», сон и
// пробуждение (App.xaml.cs C#-приложения).
//
// Qt и всё, что видит XAML, живут на потоке окна: qx::initialize() -
// первым делом, а выход - только qx::quit(), никогда Application::Exit()
// (мост, QtXaml.h). Запуск собран в ensureStarted() и зовётся и из
// OnLaunched, и из OnActivated: на WP8.1 продолжение выбора файла и запуск
// из уведомления могут прийти через OnActivated в свежий процесс.
//
// client/ - обычный Qt и мост позвать не может, поэтому всё, что знает
// только WinRT (LocalState, версия пакета, телефон ли это, LocalSettings
// C#-приложения), подаётся отсюда, и отсюда же объект регистрируется для
// q:Q.Context="wa".
//
// Сон и пробуждение, сеть: пробуждение и вернувшаяся сеть
// (NetworkInformation.NetworkStatusChanged) будят только ждущий повтора цикл
// соединения (WaSession::networkUp), а не «закрыто» - после 440 (сессию
// открыли в другом месте) это выбило бы того; перед сном приложение уже не
// впереди («не в сети»). Впереди ли оно - по видимости окна и его активности
// (Window.Activated): на столе видимое окно бывает позади других.
//
// Памяти в обрез (MemoryManager.AppMemoryUsageIncreased, ступень High - и на
// 8.1, и на Windows 10): строка в журнал и половина кэша картинок прочь, как
// в C#. Событие приходит не обязательно на поток окна, а кэш картинок живёт
// только на нём - поэтому через диспетчер окна.
//
// Падение (UnhandledException) - строка «crash» и запись на диск сразу:
// «потом» не наступит. Незамеченного срыва задачи, как в C#
// (TaskScheduler.UnobservedTaskException), у C++/CX нет: брошенная задача
// PPL с исключением роняет процесс сама, поэтому каждая цепочка задач здесь
// заканчивается продолжением, которое исключение забирает.

#include "App.g.h"

namespace wa {
class WaSession;
}

namespace WhatsApp
{
    ref class App sealed
    {
    public:
        App();
        virtual void OnLaunched(Windows::ApplicationModel::Activation::LaunchActivatedEventArgs ^e) override;
        virtual void OnActivated(Windows::ApplicationModel::Activation::IActivatedEventArgs ^args) override;

    internal:
        // Сессия (контекст "wa"); nullptr, если ядро не запустилось.
        static wa::WaSession *session();

    private:
        void ensureStarted();
        Windows::UI::Xaml::Controls::Frame ^ensureFrame();
        void navigateFirst(Windows::UI::Xaml::Controls::Frame ^frame);
        void OnSuspending(Platform::Object ^sender, Windows::ApplicationModel::SuspendingEventArgs ^e);
        void OnResuming(Platform::Object ^sender, Platform::Object ^e);
        void OnUnhandledException(Platform::Object ^sender, Windows::UI::Xaml::UnhandledExceptionEventArgs ^e);
        void watchMemory();
        // Сеть вернулась - ядру (WaSession::networkUp), раз на процесс.
        void watchNetwork();
    };
}
