using Windows.Storage;

namespace WhatsApp.Core
{
    /// <summary>
    /// Настройки приложения — в LocalSettings: переживают перезапуск и
    /// обновление, а удаляются вместе с приложением.
    /// </summary>
    public static class Settings
    {
        private static ApplicationDataContainer Store
        {
            get { return ApplicationData.Current.LocalSettings; }
        }

        private static T Get<T>(string key, T fallback)
        {
            object value;
            if (Store.Values.TryGetValue(key, out value) && value is T) return (T)value;
            return fallback;
        }

        private static void Set(string key, object value)
        {
            Store.Values[key] = value;
        }

        /// <summary>
        /// HTTP-прокси (CONNECT). Где WhatsApp закрыт на уровне сети — а в
        /// России он закрыт, — без него приложение до сервера не достучится.
        /// Пустой узел — напрямую.
        /// </summary>
        public static string ProxyHost
        {
            get { return Get("proxyHost", ""); }
            set { Set("proxyHost", value ?? ""); }
        }

        public static int ProxyPort
        {
            get { return Get("proxyPort", 0); }
            set { Set("proxyPort", value); }
        }

        /// <summary>Вид прокси: "http" (CONNECT), "https" (CONNECT по TLS до прокси), "socks5".</summary>
        public static string ProxyType
        {
            get { return Get("proxyType", "http"); }
            set { Set("proxyType", value ?? "http"); }
        }

        public static string ProxyUser
        {
            get { return Get("proxyUser", ""); }
            set { Set("proxyUser", value ?? ""); }
        }

        public static string ProxyPassword
        {
            get { return Get("proxyPassword", ""); }
            set { Set("proxyPassword", value ?? ""); }
        }

        /// <summary>
        /// Чем шифровать: 0 — LovitTls, если он есть в пакете, иначе mbedTLS;
        /// 1 — только LovitTls; 2 — только mbedTLS. Системный TLS не
        /// используется ни в одном случае.
        /// </summary>
        public static int TlsBackend
        {
            get { return Get("tlsBackend", 0); }
            set { Set("tlsBackend", value); }
        }

        /// <summary>Фотографии качаются сами, как только сообщение видно.</summary>
        public static bool AutoDownloadPhotos
        {
            get { return Get("autoPhotos", true); }
            set { Set("autoPhotos", value); }
        }

        /// <summary>Стикеры двигаются (анимированные WebP и Lottie).</summary>
        public static bool AnimateStickers
        {
            get { return Get("animateStickers", true); }
            set { Set("animateStickers", value); }
        }

        /// <summary>Подробный журнал в отправляемой сборке.</summary>
        public static bool DetailedLog
        {
            get { return Get("detailedLog", false); }
            set { Set("detailedLog", value); }
        }

        /// <summary>Отправлять ли «в сети» при подключении.</summary>
        /// <summary>
        /// Вся история с телефона при привязке, а не последние месяцы. Действует
        /// со следующей привязки: WhatsApp узнаёт об этом из QR-входа.
        /// </summary>
        public static bool FullHistory
        {
            get { return Get("fullHistory", true); }
            set { Set("fullHistory", value); }
        }

        public static bool ShowOnline
        {
            get { return Get("showOnline", true); }
            set { Set("showOnline", value); }
        }
    }
}
