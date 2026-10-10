#include "pch.h"
#include "controls/messagebubble.h"

#include <memory>

#include "media/imageloader.h"
#include "media/stickerplayer.h"

#include "controls/pic.h"
#include "platform/emojifont.h"

#include "messagemodel.h"
#include "session.h"
#include "settings/settings.h"
#include "text/emoji.h"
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
using namespace Windows::UI::Xaml::Media::Animation;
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
        MessageBubble::SeekHandler seek;    // ui1
        MessageBubble::IdHandler cancel;    // ui2: «✕» на полосе передачи
        FontFamily ^emoji;                  // ui1: Noto Emoji из пакета (телефон)
        FontFamily ^symbol;                 // ui1: Segoe UI Symbol (значки)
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
            s.symbol = ref new FontFamily(L"Segoe UI Symbol");
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
            s.emoji = ref new FontFamily(L"ms-appx:///Assets/Fonts/NotoEmoji.ttf#Noto Emoji");
#endif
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
        // ui1: смайл, которого нет в шрифте телефона, - Noto Emoji из пакета.
        if (span.emojiFont && shared().emoji != nullptr)
            run->FontFamily = shared().emoji;
        // span.strike: зачёркивания среди Inline на 8.1 нет - текст как есть.
        p->Inlines->Append(run);
    }

    // Абзац с разметкой WhatsApp и ссылками (MessageText.Build в C#).
    Paragraph ^paragraph(const QString &text, Brush ^linkBrush)
    {
        Paragraph ^p = ref new Paragraph();
        QVector<wa::text::Span> spans = wa::text::spans(text);
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
        // ui1: смайлы новее шрифта телефона - отдельными отрезками (Noto Emoji).
        spans = wa::text::withEmojiFont(spans);
#endif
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
            if (span.emojiFont && shared().emoji != nullptr)
                run->FontFamily = shared().emoji;   // ui1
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
    // 64 значения громкости по байту. ui1: opacity - сплошные (сыгранное) или
    // бледные (Sup: 40 %).
    const int kWaveBars = 32;
    const double kWaveWidth = kWaveBars * 5.0;   // столбик 3 + зазор 2

    FrameworkElement ^waveform(const wa::MessageRow &m, Brush ^text, double opacity = 0.7)
    {
        StackPanel ^panel = ref new StackPanel();
        panel->Orientation = Orientation::Horizontal;
        panel->Height = 24;
        panel->Margin = Thickness(0, 0, 0, 2);
        panel->HorizontalAlignment = HorizontalAlignment::Left;
        const QByteArray &wave = m.waveform;
        const int bars = kWaveBars;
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
            bar->Opacity = opacity;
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

    // ui1: роли double и строки из привязки.
    double boxedDouble(Object ^value, double fallback)
    {
        if (IBox<double> ^box = dynamic_cast<IBox<double> ^>(value))
            return box->Value;
        if (IBox<float> ^box = dynamic_cast<IBox<float> ^>(value))
            return box->Value;
        if (IBox<int> ^box = dynamic_cast<IBox<int> ^>(value))
            return box->Value;
        return fallback;
    }

    QString boxedString(Object ^value)
    {
        String ^s = dynamic_cast<String ^>(value);
        return s != nullptr ? qx::str(s) : QString();
    }

    // ui1: значок Segoe UI Symbol.
    TextBlock ^symbol(ushort code, double size, Brush ^foreground)
    {
        TextBlock ^t = ref new TextBlock();
        t->Text = str(QString(QChar(code)));
        t->FontFamily = shared().symbol;
        t->FontSize = size;
        t->Foreground = foreground;
        t->HorizontalAlignment = HorizontalAlignment::Center;
        t->VerticalAlignment = VerticalAlignment::Center;
        return t;
    }

    // ⤓ скачать, ⟳ повторить (Segoe UI Symbol, Sup: down / refresh).
    const ushort kDownloadGlyph = 0xE118;
    const ushort kRetryGlyph = 0xE117;

    // Строка под именем документа: «⤓ 2,3 МБ», не скачалось - «⟳ повторить · 2,3 МБ».
    void documentLine(TextBlock ^t, bool downloaded, bool failed, const QString &size)
    {
        t->Inlines->Clear();
        if (!downloaded) {
            Run ^glyph = ref new Run();
            glyph->Text = str(QString(QChar(failed ? kRetryGlyph : kDownloadGlyph)));
            glyph->FontFamily = shared().symbol;
            t->Inlines->Append(glyph);
            Run ^gap = ref new Run();
            gap->Text = failed ? str(QStringLiteral(" повторить · ")) : str(QStringLiteral(" "));
            t->Inlines->Append(gap);
        }
        Run ^rest = ref new Run();
        rest->Text = str(size);
        t->Inlines->Append(rest);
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
// ui1
DependencyProperty ^MessageBubble::s_failedProperty = nullptr;
DependencyProperty ^MessageBubble::s_flashProperty = nullptr;
DependencyProperty ^MessageBubble::s_voicePosProperty = nullptr;
DependencyProperty ^MessageBubble::s_voiceTimeProperty = nullptr;
DependencyProperty ^MessageBubble::s_avatarProperty = nullptr;
DependencyProperty ^MessageBubble::s_progressProperty = nullptr;    // ui2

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

// ----- ui1: роли без перестройки пузыря -----

DependencyProperty ^MessageBubble::FailedProperty::get()
{
    if (!s_failedProperty) {
        s_failedProperty = DependencyProperty::Register(
            L"Failed", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnFailedChanged)));
    }
    return s_failedProperty;
}

DependencyProperty ^MessageBubble::FlashProperty::get()
{
    if (!s_flashProperty) {
        s_flashProperty = DependencyProperty::Register(
            L"Flash", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnFlashChanged)));
    }
    return s_flashProperty;
}

