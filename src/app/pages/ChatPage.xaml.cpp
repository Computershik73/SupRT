#include "pch.h"
#include "pages/ChatPage.xaml.h"

#include <QtCore/QTimer>
#include <QtCore/QUrl>

#include "pages/ChatInfoPage.xaml.h"
#include "pages/ChatPickerPage.xaml.h"
#include "pages/PhotoPage.xaml.h"
#include "pages/VideoPage.xaml.h"
#include "media/stickerplayer.h"
#include "media/voicerecorder.h"
#include "platform/back.h"
#include "platform/filepicking.h"
#include "platform/outboxfiles.h"

#include "chatsession.h"
#include "log/log.h"
#include "messagemodel.h"
#include "session.h"

using namespace WhatsApp;
using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::System;
using namespace Windows::UI::Popups;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    const double kNearTop = 120;    // ближе к верху - подгрузить старшие
    const double kNearEnd = 200;    // ближе к концу - новое прокручивает в конец
    const long long kSecondScrollTicks = 120 * 10000;   // 120 мс в единицах TimeSpan

    MenuFlyoutItem ^menuItem(const QString &text, const std::function<void ()> &action)
    {
        MenuFlyoutItem ^item = ref new MenuFlyoutItem();
        item->Text = qx::str(text);
        item->Click += ref new RoutedEventHandler([action](Object ^, RoutedEventArgs ^) { action(); });
        return item;
    }

    ScrollViewer ^findScroller(DependencyObject ^root)
    {
        if (ScrollViewer ^found = dynamic_cast<ScrollViewer ^>(root))
            return found;
        const int n = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < n; ++i) {
            if (ScrollViewer ^found = findScroller(VisualTreeHelper::GetChild(root, i)))
                return found;
        }
        return nullptr;
    }

    void say(String ^text, String ^title)
    {
        try {
            MessageDialog ^dialog = title == nullptr || title->IsEmpty() ? ref new MessageDialog(text)
                                                                         : ref new MessageDialog(text, title);
            dialog->ShowAsync();
        } catch (Exception ^) {
            // Другой диалог уже открыт - второй не покажется (AccessDenied).
        }
    }
}

ChatPage::ChatPage()
    : enterHooked_(false)
    , inputFocused_(false)
    , pressX_(0)
{
    InitializeComponent();
    // Второй прыжок в конец - через 120 мс после первого.
    secondScroll_ = ref new DispatcherTimer();
    TimeSpan interval;
    interval.Duration = kSecondScrollTicks;
    secondScroll_->Interval = interval;
    WeakReference weak(this);
    secondScroll_->Tick += ref new EventHandler<Object ^>([weak](Object ^timer, Object ^) {
        if (DispatcherTimer ^t = dynamic_cast<DispatcherTimer ^>(timer))
            t->Stop();
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->scrollToEndNow();
    });
}

