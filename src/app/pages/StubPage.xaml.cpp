#include "pch.h"
#include "pages/StubPage.xaml.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI::Xaml::Navigation;

StubPage::StubPage()
{
    InitializeComponent();
}

void StubPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    String ^title = dynamic_cast<String ^>(e->Parameter);
    TitleText->Text = title;     // nullptr - пустая строка
}
