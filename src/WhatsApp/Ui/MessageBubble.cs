using System;
using System.ComponentModel;
using System.Threading.Tasks;
using Windows.Data.Json;
using Windows.Foundation;
using Windows.Storage;
using Windows.Storage.Streams;
using Windows.UI;
using Windows.UI.Text;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Documents;
using Windows.UI.Xaml.Media;
using Windows.UI.Xaml.Shapes;
using WhatsApp.Core;
using WhatsApp.Core.Media;
using WhatsApp.Models;

namespace WhatsApp.Ui
{
    /// <summary>
    /// Пузырь сообщения. Строится в коде целиком по MessageItem: видов у
    /// сообщений WhatsApp два десятка, и выражать каждый своей разметкой с
    /// переключением видимости вышло бы и длиннее, и медленнее — на телефоне
    /// каждый лишний невидимый элемент всё равно чего-то стоит.
    ///
    /// Оформление — как в официальном WhatsApp для Windows Phone: пузыри
    /// цветом выделения телефона (свои — чуть темнее), текст белый, углы
    /// прямые, а «хвостик» как в «Сообщениях» Windows Phone — у чужих сверху
    /// слева, у своих снизу справа.
    /// </summary>
    public sealed class MessageBubble : ContentControl
    {
        public static readonly DependencyProperty MessageProperty = DependencyProperty.Register(
            "Message", typeof(MessageItem), typeof(MessageBubble), new PropertyMetadata(null, OnMessageChanged));

        /// <summary>Нажали на вложение (фото, видео, голосовое, документ, место).</summary>
        public static event Action<MessageItem> MediaTapped;

        /// <summary>Долгое нажатие / правая кнопка — меню сообщения.</summary>
        public static event Action<MessageItem, FrameworkElement> MenuRequested;

        /// <summary>Нажали на цитату — перейти к исходному сообщению.</summary>
        public static event Action<MessageItem> QuoteTapped;

        /// <summary>Наибольшая ширина пузыря — страница задаёт по ширине окна.</summary>
        public static double MaxBubbleWidth = 300;

        private MessageItem _shown;
        private int _shownVersion;
        private IStickerAnimation _animation;
        private TextBlock _playGlyph;
        private ProgressRing _busyRing;

        public MessageBubble()
        {
            HorizontalContentAlignment = HorizontalAlignment.Stretch;
            HorizontalAlignment = HorizontalAlignment.Stretch;
            Unloaded += (s, e) => StopAnimation();
        }

        public MessageItem Message
        {
            get { return (MessageItem)GetValue(MessageProperty); }
            set { SetValue(MessageProperty, value); }
        }

        private static void OnMessageChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
        {
            ((MessageBubble)d).Attach(e.OldValue as MessageItem, e.NewValue as MessageItem);
        }

        private void Attach(MessageItem old, MessageItem now)
        {
            if (old != null) old.PropertyChanged -= OnItemChanged;
            if (now != null) now.PropertyChanged += OnItemChanged;
            Build();
        }

        private void OnItemChanged(object sender, PropertyChangedEventArgs e)
        {
            switch (e.PropertyName)
            {
                case "Version":
                case "ShowDay":
                case "ShowSender":
                    if (_shown != Message || _shownVersion != Message.Version || e.PropertyName != "Version") Build();
                    break;
                case "Playing":
                    if (_playGlyph != null) _playGlyph.Text = Message.Playing ? "❚❚" : "▶";
                    break;
                case "Busy":
                    if (_busyRing != null)
                    {
                        _busyRing.IsActive = Message.Busy;
                        _busyRing.Visibility = Message.Busy ? Visibility.Visible : Visibility.Collapsed;
                    }
                    break;
            }
        }

        private void StopAnimation()
        {
            if (_animation == null) return;
            StickerPlayer.Stop(_animation);
            _animation = null;
        }

        // --------------------------------------------------------------- кисти

