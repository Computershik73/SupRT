using System;
using System.Collections.Generic;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using Windows.ApplicationModel.Core;
using Windows.Data.Json;
using Windows.Storage;
using Windows.UI.Core;
using WhatsApp.Core.Native;

namespace WhatsApp.Core
{
    /// <summary>
    /// Учётная запись WhatsApp — единственная на приложение.
    ///
    /// Всё настоящее делает ядро (WaCore.dll): держит соединение, шифрует,
    /// переподключается, пишет переписку в своё хранилище. Здесь — мост:
    ///
    ///   * события ядра забираются отдельным потоком и отдаются в поток окна
    ///     пачками, а не по одному: после долгого отсутствия сообщения
    ///     приходят сотнями, и по вызову окна на каждое список встал бы;
    ///   * каждый вызов ядра уходит в Task.Run — ядро может ждать сети, а
    ///     поток окна ждать не должен никогда.
    /// </summary>
    public sealed class WaClient
    {
        private static readonly WaClient _current = new WaClient();
        public static WaClient Current { get { return _current; } }

        private IntPtr _h;
        private CoreDispatcher _dispatcher;
        private volatile bool _pumping;

        /// <summary>connecting | qr | open | waiting | closed | logged_out | stopped</summary>
        public string State { get; private set; }
        public int StateReason { get; private set; }
        public string StateError { get; private set; }
        public string Qr { get; private set; }
        public JsonObject Me { get; private set; }
        public bool IsOpen { get { return State == "open"; } }

        public event Action<string> StateChanged;
        public event Action<string> QrReceived;
        public event Action Paired;
        public event Action MeChanged;
        public event Action<JsonObject> ChatChanged;
        public event Action<string> ChatDeleted;
        public event Action<MessageEvent> MessageReceived;
        public event Action<MessageEvent> MessageUpdated;
        public event Action<MessageEvent> MessageDeleted;
        public event Action<PresenceEvent> PresenceChanged;
        public event Action<JsonObject> CallReceived;
        public event Action<string> AvatarChanged;
        public event Action<JsonObject> HistorySynced;

        private WaClient()
        {
            State = "stopped";
        }

        public bool IsCreated { get { return _h != IntPtr.Zero; } }

        public static string CoreVersion
        {
            get
            {
                try { return WaCore.Peek(WaCore.wa_version()); }
                catch (Exception) { return "WaCore.dll не загрузилась"; }
            }
        }

        /// <summary>
        /// Завести ядро и начать соединение. Зовётся один раз, из потока окна
        /// (здесь запоминается его диспетчер).
        /// </summary>
        public void Start()
        {
            if (_h != IntPtr.Zero) return;

            _dispatcher = CoreApplication.MainView.CoreWindow.Dispatcher;
            ApplyNetworkSettings();

            string dir = Path.Combine(ApplicationData.Current.LocalFolder.Path, "wa");
            string options = new Json.Builder()
                .Add("browser", new[] { DeviceName, "Edge" })
                .Add("logLevel", Settings.DetailedLog ? "debug" : "info")
                .Add("markOnline", Settings.ShowOnline)
                .Add("syncFullHistory", Settings.FullHistory)
                .ToString();

            _h = WaCore.wa_client_create(WaCore.U(dir), WaCore.U(options));
            if (_h == IntPtr.Zero) throw new WaException(WaCore.LastError());

            Log.Write("app", "ядро: " + CoreVersion + ", данные в " + dir);

            _pumping = true;
            Task.Factory.StartNew(Pump, CancellationToken.None, TaskCreationOptions.LongRunning,
                                  TaskScheduler.Default);

            WaCore.wa_client_start(_h);
        }

        /// <summary>
        /// Как устройство называется в списке связанных на телефоне: WhatsApp
        /// показывает там систему и браузер.
        /// </summary>
        private static string DeviceName
        {
            get
            {
#if WINDOWS_PHONE_APP
                return "Windows Phone";
#else
                return "Windows";
#endif
            }
        }

        /// <summary>Прокси и выбор TLS — до подключения и после смены настроек.</summary>
        public static void ApplyNetworkSettings()
        {
            WaCore.wa_set_proxy_url(WaCore.U(ProxyUrl()));
            WaCore.wa_set_tls_backend(Settings.TlsBackend);
        }