void ChatPage::OnNavigatedTo(NavigationEventArgs ^e)
{
    Page::OnNavigatedTo(e);
    const QString jid = qx::str(dynamic_cast<String ^>(e->Parameter));
    wa::WaSession *s = App::session();
    if (s == nullptr || jid.isEmpty())
        return;

    wa::ChatSession *chat = s->openChat(jid);
    chat_ = chat;
    DataContext = qx::wrap(chat);
    Bar->DataContext = DataContext;

    WeakReference weak(this);
    chat->setNearEndProbe([weak]() {
        ChatPage ^page = weak.Resolve<ChatPage>();
        return page == nullptr || page->nearEnd();
    });
    QObject::connect(chat, &wa::ChatSession::scrollToEndRequested, chat, [weak]() {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->scrollToEnd();
    });
    QObject::connect(chat, &wa::ChatSession::failed, chat, [weak](const QString &title, const QString &text) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->showError(title, text);
    });
    QObject::connect(chat, &wa::ChatSession::readOnlyChanged, chat, [weak]() {
        ChatPage ^page = weak.Resolve<ChatPage>();
        if (page != nullptr && page->chat_ && page->chat_->readOnly())
            page->hideEmoji();
    });
    QObject::connect(chat, &wa::ChatSession::documentReady, chat, [weak](const QString &path) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->openDocument(path);
    });
    QObject::connect(chat, &wa::ChatSession::mapRequested, chat, [weak](double lat, double lon, const QString &name) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->openMap(lat, lon, name);
    });
    // Медиа: просмотр фото и видео, голосовые (свой блок ниже).
    hookMedia(chat);

    MessageBubble::setHandlers(
        [weak](const QString &id) {
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page != nullptr && page->chat_)
                page->chat_->openMedia(id);
        },
        [weak](const QString &id, FrameworkElement ^anchor) {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->showMessageMenu(id, anchor);
        },
        [weak](const QString &id) {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->scrollToMessage(id);
        },
        [weak](const QString &id) {
            // Фото или стикер показаны без файла. Пузырь говорит это из своей
            // сборки, а та бывает посреди привязки XAML: скачивание (и смена
            // busy) - после неё.
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page == nullptr || !page->chat_)
                return;
            QPointer<wa::ChatSession> chat = page->chat_;
            QTimer::singleShot(0, chat.data(), [chat, id]() {
                if (chat)
                    chat->wantMedia(id);
            });
        });

    Back::setPageHandler([weak]() {
        ChatPage ^page = weak.Resolve<ChatPage>();
        return page != nullptr && page->handleBack();
    });
    hookEnter();

    chat->open();
}

void ChatPage::OnNavigatedFrom(NavigationEventArgs ^e)
{
    Back::clearPageHandler();
    MessageBubble::clearHandlers();
    unhookEnter();
    secondScroll_->Stop();
    // Медиа: голосовое и движение стикеров - стоп.
    stopVoice();
    Player->Source = nullptr;
    StickerPlayer::stopAll();
    // Голосовое не дописано - выбросить (палец ещё на микрофоне).
    dropRecording();
    if (wa::ChatSession *chat = chat_.data()) {
        chat->setNearEndProbe(std::function<bool ()>());
        chat->close();
        // Не deleteLater: начатое вложение доотправится и без страницы.
        chat->release();
    }
    chat_ = nullptr;
    Page::OnNavigatedFrom(e);
}

void ChatPage::OnSizeChanged(Object ^, SizeChangedEventArgs ^e)
{
    // Пузырь не шире четырёх пятых окна: на телефоне это ~300 точек, на
    // широком окне стола - не больше 520, иначе строки не читаются.
    MessageBubble::setMaxBubbleWidth(qMax(240.0, qMin(e->NewSize.Width * 0.8, 520.0)));
}

// ----------------------------------------------------------- прокрутка

void ChatPage::OnListLoaded(Object ^, RoutedEventArgs ^)
{
    hookScroller();
}

void ChatPage::hookScroller()
{
    if (scroller_ != nullptr)
        return;
    scroller_ = findScroller(MessageList);
    if (scroller_ == nullptr)
        return;
    WeakReference weak(this);
    scroller_->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs ^>(
        [weak](Object ^, ScrollViewerViewChangedEventArgs ^e) {
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page == nullptr || !page->chat_ || page->scroller_ == nullptr)
                return;
            if (page->scroller_->VerticalOffset >= kNearTop)
                return;
            page->chat_->scrolledNearTop(e->IsIntermediate);
        });
}

bool ChatPage::nearEnd()
{
    return scroller_ == nullptr || scroller_->VerticalOffset >= scroller_->ScrollableHeight - kNearEnd;
}

void ChatPage::scrollToEnd()
{
    // Дважды: первый раз список ещё меряет строки, и конец «уезжает».
    scrollToEndNow();
    secondScroll_->Stop();
    secondScroll_->Start();
}

