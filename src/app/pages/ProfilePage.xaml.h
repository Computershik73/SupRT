#pragma once

// ui2: свой профиль (Sup MyProfilePage.qml). Всё состояние и правила - в
// ProfileView (client/profileview.h); здесь - объект страницы на время
// показа (DataContext = qx::wrap в OnNavigatedTo, deleteLater в
// OnNavigatedFrom), сообщения и то, что требует WinRT:
//   * нажатие на фото (и «фото» на нижней панели) - меню: «изменить фото»
//     (FilePicking::pickStill: JPEG/PNG; на 8.1 ответ приходит новой
//     активацией - App -> FilePicking::complete; копия в папку исходящих -
//     Outbox::copy, затем ProfileView::setPhoto), «посмотреть» (PhotoPage
//     «file\n<путь>», один файл), «удалить фото» (подтверждение, затем
//     ProfileView::removePhoto);
//   * обрезка до квадрата не нужна: BaileysCPP режет по центру до 640×640.
//
// Открывается из меню главной («профиль») и из блока «учётная запись»
// настроек: Frame->Navigate(TypeName(ProfilePage::typeid)).

#include "pages/ProfilePage.g.h"

namespace WhatsApp
{
    public ref class ProfilePage sealed
    {
    public:
        ProfilePage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnPhotoTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnPhotoClick(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void showPhotoMenu(Windows::UI::Xaml::FrameworkElement ^anchor);
        void pickPhoto();
    };
}
