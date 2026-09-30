using System;
using System.Collections.Generic;
using Windows.Data.Json;
using Windows.UI.Popups;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Models;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Новая группа: название и участники из контактов. Создаёт её сервер;
    /// в ответ приходит её JID, и сразу открывается переписка.
    /// </summary>
    public sealed partial class NewGroupPage : Page
    {
        public NewGroupPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            Busy.Visibility = Visibility.Visible;
            try
            {
                var list = new List<ContactItem>();
                foreach (IJsonValue v in await WaClient.Current.GetContactsAsync())
                    list.Add(new ContactItem(v.GetObject()));
                People.ItemsSource = list;
                if (list.Count == 0) Hint.Text = "Контактов пока нет: они приходят с телефона вместе с историей.";
            }
            catch (Exception error)
            {
                Log.Fail("chat", "контакты для группы", error);
            }
            finally
            {
                Busy.Visibility = Visibility.Collapsed;
            }
        }

        private void OnChanged(object sender, object e)
        {
            CreateButton.IsEnabled = (SubjectBox.Text ?? "").Trim().Length > 0 && People.SelectedItems.Count > 0;
        }

        private async void OnCreate(object sender, RoutedEventArgs e)
        {
            var jids = new List<string>();
            foreach (object o in People.SelectedItems)
            {
                var c = o as ContactItem;
                if (c != null) jids.Add(c.Jid);
            }

            CreateButton.IsEnabled = false;
            Busy.Visibility = Visibility.Visible;
            try
            {
                JsonObject chat = await WaClient.Current.CreateGroupAsync(SubjectBox.Text.Trim(), jids.ToArray());
                string jid = chat != null ? chat.Str("jid") : "";
                if (jid.Length == 0) return;
                Frame.Navigate(typeof(ChatPage), jid);
                // «Назад» из новой группы ведёт в список, а не сюда.
                Frame.BackStack.RemoveAt(Frame.BackStack.Count - 1);
            }
            catch (Exception error)
            {
                Log.Fail("chat", "группа не создалась", error);
                var wa = error as Core.Native.WaException;
                await new MessageDialog(wa != null && wa.NotConnected ? "Нет соединения с WhatsApp." : error.Message,
                                        "Группа не создалась").ShowAsync();
            }
            finally
            {
                Busy.Visibility = Visibility.Collapsed;
                OnChanged(null, null);
            }
        }
    }
}
