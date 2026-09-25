using System;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using WhatsApp.Core;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Переписка с номером, которого нет в списке чатов. Сначала у сервера
    /// спрашивается, есть ли у номера WhatsApp (USync) — писать в пустоту
    /// бессмысленно, а сервер такому сообщению молча не обрадуется.
    /// </summary>
    public sealed partial class NewChatPage : Page
    {
        public NewChatPage()
        {
            InitializeComponent();
        }

        private async void OnOpen(object sender, RoutedEventArgs e)
        {
            string digits = "";
            foreach (char c in PhoneBox.Text ?? "")
                if (c >= '0' && c <= '9') digits += c;
            if (digits.Length < 8)
            {
                Result.Text = "Номер целиком, с кодом страны.";
                return;
            }

            OpenButton.IsEnabled = false;
            Result.Text = "Проверяем номер…";
            try
            {
                string jid = await WaClient.Current.FindOnWhatsAppAsync("+" + digits);
                if (jid == null)
                {
                    Result.Text = "У этого номера нет WhatsApp.";
                    return;
                }
                Frame.Navigate(typeof(ChatPage), jid);
            }
            catch (Exception error)
            {
                Result.Text = "Не проверить: " + error.Message;
            }
            finally
            {
                OpenButton.IsEnabled = true;
            }
        }
    }
}
