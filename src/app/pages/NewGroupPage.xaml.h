#pragma once

// Новая группа (Pages/NewGroupPage.xaml.cs C#). Состояние - в NewGroupView
// (client/newgroupview.h); здесь - объект на время показа, отмеченные
// участники (SelectedItems -> qx::rowOf -> jid), доступность кнопки
// «создать» и переход в созданную группу с уборкой себя из истории.

#include "pages/NewGroupPage.g.h"

namespace WhatsApp
{
    public ref class NewGroupPage sealed
    {
    public:
        NewGroupPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnSelectionChanged(Platform::Object ^sender, Windows::UI::Xaml::Controls::SelectionChangedEventArgs ^e);
        void OnCreate(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void openGroup(Platform::String ^jid);
        void updateCreateButton();
    };
}