void ChatPage::scrollToEndNow()
{
    IBindableVector ^items = dynamic_cast<IBindableVector ^>(MessageList->ItemsSource);
    if (items == nullptr || items->Size == 0)
        return;
    MessageList->ScrollIntoView(items->GetAt(items->Size - 1));
}

void ChatPage::scrollToMessage(const QString &id)
{
    // Нажали на цитату: к исходному сообщению, если оно уже в списке.
    if (!chat_)
        return;
    wa::MessageModel *model = chat_->messages();
    const wa::MessageRow *m = model->find(id);
    const int row = m ? model->indexOf(m->quotedId) : -1;
    IBindableVector ^items = dynamic_cast<IBindableVector ^>(MessageList->ItemsSource);
    if (row < 0 || items == nullptr || unsigned(row) >= items->Size)
        return;
    MessageList->ScrollIntoView(items->GetAt(unsigned(row)), ScrollIntoViewAlignment::Leading);
}

// ------------------------------------------------------- шапка, назад

void ChatPage::OnHeaderTapped(Object ^, TappedRoutedEventArgs ^)
{
    openInfo();
}

void ChatPage::OnInfo(Object ^, RoutedEventArgs ^)
{
    openInfo();
}

void ChatPage::openInfo()
{
    if (chat_)
        this->Frame->Navigate(TypeName(ChatInfoPage::typeid), qx::str(chat_->jid()));
}

bool ChatPage::handleBack()
{
    if (EmojiPanel->Visibility == Windows::UI::Xaml::Visibility::Visible) {
        hideEmoji();
        return true;
    }
    if (chat_ && chat_->replying()) {
        chat_->cancelReply();
        return true;
    }
    return false;
}

// ------------------------------------------------------------ отправка

void ChatPage::OnSendClick(Object ^, RoutedEventArgs ^)
{
    // Отправляет команда (send, включена canSend); нажатие - убрать смайлы.
    hideEmoji();
}

void ChatPage::send()
{
    if (!chat_ || !chat_->canSend())
        return;
    hideEmoji();
    chat_->send();
}

void ChatPage::hookEnter()
{
#if WINAPI_FAMILY != WINAPI_FAMILY_PHONE_APP
    // На столе Enter отправляет, Shift+Enter - перенос строки. Клавиша
    // приходит сюда раньше, чем в TextBox: отмеченная Handled, до строки
    // ввода она уже не дойдёт (и перевода строки не будет).
    using namespace Windows::UI::Core;
    if (enterHooked_)
        return;
    WeakReference weak(this);
    try {
        enterToken_ = Window::Current->CoreWindow->Dispatcher->AcceleratorKeyActivated +=
            ref new TypedEventHandler<CoreDispatcher ^, AcceleratorKeyEventArgs ^>(
                [weak](CoreDispatcher ^, AcceleratorKeyEventArgs ^e) {
                    if (e->EventType != CoreAcceleratorKeyEventType::KeyDown || e->VirtualKey != VirtualKey::Enter)
                        return;
                    ChatPage ^page = weak.Resolve<ChatPage>();
                    // Фокус - по событиям самой строки ввода: сравнивать
                    // FocusManager::GetFocusedElement() с InputBox ненадёжно
                    // (разные интерфейсы одного объекта - разные указатели).
                    if (page == nullptr || !page->inputFocused_)
                        return;
                    const CoreVirtualKeyStates shift = CoreWindow::GetForCurrentThread()->GetKeyState(VirtualKey::Shift);
                    if ((static_cast<unsigned>(shift) & static_cast<unsigned>(CoreVirtualKeyStates::Down)) != 0)
                        return;
                    e->Handled = true;
                    page->send();
                });
        enterHooked_ = true;
    } catch (Exception ^) {
    }
#endif
}

void ChatPage::unhookEnter()
{
#if WINAPI_FAMILY != WINAPI_FAMILY_PHONE_APP
    if (!enterHooked_)
        return;
    enterHooked_ = false;
    try {
        Window::Current->CoreWindow->Dispatcher->AcceleratorKeyActivated -= enterToken_;
    } catch (Exception ^) {
    }
#endif
}

