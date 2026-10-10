#include "pch.h"

#include "pages/AboutPage.xaml.h"
#include "pages/ChatPage.xaml.h"
#include "pages/LoginPage.xaml.h"
#include "pages/MainPage.xaml.h"
#include "media/imageloader.h"
#include "platform/back.h"
#include "platform/emojifont.h"
#include "platform/filepicking.h"
#include "platform/settingsmigration.h"
#include "platform/systemtray.h"
#include "platform/toasts.h"

#include "avatarcache.h"
#include "log/log.h"
#include "session.h"
#include "settings/settings.h"
#include "wa/coreapi.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::Foundation;
using namespace Windows::UI::Popups;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
    // Состояние запуска - один раз на процесс (OnLaunched приходит и в уже
    // запущенное приложение).
    bool g_started = false;
    bool g_coreOk = false;
    wa::WaSession *g_session = nullptr;

    QString packageVersion()
    {
        PackageVersion v = Package::Current->Id->Version;
        return QString::number(v.Major) + QLatin1Char('.') + QString::number(v.Minor) + QLatin1Char('.')
             + QString::number(v.Build) + QLatin1Char('.') + QString::number(v.Revision);
    }

    Frame ^currentFrame()
    {
        return dynamic_cast<Frame ^>(Window::Current->Content);
    }

    // Нажали на уведомление о сообщении - сразу в чат («chat=<jid>»), если
    // вход уже был.
    void openChatFromToast(Frame ^frame, String ^argument)
    {
        const QString chat = Toasts::chatFromArgument(argument);
        wa::WaSession *s = App::session();
        if (frame == nullptr || chat.isEmpty() || s == nullptr || !s->registered())
            return;
        // Этот чат и так на экране - второй его копии не нужно.
        if (dynamic_cast<ChatPage ^>(frame->Content) != nullptr && s->activeChat() == chat)
            return;
        frame->Navigate(TypeName(ChatPage::typeid), qx::str(chat));
        // «Назад» из чата уведомления - к списку чатов (Sup: showChat), а не
        // через всё, что было открыто до нажатия (чаты, их сведения).
        auto stack = frame->BackStack;
        String ^main = TypeName(MainPage::typeid).Name;
        int keep = -1;
        for (unsigned i = 0; i < stack->Size; ++i) {
            if (stack->GetAt(i)->SourcePageType.Name == main) {
                keep = int(i);
                break;
            }
        }
        if (keep >= 0) {
            while (stack->Size > unsigned(keep + 1))
                stack->RemoveAt(stack->Size - 1);
        }
        Back::update();
    }

    // Сеть сменилась (NetworkInformation.NetworkStatusChanged, есть и на 8.1):
    // появился выход в интернет - ждущий повтора пробует сейчас, а не через
    // свою паузу (Sup: networkUp). «Закрыто» (440) это не будит.
    int g_online = -1;  // -1 - ещё не знаем

    void onNetworkChanged()
    {
        using namespace Windows::Networking::Connectivity;
        bool online = false;
        try {
            ConnectionProfile ^profile = NetworkInformation::GetInternetConnectionProfile();
            online = profile != nullptr
                  && profile->GetNetworkConnectivityLevel() == NetworkConnectivityLevel::InternetAccess;
        } catch (Exception ^) {
            // нет ответа - как нет сети
        }
        if ((online ? 1 : 0) != g_online) {
            g_online = online ? 1 : 0;
            wa::Log::write(QStringLiteral("net"), online ? QStringLiteral("сеть: есть") : QStringLiteral("сеть: нет"));
        }
        if (!online)
            return;
        if (wa::WaSession *s = App::session())
            s->networkUp();
    }

    QString describe(Exception ^e)
    {
        return QStringLiteral("0x") + QString::number(quint32(e->HResult), 16) + QLatin1Char(' ')
             + qx::str(e->Message).simplified();
    }

    // Оформление своей системы (themes\PhoneTheme.xaml или DesktopTheme.xaml) -
    // до первой страницы. Не в конструкторе App: там ресурсы пакета ещё не
    // доступны, и Source отвечает E_UNEXPECTED (проверено на Windows 10).
    bool g_themed = false;

    void mergeTheme()
    {
        if (g_themed)
            return;
        g_themed = true;
        try {
            ResourceDictionary ^theme = ref new ResourceDictionary();
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
            theme->Source = ref new Uri(L"ms-appx:///themes/PhoneTheme.xaml");
#else
            theme->Source = ref new Uri(L"ms-appx:///themes/DesktopTheme.xaml");
#endif
            Application::Current->Resources->MergedDictionaries->Append(theme);
        } catch (Exception ^e) {
            wa::Log::fail(QStringLiteral("app"), QStringLiteral("словарь оформления"), describe(e));
        }
    }

    void showMessage(const QString &title, const QString &text)
    {
        try {
            MessageDialog ^dialog = ref new MessageDialog(qx::str(text), qx::str(title));
            dialog->ShowAsync();
        } catch (Exception ^) {
            // Другой диалог уже открыт - второй не покажется (AccessDenied).
        }
    }

    // ----- память -----

    bool g_memoryWatched = false;
    bool g_networkWatched = false;

    QString megabytes(unsigned long long bytes)
    {
        return QString::number(bytes / (1024 * 1024));
    }

    // Как ToString() перечисления в C#; OverLimit бывает только на Windows 10.
    QString levelName(Windows::System::AppMemoryUsageLevel level)
    {
        switch (int(level)) {
        case 0: return QStringLiteral("Low");
        case 1: return QStringLiteral("Medium");
        case 2: return QStringLiteral("High");
        case 3: return QStringLiteral("OverLimit");
        default: return QString::number(int(level));
        }
    }

    // Log.Memory в C#: «<что>: занято N МБ из M МБ, ступень High».
    void logMemory(const QString &note)
    {
        using Windows::System::MemoryManager;
        wa::Log::write(QStringLiteral("mem"), note + QStringLiteral(": занято ") + megabytes(MemoryManager::AppMemoryUsage)
                       + QStringLiteral(" МБ из ") + megabytes(MemoryManager::AppMemoryUsageLimit)
                       + QStringLiteral(" МБ, ступень ") + levelName(MemoryManager::AppMemoryUsageLevel));
    }
}