        private static Brush Resource(string key, Color fallback)
        {
            object value;
            if (Application.Current.Resources.TryGetValue(key, out value) && value is Brush) return (Brush)value;
            return new SolidColorBrush(fallback);
        }

        private static Brush Accent { get { return Resource("PhoneAccentBrush", Color.FromArgb(255, 0x1B, 0xA1, 0xE2)); } }
        private static Brush Fore { get { return Resource("PhoneForegroundBrush", Colors.White); } }

        private static Brush _mine;
        private static Color _mineFrom;

        /// <summary>Свои пузыри: цвет выделения, притемнённый на пятую часть.</summary>
        private static Brush Mine
        {
            get
            {
                var accent = Accent as SolidColorBrush;
                Color c = accent != null ? accent.Color : Color.FromArgb(255, 0x1B, 0xA1, 0xE2);
                if (_mine == null || c != _mineFrom)
                {
                    _mineFrom = c;
                    _mine = new SolidColorBrush(Color.FromArgb(255, (byte)(c.R * 0.78), (byte)(c.G * 0.78), (byte)(c.B * 0.78)));
                }
                return _mine;
            }
        }

        /// <summary>
        /// «Хвостик» пузыря: прямоугольный треугольник той же краски. У чужих
        /// торчит вверх над левым краем, у своих — вниз под правым.
        /// </summary>
        private static Polygon Tail(bool mine, Brush fill)
        {
            var tail = new Polygon
            {
                Fill = fill,
                Width = 18,
                Height = 12,
                HorizontalAlignment = mine ? HorizontalAlignment.Right : HorizontalAlignment.Left,
                Margin = mine ? new Thickness(0, 0, 14, 0) : new Thickness(14, 0, 0, 0)
            };
            if (mine)
            {
                tail.Points.Add(new Point(0, 0));
                tail.Points.Add(new Point(18, 0));
                tail.Points.Add(new Point(18, 12));
            }
            else
            {
                tail.Points.Add(new Point(0, 0));
                tail.Points.Add(new Point(0, 12));
                tail.Points.Add(new Point(18, 12));
            }
            return tail;
        }

        private static readonly Brush White = new SolidColorBrush(Colors.White);
        private static readonly Brush Shade = new SolidColorBrush(Color.FromArgb(0x40, 0, 0, 0));
        private static readonly Brush ReadTicks = new SolidColorBrush(Color.FromArgb(255, 0x9A, 0xE6, 0xFF));

        // ------------------------------------------------------------- сборка

