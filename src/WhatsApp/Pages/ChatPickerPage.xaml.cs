using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.UI.Popups;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Выбор чата, куда переслать сообщение, с отбором по названию. Чаты,
    /// куда писать нельзя (каналы, группы «только админы»), не показываются.
    /// </summary>
    public sealed partial class ChatPickerPage : Page
    {
        private string _fromChat, _messageId;

        public ChatPickerPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            string[] parts = ((string)e.Parameter).Split('\n');
            _fromChat = parts[0];
            _messageId = parts[1];
            await LoadAsync("");
        }

        private async Task LoadAsync(string search)
        {
            try
            {
                JsonArray chats = await WaClient.Current.GetChatsAsync(false, search);
                var rows = new List<Row>();
                foreach (IJsonValue v in chats)
                {
                    JsonObject o = v.GetObject();
                    if (o.Bool("readOnly") || o.Str("jid").EndsWith("@newsletter")) continue;
                    rows.Add(new Row
                    {
                        Jid = o.Str("jid"),
                        Title = o.Str("title"),
                        Detail = o.Bool("group") ? "группа" : Formats.Phone(o.Str("jid"))
                    });
                }
                Chats.ItemsSource = rows;
            }
            catch (Exception error)
            {
                Log.Fail("chat", "выбор чата", error);
            }
        }

        private async void OnFilterChanged(object sender, TextChangedEventArgs e)
        {
            await LoadAsync(Filter.Text.Trim());
        }

        private async void OnPicked(object sender, ItemClickEventArgs e)
        {
            var row = e.ClickedItem as Row;
            if (row == null) return;
            try
            {
                await WaClient.Current.ForwardAsync(_fromChat, new[] { _messageId }, row.Jid);
                Frame.GoBack();
            }
            catch (Exception error)
            {
                await new MessageDialog(error.Message, "Не переслалось").ShowAsync();
            }
        }

        public sealed class Row
        {
            public string Jid { get; set; }
            public string Title { get; set; }
            public string Detail { get; set; }
        }
    }
}