App::App()
{
    // Журнал - первым делом, ещё до разбора App.xaml и до Qt: падение на
    // запуске иначе не оставило бы ни строчки (процесс закрывается на
    // заставке). Журналу Qt-приложение не нужно - только QString и QFile.
    UnhandledException += ref new UnhandledExceptionEventHandler(this, &App::OnUnhandledException);
    wa::Log::open(qx::str(Windows::Storage::ApplicationData::Current->LocalFolder->Path), packageVersion());

    InitializeComponent();

    // Присоединённые свойства app: - зарегистрировать до разбора первой
    // страницы. Регистрация у них ленивая (как у QtXaml::Q), а разборщик
    // XAML ищет готовое DependencyProperty: не найдя, он считает свойство
    // простым, и {Binding} на нём - «Failed to assign to property»
    // (проверено на Windows 10). Q.Context привязкой не задаётся, ему можно.
    DependencyProperty ^registered = Pic::PathProperty;
    registered = Pic::SideProperty;
    registered = QrPicture::TextProperty;
    (void)registered;

    Suspending += ref new SuspendingEventHandler(this, &App::OnSuspending);
    Resuming += ref new EventHandler<Object ^>(this, &App::OnResuming);
}

wa::WaSession *App::session()
{
    return g_coreOk ? g_session : nullptr;
}

