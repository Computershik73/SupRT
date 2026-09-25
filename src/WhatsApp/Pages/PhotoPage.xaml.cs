using System;
using Windows.Data.Json;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Input;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Core.Media;
using WhatsApp.Ui;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Фотография на весь экран, с увеличением щипком и двойным нажатием.
    /// Разбирается не крупнее 1600 точек — больше экрану показать негде, а
    /// память телефона не резиновая (правило из Lovit).
    /// </summary>
    public sealed partial class PhotoPage : Page
    {
        public PhotoPage()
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
                if (m != null) Caption.Text = MessageText.Plain(m.Str("text"));
                string path = await WaClient.Current.DownloadMediaAsync(chat, id);
                ImageSource image = await ImageLoader.FromFileAsync(path, 1600);
                Picture.Source = image;
            }
            catch (Exception error)
            {
                Caption.Text = "Фотографию не получить: " + error.Message;
            }
            finally
            {
                Wait.IsActive = false;
                Wait.Visibility = Visibility.Collapsed;
            }
        }

        private void OnDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
        {
            float target = Zoomer.ZoomFactor > 1.1f ? 1f : 2.5f;
#if WINDOWS_PHONE_APP
            Zoomer.ZoomToFactor(target);
#else
            Zoomer.ChangeView(null, null, target);
#endif
        }
    }
}
