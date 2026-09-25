using System;
using Windows.Data.Json;
using Windows.Storage;
using Windows.Storage.Streams;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Controls.Primitives;
using Windows.UI.Xaml.Input;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Core.Media;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Видео — потоком, не дожидаясь закачки: проигрыватель читает
    /// RemoteStream (из Lovit), а тот берёт у ядра ровно те куски, которые
    /// просят, расшифровывая их на лету. Перемотка — просто чтение с другого
    /// места. Если размер ролика неизвестен (так бывает у старых сообщений),
    /// остаётся скачать целиком.
    /// </summary>
    public sealed partial class VideoPage : Page
    {
        private RemoteStream _stream;
        private DispatcherTimer _ticker;
        private bool _seeking;

        public VideoPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            string[] parts = ((string)e.Parameter).Split('\n');
            string chat = parts[0], id = parts[1];

            try
            {
                JsonObject m = await WaClient.Current.GetMessageAsync(chat, id);
                Player.IsLooping = m != null && m.Str("kind") == "gif";

                _stream = await RemoteStream.OpenAsync(chat, id);
                if (_stream != null && _stream.Size > 0)
                {
                    Player.SetSource(_stream, string.IsNullOrEmpty(_stream.ContentType) ? "video/mp4" : _stream.ContentType);
                }
                else
                {
                    Status.Text = "Загрузка видео…";
                    string path = await WaClient.Current.DownloadMediaAsync(chat, id);
                    StorageFile file = await StorageFile.GetFileFromPathAsync(path);
                    IRandomAccessStream s = await file.OpenAsync(FileAccessMode.Read);
                    Player.SetSource(s, file.ContentType);
                }
            }
            catch (Exception error)
            {
                Status.Text = "Видео не открыть: " + error.Message;
                StopWaiting();
            }

            _ticker = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(500) };
            _ticker.Tick += (s, a) => ShowPosition();
            _ticker.Start();
        }

        protected override void OnNavigatedFrom(NavigationEventArgs e)
        {
            base.OnNavigatedFrom(e);
            if (_ticker != null) _ticker.Stop();
            Player.Stop();
            Player.Source = null;
            if (_stream != null) _stream.Close();
        }

        private void StopWaiting()
        {
            Wait.IsActive = false;
            Wait.Visibility = Visibility.Collapsed;
        }

        private void OnOpened(object sender, RoutedEventArgs e)
        {
            Status.Text = "";
            StopWaiting();
            Position.Maximum = Math.Max(1, Player.NaturalDuration.TimeSpan.TotalSeconds);
        }

        private void OnStateChanged(object sender, RoutedEventArgs e)
        {
            bool buffering = Player.CurrentState == MediaElementState.Buffering ||
                             Player.CurrentState == MediaElementState.Opening;
            Wait.IsActive = buffering;
            Wait.Visibility = buffering ? Visibility.Visible : Visibility.Collapsed;
            PlayButton.Content = Player.CurrentState == MediaElementState.Playing ? "❚❚" : "▶";
        }

        private void OnFailed(object sender, ExceptionRoutedEventArgs e)
        {
            Log.Write("mem", "видео: " + e.ErrorMessage);
            Status.Text = "Видео не воспроизводится: " + e.ErrorMessage;
            StopWaiting();
        }

        private void OnEnded(object sender, RoutedEventArgs e)
        {
            PlayButton.Content = "▶";
        }

        private void ShowPosition()
        {
            if (!Player.NaturalDuration.HasTimeSpan) return;
            _seeking = true;
            Position.Value = Player.Position.TotalSeconds;
            _seeking = false;
            TimeText.Text = Formats.Duration((long)Player.Position.TotalSeconds) + " / " +
                            Formats.Duration((long)Player.NaturalDuration.TimeSpan.TotalSeconds);
        }

        private void OnSeek(object sender, RangeBaseValueChangedEventArgs e)
        {
            if (_seeking || !Player.CanSeek) return;
            Player.Position = TimeSpan.FromSeconds(e.NewValue);
        }

        private void OnPlayPause(object sender, RoutedEventArgs e)
        {
            if (Player.CurrentState == MediaElementState.Playing) Player.Pause();
            else Player.Play();
        }

        private void OnVideoTapped(object sender, TappedRoutedEventArgs e)
        {
            Controls.Visibility = Controls.Visibility == Visibility.Visible ? Visibility.Collapsed : Visibility.Visible;
        }
    }
}
