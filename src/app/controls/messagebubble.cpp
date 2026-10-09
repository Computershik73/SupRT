#include "pch.h"
#include "controls/messagebubble.h"

#include <memory>

#include "media/imageloader.h"
#include "media/stickerplayer.h"

#include "messagemodel.h"
#include "session.h"
#include "settings/settings.h"
#include "text/formats.h"
#include "text/markup.h"
#include "text/names.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI;
using namespace Windows::UI::Text;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Documents;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

namespace
{
    // Общее состояние пузырей - только поток окна. В куче и навсегда:
    // статические деструкторы на WP8.1 не выполняются, а на столе
    // выполнились бы после разбора XAML.
    struct Shared {
        MessageBubble::IdHandler media;
        MessageBubble::MenuHandler menu;
        MessageBubble::IdHandler quote;
        MessageBubble::IdHandler mediaShown;
        double maxWidth;

        SolidColorBrush ^white;
        SolidColorBrush ^shade;         // подложки внутри пузыря: цитата, документ, фото
        SolidColorBrush ^readTicks;     // голубые галочки «прочитано» на цветном пузыре
        SolidColorBrush ^dim;           // кружок «играть» и длительность поверх видео
        SolidColorBrush ^otherReaction;
        SolidColorBrush ^transparent;
        SolidColorBrush ^mine;
        Color mineFrom;
        FontFamily ^mono;

        Shared() : maxWidth(300) {}
    };

    Shared *g_shared = new Shared();

    Shared &shared()
    {
        Shared &s = *g_shared;
        if (s.white == nullptr) {
            s.white = ref new SolidColorBrush(Colors::White);
            s.shade = ref new SolidColorBrush(ColorHelper::FromArgb(0x40, 0, 0, 0));
            s.readTicks = ref new SolidColorBrush(ColorHelper::FromArgb(255, 0x9A, 0xE6, 0xFF));
            s.dim = ref new SolidColorBrush(ColorHelper::FromArgb(0x99, 0, 0, 0));
            s.otherReaction = ref new SolidColorBrush(ColorHelper::FromArgb(0x20, 0x80, 0x80, 0x80));
            s.transparent = ref new SolidColorBrush(Colors::Transparent);
            s.mono = ref new FontFamily(L"Consolas");
        }
        return s;
    }

    String ^str(const QString &s)
    {
        return qx::str(s);
    }

    // Знак вне BMP (трубка, булавка карты) - строкой; в исходнике - кодом.
    QString cp(uint code)
    {
        return QString::fromUcs4(&code, 1);
    }

    // ------------------------------------------------------------- кисти

    Brush ^resource(String ^key, Color fallback)
    {
        try {
            ResourceDictionary ^res = Application::Current->Resources;
            if (res->HasKey(key)) {
                if (Brush ^brush = dynamic_cast<Brush ^>(res->Lookup(key)))
                    return brush;
            }
        } catch (Exception ^) {
        }
        return ref new SolidColorBrush(fallback);
    }

    Brush ^accent()
    {
        return resource(L"PhoneAccentBrush", ColorHelper::FromArgb(255, 0x1B, 0xA1, 0xE2));
    }

    Brush ^fore()
    {
        return resource(L"PhoneForegroundBrush", Colors::White);
    }

    // Свои пузыри: цвет выделения, притемнённый на пятую часть.
    Brush ^mine()
    {
        Shared &s = shared();
        SolidColorBrush ^a = dynamic_cast<SolidColorBrush ^>(accent());
        const Color c = a != nullptr ? a->Color : ColorHelper::FromArgb(255, 0x1B, 0xA1, 0xE2);
        if (s.mine == nullptr || c.A != s.mineFrom.A || c.R != s.mineFrom.R || c.G != s.mineFrom.G
            || c.B != s.mineFrom.B) {
            s.mineFrom = c;
            s.mine = ref new SolidColorBrush(ColorHelper::FromArgb(255, static_cast<unsigned char>(c.R * 0.78),
                                                                   static_cast<unsigned char>(c.G * 0.78),
                                                                   static_cast<unsigned char>(c.B * 0.78)));
        }
        return s.mine;
    }

    // Цвет имени отправителя (Ui/Palette.cs): из jid, поэтому один и тот же
    // от запуска к запуску. Хэш - h·31 + c по единицам UTF-16, как в C#.
    Brush ^senderBrush(const QString &jid)
    {
        static const unsigned colors[10] = {
            0xFF1BA1E2, 0xFF339933, 0xFFE51400, 0xFFF09609, 0xFFA200FF,
            0xFF00ABA9, 0xFFD80073, 0xFF8CBF26, 0xFF6A00FF, 0xFFA05000
        };
        int hash = 0;
        for (int i = 0; i < jid.size(); ++i)
            hash = int(unsigned(hash) * 31u + jid.at(i).unicode());
        const unsigned argb = colors[(hash & 0x7fffffff) % 10];
        return ref new SolidColorBrush(ColorHelper::FromArgb(255, static_cast<unsigned char>(argb >> 16),
                                                             static_cast<unsigned char>(argb >> 8),
                                                             static_cast<unsigned char>(argb)));
    }

    // --------------------------------------------------------- элементы

