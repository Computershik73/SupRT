#pragma once

// Вход (Pages/LoginPage.xaml.cs C#). Всё состояние - в WaSession: QR, тексты,
// код привязки, подсказка про прокси через 30 с без кода. Переход на главную
// после входа делает App (сигнал opened), здесь - только фокус и ссылка на
// настройки сети.

#include "pages/LoginPage.g.h"

namespace WhatsApp
{
    public ref class LoginPage sealed
    {
    public:
        LoginPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnLoaded(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnNetworkSettings(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
    };
}