        private void Build()
        {
            StopAnimation();
            _playGlyph = null;
            _busyRing = null;
            MessageItem m = Message;
            _shown = m;
            if (m == null)
            {
                Content = null;
                return;
            }
            _shownVersion = m.Version;

            var root = new StackPanel();
            if (m.ShowDay) root.Children.Add(DayHeader(m));

            if (m.Kind == "system")
            {
                root.Children.Add(Centered(Formats.System(AsObject(m.Extra), m.Sender)));
                Content = root;
                return;
            }

            bool sticker = m.Kind == "sticker";
            Brush text = sticker ? Fore : White;
            Brush fill = m.FromMe ? Mine : Accent;

            var body = new StackPanel();
            var bubble = new Border
            {
                Child = body,
                Background = sticker ? null : fill,
                Padding = sticker ? new Thickness(0) : new Thickness(10, 6, 10, 6),
                HorizontalAlignment = m.FromMe ? HorizontalAlignment.Right : HorizontalAlignment.Left
            };
            // Пузырь с хвостиком: одна стопка, её и прижимаем к краю.
            var holder = new StackPanel
            {
                MaxWidth = MaxBubbleWidth,
                HorizontalAlignment = m.FromMe ? HorizontalAlignment.Right : HorizontalAlignment.Left,
                Margin = m.FromMe ? new Thickness(48, 4, 12, 4) : new Thickness(12, 4, 48, 4),
                Background = new SolidColorBrush(Colors.Transparent)
            };
            if (!sticker && !m.FromMe) holder.Children.Add(Tail(false, fill));
            holder.Children.Add(bubble);
            if (!sticker && m.FromMe) holder.Children.Add(Tail(true, fill));
            holder.Holding += (s, e) =>
            {
                if (e.HoldingState == Windows.UI.Input.HoldingState.Started) Menu(m, bubble);
            };
            holder.RightTapped += (s, e) => Menu(m, bubble);

            if (m.ShowSender && !m.FromMe && !string.IsNullOrEmpty(m.Sender))
            {
                // Имя в группе — мелко и белым, как в официальном клиенте:
                // цветные имена на цветном пузыре не читаются.
                body.Children.Add(new TextBlock
                {
                    Text = string.IsNullOrEmpty(m.SenderName) ? Names.Get(m.Sender) : m.SenderName,
                    FontSize = 14,
                    FontWeight = FontWeights.SemiBold,
                    Foreground = sticker ? Palette.Sender(m.Sender) : White,
                    Opacity = sticker ? 1.0 : 0.8,
                    Margin = new Thickness(0, 0, 0, 2),
                    TextTrimming = TextTrimming.CharacterEllipsis
                });
            }

            if (m.Forwarded)
            {
                body.Children.Add(new TextBlock
                {
                    Text = "Пересланное сообщение",
                    FontSize = 13,
                    FontStyle = FontStyle.Italic,
                    Opacity = 0.7,
                    Foreground = text
                });
            }

            if (!string.IsNullOrEmpty(m.QuotedId)) body.Children.Add(Quote(m, text));

            AddContent(m, body, text);
            body.Children.Add(Footer(m, text, sticker));
            if (m.Reactions != null && m.Reactions.Count > 0) body.Children.Add(ReactionsRow(m));

            root.Children.Add(holder);
            Content = root;
        }

        private static JsonObject AsObject(IJsonValue v)
        {
            return v != null && v.ValueType == JsonValueType.Object ? v.GetObject() : null;
        }

        private static void Menu(MessageItem m, FrameworkElement anchor)
        {
            if (MenuRequested != null) MenuRequested(m, anchor);
        }

        private static FrameworkElement DayHeader(MessageItem m)
        {
            return new TextBlock
            {
                Text = Formats.DayHeader(m.Day),
                FontSize = 14,
                Opacity = 0.6,
                HorizontalAlignment = HorizontalAlignment.Center,
                Margin = new Thickness(0, 14, 0, 6)
            };
        }

        private static FrameworkElement Centered(string text)
        {
            return new Border
            {
                Background = Shade,
                Padding = new Thickness(10, 4, 10, 4),
                Margin = new Thickness(24, 4, 24, 4),
                HorizontalAlignment = HorizontalAlignment.Center,
                Child = new TextBlock
                {
                    Text = text,
                    FontSize = 14,
                    TextWrapping = TextWrapping.Wrap,
                    TextAlignment = TextAlignment.Center,
                    Opacity = 0.8
                }
            };
        }

        private static FrameworkElement Quote(MessageItem m, Brush text)
        {
            var inner = new StackPanel();
            inner.Children.Add(new TextBlock
            {
                Text = string.IsNullOrEmpty(m.QuotedSenderName) ? "Вы" : m.QuotedSenderName,
                FontSize = 13,
                FontWeight = FontWeights.SemiBold,
                Foreground = text,
                TextTrimming = TextTrimming.CharacterEllipsis
            });
            inner.Children.Add(new TextBlock
            {
                Text = QuotePreview(m.QuotedKind, m.QuotedText),
                FontSize = 13,
                Foreground = text,
                Opacity = 0.8,
                MaxLines = 2,
                TextWrapping = TextWrapping.Wrap,
                TextTrimming = TextTrimming.WordEllipsis
            });
            var border = new Border
            {
                BorderBrush = text,
                BorderThickness = new Thickness(3, 0, 0, 0),
                Background = Shade,
                Padding = new Thickness(8, 3, 6, 3),
                Margin = new Thickness(0, 2, 0, 4),
                Child = inner
            };
            border.Tapped += (s, e) =>
            {
                e.Handled = true;
                if (QuoteTapped != null) QuoteTapped(m);
            };
            return border;
        }