    // «Хвостик» пузыря: прямоугольный треугольник той же краски. У чужих
    // торчит вверх над левым краем, у своих - вниз под правым.
    Polygon ^tail(bool mineSide, Brush ^fill)
    {
        Polygon ^t = ref new Polygon();
        t->Fill = fill;
        t->Width = 18;
        t->Height = 12;
        t->HorizontalAlignment = mineSide ? HorizontalAlignment::Right : HorizontalAlignment::Left;
        t->Margin = mineSide ? Thickness(0, 0, 14, 0) : Thickness(14, 0, 0, 0);
        PointCollection ^points = ref new PointCollection();
        if (mineSide) {
            points->Append(Point(0, 0));
            points->Append(Point(18, 0));
            points->Append(Point(18, 12));
        } else {
            points->Append(Point(0, 0));
            points->Append(Point(0, 12));
            points->Append(Point(18, 12));
        }
        t->Points = points;
        return t;
    }

    TextBlock ^line(const QString &text, Brush ^foreground, double size)
    {
        TextBlock ^t = ref new TextBlock();
        t->Text = str(text);
        t->FontSize = size;
        t->Foreground = foreground;
        t->TextWrapping = TextWrapping::Wrap;
        return t;
    }

    TextBlock ^italic(const QString &text, Brush ^foreground)
    {
        TextBlock ^t = line(text, foreground, 16);
        t->FontStyle = FontStyle::Italic;
        t->Opacity = 0.75;
        return t;
    }

    TextBlock ^smallText(const QString &text, Brush ^foreground)
    {
        TextBlock ^t = ref new TextBlock();
        t->Text = str(text);
        t->FontSize = 12;
        t->Opacity = 0.75;
        t->Foreground = foreground;
        return t;
    }

    FrameworkElement ^dayHeader(const wa::MessageRow &m)
    {
        TextBlock ^t = ref new TextBlock();
        t->Text = str(wa::text::dayHeader(m.day()));
        t->FontSize = 14;
        t->Opacity = 0.6;
        t->HorizontalAlignment = HorizontalAlignment::Center;
        t->Margin = Thickness(0, 14, 0, 6);
        return t;
    }

    // Служебное («Иван добавил(а) Петра») - по центру, на тени.
    FrameworkElement ^centered(const QString &text)
    {
        TextBlock ^t = ref new TextBlock();
        t->Text = str(text);
        t->FontSize = 14;
        t->TextWrapping = TextWrapping::Wrap;
        t->TextAlignment = TextAlignment::Center;
        t->Opacity = 0.8;
        Border ^b = ref new Border();
        b->Background = shared().shade;
        b->Padding = Thickness(10, 4, 10, 4);
        b->Margin = Thickness(24, 4, 24, 4);
        b->HorizontalAlignment = HorizontalAlignment::Center;
        b->Child = t;
        return b;
    }

    void addRun(Paragraph ^p, const wa::text::Span &span)
    {
        Run ^run = ref new Run();
        run->Text = str(span.text);
        if (span.bold)
            run->FontWeight = FontWeights::SemiBold;
        if (span.italic)
            run->FontStyle = FontStyle::Italic;
        if (span.mono)
            run->FontFamily = shared().mono;
        // span.strike: зачёркивания среди Inline на 8.1 нет - текст как есть.
        p->Inlines->Append(run);
    }

    // Абзац с разметкой WhatsApp и ссылками (MessageText.Build в C#).
    Paragraph ^paragraph(const QString &text, Brush ^linkBrush)
    {
        Paragraph ^p = ref new Paragraph();
        const QVector<wa::text::Span> spans = wa::text::spans(text);
        for (int i = 0; i < spans.size(); ++i) {
            const wa::text::Span &span = spans.at(i);
            if (span.link.isEmpty()) {
                addRun(p, span);
                continue;
            }
            Uri ^uri = nullptr;
            try {
                uri = ref new Uri(str(span.link));
            } catch (Exception ^) {
                uri = nullptr;
            }
            if (uri == nullptr) {
                addRun(p, span);    // не адрес - простым текстом, как Uri.TryCreate в C#
                continue;
            }
            Hyperlink ^link = ref new Hyperlink();
            link->NavigateUri = uri;
            if (linkBrush != nullptr)
                link->Foreground = linkBrush;
            Run ^run = ref new Run();
            run->Text = str(span.text);
            link->Inlines->Append(run);
            p->Inlines->Append(link);
        }
        return p;
    }

    FrameworkElement ^richText(const QString &text, Brush ^foreground)
    {
        RichTextBlock ^block = ref new RichTextBlock();
        block->FontSize = 17;
        block->Foreground = foreground;
        block->TextWrapping = TextWrapping::Wrap;
        block->IsTextSelectionEnabled = false;
        block->Blocks->Append(paragraph(text, shared().white));
        return block;
    }

    QString callText(const wa::MessageRow &m)
    {
        const QJsonObject e = m.extraObject();
        const bool video = e.value(QStringLiteral("video")).toBool();
        const qint64 seconds = qint64(e.value(QStringLiteral("seconds")).toDouble());
        const QString what = video ? QStringLiteral("Видеозвонок") : QStringLiteral("Звонок");
        return cp(0x1F4DE) + QLatin1Char(' ') + what
             + (seconds > 0 ? QStringLiteral(", ") + wa::text::duration(seconds) : QString());
    }

    // Размер картинки в пузыре: пропорции исходника, в пределах пузыря.
    Size fit(int w, int h, double maxW, double maxH)
    {
        if (w <= 0 || h <= 0)
            return Size(float(maxW), float(maxW * 0.75));
        double k = qMin(maxW / w, maxH / h);
        if (k > 1)
            k = qMin(k, 2.0);   // мелкое не растягиваем чрезмерно
        return Size(float(qMax(80.0, w * k)), float(qMax(60.0, h * k)));
    }

