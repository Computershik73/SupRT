using Windows.Data.Json;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Media;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Models
{
    /// <summary>Строка списка контактов: имя, ниже статус или номер.</summary>
    public sealed class ContactItem : Bindable
    {
        private ImageSource _avatar;
        private bool _selected;

        public ContactItem(JsonObject o)
        {
            Jid = o.Str("jid");
            Title = o.Str("title");
            Phone = o.Str("phoneNumber");
            string status = o.Str("status");
            Subtitle = status.Length > 0 ? status : Formats.Phone(Jid);
            Names.Remember(Jid, Title);
        }

        public string Jid { get; private set; }
        public string Title { get; private set; }
        public string Phone { get; private set; }
        public string Subtitle { get; private set; }

        public ImageSource Avatar
        {
            get { return _avatar; }
            set
            {
                if (Set(ref _avatar, value)) Changed("InitialsVisibility");
            }
        }

        public Visibility InitialsVisibility { get { return _avatar == null ? Visibility.Visible : Visibility.Collapsed; } }

        public bool AvatarRequested { get; set; }

        /// <summary>Отмечен при выборе участников группы.</summary>
        public bool Selected
        {
            get { return _selected; }
            set { Set(ref _selected, value); }
        }
    }
}
