using System;
using Windows.ApplicationModel;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Media.Imaging;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;

namespace WhatsApp.Pages
{
    public sealed partial class AboutPage : Page
    {
        public AboutPage()
        {
            InitializeComponent();
        }

        protected override void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            // Как в Lovit: пользователю — три первых числа версии, четвёртое
            // (номер сборки) растёт само и снаружи не нужно.
            PackageVersion v = Package.Current.Id.Version;
            VersionText.Text = "версия " + v.Major + "." + v.Minor + "." + v.Build;
            CoreText.Text = WaClient.CoreVersion;
#if WINDOWS_PHONE_APP
            Logo.Source = new BitmapImage(new Uri("ms-appx:///Assets/Logo.png"));
#else
            Logo.Source = new BitmapImage(new Uri("ms-appx:///Assets/Square150x150Logo.png"));
#endif

            if ((e.Parameter as string) == "core-failed")
            {
                Problem.Text = "Ядро (WaCore.dll) не запустилось — пакет собран без него или повреждён. Подробности в журнале.";
                Problem.Visibility = Visibility.Visible;
            }
        }
    }
}