    // Форма волны голосового: WhatsApp присылает её прямо в сообщении -
    // 64 значения громкости по байту.
    FrameworkElement ^waveform(const wa::MessageRow &m, Brush ^text)
    {
        StackPanel ^panel = ref new StackPanel();
        panel->Orientation = Orientation::Horizontal;
        panel->Height = 24;
        panel->Margin = Thickness(0, 0, 0, 2);
        const QByteArray &wave = m.waveform;
        const int bars = 32;
        for (int i = 0; i < bars; ++i) {
            double level = 0.25;
            if (!wave.isEmpty()) {
                const int from = i * wave.size() / bars;
                const int to = qMax(from + 1, (i + 1) * wave.size() / bars);
                int top = 0;
                for (int k = from; k < to && k < wave.size(); ++k)
                    top = qMax(top, int(static_cast<unsigned char>(wave.at(k))));
                level = qMax(0.12, qMin(1.0, top / 100.0));
            }
            Rectangle ^bar = ref new Rectangle();
            bar->Width = 3;
            bar->Height = qMax(3.0, 24 * level);
            bar->Fill = text;
            bar->Opacity = 0.7;
            bar->Margin = Thickness(0, 0, 2, 0);
            bar->VerticalAlignment = VerticalAlignment::Center;
            panel->Children->Append(bar);
        }
        return panel;
    }

    FrameworkElement ^poll(const wa::MessageRow &m, Brush ^text)
    {
        StackPanel ^panel = ref new StackPanel();
        panel->Children->Append(line(cp(0x1F4CA) + QLatin1Char(' ') + m.text, text, 17));
        const QJsonArray options = m.extraObject().value(QStringLiteral("options")).toArray();
        for (int i = 0; i < options.size(); ++i) {
            if (!options.at(i).isString())
                continue;
            TextBlock ^option = line(QString(QChar(0x25CB)) + QStringLiteral("  ") + options.at(i).toString(), text, 15);
            option->Margin = Thickness(4, 4, 0, 0);
            panel->Children->Append(option);
        }
        TextBlock ^hint = ref new TextBlock();
        hint->Text = L"Голосовать можно в приложении на телефоне";
        hint->FontSize = 12;
        hint->Opacity = 0.6;
        hint->Foreground = text;
        hint->Margin = Thickness(0, 4, 0, 0);
        panel->Children->Append(hint);
        return panel;
    }

    FrameworkElement ^footer(const wa::MessageRow &m, Brush ^text, bool sticker)
    {
        StackPanel ^row = ref new StackPanel();
        row->Orientation = Orientation::Horizontal;
        row->HorizontalAlignment = HorizontalAlignment::Right;
        row->Margin = Thickness(0, 2, 0, 0);
        Brush ^brush = sticker ? fore() : text;
        if (m.edited)
            row->Children->Append(smallText(QStringLiteral("изм.  "), brush));
        row->Children->Append(smallText(wa::text::messageTime(m.ts), brush));
        if (m.fromMe) {
            TextBlock ^ticks = smallText(QStringLiteral("  ") + wa::text::ticksFor(m.status), brush);
            if (m.isRead())
                ticks->Foreground = sticker ? accent() : shared().readTicks;
            ticks->Opacity = 1;
            row->Children->Append(ticks);
        }
        return row;
    }

    FrameworkElement ^reactionsRow(const wa::MessageRow &m)
    {
        Shared &s = shared();
        StackPanel ^row = ref new StackPanel();
        row->Orientation = Orientation::Horizontal;
        row->Margin = Thickness(0, 4, 0, 0);
        for (int i = 0; i < m.reactions.size(); ++i) {
            const wa::MessageReaction &r = m.reactions.at(i);
            TextBlock ^t = ref new TextBlock();
            t->Text = str(r.emoji + (r.count > 1 ? QLatin1Char(' ') + QString::number(r.count) : QString()));
            t->FontSize = 14;
            t->Foreground = s.white;
            Border ^b = ref new Border();
            b->Background = r.mine ? s.shade : s.otherReaction;
            if (r.mine)
                b->BorderBrush = s.white;
            b->BorderThickness = Thickness(r.mine ? 1 : 0);
            b->Padding = Thickness(6, 1, 6, 1);
            b->Margin = Thickness(0, 0, 4, 0);
            b->Child = t;
            row->Children->Append(b);
        }
        return row;
    }

    // Меню сообщения - странице; привязка - пузырь в стопке holder (обработчик
    // берёт его из sender, а не держит сам: пузырь и так держит стопка).
    void showMenu(const QString &id, Object ^holder)
    {
        Panel ^panel = dynamic_cast<Panel ^>(holder);
        if (panel == nullptr || !g_shared->menu)
            return;
        for (unsigned i = 0; i < panel->Children->Size; ++i) {
            if (Border ^bubble = dynamic_cast<Border ^>(panel->Children->GetAt(i))) {
                g_shared->menu(id, bubble);
                return;
            }
        }
    }

    // Нажатие на вложение - странице (по id: номер строки мог устареть).
    void onTapMedia(UIElement ^element, const QString &id)
    {
        element->Tapped += ref new TappedEventHandler([id](Object ^, TappedRoutedEventArgs ^e) {
            e->Handled = true;
            if (g_shared->media)
                g_shared->media(id);
        });
    }