// ===================================== отправка вложений и голосовых

void ChatPage::OnAttach(Object ^, RoutedEventArgs ^)
{
    WeakReference weak(this);
    MenuFlyout ^menu = ref new MenuFlyout();
    menu->Items->Append(menuItem(QStringLiteral("фото или видео"), [weak]() {
        FilePicking::pickMedia([weak](StorageFile ^file) {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->sendPicked(file, false);
        });
    }));
    menu->Items->Append(menuItem(QStringLiteral("файл"), [weak]() {
        FilePicking::pickFile([weak](StorageFile ^file) {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->sendPicked(file, true);
        });
    }));
    menu->ShowAt(AttachButton);
}

void ChatPage::sendPicked(StorageFile ^file, bool asDocument)
{
    // Фото и видео - как фото и видео (с подписью из строки ввода),
    // остальное - документом. Чат держится указателем Qt: страница может
    // уйти, пока файл копируется, а начатое доотправится (ChatSession::release).
    if (file == nullptr || !chat_)
        return;
    wa::OutgoingMedia m = chat_->beginAttachment(qx::str(file->Name), asDocument);
    m.mime = qx::str(file->ContentType);
    QPointer<wa::ChatSession> chat = chat_;
    Outbox::copy(file, [chat, file, m](const QString &path, const QString &error) {
        if (!chat)
            return;
        if (path.isEmpty()) {
            chat->mediaFailed(m, error);
            return;
        }
        wa::OutgoingMedia copied = m;
        copied.path = path;
        if (copied.kind != QLatin1String("video")) {
            chat->sendMedia(copied);
            return;
        }
        // Превью видео ядро само сделать не может (нужен разбор видео) - его,
        // длину и размеры даёт система.
        Outbox::videoInfo(file, [chat, copied](const Outbox::VideoInfo &v) {
            if (!chat)
                return;
            if (!v.error.isEmpty()) {
                chat->mediaFailed(copied, v.error);
                return;
            }
            wa::OutgoingMedia video = copied;
            video.seconds = v.seconds;
            video.width = v.width;
            video.height = v.height;
            video.thumbPath = v.thumbPath;
            chat->sendMedia(video);
        });
    });
}

void ChatPage::OnMicPressed(Object ^, PointerRoutedEventArgs ^e)
{
    if (recorder_ != nullptr || !chat_)
        return;
    // Захват: палец, ушедший с микрофона влево, - всё ещё его касание.
    MicButton->CapturePointer(e->Pointer);
    pressRecording(e->GetCurrentPoint(this)->Position.X);
}

void ChatPage::OnMicMoved(Object ^, PointerRoutedEventArgs ^e)
{
    moveRecording(e->GetCurrentPoint(this)->Position.X);
}

void ChatPage::OnMicReleased(Object ^, PointerRoutedEventArgs ^)
{
    // Сюда приходят и отпускание, и отмена касания, и потеря захвата - что
    // первое, то и считается.
    if (recorder_ == nullptr)
        return;
    releaseRecording();
}

void ChatPage::pressRecording(double x)
{
    if (recorder_ != nullptr || !chat_)
        return;
    pressX_ = x;
    // Голосовое, которое играет, - стоп (StopPlaying() в C#): запись и
    // проигрывание вместе не идут.
    stopVoice();
    VoiceRecorder ^recorder = ref new VoiceRecorder();
    recorder_ = recorder;
    chat_->recordPressed();
    WeakReference weak(this);
    recorder->start([weak, recorder](const QString &error, bool denied) {
        ChatPage ^page = weak.Resolve<ChatPage>();
        if (!error.isEmpty()) {
            // Не завёлся. Новую запись, если палец уже лёг снова, не трогаем.
            if (page != nullptr && (page->recorder_ == recorder || page->recorder_ == nullptr)) {
                page->recorder_ = nullptr;
                if (page->chat_)
                    page->chat_->recordFailed(error, denied);
            }
            return;
        }
        if (page == nullptr || page->recorder_ != recorder || !page->chat_) {
            // Палец отпустили, пока микрофон заводился.
            recorder->cancel();
            return;
        }
        page->chat_->recordStarted();
    });
}

