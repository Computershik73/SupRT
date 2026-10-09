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

            ProxyType.SelectedIndex = Settings.ProxyType == "socks5" ? 2 : Settings.ProxyType == "https" ? 1 : 0;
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
            string type = ProxyType.SelectedIndex == 2 ? "socks5" : ProxyType.SelectedIndex == 1 ? "https" : "http";
            string user = ProxyUser.Text ?? "";
            string password = ProxyPassword.Password ?? "";
            int port;
            int.TryParse((ProxyPort.Text ?? "").Trim(), out port);

            // Вставили адрес целиком — «socks5://user:pass@1.2.3.4:1080»,
            // «[2001:db8::1]:1080» — разберём его: схема, логин, узел, порт.
            // Порт и логин из адреса важнее полей рядом.
            ProxyAddress given = ProxyAddress.Parse(ProxyHost.Text);
            if (given.Type != null) type = given.Type;
            if (given.User != null)
            {
                user = given.User;
                password = given.Password ?? "";
            }
            if (given.Port != 0) port = given.Port;
            string host = given.Host;

            if (host.Length > 0 && (port <= 0 || port > 65535))
            {
                await new MessageDialog(port == 0 ? "Укажите порт прокси." : "Порт прокси — число от 1 до 65535.").ShowAsync();
                return;
            }

            // Поля — как сохранено, чтобы было видно, что разобралось.
            ProxyType.SelectedIndex = type == "socks5" ? 2 : type == "https" ? 1 : 0;
            ProxyHost.Text = host;
            ProxyPort.Text = host.Length > 0 ? port.ToString() : "";
            ProxyUser.Text = user;
            ProxyPassword.Password = password;

            Settings.ProxyType = type;
            Settings.ProxyHost = host;
            Settings.ProxyPort = host.Length > 0 ? port : 0;
            Settings.ProxyUser = user;
            Settings.ProxyPassword = password;
            Settings.TlsBackend = TlsLovit.IsChecked == true ? 1 : TlsMbed.IsChecked == true ? 2 : 0;

            WaClient.ApplyNetworkSettings();
            string problem = Core.Native.WaCore.LastError();
            WaClient.Current.ReconnectNow();
            // Логин и пароль в журнал не пишутся.
            Log.Write("net", "настройки сети: прокси " + (host.Length > 0 ? type + " " + host + ":" + port : "нет") +
                             (user.Length > 0 ? " (с логином)" : "") + ", TLS " + Settings.TlsBackend);
            if (host.Length > 0 && !string.IsNullOrEmpty(problem))
            {
                await new MessageDialog(problem, "Адрес прокси не подходит").ShowAsync();
            }
            await ShowNetworkInfoAsync();
        }

        /// <summary>Адрес прокси, как его вставили: что из него удалось достать.</summary>
        private struct ProxyAddress
        {
            public string Type;      // null — схемы не было
            public string User;      // null — логина не было
            public string Password;
            public string Host;      // без скобок у IPv6
            public int Port;         // 0 — порта не было

            public static ProxyAddress Parse(string text)
            {
                var a = new ProxyAddress { Host = "" };
                string s = (text ?? "").Trim();
                int scheme = s.IndexOf("://", StringComparison.Ordinal);
                if (scheme > 0)
                {
                    string name = s.Substring(0, scheme).ToLowerInvariant();
                    a.Type = name.StartsWith("socks") ? "socks5" : name == "https" ? "https" : "http";
                    s = s.Substring(scheme + 3);
                }
                int slash = s.IndexOf('/');
                if (slash >= 0) s = s.Substring(0, slash);
                int at = s.LastIndexOf('@');
                if (at >= 0)
                {
                    string info = s.Substring(0, at);
                    s = s.Substring(at + 1);
                    int colon = info.IndexOf(':');
                    a.User = Uri.UnescapeDataString(colon >= 0 ? info.Substring(0, colon) : info);
                    a.Password = colon >= 0 ? Uri.UnescapeDataString(info.Substring(colon + 1)) : "";
                }
                if (s.StartsWith("["))
                {
                    int close = s.IndexOf(']');
                    if (close > 0)
                    {
                        a.Host = s.Substring(1, close - 1);
                        string rest = s.Substring(close + 1);
                        if (rest.StartsWith(":")) int.TryParse(rest.Substring(1), out a.Port);
                        return a;
                    }
                }
                int first = s.IndexOf(':'), last = s.LastIndexOf(':');
                if (first > 0 && first == last)
                {
                    int.TryParse(s.Substring(last + 1), out a.Port);
                    s = s.Substring(0, last);
                }
                a.Host = s;  // без двоеточия — имя или IPv4; с несколькими — голый IPv6
                return a;
            }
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
