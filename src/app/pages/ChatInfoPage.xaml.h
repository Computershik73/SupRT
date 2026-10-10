#pragma once

// Сведения о собеседнике или группе (Pages/ChatInfoPage.xaml.cs C#).
// Параметр перехода - jid. Состояние, загрузка и действия - в ChatInfoView
// (client/chatinfoview.h); здесь - объект на время показа, цвет квадрата
// под буквами, подтверждения очистки и удаления и уход в список после
// удаления.
//
// Открывается со страницы чата (заголовок и пункт «сведения» её меню):
// Frame->Navigate(TypeName(ChatInfoPage::typeid), jid).
//
// ui1: нажатие на участника - чат с ним; «медиа, ссылки и документы» -
// ChatMediaPage; большая аватарка - на весь экран (PhotoPage «file\n…»);
// чат LID слит в номер - сведения номера (эта страница из «назад» уходит).
//
// ui2: номер - звонок (platform/calls: можно ли звонить, решает система -
// ChatInfoView::setCanCall), общие группы - нажатие открывает чат группы.

#include "pages/ChatInfoPage.g.h"

namespace WhatsApp
{
    public ref class ChatInfoPage sealed
    {
    public:
        ChatInfoPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnClear(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnDelete(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void toChats();
        // ===== ui1 =====
        void OnAvatarTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnMedia(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnMemberClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void reopenAs(Platform::String ^jid);
        // ===== /ui1 =====
        // ===== ui2 =====
        void OnCall(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnGroupClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        // ===== /ui2 =====
    };
}
