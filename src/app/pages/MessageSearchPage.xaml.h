#pragma once

// Поиск по сообщениям во всех чатах (перенос SearchPage Sup): параметр
// перехода - с чего начать (текст поиска чатов на главной; пусто - недавние
// поиски). Объект страницы - свой на каждое открытие
// (WaSession::createSearchView): DataContext в OnNavigatedTo, deleteLater в
// OnNavigatedFrom.
//
// Здесь - то, что требует XAML: Enter в строке запоминает запрос и прячет
// клавиатуру, нажатие на недавний поиск ставит его в строку, на найденное -
// открывает чат у этого сообщения (ChatPage «jid\nid»; «назад» - снова сюда,
// к тем же результатам, как у Sup), строка у конца найденного - следующая
// страница.

#include "pages/MessageSearchPage.g.h"

namespace WhatsApp
{
    public ref class MessageSearchPage sealed
    {
    public:
        MessageSearchPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnQueryKeyDown(Platform::Object ^sender, Windows::UI::Xaml::Input::KeyRoutedEventArgs ^e);
        void OnHistoryClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void OnHitClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
    };
}
