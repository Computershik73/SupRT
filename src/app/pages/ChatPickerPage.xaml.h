#pragma once

// Выбор чата для пересылки (Pages/ChatPickerPage.xaml.cs C#-приложения):
// параметр перехода - «чат\nid сообщения».
//
// Свой объект на одно открытие (wa::ForwardView): создаётся в OnNavigatedTo,
// отпускается (deleteLater) в OnNavigatedFrom. Нажатая строка - по
// qx::rowOf в момент нажатия; переслали - назад, в чат.

#include "pages/ChatPickerPage.g.h"

namespace wa {
class ForwardView;
}

namespace WhatsApp
{
    public ref class ChatPickerPage sealed
    {
    public:
        ChatPickerPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnPicked(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);

        QPointer<wa::ForwardView> view_;
    };
}
