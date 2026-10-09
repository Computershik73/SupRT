#pragma once

// Вход (Pages/LoginPage.xaml.cs C#). Всё состояние - в WaSession: QR, тексты,
// код привязки, подсказка про прокси через 30 с без кода. Переход на главную
// после входа делает App (сигнал opened), здесь - фокус, ссылка на настройки
// сети и то, что App не видит: вход завершился, пока впереди была другая
// страница (настройки сети), - тогда, вернувшись («назад»), страница сама
// уходит на главную, как OnState(State) в OnNavigatedTo C#. Новым переходом
// сюда приходят после выхода, когда ядро ещё не прислало logged_out, - тогда
// не уходит.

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
        // Нажали на код: коды кончились («закрыто») - новые.
        void OnQrTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        // Уже связано и соединено - на главную, вход из истории убрать.
        void leaveIfSignedIn();
    };
}
