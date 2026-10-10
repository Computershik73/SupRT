#pragma once

// Настройки (Pages/SettingsPage.xaml.cs C#). Всё состояние и правила - в
// SettingsView (client/settingsview.h); здесь - объект страницы на время
// показа (DataContext = qx::wrap в OnNavigatedTo, deleteLater в
// OnNavigatedFrom), сообщения, подтверждение выхода и переходы.

#include "pages/SettingsPage.g.h"

namespace WhatsApp
{
    public ref class SettingsPage sealed
    {
    public:
        SettingsPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnLog(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnAbout(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnLogout(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        // ui2: блок «учётная запись» - свой профиль.
        void OnAccountTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void toLogin();
    };
}