DependencyProperty ^MessageBubble::VoicePosProperty::get()
{
    if (!s_voicePosProperty) {
        s_voicePosProperty = DependencyProperty::Register(
            L"VoicePos", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnVoiceChanged)));
    }
    return s_voicePosProperty;
}

DependencyProperty ^MessageBubble::VoiceTimeProperty::get()
{
    if (!s_voiceTimeProperty) {
        s_voiceTimeProperty = DependencyProperty::Register(
            L"VoiceTime", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnVoiceChanged)));
    }
    return s_voiceTimeProperty;
}

DependencyProperty ^MessageBubble::AvatarProperty::get()
{
    if (!s_avatarProperty) {
        s_avatarProperty = DependencyProperty::Register(
            L"Avatar", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnAvatarChanged)));
    }
    return s_avatarProperty;
}

// ui2
DependencyProperty ^MessageBubble::ProgressProperty::get()
{
    if (!s_progressProperty) {
        s_progressProperty = DependencyProperty::Register(
            L"Progress", TypeName(Object::typeid), TypeName(MessageBubble::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnProgressChanged)));
    }
    return s_progressProperty;
}

Object ^MessageBubble::Progress::get() { return GetValue(ProgressProperty); }
void MessageBubble::Progress::set(Object ^value) { SetValue(ProgressProperty, value); }

void MessageBubble::OnProgressChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showProgress();
}

void MessageBubble::setCancelHandler(const IdHandler &cancel)
{
    g_shared->cancel = cancel;
}

Object ^MessageBubble::Failed::get() { return GetValue(FailedProperty); }
void MessageBubble::Failed::set(Object ^value) { SetValue(FailedProperty, value); }
Object ^MessageBubble::Flash::get() { return GetValue(FlashProperty); }
void MessageBubble::Flash::set(Object ^value) { SetValue(FlashProperty, value); }
Object ^MessageBubble::VoicePos::get() { return GetValue(VoicePosProperty); }
void MessageBubble::VoicePos::set(Object ^value) { SetValue(VoicePosProperty, value); }
Object ^MessageBubble::VoiceTime::get() { return GetValue(VoiceTimeProperty); }
void MessageBubble::VoiceTime::set(Object ^value) { SetValue(VoiceTimeProperty, value); }
Object ^MessageBubble::Avatar::get() { return GetValue(AvatarProperty); }
void MessageBubble::Avatar::set(Object ^value) { SetValue(AvatarProperty, value); }

void MessageBubble::OnFailedChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showFailed();
}

void MessageBubble::OnFlashChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showFlash();
}

void MessageBubble::OnVoiceChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showVoice();
}

void MessageBubble::OnAvatarChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MessageBubble ^self = dynamic_cast<MessageBubble ^>(d))
        self->showAvatar();
}