        /// <summary>
        /// Прокси из настроек одной строкой, как её понимает сеть BaileysCPP:
        /// http://, https:// (CONNECT) или socks5h:// (имена разрешает прокси —
        /// там, где DNS WhatsApp не отвечает, иначе не дойти). Пусто — напрямую.
        /// </summary>
        public static string ProxyUrl()
        {
            string host = (Settings.ProxyHost ?? "").Trim();
            if (host.Length == 0 || Settings.ProxyPort <= 0) return "";
            string scheme = Settings.ProxyType == "socks5" ? "socks5h"
                          : Settings.ProxyType == "https" ? "https" : "http";
            string auth = "";
            if (!string.IsNullOrEmpty(Settings.ProxyUser))
            {
                auth = Uri.EscapeDataString(Settings.ProxyUser);
                if (!string.IsNullOrEmpty(Settings.ProxyPassword)) auth += ":" + Uri.EscapeDataString(Settings.ProxyPassword);
                auth += "@";
            }
            if (host.Contains(":") && !host.StartsWith("[")) host = "[" + host + "]";  // IPv6
            return scheme + "://" + auth + host + ":" + Settings.ProxyPort;
        }

        /// <summary>Не ждать паузы между попытками — сеть вернулась, настройки сменились.</summary>
        public void ReconnectNow()
        {
            if (_h != IntPtr.Zero) WaCore.wa_client_reconnect_now(_h);
        }

        public bool IsRegistered
        {
            get { return _h != IntPtr.Zero && WaCore.wa_client_is_registered(_h) != 0; }
        }

        // ----------------------------------------------------------- события

        private void Pump()
        {
            var batch = new List<JsonObject>();
            while (_pumping)
            {
                int len;
                IntPtr e;
                try
                {
                    e = WaCore.wa_next_event(_h, batch.Count == 0 ? 1000 : 0, out len);
                }
                catch (Exception error)
                {
                    Log.Fail("core", "очередь событий", error);
                    return;
                }

                if (e != IntPtr.Zero)
                {
                    JsonObject o = Json.Parse(WaCore.Take(e, len));
                    if (o == null) continue;

                    // Журнал ядра — сразу в файл, не через окно.
                    if (o.Str("type") == "log")
                    {
                        Log.Write("core", o.Str("level") + " " + o.Str("text"));
                        continue;
                    }
                    batch.Add(o);
                    if (batch.Count < 200) continue;
                }

                if (batch.Count == 0) continue;
                JsonObject[] ready = batch.ToArray();
                batch.Clear();
                var ignored = _dispatcher.RunAsync(CoreDispatcherPriority.Normal, () => Deliver(ready));
            }
        }

        private void Deliver(JsonObject[] events)
        {
            foreach (JsonObject e in events)
            {
                try
                {
                    Deliver(e);
                }
                catch (Exception error)
                {
                    Log.Fail("app", "событие " + e.Str("type"), error);
                }
            }
        }

        private void Deliver(JsonObject e)
        {
            switch (e.Str("type"))
            {
                case "state":
                    State = e.Str("state");
                    StateReason = (int)e.Num("reason");
                    StateError = e.Str("error");
                    Log.Write("net", "соединение: " + State
                                     + (StateReason != 0 ? " (" + StateReason + ")" : "")
                                     + (StateError.Length > 0 ? " " + StateError : ""));
                    if (State == "open") Qr = null;
                    Raise(StateChanged, State);
                    break;
                case "qr":
                    if (Qr == null) Log.Write("net", "получен QR-код для входа");
                    Qr = e.Str("code");
                    State = "qr";
                    Raise(QrReceived, Qr);
                    Raise(StateChanged, State);
                    break;
                case "paired":
                    Log.Write("net", "устройство связано");
                    if (Paired != null) Paired();
                    break;
                case "me":
                    Me = e.Obj("me");
                    if (MeChanged != null) MeChanged();
                    break;
                case "chat":
                    Raise(ChatChanged, e.Obj("chat"));
                    break;
                case "chat_delete":
                    Raise(ChatDeleted, e.Str("chat"));
                    break;
                case "message":
                    Raise(MessageReceived, new MessageEvent(e.Str("chat"), e.Obj("message"), e.Bool("notify")));
                    break;
                case "message_update":
                    Raise(MessageUpdated, new MessageEvent(e.Str("chat"), e.Obj("message"), false));
                    break;
                case "message_delete":
                    Raise(MessageDeleted, new MessageEvent(e.Str("chat"), e.Str("id")));
                    break;
                case "presence":
                    Raise(PresenceChanged, new PresenceEvent(e));
                    break;
                case "call":
                    Raise(CallReceived, e);
                    break;
                case "avatar":
                    Raise(AvatarChanged, e.Str("jid"));
                    break;
                case "history":
                    Log.Write("net", "история: сообщений " + e.Num("messages") + ", чатов " + e.Num("chats")
                                     + (e.Has("progress") ? ", " + e.Num("progress") + "%" : ""));
                    Raise(HistorySynced, e);
                    break;
            }
        }