        public static string QuotePreview(string kind, string text)
        {
            string label = KindLabel(kind);
            if (string.IsNullOrEmpty(text)) return label;
            return string.IsNullOrEmpty(label) ? MessageText.Plain(text) : label + ": " + MessageText.Plain(text);
        }

        public static string KindLabel(string kind)
        {
            switch (kind)
            {
                case "image": return "Фото";
                case "video": return "Видео";
                case "gif": return "GIF";
                case "ptv": return "Видеосообщение";
                case "ptt": return "Голосовое сообщение";
                case "audio": return "Аудио";
                case "document": return "Документ";
                case "sticker": return "Стикер";
                case "location":
                case "live_location": return "Место";
                case "contact": return "Контакт";
                case "poll": return "Опрос";
                case "event": return "Событие";
                default: return "";
            }
        }

        // ---------------------------------------------------------- содержимое

        private void AddContent(MessageItem m, Panel body, Brush text)
        {
            switch (m.Kind)
            {
                case "text":
                    body.Children.Add(Text(m.Text, text, m.FromMe));
                    break;
                case "image":
                    body.Children.Add(Picture(m, false));
                    if (!string.IsNullOrEmpty(m.Text)) body.Children.Add(Text(m.Text, text, m.FromMe));
                    break;
                case "video":
                case "gif":
                case "ptv":
                    body.Children.Add(Picture(m, true));
                    if (!string.IsNullOrEmpty(m.Text)) body.Children.Add(Text(m.Text, text, m.FromMe));
                    break;
                case "sticker":
                    body.Children.Add(Sticker(m));
                    break;
                case "ptt":
                case "audio":
                    body.Children.Add(Voice(m, text));
                    break;
                case "document":
                    body.Children.Add(Document(m, text));
                    if (!string.IsNullOrEmpty(m.Text) && m.Text != m.FileName) body.Children.Add(Text(m.Text, text, m.FromMe));
                    break;
                case "location":
                case "live_location":
                    body.Children.Add(Location(m, text));
                    break;
                case "contact":
                    body.Children.Add(Line("\U0001F464 " + (string.IsNullOrEmpty(m.Text) ? "Контакт" : m.Text), text, 16));
                    break;
                case "poll":
                    body.Children.Add(Poll(m, text));
                    break;
                case "event":
                    body.Children.Add(Line("\U0001F4C5 " + m.Text, text, 16));
                    break;
                case "group_invite":
                    body.Children.Add(Line("Приглашение в группу «" + m.Text + "»", text, 16));
                    break;
                case "call_log":
                    body.Children.Add(Line(CallText(m), text, 16));
                    break;
                case "deleted":
                    body.Children.Add(Italic(m.FromMe ? "Вы удалили это сообщение" : "Сообщение удалено", text));
                    break;
                default:
                    body.Children.Add(Italic("Этот вид сообщений пока не поддерживается", text));
                    break;
            }
        }

        private static FrameworkElement Text(string text, Brush foreground, bool mine)
        {
            var block = new RichTextBlock
            {
                FontSize = 17,
                Foreground = foreground,
                TextWrapping = TextWrapping.Wrap,
                IsTextSelectionEnabled = false
            };
            block.Blocks.Add(MessageText.Build(text, White));
            return block;
        }

        private static TextBlock Line(string text, Brush foreground, double size)
        {
            return new TextBlock
            {
                Text = text,
                FontSize = size,
                Foreground = foreground,
                TextWrapping = TextWrapping.Wrap
            };
        }

        private static TextBlock Italic(string text, Brush foreground)
        {
            TextBlock t = Line(text, foreground, 16);
            t.FontStyle = FontStyle.Italic;
            t.Opacity = 0.75;
            return t;
        }