    bool boxedBool(Object ^value)
    {
        IBox<bool> ^box = dynamic_cast<IBox<bool> ^>(value);
        return box != nullptr && box->Value;
    }

    // ▶ и ❚❚ значка голосового.
    String ^playText(bool playing)
    {
        return playing ? str(QString(2, QChar(0x275A))) : str(QString(QChar(0x25B6)));
    }
}

// ----------------------------------------------------------- свойства

DependencyProperty ^MessageBubble::s_itemProperty = nullptr;
DependencyProperty ^MessageBubble::s_versionProperty = nullptr;
DependencyProperty ^MessageBubble::s_busyProperty = nullptr;
DependencyProperty ^MessageBubble::s_playingProperty = nullptr;

DependencyProperty ^MessageBubble::ItemProperty::get()
{
    if (!s_itemProperty) {
        s_itemProperty = DependencyProperty::Register(
            L"Item", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnItemChanged)));
    }
    return s_itemProperty;
}

DependencyProperty ^MessageBubble::VersionProperty::get()
{
    if (!s_versionProperty) {
        s_versionProperty = DependencyProperty::Register(
            L"Version", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnVersionChanged)));
    }
    return s_versionProperty;
}

DependencyProperty ^MessageBubble::BusyProperty::get()
{
    if (!s_busyProperty) {
        s_busyProperty = DependencyProperty::Register(
            L"Busy", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnBusyChanged)));
    }
    return s_busyProperty;
}

DependencyProperty ^MessageBubble::PlayingProperty::get()
{
    if (!s_playingProperty) {
        s_playingProperty = DependencyProperty::Register(
            L"Playing", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnPlayingChanged)));
    }
    return s_playingProperty;
}

Object ^MessageBubble::Item::get() { return GetValue(ItemProperty); }
void MessageBubble::Item::set(Object ^value) { SetValue(ItemProperty, value); }
Object ^MessageBubble::Version::get() { return GetValue(VersionProperty); }
void MessageBubble::Version::set(Object ^value) { SetValue(VersionProperty, value); }
Object ^MessageBubble::Busy::get() { return GetValue(BusyProperty); }
void MessageBubble::Busy::set(Object ^value) { SetValue(BusyProperty, value); }
Object ^MessageBubble::Playing::get() { return GetValue(PlayingProperty); }
void MessageBubble::Playing::set(Object ^value) { SetValue(PlayingProperty, value); }

MessageBubble::MessageBubble()
    : shownVersion_(0)
    , mediaWanted_(false)
    , restartOnLoad_(false)
{
    // Свойства - до первой привязки на этом элементе (регистрация ленивая,
    // как у app:Pic).
    DependencyProperty ^registered = ItemProperty;
    registered = VersionProperty;
    registered = BusyProperty;
    registered = PlayingProperty;
    (void)registered;

    HorizontalContentAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
    HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
    // Движение стикера - только пока пузырь в дереве. Обработчики не держат
    // сам пузырь (кольцо пузырь -> событие -> обработчик -> пузырь).
    WeakReference weak(this);
    Loaded += ref new RoutedEventHandler([weak](Object ^, RoutedEventArgs ^) {
        if (MessageBubble ^self = weak.Resolve<MessageBubble>())
            self->onLoaded();
    });
    Unloaded += ref new RoutedEventHandler([weak](Object ^, RoutedEventArgs ^) {
        if (MessageBubble ^self = weak.Resolve<MessageBubble>())
            self->onUnloaded();
    });
}

void MessageBubble::setHandlers(const IdHandler &media, const MenuHandler &menu, const IdHandler &quote,
                                const IdHandler &mediaShown)
{
    g_shared->media = media;
    g_shared->menu = menu;
    g_shared->quote = quote;
    g_shared->mediaShown = mediaShown;
}

void MessageBubble::clearHandlers()
{
    g_shared->media = IdHandler();
    g_shared->menu = MenuHandler();
    g_shared->quote = IdHandler();
    g_shared->mediaShown = IdHandler();
}

void MessageBubble::setMaxBubbleWidth(double width)
{
    g_shared->maxWidth = width;
}

double MessageBubble::maxBubbleWidth()
{
    return g_shared->maxWidth;
}

void MessageBubble::OnItemChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^e)
{
    MessageBubble ^self = dynamic_cast<MessageBubble ^>(d);
    if (self == nullptr)
        return;
    self->model_ = self->modelOf(e->NewValue);
    self->refresh();
}

void MessageBubble::OnVersionChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->refresh();
}

void MessageBubble::OnBusyChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showBusy();
}

void MessageBubble::OnPlayingChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showPlaying();
}

wa::MessageModel *MessageBubble::modelOf(Object ^item) const
{
    // Роль model строки - сама модель (client/messagemodel.h).
    ICustomPropertyProvider ^provider = dynamic_cast<ICustomPropertyProvider ^>(item);
    if (provider == nullptr)
        return nullptr;
    ICustomProperty ^property = provider->GetCustomProperty(L"model");
    if (property == nullptr)
        return nullptr;
    return qx::unwrap<wa::MessageModel>(property->GetValue(item));
}

void MessageBubble::refresh()
{
    wa::MessageModel *model = model_.data();
    const int row = qx::rowOf(Item);
    if (model == nullptr || row < 0 || row >= model->count()) {
        if (!shownId_.isEmpty()) {
            stopSticker();
            shownId_.clear();
            shownVersion_ = 0;
            playGlyph_ = nullptr;
            busyRing_ = nullptr;
            Content = nullptr;
        }
        return;
    }
    const wa::MessageRow &m = model->at(row);
    if (m.id == shownId_ && m.version == shownVersion_)
        return;
    build(m);
}

