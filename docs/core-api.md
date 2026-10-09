# WaCore: события и JSON

Приложение говорит с WhatsApp только через `WaCore.dll` (заголовок —
[`native/WaCore/include/wa_core.h`](../native/WaCore/include/wa_core.h)).
Здесь — форма JSON, который ходит через этот API.

Строки — UTF-8. Пустые поля ядро опускает, поэтому читать надо терпимо к
отсутствию ключа (в приложении это делает `Core/Json.cs`).

## События (`wa_next_event`)

| `type` | Поля | Когда |
|---|---|---|
| `state` | `state`: `connecting` \| `open` \| `waiting` \| `closed` \| `logged_out` \| `stopped`; `reason` (код отключения), `error` | каждая смена состояния соединения. `waiting` — пауза перед повтором, `closed` — повторять нет смысла (440 — сессию открыли в другом месте, 405 — старая версия клиента), ждёт `wa_client_reconnect_now`; `logged_out` — 401 (отвязали на телефоне), 403, 411, 419: сессия стёрта, дальше новый QR |
| `qr` | `code` | новая строка QR-кода для входа (раз в ~20 с) |
| `paired` | — | телефон связал устройство |
| `me` | `me`: `{jid, lid, name, phone}` | соединение открыто |
| `chat` | `chat`: чат (см. ниже) | чат изменился: новое сообщение, прочитано, архив, имя группы… |
| `chat_delete` | `chat` | чат удалён |
| `message` | `chat`, `message`, `notify` | новое сообщение; `notify` — входящее, о котором стоит сказать |
| `message_update` | `chat`, `message` | сообщение изменилось (статус, правка, удаление у всех, реакции) — `message` целиком |
| `message_delete` | `chat`, `id` | сообщение удалено «у меня» |
| `presence` | `chat`, `presences`: `[{jid, state, lastSeen}]` | `available` / `unavailable` / `composing` / `recording` / `paused` |
| `call` | `id`, `chat`, `from`, `status`, `video`, `group`, `ts` | входящий звонок (ответить нельзя — только показать) |
| `avatar` | `jid` | аватарка сменилась: кэш сброшен |
| `history` | `messages`, `chats`, `progress`, `syncType` | пришла пачка истории с телефона (и ответ на `wa_fetch_history`: `syncType` 6, ON_DEMAND) |
| `log` | `level`, `text` | строка журнала BaileysCPP |

## Чат (`wa_get_chats`, `wa_get_chat`, событие `chat`)

```json
{"jid":"79001234567@s.whatsapp.net","title":"Иван","group":false,"unread":2,
 "ts":1727280000,"lastId":"3EB0…","lastFromMe":false,"lastSender":"Иван",
 "preview":"📷 подпись","lastKind":"image","lastStatus":0,
 "archived":false,"pinned":false,"mutedUntil":0,"ephemeral":0,"readOnly":false}
```

Чаты «один на один» ключуются номером (`…@s.whatsapp.net`): если WhatsApp
прислал LID (`…@lid`), ядро переводит его в номер по известным ему
сопоставлениям.

## Сообщение (`wa_get_messages`, события `message*`)

```json
{"chat":"…","id":"3EB0…","fromMe":false,"sender":"…@s.whatsapp.net","senderName":"Иван",
 "ts":1727280000,"kind":"image","text":"подпись","status":3,
 "forwarded":true,"edited":true,"viewOnce":false,
 "quoted":{"id":"…","sender":"…","senderName":"…","text":"…","kind":"text"},
 "media":{"mime":"image/jpeg","width":1280,"height":960,"seconds":0,"size":123456,
          "fileName":"","animated":false,"lottie":false,
          "thumb":"<base64 JPEG>","waveform":"<base64>","path":"<скачанный файл>"},
 "extra":{…},"mentions":["…"],
 "reactions":[{"emoji":"👍","count":2,"mine":true}]}
```

