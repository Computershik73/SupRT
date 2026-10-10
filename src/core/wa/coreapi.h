#pragma once

// Таблица функций WaCore.dll - всё, чем приложение говорит с WhatsApp.
//
// Почему таблица, загружаемая при запуске, а не импорт-библиотека. Связанная
// напрямую DLL грузится загрузчиком раньше main, и если она не загрузилась
// (нет в пакете, или у неё самой не нашёлся импорт на этом телефоне - ядро
// собрано VS2022 под API-наборы WP8.1, и одна лишняя функция роняет его
// целиком), процесс молча закрывается на заставке: ни журнала, ни слова
// человеку. C#-приложение в этом случае показывало страницу «ядро не
// запустилось» и писало причину в журнал (P/Invoke грузит DLL лениво).
// LoadPackagedLibrary + GetProcAddress дают то же самое: loadCore() вернёт
// false с кодом ошибки, приложение покажет AboutPage("core-failed").
// Заодно таблицу легко подменить в тестах на столе.
//
// Импорт-библиотека тоже поддержана: /p:WaCoreLinkage=import определяет
// WA_CORE_IMPORT, и таблица заполняется адресами из неё (сборка тогда сама
// проверяет имена, а check_imports.py - что ядро экспортирует каждое).
//
// Типы членов - decltype(&::wa_x) из самого wa_core.h: decltype не
// вычисляется и ссылки на импорт не создаёт, а расхождение с заголовком
// ядра становится ошибкой компиляции.
//
// Правила вызова (wa_core.h):
//   - любой вызов может ждать сети или диска - только с рабочих потоков
//     (wa/corecall.h); на потоке окна - лишь то, что делал на нём и C#-клиент;
//   - буферы ядра освобождаются только wa_free (у ядра своя куча, /MT):
//     takeBuffer() копирует и освобождает;
//   - wa_last_error() - на том же потоке и сразу после неудачного вызова;
//   - не писать takeBuffer(wa_x(c, q, &len), len): порядок вычисления
//     аргументов не задан, len может быть прочитан раньше вызова.

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include "wa_core.h"

namespace wa {

#define WA_CORE_FUNCTIONS(X) \
    X(wa_free) X(wa_last_error) X(wa_version) \
    X(wa_set_proxy_url) X(wa_set_proxy) X(wa_set_tls_backend) X(wa_network_info) \
    X(wa_client_create) X(wa_client_destroy) X(wa_client_start) X(wa_client_stop) \
    X(wa_client_reconnect_now) X(wa_client_logout) X(wa_client_is_registered) \
    X(wa_client_network_up) X(wa_client_set_foreground) \
    X(wa_request_pairing_code) X(wa_next_event) \
    X(wa_get_chats) X(wa_get_chat) X(wa_get_messages) X(wa_get_message) X(wa_get_me) \
    X(wa_get_contact) X(wa_get_group) X(wa_get_contacts) X(wa_on_whatsapp) \
    X(wa_send_text) X(wa_send_media) X(wa_send_reaction) X(wa_delete_message) \
    X(wa_edit_message) X(wa_forward_messages) X(wa_mark_read) X(wa_send_presence) \
    X(wa_subscribe_presence) X(wa_modify_chat) X(wa_create_group) X(wa_fetch_history) \
    X(wa_download_media) X(wa_voice_wav) X(wa_voice_encode) X(wa_profile_picture) \
    X(wa_stream_open) X(wa_stream_info) X(wa_stream_read) X(wa_stream_close) \
    X(wa_search_messages) X(wa_get_chat_media) X(wa_get_receipts) \
    X(wa_qr_encode)

// Действия (actions, docs/core-api.md «Действия»): очередь отправки,
// передачи, профиль, стикеры. Отдельным списком - тот же порядок загрузки и
// проверки, что у основного.
#define WA_CORE_ACTIONS_FUNCTIONS(X) \
    X(wa_download_media_ex) X(wa_profile_picture_ex) X(wa_send_sticker) X(wa_resend) \
    X(wa_cancel_transfer) X(wa_get_about) X(wa_update_profile) X(wa_get_stickers)

struct CoreApi {
#define WA_CORE_MEMBER(name) decltype(&::name) name;
    WA_CORE_FUNCTIONS(WA_CORE_MEMBER)
    WA_CORE_ACTIONS_FUNCTIONS(WA_CORE_MEMBER)
#undef WA_CORE_MEMBER
};

// Загрузить WaCore.dll и заполнить таблицу. Один раз, с потока окна, до
// того как таблицей воспользуется любой поток. false - ядра нет; error
// получает причину для журнала.
bool loadCore(QString *error);
bool coreLoaded();

// Таблица. Только после удачного loadCore().
const CoreApi &core();

// Буфер ядра (или null) -> копия; буфер освобождается wa_free.
QByteArray takeBuffer(char *buffer, int length);

// wa_last_error() этого потока.
QString coreError();

// «WaCore 0.1.0 (BaileysCPP)» - или пусто, если ядро не загружено.
QString coreVersion();

} // namespace wa
