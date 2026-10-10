#pragma once

// Главная: пивот «чаты - контакты - архив» (Pages/MainPage.xaml.cs C#).
//
// Состояние и тексты - в WaSession; здесь только то, что требует XAML-кода:
// переходы, поиск (поле показывается и прячется здесь, текст привязан),
// меню строки по удержанию (MenuFlyout строится кодом, тексты пунктов -
// от состояния чата) и подтверждение удаления.
//
// Строка списка - QModelItem моста; какой это чат, узнаётся по jid из
// модели (qx::rowOf + jidAt) в момент нажатия: номер строки, запомненный
// заранее, мог устареть после вставок выше.
//
// NavigationCacheMode=Required, как в C#: возврат из чата не строит
// страницу и списки заново.

#include "pages/MainPage.g.h"

namespace WhatsApp
{
    public ref class MainPage sealed
    {
    public:
        MainPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnBannerTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnTabChanged(Platform::Object ^sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs ^e);
        void OnChatClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void OnContactClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void OnRowHolding(Platform::Object ^sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs ^e);
        void OnRowRightTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::RightTappedRoutedEventArgs ^e);
        void OnSearch(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnNewChat(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnNewGroup(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnSettings(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnProfile(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);    // ui2
        void OnRefresh(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnLog(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnAbout(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);

        void showRowMenu(Platform::Object ^list, Windows::UI::Xaml::FrameworkElement ^source);
        bool closeSearch();
        // ui1: поиск по сообщениям (MessageSearchPage) - с текстом поиска чатов.
        void OnSearchMessages(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
    };
}