        private static void Raise<T>(Action<T> handler, T value)
        {
            if (handler != null) handler(value);
        }

        // ------------------------------------------------------------ вызовы

        private delegate IntPtr StrCall(out int len);

        private static Task<string> Str(StrCall call)
        {
            return Task.Run(() =>
            {
                int len;
                IntPtr p = call(out len);
                if (p == IntPtr.Zero) throw new WaException(WaCore.LastError());
                return WaCore.Take(p, len);
            });
        }

        private static Task Int(Func<int> call)
        {
            return Task.Run(() =>
            {
                if (call() < 0) throw new WaException(WaCore.LastError());
            });
        }

        private static byte[] U(string s)
        {
            return WaCore.U(s);
        }

        public async Task<JsonArray> GetChatsAsync(bool archived, string search = "")
        {
            string q = new Json.Builder().Add("archived", archived).Add("limit", 500).Add("search", search ?? "").ToString();
            return Json.ParseArray(await Str((out int len) => WaCore.wa_get_chats(_h, U(q), out len)));
        }

        public async Task<JsonObject> GetChatAsync(string jid)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_get_chat(_h, U(jid), out len)));
        }

        /// <summary>Сообщения чата, от новых к старым, раньше (ts, id) — или последние.</summary>
        public async Task<JsonArray> GetMessagesAsync(string chat, long beforeTs, string beforeId, int limit)
        {
            string q = new Json.Builder().Add("chat", chat).Add("beforeTs", beforeTs)
                .Add("beforeId", beforeId ?? "").Add("limit", limit).ToString();
            return Json.ParseArray(await Str((out int len) => WaCore.wa_get_messages(_h, U(q), out len)));
        }

        public async Task<JsonObject> GetMessageAsync(string chat, string id)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_get_message(_h, U(chat), U(id), out len)));
        }

        public async Task<JsonObject> GetContactAsync(string jid)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_get_contact(_h, U(jid), out len)));
        }

        /// <summary>Люди с номерами: сначала названные в телефонной книге.</summary>
        public async Task<JsonArray> GetContactsAsync(string search = "")
        {
            return Json.ParseArray(await Str((out int len) => WaCore.wa_get_contacts(_h, U(search ?? ""), out len)));
        }

        public async Task<JsonObject> GetGroupAsync(string jid)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_get_group(_h, U(jid), out len)));
        }

        public async Task<JsonObject> RefreshMeAsync()
        {
            JsonObject me = Json.Parse(await Str((out int len) => WaCore.wa_get_me(_h, out len)));
            if (me != null) Me = me;
            return me;
        }

        /// <summary>Есть ли у номера WhatsApp; jid — или null.</summary>
        public async Task<string> FindOnWhatsAppAsync(string phone)
        {
            string q = "[" + Json.Quote(phone) + "]";
            JsonArray found = Json.ParseArray(await Str((out int len) => WaCore.wa_on_whatsapp(_h, U(q), out len)));
            foreach (IJsonValue v in found)
            {
                JsonObject o = v.GetObject();
                if (o.Bool("exists")) return o.Str("jid");
            }
            return null;
        }

        public Task<string> RequestPairingCodeAsync(string phone)
        {
            return Str((out int len) => WaCore.wa_request_pairing_code(_h, U(phone), out len));
        }

        public async Task<JsonObject> SendTextAsync(string chat, string text, string quotedId)
        {
            string q = new Json.Builder().Add("chat", chat).Add("text", text).Add("quotedId", quotedId ?? "").ToString();
            return Json.Parse(await Str((out int len) => WaCore.wa_send_text(_h, U(q), out len)));
        }

        public async Task<JsonObject> SendMediaAsync(string request)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_send_media(_h, U(request), out len)));
        }

        public Task ReactAsync(string chat, string id, bool fromMe, string sender, string emoji)
        {
            string q = new Json.Builder().Add("chat", chat).Add("id", id).Add("fromMe", fromMe)
                .Add("sender", sender ?? "").Add("emoji", emoji ?? "").ToString();
            return Int(() => WaCore.wa_send_reaction(_h, U(q)));
        }

        public Task DeleteAsync(string chat, string id, bool fromMe, string sender, long ts, bool forEveryone)
        {
            string q = new Json.Builder().Add("chat", chat).Add("id", id).Add("fromMe", fromMe)
                .Add("sender", sender ?? "").Add("ts", ts).Add("forEveryone", forEveryone).ToString();
            return Int(() => WaCore.wa_delete_message(_h, U(q)));
        }

        public Task EditAsync(string chat, string id, string text)
        {
            string q = new Json.Builder().Add("chat", chat).Add("id", id).Add("text", text).ToString();
            return Int(() => WaCore.wa_edit_message(_h, U(q)));
        }

        public Task ForwardAsync(string fromChat, string[] ids, string to)
        {
            string q = new Json.Builder().Add("chat", fromChat).Add("ids", ids).Add("to", to).ToString();
            return Int(() => WaCore.wa_forward_messages(_h, U(q)));
        }

        public Task MarkReadAsync(string chat)
        {
            return Int(() => WaCore.wa_mark_read(_h, U(chat)));
        }

        public Task SendPresenceAsync(string chat, string state)
        {
            return Int(() => WaCore.wa_send_presence(_h, U(chat), U(state)));
        }

        public Task SubscribePresenceAsync(string jid)
        {
            return Int(() => WaCore.wa_subscribe_presence(_h, U(jid)));
        }

        public Task ModifyChatAsync(string request)
        {
            return Int(() => WaCore.wa_modify_chat(_h, U(request)));
        }

        /// <summary>Новая группа: название и участники (JID); ответ — её чат.</summary>
        public async Task<JsonObject> CreateGroupAsync(string subject, string[] participants)
        {
            string q = new Json.Builder().Add("subject", subject).Add("participants", participants).ToString();
            return Json.Parse(await Str((out int len) => WaCore.wa_create_group(_h, U(q), out len)));
        }

        /// <summary>
        /// Попросить у телефона сообщения старше самого старого из сохранённых —
        /// придут событием «history». false: сохранённых нет, листать не от чего.
        /// </summary>
        public Task<bool> FetchHistoryAsync(string chat)
        {
            return Task.Run(() =>
            {
                int r = WaCore.wa_fetch_history(_h, U(chat));
                if (r < 0) throw new WaException(WaCore.LastError());
                return r > 0;
            });
        }

        /// <summary>Запись с микрофона (WAV) → голосовое Ogg/Opus: {"seconds","waveform"}.</summary>
        public static async Task<JsonObject> EncodeVoiceAsync(string wavPath, string oggPath)
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_voice_encode(U(wavPath), U(oggPath), out len)));
        }

        public Task<string> DownloadMediaAsync(string chat, string id)
        {
            return Str((out int len) => WaCore.wa_download_media(_h, U(chat), U(id), out len));
        }

        public Task<string> VoiceWavAsync(string chat, string id)
        {
            return Str((out int len) => WaCore.wa_voice_wav(_h, U(chat), U(id), out len));
        }

        /// <summary>Путь к аватарке или "" — если её нет или она скрыта.</summary>
        public Task<string> ProfilePictureAsync(string jid, bool full)
        {
            return Str((out int len) => WaCore.wa_profile_picture(_h, U(jid), full ? 1 : 0, out len));
        }

        public async Task<JsonObject> NetworkInfoAsync()
        {
            return Json.Parse(await Str((out int len) => WaCore.wa_network_info(out len)));
        }

        public Task LogoutAsync()
        {
            return Int(() => WaCore.wa_client_logout(_h));
        }

        /// <summary>Поток вложения — чтение кусками, для видео (RemoteStream).</summary>
        public IntPtr OpenStream(string chat, string id)
        {
            IntPtr s = WaCore.wa_stream_open(_h, U(chat), U(id));
            if (s == IntPtr.Zero) throw new WaException(WaCore.LastError());
            return s;
        }
    }

    public sealed class MessageEvent
    {
        public MessageEvent(string chat, JsonObject message, bool notify)
        {
            Chat = chat;
            Message = message;
            Id = message != null ? message.Str("id") : "";
            Notify = notify;
        }

        public MessageEvent(string chat, string id)
        {
            Chat = chat;
            Id = id;
        }

        public string Chat { get; private set; }
        public string Id { get; private set; }
        public JsonObject Message { get; private set; }
        /// <summary>Новое входящее, о котором стоит сказать.</summary>
        public bool Notify { get; private set; }
    }

    public sealed class PresenceEvent
    {
        public PresenceEvent(JsonObject e)
        {
            Chat = e.Str("chat");
            var list = new List<Entry>();
            foreach (IJsonValue v in e.Arr("presences"))
            {
                JsonObject p = v.GetObject();
                list.Add(new Entry { Jid = p.Str("jid"), State = p.Str("state"), LastSeen = p.Num("lastSeen") });
            }
            Entries = list;
        }

        public string Chat { get; private set; }
        public IList<Entry> Entries { get; private set; }

        public sealed class Entry
        {
            public string Jid;
            /// <summary>available | unavailable | composing | recording | paused</summary>
            public string State;
            public long LastSeen;
        }
    }
}
