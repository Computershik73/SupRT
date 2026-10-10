#pragma once

// Видео (Pages/VideoPage.xaml.cs C#-приложения): параметр перехода -
// «чат\nid» сообщения.
//
// Потоком, не дожидаясь закачки: проигрыватель читает RemoteStream
// (app/media/remotestream), а тот берёт у ядра ровно те куски, которые
// просят, расшифровывая их на лету. Перемотка - просто чтение с другого
// места. Если поток не открылся или размер ролика неизвестен (так бывает у
// старых сообщений), MediaView качает файл целиком, и проигрыватель играет
// его. GIF крутится по кругу.
//
// Кнопки свои (у проигрывателя 8.1 встроенных нет): играть/пауза, ползунок
// и время - раз в 500 мс по таймеру; ползунок, сдвинутый человеком, -
// перемотка (сдвиг таймером перемоткой не считается). Нажатие на видео
// прячет и показывает кнопки.
//
// Уход со страницы: таймер - стоп, проигрыватель отпускает источник, поток
// ядра закрывается (MediaView::close - на рабочем потоке).
//
// ui3 (Sup): пока страница на экране, системная строка телефона спрятана
// (SystemTray::setViewerShown), как у просмотра фото.

#include "pages/VideoPage.g.h"

namespace wa {
class MediaView;
}

namespace WhatsApp
{
    public ref class VideoPage sealed
    {
    public:
        VideoPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnVideoTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnStateChanged(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnOpened(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnFailed(Platform::Object ^sender, Windows::UI::Xaml::ExceptionRoutedEventArgs ^e);
        void OnEnded(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnPlayPause(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnSeek(Platform::Object ^sender,
                    Windows::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs ^e);

        wa::MediaView *view();
        void startPlayer();
        void openFile(const QString &path);
        void showPosition();

        Windows::UI::Xaml::DispatcherTimer ^ticker_;
        bool seeking_;
        bool left_;
    };
}
