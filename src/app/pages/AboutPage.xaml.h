#pragma once

// «О приложении» (Pages/AboutPage.xaml.cs C#): версия пакета, версия ядра и -
// с параметром "core-failed" - сообщение, что ядро не запустилось. Эта же
// страница - первая, если WaCore.dll не загрузилась или не создала клиента:
// иначе приложение молча закрывалось бы на заставке.

#include "pages/AboutPage.g.h"

namespace WhatsApp
{
    public ref class AboutPage sealed
    {
    public:
        AboutPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
    };
}
