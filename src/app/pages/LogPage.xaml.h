#pragma once

// Журнал (Pages/LogPage.xaml.cs C#, оттуда - из Lovit): то, что было до
// падения, лежит в файле - его и показываем, а сохранить можно туда, куда
// разрешит система (app/platform/filepicking). Чтение файла и хвост - в
// LogView (client/logview.h); здесь - объект на время показа, прокрутка к
// концу и выбор места для сохранения.
//
// Прокрутка к концу - после того, как новый текст лёг в разметку: до этого
// ScrollableHeight старый (при первом открытии - ноль), и ChangeView упёрся
// бы в начало. Поэтому сигнал textChanged только ставит отметку, а
// прокручивает SizeChanged текста; таймер - на случай, когда размер не
// сменился (обновили, а новых строк не прибавилось).

#include "pages/LogPage.g.h"

namespace WhatsApp
{
    public ref class LogPage sealed
    {
    public:
        LogPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnSave(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnClear(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnRefresh(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnTextSizeChanged(Platform::Object ^sender, Windows::UI::Xaml::SizeChangedEventArgs ^e);
        void textChanged();
        void scrollToEnd();

        bool scrollPending_;
    };
}