        private static string CallText(MessageItem m)
        {
            JsonObject e = AsObject(m.Extra);
            bool video = e != null && e.Bool("video");
            long seconds = e != null ? e.Num("seconds") : 0;
            string what = video ? "Видеозвонок" : "Звонок";
            return "\U0001F4DE " + what + (seconds > 0 ? ", " + Formats.Duration(seconds) : "");
        }

        /// <summary>Размер картинки в пузыре: пропорции исходника, в пределах пузыря.</summary>
        private static Size Fit(int w, int h, double maxW, double maxH)
        {
            if (w <= 0 || h <= 0) return new Size(maxW, maxW * 0.75);
            double k = Math.Min(maxW / w, maxH / h);
            if (k > 1) k = Math.Min(k, 2);  // мелкое не растягиваем чрезмерно
            return new Size(Math.Max(80, w * k), Math.Max(60, h * k));
        }

        private FrameworkElement Picture(MessageItem m, bool video)
        {
            bool round = m.Kind == "ptv";
            Size size = round ? new Size(200, 200) : Fit(m.Width, m.Height, MaxBubbleWidth - 20, 320);
            var grid = new Grid { Width = size.Width, Height = size.Height, Margin = new Thickness(0, 2, 0, 4) };
            var image = new Image { Stretch = Stretch.UniformToFill };

            if (round)
            {
                var brush = new ImageBrush { Stretch = Stretch.UniformToFill };
                grid.Children.Add(new Ellipse { Fill = brush });
                LoadPreview(m, source => brush.ImageSource = source);
            }
            else
            {
                grid.Background = Shade;
                grid.Children.Add(image);
                LoadPreview(m, source => image.Source = source);
            }

            if (video)
            {
                _playGlyph = null;
                grid.Children.Add(new Border
                {
                    Width = 56,
                    Height = 56,
                    Background = new SolidColorBrush(Color.FromArgb(0x99, 0, 0, 0)),
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center,
                    CornerRadius = new CornerRadius(28),
                    Child = new TextBlock
                    {
                        Text = "▶",
                        FontSize = 24,
                        Foreground = White,
                        HorizontalAlignment = HorizontalAlignment.Center,
                        VerticalAlignment = VerticalAlignment.Center,
                        Margin = new Thickness(4, 0, 0, 0)
                    }
                });
                if (m.Seconds > 0 || m.Kind == "gif")
                {
                    grid.Children.Add(new Border
                    {
                        Background = new SolidColorBrush(Color.FromArgb(0x99, 0, 0, 0)),
                        Padding = new Thickness(6, 2, 6, 2),
                        Margin = new Thickness(6),
                        HorizontalAlignment = HorizontalAlignment.Left,
                        VerticalAlignment = VerticalAlignment.Bottom,
                        Child = new TextBlock
                        {
                            Text = m.Kind == "gif" ? "GIF" : Formats.Duration(m.Seconds),
                            FontSize = 13,
                            Foreground = White
                        }
                    });
                }
            }

            _busyRing = new ProgressRing
            {
                IsActive = m.Busy,
                Visibility = m.Busy ? Visibility.Visible : Visibility.Collapsed,
                Width = 40,
                Height = 40,
                Foreground = White
            };
            grid.Children.Add(_busyRing);

            grid.Tapped += (s, e) =>
            {
                e.Handled = true;
                if (MediaTapped != null) MediaTapped(m);
            };
            return grid;
        }

        /// <summary>
        /// Превью, затем — если уже скачано или разрешено качать само — сама
        /// фотография в размер пузыря. Превью в сообщении крошечное (JPEG на
        /// пару килобайт), и на нём одном фотография выглядит мылом.
        /// </summary>
        private void LoadPreview(MessageItem m, Action<ImageSource> show)
        {
            int version = m.Version;
            Func<bool> still = () => Message == m && m.Version == version;

            var ignored = ShowPreviewAsync(m, show, still);
        }

