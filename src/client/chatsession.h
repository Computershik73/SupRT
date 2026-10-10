#pragma once

// Открытый чат - то, к чему привязана страница чата (DataContext ChatPage),
// один объект на одно открытие (Pages/ChatPage.xaml.cs C#-приложения без
// всего, что касается окна).
//
// Создаёт его WaSession::openChat(jid) из кода страницы в OnNavigatedTo, а
// отпускает страница в OnNavigatedFrom: close() и deleteLater(). Общий для
// всего приложения объект ("wa", registerType/registerFactory) сюда не
// годится: у каждого открытия - свой чат, свои таймеры и своя переписка, а
// фабрика моста создаёт объект на каждое обращение и не удаляет до выхода.
//
// Что здесь, а что на странице. Здесь - всё, что можно сказать словами и
// числами: шапка (название прописными, «в сети», «печатает…», «N
// участников»), строка ввода и её «отправить», ответ и правка, подгрузка
// старых, отметка «прочитано», «печатает…» для собеседника, действия над
// сообщениями. На странице - то, что требует XAML: прокрутка, меню, выбор
// реакции, буфер обмена, переходы, панель смайлов.
//
// Прокрутку страница сообщает двумя путями: «близко к концу» спрашивается
// у неё в момент прихода сообщения (setNearEndProbe - как свойство NearEnd в
// C#: значение, запомненное заранее, устарело бы, пока список меряет
// строки), а «у самого верха» она сообщает сама (scrolledNearTop). Просьба
// «прокрутить в конец» - сигнал scrollToEndRequested.
//
// Подгрузка старых, как в C#: страницы по 40 из хранилища ядра; кончилось
// хранилище - просим у телефона (wa_fetch_history), как WhatsApp Web, и ждём
// пачку истории 20 секунд. История приходит пачками без событий на каждое
// сообщение, поэтому после паузы в 1,5 с последняя страница перечитывается,
// если человек внизу. Перечитанная сливается с показанной (а не заменяет её,
// как в C#): уже прочитанные старшие страницы не пропадают и пузыри не
// перестраиваются зря; только если между показанным и пришедшим может
// оказаться дыра (страница целиком новее последнего показанного), список
// читается заново.
//
// «печатает…» собеседнику - не чаще раза в пять секунд, и «пауза» через пять
// секунд тишины; «прочитано» - раз в секунду после последнего входящего, а
// не на каждое, и только пока чат действительно перед глазами: приложение
// впереди (WaSession::foreground - окно видно и активно, Sup:
// platformWindow.active). Пришло, пока окно спрятано или позади других, -
// отметится, когда его вернут (foregroundChanged).
//
// Присутствие собеседника (и группы - сервер говорит и о ней) приходит только
// по подписке, а подписка живёт одно соединение: она обновляется при каждом
// открытии соединения (Sup: watchPresence в onOpen), а при разрыве «в сети» и
// «печатает…» из шапки уходят. «печатает…» без «паузы» гаснет через
// kTypingTimeoutMs (у собеседника - снова «в сети»); в группе - по участнику:
// «пауза» одного не гасит другого.
// ui3 (Sup ConversationPage subtitle, 0.0.25/0.0.26): у человека (номер или
// LID), пока связь есть и он не «в сети» и не печатает, - «был(а) …», если
// время известно, иначе «не в сети»: и когда от него ещё ничего не слышно, и
// когда время скрыто. Время помнится, пока чат открыт (и через разрыв), - как
// lastSeen страницы Sup. Номера в шапке нет (он - в сведениях).
//
// Действия над сообщениями принимают id сообщения, а не номер строки: номер
// устаревает при вставке строк выше. Неудача - сигнал failed (страница
// показывает диалог), текст - как в C# Say(): «Нет соединения с WhatsApp.»,
// если дело в связи. Если страницы уже нет (чат закрыт, а ответ пришёл
// позже), неудача всё равно говорится - диалогом приложения
// (WaSession::failed), как статический Say() в C# показывал его без страницы.
//
// Вложения: нажатие - openMedia(id). Документ скачивается и открывается
// системой, место - в картах; фото и видео - сигналы для страницы (она
// открывает PhotoPage / VideoPage, те качают сами), голосовое - сигнал
// voiceRequested: какое играет и на паузе ли, знает проигрыватель страницы,
// а файл для него готовит prepareVoice (WAV для opus - wa_voice_wav, музыка
// как есть). Голосовое - одно за раз: ответ для уже не нужного (нажали
// другое, остановили) не играется (voiceWanted). Фото, когда разрешено
// (настройка autoPhotos), качается само, как только пузырь его показал
// (wantMedia -> wantPhoto), - пузырь тогда перестраивается уже с
// фотографией вместо превью; стикер - так же, но без настройки (wantSticker,
// как в C#). И то и другое - раз за открытие, неудачное - до перезапуска
// (WaSession::photoFailed). Эти загрузки - в своей очереди
// (WaClient::prefetchMedia): нажатое голосовое, документ и просмотр фото и
// видео их не ждут; а ещё не начатые после закрытия чата не идут в ядро
// вовсе (флаг alive_ гаснет в close()).
//
// Тип свойства-модели записан без пространства имён (MessageModel *): мост
// ищет тип по строке, которую moc записал как есть.
//
// Отправка вложений и голосовых (ChatPage.SendPickedAsync и
// SendRecordingAsync C#). Файл выбирает, копирует в папку исходящих и
// записывает с микрофона страница (это WinRT: app/platform/filepicking,
// outboxfiles, app/media/voicerecorder), а здесь - всё остальное, в два шага:
//   * начало (beginAttachment / beginVoice) - сразу после выбора файла или
//     отпускания микрофона: вид по расширению, подпись из строки ввода
//     (только у фото и видео), на что ответ, полоса загрузки - тогда же, как
//     в C#, а не когда файл скопирован;
//   * сам файл (sendMedia), когда он лежит в outbox: ядру на рабочем потоке;
//     WAV с микрофона сперва перекладывается ядром в Ogg/Opus (голосовые
//     WhatsApp только такие) и удаляется. Не вышло до ядра (копия, запись) -
//     mediaFailed.
// Неудача - диалог, как в C#: «Вложение не отправилось» / «Голосовое не
// отправилось» и «Нет соединения с WhatsApp.», если дело в связи. Удача -
// подпись уходит из строки ввода, ответ закрывается, сообщение - в ленту.
// Пока подпись в пути, «отправить» выключено: текст в строке ввода и есть
// эта подпись, второй раз текстом его слать незачем (в C# так можно было).
//
// Страница, уходя, отдаёт чат release(), а не deleteLater: начатое
// вложение, текст, правка или удаление доходят до ядра и без неё (как в C#,
// где страница жила, пока ждала), их неудача говорится (см. выше), и только
// потом объект удаляется.
//
// ===== Отправка с ядром этапа «действия» (очередь отправки ядра) =====
// wa_send_text / wa_send_media отвечают сразу - строкой «ещё не ушло»
// (status 1, часы): сообщение уже в хранилище, а выгружает и отправляет его
// ядро само (сейчас или при следующем соединении). Поэтому:
//   * своё сообщение появляется сразу, с часами (ответ, событие message -
//     одно и то же, по id); строка ввода свободна сразу - отправка текста её
//     не выключает (порядок держит очередь отправки WaClient: один поток);
//   * неудача, сказанная ответом, - только то, что ядро не взяло (нет
//     учётной записи, файла, хранилище): диалог, текст - обратно в строку
//     ввода, если она свободна; неудача выгрузки или отказ сервера приходят
//     потом - message_update со status 0 и sendError: пузырь «не отправлено»,
//     в меню сообщения «повторить отправку» (resend -> WaClient::resend) -
//     только когда ядро может (resendable, MessageRow::canResend);
//   * правка уходит на сервер в самом вызове: строка ввода не ждёт её, а
//     неудачная правка возвращается в строку ввода правкой же;
//   * release() ждёт теперь только того, чтобы ядро взяло начатое (ответ
//     приходит быстро; голосовое - ещё и перекладку WAV в Ogg): дальше
//     отправка - ядра, и её неудача, пришедшая после ухода страницы, видна
//     в чате при следующем открытии, а не диалогом.
//
// Запись голосового: держать микрофон - пишется, отпустить - отправить,
// увести палец влево на 110 точек - отмена, короче секунды - не отправляется
// и показывается подсказка (1,8 с). Касания и микрофон - на странице; здесь -
// панель записи (recordShown, часы recordTime раз в 250 мс, подсказка
// recordHint), «записывает голосовое…» собеседнику и решение, что делать с
// записью, когда палец отпущен (recordReleased).
//
// ===== ui1 (перенос из Sup: MessageModel::jumpTo, ConversationPage.qml) =====
// Переход к сообщению (найденное, процитированное, «показать в чате»):
// jumpTo(id). Есть в окне - прокрутка и вспышка; нет - окно вокруг него
// (kAroundBefore старше, само, kPageSize новее; wa_get_messages aroundId),
// сброс списка и вспышка (роль flash держится kFlashMs). Если новее пришла
// целая страница, окно «отстало» (hasNewer): новые страницы читаются по
// прокрутке вниз (scrolledNearEnd -> loadNewer, wa_get_messages afterTs),
// живые сообщения в отставшее окно не вставляются (дыра), перечитывание после
// истории не идёт (оно бы сбросило окно), а toLatest() и своя отправка
// возвращают к последним. Страница открывает чат сразу у сообщения:
// openAt(id).
//
// Старшие - на экран раньше верха (Sup messageview: contentY < высоты
// экрана): scrolledNearTop(intermediate, veryTop) - хранилище читается,
// когда до верха меньше экрана, а телефон спрашивается только у самого верха
// и когда палец отпущен.
//
// Несколько вложений разом (Sup: полоса `pending`): выбранные файлы ложатся
// в полосу (attachments; страница копирует каждый в папку исходящих и
// говорит attachmentReady), «отправить» отдаёт их ядру все сразу, по порядку
// (очередь отправки - один поток: строки лягут и уйдут в этом порядке),
// текст строки ввода - подписью к первому, какого бы вида он ни был. Ответ с
// текстом - сначала сам текст ответом, потом файлы без цитаты; ответ без
// текста - цитата у первого файла. Голосовое, отправленное между ними, встаёт
// в ту же очередь своим местом и чужой порядок не трогает.
//
// Правка - первой (Sup ConversationPage: кнопка при правке - правка):
// выбранные файлы остаются в полосе до следующего «отправить». Правка без
// изменений не уходит (Sup: edited !== editText) - только закрывается.
//
// Вложение, которое не скачалось (фото, стикер, документ), отмечается в
// строке (роль failed: значок «повторить» вместо «скачать»); нажатие на такое
// фото качает его снова здесь же, забыв неудачу (WaSession::photoFailed).
//
// Голосовое в проигрывателе страницы: voicePosition(id, ms, ms) - сыгранная
// часть полосок и «0:12 / 0:45» (роли voicePos, voiceTime), voiceFinished(id)
// - снова только длина.
//
// Смайлы панели - по группам (text/emoji.h) и «недавние» (последние
// kRecentEmoji из настроек, новые первыми): emojiTabs - знаки вкладок,
// emojiGroup - открытая, emoji - её смайлы; emojiPicked(e) запоминает
// недавний.
//
// Чат LID слит в чат номера (WaClient::chatMerged): сигнал reopenAs -
// страница открывает тот же разговор под номером. Слит в открытый номер -
// reloadMerged (правило historyReload_).
//
// ===== ui2 (перенос из Sup: EmojiStickerPanel.qml, ConversationPage.qml,
// messageview.cpp progress) =====
// Стикеры - вкладка панели смайлов («смайлы | стикеры», stickerTab):
// избранные с телефона, потом увиденные в чатах (StickerModel, ядро -
// wa_get_stickers, kLimit). Читаются, когда вкладку открыли (и панель -
// с ней), и снова, когда избранное на телефоне сменилось (stickersChanged),
// пока вкладка открыта; ответ на устаревшее чтение не ставится (поколение).
// Нажатие - sendSticker(path): ядру (wa_send_sticker, очередь отправки -
// по порядку с текстами и файлами), ответ - строка «ещё не ушло», как у
// текста; ответ на сообщение - цитатой у стикера. Ядро не взяло - диалог,
// цитата - обратно, если строка ввода свободна.
//
// Ход загрузки и выгрузки вложения (событие progress ядра) - роль progress
// строки (MessageModel::setProgress): пузырь показывает полосу, «42 %» и
// «✕». «✕» - cancelTransfer(id): ядро останавливает (у первой строки
// альбома - все его передачи); остановленная загрузка - «повторить» в
// пузыре без диалога (её остановил сам человек), остановленная выгрузка -
// «отправка отменена» и «повторить отправку» (ядро: status 0, cancelled).
// Голосовое, которое качается для проигрывателя (prepareVoice), - так же
// без диалога. Альбом: его фото, что качаются сами и ещё ждут очереди
// (ядро о них не знает - его отмена их не остановит), отзываются здесь же
// (queued_, WaClient::withdrawJob) и тоже ждут «повторить», - одним «✕»
// останавливается весь альбом.
//
// Группа: «12 участников, 3 в сети» - presence ядра с online
// (WaClient::groupOnlineChanged); без связи - снова только участники.