void ChatPage::moveRecording(double x)
{
    // Увели влево от места нажатия - отмена (решает чат: 110 точек).
    if (recorder_ != nullptr && chat_)
        chat_->recordMoved(pressX_ - x);
}

void ChatPage::releaseRecording()
{
    VoiceRecorder ^recorder = recorder_;
    if (recorder == nullptr)
        return;
    recorder_ = nullptr;
    // Снять захват - своё же событие «захват потерян» придёт сюда, но
    // записи уже нет.
    MicButton->ReleasePointerCaptures();
    if (!chat_) {
        recorder->cancel();
        return;
    }
    qint64 recorded = 0;
    switch (chat_->recordReleased(&recorded)) {
    case wa::ChatSession::RecordNotStarted:
        return;     // ещё заводится: выбросит сам ответ start()
    case wa::ChatSession::RecordCancelled:
    case wa::ChatSession::RecordTooShort:
        recorder->cancel();
        return;
    case wa::ChatSession::RecordSend:
        break;
    }
    wa::OutgoingMedia m = chat_->beginVoice(recorded);
    const bool wav = recorder->isWav();
    QPointer<wa::ChatSession> chat = chat_;
    recorder->stop([chat, m, wav](StorageFile ^file, const QString &error) {
        if (!chat)
            return;
        if (file == nullptr) {
            chat->mediaFailed(m, error);
            return;
        }
        wa::OutgoingMedia voice = m;
        voice.path = qx::str(file->Path);
        voice.wav = wav;
        chat->sendMedia(voice);
    });
}

void ChatPage::dropRecording()
{
    if (recorder_ == nullptr)
        return;
    recorder_->cancel();
    recorder_ = nullptr;
}

// -------------------------------------------------------------- смайлы

void ChatPage::hideEmoji()
{
    EmojiPanel->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
}

void ChatPage::OnEmojiToggle(Object ^, RoutedEventArgs ^)
{
    if (EmojiPanel->Visibility == Windows::UI::Xaml::Visibility::Visible) {
        hideEmoji();
        InputBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
        return;
    }
    // Клавиатуру убирает уход фокуса со строки ввода - на сами смайлы.
    EmojiPanel->Visibility = Windows::UI::Xaml::Visibility::Visible;
    EmojiPanel->Focus(Windows::UI::Xaml::FocusState::Programmatic);
}

void ChatPage::OnInputFocus(Object ^, RoutedEventArgs ^)
{
    inputFocused_ = true;
    hideEmoji();
}

void ChatPage::OnInputLostFocus(Object ^, RoutedEventArgs ^)
{
    inputFocused_ = false;
}

void ChatPage::OnEmojiClick(Object ^, ItemClickEventArgs ^e)
{
    String ^emoji = dynamic_cast<String ^>(e->ClickedItem);
    if (emoji == nullptr || emoji->IsEmpty())
        return;
    // В место каретки; строка ввода сама отдаст текст чату (TwoWay).
    const QString text = qx::str(InputBox->Text);
    const int at = qMax(0, qMin(InputBox->SelectionStart, text.size()));
    const QString inserted = qx::str(emoji);
    InputBox->Text = qx::str(text.left(at) + inserted + text.mid(at));
    InputBox->SelectionStart = at + inserted.size();
}

// ------------------------------------------------------- меню сообщения