        private static async Task ShowPreviewAsync(MessageItem m, Action<ImageSource> show, Func<bool> still)
        {
            if (m.Thumb != null)
            {
                ImageSource thumb = await ImageLoader.FromBytesAsync(m.Thumb, 0);
                if (thumb != null && still()) show(thumb);
            }

            if (m.Kind != "image") return;
            string path = m.MediaPath;
            if (string.IsNullOrEmpty(path) && Settings.AutoDownloadPhotos && WaClient.Current.IsOpen)
            {
                try
                {
                    m.Busy = true;
                    path = await WaClient.Current.DownloadMediaAsync(m.Chat, m.Id);
                    m.MediaPath = path;
                }
                catch (Exception error)
                {
                    Log.Write("chat", "фото не скачалось: " + error.Message);
                }
                finally
                {
                    m.Busy = false;
                }
            }
            if (string.IsNullOrEmpty(path) || !still()) return;
            ImageSource full = await ImageLoader.FromFileAsync(path, (int)(MaxBubbleWidth * 1.5));
            if (full != null && still()) show(full);
        }

        private FrameworkElement Sticker(MessageItem m)
        {
            var image = new Image { Width = 160, Height = 160, Stretch = Stretch.Uniform };
            int version = m.Version;
            var ignored = ShowStickerAsync(m, image, () => Message == m && m.Version == version);
            return image;
        }

        private async Task ShowStickerAsync(MessageItem m, Image image, Func<bool> still)
        {
            if (m.Thumb != null)
            {
                ImageSource thumb = await ImageLoader.FromBytesAsync(m.Thumb, 160);
                if (thumb != null && still()) image.Source = thumb;
            }

            string path = m.MediaPath;
            if (string.IsNullOrEmpty(path))
            {
                if (!WaClient.Current.IsOpen) return;
                try
                {
                    path = await WaClient.Current.DownloadMediaAsync(m.Chat, m.Id);
                    m.MediaPath = path;
                }
                catch (Exception error)
                {
                    Log.Write("chat", "стикер не скачался: " + error.Message);
                    return;
                }
            }
            if (!still()) return;

            byte[] data;
            try
            {
                StorageFile file = await StorageFile.GetFileFromPathAsync(path);
                IBuffer buffer = await FileIO.ReadBufferAsync(file);
                data = System.Runtime.InteropServices.WindowsRuntime.WindowsRuntimeBufferExtensions.ToArray(buffer);
            }
            catch (Exception)
            {
                return;
            }
            if (!still()) return;

            // Движение — только если включено в настройках: на слабом
            // телефоне десяток кружащихся стикеров заметно греет его.
            if (Settings.AnimateStickers)
            {
                IStickerAnimation anim = m.Lottie
                    ? (IStickerAnimation)LottieAnimation.Open(data, m.Id, 160)
                    : AnimatedWebP.Open(data, 160);
                if (anim != null)
                {
                    if (!still())
                    {
                        anim.Dispose();
                        return;
                    }
                    StopAnimation();
                    _animation = anim;
                    image.Source = anim.Picture;
                    StickerPlayer.Play(anim);
                    return;
                }
            }

            if (m.Lottie) return;  // остаётся превью
            ImageSource still160 = await ImageLoader.FromBytesAsync(data, 160);
            if (still160 != null && still()) image.Source = still160;
        }

