#pragma once

// Переписка (Pages/ChatPage.xaml.cs C#-приложения): параметр перехода - jid.
//
// Свой объект на каждое открытие: OnNavigatedTo берёт его у сессии
// (WaSession::openChat) и ставит DataContext = qx::wrap(чат), OnNavigatedFrom
// закрывает и отпускает (release: объект удалится, когда доотправит начатое
// вложение). Мост сам не умеет объект «на одну
// страницу» (registerType/registerFactory создают новый на каждое обращение
// и не удаляют до выхода).
//
// Всё, что можно сказать словами, - у чата (client/chatsession.h), здесь -
// только то, что требует XAML:
//   * прокрутка: найти ScrollViewer списка, у самого верха (120 точек) -
//     подгрузка старых, «близко к концу» (200 точек) - когда чат спросит;
//     в конец - дважды с паузой 120 мс: первый раз список ещё меряет строки,
//     и конец «уезжает» (как в C#);
//   * меню сообщения (MenuFlyout) и выбор реакции (Flyout с шестью смайлами),
//     копирование (на 8.1 буфера обмена у приложений нет - выделяемый текст
//     в диалоге), переход к выбору чата для пересылки;
//   * панель смайлов вместо клавиатуры, вставка смайла в место каретки;
//   * Enter отправляет на столе (Shift+Enter - перенос строки). Не через
//     KeyDown строки ввода: TextBox с AcceptsReturn забирает Enter себе
//     раньше, и KeyDown до страницы не доходит (проверено на Windows 10), -
//     а через AcceleratorKeyActivated окна, который приходит до TextBox;
//   * открытие документа системой и места в картах.
//
// Нажатия на пузыри приходят статическими обработчиками MessageBubble (как
// статические события в C#): страница ставит их, пока она открыта. Все - по
// id сообщения.
//
// Медиа (свой блок в коде страницы): фото - PhotoPage, видео - VideoPage
// (параметр «чат\nid», как в C#); голосовые - невидимый MediaElement здесь
// же: нажатие на пузырь играет, нажатие на играющее - пауза и обратно,
// другое - останавливает прежнее (одно за раз); файл готовит чат
// (ChatSession::prepareVoice: WAV для opus), роль playing - значок пузыря.
// Уход со страницы останавливает и голосовое, и движение стикеров
// (StickerPlayer). stopVoice() - и для записи голосового (C# останавливал
// проигрывание, начиная запись).
//
// Отправка вложений и голосовых (ChatPage.SendPickedAsync и микрофон в C#)
// - здесь только то, что требует WinRT и касаний, остальное - у чата
// (ChatSession: вид, подпись, запрос ядру, панель записи и её тексты):
//   * «вложить» - меню «фото или видео» / «файл», выбор
//     (platform/filepicking; на 8.1 ответ приходит новой активацией, App ->
//     FilePicking::complete), копия в папку исходящих, у видео - длина,
//     размеры и превью (platform/outboxfiles), затем ChatSession::sendMedia;
//   * микрофон - касание с захватом указателя: лёг палец - запись
//     (app/media/voicerecorder), сдвиг влево считается от места нажатия,
//     отпустили - чат решает, отправлять ли (recordReleased). Отпустили,
//     пока микрофон заводился, - запись выбросится, как только заведётся.
//
// ===== ui1 (перенос из Sup: ConversationPage.qml, messageview.cpp) =====
//   * параметр перехода может быть «jid\nid»: чат открывается у сообщения
//     (ChatSession::openAt); переход к сообщению (цитата не в окне,
//     найденное) - прокрутка к нему (дважды, как в конец) и вспышка
//     (пузырь, роль flash); окно отстало - у нижнего края читаются новее
//     (scrolledNearEnd), кнопка «↓» - к последним;
//   * старшие - за экран до верха (ScrollViewer.ViewportHeight), телефон -
//     только у самого верха и когда палец отпущен;
//   * «вложить» выбирает сколько угодно файлов (FilePicking::pick*Many), они
//     ложатся в полосу над строкой ввода (ChatSession::addAttachment), каждый
//     копируется в папку исходящих (у видео - и его свойства и превью) -
//     attachmentReady; «✕» на плитке - removeAttachment по ключу (Tag);
//   * голосовое: пока играет - раз в 200 мс сыгранное в пузырь
//     (voicePosition), нажатие на полоски играющего - перемотка (seek);
//   * меню своего сообщения в группе - «сведения» (MessageInfoPage);
//   * чат LID слит в номер (reopenAs) - тот же разговор под номером, эта
//     страница из «назад» уходит; оставшиеся в «назад» записи с LID
//     открывают номер (WaSession::chatFor);
//   * «назад» к странице, открытой у сообщения, открывает последние
//     (ChatSession::pageTarget), а не снова окно у него со вспышкой.
//
// ===== ui2 (Sup EmojiStickerPanel, messageview progress) =====
//   * панель смайлов - «смайлы | стикеры»: вкладку ставит чат
//     (ChatSession::setStickerTab), панель снова показана - стикеры
//     перечитываются (stickerPanelShown); нажатие на стикер - отправить
//     (sendStickerAt по номеру строки), панель остаётся;
//   * «✕» на полосе передачи пузыря - ChatSession::cancelTransfer.
// Пункты меню сообщения решает чат (ChatSession::menuActions); у
// неотправленного - «повторить отправку» (ChatSession::resend).