void ChatPage::showMessageMenu(const QString &id, FrameworkElement ^anchor)
{
    if (!chat_ || anchor == nullptr)
        return;
    const wa::MessageRow *m = chat_->messages()->find(id);
    if (m == nullptr || m->isSystem())
        return;
    WeakReference weak(this);
    MenuFlyout ^menu = ref new MenuFlyout();
    if (m->canReply()) {
        menu->Items->Append(menuItem(QStringLiteral("ответить"), [weak, id]() {
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page == nullptr || !page->chat_)
                return;
            page->chat_->startReply(id);
            page->InputBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
        }));
        WeakReference weakAnchor(anchor);
        menu->Items->Append(menuItem(QStringLiteral("реакция"), [weak, weakAnchor, id]() {
            ChatPage ^page = weak.Resolve<ChatPage>();
            FrameworkElement ^at = weakAnchor.Resolve<FrameworkElement>();
            if (page != nullptr && at != nullptr)
                page->showReactions(id, at);
        }));
    }
    if (!m->text.isEmpty()) {
        const QString text = m->text;
        menu->Items->Append(menuItem(QStringLiteral("копировать"), [weak, text]() {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->copyText(text);
        }));
    }
    if (m->canReply()) {
        const QString target = (m->chat.isEmpty() ? chat_->jid() : m->chat) + QLatin1Char('\n') + id;
        menu->Items->Append(menuItem(QStringLiteral("переслать"), [weak, target]() {
            if (ChatPage ^page = weak.Resolve<ChatPage>())
                page->Frame->Navigate(TypeName(ChatPickerPage::typeid), qx::str(target));
        }));
    }
    if (m->canEdit()) {
        menu->Items->Append(menuItem(QStringLiteral("изменить"), [weak, id]() {
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page == nullptr || !page->chat_)
                return;
            page->chat_->startEdit(id);
            // Текст уже в строке ввода (привязка): каретка - в конец.
            page->InputBox->SelectionStart = int(page->InputBox->Text->Length());
            page->InputBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
        }));
    }
    menu->Items->Append(menuItem(QStringLiteral("удалить у меня"), [weak, id]() {
        ChatPage ^page = weak.Resolve<ChatPage>();
        if (page != nullptr && page->chat_)
            page->chat_->deleteMessage(id, false);
    }));
    if (m->canDeleteForEveryone()) {
        menu->Items->Append(menuItem(QStringLiteral("удалить у всех"), [weak, id]() {
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page != nullptr && page->chat_)
                page->chat_->deleteMessage(id, true);
        }));
    }
    menu->ShowAt(anchor);
}

void ChatPage::showReactions(const QString &id, FrameworkElement ^anchor)
{
    if (!chat_)
        return;
    const wa::MessageRow *m = chat_->messages()->find(id);
    if (m == nullptr)
        return;
    const QString mine = m->myReaction();
    StackPanel ^row = ref new StackPanel();
    row->Orientation = Orientation::Horizontal;
    Flyout ^flyout = ref new Flyout();
    flyout->Content = row;
    // Кнопки не держат ни выбор, ни страницу: кольцо выбор → кнопка →
    // обработчик → выбор не освободилось бы никогда.
    WeakReference weakFlyout(flyout);
    WeakReference weak(this);
    const QStringList quick = wa::ChatSession::quickReactions();
    for (int i = 0; i < quick.size(); ++i) {
        const QString emoji = quick.at(i);
        TextBlock ^label = ref new TextBlock();
        label->Text = qx::str(emoji);
        label->FontSize = 26;
        Button ^button = ref new Button();
        button->Content = label;
        button->MinWidth = 0;
        button->Padding = Thickness(8, 4, 8, 4);
        // Своя - в рамке; её же второй раз - снять.
        button->BorderThickness = Thickness(emoji == mine ? 2 : 0);
        button->Click += ref new RoutedEventHandler([weak, weakFlyout, id, emoji](Object ^, RoutedEventArgs ^) {
            if (Flyout ^f = weakFlyout.Resolve<Flyout>())
                f->Hide();
            ChatPage ^page = weak.Resolve<ChatPage>();
            if (page != nullptr && page->chat_)
                page->chat_->react(id, emoji);
        });
        row->Children->Append(button);
    }
    flyout->ShowAt(anchor);
}