#include <QtCore/QAtomicInt>
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include <functional>
#include <memory>

#include "attachmentmodel.h"
#include "messagemodel.h"
#include "stickermodel.h"

namespace wa {

class AvatarCache;
class WaClient;
class WaSession;
struct Reply;

// Вложение или голосовое на пути к ядру (запрос wa_send_media). Начало
// заполняет ChatSession, файл - страница, когда он готов.
struct OutgoingMedia {
    QString kind;           // image | video | document | ptt
    QString caption;        // подпись: только у фото и видео, из строки ввода
    QString quotedId;       // ответ на это сообщение
    QString failure;        // заголовок диалога, если не выйдет
    qint64 recordedMs;      // голосовое: сколько записано

    QString path;           // файл в папке исходящих
    QString fileName;       // как файл назывался у человека
    QString mime;
    bool wav;               // голосовое записано WAV (иначе M4A)
    qint64 seconds;         // видео: длина; голосовое - заполняет ChatSession
    int width;
    int height;
    QString thumbPath;      // видео: превью рядом (может не быть)
    QString waveform;       // голосовое Ogg/Opus: 64 столбика (base64, от ядра)

    OutgoingMedia() : recordedMs(0), wav(false), seconds(0), width(0), height(0) {}
};

class ChatSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString jid READ jid CONSTANT)
    // шапка
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY subtitleChanged)
    Q_PROPERTY(QString avatar READ avatar NOTIFY avatarChanged)
    Q_PROPERTY(QString placeholder READ placeholder CONSTANT)
    // переписка
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool emptyHint READ emptyHint NOTIFY emptyHintChanged)
    Q_PROPERTY(bool olderShown READ olderShown NOTIFY olderChanged)
    Q_PROPERTY(bool olderBusy READ olderBusy NOTIFY olderChanged)
    Q_PROPERTY(QString olderText READ olderText NOTIFY olderChanged)
    // строка ввода
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY readOnlyChanged)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(bool canSend READ canSend NOTIFY canSendChanged)
    Q_PROPERTY(bool replying READ replying NOTIFY replyChanged)
    Q_PROPERTY(QString replyTitle READ replyTitle NOTIFY replyChanged)
    Q_PROPERTY(QString replyText READ replyText NOTIFY replyChanged)
    Q_PROPERTY(QStringList emoji READ emoji NOTIFY emojiChanged)
    // ===== ui1 =====
    Q_PROPERTY(QStringList emojiTabs READ emojiTabs CONSTANT)
    Q_PROPERTY(int emojiGroup READ emojiGroup WRITE setEmojiGroup NOTIFY emojiChanged)
    Q_PROPERTY(bool hasNewer READ hasNewer NOTIFY newerChanged)
    Q_PROPERTY(bool canToLatest READ hasNewer NOTIFY newerChanged)
    Q_PROPERTY(AttachmentModel *attachments READ attachments CONSTANT)
    Q_PROPERTY(bool attachmentsShown READ attachmentsShown NOTIFY attachmentsChanged)
    Q_PROPERTY(QString inputPlaceholder READ inputPlaceholder NOTIFY attachmentsChanged)
    // ===== /ui1 =====
    // ===== ui2: вкладка стикеров панели смайлов =====
    Q_PROPERTY(StickerModel *stickers READ stickers CONSTANT)
    Q_PROPERTY(bool stickerTab READ stickerTab NOTIFY stickerTabChanged)
    Q_PROPERTY(double emojiTabOpacity READ emojiTabOpacity NOTIFY stickerTabChanged)
    Q_PROPERTY(double stickerTabOpacity READ stickerTabOpacity NOTIFY stickerTabChanged)
    Q_PROPERTY(bool stickersHint READ stickersHint NOTIFY stickersStateChanged)
    // ===== /ui2 =====
    // запись голосового: панель вместо строки ввода, часы, подсказка;
    // recordActive - палец на микрофоне (значок цветом выделения)
    Q_PROPERTY(bool recordShown READ recordShown NOTIFY recordChanged)
    Q_PROPERTY(bool recordActive READ recordActive NOTIFY recordChanged)
    Q_PROPERTY(QString recordTime READ recordTime NOTIFY recordChanged)
    Q_PROPERTY(QString recordHint READ recordHint NOTIFY recordChanged)