#include "pages/ChatPage.g.h"

namespace wa {
class ChatSession;
}

namespace WhatsApp
{
    ref class VoiceRecorder;

    public ref class ChatPage sealed
    {
    public:
        ChatPage();

    protected:
        virtual void OnNavigatedTo(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;
        virtual void OnNavigatedFrom(Windows::UI::Xaml::Navigation::NavigationEventArgs ^e) override;

    private:
        void OnSizeChanged(Platform::Object ^sender, Windows::UI::Xaml::SizeChangedEventArgs ^e);
        void OnListLoaded(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnHeaderTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnInfo(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnSendClick(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnAttach(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnEmojiToggle(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnEmojiClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void OnInputFocus(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnInputLostFocus(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);

        // ===== медиа: просмотр и голосовые =====
        void OnPlayerEnded(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnPlayerFailed(Platform::Object ^sender, Windows::UI::Xaml::ExceptionRoutedEventArgs ^e);
        void hookMedia(wa::ChatSession *chat);
        void openPhoto(const QString &id);
        void openVideo(const QString &id);
        void toggleVoice(const QString &id);
        void playVoice(const QString &id, const QString &path, const QString &mime);
        void stopVoice();
        // ===== /медиа =====

        void hookEnter();
        void unhookEnter();
        void hookScroller();
        bool nearEnd();
        void scrollToEnd();
        void scrollToEndNow();
        void scrollToMessage(const QString &id);
        bool handleBack();
        void hideEmoji();
        void send();
        void openInfo();

        void showMessageMenu(const QString &id, Windows::UI::Xaml::FrameworkElement ^anchor);
        void showReactions(const QString &id, Windows::UI::Xaml::FrameworkElement ^anchor);
        void copyText(const QString &text);
        void openDocument(const QString &path);
        void openMap(double lat, double lon, const QString &name);
        void showError(const QString &title, const QString &text);

        QPointer<wa::ChatSession> chat_;
        Windows::UI::Xaml::Controls::ScrollViewer ^scroller_;
        Windows::UI::Xaml::DispatcherTimer ^secondScroll_;
        Windows::Foundation::EventRegistrationToken enterToken_;
        bool enterHooked_;
        bool inputFocused_;
        QString playingVoice_;          // медиа: какое голосовое в проигрывателе

        // ===== отправка вложений и голосовых =====
        void OnMicPressed(Platform::Object ^sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs ^e);
        void OnMicMoved(Platform::Object ^sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs ^e);
        void OnMicReleased(Platform::Object ^sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs ^e);
        void sendPicked(Windows::Storage::StorageFile ^file, bool asDocument);
        // Касание микрофона: x - где палец (точки страницы).
        void pressRecording(double x);
        void moveRecording(double x);
        void releaseRecording();
        void dropRecording();

        VoiceRecorder ^recorder_;   // палец на микрофоне (запись заводится или идёт)
        double pressX_;             // где палец лёг - отмена считается отсюда
        // ===== конец: отправка =====

        // ===== ui1 =====
        // Переход к сообщению, полоса вложений, голосовое с перемоткой,
        // смайлы по группам, сведения о сообщении, чат LID -> номер.
        void OnRemoveAttachment(Platform::Object ^sender, Windows::UI::Xaml::RoutedEventArgs ^e);
        void OnEmojiTabClick(Platform::Object ^sender, Windows::UI::Xaml::Controls::ItemClickEventArgs ^e);
        void hookUi1(wa::ChatSession *chat);
        void scrollToJumped(const QString &id);
        void scrollToJumpedNow();
        void addPicked(const std::vector<Windows::Storage::StorageFile ^> &files, bool asDocument);
        void seekVoice(const QString &id, double fraction);
        void tickVoice();
        void openMessageInfo(const QString &id);
        void reopenAs(const QString &jid);
        // ui2: вкладки панели смайлов и стикеры
        void OnEmojiTabTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnStickerTabTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
        void OnStickerTapped(Platform::Object ^sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs ^e);
    internal:
        // Открыть чат (у сообщения id, если не пусто) и убрать из «назад» всё
        // после списка чатов (Sup appWindow.showChat): «показать в чате».
        static void show(Windows::UI::Xaml::Controls::Frame ^frame, const QString &jid, const QString &id);
    private:
        QString jumpedId_;                                  // к чему прокрутить (дважды, как в конец)
        Windows::UI::Xaml::DispatcherTimer ^jumpScroll_;
        Windows::UI::Xaml::DispatcherTimer ^voiceTicker_;   // 200 мс, пока голосовое играет
        // ===== /ui1 =====
    };
}
