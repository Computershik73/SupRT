#pragma once

// Фотография на весь экран (Pages/PhotoPage.xaml.cs C#-приложения):
// параметр перехода - «чат\nid» сообщения.
//
// Разбирается не крупнее 1600 точек - больше экрану показать негде, а память
// телефона не резиновая (правило из Lovit). Файл даёт MediaView: уже
// скачанный - сразу, иначе качает сейчас (кольцо ожидания); подпись - тоже
// оттуда. Здесь - только XAML: картинка через ImageLoader, размер картинки
// по видимой части и двойное нажатие (на 8.1 - ZoomToFactor, на Windows 10 -
// ChangeView: ZoomToFactor там устарел).
//
// Объект страницы - свой на каждое открытие (WaSession::createMediaView),
// DataContext в OnNavigatedTo, deleteLater в OnNavigatedFrom.
//
// ui1 (Sup MediaPage.qml): просмотр ходит по фото и видео чата
// (MediaView::openGallery): «старше» / «новее» на нижней панели, сверху -
// кто прислал, когда и «N из M». На шаге картинка - сначала превью из
// сообщения, потом файл (качается только то, что на экране); увеличение -
// снова 1. «Сохранить» - копия куда укажет человек (FilePicking::saveCopy),
// «показать в чате» - чат у этого сообщения (ChatPage::show), «открыть в
// приложении» - выбор приложения системой. Параметр «file\n<путь>» - один
// файл без чата (большая аватарка сведений): ни шагов, ни «показать в чате».
//
// ui3 (Sup: строка состояния спрятана, пока поверх просмотр): системная
// строка телефона прячется на время страницы (SystemTray::setViewerShown;
// к видео и обратно - остаётся спрятанной).

#include "pages/PhotoPage.g.h"

namespace WhatsApp
{
    public ref class PhotoPage sealed
    {
    public:
        PhotoPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnDoubleTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::DoubleTappedRoutedEventArgs ^e);
        void OnZoomerSizeChanged(Platform::Object ^sender, Windows::UI::Xaml::SizeChangedEventArgs ^e);
        void fitPicture();

        // ===== ui1 =====
        void OnPictureTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnWatchVideo(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnSave(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnShowInChat(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnOpenWith(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void showPreview();
        void showPhoto();
        void resetZoom();
        bool full_;     // на экране уже файл, а не превью
        // ===== /ui1 =====
    };
}