public:
    enum {
        kPageSize = 40,             // страница переписки из хранилища ядра
        kPauseTypingMs = 5000,      // «печатает…» не чаще и «пауза» после
        kHistoryReloadMs = 1500,    // пачки истории - перечитать после паузы
        kMarkReadMs = 1000,         // «прочитано» - раз в секунду
        kPhoneTimeoutMs = 20000,    // телефон не ответил на просьбу о старых
        kRecordClockMs = 250,       // часы записи голосового
        kRecordMinMs = 1000,        // короче - не голосовое, а случайное касание
        kRecordCancelPx = 110,      // увели палец влево дальше - отмена
        kRecordTipMs = 1800,        // подсказка «держите, чтобы записать…»
        kTypingTimeoutMs = 25000,   // «печатает…» без «паузы» - столько (как у WhatsApp)
        // ui1
        kAroundBefore = 20,         // переход к сообщению: старше него в окне
        kFlashMs = 2500             // вспышка строки, к которой перешли (Sup: 1,2 с + 1 с затухания)
    };
    // Палец отпущен - что делать с записью.
    enum RecordEnd {
        RecordNotStarted,   // микрофон ещё заводится: запись выбросит страница, когда заведётся
        RecordCancelled,    // увели влево - выбросить
        RecordTooShort,     // короче секунды - выбросить (и подсказка)
        RecordSend          // остановить и отправить
    };

    ChatSession(WaSession *session, const QString &jid, QObject *parent = nullptr);
    ~ChatSession();

    // Шапка, последняя страница, «прочитано», присутствие или состав группы.
    void open();
    // Страница уходит: таймеры - стоп, собеседнику - «пауза», если печатали.
    void close();

    QString jid() const { return jid_; }
    bool isGroup() const { return group_; }
    QString title() const { return title_; }
    QString subtitle() const { return subtitle_; }
    QString avatar() const { return avatar_; }
    QString placeholder() const;
    MessageModel *messages() const { return messages_; }
    bool loading() const { return loadingCount_ > 0; }
    bool emptyHint() const { return emptyHint_; }
    bool olderShown() const { return olderShown_; }
    bool olderBusy() const { return olderBusy_; }
    QString olderText() const { return olderText_; }
    bool readOnly() const { return readOnly_; }
    QString draft() const { return draft_; }
    void setDraft(const QString &value);
    bool canSend() const;
    bool replying() const { return replying_; }
    QString replyTitle() const { return replyTitle_; }
    QString replyText() const { return replyText_; }
    QStringList emoji() const;
    // Шесть быстрых реакций меню сообщения.
    static QStringList quickReactions();

    Q_INVOKABLE void send();
    Q_INVOKABLE void cancelReply();
    // Наше неотправленное (status 0, sendError) - снова (WaClient::resend).
    void resend(const QString &id);
    // Пункты меню сообщения id по порядку: resend, reply, react, copy,
    // forward, edit, delete, revoke, info (тексты - у страницы).
    QStringList menuActions(const QString &id) const;

    // ----- для кода страницы -----

    // «Близко к концу» (в пределах 200 точек) - спрашивается в момент нужды.
    void setNearEndProbe(const std::function<bool ()> &probe);
    // Прокрутили к самому верху (ближе 120 точек): старшие из хранилища, а
    // когда они кончились и палец отпущен - у телефона.
    void scrolledNearTop(bool intermediate);
    void loadOlder();
    void askPhone();

    void startReply(const QString &id);
    void startEdit(const QString &id);
    // Реакция; та же, что уже стоит, - снять.
    void react(const QString &id, const QString &emoji);
    void deleteMessage(const QString &id, bool forEveryone);
    QString textOf(const QString &id) const;

    // Нажали на вложение.
    void openMedia(const QString &id);
    // Пузырь показал фото или стикер без файла (по виду - одно из двух ниже).
    void wantMedia(const QString &id);
    // Фото без файла: скачать, если так настроено.
    void wantPhoto(const QString &id);
    // Стикер без файла: скачать, если есть связь.
    void wantSticker(const QString &id);

    // Голосовое для проигрывателя страницы: файл - сигналом voiceReady.
    void prepareVoice(const QString &id);
    // Голосовое, которое ждут (prepareVoice), или пусто.
    QString voiceWanted() const { return voiceWanted_; }
    // Проигрыватель остановлен: ждать больше нечего.
    void voiceStopped();
    // Opus (голосовое или ogg) - играется через WAV.
    static bool isOpus(const MessageRow &m);

    // ----- отправка вложений и голосовых (для кода страницы) -----

    // Страница ушла: удалить объект, как только доотправится начатое.
    void release();
    // Вид вложения по расширению имени, как в C#: .jpg .jpeg .png .gif -
    // фото, .mp4 .mov .3gp .avi .wmv - видео (если не выбрано «файлом»),
    // остальное - документ.
    static QString attachmentKind(const QString &fileName, bool asDocument);
    // Шаг 1: выбран файл. Подпись и «ответ на» - сейчас, полоса загрузки - до конца.
    OutgoingMedia beginAttachment(const QString &fileName, bool asDocument);
    // Шаг 1 голосового: палец отпущен, записано recordedMs.
    OutgoingMedia beginVoice(qint64 recordedMs);
    // Шаг 2: файл в папке исходящих (path и остальное заполнены) - ядру.
    void sendMedia(const OutgoingMedia &m);
    // Не вышло до ядра (копия, свойства видео, остановка записи).
    void mediaFailed(const OutgoingMedia &m, const QString &error);

    bool recordShown() const { return recordShown_; }
    bool recordActive() const { return recordActive_; }
    QString recordTime() const { return recordTime_; }
    QString recordHint() const { return recordHint_; }
    // Палец лёг на микрофон: панель записи (микрофон ещё заводится).
    void recordPressed();
    // Микрофон завёлся: часы и «записывает голосовое…» собеседнику.
    void recordStarted();
    // Микрофон не завёлся: панель - прочь, диалог (denied - не дали доступа).
    void recordFailed(const QString &error, bool denied);
    // Палец увели влево на dx точек от места нажатия.
    void recordMoved(double dx);
    // Палец отпущен (или касание потеряно); recorded - сколько записано.
    RecordEnd recordReleased(qint64 *recorded);

    // Для тестов: сколько ждать «паузы» после «печатает…».
    void setTypingTimeout(int ms);

    // ===== ui1 =====
    // Параметр перехода страницы чата: «jid» или «jid\nid». Ответ - id, у
    // которого открыть, или пусто: возврат «назад» к такой странице открывает
    // последние (окно у давнего сообщения и его вспышка там уже были).
    static QString pageTarget(const QString &parameter, bool back, QString *jid);
    // Открыть сразу у сообщения id (найденное, «показать в чате»).
    void openAt(const QString &id);
    // К сообщению: в окне - прокрутка и вспышка, иначе окно вокруг него.
    void jumpTo(const QString &id);
    // Окно отстало от последних (переход к старому сообщению).
    bool hasNewer() const { return hasNewer_; }
    // Новее последней строки - следующая страница (окно отстало).
    void loadNewer();
    // Прокрутили к самому низу (ближе 200 точек).
    void scrolledNearEnd();
    // К последним сообщениям: окно - снова последняя страница.
    Q_INVOKABLE void toLatest();
    // Прокрутка вверх: veryTop - ближе 120 точек к самому верху (телефон
    // спрашивается только тогда и когда палец отпущен), иначе - меньше
    // экрана до верха (хранилище читается заранее).
    void scrolledNearTop(bool intermediate, bool veryTop);

    // Полоса вложений.
    AttachmentModel *attachments() const { return attachments_; }
    bool attachmentsShown() const { return !attachments_->isEmpty(); }
    QString inputPlaceholder() const;
    // Выбран файл: строка в полосе (кольцо, пока копируется). Ответ - её ключ.
    QString addAttachment(const QString &fileName, const QString &mime, bool asDocument);
    // Копия в папке исходящих готова (у видео - и его свойства и превью).
    void attachmentReady(const QString &key, const QString &path, const QString &thumb,
                         qint64 seconds, int width, int height);
    // Копия не вышла: строку - прочь, диалог.
    void attachmentFailed(const QString &key, const QString &error);
    // «✕» на плитке: строку и её копию - прочь.
    Q_INVOKABLE void removeAttachment(const QString &key);

    // Голосовое в проигрывателе страницы: сыграно positionMs из durationMs.
    void voicePosition(const QString &id, qint64 positionMs, qint64 durationMs);
    void voiceFinished(const QString &id);

    // Панель смайлов.
    QStringList emojiTabs() const;
    int emojiGroup() const { return emojiGroup_; }
    void setEmojiGroup(int value);
    // Смайл вставлен: в «недавние».
    void emojiPicked(const QString &emoji);
    // Для тестов: сколько ждать телефон с более ранними сообщениями.
    void setPhoneTimeout(int ms);
    // ===== /ui1 =====

    // ===== ui2 =====
    StickerModel *stickers() const { return stickers_; }
    bool stickerTab() const { return stickerTab_; }
    // Вкладка панели: подписи «смайлы» и «стикеры» - открытая ярче.
    double emojiTabOpacity() const { return stickerTab_ ? 0.5 : 1.0; }
    double stickerTabOpacity() const { return stickerTab_ ? 1.0 : 0.5; }
    // Стикеров нет (прочитано, пусто): подсказка вместо сетки.
    bool stickersHint() const { return stickerTab_ && stickersLoaded_ && stickers_->isEmpty(); }
    // Вкладка «стикеры» (true) или «смайлы»; открыли стикеры - читаются.
    void setStickerTab(bool on);
    // Панель показана (на вкладке стикеров - перечитать: могли прийти новые).
    void stickerPanelShown();
    // Отправить стикер (файл WebP из панели).
    void sendSticker(const QString &path);
    void sendStickerAt(int row);
    // «✕» на полосе передачи пузыря id: остановить загрузку или выгрузку.
    void cancelTransfer(const QString &id);
    // Сколько участников группы в сети (0 - не знаем или никого).
    int onlineCount() const { return online_; }
    // ===== /ui2 =====

