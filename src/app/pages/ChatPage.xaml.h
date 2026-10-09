#pragma once

// Заготовка страницы чата (вторая очередь заменит её целиком): параметр
// перехода - jid, показывается название чата.

#include "pages/ChatPage.g.h"

namespace WhatsApp
{
    public ref class ChatPage sealed
    {
    public:
        ChatPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
    };
}