void MessageBubble::setSeekHandler(const SeekHandler &seek)
{
    g_shared->seek = seek;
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
    , width_(300)
{
    // Свойства - до первой привязки на этом элементе (регистрация ленивая,
    // как у app:Pic).
    DependencyProperty ^registered = ItemProperty;
    registered = VersionProperty;
    registered = BusyProperty;
    registered = PlayingProperty;
    // ui1
    registered = FailedProperty;
    registered = FlashProperty;
    registered = VoicePosProperty;
    registered = VoiceTimeProperty;
    registered = AvatarProperty;
    registered = ProgressProperty;      // ui2
    (void)registered;

    HorizontalContentAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
    HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
    // ui3 (Sup: Noto Emoji - запасной шрифт всего интерфейса): имя автора,
    // цитата, подписи и прочий текст пузыря наследуют Segoe WP со смайлами
    // Noto от него самого, а не от ListViewItem. Только телефон 8.1.
    EmojiFont::apply(this);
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
    g_shared->seek = SeekHandler();     // ui1
    g_shared->cancel = IdHandler();     // ui2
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
            controlGlyph_ = nullptr;
            controlPlate_ = nullptr;
            documentDetails_ = nullptr;
            flashRect_ = nullptr;
            waveFront_ = nullptr;
            waveClip_ = nullptr;
            voiceLength_ = nullptr;
            avatarImage_ = nullptr;
            stickerRetry_ = nullptr;
            transferStrip_ = nullptr;   // ui2
            transferBar_ = nullptr;
            transferText_ = nullptr;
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
    // ui1: пока качается - кольцо вместо кнопки «скачать».
    if (controlPlate_ != nullptr)
        controlPlate_->Visibility = busy ? Windows::UI::Xaml::Visibility::Collapsed
                                         : Windows::UI::Xaml::Visibility::Visible;
}

// ----- ui1: части, которые меняются без перестройки -----

void MessageBubble::showFailed()
{
    const bool failed = boxedBool(Failed);
    if (controlGlyph_ != nullptr)
        controlGlyph_->Text = str(QString(QChar(failed ? kRetryGlyph : kDownloadGlyph)));
    if (documentDetails_ != nullptr)
        documentLine(documentDetails_, false, failed, documentSize_);
    if (stickerRetry_ != nullptr)
        stickerRetry_->Visibility = failed ? Windows::UI::Xaml::Visibility::Visible
                                           : Windows::UI::Xaml::Visibility::Collapsed;
}

void MessageBubble::showFlash()
{
    // Sup messageview flash: 30 % цвета выделения 1,2 с, потом гаснет за 1 с.
    if (flashRect_ == nullptr || !boxedBool(Flash))
        return;
    DoubleAnimationUsingKeyFrames ^fade = ref new DoubleAnimationUsingKeyFrames();
    DiscreteDoubleKeyFrame ^on = ref new DiscreteDoubleKeyFrame();
    on->KeyTime = KeyTimeHelper::FromTimeSpan(TimeSpan());
    on->Value = 0.3;
    TimeSpan hold;
    hold.Duration = 1200 * 10000LL;
    DiscreteDoubleKeyFrame ^held = ref new DiscreteDoubleKeyFrame();
    held->KeyTime = KeyTimeHelper::FromTimeSpan(hold);
    held->Value = 0.3;
    TimeSpan end;
    end.Duration = 2200 * 10000LL;
    LinearDoubleKeyFrame ^off = ref new LinearDoubleKeyFrame();
    off->KeyTime = KeyTimeHelper::FromTimeSpan(end);
    off->Value = 0.0;
    fade->KeyFrames->Append(on);
    fade->KeyFrames->Append(held);
    fade->KeyFrames->Append(off);
    Storyboard ^board = ref new Storyboard();
    Storyboard::SetTarget(fade, flashRect_);
    Storyboard::SetTargetProperty(fade, L"Opacity");
    board->Children->Append(fade);
    board->Begin();
}

void MessageBubble::showVoice()
{
    if (voiceLength_ == nullptr)
        return;
    const double pos = boxedDouble(VoicePos, -1.0);
    const QString time = boxedString(VoiceTime);
    // Sup: пока голосовое в проигрывателе - «0:12 / 0:45», иначе длина.
    voiceLength_->Text = str(time.isEmpty() ? voiceDuration_ : time);
    if (waveFront_ == nullptr || waveClip_ == nullptr)
        return;
    if (pos < 0) {
        waveFront_->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
        return;
    }
    waveFront_->Visibility = Windows::UI::Xaml::Visibility::Visible;
    waveClip_->Rect = Rect(0, 0, float(kWaveWidth * qBound(0.0, pos, 1.0)), 30);
}

void MessageBubble::showAvatar()
{
    if (avatarImage_ != nullptr)
        Pic::SetPath(avatarImage_, str(boxedString(Avatar)));
}

// ----- ui2: полоса передачи вложения -----

void MessageBubble::showProgress()
{
    if (transferStrip_ == nullptr)
        return;
    const double pos = boxedDouble(Progress, -1.0);
    if (pos < 0) {
        transferStrip_->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
        return;
    }
    transferStrip_->Visibility = Windows::UI::Xaml::Visibility::Visible;
    const double clamped = qBound(0.0, pos, 1.0);
    if (transferBar_ != nullptr)
        transferBar_->Value = clamped * 100.0;
    if (transferText_ != nullptr)
        transferText_->Text = str(QString::number(qRound(clamped * 100.0)) + QStringLiteral(" %"));
}

FrameworkElement ^MessageBubble::transferStrip(const wa::MessageRow &m, Brush ^text)
{
    // Sup messageview: полоса под вложением, пока оно качается или
    // выгружается; здесь ещё «42 %» и «✕» - остановить (ядро: загрузка -
    // ошибкой 499, выгрузка - «отправка отменена»).
    Shared &s = shared();
    Grid ^strip = ref new Grid();
    strip->Margin = Thickness(0, 4, 0, 2);
    ColumnDefinition ^barColumn = ref new ColumnDefinition();
    barColumn->Width = GridLength(1, GridUnitType::Star);
    ColumnDefinition ^textColumn = ref new ColumnDefinition();
    textColumn->Width = GridLength::Auto;
    ColumnDefinition ^cancelColumn = ref new ColumnDefinition();
    cancelColumn->Width = GridLength::Auto;
    strip->ColumnDefinitions->Append(barColumn);
    strip->ColumnDefinitions->Append(textColumn);
    strip->ColumnDefinitions->Append(cancelColumn);

    ProgressBar ^bar = ref new ProgressBar();
    bar->Minimum = 0;
    bar->Maximum = 100;
    bar->Foreground = text;
    bar->Background = s.shade;
    bar->MinWidth = 80;
    bar->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    strip->Children->Append(bar);

    TextBlock ^percent = smallText(QString(), text);
    percent->Opacity = 1;
    percent->Margin = Thickness(8, 0, 4, 0);
    percent->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    Grid::SetColumn(percent, 1);
    strip->Children->Append(percent);

    Border ^cancel = ref new Border();
    cancel->Width = 36;
    cancel->Height = 36;
    cancel->Background = s.transparent;
    cancel->Child = symbol(0x2715, 16, text);
    Grid::SetColumn(cancel, 2);
    const QString id = m.id;
    cancel->Tapped += ref new TappedEventHandler([id](Object ^, TappedRoutedEventArgs ^e) {
        e->Handled = true;
        if (g_shared->cancel)
            g_shared->cancel(id);
    });
    strip->Children->Append(cancel);

    strip->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
    transferStrip_ = strip;
    transferBar_ = bar;
    transferText_ = percent;
    return strip;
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
    // ui1
    controlGlyph_ = nullptr;
    controlPlate_ = nullptr;
    documentDetails_ = nullptr;
    flashRect_ = nullptr;
    waveFront_ = nullptr;
    waveClip_ = nullptr;
    voiceLength_ = nullptr;
    avatarImage_ = nullptr;
    stickerRetry_ = nullptr;
    transferStrip_ = nullptr;   // ui2
    transferBar_ = nullptr;
    transferText_ = nullptr;
    voiceDuration_.clear();
    documentSize_.clear();
    wantedIds_.clear();
    mediaWanted_ = false;
    shownId_ = m.id;
    shownVersion_ = m.version;
    Shared &s = shared();
    // ui1: чужой пузырь группы - за колонкой аватарки, на её отступ уже (и
    // всё, что в нём шириной в пузырь: фото, видео, альбом).
    wa::MessageModel *owner = model_.data();
    width_ = wa::MessageModel::bubbleWidth(s.maxWidth, owner != nullptr && owner->isGroup() && !m.fromMe);

    // ui1: не первая строка альбома - пусто (высота 0), сетку рисует первая.
    if (m.albumFollower) {
        Content = nullptr;
        return;
    }

    StackPanel ^root = ref new StackPanel();
    if (m.showDay)
        root->Children->Append(dayHeader(m));

    // ui1: вспышка - полоса под пузырём (не под днём), гаснет сама.
    Grid ^row = ref new Grid();
    Rectangle ^flash = ref new Rectangle();
    flash->Fill = accent();
    flash->Opacity = 0;
    flash->IsHitTestVisible = false;
    row->Children->Append(flash);
    flashRect_ = flash;
    root->Children->Append(row);

    if (m.isSystem()) {
        row->Children->Append(centered(wa::text::system(m.extraObject(), m.sender)));
        Content = root;
        showFlash();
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
    holder->MaxWidth = width_;
    holder->HorizontalAlignment = m.fromMe ? Windows::UI::Xaml::HorizontalAlignment::Right
                                           : Windows::UI::Xaml::HorizontalAlignment::Left;
    holder->Margin = m.fromMe ? Thickness(wa::MessageModel::kFarMargin, 4, wa::MessageModel::kSideMargin, 4)
                              : Thickness(wa::MessageModel::kSideMargin, 4, wa::MessageModel::kFarMargin, 4);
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
    // ui2: ход передачи вложения - полоса под ним (видна, пока идёт).
    if (m.hasMedia || m.albumLead())
        body->Children->Append(transferStrip(m, text));
    // ui1: не отправилось (отказ сервера, выгрузка) - так и сказать;
    // «повторить отправку» - в меню сообщения (ChatSession::resend).
    if (m.sendFailed()) {
        TextBlock ^refused = smallText(wa::text::sendFailedText(m.sendError), text);
        refused->Opacity = 1;
        refused->FontWeight = FontWeights::SemiBold;
        refused->Margin = Thickness(0, 2, 0, 0);
        body->Children->Append(refused);
    }
    body->Children->Append(footer(m, text, isSticker));
    if (!m.reactions.isEmpty())
        body->Children->Append(reactionsRow(m));

    row->Children->Append(withAvatar(m, holder));
    Content = root;

    // ui1: роли без перестройки - сразу как есть.
    showFlash();
    showFailed();
    showVoice();
    showAvatar();
    showProgress();     // ui2

    if (mediaWanted_) {
        mediaWanted_ = false;
        if (g_shared->mediaShown)
            g_shared->mediaShown(id);
    }
    // ui1: фото альбома без файла - каждое (качать ли - решает страница).
    const QStringList wanted = wantedIds_;
    wantedIds_.clear();
    for (int i = 0; i < wanted.size(); ++i) {
        if (g_shared->mediaShown)
            g_shared->mediaShown(wanted.at(i));
    }
}

FrameworkElement ^MessageBubble::withAvatar(const wa::MessageRow &m, FrameworkElement ^holder)
{
    // ui1 (Sup messageview: kAvatar 40, у последнего пузыря подряд): чужие
    // пузыри группы - с отступом под аватарку автора.
    wa::MessageModel *model = model_.data();
    if (model == nullptr || !model->isGroup() || m.fromMe)
        return holder;
    // Отступ - kAvatarIndent шире обычного; build уже сузил пузырь на него.
    holder->Margin = Thickness(wa::MessageModel::kAvatarGap, 4, wa::MessageModel::kFarMargin, 4);
    Grid ^grid = ref new Grid();
    ColumnDefinition ^left = ref new ColumnDefinition();
    left->Width = GridLength(wa::MessageModel::kAvatarColumn);
    ColumnDefinition ^right = ref new ColumnDefinition();
    right->Width = GridLength(1, GridUnitType::Star);
    grid->ColumnDefinitions->Append(left);
    grid->ColumnDefinitions->Append(right);
    if (m.showAvatar) {
        Grid ^face = ref new Grid();
        face->Width = 40;
        face->Height = 40;
        face->Margin = Thickness(12, 0, 0, 4);
        face->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
        face->Background = resource(L"AvatarPlaceholderBrush", ColorHelper::FromArgb(255, 0x80, 0x80, 0x80));
        const QString name = m.senderName.isEmpty() ? wa::text::Names::get(m.sender) : m.senderName;
        TextBlock ^letters = ref new TextBlock();
        letters->Text = str(wa::text::initials(name));
        letters->FontSize = 16;
        letters->Foreground = shared().white;
        letters->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        letters->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        face->Children->Append(letters);
        Image ^picture = ref new Image();
        picture->Stretch = Stretch::UniformToFill;
        Pic::SetSide(picture, 80);
        face->Children->Append(picture);
        avatarImage_ = picture;
        grid->Children->Append(face);
    }
    Grid::SetColumn(holder, 1);
    grid->Children->Append(holder);
    return grid;
}

FrameworkElement ^MessageBubble::quote(const wa::MessageRow &m, Brush ^text)
{
    StackPanel ^inner = ref new StackPanel();
    // ui1: «Вы» - только своя цитата (quoted.fromMe); не названный в группе -
    // без строки автора (Sup: quotedAuthor пуст).
    const QString who = m.quoteAuthor();
    if (!who.isEmpty()) {
        TextBlock ^author = ref new TextBlock();
        author->Text = str(who);
        author->FontSize = 13;
        author->FontWeight = FontWeights::SemiBold;
        author->Foreground = text;
        author->TextTrimming = TextTrimming::CharacterEllipsis;
        inner->Children->Append(author);
    }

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
    if (m.albumLead()) {
        // ui1: альбом - сетка, подпись - первая непустая среди его строк.
        body->Children->Append(album(m));
        QString caption = m.text;
        wa::MessageModel *model = model_.data();
        for (int i = 1; i < m.albumIds.size() && caption.isEmpty() && model; ++i) {
            if (const wa::MessageRow *r = model->find(m.albumIds.at(i)))
                caption = r->text;
        }
        if (!caption.isEmpty())
            body->Children->Append(richText(caption, text));
    } else if (kind == QLatin1String("text")) {
        body->Children->Append(richText(m.text, text));
    } else if (kind == QLatin1String("placeholder")) {
        // ui1: отправитель скрыл сообщение от связанных устройств.
        body->Children->Append(italic(wa::text::placeholderText(), text));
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
    const Size size = round ? Size(200, 200) : fit(m.width, m.height, width_ - 20, 320);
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
        // ui1 (Sup drawPicture): длина и, пока не скачано, размер - «0:42  1,2 МБ».
        QString lead = m.kind == QLatin1String("gif") ? QStringLiteral("GIF")
                     : m.seconds > 0 ? wa::text::duration(m.seconds) : QString();
        if (m.mediaPath.isEmpty() && m.size > 0)
            lead += (lead.isEmpty() ? QString() : QStringLiteral("  ")) + wa::text::size(m.size);
        if (!lead.isEmpty()) {
            TextBlock ^length = ref new TextBlock();
            length->Text = str(lead);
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
    } else if (m.kind == QLatin1String("image") && m.mediaPath.isEmpty()) {
        // ui1 (Sup drawControl): не скачано - кнопка ⤓ (не вышло - ⟳) и размер.
        grid->Children->Append(mediaControl(m));
        if (m.size > 0) {
            TextBlock ^size = ref new TextBlock();
            size->Text = str(wa::text::size(m.size));
            size->FontSize = 13;
            size->Foreground = s.white;
            Border ^badge = ref new Border();
            badge->Background = s.dim;
            badge->Padding = Thickness(6, 2, 6, 2);
            badge->Margin = Thickness(6);
            badge->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
            badge->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
            badge->Child = size;
            grid->Children->Append(badge);
        }
    }

    grid->Children->Append(busyRing(m, 40, s.white, false));
    onTapMedia(grid, m.id);
    return grid;
}

FrameworkElement ^MessageBubble::mediaControl(const wa::MessageRow &m)
{
    // Круглая тёмная кнопка со значком: ⤓ - скачать, ⟳ - повторить (Failed
    // меняет значок на месте); пока качается - вместо неё кольцо (showBusy).
    Shared &s = shared();
    TextBlock ^glyph = symbol(m.failed ? kRetryGlyph : kDownloadGlyph, 22, s.white);
    Border ^plate = ref new Border();
    plate->Width = 56;
    plate->Height = 56;
    plate->CornerRadius = Windows::UI::Xaml::CornerRadius(28);
    plate->Background = s.dim;
    plate->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
    plate->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    plate->Child = glyph;
    plate->Visibility = m.busy ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
    controlGlyph_ = glyph;
    controlPlate_ = plate;
    return plate;
}

FrameworkElement ^MessageBubble::album(const wa::MessageRow &m)
{
    // Sup messageview layout(): 2 - рядом, 3 - одна широкая над двумя,
    // 4 и больше - 2 × 2, на последней - «+N» (сколько ещё, включая её).
    wa::MessageModel *model = model_.data();
    QVector<const wa::MessageRow *> cells;
    for (int i = 0; i < m.albumIds.size() && model; ++i) {
        if (const wa::MessageRow *r = model->find(m.albumIds.at(i)))
            cells.append(r);
    }
    const int n = cells.size();
    const double bw = qMin(width_ - 20, 300.0);
    const double gap = 4;
    const double c = (bw - gap) / 2;
    Grid ^grid = ref new Grid();
    grid->Width = bw;
    grid->Margin = Thickness(0, 2, 0, 4);
    ColumnDefinition ^c0 = ref new ColumnDefinition();
    c0->Width = GridLength(c);
    ColumnDefinition ^c1 = ref new ColumnDefinition();
    c1->Width = GridLength(c);
    ColumnDefinition ^cg = ref new ColumnDefinition();
    cg->Width = GridLength(gap);
    grid->ColumnDefinitions->Append(c0);
    grid->ColumnDefinitions->Append(cg);
    grid->ColumnDefinitions->Append(c1);
    const int rows = n <= 2 ? 1 : 2;
    for (int r = 0; r < rows; ++r) {
        if (r > 0) {
            RowDefinition ^g = ref new RowDefinition();
            g->Height = GridLength(gap);
            grid->RowDefinitions->Append(g);
        }
        RowDefinition ^row = ref new RowDefinition();
        row->Height = GridLength(c);
        grid->RowDefinitions->Append(row);
    }
    const int shown = qMin(n, 4);
    for (int i = 0; i < shown; ++i) {
        const bool last = i == shown - 1 && n > 4;
        FrameworkElement ^cell = albumCell(*cells.at(i), (n == 3 && i == 0) ? bw : c, c, last ? n - shown + 1 : 0);
        int col = 0;
        int row = 0;
        if (n == 2) {
            col = i * 2;
        } else if (n == 3) {
            row = i == 0 ? 0 : 2;
            col = i == 2 ? 2 : 0;
            if (i == 0)
                Grid::SetColumnSpan(cell, 3);
        } else {
            row = i < 2 ? 0 : 2;
            col = (i % 2) * 2;
        }
        Grid::SetRow(cell, row);
        Grid::SetColumn(cell, col);
        grid->Children->Append(cell);
    }
    return grid;
}

FrameworkElement ^MessageBubble::albumCell(const wa::MessageRow &cell, double w, double h, int more)
{
    Shared &s = shared();
    Grid ^grid = ref new Grid();
    grid->Width = w;
    grid->Height = h;
    grid->Background = s.shade;
    Image ^image = ref new Image();
    image->Stretch = Stretch::UniformToFill;
    grid->Children->Append(image);
    // Превью, потом (у фото) - файл; поздний ответ - только этому пузырю той же версии.
    WeakReference weakSelf(this);
    WeakReference weakImage(image);
    const QString lead = shownId_;
    const int version = shownVersion_;
    std::shared_ptr<bool> full = std::make_shared<bool>(false);
    const int side = int(qMax(w, h) * 1.5);
    if (!cell.thumb.isEmpty()) {
        ImageLoader::fromBytes(cell.thumb, side, [weakSelf, weakImage, lead, version, full](ImageSource ^source) {
            MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
            Image ^img = weakImage.Resolve<Image>();
            if (self != nullptr && img != nullptr && source != nullptr && !*full && self->stillShows(lead, version))
                img->Source = source;
        });
    }
    const bool video = cell.kind == QLatin1String("video") || cell.kind == QLatin1String("gif");
    if (!video && !cell.mediaPath.isEmpty()) {
        ImageLoader::load(str(cell.mediaPath), side, [weakSelf, weakImage, lead, version, full](ImageSource ^source) {
            MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
            Image ^img = weakImage.Resolve<Image>();
            if (self == nullptr || img == nullptr || source == nullptr || !self->stillShows(lead, version))
                return;
            *full = true;
            img->Source = source;
        });
    } else if (!video && cell.mediaPath.isEmpty()) {
        wantedIds_.append(cell.id);     // качать ли - решает страница
    }
    if (video || (cell.mediaPath.isEmpty() && more == 0)) {
        // Видео - ▶; фото без файла - ⤓ (или ⟳); маленькие, клетка невелика.
        TextBlock ^glyph = video ? symbol(0xE102, 18, s.white)
                                 : symbol(cell.failed ? kRetryGlyph : kDownloadGlyph, 18, s.white);
        Border ^plate = ref new Border();
        plate->Width = 40;
        plate->Height = 40;
        plate->CornerRadius = Windows::UI::Xaml::CornerRadius(20);
        plate->Background = s.dim;
        plate->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        plate->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        plate->Child = glyph;
        grid->Children->Append(plate);
    }
    if (more > 0) {
        // Остальное альбома: тёмный слой и «+N» (Sup: kScrim, 36 px).
        Border ^rest = ref new Border();
        rest->Background = s.dim;
        TextBlock ^count = ref new TextBlock();
        count->Text = str(QLatin1Char('+') + QString::number(more));
        count->FontSize = 30;
        count->Foreground = s.white;
        count->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        count->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        rest->Child = count;
        grid->Children->Append(rest);
    }
    // Нажатие на клетку - её сообщение (Sup: m_pressTarget).
    onTapMedia(grid, cell.id);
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
        // Нажатие - скачать здесь же, с просьбой к телефону выложить заново
        // (ChatSession::openMedia): само качающееся о ней не просит, и стикер
        // с истёкшей ссылкой иначе не получить. Не скачался - ⟳ поверх.
        Grid ^grid = ref new Grid();
        grid->Background = shared().transparent;
        grid->Children->Append(image);
        TextBlock ^glyph = symbol(kRetryGlyph, 18, shared().white);
        Border ^plate = ref new Border();
        plate->Width = 40;
        plate->Height = 40;
        plate->CornerRadius = Windows::UI::Xaml::CornerRadius(20);
        plate->Background = shared().dim;
        plate->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
        plate->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
        plate->Child = glyph;
        plate->Visibility = m.failed ? Windows::UI::Xaml::Visibility::Visible
                                     : Windows::UI::Xaml::Visibility::Collapsed;
        grid->Children->Append(plate);
        grid->Children->Append(busyRing(m, 40, fore(), false));
        stickerRetry_ = plate;
        onTapMedia(grid, m.id);
        return grid;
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
    // ui1 (Sup messageview): полоски дважды - бледные (40 %) и сплошные,
    // обрезанные по сыгранной части; нажатие на полоски играющего - перемотка.
    Grid ^wave = ref new Grid();
    wave->Width = kWaveWidth;
    wave->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
    wave->Background = shared().transparent;
    FrameworkElement ^back = waveform(m, text, 0.4);
    FrameworkElement ^front = waveform(m, text, 1.0);
    RectangleGeometry ^clip = ref new RectangleGeometry();
    clip->Rect = Rect(0, 0, 0, 30);
    front->Clip = clip;
    front->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
    wave->Children->Append(back);
    wave->Children->Append(front);
    waveFront_ = front;
    waveClip_ = clip;
    const QString id = m.id;
    WeakReference weakSelf(this);
    wave->Tapped += ref new TappedEventHandler([id, weakSelf](Object ^sender, TappedRoutedEventArgs ^e) {
        MessageBubble ^self = weakSelf.Resolve<MessageBubble>();
        FrameworkElement ^area = dynamic_cast<FrameworkElement ^>(sender);
        if (self != nullptr && area != nullptr && boxedDouble(self->VoicePos, -1.0) >= 0 && g_shared->seek) {
            e->Handled = true;
            const double x = e->GetPosition(area).X;
            g_shared->seek(id, qBound(0.0, x / qMax(1.0, area->ActualWidth), 1.0));
        }
        // Иначе - как нажатие на всё голосовое (играть / пауза).
    });
    right->Children->Append(wave);
    TextBlock ^length = ref new TextBlock();
    const QString label = m.kind == QLatin1String("ptt") ? QString()
                        : m.fileName.isEmpty() ? QStringLiteral("Аудио  ")
                        : m.fileName + QStringLiteral("  ");
    voiceDuration_ = label + wa::text::duration(m.seconds);
    length->Text = str(voiceDuration_);
    length->FontSize = 13;
    length->Foreground = text;
    length->Opacity = 0.8;
    length->TextTrimming = TextTrimming::CharacterEllipsis;
    voiceLength_ = length;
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
    const QString sizeText = wa::text::size(m.size)
                           + (m.seconds > 0 ? QStringLiteral(" · ") + QString::number(m.seconds) + QStringLiteral(" стр.")
                                            : QString());
    // ui1 (Sup drawControl): пока не скачан - «⤓ 2,3 МБ», не скачался - «⟳ повторить · …».
    if (m.mediaPath.isEmpty()) {
        documentSize_ = sizeText;
        documentLine(details, false, m.failed, sizeText);
        documentDetails_ = details;
    } else {
        details->Text = str(sizeText);
    }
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
