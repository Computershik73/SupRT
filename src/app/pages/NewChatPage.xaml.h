#pragma once

// Новый чат по номеру (Pages/NewChatPage.xaml.cs C#). Проверка номера - в
// NewChatView (client/newchatview.h); здесь - объект на время показа и
// переход в найденный чат.

#include "pages/NewChatPage.g.h"

namespace WhatsApp
{
    public ref class NewChatPage sealed
    {
    public:
        NewChatPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
    };
}
