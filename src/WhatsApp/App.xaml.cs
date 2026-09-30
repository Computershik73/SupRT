using System;
using System.Threading.Tasks;
using Windows.ApplicationModel;
using Windows.ApplicationModel.Activation;
using Windows.Data.Xml.Dom;
using Windows.Phone.UI.Input;
using Windows.System;
using Windows.UI.Notifications;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Core.Media;
using WhatsApp.Pages;
using WhatsApp.Ui;

namespace WhatsApp
{
    public sealed partial class App : Application
    {
        /// <summary>Чат, открытый сейчас на экране: о его сообщениях не уведомляем.</summary>
        public static string ActiveChat { get; set; }

        private bool _visible = true;

        public App()
        {
            InitializeComponent();

            Suspending += OnSuspending;
            Resuming += OnResuming;

            // Аппаратная «назад» сама ничего не листает: без обработчика она
            // закрывает приложение прямо из открытого чата. На настольной
            // сборке это же событие подаёт подставка (Shims\PhoneButtons.cs).
            HardwareButtons.BackPressed += OnBackPressed;

            // Сорвавшаяся задача, которую никто не дождался, роняет приложение
            // при сборке мусора — отмечаем её замеченной и пишем в журнал.
            TaskScheduler.UnobservedTaskException += (sender, argument) =>
            {
                argument.SetObserved();
                Log.Fail("app", "незамеченный срыв", argument.Exception);
            };

            MemoryManager.AppMemoryUsageIncreased += OnMemoryUsageIncreased;
            UnhandledException += OnUnhandledException;

            Log.DetailedInRelease = Settings.DetailedLog;
        }

        private void OnUnhandledException(object sender, UnhandledExceptionEventArgs e)
        {
            // Как в Lovit: записать и дождаться записи — «потом» не наступит.
            Exception error = e.Exception;
            Log.Write("crash", "ПАДЕНИЕ: " + e.Message);
            if (error != null)
            {
                Log.Write("crash", error.GetType().FullName + ": " + error.Message);
                if (!string.IsNullOrEmpty(error.StackTrace)) Log.Write("crash", error.StackTrace);
            }
            Log.Settle();
        }

        private void OnMemoryUsageIncreased(object sender, object e)
        {
            if (MemoryManager.AppMemoryUsageLevel != AppMemoryUsageLevel.High) return;
            Log.Memory("памяти в обрез");
            ImageLoader.TrimForMemoryPressure();
        }

        private void OnBackPressed(object sender, BackPressedEventArgs e)
        {
            var frame = Window.Current.Content as Frame;
            if (frame == null) return;

            var aware = frame.Content as IHandlesBack;
            if (aware != null && aware.HandleBack())
            {
                e.Handled = true;
                return;
            }

            if (!frame.CanGoBack) return;
            e.Handled = true;
            frame.GoBack();
        }

        protected override void OnLaunched(LaunchActivatedEventArgs e)
        {
            Frame frame = EnsureFrame();
            bool started = StartCore();

            if (frame.Content == null)
            {
                if (!started) frame.Navigate(typeof(AboutPage), "core-failed");
                else if (WaClient.Current.IsRegistered) frame.Navigate(typeof(MainPage));
                else frame.Navigate(typeof(LoginPage));
            }

            // Нажали на уведомление о сообщении — сразу в чат.
            string chat = ChatFromArguments(e.Arguments);
            if (started && chat != null && WaClient.Current.IsRegistered)
            {
                frame.Navigate(typeof(ChatPage), chat);
            }

            Window.Current.Activate();
        }

        protected override void OnActivated(IActivatedEventArgs args)
        {
            base.OnActivated(args);
            EnsureFrame();

            var opened = args as FileOpenPickerContinuationEventArgs;
            if (opened != null) FilePicking.Complete(opened);

            var saved = args as FileSavePickerContinuationEventArgs;
            if (saved != null) FilePicking.Complete(saved);

            Window.Current.Activate();
        }