Q_SIGNALS:
    void titleChanged();
    void subtitleChanged();
    void avatarChanged();
    void loadingChanged();
    void emptyHintChanged();
    void olderChanged();
    void readOnlyChanged();
    void draftChanged();
    void canSendChanged();
    void replyChanged();
    void recordChanged();

    // Для страницы.
    void scrollToEndRequested();
    void failed(const QString &title, const QString &text);
    // Вложения, которые открывает страница: просмотр фото и видео, нажатие
    // на голосовое (играть / пауза - решает её проигрыватель).
    void photoRequested(const QString &id);
    void videoRequested(const QString &id);
    void voiceRequested(const QString &id);
    // Файл голосового готов: mime - "audio/wav" для opus, иначе пусто
    // (тип файла скажет система).
    void voiceReady(const QString &id, const QString &path, const QString &mime);
    void documentReady(const QString &path);
    void mapRequested(double lat, double lon, const QString &name);

    // ===== ui1 =====
    void emojiChanged();
    void newerChanged();
    void attachmentsChanged();
    // Перешли к сообщению: страница прокручивает к нему (вверх экрана).
    void jumped(const QString &id);
    // Чат LID слит в чат номера: открыть тот же разговор под jid.
    void reopenAs(const QString &jid);
    // ===== /ui1 =====
    // ===== ui2 =====
    void stickerTabChanged();
    void stickersStateChanged();
    // ===== /ui2 =====