bool MessageBubble::stillShows(const QString &id, int version) const
{
    return shownId_ == id && shownVersion_ == version;
}

void MessageBubble::stopSticker()
{
    restartOnLoad_ = false;
    if (!clip_)
        return;
    StickerPlayer::stop(clip_);
    clip_.reset();
}

void MessageBubble::onUnloaded()
{
    // Остался последний кадр; вернётся в дерево - откроем заново.
    if (!clip_)
        return;
    StickerPlayer::stop(clip_);
    clip_.reset();
    restartOnLoad_ = true;
}

void MessageBubble::onLoaded()
{
    if (!restartOnLoad_)
        return;
    restartOnLoad_ = false;
    shownVersion_ = 0;      // та же строка - собрать заново
    refresh();
}

void MessageBubble::showBusy()
{
    if (busyRing_ == nullptr)
        return;
    const bool busy = boxedBool(Busy);
    busyRing_->IsActive = busy;
    busyRing_->Visibility = busy ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void MessageBubble::showPlaying()
{
    if (playGlyph_ != nullptr)
        playGlyph_->Text = playText(boxedBool(Playing));
}

// ------------------------------------------------------------- сборка

void MessageBubble::build(const wa::MessageRow &m)
{
    stopSticker();
    playGlyph_ = nullptr;
    busyRing_ = nullptr;
    mediaWanted_ = false;
    shownId_ = m.id;
    shownVersion_ = m.version;
    Shared &s = shared();

    StackPanel ^root = ref new StackPanel();
    if (m.showDay)
        root->Children->Append(dayHeader(m));

    if (m.isSystem()) {
        root->Children->Append(centered(wa::text::system(m.extraObject(), m.sender)));
        Content = root;
        return;
    }

    const bool isSticker = m.kind == QLatin1String("sticker");
    Brush ^text = isSticker ? fore() : s.white;
    Brush ^fill = m.fromMe ? mine() : accent();

    StackPanel ^body = ref new StackPanel();
    Border ^bubble = ref new Border();
    bubble->Child = body;
    if (!isSticker)
        bubble->Background = fill;
    bubble->Padding = isSticker ? Thickness(0) : Thickness(10, 6, 10, 6);
    bubble->HorizontalAlignment = m.fromMe ? Windows::UI::Xaml::HorizontalAlignment::Right
                                           : Windows::UI::Xaml::HorizontalAlignment::Left;

    // Пузырь с хвостиком: одна стопка, её и прижимаем к краю.
    StackPanel ^holder = ref new StackPanel();
    holder->MaxWidth = s.maxWidth;
    holder->HorizontalAlignment = m.fromMe ? Windows::UI::Xaml::HorizontalAlignment::Right
                                           : Windows::UI::Xaml::HorizontalAlignment::Left;
    holder->Margin = m.fromMe ? Thickness(48, 4, 12, 4) : Thickness(12, 4, 48, 4);
    holder->Background = s.transparent;
    if (!isSticker && !m.fromMe)
        holder->Children->Append(tail(false, fill));
    holder->Children->Append(bubble);
    if (!isSticker && m.fromMe)
        holder->Children->Append(tail(true, fill));

    // Меню - у самого пузыря (не у стопки с хвостиком), как в C#.
    const QString id = m.id;
    holder->Holding += ref new HoldingEventHandler([id](Object ^sender, HoldingRoutedEventArgs ^e) {
        if (e->HoldingState == Windows::UI::Input::HoldingState::Started)
            showMenu(id, sender);
    });
    holder->RightTapped += ref new RightTappedEventHandler([id](Object ^sender, RightTappedRoutedEventArgs ^) {
        showMenu(id, sender);
    });

    if (m.showSender && !m.fromMe && !m.sender.isEmpty()) {
        // Имя в группе - мелко и белым, как в официальном клиенте: цветные
        // имена на цветном пузыре не читаются.
        TextBlock ^name = ref new TextBlock();
        name->Text = str(m.senderName.isEmpty() ? wa::text::Names::get(m.sender) : m.senderName);
        name->FontSize = 14;
        name->FontWeight = FontWeights::SemiBold;
        name->Foreground = isSticker ? senderBrush(m.sender) : s.white;
        name->Opacity = isSticker ? 1.0 : 0.8;
        name->Margin = Thickness(0, 0, 0, 2);
        name->TextTrimming = TextTrimming::CharacterEllipsis;
        body->Children->Append(name);
    }

    if (m.forwarded) {
        TextBlock ^forwarded = ref new TextBlock();
        forwarded->Text = L"Пересланное сообщение";
        forwarded->FontSize = 13;
        forwarded->FontStyle = Windows::UI::Text::FontStyle::Italic;
        forwarded->Opacity = 0.7;
        forwarded->Foreground = text;
        body->Children->Append(forwarded);
    }

    if (!m.quotedId.isEmpty())
        body->Children->Append(quote(m, text));

    addContent(m, body, text);
    body->Children->Append(footer(m, text, isSticker));
    if (!m.reactions.isEmpty())
        body->Children->Append(reactionsRow(m));

    root->Children->Append(holder);
    Content = root;

    if (mediaWanted_) {
        mediaWanted_ = false;
        if (g_shared->mediaShown)
            g_shared->mediaShown(id);
    }
}

FrameworkElement ^MessageBubble::quote(const wa::MessageRow &m, Brush ^text)
{
    StackPanel ^inner = ref new StackPanel();
    TextBlock ^author = ref new TextBlock();
    author->Text = str(m.quotedSenderName.isEmpty() ? QStringLiteral("Вы") : m.quotedSenderName);
    author->FontSize = 13;
    author->FontWeight = FontWeights::SemiBold;
    author->Foreground = text;
    author->TextTrimming = TextTrimming::CharacterEllipsis;
    inner->Children->Append(author);

    TextBlock ^preview = ref new TextBlock();
    preview->Text = str(wa::text::quotePreview(m.quotedKind, m.quotedText));
    preview->FontSize = 13;
    preview->Foreground = text;
    preview->Opacity = 0.8;
    preview->MaxLines = 2;
    preview->TextWrapping = TextWrapping::Wrap;
    preview->TextTrimming = TextTrimming::WordEllipsis;
    inner->Children->Append(preview);

    Border ^border = ref new Border();
    border->BorderBrush = text;
    border->BorderThickness = Thickness(3, 0, 0, 0);
    border->Background = shared().shade;
    border->Padding = Thickness(8, 3, 6, 3);
    border->Margin = Thickness(0, 2, 0, 4);
    border->Child = inner;
    // Нажали на цитату - к исходному сообщению.
    const QString id = m.id;
    border->Tapped += ref new TappedEventHandler([id](Object ^, TappedRoutedEventArgs ^e) {
        e->Handled = true;
        if (g_shared->quote)
            g_shared->quote(id);
    });
    return border;
}

// ---------------------------------------------------------- содержимое

void MessageBubble::addContent(const wa::MessageRow &m, Panel ^body, Brush ^text)
{
    const QString &kind = m.kind;
    if (kind == QLatin1String("text")) {
        body->Children->Append(richText(m.text, text));
    } else if (kind == QLatin1String("image")) {
        body->Children->Append(picture(m, false));
        if (!m.text.isEmpty())
            body->Children->Append(richText(m.text, text));
    } else if (kind == QLatin1String("video") || kind == QLatin1String("gif") || kind == QLatin1String("ptv")) {
        body->Children->Append(picture(m, true));
        if (!m.text.isEmpty())
            body->Children->Append(richText(m.text, text));
    } else if (kind == QLatin1String("sticker")) {
        body->Children->Append(sticker(m));
    } else if (kind == QLatin1String("ptt") || kind == QLatin1String("audio")) {
        body->Children->Append(voice(m, text));
    } else if (kind == QLatin1String("document")) {
        body->Children->Append(document(m, text));
        if (!m.text.isEmpty() && m.text != m.fileName)
            body->Children->Append(richText(m.text, text));
    } else if (kind == QLatin1String("location") || kind == QLatin1String("live_location")) {
        body->Children->Append(location(m, text));
    } else if (kind == QLatin1String("contact")) {
        body->Children->Append(line(cp(0x1F464) + QLatin1Char(' ')
                                    + (m.text.isEmpty() ? QStringLiteral("Контакт") : m.text), text, 16));
    } else if (kind == QLatin1String("poll")) {
        body->Children->Append(poll(m, text));
    } else if (kind == QLatin1String("event")) {
        body->Children->Append(line(cp(0x1F4C5) + QLatin1Char(' ') + m.text, text, 16));
    } else if (kind == QLatin1String("group_invite")) {
        body->Children->Append(line(QStringLiteral("Приглашение в группу «") + m.text + QStringLiteral("»"), text, 16));
    } else if (kind == QLatin1String("call_log")) {
        body->Children->Append(line(callText(m), text, 16));
    } else if (kind == QLatin1String("deleted")) {
        body->Children->Append(italic(m.fromMe ? QStringLiteral("Вы удалили это сообщение")
                                               : QStringLiteral("Сообщение удалено"), text));
    } else {
        body->Children->Append(italic(QStringLiteral("Этот вид сообщений пока не поддерживается"), text));
    }
}

ProgressRing ^MessageBubble::busyRing(const wa::MessageRow &m, double side, Brush ^foreground, bool left)
{
    ProgressRing ^ring = ref new ProgressRing();
    ring->IsActive = m.busy;
    ring->Visibility = m.busy ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
    ring->Width = side;
    ring->Height = side;
    ring->Foreground = foreground;
    if (left)
        ring->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
    busyRing_ = ring;
    return ring;
}

FrameworkElement ^MessageBubble::picture(const wa::MessageRow &m, bool video)
{
    Shared &s = shared();
    const bool round = m.kind == QLatin1String("ptv");
    const Size size = round ? Size(200, 200) : fit(m.width, m.height, s.maxWidth - 20, 320);
    Grid ^grid = ref new Grid();
    grid->Width = size.Width;
    grid->Height = size.Height;
    grid->Margin = Thickness(0, 2, 0, 4);

    if (round) {
        // Видеосообщение - кружком.
        ImageBrush ^brush = ref new ImageBrush();
        brush->Stretch = Stretch::UniformToFill;
        Ellipse ^circle = ref new Ellipse();
        circle->Fill = brush;
        grid->Children->Append(circle);
        WeakReference weak(brush);
        loadPreview(m, [weak](ImageSource ^source) {
            if (ImageBrush ^b = weak.Resolve<ImageBrush>())
                b->ImageSource = source;
        });
    } else {
        grid->Background = s.shade;
        Image ^image = ref new Image();
        image->Stretch = Stretch::UniformToFill;
        grid->Children->Append(image);
        WeakReference weak(image);
        loadPreview(m, [weak](ImageSource ^source) {
            if (Image ^img = weak.Resolve<Image>())
                img->Source = source;
        });
    }

    if (video) {
        TextBlock ^play = ref new TextBlock();
        play->Text = playText(false);
        play->FontSize = 24;
        play->Foreground = s.white;
        play->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        play->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        play->Margin = Thickness(4, 0, 0, 0);
        Border ^circle = ref new Border();
        circle->Width = 56;
        circle->Height = 56;
        circle->Background = s.dim;
        circle->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        circle->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        circle->CornerRadius = Windows::UI::Xaml::CornerRadius(28);
        circle->Child = play;
        grid->Children->Append(circle);
        if (m.seconds > 0 || m.kind == QLatin1String("gif")) {
            TextBlock ^length = ref new TextBlock();
            length->Text = str(m.kind == QLatin1String("gif") ? QStringLiteral("GIF") : wa::text::duration(m.seconds));
            length->FontSize = 13;
            length->Foreground = s.white;
            Border ^badge = ref new Border();
            badge->Background = s.dim;
            badge->Padding = Thickness(6, 2, 6, 2);
            badge->Margin = Thickness(6);
            badge->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
            badge->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
            badge->Child = length;
            grid->Children->Append(badge);
        }
    }

    grid->Children->Append(busyRing(m, 40, s.white, false));
    onTapMedia(grid, m.id);
    return grid;
}

void MessageBubble::loadPreview(const wa::MessageRow &m, const std::function<void (ImageSource ^)> &show)
{
    // Превью, затем - если уже скачано - сама фотография в размер пузыря.
    // Превью в сообщении крошечное (JPEG на пару килобайт), и на нём одном
    // фотография выглядит мылом. Готовая фотография (из кэша - сразу) не
    // уступает место превью, пришедшему позже.
    WeakReference weakSelf(this);
    const QString id = m.id;
    const int version = m.version;
    std::shared_ptr<bool> full = std::make_shared<bool>(false);
    // Предел разбора - тот же, что у самой фотографии: превью кладёт в
    // сообщение отправитель, и без предела оно могло бы объявить любой размер.
    const int side = int(shared().maxWidth * 1.5);
    if (!m.thumb.isEmpty()) {
        ImageLoader::fromBytes(m.thumb, side, [weakSelf, id, version, full, show](ImageSource ^source) {
            MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
            if (self != nullptr && source != nullptr && !*full && self->stillShows(id, version))
                show(source);
        });
    }
    if (m.kind != QLatin1String("image"))
        return;
    if (m.mediaPath.isEmpty()) {
        // Качать ли - решает страница (настройка, связь); скачанное придёт
        // новой версией строки, и пузырь перестроится уже с фотографией.
        // Сказать - когда пузырь собран (build), не посреди сборки.
        mediaWanted_ = true;
        return;
    }
    ImageLoader::load(str(m.mediaPath), side, [weakSelf, id, version, full, show](ImageSource ^source) {
        MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
        if (self == nullptr || source == nullptr || !self->stillShows(id, version))
            return;
        *full = true;
        show(source);
    });
}

FrameworkElement ^MessageBubble::sticker(const wa::MessageRow &m)
{
    Image ^image = ref new Image();
    image->Width = StickerPlayer::kSide;
    image->Height = StickerPlayer::kSide;
    image->Stretch = Stretch::Uniform;
    WeakReference weakSelf(this);
    WeakReference weakImage(image);
    const QString id = m.id;
    const int version = m.version;
    // Сам стикер (из файла) не уступает место превью, пришедшему позже.
    std::shared_ptr<bool> full = std::make_shared<bool>(false);
    if (!m.thumb.isEmpty()) {
        ImageLoader::fromBytes(m.thumb, StickerPlayer::kSide, [weakSelf, weakImage, id, version, full](ImageSource ^source) {
            MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
            Image ^img = weakImage.Resolve<Image>();
            if (self != nullptr && img != nullptr && source != nullptr && !*full && self->stillShows(id, version))
                img->Source = source;
        });
    }
    if (m.mediaPath.isEmpty()) {
        // Качать ли - решает страница (связь); скачанное придёт новой версией
        // строки. Сказать - когда пузырь собран (build).
        mediaWanted_ = true;
        return image;
    }
    // Движение - только если включено в настройках: на слабом телефоне
    // десяток кружащихся стикеров заметно греет его.
    wa::WaSession *session = App::session();
    const bool animate = session == nullptr || session->settings() == nullptr
                         || session->settings()->animateStickers();
    StickerPlayer::open(m.mediaPath, m.lottie, m.id, animate,
                        [weakSelf, weakImage, id, version, full](ImageSource ^picture, const StickerHandle &clip) {
        MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
        Image ^img = weakImage.Resolve<Image>();
        if (self == nullptr || img == nullptr || !self->stillShows(id, version)) {
            if (clip)
                StickerPlayer::stop(clip);
            return;
        }
        if (picture == nullptr)
            return;     // остаётся превью
        *full = true;
        img->Source = picture;
        if (clip) {
            self->stopSticker();
            self->clip_ = clip;
            StickerPlayer::play(clip);
        }
    });
    return image;
}

FrameworkElement ^MessageBubble::voice(const wa::MessageRow &m, Brush ^text)
{
    Grid ^grid = ref new Grid();
    grid->MinWidth = 200;
    grid->Margin = Thickness(0, 2, 0, 2);
    ColumnDefinition ^first = ref new ColumnDefinition();
    first->Width = GridLength::Auto;
    ColumnDefinition ^second = ref new ColumnDefinition();
    second->Width = GridLength(1, GridUnitType::Star);
    grid->ColumnDefinitions->Append(first);
    grid->ColumnDefinitions->Append(second);

    TextBlock ^glyph = ref new TextBlock();
    glyph->Text = playText(m.playing);
    glyph->FontSize = 22;
    glyph->Foreground = text;
    glyph->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    glyph->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
    playGlyph_ = glyph;
    Border ^button = ref new Border();
    button->Width = 44;
    button->Height = 44;
    button->CornerRadius = Windows::UI::Xaml::CornerRadius(22);
    button->BorderBrush = text;
    button->BorderThickness = Thickness(2);
    button->Child = glyph;
    button->Margin = Thickness(0, 0, 10, 0);
    grid->Children->Append(button);

    StackPanel ^right = ref new StackPanel();
    right->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    Grid::SetColumn(right, 1);
    right->Children->Append(waveform(m, text));
    TextBlock ^length = ref new TextBlock();
    const QString label = m.kind == QLatin1String("ptt") ? QString()
                        : m.fileName.isEmpty() ? QStringLiteral("Аудио  ")
                        : m.fileName + QStringLiteral("  ");
    length->Text = str(label + wa::text::duration(m.seconds));
    length->FontSize = 13;
    length->Foreground = text;
    length->Opacity = 0.8;
    length->TextTrimming = TextTrimming::CharacterEllipsis;
    right->Children->Append(length);
    grid->Children->Append(right);

    grid->Children->Append(busyRing(m, 44, text, true));
    // Нажатие - странице: играть или пауза решает её проигрыватель
    // (wa_voice_wav + MediaElement); значок - по роли playing.
    onTapMedia(grid, m.id);
    return grid;
}

FrameworkElement ^MessageBubble::document(const wa::MessageRow &m, Brush ^text)
{
    Grid ^grid = ref new Grid();
    grid->MinWidth = 200;
    grid->Margin = Thickness(0, 2, 0, 2);
    ColumnDefinition ^first = ref new ColumnDefinition();
    first->Width = GridLength::Auto;
    ColumnDefinition ^second = ref new ColumnDefinition();
    second->Width = GridLength(1, GridUnitType::Star);
    grid->ColumnDefinitions->Append(first);
    grid->ColumnDefinitions->Append(second);

    // Расширение файла, как Path.GetExtension: после последней точки, если
    // она не в имени папки.
    const QString &name = m.fileName;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const int slash = qMax(name.lastIndexOf(QLatin1Char('\\')), name.lastIndexOf(QLatin1Char('/')));
    const QString ext = dot > slash ? name.mid(dot + 1).toUpper() : QString();
    TextBlock ^mark = ref new TextBlock();
    mark->Text = str(!ext.isEmpty() && ext.size() <= 4 ? ext : cp(0x1F4C4));
    mark->FontSize = 13;
    mark->FontWeight = FontWeights::SemiBold;
    mark->Foreground = text;
    mark->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
    mark->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    Border ^box = ref new Border();
    box->Width = 44;
    box->Height = 52;
    box->Background = shared().shade;
    box->Margin = Thickness(0, 0, 10, 0);
    box->Child = mark;
    grid->Children->Append(box);

    StackPanel ^right = ref new StackPanel();
    right->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    Grid::SetColumn(right, 1);
    TextBlock ^title = ref new TextBlock();
    title->Text = str(name.isEmpty() ? QStringLiteral("Документ") : name);
    title->FontSize = 16;
    title->Foreground = text;
    title->TextWrapping = TextWrapping::Wrap;
    title->MaxLines = 2;
    right->Children->Append(title);
    TextBlock ^details = ref new TextBlock();
    details->Text = str(wa::text::size(m.size)
                        + (m.seconds > 0 ? QStringLiteral(" · ") + QString::number(m.seconds) + QStringLiteral(" стр.")
                                         : QString()));
    details->FontSize = 13;
    details->Foreground = text;
    details->Opacity = 0.8;
    right->Children->Append(details);
    grid->Children->Append(right);

    grid->Children->Append(busyRing(m, 44, text, true));
    onTapMedia(grid, m.id);
    return grid;
}

FrameworkElement ^MessageBubble::location(const wa::MessageRow &m, Brush ^text)
{
    StackPanel ^panel = ref new StackPanel();
    if (!m.thumb.isEmpty()) {
        Image ^image = ref new Image();
        image->Width = 220;
        image->Height = 140;
        image->Stretch = Stretch::UniformToFill;
        WeakReference weak(image);
        loadPreview(m, [weak](ImageSource ^source) {
            if (Image ^img = weak.Resolve<Image>())
                img->Source = source;
        });
        panel->Children->Append(image);
    }
    const QJsonObject e = m.extraObject();
    const QString name = e.value(QStringLiteral("name")).toString();
    const QString address = e.value(QStringLiteral("address")).toString();
    const QString title = !name.isEmpty() ? name
                        : m.kind == QLatin1String("live_location") ? QStringLiteral("Трансляция геопозиции")
                        : QStringLiteral("Место");
    panel->Children->Append(line(cp(0x1F4CD) + QLatin1Char(' ') + title, text, 16));
    if (!address.isEmpty())
        panel->Children->Append(line(address, text, 13));
    onTapMedia(panel, m.id);
    return panel;
}
