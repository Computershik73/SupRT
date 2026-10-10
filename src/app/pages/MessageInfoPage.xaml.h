#pragma once

// Сведения о своём сообщении в группе - кто его получил и кто прочитал
// (перенос «Info» Sup). Параметр перехода - «чат\nid». Объект страницы -
// свой на каждое открытие (WaSession::createMessageInfoView): DataContext в
// OnNavigatedTo, deleteLater в OnNavigatedFrom. Всё остальное - привязки.

#include "pages/MessageInfoPage.g.h"

namespace WhatsApp
{
    public ref class MessageInfoPage sealed
    {
    public:
        MessageInfoPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
    };
}