void ChatPage::copyText(const QString &text)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    // Буфера обмена приложениям Windows Phone 8.1 не дано: текст
    // показывается выделяемым - копирует его уже сама система.
    TextBox ^box = ref new TextBox();
    box->Text = qx::str(text);
    box->IsReadOnly = true;
    box->TextWrapping = TextWrapping::Wrap;
    WeakReference weakBox(box);
    box->Loaded += ref new RoutedEventHandler([weakBox](Object ^, RoutedEventArgs ^) {
        if (TextBox ^b = weakBox.Resolve<TextBox>())
            b->SelectAll();
    });
    ContentDialog ^dialog = ref new ContentDialog();
    dialog->Title = ref new String(L"Текст сообщения");
    dialog->Content = box;
    dialog->PrimaryButtonText = L"готово";
    try {
        dialog->ShowAsync();
    } catch (Exception ^) {
    }
#else
    Windows::ApplicationModel::DataTransfer::DataPackage ^package =
        ref new Windows::ApplicationModel::DataTransfer::DataPackage();
    package->SetText(qx::str(text));
    try {
        Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
    } catch (Exception ^) {
    }
#endif
}

// ------------------------------------------------------------ вложения

void ChatPage::openDocument(const QString &path)
{
    // Открывает система: своего просмотрщика документов нет и быть не может.
    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(qx::str(path)));
    } catch (Exception ^e) {
        showError(QStringLiteral("Документ не открыть"), qx::str(e->Message));
        return;
    }
    WeakReference weak(this);
    open.then([](StorageFile ^file) {
        LauncherOptions ^options = ref new LauncherOptions();
        options->DisplayApplicationPicker = false;
        return Launcher::LaunchFileAsync(file, options);
    }).then([weak](task<bool> launched) {
        ChatPage ^page = weak.Resolve<ChatPage>();
        try {
            if (!launched.get())
                say(L"Нет приложения, которое открывает такие файлы.", nullptr);
        } catch (Exception ^e) {
            if (page != nullptr)
                page->showError(QStringLiteral("Документ не открыть"), qx::str(e->Message));
        }
    }, task_continuation_context::use_current());
}

void ChatPage::openMap(double lat, double lon, const QString &name)
{
    // Карты системы: bingmaps:?collection=point.широта_долгота_название.
    const QString uri = QStringLiteral("bingmaps:?collection=point.") + QString::number(lat, 'g', 10)
                      + QLatin1Char('_') + QString::number(lon, 'g', 10) + QLatin1Char('_')
                      + QString::fromLatin1(QUrl::toPercentEncoding(name)) + QStringLiteral("&lvl=16");
    try {
        Launcher::LaunchUriAsync(ref new Uri(qx::str(uri)));
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("chat"), QStringLiteral("карта"), qx::str(e->Message));
    }
}

void ChatPage::showError(const QString &title, const QString &text)
{
    say(qx::str(text), qx::str(title));
}

// ===== медиа: просмотр фото и видео, голосовые =====
//
// Свой блок: всё, что касается PhotoPage, VideoPage и проигрывателя
// голосовых (MediaElement Player в разметке), - здесь.

void ChatPage::hookMedia(wa::ChatSession *chat)
{
    WeakReference weak(this);
    QObject::connect(chat, &wa::ChatSession::photoRequested, chat, [weak](const QString &id) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->openPhoto(id);
    });
    QObject::connect(chat, &wa::ChatSession::videoRequested, chat, [weak](const QString &id) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->openVideo(id);
    });
    QObject::connect(chat, &wa::ChatSession::voiceRequested, chat, [weak](const QString &id) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->toggleVoice(id);
    });
    QObject::connect(chat, &wa::ChatSession::voiceReady, chat,
                     [weak](const QString &id, const QString &path, const QString &mime) {
        if (ChatPage ^page = weak.Resolve<ChatPage>())
            page->playVoice(id, path, mime);
    });
}

