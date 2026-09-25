using System;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Вход: это приложение — связанное устройство, как WhatsApp Web. Свой
    /// номер оно не регистрирует; основной телефон сканирует QR-код (или
    /// вводит код привязки), и ядро получает ключи учётной записи.
    /// </summary>
    public sealed partial class LoginPage : Page
    {
        private DispatcherTimer _slowHint;

        public LoginPage()
        {
            InitializeComponent();
        }

        /// <summary>
        /// Фокус — самой странице: иначе на столе его забирает поле номера, а
        /// человеку в первую очередь нужен QR-код, не клавиатура.
        /// </summary>
        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            Focus(FocusState.Programmatic);
        }

        protected override void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            WaClient.Current.QrReceived += OnQr;
            WaClient.Current.StateChanged += OnState;

            if (!string.IsNullOrEmpty(WaClient.Current.Qr)) OnQr(WaClient.Current.Qr);
            OnState(WaClient.Current.State);

            // Минута без кода почти всегда значит, что сервер не отвечает:
            // WhatsApp закрыт на уровне сети. Подсказка — про прокси.
            _slowHint = new DispatcherTimer { Interval = TimeSpan.FromSeconds(30) };
            _slowHint.Tick += (s, a) =>
            {
                _slowHint.Stop();
                if (QrPicture.Source == null) NetworkHint.Visibility = Visibility.Visible;
            };
            _slowHint.Start();
        }

        protected override void OnNavigatedFrom(NavigationEventArgs e)
        {
            base.OnNavigatedFrom(e);
            WaClient.Current.QrReceived -= OnQr;
            WaClient.Current.StateChanged -= OnState;
            if (_slowHint != null) _slowHint.Stop();
        }

        private void OnQr(string code)
        {
            if (string.IsNullOrEmpty(code)) return;
            QrPicture.Source = QrImage.Render(code, 6);
            QrWait.IsActive = false;
            QrWait.Visibility = Visibility.Collapsed;
            NetworkHint.Visibility = Visibility.Collapsed;
            StatusText.Text = "Код обновляется сам, раз в двадцать секунд.";
        }

        private void OnState(string state)
        {
            switch (state)
            {
                case "open":
                    // Связали: дальше — список чатов, а вход из истории убираем.
                    Frame.Navigate(typeof(MainPage));
                    Frame.BackStack.Clear();
                    break;
                case "connecting":
                    if (QrPicture.Source == null) StatusText.Text = "Соединение с WhatsApp…";
                    break;
                case "waiting":
                    StatusText.Text = "Нет связи с сервером, повтор…" + ErrorSuffix();
                    NetworkHint.Visibility = Visibility.Visible;
                    break;
                case "closed":
                    StatusText.Text = "Соединение закрыто" + ErrorSuffix();
                    break;
                case "logged_out":
                    QrPicture.Source = null;
                    QrWait.Visibility = Visibility.Visible;
                    QrWait.IsActive = true;
                    StatusText.Text = "Устройство отвязано. Ждём новый код…";
                    break;
            }
        }

        private static string ErrorSuffix()
        {
            string error = WaClient.Current.StateError;
            return string.IsNullOrEmpty(error) ? "" : "\n(" + error + ")";
        }

        private async void OnRequestCode(object sender, RoutedEventArgs e)
        {
            string digits = "";
            foreach (char c in PhoneBox.Text ?? "")
                if (c >= '0' && c <= '9') digits += c;
            if (digits.Length < 8)
            {
                PairingCode.Text = "";
                StatusText.Text = "Номер целиком, с кодом страны.";
                return;
            }

            CodeButton.IsEnabled = false;
            try
            {
                string code = await WaClient.Current.RequestPairingCodeAsync(digits);
                PairingCode.Text = code.Length == 8 ? code.Substring(0, 4) + "-" + code.Substring(4) : code;
                StatusText.Text = "Введите этот код на телефоне.";
            }
            catch (Exception error)
            {
                StatusText.Text = "Код не получить: " + error.Message;
            }
            finally
            {
                CodeButton.IsEnabled = true;
            }
        }

        private void OnNetworkSettings(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(SettingsPage));
        }
    }
}