void App::ensureStarted()
{
    // Qt - здесь, на потоке окна: QObject и XAML делят один поток.
    try {
        qx::initialize();
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("Qt не запустился"), describe(e));
        wa::Log::flush();
        throw;
    }
    if (g_started)
        return;
    g_started = true;
    wa::Log::write(QStringLiteral("app"), QStringLiteral("Qt ") + QLatin1String(qVersion())
                   + QStringLiteral(" на потоке окна"));
    wa::Log::captureQtMessages();

    const QString localState = qx::str(Windows::Storage::ApplicationData::Current->LocalFolder->Path);

    wa::WaSession *session = new wa::WaSession(QCoreApplication::instance());
    g_session = session;
    session->setLocalFolder(localState);
    session->setAppVersion(packageVersion());
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    session->setPhone(true);
#endif
    // Пакет тот же, что у C#-приложения: его настройки (прокси!) - один раз сюда.
    migrateLocalSettings(session->settings());
    wa::Log::setDetailed(session->settings()->detailedLog());

    QString error;
    if (!wa::loadCore(&error)) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("ядро не загрузилось"), error);
    } else if (session->start()) {
        g_coreOk = true;
    }
    qx::registerInstance(QStringLiteral("wa"), session);
    if (!g_coreOk)
        return;

    // Вход завершён - список чатов, а вход из истории убираем.
    QObject::connect(session, &wa::WaSession::opened, []() {
        Frame ^frame = currentFrame();
        if (frame == nullptr || dynamic_cast<LoginPage ^>(frame->Content) == nullptr)
            return;
        frame->Navigate(TypeName(MainPage::typeid));
        frame->BackStack->Clear();
        Back::update();
    });
    // Устройство отвязали на телефоне: ядро уже всё стёрло и ждёт нового QR.
    QObject::connect(session, &wa::WaSession::loggedOut, []() {
        Frame ^frame = currentFrame();
        if (frame == nullptr || dynamic_cast<LoginPage ^>(frame->Content) != nullptr)
            return;
        frame->Navigate(TypeName(LoginPage::typeid));
        frame->BackStack->Clear();
        Back::update();
    });
    QObject::connect(session, &wa::WaSession::failed, [](const QString &title, const QString &text) {
        showMessage(title, text);
    });
    // Новые сообщения, пока приложение не на экране или открыт другой чат.
    Toasts::attach(session);
    // Аватарка сменилась: путь у ядра тот же, разобранная картинка - старая.
    QObject::connect(session->avatars(), &wa::AvatarCache::forgotten, [](const QString &path) {
        ImageLoader::forget(qx::str(path));
    });
}

Frame ^App::ensureFrame()
{
    Frame ^frame = currentFrame();
    if (frame != nullptr)
        return frame;
    frame = ref new Frame();
    frame->CacheSize = 2;
    // ui3 (Sup: Noto Emoji - запасной шрифт всего интерфейса): текст страниц
    // без своего шрифта (шапка и строка ответа чата, сведения, просмотр)
    // наследует от кадра Segoe WP со смайлами Noto. Только телефон 8.1.
    EmojiFont::apply(frame);
    frame->NavigationFailed += ref new NavigationFailedEventHandler([](Object ^, NavigationFailedEventArgs ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("переход на ") + qx::str(e->SourcePageType.Name),
                      QStringLiteral("0x") + QString::number(quint32(e->Exception.Value), 16));
    });
    Window::Current->Content = frame;
    Back::attach(frame);
    if (wa::WaSession *s = session())
        SystemTray::attach(s);
    watchMemory();

    // Что на экране - для решения об уведомлениях (App.ActiveChat и _visible
    // в C#): открытый чат по переходам кадра (уход со страницы чата, в том
    // числе в его сведения, - уже не «открыт»), видимость - по окну. ui1:
    // параметр страницы чата - «jid» или «jid\nid» (открыт у сообщения), чат
    // из него берёт сессия (setActiveChat).
    frame->Navigated += ref new NavigatedEventHandler([](Object ^, NavigationEventArgs ^e) {
        wa::WaSession *s = session();
        if (s == nullptr)
            return;
        const bool chat = dynamic_cast<ChatPage ^>(e->Content) != nullptr;
        s->setActiveChat(chat ? qx::str(dynamic_cast<String ^>(e->Parameter)) : QString());
    });
    Window::Current->VisibilityChanged += ref new WindowVisibilityChangedEventHandler(
        [](Object ^, Windows::UI::Core::VisibilityChangedEventArgs ^e) {
            if (wa::WaSession *s = session())
                s->setVisible(e->Visible);
        });
    // Впереди - это ещё и активно (Sup: platformWindow.active): на столе окно
    // видно и за другими окнами, на 8.1 его закрывает, например, шторка
    // уведомлений. От этого - «в сети», «прочитано» и тишина открытого чата.
    Window::Current->Activated += ref new WindowActivatedEventHandler(
        [](Object ^, Windows::UI::Core::WindowActivatedEventArgs ^e) {
            if (wa::WaSession *s = session())
                s->setActive(e->WindowActivationState != Windows::UI::Core::CoreWindowActivationState::Deactivated);
        });
    watchNetwork();
    return frame;
}

void App::navigateFirst(Frame ^frame)
{
    if (frame->Content != nullptr)
        return;
    wa::WaSession *s = session();
    if (s == nullptr)
        frame->Navigate(TypeName(AboutPage::typeid), ref new String(L"core-failed"));
    else if (s->registered())
        frame->Navigate(TypeName(MainPage::typeid));
    else
        frame->Navigate(TypeName(LoginPage::typeid));
}

