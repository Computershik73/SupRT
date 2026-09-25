using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.UI.Popups;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>Сведения о собеседнике или группе: аватарка, номер, описание, состав.</summary>
    public sealed partial class ChatInfoPage : Page
    {
        private string _jid;
        private JsonObject _chat;

        public ChatInfoPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            _jid = (string)e.Parameter;
            bool group = _jid.EndsWith("@g.us");

            try
            {
                _chat = await WaClient.Current.GetChatAsync(_jid);
            }
            catch (Exception)
            {
                _chat = null;
            }
            string title = _chat != null ? _chat.Str("title") : Formats.Phone(_jid);
            TitleText.Text = title;
            AvatarBox.Background = Palette.For(_jid);
            AvatarInitials.Text = Formats.Initials(title);
            MuteButton.Content = _chat != null && _chat.Num("mutedUntil") != 0 ? "включить звук" : "без звука на 8 часов";
            ArchiveButton.Content = _chat != null && _chat.Bool("archived") ? "вернуть из архива" : "в архив";

            if (group) await LoadGroupAsync();
            else await LoadContactAsync();

            try
            {
                string path = await WaClient.Current.ProfilePictureAsync(_jid, true);
                if (!string.IsNullOrEmpty(path))
                {
                    ImageSource image = await Core.Media.ImageLoader.FromFileAsync(path, 480);
                    if (image != null)
                    {
                        AvatarImage.Source = image;
                        AvatarInitials.Visibility = Visibility.Collapsed;
                    }
                }
            }
            catch (Exception)
            {
                // скрыта или нет сети — остаются буквы
            }
        }

        private async Task LoadContactAsync()
        {
            PhoneText.Text = Formats.Phone(_jid);
            try
            {
                JsonObject c = await WaClient.Current.GetContactAsync(_jid);
                if (c == null) return;
                var lines = new List<string>();
                if (c.Str("notify").Length > 0 && c.Str("notify") != TitleText.Text) lines.Add("~" + c.Str("notify"));
                if (c.Str("verifiedName").Length > 0) lines.Add("Бизнес: " + c.Str("verifiedName"));
                if (c.Str("status").Length > 0) lines.Add(c.Str("status"));
                if (lines.Count > 0)
                {
                    AboutHeader.Visibility = Visibility.Visible;
                    AboutText.Text = string.Join("\n", lines);
                }
            }
            catch (Exception error)
            {
                Log.Write("chat", "карточка контакта: " + error.Message);
            }
        }

        private async Task LoadGroupAsync()
        {
            PhoneText.Text = "группа";
            try
            {
                JsonObject g = await WaClient.Current.GetGroupAsync(_jid);
                if (g == null) return;
                if (g.Str("desc").Length > 0)
                {
                    AboutHeader.Visibility = Visibility.Visible;
                    AboutText.Text = g.Str("desc");
                }
                if (g.Has("creation")) PhoneText.Text = "группа, создана " + Formats.FromUnix(g.Num("creation")).ToString("d MMMM yyyy");

                var members = new List<Member>();
                foreach (IJsonValue v in g.Arr("participants"))
                {
                    JsonObject p = v.GetObject();
                    string admin = p.Str("admin");
                    members.Add(new Member
                    {
                        Name = p.Str("name"),
                        Detail = Formats.Phone(p.Str("jid")) + (admin == "superadmin" ? " · владелец" : admin == "admin" ? " · админ" : "")
                    });
                    Names.Remember(p.Str("jid"), p.Str("name"));
                }
                MembersHeader.Text = "участники (" + members.Count + ")";
                MembersHeader.Visibility = Visibility.Visible;
                Members.ItemsSource = members;
            }
            catch (Exception error)
            {
                AboutText.Text = "Сведения о группе не получить: " + error.Message;
            }
        }

        public sealed class Member
        {
            public string Name { get; set; }
            public string Detail { get; set; }
        }

        private async Task ModifyAsync(Json.Builder request)
        {
            try
            {
                await WaClient.Current.ModifyChatAsync(request.ToString());
            }
            catch (Exception error)
            {
                await new MessageDialog(error.Message, "Не вышло").ShowAsync();
            }
        }

        private async void OnMute(object sender, RoutedEventArgs e)
        {
            bool muted = _chat != null && _chat.Num("mutedUntil") != 0;
            await ModifyAsync(new Json.Builder().Add("chat", _jid).Add("muteUntilMs", muted ? 0 : Clock.NowMs + 8 * 3600 * 1000L));
            MuteButton.Content = muted ? "без звука на 8 часов" : "включить звук";
            _chat = await WaClient.Current.GetChatAsync(_jid);
        }

        private async void OnArchive(object sender, RoutedEventArgs e)
        {
            bool archived = _chat != null && _chat.Bool("archived");
            await ModifyAsync(new Json.Builder().Add("chat", _jid).Add("archive", !archived));
            ArchiveButton.Content = archived ? "в архив" : "вернуть из архива";
            _chat = await WaClient.Current.GetChatAsync(_jid);
        }

        private async void OnClear(object sender, RoutedEventArgs e)
        {
            if (!await ConfirmAsync("Очистить историю этого чата на всех ваших устройствах?", "очистить")) return;
            await ModifyAsync(new Json.Builder().Add("chat", _jid).Add("clear", true));
        }

        private async void OnDelete(object sender, RoutedEventArgs e)
        {
            if (!await ConfirmAsync("Удалить чат на всех ваших устройствах?", "удалить")) return;
            await ModifyAsync(new Json.Builder().Add("chat", _jid).Add("delete", true));
            Frame.Navigate(typeof(MainPage));
            Frame.BackStack.Clear();
        }

        private static async Task<bool> ConfirmAsync(string question, string yes)
        {
            var ask = new MessageDialog(question);
            ask.Commands.Add(new UICommand(yes) { Id = 1 });
            ask.Commands.Add(new UICommand("отмена") { Id = 0 });
            IUICommand answer = await ask.ShowAsync();
            return answer != null && (int)answer.Id == 1;
        }
    }
}
