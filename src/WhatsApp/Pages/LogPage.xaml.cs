using System;
using System.Threading.Tasks;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Navigation;
using WhatsApp.Core;
using WhatsApp.Core.Media;

namespace WhatsApp.Pages
{
    /// <summary>
    /// Журнал (Log из Lovit): то, что было до падения, лежит в файле —
    /// его и показываем, а сохранить можно туда, куда разрешит система.
    /// </summary>
    public sealed partial class LogPage : Page
    {
        public LogPage()
        {
            InitializeComponent();
        }

        protected override async void OnNavigatedTo(NavigationEventArgs e)
        {
            base.OnNavigatedTo(e);
            await ShowAsync();
        }

        private async Task ShowAsync()
        {
            string text = await Log.ReadAsync();
            // Хвост: TextBlock с сотнями тысяч знаков на телефоне неподъёмен.
            if (text.Length > 60000) text = "…\n" + text.Substring(text.Length - 60000);
            if (!Log.WritesEverything)
                text = "(пишутся только падения; подробный журнал включается в настройках)\n\n" + text;
            LogText.Text = text;
            await Task.Delay(100);
            Scroller.ChangeView(null, Scroller.ScrollableHeight, null);
        }

        private async void OnSave(object sender, RoutedEventArgs e)
        {
            await FilePicking.SaveAsync("whatsapp-log.txt", await Log.ReadAsync());
        }

        private async void OnClear(object sender, RoutedEventArgs e)
        {
            await Log.ClearAsync();
            await ShowAsync();
        }

        private async void OnRefresh(object sender, RoutedEventArgs e)
        {
            await ShowAsync();
        }
    }
}