void App::OnLaunched(LaunchActivatedEventArgs ^e)
{
    mergeTheme();
    ensureStarted();
    Frame ^frame = ensureFrame();
    navigateFirst(frame);

    openChatFromToast(frame, e->Arguments);


    Window::Current->Activate();
}

void App::OnActivated(IActivatedEventArgs ^args)
{
    Application::OnActivated(args);
    mergeTheme();
    ensureStarted();
    Frame ^frame = ensureFrame();
    navigateFirst(frame);
    // WP8.1: вернулись из выбора файла (AndContinue) - отдать выбранное тому,
    // кто ждёт.
    FilePicking::complete(args);
#if WINAPI_FAMILY != WINAPI_FAMILY_PHONE_APP
    // Windows 10: нажатие на уведомление приходит этой активацией, а не
    // запуском с аргументами, как на 8.1.
    if (args->Kind == ActivationKind::ToastNotification) {
        if (ToastNotificationActivatedEventArgs ^toast = dynamic_cast<ToastNotificationActivatedEventArgs ^>(args))
            openChatFromToast(frame, toast->Argument);
    }
#endif
    Window::Current->Activate();
}

void App::OnSuspending(Object ^, SuspendingEventArgs ^e)
{
    SuspendingDeferral ^deferral = e->SuspendingOperation->GetDeferral();
    wa::Log::write(QStringLiteral("app"), QStringLiteral("уход в сон"));
    // Спящее приложение не впереди: «не в сети» - ещё до сна (ядро ставит это
    // в очередь своего соединения, не ждёт).
    if (wa::WaSession *s = session())
        s->setVisible(false);
    wa::Log::flush();
    deferral->Complete();
}

void App::OnResuming(Object ^, Object ^)
{
    // За время сна соединение умирает: ждущий повтора - сейчас. Но не
    // «закрыто»: после 440 (сессию открыли в другом месте) пробуждение
    // забрало бы её обратно и выбило того - только по нажатию.
    wa::Log::write(QStringLiteral("app"), QStringLiteral("пробуждение"));
    wa::WaSession *s = session();
    if (s == nullptr)
        return;
    if (Window::Current != nullptr)
        s->setVisible(Window::Current->Visible);
    s->networkUp();
}

void App::watchNetwork()
{
    // Раз на процесс, когда у окна уже есть диспетчер. Событие - не на потоке
    // окна, а сессия живёт только на нём.
    if (g_networkWatched)
        return;
    g_networkWatched = true;
    using namespace Windows::Networking::Connectivity;
    using namespace Windows::UI::Core;
    try {
        CoreDispatcher ^dispatcher = Window::Current->Dispatcher;
        NetworkInformation::NetworkStatusChanged += ref new NetworkStatusChangedEventHandler([dispatcher](Object ^) {
            dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() {
                onNetworkChanged();
            }));
        });
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("слежение за сетью"), describe(e));
    }
}

void App::watchMemory()
{
    // Раз на процесс, когда у окна уже есть диспетчер.
    if (g_memoryWatched)
        return;
    g_memoryWatched = true;
    using namespace Windows::System;
    using namespace Windows::UI::Core;
    try {
        CoreDispatcher ^dispatcher = Window::Current->Dispatcher;
        MemoryManager::AppMemoryUsageIncreased += ref new EventHandler<Object ^>([dispatcher](Object ^, Object ^) {
            if (MemoryManager::AppMemoryUsageLevel != AppMemoryUsageLevel::High)
                return;
            // Кэш картинок - только поток окна; событие - откуда угодно.
            dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([]() {
                logMemory(QStringLiteral("памяти в обрез"));
                ImageLoader::trim();
            }));
        });
    } catch (Exception ^e) {
        wa::Log::fail(QStringLiteral("app"), QStringLiteral("слежение за памятью"), describe(e));
    }
}

void App::OnUnhandledException(Object ^, UnhandledExceptionEventArgs ^e)
{
    // Как в Lovit: записать и дождаться записи - «потом» не наступит.
    wa::Log::write(QStringLiteral("crash"), QStringLiteral("ПАДЕНИЕ: ") + qx::str(e->Message)
                   + QStringLiteral(" (0x") + QString::number(quint32(e->Exception.Value), 16) + QLatin1Char(')'));
    wa::Log::flush();
}
