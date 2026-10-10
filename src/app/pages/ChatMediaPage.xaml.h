#pragma once

// Медиа, документы, ссылки и аудио чата (перенос раздела медиа ChatInfoPage
// Sup). Параметр перехода - jid. Объект страницы - свой на каждое открытие
// (WaSession::createChatMediaView): DataContext в OnNavigatedTo, deleteLater
// в OnNavigatedFrom.
//
// Здесь - то, что требует XAML: вкладка показана - её первая страница
// (ChatMediaView::activate), строка у конца списка - следующая
// (ContainerContentChanging -> loadMore), сетка - по три в ряд (ширина
// клетки - треть ширины), нажатие - ChatMediaView::open (просмотр, система,
// браузер - по сигналам), удержание - «показать в чате».

#include "pages/ChatMediaPage.g.h"

namespace wa {
class ChatMediaModel;
}

namespace WhatsApp
{
    public ref class ChatMediaPage sealed
    {
    public:
        ChatMediaPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnTabChanged(Platform::Object ^sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs ^e);
        void OnItemClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void OnItemHolding(Platform::Object ^sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs ^e);
        void OnItemRightTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::RightTappedRoutedEventArgs ^e);
        void OnGridSizeChanged(Platform::Object ^sender, Windows::UI::Xaml::SizeChangedEventArgs ^e);
        void showMenu(Platform::Object ^list, Windows::UI::Xaml::FrameworkElement ^source);
        void watchEnd(Windows::UI::Xaml::Controls::ListViewBase ^list);
        void openDocument(const QString &path);
    };
}
