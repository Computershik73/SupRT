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
    };
}
