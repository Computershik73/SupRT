using System;
using Windows.Data.Json;
using WhatsApp.Core;
#if WINDOWS_PHONE_APP
using Windows.UI.ViewManagement;
#endif

namespace WhatsApp.Ui
{
    /// <summary>
    /// Системная строка телефона: «соединение…» и загрузка истории видны в
    /// ней бегущими точками, как у официального WhatsApp для Windows Phone, а
    /// не плашкой поверх списка. Следит за состоянием всего приложения, а не
    /// одной страницы, — иначе надпись залипает, стоит уйти в чат.
    ///
    /// На Windows 10 системной строки нет (она только у телефонов, а сборка
    /// общая): там страницы показывают это у себя, IsAvailable = false.
    /// </summary>
    public static class SystemTray
    {
        private static long _historyProgress = -1;

#if WINDOWS_PHONE_APP
        public static bool IsAvailable { get { return true; } }
#else
        public static bool IsAvailable { get { return false; } }
#endif

        public static void Attach(WaClient client)
        {
            client.StateChanged += state => Update();
            client.HistorySynced += OnHistory;
            Update();
        }

        private static void OnHistory(JsonObject e)
        {
            _historyProgress = e.Has("progress") ? e.Num("progress") : -1;
            if (_historyProgress >= 100) _historyProgress = -1;
            Update();
        }

        private static void Update()
        {
            WaClient c = WaClient.Current;
            switch (c.State)
            {
                case "connecting":
                    Show("соединение…", null);
                    break;
                case "waiting":
                    Show("нет связи, повтор…", null);
                    break;
                case "open":
                    if (_historyProgress >= 0) Show("история с телефона… " + _historyProgress + "%", _historyProgress / 100.0);
                    else Hide();
                    break;
                default:
                    Hide();
                    break;
            }
        }

        private static void Show(string text, double? progress)
        {
#if WINDOWS_PHONE_APP
            try
            {
                StatusBarProgressIndicator p = StatusBar.GetForCurrentView().ProgressIndicator;
                p.Text = text;
                p.ProgressValue = progress;
                var ignored = p.ShowAsync();
            }
            catch (Exception error)
            {
                Log.Write("app", "системная строка: " + error.Message);
            }
#endif
        }

        private static void Hide()
        {
#if WINDOWS_PHONE_APP
            try
            {
                var ignored = StatusBar.GetForCurrentView().ProgressIndicator.HideAsync();
            }
            catch (Exception error)
            {
                Log.Write("app", "системная строка: " + error.Message);
            }
#endif
        }
    }
}