private:
    void loadHeader();
    void loadGroup();
    void loadLatest(bool merge);
    void applyLatest(const QJsonArray &page, bool merge);
    // Последняя страница целиком новее последнего показанного: между ними
    // могла быть дыра.
    bool latestGap(const QJsonArray &page) const;
    // Ревью: в открытый чат номера слит чат LID - перечитать последнюю
    // страницу по правилу historyReload_: сразу (и вниз) - только у нижнего
    // края, пока старшие не грузятся; иначе - слить на месте
    // (mergeLatestInPlace): без прокрутки и без нового поколения.
    void reloadMerged();
    void mergeLatestInPlace(const QJsonArray &page);
    void scrollToEnd();

    void onMessage(const QString &chat, const QJsonObject &message);
    void onMessageUpdated(const QString &chat, const QJsonObject &message);
    void onMessageDeleted(const QString &chat, const QString &id);
    void onPresence(const QString &chat, const QJsonArray &presences);
    void onChat(const QJsonObject &chat);
    void onState();
    void onHistory();
    void onAvatar(const QString &jid);

    void updateSubtitle();
    // Подписка на присутствие - на этом соединении; без связи - присутствия нет.
    void subscribePresence();
    void clearPresence();
    // «Иван печатает…», «2 печатают…» или пусто.
    QString groupTyping() const;
    void markReadIfShown();
    void setTitle(const QString &title);
    void setReadOnly(bool value);
    void setEmptyHint(bool value);
    void setOlder(bool shown, bool busy, const QString &text);
    void beginLoading();
    void endLoading();
    void closeReply();
    void updateCanSend();
    // automatic - качается само (фото, стикер): своя очередь, после закрытия
    // чата не начинается.
    void downloadMedia(const QString &id, const std::function<void (const QString &path)> &done,
                       const QString &failure, bool automatic);
    void presence(const QString &state);
    void say(const QString &what, const Reply &reply);
    // Неудача - странице, а если её уже нет - приложению.
    void report(const QString &title, const QString &text);
    // Вызов, чью неудачу надо сказать, ушёл в ядро / вернулся.
    void beginCall();
    void endCall();
    // Страница ушла и ничего не в пути - удалиться.
    void deleteWhenIdle();
    bool nearEnd() const;

    OutgoingMedia beginOutgoing(const QString &kind, const QString &caption, const QString &failure);
    QJsonObject mediaRequest(const OutgoingMedia &m) const;
    void deliverMedia(const OutgoingMedia &m);
    void finishOutgoing(const OutgoingMedia &m);
    void setRecord(bool shown, bool active, const QString &time, const QString &hint);
    void endRecordingUi();

    WaSession *session_;
    WaClient *client_;
    AvatarCache *avatars_;
    MessageModel *messages_;
    QString jid_;
    bool group_;

    QString title_;
    QString subtitle_;
    QString avatar_;
    QString presence_;          // «в сети», «печатает…» или пусто
    qint64 lastSeen_;           // ui3: «был(а)» человека, секунды; 0 - не знаем
    int participants_;
    bool readOnly_;
    bool emptyHint_;
    int loadingCount_;

    bool loadingOlder_;
    bool jumping_;              // переход к сообщению ждёт своего окна (jumpTo)
    bool noMoreOlder_;
    bool askedPhone_;
    bool olderShown_;
    bool olderBusy_;
    QString olderText_;
    int generation_;            // номер чтения последней страницы

    QString draft_;
    QString replyToId_;
    QString editingId_;
    bool replying_;
    QString replyTitle_;
    QString replyText_;
    qint64 lastComposingMs_;    // 0 - «печатает…» не отправляли
    QSet<QString> photosAsked_;
    QSet<QString> stickersAsked_;
    QString voiceWanted_;

    std::function<bool ()> nearEndProbe_;
    QTimer pauseTyping_;
    QTimer historyReload_;
    QTimer markRead_;
    QTimer phoneTimeout_;
    bool closed_;
    // Гаснет в close(): не начатые ещё загрузки, которые шли сами, не нужны.
    std::shared_ptr<QAtomicInt> alive_;

    // отправка вложений и голосовых
    int mediaPending_;          // начато и ещё не кончилось
    int captionsPending_;       // из них - с подписью из строки ввода
    int callsPending_;          // текст, правка, удаление - в ядре
    bool released_;             // страница ушла: удалиться, когда pending - 0

    // запись голосового
    bool recordShown_;
    bool recordActive_;
    bool recordCancelled_;
    QString recordTime_;
    QString recordHint_;
    QElapsedTimer recordClockStart_;    // не действителен - микрофон не завёлся
    QTimer recordClock_;
    QTimer recordTip_;

    // присутствие и «прочитано»
    bool wasOpen_;              // соединение было открыто при прошлом stateChanged
    bool readPending_;          // «прочитано» ждёт, пока приложение снова впереди
    QTimer typingTimeout_;
    QHash<QString, QString> typingBy_;  // группа: участник -> «Иван печатает…»
    QStringList typingOrder_;           // в каком порядке начинали

    // отправка с ядром этапа «действия»
    void sendTextNow(const QString &text, const QString &replyTo);
    void sendEdit(const QString &id, const QString &text);
    // Ядро не взяло текст или правку: обратно в строку ввода, если она свободна.
    void restoreText(const QString &text, const QString &replyTo);
    void restoreEdit(const QString &id, const QString &text);
    // Ядро взяло отправку: строка «ещё не ушло» - в ленту (окно отстало -
    // к последним).
    void showSent(const QJsonObject &sent);

    // ===== ui1 =====
    void applyAround(const QString &id, const QJsonArray &page);
    void setHasNewer(bool value);
    void flash(const QString &id);
    void sendAttachments(const QString &text, const QString &replyTo);
    void dropAttachmentFiles();
    void retryMedia(const QString &id);
    QStringList emojiFor(int group) const;

    bool hasNewer_;             // окно отстало от последних
    bool loadingNewer_;
    QTimer flashTimer_;
    AttachmentModel *attachments_;
    int attachmentSerial_;
    int emojiGroup_;                    // 0 - недавние
    // ===== /ui1 =====

    // ===== ui2 =====
    void loadStickers();
    void onProgress(const QString &chat, const QString &id, qint64 done, qint64 total);

    StickerModel *stickers_;
    bool stickerTab_;
    bool stickersLoaded_;               // ответ ядра на чтение стикеров уже был
    int stickersGeneration_;            // номер последнего чтения стикеров
    QSet<QString> cancelled_;           // загрузки, остановленные «✕»: их неудача - без диалога
    // Само качающиеся фото и стикеры, пока ждут ответа: их задание можно
    // отозвать, пока оно не начато (WaClient::JobTicket, «✕» альбома).
    QHash<QString, std::shared_ptr<QAtomicInt> > queued_;
    int online_;                        // группа: участников в сети
    // ===== /ui2 =====
};

} // namespace wa
