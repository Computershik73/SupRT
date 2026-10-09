#pragma once

// Пузырь сообщения (Ui/MessageBubble.cs и Ui/MessageText.cs C#-приложения).
//
// Строится в коде целиком по строке переписки (wa::MessageRow): видов у
// сообщений WhatsApp два десятка, и выражать каждый своей разметкой с
// переключением видимости вышло бы и длиннее, и медленнее - на телефоне
// каждый лишний невидимый элемент всё равно чего-то стоит.
//
// Оформление - как в официальном WhatsApp для Windows Phone: пузыри цветом
// выделения телефона (свои - притемнённые на пятую часть), текст белый, углы
// прямые, а «хвостик» как в «Сообщениях» Windows Phone - у чужих сверху
// слева, у своих снизу справа.
//
// Как он узнаёт, что показывать. В шаблоне списка:
//
//   <app:MessageBubble Item="{Binding}" Version="{Binding version}"
//                      Busy="{Binding busy}" Playing="{Binding playing}" />
//
// Item - строка модели моста (QModelItem): номер строки даёт qx::rowOf, а
// саму модель - её роль model (wa::MessageModel), поэтому пузырь не держит
// общих указателей и не путает чаты. Строка целиком - model->at(row).
// Version меняется при любом изменении вида (номер из одного счётчика на
// приложение, см. client/messagemodel.h) - пузырь перестраивается; тот же
// номер, что уже показан, - нет (смена Item и следом Version в
// переиспользованном контейнере не строят пузырь дважды). Busy и Playing
// меняют только кольцо ожидания и значок «играть», без перестройки.
//
// Нажатия - статическими обработчиками страницы чата (setHandlers), как
// статические события C#: меню (удержание, правая кнопка), вложение, цитата,
// «фото или стикер показаны без файла» (страница решает, качать ли). Все -
// по id сообщения: номер строки к моменту ответа мог устареть. Ширина
// пузыря - тоже общая (setMaxBubbleWidth): страница задаёт её по ширине окна.
//
// Картинки - превью из самого сообщения (JPEG или WebP в его JSON) через
// ImageLoader::fromBytes, фотография - через ImageLoader::load по скачанному
// файлу. Поздний ответ ставится, только если пузырь показывает всё то же
// сообщение той же версии (контейнеры переиспользуются).
//
// Стикер (ShowStickerAsync в C#): превью, а когда файл скачан -
// app/media/stickerplayer: движущийся (если движение включено в настройках)
// - кадрами на своей поверхности под общим таймером, неподвижный WebP -
// картинкой; Lottie без движения остаётся превью. Сторона - 160 точек.
// Движение останавливается при перестройке пузыря (в том числе когда
// контейнер списка достался другому сообщению) и на Unloaded; если тот же
// пузырь снова в дереве (Loaded) - стикер открывается заново.
//
// Обработчики событий элементов не держат сам пузырь (ссылки в C++/CX
// считаются, и кольцо пузырь → элемент → обработчик → пузырь не умерло бы
// никогда): они знают только id, а пузырь - через WeakReference.

#include <functional>
#include <memory>

namespace wa {
class MessageModel;
struct MessageRow;
}

namespace WhatsApp
{
    struct StickerClip;

    [Windows::Foundation::Metadata::WebHostHidden]
    public ref class MessageBubble sealed : Windows::UI::Xaml::Controls::ContentControl
    {
    public:
        MessageBubble();

        static property Windows::UI::Xaml::DependencyProperty ^ItemProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^VersionProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^BusyProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^PlayingProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }

        // Строка модели (QModelItem).
        property Platform::Object ^Item
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        // Роль version: сменилась - перестроить.
        property Platform::Object ^Version
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        // Роль busy: вложение качается.
        property Platform::Object ^Busy
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        // Роль playing: голосовое играет.
        property Platform::Object ^Playing
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }

    internal:
        typedef std::function<void (const QString &id)> IdHandler;
        typedef std::function<void (const QString &id, Windows::UI::Xaml::FrameworkElement ^anchor)> MenuHandler;

        // Страница чата: обработчики нажатий (снимает clearHandlers).
        // media - вложение (фото, видео, голосовое, документ, место); menu -
        // удержание или правая кнопка; quote - цитата; mediaShown - фото или
        // стикер показаны превью, файла ещё нет.
        static void setHandlers(const IdHandler &media, const MenuHandler &menu, const IdHandler &quote,
                                const IdHandler &mediaShown);
        static void clearHandlers();
        // Наибольшая ширина пузыря: страница задаёт по ширине окна.
        static void setMaxBubbleWidth(double width);
        static double maxBubbleWidth();

    private:
        static void OnItemChanged(Windows::UI::Xaml::DependencyObject ^d,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnVersionChanged(Windows::UI::Xaml::DependencyObject ^d,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnBusyChanged(Windows::UI::Xaml::DependencyObject ^d,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnPlayingChanged(Windows::UI::Xaml::DependencyObject ^d,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);

        void refresh();
        void build(const wa::MessageRow &m);
        // Движение стикера - стоп (перестройка, Unloaded).
        void stopSticker();
        void onLoaded();
        void onUnloaded();
        void showBusy();
        void showPlaying();
        bool stillShows(const QString &id, int version) const;

        Windows::UI::Xaml::FrameworkElement ^quote(const wa::MessageRow &m, Windows::UI::Xaml::Media::Brush ^text);
        void addContent(const wa::MessageRow &m, Windows::UI::Xaml::Controls::Panel ^body,
                        Windows::UI::Xaml::Media::Brush ^text);
        Windows::UI::Xaml::FrameworkElement ^picture(const wa::MessageRow &m, bool video);
        Windows::UI::Xaml::FrameworkElement ^sticker(const wa::MessageRow &m);
        Windows::UI::Xaml::FrameworkElement ^voice(const wa::MessageRow &m, Windows::UI::Xaml::Media::Brush ^text);
        Windows::UI::Xaml::FrameworkElement ^document(const wa::MessageRow &m, Windows::UI::Xaml::Media::Brush ^text);
        Windows::UI::Xaml::FrameworkElement ^location(const wa::MessageRow &m, Windows::UI::Xaml::Media::Brush ^text);
        Windows::UI::Xaml::Controls::ProgressRing ^busyRing(const wa::MessageRow &m, double side,
                                                            Windows::UI::Xaml::Media::Brush ^foreground,
                                                            bool left);
        // Превью, затем (у фото) - сама фотография в размер пузыря.
        void loadPreview(const wa::MessageRow &m, const std::function<void (Windows::UI::Xaml::Media::ImageSource ^)> &show);

        wa::MessageModel *modelOf(Platform::Object ^item) const;

        static Windows::UI::Xaml::DependencyProperty ^s_itemProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_versionProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_busyProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_playingProperty;

        QPointer<wa::MessageModel> model_;  // чья строка (по Item)
        QString shownId_;                   // что показано сейчас
        int shownVersion_;
        bool mediaWanted_;                  // фото или стикер без файла: сказать странице после сборки
        bool restartOnLoad_;                // движение остановлено Unloaded - на Loaded открыть заново
        std::shared_ptr<StickerClip> clip_; // движущийся стикер, пока показан
        Windows::UI::Xaml::Controls::TextBlock ^playGlyph_;
        Windows::UI::Xaml::Controls::ProgressRing ^busyRing_;
    };
}