        private FrameworkElement Voice(MessageItem m, Brush text)
        {
            var grid = new Grid { MinWidth = 200, Margin = new Thickness(0, 2, 0, 2) };
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

            _playGlyph = new TextBlock
            {
                Text = m.Playing ? "❚❚" : "▶",
                FontSize = 22,
                Foreground = text,
                VerticalAlignment = VerticalAlignment.Center,
                HorizontalAlignment = HorizontalAlignment.Center
            };
            var button = new Border
            {
                Width = 44,
                Height = 44,
                CornerRadius = new CornerRadius(22),
                BorderBrush = text,
                BorderThickness = new Thickness(2),
                Child = _playGlyph,
                Margin = new Thickness(0, 0, 10, 0)
            };
            grid.Children.Add(button);

            var right = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            Grid.SetColumn(right, 1);
            right.Children.Add(Waveform(m, text));
            right.Children.Add(new TextBlock
            {
                Text = (m.Kind == "ptt" ? "" : (string.IsNullOrEmpty(m.FileName) ? "Аудио  " : m.FileName + "  "))
                       + Formats.Duration(m.Seconds),
                FontSize = 13,
                Foreground = text,
                Opacity = 0.8,
                TextTrimming = TextTrimming.CharacterEllipsis
            });
            grid.Children.Add(right);

            _busyRing = new ProgressRing
            {
                IsActive = m.Busy,
                Visibility = m.Busy ? Visibility.Visible : Visibility.Collapsed,
                Width = 44,
                Height = 44,
                Foreground = text,
                HorizontalAlignment = HorizontalAlignment.Left
            };
            grid.Children.Add(_busyRing);

            grid.Tapped += (s, e) =>
            {
                e.Handled = true;
                if (MediaTapped != null) MediaTapped(m);
            };
            return grid;
        }

        /// <summary>
        /// Форма волны голосового: WhatsApp присылает её прямо в сообщении —
        /// 64 значения громкости по байту.
        /// </summary>
        private static FrameworkElement Waveform(MessageItem m, Brush text)
        {
            var panel = new StackPanel { Orientation = Orientation.Horizontal, Height = 24, Margin = new Thickness(0, 0, 0, 2) };
            byte[] wave = m.Waveform;
            int bars = 32;
            for (int i = 0; i < bars; i++)
            {
                double level = 0.25;
                if (wave != null && wave.Length > 0)
                {
                    int from = i * wave.Length / bars, to = Math.Max(from + 1, (i + 1) * wave.Length / bars);
                    int max = 0;
                    for (int k = from; k < to && k < wave.Length; k++) max = Math.Max(max, wave[k]);
                    level = Math.Max(0.12, Math.Min(1.0, max / 100.0));
                }
                panel.Children.Add(new Rectangle
                {
                    Width = 3,
                    Height = Math.Max(3, 24 * level),
                    Fill = text,
                    Opacity = 0.7,
                    Margin = new Thickness(0, 0, 2, 0),
                    VerticalAlignment = VerticalAlignment.Center
                });
            }
            return panel;
        }

        private FrameworkElement Document(MessageItem m, Brush text)
        {
            var grid = new Grid { MinWidth = 200, Margin = new Thickness(0, 2, 0, 2) };
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

            string ext = System.IO.Path.GetExtension(m.FileName ?? "").TrimStart('.').ToUpperInvariant();
            grid.Children.Add(new Border
            {
                Width = 44,
                Height = 52,
                Background = Shade,
                Margin = new Thickness(0, 0, 10, 0),
                Child = new TextBlock
                {
                    Text = ext.Length > 0 && ext.Length <= 4 ? ext : "\U0001F4C4",
                    FontSize = 13,
                    FontWeight = FontWeights.SemiBold,
                    Foreground = text,
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center
                }
            });

            var right = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            Grid.SetColumn(right, 1);
            right.Children.Add(new TextBlock
            {
                Text = string.IsNullOrEmpty(m.FileName) ? "Документ" : m.FileName,
                FontSize = 16,
                Foreground = text,
                TextWrapping = TextWrapping.Wrap,
                MaxLines = 2
            });
            right.Children.Add(new TextBlock
            {
                Text = Formats.Size(m.Size) + (m.Seconds > 0 ? " · " + m.Seconds + " стр." : ""),
                FontSize = 13,
                Foreground = text,
                Opacity = 0.8
            });
            grid.Children.Add(right);

            _busyRing = new ProgressRing
            {
                IsActive = m.Busy,
                Visibility = m.Busy ? Visibility.Visible : Visibility.Collapsed,
                Width = 44,
                Height = 44,
                Foreground = text,
                HorizontalAlignment = HorizontalAlignment.Left
            };
            grid.Children.Add(_busyRing);

            grid.Tapped += (s, e) =>
            {
                e.Handled = true;
                if (MediaTapped != null) MediaTapped(m);
            };
            return grid;
        }