`kind`: `text`, `image`, `video`, `gif`, `ptv` (кружок), `audio`, `ptt`
(голосовое), `document`, `sticker`, `location`, `live_location`, `contact`,
`poll`, `event`, `group_invite`, `call_log`, `system`, `deleted`,
`unsupported`.

`status`: 0 — ошибка, 1 — ещё не ушло, 2 — на сервере, 3 — доставлено,
4 — прочитано, 5 — прослушано.

`extra` зависит от вида: `location` — `{lat, lon, name, address, url}`,
`contact` — `[{name, vcard}]`, `poll` — `{selectable, options:[…]}`,
`call_log` — `{video, outcome, seconds}`, `system` — `{stub, params:[…]}`
(номер `WebMessageInfo.StubType` и его параметры; текст составляет
приложение, `Ui/Formats.cs`).

## Запросы

| Функция | JSON |
|---|---|
| `wa_client_create` | `{"browser":["Windows Phone","Edge"],"logLevel":"info","syncFullHistory":false,"markOnline":true}` — `syncFullHistory`: вся история при привязке, пачки FULL тоже (по умолчанию Baileys их пропускает) |
| `wa_set_proxy_url` | `"socks5h://user:pass@host:1080"` — прокси для всех соединений: `http://`, `https://` (CONNECT), `socks5://`, `socks5h://`, `socks4://`, `socks4a://`; пусто — напрямую. `wa_set_proxy(host, port, user, pass)` — то же для HTTP |
| `wa_network_info` | → `{"lovitTls":true,"lastSession":"LovitTls TLSv1.3 …","proxy":"socks5h://host:port"}` |
| `wa_get_chats` | `{"archived":false,"offset":0,"limit":300,"search":""}` |
| `wa_get_messages` | `{"chat":jid,"beforeTs":0,"beforeId":"","limit":40}` — от новых к старым |
| `wa_send_text` | `{"chat","text","quotedId","mentions":[…]}` |
| `wa_send_media` | `{"chat","kind":"image\|video\|ptv\|audio\|ptt\|document\|sticker","path","caption","mime","fileName","thumbPath","width","height","seconds","gif","quotedId","waveform"}` |
| `wa_send_reaction` | `{"chat","id","fromMe","sender","emoji"}` — пустой `emoji` снимает свою |
| `wa_delete_message` | `{"chat","id","fromMe","sender","ts","forEveryone"}` |
| `wa_edit_message` | `{"chat","id","text"}` |
| `wa_forward_messages` | `{"chat","ids":[…],"to"}` |
| `wa_modify_chat` | `{"chat","archive":bool}` \| `{"chat","pin":bool}` \| `{"chat","muteUntilMs":n}` \| `{"chat","markUnread":bool}` \| `{"chat","clear":true}` \| `{"chat","delete":true}` |
| `wa_on_whatsapp` | `["+79001234567", …]` → `[{"jid","exists"}]` |
| `wa_get_contacts` | строка поиска → `[{"jid","title","phoneNumber","name","notify","verifiedName","status"}]`, названные в телефонной книге — первыми |
| `wa_create_group` | `{"subject","participants":[jid,…]}` → чат новой группы |
| `wa_fetch_history` | чат → 1: у телефона попросили 50 сообщений старше самого старого сохранённого (придут событием `history`), 0: сохранённых нет |
| `wa_voice_encode` | WAV (16 бит или float) → Ogg/Opus для `ptt`: `{"seconds","waveform"}` (base64 из 64 столбиков 0…100) |

