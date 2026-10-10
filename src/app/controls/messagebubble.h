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
//
// ===== ui1 (перенос из Sup: messageview.cpp) =====
//   * альбом: первая строка рисует сетку (2 рядом, 1 + 2, 2 × 2 и «+N» на
//     последней), остальные строки альбома - пустые (высота 0); нажатие на
//     клетку - её сообщение; подпись - первая непустая среди строк альбома;
//   * вспышка строки, к которой перешли (Flash): полоса цветом выделения на
//     30 % под пузырём, 1,2 с, потом гаснет за 1 с;
//   * вложение без файла: круглая кнопка ⤓ и размер (у видео - рядом с
//     длиной), не скачалось (Failed) - ⟳; документ - «⤓ 2,3 МБ»;
//   * голосовое в проигрывателе: сыгранные полоски - сплошные, остальные -
//     на 40 % (VoicePos), «0:12 / 0:45» (VoiceTime); нажатие на полоски
//     играющего - перемотка туда (обработчик seek страницы);
//   * группа: аватарка автора (Avatar) у последнего пузыря подряд от него,
//     чужие пузыри - с отступом под неё и на столько же уже
//     (wa::MessageModel::bubbleWidth): фото, видео и альбомы - тоже, иначе
//     на телефоне их правый край обрезало бы;
//   * скрытое от связанных устройств (placeholder) - «Откройте WhatsApp на
//     телефоне…»; своё неотправленное (status 0) - «не отправлено (463)»
//     (text::sendFailedText), «повторить отправку» - в меню сообщения, когда
//     ядро может (resendable);
//   * стикер без файла - нажатие качает его (с просьбой к телефону выложить
//     заново: само качающееся её не делает), не скачался - ⟳ поверх превью;
//   * цитата - «Вы» только для своей (quoteAuthor), неназванный в группе -
//     без строки автора;
//   * телефон 8.1: смайлы, которых нет в Segoe UI Emoji, - шрифтом Noto
//     Emoji из пакета (core/text/emoji.h); ui3: и в остальном тексте пузыря
//     (имя, цитата, подписи) - шрифт пузыря со списком запасных
//     (platform/emojifont, themes/PhoneTheme.xaml).
//
// ===== ui2 (Sup messageview: полоса загрузки) =====
//   * ход загрузки или выгрузки вложения (роль progress, без перестройки):
//     под вложением полоса, «42 %» и «✕» - остановить (обработчик cancel
//     страницы, по id: ChatSession::cancelTransfer); передачи нет - полосы
//     не видно. У альбома - в первой строке, ход всего альбома.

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
        // ui1
        static property Windows::UI::Xaml::DependencyProperty ^FailedProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^FlashProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^VoicePosProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^VoiceTimeProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^AvatarProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        // ui2
        static property Windows::UI::Xaml::DependencyProperty ^ProgressProperty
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
        // ui1: роли failed, flash, voicePos, voiceTime, avatar.
        property Platform::Object ^Failed
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^Flash
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^VoicePos
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^VoiceTime
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^Avatar
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        // ui2: роль progress - ход передачи вложения (0…1, -1 - не идёт).
        property Platform::Object ^Progress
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
        // ui1: нажали на полоски играющего голосового - перемотать на fraction (0…1).
        typedef std::function<void (const QString &id, double fraction)> SeekHandler;
        static void setSeekHandler(const SeekHandler &seek);
        // ui2: нажали «✕» на полосе передачи - остановить (снимает clearHandlers).
        static void setCancelHandler(const IdHandler &cancel);

    private:
        static void OnItemChanged(Windows::UI::Xaml::DependencyObject ^d,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnVersionChanged(Windows::UI::Xaml::DependencyObject ^d,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnBusyChanged(Windows::UI::Xaml::DependencyObject ^d,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnPlayingChanged(Windows::UI::Xaml::DependencyObject ^d,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        // ui1
        static void OnFailedChanged(Windows::UI::Xaml::DependencyObject ^d,
                                    Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnFlashChanged(Windows::UI::Xaml::DependencyObject ^d,
                                   Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnVoiceChanged(Windows::UI::Xaml::DependencyObject ^d,
                                   Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnAvatarChanged(Windows::UI::Xaml::DependencyObject ^d,
                                    Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        // ui2
        static void OnProgressChanged(Windows::UI::Xaml::DependencyObject ^d,
                                      Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        void showProgress();
        Windows::UI::Xaml::FrameworkElement ^transferStrip(const wa::MessageRow &m, Windows::UI::Xaml::Media::Brush ^text);
        void showFailed();
        void showFlash();
        void showVoice();
        void showAvatar();
        Windows::UI::Xaml::FrameworkElement ^album(const wa::MessageRow &m);
        Windows::UI::Xaml::FrameworkElement ^albumCell(const wa::MessageRow &cell, double w, double h, int more);
        Windows::UI::Xaml::FrameworkElement ^mediaControl(const wa::MessageRow &m);
        Windows::UI::Xaml::FrameworkElement ^withAvatar(const wa::MessageRow &m, Windows::UI::Xaml::FrameworkElement ^holder);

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
        // ui1
        static Windows::UI::Xaml::DependencyProperty ^s_failedProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_flashProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_voicePosProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_voiceTimeProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_avatarProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_progressProperty;    // ui2

        QPointer<wa::MessageModel> model_;  // чья строка (по Item)
        QString shownId_;                   // что показано сейчас
        int shownVersion_;
        bool mediaWanted_;                  // фото или стикер без файла: сказать странице после сборки
        bool restartOnLoad_;                // движение остановлено Unloaded - на Loaded открыть заново
        std::shared_ptr<StickerClip> clip_; // движущийся стикер, пока показан
        Windows::UI::Xaml::Controls::TextBlock ^playGlyph_;
        Windows::UI::Xaml::Controls::ProgressRing ^busyRing_;
        // ui1: части, которые меняются без перестройки
        Windows::UI::Xaml::Controls::TextBlock ^controlGlyph_;      // ⤓ / ⟳ на картинке
        Windows::UI::Xaml::FrameworkElement ^controlPlate_;          // её кружок
        Windows::UI::Xaml::Controls::TextBlock ^documentDetails_;   // «⤓ 2,3 МБ» документа
        Windows::UI::Xaml::Shapes::Rectangle ^flashRect_;
        Windows::UI::Xaml::FrameworkElement ^waveFront_;            // сыгранные полоски
        Windows::UI::Xaml::Media::RectangleGeometry ^waveClip_;
        Windows::UI::Xaml::Controls::TextBlock ^voiceLength_;
        Windows::UI::Xaml::Controls::Image ^avatarImage_;
        Windows::UI::Xaml::FrameworkElement ^stickerRetry_;          // ⟳ над стикером без файла
        double width_;              // ширина этого пузыря (у чужих в группе - уже)
        QString voiceDuration_;     // длина голосового, пока оно не в проигрывателе
        QString documentSize_;      // размер документа для строки под именем
        QStringList wantedIds_;     // фото альбома без файла: сказать странице после сборки
        // ui2: полоса передачи вложения
        Windows::UI::Xaml::FrameworkElement ^transferStrip_;
        Windows::UI::Xaml::Controls::ProgressBar ^transferBar_;
        Windows::UI::Xaml::Controls::TextBlock ^transferText_;
    };
}
