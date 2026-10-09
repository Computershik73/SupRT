# WaCore: события и JSON

Приложение говорит с WhatsApp только через `WaCore.dll` (заголовок —
[`native/WaCore/include/wa_core.h`](../native/WaCore/include/wa_core.h)).
Здесь — форма JSON, который ходит через этот API.

Строки — UTF-8. Пустые поля ядро опускает, поэтому читать надо терпимо к
отсутствию ключа (в приложении это делает `Core/Json.cs`).

## События (`wa_next_event`)

| `type` | Поля | Когда |
|---|---|---|
| `state` | `state`: `connecting` \| `open` \| `waiting` \| `closed` \| `logged_out` \| `stopped`; `reason` (код отключения), `error` | каждая смена состояния соединения (правила — «Соединение» ниже). `waiting` — пауза перед повтором (1 с … 60 с; 405 — тоже, с заново спрошенной версией); `closed` — само больше не пробует, ждёт `wa_client_reconnect_now` (440 — сессию открыли в другом месте; 408 `QR code expired` — коды кончились, пока никто не смотрел: ждёт и того, что приложение снова впереди); `logged_out` — сессия стёрта, дальше новый QR: `reason` 401 (`error` `logged out on the phone`), 403 (`WhatsApp refused this account`), 411/419 (`the session is no longer valid`), свой выход — `error` `logout` (WhatsApp сказали) или `logout-local` (не дозвались: стёрто только здесь) |
| `qr` | `code` | новая строка QR-кода для входа (раз в ~20 с) |
| `paired` | — | телефон связал устройство |
| `me` | `me`: `{jid, lid, name, phone}` | соединение открыто |
| `chat` | `chat`: чат (см. ниже) | чат изменился: новое сообщение, прочитано, архив, имя группы… |
| `chat_delete` | `chat` | чат удалён |
| `message` | `chat`, `message`, `notify` | новое сообщение; `notify` — живое входящее (не своё, не история), о котором стоит сказать. Чат без звука или в архиве, служебную строку (кроме пропущенного звонка) приложение отсеивает само — по строке чата, которая приходит следом (событие `chat` идёт за `message`, разархивирование новым сообщением — ещё позже) |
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
| `wa_client_create` | `{"browser":["Windows Phone","Edge"],"logLevel":"info","syncFullHistory":false,"markOnline":true}` — `syncFullHistory`: вся история при привязке, пачки FULL тоже (по умолчанию Baileys их пропускает); `markOnline` — можно ли показывать «в сети» (до первого `wa_client_set_foreground`) |
| `wa_client_set_foreground` | `(client, foreground, show_online)`: приложение впереди (окно видно и активно) и можно ли показывать «в сети» — `available` только пока верно и то и другое (см. «Соединение»). Не ждёт |
| `wa_client_network_up` | сеть вернулась, приложение проснулось: `waiting` пробует сейчас и с первой паузы; `closed` так и остаётся. Не ждёт |
| `wa_client_reconnect_now` | человек попросил: пауза — с начала, `waiting` и `closed` пробуют сейчас; во время соединения ничего не оставляет на потом. Не ждёт |
| `wa_client_logout` | → 0: WhatsApp сказали (телефон уберёт устройство), 1: не дозвались за 20 с — стёрто только здесь (телефон его ещё показывает), −1: ошибка. Не подключено — сначала подключается. Ждёт до ~35 с |
| `wa_request_pairing_code` | номер (от 7 цифр) → код из 8 знаков. Ждёт первого QR соединения (до 20 с; из `waiting` и `closed` подключается сразу); привязанному и подключённому — отказ (`already logged in`) |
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

## Соединение

Что ядро делает, когда соединение кончилось, решает чистая функция
`policy::decide()` (`native/WaCore/src/policy.{h,cpp}`, правила — как у Sup,
`session/policy.cpp`; тесты — `native/tests/wacore_session_tests.cpp`):

| Код | Привязано | Что дальше |
|---|---|---|
| 401, 403, 411, 419 | да | всё стёрто (вход, переписка, вложения), `logged_out` с причиной, сразу новый QR |
| 401, 403, 411, 419 | нет | регистрацию не приняли: новый ключ входа (переписка не трогается), пауза 1 с, 2 с…; после трёх подряд — `closed` |
| 440 | — | `closed`: только `wa_client_reconnect_now` (ни пробуждение, ни сеть, ни просьба, сделанная, пока было открыто) |
| 405 | — | `waiting` с паузой, версия WA Web спрашивается заново — никогда не `closed` |
| 515 | — | сразу (так сервер перезапускает поток после привязки) |
| 408 «QR refs attempts ended» | нет | новые коды сразу, пока приложение впереди (до трёх кругов), иначе `closed` 408 — до нажатия или пока приложение снова не впереди |
| 500 «noise handshake failed» | — | вместо приветствия сервера пришёл мусор (портал, прокси): `waiting`, до пяти раз подряд, потом `closed` |
| прочие (428, 408, 503…), исключение внутри попытки | — | `waiting`: 1 с после первого разрыва (не 0), 2 с, 4 с … 60 с; открытое соединение начинает отсчёт заново |

**Привязано** — `creds.registered` (и следы привязки: ADV-учётная запись,
LID после входа), а не `creds.me`: просьба о коде привязки записывает
`creds.me` ещё до привязки. Незавершённая такая попытка (`creds.me` без
привязки) перед следующим соединением сбрасывается — иначе BaileysCPP
отправил бы вход для учётной записи, которую никто не связывал;
`wa_client_is_registered` — 0, `wa_get_me` — `null`.

**«В сети»** — только пока приложение впереди и человек это разрешил
(`wa_client_set_foreground`): вечно «в сети» связанное устройство глушит
уведомления на самом телефоне. Значение уходит с каждым новым соединением
(его шлёт сам BaileysCPP после входа) и сразу при смене — в очереди сокета
после его собственного.

**Выход** (`wa_client_logout`): открыто — `remove-companion-device` и ответ
401; не открыто, но привязано — соединение только ради выхода (без `open`
для приложения), до 20 с, потом стирание только здесь (`logout-local`).
Ждать ответа на `remove-companion-device` — дело BaileysCPP (следующий этап).
