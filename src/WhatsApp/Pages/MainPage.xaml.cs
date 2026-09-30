using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.UI.Popups;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Controls.Primitives;
using Windows.UI.Xaml.Input;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Models;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Главная, как у официального WhatsApp для Windows Phone: пивот «чаты —
    /// контакты — архив», над ним «WHATSAPP» и число чатов, ждущих ответа.
    /// Сам список держит ядро (SQLite), здесь — его отражение: при открытии
    /// читается целиком, дальше правится по событиям «chat», не перечитываясь.
    /// </summary>
    public sealed partial class MainPage : Page, IHandlesBack
    {
        private readonly ObservableCollection<ChatItem> _chats = new ObservableCollection<ChatItem>();
        private readonly ObservableCollection<ChatItem> _archive = new ObservableCollection<ChatItem>();
        private readonly Dictionary<string, ChatItem> _byJid = new Dictionary<string, ChatItem>();
        private readonly ObservableCollection<ContactItem> _contacts = new ObservableCollection<ContactItem>();
        private bool _contactsLoaded;
        private readonly DispatcherTimer _reload;
        private string _search = "";

        public MainPage()
        {
            InitializeComponent();
            NavigationCacheMode = NavigationCacheMode.Required;
            ChatList.ItemsSource = _chats;
            ArchiveList.ItemsSource = _archive;
            ContactList.ItemsSource = _contacts;
            ChatList.Holding += OnRowHolding;
            ArchiveList.Holding += OnRowHolding;
            ChatList.RightTapped += OnRowRightTapped;
            ArchiveList.RightTapped += OnRowRightTapped;

            // История приходит пачками по многу чатов — перечитываем список
            // один раз после паузы, а не на каждую пачку.
            _reload = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1.5) };
            _reload.Tick += async (s, e) =>
            {
                _reload.Stop();
                await ReloadAsync();
            };
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            WaClient c = WaClient.Current;
            c.ChatChanged += OnChatChanged;
            c.ChatDeleted += OnChatDeleted;
            c.HistorySynced += OnHistory;
            c.StateChanged += OnState;
            c.PresenceChanged += OnPresence;
            c.AvatarChanged += OnAvatarChanged;
            OnState(c.State);
            // Всегда: пока открыт чат, подписки сняты, и за это время чаты
            // менялись (прочитали, пришли сообщения).
            await ReloadAsync();
            if (Tabs.SelectedIndex == 1) await LoadContactsAsync();
        }

        protected override void OnNavigatedFrom(NavigationEventArgs e)
        {
            base.OnNavigatedFrom(e);
            WaClient c = WaClient.Current;
            c.ChatChanged -= OnChatChanged;
            c.ChatDeleted -= OnChatDeleted;
            c.HistorySynced -= OnHistory;
            c.StateChanged -= OnState;
            c.PresenceChanged -= OnPresence;
            c.AvatarChanged -= OnAvatarChanged;
        }

        public bool HandleBack()
        {
            if (SearchBox.Visibility != Visibility.Visible) return false;
            CloseSearch();
            return true;
        }

        // -------------------------------------------------------------- список

        private async Task ReloadAsync()
        {
            try
            {
                JsonArray chats = await WaClient.Current.GetChatsAsync(false, _search);
                JsonArray archived = await WaClient.Current.GetChatsAsync(true, _search);
                Fill(_chats, chats);
                Fill(_archive, archived);
                EmptyText.Visibility = _chats.Count == 0 && _search.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
                UpdateUnreadMark();
            }
            catch (Exception error)
            {
                Log.Fail("chat", "список чатов", error);
            }
        }

        private void Fill(ObservableCollection<ChatItem> target, JsonArray source)
        {
            var seen = new HashSet<string>();
            int index = 0;
            foreach (IJsonValue v in source)
            {
                JsonObject o = v.GetObject();
                string jid = o.Str("jid");
                seen.Add(jid);
                ChatItem item;
                if (_byJid.TryGetValue(jid, out item)) item.Update(o);
                else
                {
                    item = new ChatItem(o);
                    _byJid[jid] = item;
                }

                int at = target.IndexOf(item);
                if (at < 0)
                {
                    // Мог жить в другом списке (разархивировали).
                    (_chats == target ? _archive : _chats).Remove(item);
                    target.Insert(Math.Min(index, target.Count), item);
                }
                else if (at != index)
                {
                    target.Move(at, index);
                }
                index++;
            }
            for (int i = target.Count - 1; i >= 0; i--)
            {
                if (!seen.Contains(target[i].Jid)) target.RemoveAt(i);
            }
        }

        /// <summary>Чат изменился: переставить на своё место, не перечитывая список.</summary>
        private void OnChatChanged(JsonObject o)
        {
            if (o == null || _search.Length > 0) return;
            string jid = o.Str("jid");
            ChatItem item;
            if (!_byJid.TryGetValue(jid, out item))
            {
                if (o.Num("ts") == 0 && !o.Bool("group")) return;  // пустой, без единого сообщения
                item = new ChatItem(o);
                _byJid[jid] = item;
            }
            else
            {
                item.Update(o);
            }

            ObservableCollection<ChatItem> target = item.Archived ? _archive : _chats;
            (item.Archived ? _chats : _archive).Remove(item);

            int current = target.IndexOf(item);
            if (current >= 0) target.RemoveAt(current);
            int place = 0;
            while (place < target.Count && Before(target[place], item)) place++;
            target.Insert(place, item);
            EmptyText.Visibility = _chats.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            UpdateUnreadMark();
        }

        /// <summary>«WHATSAPP ✉ 2» — сколько чатов ждут ответа (архив не в счёт).</summary>
        private void UpdateUnreadMark()
        {
            int n = 0;
            foreach (ChatItem c in _chats)
                if (c.Unread != 0 && !c.IsMuted) n++;
            UnreadCount.Text = n.ToString();
            UnreadMark.Visibility = n > 0 ? Visibility.Visible : Visibility.Collapsed;
        }

        /// <summary>Порядок как у ядра: закреплённые сверху, дальше свежие.</summary>
        private static bool Before(ChatItem a, ChatItem b)
        {
            if (a.Pinned != b.Pinned) return a.Pinned;
            return a.Timestamp >= b.Timestamp;
        }

        private void OnChatDeleted(string jid)
        {
            ChatItem item;
            if (!_byJid.TryGetValue(jid, out item)) return;
            _chats.Remove(item);
            _archive.Remove(item);
            _byJid.Remove(jid);
            UpdateUnreadMark();
        }

        private void OnHistory(JsonObject e)
        {
            _reload.Stop();
            _reload.Start();
            _contactsLoaded = false;  // с историей приходят и контакты
            // На телефоне ход загрузки — в системной строке (SystemTray).
            if (SystemTray.IsAvailable) return;
            if (e.Has("progress") && e.Num("progress") < 100)
            {
                ShowStatus("загружается история с телефона… " + e.Num("progress") + "%");
            }
            else if (WaClient.Current.IsOpen)
            {
                StatusBar.Visibility = Visibility.Collapsed;
            }
        }

        private void OnPresence(PresenceEvent p)
        {
            ChatItem item;
            if (!_byJid.TryGetValue(p.Chat, out item)) return;
            string typing = null;
            foreach (PresenceEvent.Entry entry in p.Entries)
            {
                if (entry.State == "composing") typing = item.IsGroup ? Names.Get(entry.Jid) + " печатает…" : "печатает…";
                else if (entry.State == "recording") typing = item.IsGroup ? Names.Get(entry.Jid) + " записывает…" : "записывает голосовое…";
            }
            item.Typing = typing;
        }

        private async void OnAvatarChanged(string jid)
        {
            ChatItem item;
            if (!_byJid.TryGetValue(jid, out item)) return;
            item.Avatar = await Avatars.GetAsync(jid, 116);
        }

        private async void OnRowShown(ListViewBase sender, ContainerContentChangingEventArgs args)
        {
            var item = args.Item as ChatItem;
            if (item == null || item.AvatarRequested || args.InRecycleQueue) return;
            item.AvatarRequested = true;
            item.Avatar = await Avatars.GetAsync(item.Jid, 116);
        }

        private void OnChatClick(object sender, ItemClickEventArgs e)
        {
            var item = e.ClickedItem as ChatItem;
            if (item != null) Frame.Navigate(typeof(ChatPage), item.Jid);
        }

        // ----------------------------------------------------------- контакты

        private async void OnTabChanged(object sender, SelectionChangedEventArgs e)
        {
            if (Tabs.SelectedIndex == 1 && !_contactsLoaded) await LoadContactsAsync();
        }

        private async Task LoadContactsAsync()
        {
            try
            {
                JsonArray list = await WaClient.Current.GetContactsAsync(_search);
                _contacts.Clear();
                foreach (IJsonValue v in list) _contacts.Add(new ContactItem(v.GetObject()));
                _contactsLoaded = true;
                NoContactsText.Visibility = _contacts.Count == 0 && _search.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
            }
            catch (Exception error)
            {
                Log.Fail("chat", "контакты", error);
            }
        }

        private async void OnContactShown(ListViewBase sender, ContainerContentChangingEventArgs args)
        {
            var item = args.Item as ContactItem;
            if (item == null || item.AvatarRequested || args.InRecycleQueue) return;
            item.AvatarRequested = true;
            item.Avatar = await Avatars.GetAsync(item.Jid, 116);
        }

        private void OnContactClick(object sender, ItemClickEventArgs e)
        {
            var item = e.ClickedItem as ContactItem;
            if (item != null) Frame.Navigate(typeof(ChatPage), item.Jid);
        }

        // --------------------------------------------------------- соединение

        private void OnState(string state)
        {
            switch (state)
            {
                case "open":
                    StatusBar.Visibility = Visibility.Collapsed;
                    break;
                case "connecting":
                    // На телефоне — точки в системной строке, как у официального клиента.
                    if (SystemTray.IsAvailable) StatusBar.Visibility = Visibility.Collapsed;
                    else ShowStatus("соединение…");
                    break;
                case "waiting":
                    ShowStatus("нет связи с WhatsApp, повтор… (нажмите, чтобы сейчас)");
                    break;
                case "closed":
                    ShowStatus(ClosedText(WaClient.Current.StateReason) + " — нажмите, чтобы подключиться");
                    break;
            }
        }

        private static string ClosedText(int reason)
        {
            switch (reason)
            {
                case 440: return "Сессию открыли на другом устройстве";
                case 405: return "WhatsApp отклонил версию клиента";
                case 403: return "Доступ запрещён сервером";
                default: return "Соединение закрыто (" + reason + ")";
            }
        }

        private void ShowStatus(string text)
        {
            StatusText.Text = text;
            StatusBar.Visibility = Visibility.Visible;
        }

        private void OnStatusTapped(object sender, TappedRoutedEventArgs e)
        {
            WaClient.Current.ReconnectNow();
        }

        // --------------------------------------------------------------- меню

        private void OnRowHolding(object sender, HoldingRoutedEventArgs e)
        {
            if (e.HoldingState != Windows.UI.Input.HoldingState.Started) return;
            ShowRowMenu(e.OriginalSource as FrameworkElement);
        }

        private void OnRowRightTapped(object sender, RightTappedRoutedEventArgs e)
        {
            ShowRowMenu(e.OriginalSource as FrameworkElement);
        }

        private void ShowRowMenu(FrameworkElement source)
        {
            var item = source != null ? source.DataContext as ChatItem : null;
            if (item == null) return;

            var menu = new MenuFlyout();
            Add(menu, item.Pinned ? "открепить" : "закрепить", () => Modify(item, new Json.Builder().Add("chat", item.Jid).Add("pin", !item.Pinned)));
            Add(menu, item.Archived ? "из архива" : "в архив", () => Modify(item, new Json.Builder().Add("chat", item.Jid).Add("archive", !item.Archived)));
            Add(menu, item.Unread != 0 ? "прочитано" : "непрочитано", () =>
            {
                if (item.Unread != 0)
                {
                    item.Unread = 0;
                    return WaClient.Current.MarkReadAsync(item.Jid);
                }
                return Modify(item, new Json.Builder().Add("chat", item.Jid).Add("markUnread", true));
            });
            Add(menu, item.IsMuted ? "включить звук" : "без звука на 8 часов", () => Modify(item,
                new Json.Builder().Add("chat", item.Jid).Add("muteUntilMs", item.IsMuted ? 0 : Clock.NowMs + 8 * 3600 * 1000L)));
            Add(menu, "удалить чат", async () =>
            {
                var ask = new MessageDialog("Удалить чат «" + item.Title + "» на всех ваших устройствах?");
                ask.Commands.Add(new UICommand("удалить") { Id = 1 });
                ask.Commands.Add(new UICommand("отмена") { Id = 0 });
                IUICommand answer = await ask.ShowAsync();
                if (answer != null && (int)answer.Id == 1)
                {
                    await Modify(item, new Json.Builder().Add("chat", item.Jid).Add("delete", true));
                }
            });
            menu.ShowAt(source);
        }

        private static void Add(MenuFlyout menu, string text, Func<Task> action)
        {
            var entry = new MenuFlyoutItem { Text = text };
            entry.Click += async (s, e) =>
            {
                try
                {
                    await action();
                }
                catch (Exception error)
                {
                    await new MessageDialog(error.Message, "Не вышло").ShowAsync();
                }
            };
            menu.Items.Add(entry);
        }

        private static Task Modify(ChatItem item, Json.Builder request)
        {
            return WaClient.Current.ModifyChatAsync(request.ToString());
        }

        // ------------------------------------------------------- нижняя панель

        private void OnNewChat(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(NewChatPage));
        }

        private void OnNewGroup(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(NewGroupPage));
        }

        private void OnSearch(object sender, RoutedEventArgs e)
        {
            if (SearchBox.Visibility == Visibility.Visible)
            {
                CloseSearch();
                return;
            }
            SearchBox.Visibility = Visibility.Visible;
            SearchBox.Focus(FocusState.Programmatic);
        }

        private async void CloseSearch()
        {
            SearchBox.Text = "";
            SearchBox.Visibility = Visibility.Collapsed;
            _search = "";
            await ReloadAsync();
            if (_contactsLoaded || Tabs.SelectedIndex == 1) await LoadContactsAsync();
        }

        /// <summary>Поиск — по тому списку, что открыт: чатам и архиву или контактам.</summary>
        private async void OnSearchChanged(object sender, TextChangedEventArgs e)
        {
            _search = SearchBox.Text.Trim();
            if (Tabs.SelectedIndex == 1) await LoadContactsAsync();
            else await ReloadAsync();
        }

        private async void OnRefresh(object sender, RoutedEventArgs e)
        {
            WaClient.Current.ReconnectNow();
            await ReloadAsync();
        }

        private void OnSettings(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(SettingsPage));
        }

        private void OnLog(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(LogPage));
        }

        private void OnAbout(object sender, RoutedEventArgs e)
        {
            Frame.Navigate(typeof(AboutPage));
        }
    }
}
