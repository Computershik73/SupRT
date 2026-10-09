#pragma once

// Заглушка страниц следующих очередей: параметр перехода - заголовок.

#include "pages/StubPage.g.h"

namespace WhatsApp
{
    public ref class StubPage sealed
    {
    public:
        StubPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
    };
}