        private FrameworkElement Location(MessageItem m, Brush text)
        {
            var panel = new StackPanel();
            if (m.Thumb != null)
            {
                var image = new Image { Width = 220, Height = 140, Stretch = Stretch.UniformToFill };
                LoadPreview(m, source => image.Source = source);
                panel.Children.Add(image);
            }
            JsonObject e = AsObject(m.Extra);
            string name = e != null ? e.Str("name") : "";
            string address = e != null ? e.Str("address") : "";
            panel.Children.Add(Line("\U0001F4CD " + (name.Length > 0 ? name : (m.Kind == "live_location" ? "Трансляция геопозиции" : "Место")), text, 16));
            if (address.Length > 0) panel.Children.Add(Line(address, text, 13));
            panel.Tapped += (s, a) =>
            {
                a.Handled = true;
                if (MediaTapped != null) MediaTapped(m);
            };
            return panel;
        }

        private static FrameworkElement Poll(MessageItem m, Brush text)
        {
            var panel = new StackPanel();
            panel.Children.Add(Line("\U0001F4CA " + m.Text, text, 17));
            JsonObject e = AsObject(m.Extra);
            if (e != null)
            {
                foreach (IJsonValue o in e.Arr("options"))
                {
                    if (o.ValueType != JsonValueType.String) continue;
                    TextBlock option = Line("○  " + o.GetString(), text, 15);
                    option.Margin = new Thickness(4, 4, 0, 0);
                    panel.Children.Add(option);
                }
            }
            panel.Children.Add(new TextBlock
            {
                Text = "Голосовать можно в приложении на телефоне",
                FontSize = 12,
                Opacity = 0.6,
                Foreground = text,
                Margin = new Thickness(0, 4, 0, 0)
            });
            return panel;
        }

        // --------------------------------------------------------------- низ

        private static FrameworkElement Footer(MessageItem m, Brush text, bool sticker)
        {
            var row = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                HorizontalAlignment = HorizontalAlignment.Right,
                Margin = new Thickness(0, 2, 0, 0)
            };
            if (sticker)
            {
                row.Margin = new Thickness(0, 2, 0, 0);
            }
            Brush footerBrush = sticker ? Fore : text;
            if (m.Edited) row.Children.Add(Small("изм.  ", footerBrush));
            row.Children.Add(Small(Formats.MessageTime(m.Timestamp), footerBrush));
            if (m.FromMe)
            {
                TextBlock ticks = Small("  " + MessageItem.TicksFor(m.Status), footerBrush);
                if (m.IsRead) ticks.Foreground = sticker ? Accent : ReadTicks;
                ticks.Opacity = 1;
                row.Children.Add(ticks);
            }
            return row;
        }

        private static TextBlock Small(string text, Brush foreground)
        {
            return new TextBlock { Text = text, FontSize = 12, Opacity = 0.75, Foreground = foreground };
        }

        private static FrameworkElement ReactionsRow(MessageItem m)
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 4, 0, 0) };
            foreach (MessageItem.Reaction r in m.Reactions)
            {
                row.Children.Add(new Border
                {
                    Background = r.Mine ? Shade : new SolidColorBrush(Color.FromArgb(0x20, 0x80, 0x80, 0x80)),
                    BorderBrush = r.Mine ? White : null,
                    BorderThickness = new Thickness(r.Mine ? 1 : 0),
                    Padding = new Thickness(6, 1, 6, 1),
                    Margin = new Thickness(0, 0, 4, 0),
                    Child = new TextBlock
                    {
                        Text = r.Emoji + (r.Count > 1 ? " " + r.Count : ""),
                        FontSize = 14,
                        Foreground = White
                    }
                });
            }
            return row;
        }
    }
}