void ChatPage::openPhoto(const QString &id)
{
    if (!chat_)
        return;
    const wa::MessageRow *m = chat_->messages()->find(id);
    const QString chat = m && !m->chat.isEmpty() ? m->chat : chat_->jid();
    this->Frame->Navigate(TypeName(PhotoPage::typeid), qx::str(chat + QLatin1Char('\n') + id));
}

void ChatPage::openVideo(const QString &id)
{
    if (!chat_)
        return;
    const wa::MessageRow *m = chat_->messages()->find(id);
    const QString chat = m && !m->chat.isEmpty() ? m->chat : chat_->jid();
    this->Frame->Navigate(TypeName(VideoPage::typeid), qx::str(chat + QLatin1Char('\n') + id));
}

void ChatPage::toggleVoice(const QString &id)
{
    if (!chat_)
        return;
    if (!playingVoice_.isEmpty() && playingVoice_ == id) {
        // То же, что в проигрывателе: пауза и обратно.
        const bool playing = Player->CurrentState == Windows::UI::Xaml::Media::MediaElementState::Playing;
        if (playing)
            Player->Pause();
        else
            Player->Play();
        chat_->messages()->setPlaying(id, !playing);
        return;
    }
    // Это уже готовится (качается, перекладывается в WAV) - ждём.
    if (chat_->voiceWanted() == id)
        return;
    // Одно за раз: прежнее - стоп, новое - когда файл готов (voiceReady).
    stopVoice();
    chat_->prepareVoice(id);
}

void ChatPage::playVoice(const QString &id, const QString &path, const QString &mime)
{
    if (!chat_ || chat_->voiceWanted() != id)
        return;
    task<StorageFile ^> open;
    try {
        open = create_task(StorageFile::GetFileFromPathAsync(qx::str(path)));
    } catch (Exception ^e) {
        chat_->voiceStopped();
        showError(QStringLiteral("Не воспроизвести"), qx::str(e->Message));
        return;
    }
    WeakReference weak(this);
    std::shared_ptr<String ^> type = std::make_shared<String ^>(nullptr);
    open.then([type](StorageFile ^file) {
        *type = file->ContentType;
        return file->OpenAsync(FileAccessMode::Read);
    }).then([weak, type, id, mime](task<Windows::Storage::Streams::IRandomAccessStream ^> opened) {
        ChatPage ^page = weak.Resolve<ChatPage>();
        // Пока открывался файл, ушли со страницы или нажали другое.
        if (page == nullptr || !page->chat_ || page->chat_->voiceWanted() != id)
            return;
        try {
            Windows::Storage::Streams::IRandomAccessStream ^stream = opened.get();
            page->Player->SetSource(stream, mime.isEmpty() ? *type : qx::str(mime));
            page->playingVoice_ = id;
            page->chat_->messages()->setPlaying(id, true);
        } catch (Exception ^e) {
            page->chat_->voiceStopped();
            page->showError(QStringLiteral("Не воспроизвести"), qx::str(e->Message));
        }
    }, task_continuation_context::use_current());
}

void ChatPage::stopVoice()
{
    if (chat_)
        chat_->voiceStopped();
    if (playingVoice_.isEmpty())
        return;
    Player->Stop();
    if (chat_)
        chat_->messages()->setPlaying(playingVoice_, false);
    playingVoice_.clear();
}

void ChatPage::OnPlayerEnded(Object ^, RoutedEventArgs ^)
{
    stopVoice();
}

void ChatPage::OnPlayerFailed(Object ^, ExceptionRoutedEventArgs ^e)
{
    wa::Log::write(QStringLiteral("chat"), QStringLiteral("проигрыватель: ") + qx::str(e->ErrorMessage));
    stopVoice();
}

// ===== /медиа =====
