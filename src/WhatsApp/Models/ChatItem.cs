using Windows.Data.Json;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Media;
using WhatsApp.Core;
using WhatsApp.Ui;

namespace WhatsApp.Models
{
    /// <summary>Строка списка чатов.</summary>
    public sealed class ChatItem : Bindable
    {
        private string _title, _preview, _time, _lastSender;
        private int _unread, _lastStatus;
        private long _ts, _mutedUntil;
        private bool _pinned, _archived, _lastFromMe, _readOnly;
        private string _lastKind;
        private ImageSource _avatar;
        private string _typing;

        public ChatItem(JsonObject o)
        {
            Jid = o.Str("jid");
            IsGroup = o.Bool("group");
            Update(o);
        }

        public string Jid { get; private set; }
        public bool IsGroup { get; private set; }

        public void Update(JsonObject o)
        {
            Title = o.Str("title");
            Names.Remember(Jid, Title);
            _ts = o.Num("ts");
            Time = Formats.ChatTime(_ts);
            Unread = (int)o.Num("unread");
            Pinned = o.Bool("pinned");
            Archived = o.Bool("archived");
            MutedUntil = o.Num("mutedUntil");
            _lastFromMe = o.Bool("lastFromMe");
            _lastSender = o.Str("lastSender");
            _lastKind = o.Str("lastKind");
            _lastStatus = (int)o.Num("lastStatus");
            _readOnly = o.Bool("readOnly");
            string preview = o.Str("preview");
            if (_lastKind == "deleted") preview = "Сообщение удалено";
            else if (_lastKind == "system") preview = "";
            else if (_lastKind == "unsupported") preview = "Сообщение";
            Preview = OneLine(preview);
            Changed("Ticks");
            Changed("SenderPrefix");
            Changed("Timestamp");
        }

        /// <summary>
        /// Превью — одной строкой: перевод строки в сообщении иначе растягивал
        /// строку списка на несколько (TextWrapping=NoWrap их не убирает).
        /// </summary>
        private static string OneLine(string text)
        {
            // Любой пробельный знак, а не только \n: текст из iOS и офисных
            // программ переносит строки знаками U+2028 / U+2029 / U+0085.
            if (string.IsNullOrEmpty(text)) return text;
            bool any = false;
            foreach (char c in text)
                if (c != ' ' && char.IsWhiteSpace(c)) { any = true; break; }
            if (!any) return text;
            var sb = new System.Text.StringBuilder(text.Length);
            bool space = false;
            foreach (char c in text)
            {
                bool ws = char.IsWhiteSpace(c);
                if (ws)
                {
                    if (!space && sb.Length > 0) sb.Append(' ');
                    space = true;
                }
                else
                {
                    sb.Append(c);
                    space = false;
                }
            }
            return sb.ToString().TrimEnd();
        }

        public long Timestamp { get { return _ts; } }

        public string Title
        {
            get { return _title; }
            private set
            {
                if (Set(ref _title, value)) Changed("Initials");
            }
        }

        public string Initials { get { return Formats.Initials(_title); } }

        /// <summary>Цвет кружка без аватарки: выведен из JID, поэтому постоянен.</summary>
        public Brush Color { get { return Palette.For(Jid); } }

        /// <summary>Силуэт на сером квадрате без аватарки: человек или группа (Segoe UI Symbol).</summary>
        public string Placeholder { get { return IsGroup ? "\uE125" : "\uE13D"; } }

        public string Preview
        {
            get { return _typing ?? _preview; }
            private set { Set(ref _preview, value); }
        }

        /// <summary>«печатает…» вместо превью, пока собеседник пишет.</summary>
        public string Typing
        {
            get { return _typing; }
            set
            {
                if (Set(ref _typing, value))
                {
                    Changed("Preview");
                    Changed("SenderPrefix");
                    Changed("Ticks");
                }
            }
        }

        /// <summary>«Вы: », «Иван: » перед превью.</summary>
        public string SenderPrefix
        {
            get
            {
                if (_typing != null || string.IsNullOrEmpty(_preview)) return "";
                if (_lastFromMe) return "";
                if (IsGroup && !string.IsNullOrEmpty(_lastSender)) return _lastSender + ": ";
                return "";
            }
        }

        /// <summary>Галочки у своего последнего сообщения.</summary>
        public string Ticks
        {
            get
            {
                // Служебная строка («сообщения защищены шифрованием») — без галочек:
                // её никто не отправлял.
                if (!_lastFromMe || _typing != null || _lastKind == "system" || string.IsNullOrEmpty(_preview)) return "";
                return MessageItem.TicksFor(_lastStatus);
            }
        }

        public string Time
        {
            get { return _time; }
            private set { Set(ref _time, value); }
        }

        public int Unread
        {
            get { return _unread; }
            set
            {
                if (Set(ref _unread, value))
                {
                    Changed("UnreadVisibility");
                    Changed("UnreadText");
                    Changed("PreviewBrush");
                    Changed("PreviewOpacity");
                }
            }
        }

        public Visibility UnreadVisibility { get { return _unread != 0 ? Visibility.Visible : Visibility.Collapsed; } }

        public string UnreadText { get { return _unread > 0 ? _unread.ToString() : ""; } }

        /// <summary>
        /// Непрочитанный чат — превью цветом выделения, как в официальном
        /// клиенте; прочитанный — приглушённым цветом текста.
        /// </summary>
        public Brush PreviewBrush
        {
            get { return (Brush)Application.Current.Resources[_unread != 0 ? "PhoneAccentBrush" : "PhoneForegroundBrush"]; }
        }

        public double PreviewOpacity { get { return _unread != 0 ? 1.0 : 0.6; } }

        public bool Pinned
        {
            get { return _pinned; }
            private set
            {
                if (Set(ref _pinned, value)) Changed("PinnedVisibility");
            }
        }

        public Visibility PinnedVisibility { get { return _pinned ? Visibility.Visible : Visibility.Collapsed; } }

        public bool Archived
        {
            get { return _archived; }
            private set { Set(ref _archived, value); }
        }

        public long MutedUntil
        {
            get { return _mutedUntil; }
            private set
            {
                if (Set(ref _mutedUntil, value))
                {
                    Changed("IsMuted");
                    Changed("TitleOpacity");
                    Changed("MutedVisibility");
                }
            }
        }

        public bool IsMuted
        {
            get { return _mutedUntil != 0 && (_mutedUntil < 0 || _mutedUntil > Clock.NowMs); }
        }

        public Visibility MutedVisibility { get { return IsMuted ? Visibility.Visible : Visibility.Collapsed; } }

        /// <summary>Заглушённые чаты — приглушённым названием, как в Lovit.</summary>
        public double TitleOpacity { get { return IsMuted ? 0.6 : 1.0; } }

        public bool ReadOnly { get { return _readOnly; } }

        public ImageSource Avatar
        {
            get { return _avatar; }
            set
            {
                if (Set(ref _avatar, value)) Changed("InitialsVisibility");
            }
        }

        public Visibility InitialsVisibility { get { return _avatar == null ? Visibility.Visible : Visibility.Collapsed; } }

        /// <summary>Аватарку уже спрашивали — второй раз в сеть не ходим.</summary>
        public bool AvatarRequested { get; set; }
    }
}
