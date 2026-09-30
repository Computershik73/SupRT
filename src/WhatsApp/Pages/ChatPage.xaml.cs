using System;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.Storage;
using Windows.Storage.FileProperties;
using Windows.Storage.Streams;
using Windows.System;
using Windows.UI.Popups;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Input;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Core.Media;
using WhatsApp.Models;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Переписка. Сообщения читаются из хранилища ядра страницами по сорок —
    /// сначала последние, старше по прокрутке вверх, — а новые приходят
    /// событиями. Список идёт от старых к новым, последние внизу.
    /// </summary>
    public sealed partial class ChatPage : Page, IHandlesBack
    {
        private const int PageSize = 40;

        private readonly ObservableCollection<MessageItem> _items = new ObservableCollection<MessageItem>();
        private string _chat;
        private bool _group;
        private bool _loadingOlder, _noMoreOlder;
        private ScrollViewer _scroller;
        private MessageItem _replyTo, _editing;
        private DateTime _lastComposing = DateTime.MinValue;
        private DispatcherTimer _pauseTyping, _markRead, _historyReload;
        private MessageItem _playing;
        private string _presence = "";
        private int _participants;

        // Старше сохранённого: попросили у телефона и ждём пачку истории.
        private bool _askedPhone;
        private DispatcherTimer _phoneTimeout;

        // Голосовое: пишется, пока палец на микрофоне.
        private VoiceRecorder _recorder;
        private DispatcherTimer _recordTimer;
        private double _pressX;
        private bool _recordCancelled;

        public ChatPage()
        {
            InitializeComponent();
            MessageList.ItemsSource = _items;
            MessageList.Loaded += (s, e) => HookScroller();

            _pauseTyping = new DispatcherTimer { Interval = TimeSpan.FromSeconds(5) };
            _pauseTyping.Tick += async (s, e) =>
            {
                _pauseTyping.Stop();
                await Try(() => WaClient.Current.SendPresenceAsync(_chat, "paused"));
                _lastComposing = DateTime.MinValue;
            };

            // История с телефона приходит пачками и событий на каждое
            // сообщение не даёт: после паузы перечитываем последнюю страницу,
            // если человек внизу и ничего не листает.
            _historyReload = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1.5) };
            _historyReload.Tick += async (s, e) =>
            {
                _historyReload.Stop();
                if (NearEnd && !_loadingOlder) await LoadLatestAsync();
            };

            // Прочитанным отмечаем не на каждое пришедшее, а раз в секунду.
            _markRead = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            _markRead.Tick += async (s, e) =>
            {
                _markRead.Stop();
                await Try(() => WaClient.Current.MarkReadAsync(_chat));
            };

            // Телефон не ответил на просьбу о старых сообщениях (выключен, нет
            // сети): перестаём ждать, следующая прокрутка вверх спросит снова.
            _phoneTimeout = new DispatcherTimer { Interval = TimeSpan.FromSeconds(20) };
            _phoneTimeout.Tick += (s, e) =>
            {
                _phoneTimeout.Stop();
                _askedPhone = false;
                OlderBar.Visibility = Visibility.Collapsed;
                OlderText.Text = "телефон не ответил — прокрутите вверх, чтобы спросить снова";
            };

            _recordTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(250) };
            _recordTimer.Tick += (s, e) =>
            {
                if (_recorder != null) RecordTime.Text = Formats.Duration((long)_recorder.Elapsed.TotalSeconds);
            };

            EmojiPanel.ItemsSource = Emoji.All;
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            _chat = e.Parameter as string;
            _group = _chat != null && _chat.EndsWith("@g.us");
            App.ActiveChat = _chat;

            WaClient c = WaClient.Current;
            c.MessageReceived += OnMessage;
            c.MessageUpdated += OnMessageUpdated;
            c.MessageDeleted += OnMessageDeleted;
            c.PresenceChanged += OnPresence;
            c.ChatChanged += OnChatChanged;
            c.StateChanged += OnState;
            c.HistorySynced += OnHistory;

            MessageBubble.MediaTapped += OnMediaTapped;
            MessageBubble.MenuRequested += OnMessageMenu;
            MessageBubble.QuoteTapped += OnQuoteTapped;

            await LoadHeaderAsync();
            await LoadLatestAsync();
            _markRead.Start();

            if (!_group) await Try(() => c.SubscribePresenceAsync(_chat));
            else await LoadGroupAsync();
        }

        protected override void OnNavigatedFrom(NavigationEventArgs e)
        {
            base.OnNavigatedFrom(e);
            App.ActiveChat = null;
            WaClient c = WaClient.Current;
            c.MessageReceived -= OnMessage;
            c.MessageUpdated -= OnMessageUpdated;
            c.MessageDeleted -= OnMessageDeleted;
            c.PresenceChanged -= OnPresence;
            c.ChatChanged -= OnChatChanged;
            c.StateChanged -= OnState;
            c.HistorySynced -= OnHistory;

            MessageBubble.MediaTapped -= OnMediaTapped;
            MessageBubble.MenuRequested -= OnMessageMenu;
            MessageBubble.QuoteTapped -= OnQuoteTapped;

            StickerPlayer.StopAll();
            Player.Stop();
            _pauseTyping.Stop();
            _markRead.Stop();
            _historyReload.Stop();
            _phoneTimeout.Stop();
            if (_recorder != null)
            {
                _recordTimer.Stop();
                var dropped = _recorder.CancelAsync();
                _recorder = null;
            }
            if (_lastComposing != DateTime.MinValue)
            {
                var ignored = Try(() => c.SendPresenceAsync(_chat, "paused"));
            }
        }

        public bool HandleBack()
        {
            if (EmojiPanel.Visibility == Visibility.Visible)
            {
                EmojiPanel.Visibility = Visibility.Collapsed;
                return true;
            }
            if (ReplyBar.Visibility == Visibility.Visible)
            {
                CloseReply();
                return true;
            }
            return false;
        }

        private void OnSizeChanged(object sender, SizeChangedEventArgs e)
        {
            // Пузырь не шире четырёх пятых окна: на телефоне это ~300 точек,
            // на широком окне стола — не больше 520, иначе строки не читаются.
            MessageBubble.MaxBubbleWidth = Math.Max(240, Math.Min(e.NewSize.Width * 0.8, 520));
        }

        // -------------------------------------------------------------- шапка

        private async Task LoadHeaderAsync()
        {
            JsonObject chat = null;
            try
            {
                chat = await WaClient.Current.GetChatAsync(_chat);
            }
            catch (Exception error)
            {
                Log.Fail("chat", "сведения о чате", error);
            }
            string title = chat != null ? chat.Str("title") : Formats.Phone(_chat);
            SetTitle(title);
            AvatarGlyph.Text = _group ? "\uE125" : "\uE13D";
            ShowReadOnly(chat != null && chat.Bool("readOnly"));
            UpdateSubtitle();

            ImageSource avatar = await Avatars.GetAsync(_chat, 96);
            if (avatar != null)
            {
                AvatarImage.Source = avatar;
                AvatarGlyph.Visibility = Visibility.Collapsed;
            }
        }

        private async Task LoadGroupAsync()
        {
            try
            {
                JsonObject g = await WaClient.Current.GetGroupAsync(_chat);
                if (g == null) return;
                JsonArray members = g.Arr("participants");
                _participants = (int)members.Count;
                foreach (IJsonValue v in members)
                {
                    JsonObject p = v.GetObject();
                    Names.Remember(p.Str("jid"), p.Str("name"));
                }
                UpdateSubtitle();
            }
            catch (Exception error)
            {
                Log.Write("chat", "состав группы не получить: " + error.Message);
            }
        }

        /// <summary>Имя в шапке — заглавными, как у официального клиента.</summary>
        private void SetTitle(string title)
        {
            TitleText.Text = (title ?? "").ToUpper();
        }

        private void ShowReadOnly(bool readOnly)
        {
            Composer.Visibility = readOnly ? Visibility.Collapsed : Visibility.Visible;
            ReadOnlyText.Visibility = readOnly ? Visibility.Visible : Visibility.Collapsed;
            SendButton.Visibility = AttachButton.Visibility = EmojiButton.Visibility =
                readOnly ? Visibility.Collapsed : Visibility.Visible;
            if (readOnly) EmojiPanel.Visibility = Visibility.Collapsed;
        }

        private void UpdateSubtitle()
        {
            if (!WaClient.Current.IsOpen)
            {
                SubtitleText.Text = WaClient.Current.State == "connecting" ? "соединение…" : "нет соединения";
                return;
            }
            if (!string.IsNullOrEmpty(_presence))
            {
                SubtitleText.Text = _presence;
                return;
            }
            if (_group) SubtitleText.Text = _participants > 0 ? Participants(_participants) : "группа";
            else SubtitleText.Text = Formats.Phone(_chat);
        }

        private static string Participants(int n)
        {
            int mod10 = n % 10, mod100 = n % 100;
            string word = mod10 == 1 && mod100 != 11 ? "участник"
                        : mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14) ? "участника"
                        : "участников";
            return n + " " + word;
        }

        private void OnState(string state)
        {
            UpdateSubtitle();
        }

        private async void OnHistory(JsonObject e)
        {
            if (_askedPhone)
            {
                // Телефон прислал то, что просили (или другую пачку — всё равно
                // в хранилище могло появиться старшее): дочитываем вверх.
                _askedPhone = false;
                _phoneTimeout.Stop();
                OlderPanel.Visibility = Visibility.Collapsed;
                _noMoreOlder = false;
                await LoadOlderAsync();
                return;
            }
            _historyReload.Stop();
            _historyReload.Start();
        }

        /// <summary>
        /// Сохранённое кончилось: просим у телефона полсотни сообщений старше
        /// самого старого — как WhatsApp Web. Они придут пачкой истории.
        /// </summary>
        private async Task AskPhoneForOlderAsync()
        {
            if (_askedPhone || !WaClient.Current.IsOpen || _items.Count == 0) return;
            _askedPhone = true;
            OlderText.Text = "загрузка более ранних сообщений с телефона…";
            OlderBar.Visibility = Visibility.Visible;
            OlderPanel.Visibility = Visibility.Visible;
            try
            {
                if (await WaClient.Current.FetchHistoryAsync(_chat))
                {
                    _phoneTimeout.Start();
                    return;
                }
            }
            catch (Exception error)
            {
                Log.Write("chat", "старые сообщения у телефона: " + error.Message);
            }
            _askedPhone = false;
            OlderPanel.Visibility = Visibility.Collapsed;
        }

        private void OnChatChanged(JsonObject o)
        {
            if (o == null || o.Str("jid") != _chat) return;
            SetTitle(o.Str("title"));
            ShowReadOnly(o.Bool("readOnly"));
        }

        private void OnPresence(PresenceEvent p)
        {
            if (p.Chat != _chat) return;
            string text = null;
            foreach (PresenceEvent.Entry entry in p.Entries)
            {
                string who = _group ? Names.Get(entry.Jid) + " " : "";
                switch (entry.State)
                {
                    case "composing": text = who + "печатает…"; break;
                    case "recording": text = who + "записывает голосовое…"; break;
                    case "available": if (!_group) text = "в сети"; break;
                    case "unavailable":
                        if (!_group) text = entry.LastSeen > 0 ? Formats.LastSeen(entry.LastSeen) : "";
                        break;
                }
            }
            _presence = text ?? "";
            UpdateSubtitle();
        }

        private void OnHeaderTapped(object sender, TappedRoutedEventArgs e)
        {
            Frame.Navigate(typeof(ChatInfoPage), _chat);
        }

        private void OnInfo(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(ChatInfoPage), _chat);
        }

        // ------------------------------------------------------------- список

        private async Task LoadLatestAsync()
        {
            LoadingBar.Visibility = Visibility.Visible;
            try
            {
                JsonArray page = await WaClient.Current.GetMessagesAsync(_chat, 0, "", PageSize);
                _items.Clear();
                for (int i = (int)page.Count - 1; i >= 0; i--) _items.Add(new MessageItem(page.GetObjectAt((uint)i)));
                _noMoreOlder = page.Count < PageSize;
                Refresh(0, _items.Count);
                EmptyText.Visibility = _items.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
                ScrollToEnd();
            }
            catch (Exception error)
            {
                Log.Fail("chat", "переписка " + _chat, error);
            }
            finally
            {
                LoadingBar.Visibility = Visibility.Collapsed;
            }
        }

        /// <summary>Догрузка старых, когда прокрутили к самому верху.</summary>
        private async Task LoadOlderAsync()
        {
            if (_loadingOlder || _noMoreOlder || _items.Count == 0) return;
            _loadingOlder = true;
            LoadingBar.Visibility = Visibility.Visible;
            try
            {
                MessageItem first = _items[0];
                JsonArray page = await WaClient.Current.GetMessagesAsync(_chat, first.Timestamp, first.Id, PageSize);
                _noMoreOlder = page.Count < PageSize;
                // Вставляем от новых к старым в начало: видимое остаётся на месте.
                for (int i = 0; i < page.Count; i++) _items.Insert(0, new MessageItem(page.GetObjectAt((uint)i)));
                Refresh(0, (int)page.Count + 1);
            }
            catch (Exception error)
            {
                Log.Fail("chat", "старые сообщения", error);
            }
            finally
            {
                _loadingOlder = false;
                LoadingBar.Visibility = Visibility.Collapsed;
            }
        }

        /// <summary>Разделители дней и имена отправителей для строк [from, from+count).</summary>
        private void Refresh(int from, int count)
        {
            for (int i = Math.Max(0, from); i < Math.Min(_items.Count, from + count); i++)
            {
                MessageItem m = _items[i];
                MessageItem prev = i > 0 ? _items[i - 1] : null;
                m.ShowDay = prev == null || prev.Day != m.Day;
                m.ShowSender = _group && !m.FromMe &&
                               (prev == null || m.ShowDay || prev.FromMe || prev.Sender != m.Sender || prev.IsSystem);
            }
        }

        private void HookScroller()
        {
            if (_scroller != null) return;
            _scroller = FindScroller(MessageList);
            if (_scroller == null) return;
            _scroller.ViewChanged += async (s, e) =>
            {
                if (_scroller.VerticalOffset >= 120) return;
                if (!_noMoreOlder) await LoadOlderAsync();
                else if (!e.IsIntermediate) await AskPhoneForOlderAsync();
            };
        }

        private static ScrollViewer FindScroller(DependencyObject root)
        {
            if (root is ScrollViewer) return (ScrollViewer)root;
            int n = VisualTreeHelper.GetChildrenCount(root);
            for (int i = 0; i < n; i++)
            {
                ScrollViewer found = FindScroller(VisualTreeHelper.GetChild(root, i));
                if (found != null) return found;
            }
            return null;
        }

        private bool NearEnd
        {
            get { return _scroller == null || _scroller.VerticalOffset >= _scroller.ScrollableHeight - 200; }
        }

        private async void ScrollToEnd()
        {
            if (_items.Count == 0) return;
            // Дважды: первый раз список ещё меряет строки, и конец «уезжает».
            MessageList.ScrollIntoView(_items[_items.Count - 1]);
            await Task.Delay(120);
            if (_items.Count > 0) MessageList.ScrollIntoView(_items[_items.Count - 1]);
        }

        private MessageItem Find(string id)
        {
            foreach (MessageItem m in _items)
                if (m.Id == id) return m;
            return null;
        }

        // ------------------------------------------------------------ события

        private void OnMessage(MessageEvent e)
        {
            if (e.Chat != _chat || e.Message == null) return;
            MessageItem existing = Find(e.Id);
            if (existing != null)
            {
                existing.Update(e.Message);
                return;
            }

            bool atEnd = NearEnd;
            var item = new MessageItem(e.Message);
            // Обычно новое — последнее; история «догоняет» вставкой по времени.
            int place = _items.Count;
            while (place > 0 && _items[place - 1].Timestamp > item.Timestamp) place--;
            _items.Insert(place, item);
            Refresh(place, 2);
            EmptyText.Visibility = Visibility.Collapsed;

            if (!item.FromMe)
            {
                _presence = "";
                UpdateSubtitle();
                _markRead.Stop();
                _markRead.Start();
            }
            if (atEnd || item.FromMe) ScrollToEnd();
        }

        private void OnMessageUpdated(MessageEvent e)
        {
            if (e.Chat != _chat || e.Message == null) return;
            MessageItem m = Find(e.Id);
            if (m != null) m.Update(e.Message);
        }

        private void OnMessageDeleted(MessageEvent e)
        {
            if (e.Chat != _chat) return;
            MessageItem m = Find(e.Id);
            if (m == null) return;
            int at = _items.IndexOf(m);
            _items.RemoveAt(at);
            Refresh(at, 1);
        }

        // ----------------------------------------------------------- отправка

        private async void OnSend(object sender, RoutedEventArgs e)
        {
            string text = (InputBox.Text ?? "").Trim();
            if (text.Length == 0) return;

            MessageItem editing = _editing, replyTo = _replyTo;
            InputBox.Text = "";
            CloseReply();
            SendButton.IsEnabled = false;
            EmojiPanel.Visibility = Visibility.Collapsed;
            try
            {
                if (editing != null)
                {
                    await WaClient.Current.EditAsync(_chat, editing.Id, text);
                }
                else
                {
                    JsonObject sent = await WaClient.Current.SendTextAsync(_chat, text, replyTo != null ? replyTo.Id : null);
                    if (sent != null) OnMessage(new MessageEvent(_chat, sent, false));
                }
            }
            catch (Exception error)
            {
                // Текст не пропадает: возвращаем его в строку ввода.
                InputBox.Text = text;
                await Say("Не отправилось", error);
            }
            finally
            {
                SendButton.IsEnabled = (InputBox.Text ?? "").Trim().Length > 0;
            }
        }

        /// <summary>На столе Enter отправляет, Shift+Enter — перенос строки.</summary>
        private void OnInputKeyDown(object sender, KeyRoutedEventArgs e)
        {
#if !WINDOWS_PHONE_APP
            if (e.Key != VirtualKey.Enter) return;
            var shift = Windows.UI.Core.CoreWindow.GetForCurrentThread().GetKeyState(VirtualKey.Shift);
            if ((shift & Windows.UI.Core.CoreVirtualKeyStates.Down) != 0) return;
            e.Handled = true;
            OnSend(sender, null);
#endif
        }

        /// <summary>«печатает…» у собеседника: не чаще раза в пять секунд, и «пауза» после.</summary>
        private async void OnInputChanged(object sender, TextChangedEventArgs e)
        {
            SendButton.IsEnabled = (InputBox.Text ?? "").Trim().Length > 0;
            if (string.IsNullOrEmpty(InputBox.Text) || !WaClient.Current.IsOpen) return;
            _pauseTyping.Stop();
            _pauseTyping.Start();
            if ((DateTime.UtcNow - _lastComposing).TotalSeconds < 5) return;
            _lastComposing = DateTime.UtcNow;
            await Try(() => WaClient.Current.SendPresenceAsync(_chat, "composing"));
        }

        private void OnAttach(object sender, RoutedEventArgs e)
        {
            var menu = new MenuFlyout();
            var media = new MenuFlyoutItem { Text = "фото или видео" };
            media.Click += async (s, a) => await SendPickedAsync(await FilePicking.PickMediaAsync(), false);
            menu.Items.Add(media);
            var file = new MenuFlyoutItem { Text = "файл" };
            file.Click += async (s, a) => await SendPickedAsync(await FilePicking.PickFileAsync(), true);
            menu.Items.Add(file);
            menu.ShowAt(AttachButton);
        }

        /// <summary>
        /// Отправить выбранный файл. Фото и видео — как фото и видео (с
        /// подписью из строки ввода), остальное — документом. Превью видео
        /// ядро само сделать не может (нужен разбор видео), его даёт система.
        /// </summary>
        private async Task SendPickedAsync(StorageFile file, bool asDocument)
        {
            if (file == null) return;
            string ext = file.FileType.ToLowerInvariant();
            bool image = !asDocument && (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".gif");
            bool video = !asDocument && (ext == ".mp4" || ext == ".mov" || ext == ".3gp" || ext == ".avi" || ext == ".wmv");
            string caption = image || video ? (InputBox.Text ?? "").Trim() : "";
            MessageItem replyTo = _replyTo;

            LoadingBar.Visibility = Visibility.Visible;
            try
            {
                string path = await FilePicking.CopyToOutboxAsync(file);
                var request = new Json.Builder()
                    .Add("chat", _chat)
                    .Add("kind", image ? "image" : video ? "video" : "document")
                    .Add("path", path)
                    .Add("caption", caption)
                    .Add("fileName", file.Name)
                    .Add("mime", file.ContentType ?? "")
                    .Add("quotedId", replyTo != null ? replyTo.Id : "");

                if (video)
                {
                    VideoProperties props = await file.Properties.GetVideoPropertiesAsync();
                    request.Add("seconds", (long)props.Duration.TotalSeconds)
                           .Add("width", (long)props.Width).Add("height", (long)props.Height);
                    string thumb = await VideoThumbnailAsync(file);
                    if (thumb != null) request.Add("thumbPath", thumb);
                }

                JsonObject sent = await WaClient.Current.SendMediaAsync(request.ToString());
                if (caption.Length > 0) InputBox.Text = "";
                CloseReply();
                if (sent != null) OnMessage(new MessageEvent(_chat, sent, false));
            }
            catch (Exception error)
            {
                await Say("Вложение не отправилось", error);
            }
            finally
            {
                LoadingBar.Visibility = Visibility.Collapsed;
            }
        }

        private static async Task<string> VideoThumbnailAsync(StorageFile file)
        {
            try
            {
                using (StorageItemThumbnail thumb = await file.GetThumbnailAsync(ThumbnailMode.VideosView, 320))
                {
                    if (thumb == null) return null;
                    StorageFile target = await Outbox.CreateAsync(".jpg");
                    using (IRandomAccessStream output = await target.OpenAsync(FileAccessMode.ReadWrite))
                    {
                        await RandomAccessStream.CopyAndCloseAsync(thumb.GetInputStreamAt(0), output.GetOutputStreamAt(0));
                    }
                    return target.Path;
                }
            }
            catch (Exception error)
            {
                Log.Write("chat", "превью видео: " + error.Message);
                return null;
            }
        }

        // -------------------------------------------------------------- смайлы

        private void OnEmojiToggle(object sender, RoutedEventArgs e)
        {
            if (EmojiPanel.Visibility == Visibility.Visible)
            {
                EmojiPanel.Visibility = Visibility.Collapsed;
                InputBox.Focus(FocusState.Programmatic);
                return;
            }
            // Клавиатуру убирает уход фокуса со строки ввода — на сами смайлы.
            EmojiPanel.Visibility = Visibility.Visible;
            EmojiPanel.Focus(FocusState.Programmatic);
        }

        private void OnInputFocus(object sender, RoutedEventArgs e)
        {
            EmojiPanel.Visibility = Visibility.Collapsed;
        }

        private void OnEmojiClick(object sender, ItemClickEventArgs e)
        {
            string emoji = e.ClickedItem as string;
            if (string.IsNullOrEmpty(emoji)) return;
            string text = InputBox.Text ?? "";
            int at = Math.Max(0, Math.Min(InputBox.SelectionStart, text.Length));
            InputBox.Text = text.Substring(0, at) + emoji + text.Substring(at);
            InputBox.SelectionStart = at + emoji.Length;
        }

        // ---------------------------------------------------------- голосовые

        private async void OnMicPressed(object sender, PointerRoutedEventArgs e)
        {
            if (_recorder != null) return;
            MicButton.CapturePointer(e.Pointer);
            _pressX = e.GetCurrentPoint(this).Position.X;
            _recordCancelled = false;
            StopPlaying();

            var recorder = new VoiceRecorder();
            _recorder = recorder;
            RecordTime.Text = "0:00";
            RecordHint.Text = "‹ проведите, чтобы отменить";
            RecordPanel.Visibility = Visibility.Visible;
            InputBox.Visibility = Visibility.Collapsed;
            MicGlyph.Foreground = (Brush)Application.Current.Resources["PhoneAccentBrush"];
            try
            {
                await recorder.StartAsync();
            }
            catch (Exception error)
            {
                _recorder = null;
                EndRecordingUi();
                Log.Fail("chat", "запись голосового", error);
                await new MessageDialog(error is UnauthorizedAccessException
                    ? "Приложению не дали микрофон. Разрешите его в настройках конфиденциальности."
                    : error.Message, "Не записать голосовое").ShowAsync();
                return;
            }
            // Палец могли отпустить, пока микрофон заводился.
            if (_recorder != recorder)
            {
                await recorder.CancelAsync();
                return;
            }
            _recordTimer.Start();
            await Try(() => WaClient.Current.SendPresenceAsync(_chat, "recording"));
        }

        private void OnMicMoved(object sender, PointerRoutedEventArgs e)
        {
            if (_recorder == null || _recordCancelled) return;
            if (_pressX - e.GetCurrentPoint(this).Position.X > 110)
            {
                _recordCancelled = true;
                RecordHint.Text = "отменено";
            }
        }

        private async void OnMicReleased(object sender, PointerRoutedEventArgs e)
        {
            VoiceRecorder recorder = _recorder;
            if (recorder == null) return;
            _recorder = null;
            _recordTimer.Stop();
            MicButton.ReleasePointerCaptures();
            EndRecordingUi();
            var paused = Try(() => WaClient.Current.SendPresenceAsync(_chat, "paused"));

            if (!recorder.IsRecording)
            {
                // Ещё не завелась: OnMicPressed сам её выбросит.
                return;
            }
            if (_recordCancelled || recorder.Elapsed.TotalSeconds < 1)
            {
                await recorder.CancelAsync();
                if (!_recordCancelled) ShowRecordTip();
                return;
            }
            await SendRecordingAsync(recorder);
        }

        private void EndRecordingUi()
        {
            RecordPanel.Visibility = Visibility.Collapsed;
            InputBox.Visibility = Visibility.Visible;
            MicGlyph.ClearValue(TextBlock.ForegroundProperty);
        }

        /// <summary>Короткое касание микрофона: подсказать, как записывать.</summary>
        private async void ShowRecordTip()
        {
            RecordHint.Text = "держите, чтобы записать, отпустите — отправить";
            RecordTime.Text = "";
            RecordPanel.Visibility = Visibility.Visible;
            InputBox.Visibility = Visibility.Collapsed;
            await Task.Delay(1800);
            if (_recorder == null) EndRecordingUi();
        }

        private async Task SendRecordingAsync(VoiceRecorder recorder)
        {
            MessageItem replyTo = _replyTo;
            LoadingBar.Visibility = Visibility.Visible;
            try
            {
                StorageFile file = await recorder.StopAsync();
                var request = new Json.Builder()
                    .Add("chat", _chat)
                    .Add("kind", "ptt")
                    .Add("quotedId", replyTo != null ? replyTo.Id : "");
                if (recorder.IsWav)
                {
                    StorageFile ogg = await Outbox.CreateAsync(".ogg");
                    JsonObject voice = await WaClient.EncodeVoiceAsync(file.Path, ogg.Path);
                    request.Add("path", ogg.Path)
                           .Add("mime", "audio/ogg; codecs=opus")
                           .Add("seconds", voice.Num("seconds"))
                           .Add("waveform", voice.Str("waveform"));
                    var removed = file.DeleteAsync();
                }
                else
                {
                    request.Add("path", file.Path)
                           .Add("mime", "audio/mp4")
                           .Add("seconds", (long)Math.Round(recorder.Elapsed.TotalSeconds));
                }
                JsonObject sent = await WaClient.Current.SendMediaAsync(request.ToString());
                CloseReply();
                if (sent != null) OnMessage(new MessageEvent(_chat, sent, false));
            }
            catch (Exception error)
            {
                await Say("Голосовое не отправилось", error);
            }
            finally
            {
                LoadingBar.Visibility = Visibility.Collapsed;
            }
        }

        // --------------------------------------------------- ответ и правка

        private void StartReply(MessageItem m)
        {
            _editing = null;
            _replyTo = m;
            ReplyTitle.Text = "Ответ " + (m.FromMe ? "себе" : (string.IsNullOrEmpty(m.SenderName) ? Names.Get(m.Sender ?? _chat) : m.SenderName));
            ReplyText.Text = MessageBubble.QuotePreview(m.Kind, m.Text);
            ReplyBar.Visibility = Visibility.Visible;
            InputBox.Focus(FocusState.Programmatic);
        }

        private void StartEdit(MessageItem m)
        {
            _replyTo = null;
            _editing = m;
            ReplyTitle.Text = "Изменение сообщения";
            ReplyText.Text = MessageText.Plain(m.Text);
            ReplyBar.Visibility = Visibility.Visible;
            InputBox.Text = m.Text ?? "";
            InputBox.SelectionStart = InputBox.Text.Length;
            InputBox.Focus(FocusState.Programmatic);
        }

        private void CloseReply()
        {
            if (_editing != null) InputBox.Text = "";
            _replyTo = null;
            _editing = null;
            ReplyBar.Visibility = Visibility.Collapsed;
        }

        private void OnCancelReply(object sender, RoutedEventArgs e)
        {
            CloseReply();
        }

        private void OnQuoteTapped(MessageItem m)
        {
            MessageItem source = Find(m.QuotedId);
            if (source != null) MessageList.ScrollIntoView(source, ScrollIntoViewAlignment.Leading);
        }

        // --------------------------------------------------------- вложения

        private async void OnMediaTapped(MessageItem m)
        {
            if (m.Chat != _chat) return;
            switch (m.Kind)
            {
                case "image":
                    Frame.Navigate(typeof(PhotoPage), m.Chat + "\n" + m.Id);
                    break;
                case "video":
                case "gif":
                case "ptv":
                    Frame.Navigate(typeof(VideoPage), m.Chat + "\n" + m.Id);
                    break;
                case "ptt":
                case "audio":
                    await ToggleVoiceAsync(m);
                    break;
                case "document":
                    await OpenDocumentAsync(m);
                    break;
                case "location":
                case "live_location":
                    await OpenMapAsync(m);
                    break;
            }
        }

        /// <summary>
        /// Голосовое: ядро расшифровывает его и перекладывает из Ogg/Opus в
        /// WAV — системный проигрыватель ни на 8.1, ни на «десятке» Opus не
        /// играет. Музыка (mp3, m4a) играется как есть.
        /// </summary>
        private async Task ToggleVoiceAsync(MessageItem m)
        {
            if (_playing == m)
            {
                if (Player.CurrentState == MediaElementState.Playing)
                {
                    Player.Pause();
                    m.Playing = false;
                }
                else
                {
                    Player.Play();
                    m.Playing = true;
                }
                return;
            }

            StopPlaying();
            m.Busy = true;
            try
            {
                bool opus = m.Kind == "ptt" || (m.Mime ?? "").Contains("ogg") || (m.Mime ?? "").Contains("opus");
                string path = opus ? await WaClient.Current.VoiceWavAsync(m.Chat, m.Id)
                                   : await WaClient.Current.DownloadMediaAsync(m.Chat, m.Id);
                StorageFile file = await StorageFile.GetFileFromPathAsync(path);
                IRandomAccessStream stream = await file.OpenAsync(FileAccessMode.Read);
                Player.SetSource(stream, opus ? "audio/wav" : file.ContentType);
                _playing = m;
                m.Playing = true;
            }
            catch (Exception error)
            {
                await Say("Не воспроизвести", error);
            }
            finally
            {
                m.Busy = false;
            }
        }

        private void StopPlaying()
        {
            if (_playing == null) return;
            Player.Stop();
            _playing.Playing = false;
            _playing = null;
        }

        private void OnPlayerEnded(object sender, RoutedEventArgs e)
        {
            StopPlaying();
        }

        private void OnPlayerFailed(object sender, ExceptionRoutedEventArgs e)
        {
            Log.Write("chat", "проигрыватель: " + e.ErrorMessage);
            StopPlaying();
        }

        private async Task OpenDocumentAsync(MessageItem m)
        {
            m.Busy = true;
            try
            {
                string path = await WaClient.Current.DownloadMediaAsync(m.Chat, m.Id);
                m.MediaPath = path;
                StorageFile file = await StorageFile.GetFileFromPathAsync(path);
                // Открывает система: своего просмотрщика документов нет и быть
                // не может (так же в Lovit).
                if (!await Launcher.LaunchFileAsync(file, new LauncherOptions { DisplayApplicationPicker = false }))
                {
                    await new MessageDialog("Нет приложения, которое открывает такие файлы.").ShowAsync();
                }
            }
            catch (Exception error)
            {
                await Say("Документ не открыть", error);
            }
            finally
            {
                m.Busy = false;
            }
        }

        private static async Task OpenMapAsync(MessageItem m)
        {
            JsonObject e = m.Extra != null && m.Extra.ValueType == JsonValueType.Object ? m.Extra.GetObject() : null;
            if (e == null) return;
            string lat = e.Real("lat").ToString(CultureInfo.InvariantCulture);
            string lon = e.Real("lon").ToString(CultureInfo.InvariantCulture);
            string name = Uri.EscapeDataString(e.Str("name").Length > 0 ? e.Str("name") : "Место");
            await Launcher.LaunchUriAsync(new Uri("bingmaps:?collection=point." + lat + "_" + lon + "_" + name + "&lvl=16"));
        }

        // -------------------------------------------------------------- меню

        private static readonly string[] QuickReactions = { "\U0001F44D", "❤️", "\U0001F602", "\U0001F62E", "\U0001F622", "\U0001F64F" };

        private void OnMessageMenu(MessageItem m, FrameworkElement anchor)
        {
            if (m.Chat != _chat || m.IsSystem) return;
            var menu = new MenuFlyout();
            if (m.CanReply) Item(menu, "ответить", () => StartReply(m));
            if (m.CanReply) Item(menu, "реакция", () => ShowReactions(m, anchor));
            if (!string.IsNullOrEmpty(m.Text)) Item(menu, "копировать", () => CopyText(m.Text));
            if (m.CanReply) Item(menu, "переслать", () => Frame.Navigate(typeof(ChatPickerPage), m.Chat + "\n" + m.Id));
            if (m.CanEdit) Item(menu, "изменить", () => StartEdit(m));
            Item(menu, "удалить у меня", async () => await DeleteAsync(m, false));
            if (m.CanDeleteForEveryone) Item(menu, "удалить у всех", async () => await DeleteAsync(m, true));
            menu.ShowAt(anchor);
        }

        private static void Item(MenuFlyout menu, string text, Action action)
        {
            var entry = new MenuFlyoutItem { Text = text };
            entry.Click += (s, e) => action();
            menu.Items.Add(entry);
        }

        private void ShowReactions(MessageItem m, FrameworkElement anchor)
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            var flyout = new Flyout { Content = row };
            string mine = null;
            if (m.Reactions != null)
                foreach (MessageItem.Reaction r in m.Reactions)
                    if (r.Mine) mine = r.Emoji;

            foreach (string emoji in QuickReactions)
            {
                var button = new Button
                {
                    Content = new TextBlock { Text = emoji, FontSize = 26 },
                    MinWidth = 0,
                    Padding = new Thickness(8, 4, 8, 4),
                    BorderThickness = new Thickness(emoji == mine ? 2 : 0)
                };
                string chosen = emoji == mine ? "" : emoji;  // та же реакция второй раз — снять
                button.Click += async (s, e) =>
                {
                    flyout.Hide();
                    await Try(() => WaClient.Current.ReactAsync(m.Chat, m.Id, m.FromMe, m.Sender, chosen));
                };
                row.Children.Add(button);
            }
            flyout.ShowAt(anchor);
        }

        private async Task DeleteAsync(MessageItem m, bool forEveryone)
        {
            try
            {
                await WaClient.Current.DeleteAsync(m.Chat, m.Id, m.FromMe, m.Sender, m.Timestamp, forEveryone);
            }
            catch (Exception error)
            {
                await Say("Не удалилось", error);
            }
        }

        private static async void CopyText(string text)
        {
#if WINDOWS_PHONE_APP
            // Буфера обмена приложениям Windows Phone 8.1 не дано: текст
            // показывается выделяемым — копирует его уже сама система.
            var box = new TextBox { Text = text, IsReadOnly = true, TextWrapping = TextWrapping.Wrap };
            var dialog = new ContentDialog { Title = "Текст сообщения", Content = box, PrimaryButtonText = "готово" };
            box.Loaded += (s, e) => box.SelectAll();
            await dialog.ShowAsync();
#else
            var package = new Windows.ApplicationModel.DataTransfer.DataPackage();
            package.SetText(text);
            Windows.ApplicationModel.DataTransfer.Clipboard.SetContent(package);
            await Task.FromResult(0);
#endif
        }

        // ---------------------------------------------------------- помощь

        private static async Task Try(Func<Task> action)
        {
            try
            {
                await action();
            }
            catch (Exception error)
            {
                Log.Write("chat", error.Message);
            }
        }

        private static async Task Say(string what, Exception error)
        {
            Log.Fail("chat", what, error);
            var wa = error as Core.Native.WaException;
            string text = wa != null && wa.NotConnected ? "Нет соединения с WhatsApp." : error.Message;
            await new MessageDialog(text, what).ShowAsync();
        }
    }
}
