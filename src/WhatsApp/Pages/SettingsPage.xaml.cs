using System;
using Windows.Data.Json;
using Windows.UI.Popups;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    public sealed partial class SettingsPage : Page
    {
        public SettingsPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);

            ProxyHost.Text = Settings.ProxyHost;
            ProxyPort.Text = Settings.ProxyPort > 0 ? Settings.ProxyPort.ToString() : "";
            ProxyUser.Text = Settings.ProxyUser;
            ProxyPassword.Password = Settings.ProxyPassword;
            TlsAuto.IsChecked = Settings.TlsBackend == 0;
            TlsLovit.IsChecked = Settings.TlsBackend == 1;
            TlsMbed.IsChecked = Settings.TlsBackend == 2;

            AutoPhotos.IsOn = Settings.AutoDownloadPhotos;
            AnimateStickers.IsOn = Settings.AnimateStickers;
            ShowOnline.IsOn = Settings.ShowOnline;
            FullHistory.IsOn = Settings.FullHistory;
            DetailedLog.IsOn = Settings.DetailedLog;

            AutoPhotos.Toggled += (s, a) => Settings.AutoDownloadPhotos = AutoPhotos.IsOn;
            AnimateStickers.Toggled += (s, a) => Settings.AnimateStickers = AnimateStickers.IsOn;
            ShowOnline.Toggled += (s, a) => Settings.ShowOnline = ShowOnline.IsOn;
            FullHistory.Toggled += (s, a) => Settings.FullHistory = FullHistory.IsOn;
            DetailedLog.Toggled += (s, a) =>
            {
                Settings.DetailedLog = DetailedLog.IsOn;
                Log.DetailedInRelease = DetailedLog.IsOn;
            };

            JsonObject me = WaClient.Current.Me;
            if (me == null && WaClient.Current.IsCreated)
            {
                try { me = await WaClient.Current.RefreshMeAsync(); }
                catch (Exception) { }
            }
            MeName.Text = me != null && me.Str("name").Length > 0 ? me.Str("name") : "не выполнен вход";
            MePhone.Text = me != null ? Formats.Phone(me.Str("jid")) : "";

            await ShowNetworkInfoAsync();
        }

        private async System.Threading.Tasks.Task ShowNetworkInfoAsync()
        {
            try
            {
                JsonObject info = await WaClient.Current.NetworkInfoAsync();
                string lovit = info.Bool("lovitTls") ? "LovitTls есть в пакете" : "LovitTls в этом пакете нет (используется mbedTLS)";
                string session = info.Str("lastSession");
                NetworkInfo.Text = lovit + (session.Length > 0 ? ".\nПоследнее соединение: " + session : ".") +
                                   "\nСостояние: " + WaClient.Current.State;
            }
            catch (Exception error)
            {
                NetworkInfo.Text = error.Message;
            }
        }

        private async void OnSaveNetwork(object sender, RoutedEventArgs e)
        {
            int port;
            int.TryParse((ProxyPort.Text ?? "").Trim(), out port);
            string host = (ProxyHost.Text ?? "").Trim();
            if (host.StartsWith("http://")) host = host.Substring(7);
            if (host.Length > 0 && port <= 0)
            {
                await new MessageDialog("Укажите порт прокси.").ShowAsync();
                return;
            }

            Settings.ProxyHost = host;
            Settings.ProxyPort = port;
            Settings.ProxyUser = ProxyUser.Text ?? "";
            Settings.ProxyPassword = ProxyPassword.Password ?? "";
            Settings.TlsBackend = TlsLovit.IsChecked == true ? 1 : TlsMbed.IsChecked == true ? 2 : 0;

            WaClient.ApplyNetworkSettings();
            WaClient.Current.ReconnectNow();
            Log.Write("net", "настройки сети: прокси " + (host.Length > 0 ? host + ":" + port : "нет") +
                             ", TLS " + Settings.TlsBackend);
            await ShowNetworkInfoAsync();
        }

        private void OnLog(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(LogPage));
        }

        private void OnAbout(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(AboutPage));
        }

        private async void OnLogout(object sender, RoutedEventArgs e)
        {
            var ask = new MessageDialog("Отвязать устройство и стереть переписку на нём?");
            ask.Commands.Add(new UICommand("выйти") { Id = 1 });
            ask.Commands.Add(new UICommand("отмена") { Id = 0 });
            IUICommand answer = await ask.ShowAsync();
            if (answer == null || (int)answer.Id != 1) return;
            try
            {
                await WaClient.Current.LogoutAsync();
            }
            catch (Exception error)
            {
                await new MessageDialog(error.Message, "Не вышло").ShowAsync();
                return;
            }
            Frame.Navigate(typeof(LoginPage));
            Frame.BackStack.Clear();
        }
    }
}
