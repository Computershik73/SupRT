#include "pch.h"
#include "pages/AboutPage.xaml.h"

#include "wa/coreapi.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

AboutPage::AboutPage()
{
    InitializeComponent();
}

void AboutPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    // Как в Lovit: пользователю - три первых числа версии, четвёртое (номер
    // сборки) растёт само и снаружи не нужно.
    PackageVersion v = Package::Current->Id->Version;
    VersionText->Text = qx::str(QStringLiteral("версия ") + QString::number(v.Major) + QLatin1Char('.')
                                + QString::number(v.Minor) + QLatin1Char('.') + QString::number(v.Build));
    const QString core = wa::coreVersion();
    CoreText->Text = qx::str(core.isEmpty() ? QStringLiteral("WaCore.dll не загрузилась") : core);
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    Logo->Source = ref new BitmapImage(ref new Uri(L"ms-appx:///Assets/Logo.png"));
#else
    Logo->Source = ref new BitmapImage(ref new Uri(L"ms-appx:///Assets/Square150x150Logo.png"));
#endif

    String ^parameter = dynamic_cast<String ^>(e->Parameter);
    if (parameter != nullptr && String::CompareOrdinal(parameter, L"core-failed") == 0) {
        Problem->Text = L"Ядро (WaCore.dll) не запустилось — пакет собран без него или повреждён. Подробности в журнале.";
        Problem->Visibility = Windows::UI::Xaml::Visibility::Visible;
    }
}