Вложения: `wa_download_media` возвращает путь к расшифрованному файлу в
`<data>\media\`, `wa_voice_wav` — голосовое, переложенное в WAV,
`wa_profile_picture` — путь к аватарке в `<data>\avatars\` (или пусто),
`wa_stream_*` — чтение вложения кусками для видео.

Имена этих файлов ядро составляет из чужих данных (JID, id сообщения, mimetype
и имя файла отправителя) и проверяет: файл всегда лежит прямо в
`<data>\media\<чат>\` (или `avatars\`, или рядом с голосовым для WAV), иначе
вызов возвращает ошибку. Расширение — только `[a-z0-9]{1,10}`: по таблице
известных mimetype (`image/jpeg` → `.jpg`, `audio/mpeg` → `.mp3`, …), иначе
подтип mimetype, иначе расширение имени файла, иначе по виду сообщения
(`.jpg`, `.mp4`, `.ogg`), иначе `.bin`. То, что Windows при открытии запускает
(`.exe`, `.bat`, `.lnk`, `.url`, `.js`, …), не берётся: такой документ ляжет
как `.bin`. Список не полный — последний рубеж тут сама система
(`Launcher.LaunchFileAsync` не открывает исполняемое).

Это про полученное. Для своих отправленных вложений `wa_download_media` и
`wa_voice_wav` отдают путь, который приложение передало в `wa_send_media`
(папка исходящих), пока этот файл есть. Путь с `..`, записанный старым ядром,
в `media.path` сообщений не отдаётся — приложение попросит файл заново.

Время своих сообщений ядро ставит по часам сервера (сдвиг берётся из ответа
на вход, `<success t=…>`): у телефона с отставшими часами иначе свои
сообщения встают выше ответов на них.

## Хранилище: поиск, медиа чата, отметки, LID (схема v4)

Дополнения к разделам выше (перенос из Sup: `ingest.cpp`, `records.cpp`,
`schema.cpp`, `queries.cpp`).

### События

| `type` | Поля | Когда |
|---|---|---|
| `chat_delete` | `chat`, `mergedInto` | `mergedInto` есть, когда чат LID (`…@lid`) слит в чат номера: стал известен номер. Сообщения, непрочитанное, авторы, цитаты, реакции и квитанции LID теперь у номера; строку `chat` убрать, вместо неё — `mergedInto` (следом приходит его `chat`); открытый чат LID открыть заново как `mergedInto` |
| `storage` | `error`: `full` \| `corrupt` \| `""` | запись в хранилище не удалась: `full` — память телефона заполнена (события держатся и пишутся, когда место появится), `corrupt` — store.db испорчена; `""` — снова пишется (после `full`) |
| `chat` | `chat` | ещё и когда сменилось имя контакта (телефонная книга, имя в WhatsApp) и когда фоновое перечитывание старых сообщений поменяло чат |
| `message_update` | `chat`, `message` | ещё и квитанции участников группы, подтверждение сервера, отказ сервера, ответы на исправленное сообщение (их `quoted.text`) |

### Чат

- `unread`: `-1` — «отмечен непрочитанным», без числа (так же с телефона и
  через `wa_modify_chat` `markUnread`); следующее сообщение делает `1`, не `2`.
  Считаются и сообщения из очереди сервера (пришедшие, пока приложение было
  закрыто или усыплено), не только живые; `notify` у события `message` —
  только у живых.
- `lastStatus` группы — как `status` сообщения (ниже).
- Сообщение, присланное в чужой список рассылки, лежит в чате с
  отправителем (свои в список — в чате списка).

### Сообщение

- `album`: id сообщения-альбома у фото и видео одного альбома (само
  сообщение-альбом не хранится и не показывается). Подряд идущие сообщения
  с одним `album` и одним `fromMe` — один альбом.
- `sendError`: код, с которым сервер отказал (`"463"`, `"479"`…), при
  `status` 0.
- `status`: 0 может прийти после 1 и 2 — сервер отказал (раньше часы
  оставались навсегда); 2 — подтверждение сервера (одна галочка, и в
  группах). В группе: 3 — доставлено всем участникам, 4 — прочитано всеми
  (по квитанциям каждого); «прочитано» из истории показывается как 3, пока
  прочитавших в квитанциях меньше, чем участников.
- `quoted.fromMe`: цитата нашего сообщения. Автор, имя и текст цитаты
  берутся из сохранённого цитируемого сообщения, когда оно есть (его
  правки тоже), иначе — то, что принёс ответ.
- `kind` `placeholder`: отправитель скрыл сообщение от связанных устройств;
  текста нет — приложение пишет «Откройте WhatsApp на телефоне, чтобы
  увидеть это сообщение».
- Шаблоны, кнопки, списки и интерактивные сообщения (рассылки WhatsApp,
  компании, боты) и ответы на них: `text` — заголовок, тело и подвал
  строками; заголовок-фото, видео или документ делает `kind` `image` /
  `video` / `gif` / `document` с `media` и скачивается как обычно.
- Реакции: побеждает более новая по времени отправителя; реакции и
  квитанции, которые WhatsApp кладёт в сообщения истории, сохраняются.
- Удалённое «у меня» (и с других своих устройств) не возвращается с
  историей; удалённое у всех остаётся удалённым целиком (без цитаты,
  пересылки, вложения, альбома).
- Исправление доходит до ответов на сообщение и до строки чата (и подписи
  к фото).

### Запросы

| Функция | JSON |
|---|---|
| `wa_get_messages` | ещё `{"chat","aroundId":id,"before":20,"after":20}` — окно вокруг сообщения (найденного): `after` новее, само, `before` старше; `[]`, если его нет; и `{"chat","afterTs","afterId","limit":40}` — новее этого; всегда от новых к старым |
| `wa_search_messages` | `{"query","chat":"","limit":50,"beforeTs":0,"beforeId":""}` → `[{"chat","title","group","id","ts","fromMe","sender","senderName","kind","text"}]`, от новых: каждое слово — начало слова, регистр не важен (и в кириллице), ё = е, введённое — всегда просто текст; `chat` пусто — все чаты; следующая страница — `beforeTs`/`beforeId` последнего |
| `wa_get_chat_media` | `{"chat","kind","beforeTs":0,"beforeId":"","limit":60}` → `[сообщение…]` от новых, удалённые у всех — нет; `kind`: `media` (фото и видео вместе — стрелки просмотра), `photos`, `videos`, `files`, `audio`, `links` |
| `wa_get_receipts` | `(chat, id)` → `[{"jid","name","status","ts"}]`: кто получил (3), прочитал (4), прослушал (5); `ts` — мс; сначала дальше всех продвинувшиеся |
| `wa_get_chats`, `wa_get_contacts` | поиск без учёта регистра и в кириллице, ё = е; `%` и `_` ищутся как есть |

### Схема и перенос

- Версия — `PRAGMA user_version`; шаги только добавляют, каждый — одна
  транзакция: store.db прошлых версий (выпущенная — без версии)
  переносится на месте, ничего не теряя. v2 — квитанции, время реакций,
  альбомы, надгробия «удалено у меня», отказы сервера, число участников
  групп, индексы для LID; v3 — полнотекстовый индекс (FTS5 с триггерами);
  v4 — сообщения списков рассылки переезжают в чат отправителя. Store.db
  новее сборки (откат приложения) открывается как есть.
- Фоном, порциями, после открытия: индекс старых сообщений, авторы
  групповых сообщений из истории (они были «группой»; LID — по
  `contacts.lid`), альбомы, шаблоны и прочее, сохранённое как
  `unsupported`. Что поменялось — событием `chat`.
- WAL и отдельное соединение для чтения: запись пачки истории не
  задерживает чтения приложения и `getMessage`. Где WAL нельзя — прежний
  журнал и одно соединение.
- Store.db, которая не читается как база, откладывается рядом как
  `store.db.corrupt-<время>` (не удаляется), начинается новая; вход
  (`auth\`) не трогается.
- Выход (и 401/403): всё учётной записи — одной транзакцией; версия WA Web
  и отметки самого хранилища остаются.
- Ошибка записи не уходит в BaileysCPP: при заполненной памяти события
  держатся (до 64) и пишутся перед следующими, по порядку.