        private static string ChatFromArguments(string arguments)
        {
            const string prefix = "chat=";
            if (string.IsNullOrEmpty(arguments) || !arguments.StartsWith(prefix)) return null;
            return arguments.Substring(prefix.Length);
        }

        private Frame EnsureFrame()
        {
            var frame = Window.Current.Content as Frame;
            if (frame != null) return frame;

            frame = new Frame { CacheSize = 2 };
            frame.NavigationFailed += (s, a) => Log.Fail("app", "переход на " + a.SourcePageType, a.Exception);
            Window.Current.Content = frame;
            Window.Current.VisibilityChanged += (s, a) => _visible = a.Visible;
            return frame;
        }

        /// <summary>Завести ядро. false — WaCore.dll не загрузилась (сломанный пакет).</summary>
        private bool StartCore()
        {
            if (WaClient.Current.IsCreated) return true;
            try
            {
                WaClient.Current.Start();
                WaClient.Current.MessageReceived += OnMessageReceived;
                WaClient.Current.StateChanged += OnStateChanged;
                WaClient.Current.AvatarChanged += Avatars.Forget;
                SystemTray.Attach(WaClient.Current);
                return true;
            }
            catch (Exception error)
            {
                Log.Fail("app", "ядро не запустилось", error);
                return false;
            }
        }

        private void OnStateChanged(string state)
        {
            if (state != "logged_out") return;
            // Устройство отвязали на телефоне: ядро уже всё стёрло и ждёт
            // нового QR-кода.
            var frame = Window.Current.Content as Frame;
            if (frame == null || frame.Content is LoginPage) return;
            frame.Navigate(typeof(LoginPage));
            frame.BackStack.Clear();
        }

        /// <summary>
        /// Уведомление о новом сообщении — если приложение не на экране или
        /// открыт другой чат. Пока приложение не выгружено, соединение живо, и
        /// это единственный способ узнать о сообщении, не глядя в список.
        /// </summary>
        private void OnMessageReceived(MessageEvent e)
        {
            if (!e.Notify || e.Message == null) return;
            if (_visible && e.Chat == ActiveChat) return;

            try
            {
                string title = Names.Get(e.Chat);
                string sender = e.Message.Str("senderName");
                string text = MessageText.Plain(e.Message.Str("text"));
                if (text.Length == 0) text = MessageBubble.KindLabel(e.Message.Str("kind"));
                if (e.Chat.EndsWith("@g.us") && sender.Length > 0) text = sender + ": " + text;

                XmlDocument xml = ToastNotificationManager.GetTemplateContent(ToastTemplateType.ToastText02);
                XmlNodeList texts = xml.GetElementsByTagName("text");
                texts[0].AppendChild(xml.CreateTextNode(title));
                texts[1].AppendChild(xml.CreateTextNode(text));
                ((XmlElement)xml.SelectSingleNode("/toast")).SetAttribute("launch", "chat=" + e.Chat);

                var toast = new ToastNotification(xml) { Tag = TagFor(e.Chat), Group = "messages" };
                ToastNotificationManager.CreateToastNotifier().Show(toast);
            }
            catch (Exception error)
            {
                Log.Fail("app", "уведомление не показалось", error);
            }
        }

        /// <summary>Тег уведомления — не длиннее 16 знаков (у Windows Phone такое ограничение).</summary>
        private static string TagFor(string chat)
        {
            string user = chat.Split('@')[0];
            return user.Length > 16 ? user.Substring(user.Length - 16) : user;
        }

        private void OnSuspending(object sender, SuspendingEventArgs e)
        {
            SuspendingDeferral deferral = e.SuspendingOperation.GetDeferral();
            Log.Write("app", "уход в сон");
            var ignored = Log.FlushAsync().ContinueWith(t => deferral.Complete());
        }

        private void OnResuming(object sender, object e)
        {
            // За время сна соединение умирает: не ждём паузы между попытками.
            Log.Write("app", "пробуждение");
            WaClient.Current.ReconnectNow();
        }
    }
}
