#pragma once

// Поддельное ядро для тестов на столе: WaCore.dll с тем же C API
// (native/WaCore/include/wa_core.h), но без сети, без SQLite и без
// BaileysCPP - плюс функции управления fake_*, которыми тест говорит, что
// ядро «ответит» и какие события «пришлют».
//
// Почему DLL, а не таблица функций, подменённая в коде. core/wa/coreapi
// грузит ядро сам (LoadLibraryW на столе, LoadPackagedLibrary в пакете) и
// таблицу наружу не отдаёт - и не должен: это часть приложения, общая с
// другими. DLL с именем WaCore.dll рядом с тестом проходит тот же путь, что
// настоящее ядро в пакете: загрузка, GetProcAddress всех 48 функций, проверка
// недостающих. Тест линкуется с её библиотекой импорта (ради fake_*), так что
// к вызову loadCore() модуль уже в процессе и LoadLibraryW вернёт его же.
//
// Ответы - правилами: функция, подстрока аргументов (пусто - любые) и ответ
// (буфер или число) либо ошибка для wa_last_error(). Последнее подходящее
// правило главнее; без правил - разумное «пусто» (список чатов - "[]",
// аватарки нет - ""). Каждый вызов, кроме wa_next_event и памяти,
// записывается: тест проверяет, что ушло в ядро (JSON запросов).
//
// События - очередь: fake_push_event кладёт, wa_next_event отдаёт. Ожидание
// внутри - не дольше 50 мс, сколько бы ни просили: насос приложения
// проверяет просьбу остановиться между вызовами, и тесты не ждут по секунде
// на каждом уничтожении клиента. fake_hold_events придерживает очередь,
// чтобы сотни событий ушли в насос разом (проверка пачек по 200).
//
// fake_hold(fn) задерживает вызовы функции, пока её не отпустят, - так
// проверяется порядок ответов (поиск, набранный быстрее ответа ядра).
//
// Всё потокобезопасно: функции ядра зовутся с рабочих потоков приложения.
//
// wa_download_media_ex (действия) - та же wa_download_media с флагами: её
// вызовы, правила и задержки - под именем wa_download_media, а флаги
// записываются ещё и под wa_download_media_ex ("chat\tid\tflags").

#ifdef WACORE_BUILD
#define FAKE_API __declspec(dllexport)
#else
#define FAKE_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Забыть всё: правила, события, вызовы, задержки, ошибку создания.
FAKE_API void fake_reset(void);

// Байт «вложения» по смещению: wa_stream_read заполняет буфер этим узором.
FAKE_API unsigned char fake_stream_byte(long long at);

// wa_client_is_registered.
FAKE_API void fake_set_registered(int registered);
// Не NULL - wa_client_create вернёт NULL с этой ошибкой.
FAKE_API void fake_set_create_error(const char *error);

// Ответ функции, отдающей буфер: answer - его содержимое ("" - пустой буфер).
FAKE_API void fake_answer(const char *fn, const char *match, const char *answer);
// Ответ функции, отдающей число.
FAKE_API void fake_answer_int(const char *fn, const char *match, int value);
// Неудача: NULL / -1 и error в wa_last_error().
FAKE_API void fake_fail(const char *fn, const char *match, const char *error);

// Событие в очередь wa_next_event (JSON одной строкой).
FAKE_API void fake_push_event(const char *json);
// Не отдавать события, пока не отпустят (1 - держать, 0 - отпустить).
FAKE_API void fake_hold_events(int hold);
FAKE_API int fake_pending_events(void);

// Вызовы fn ждут, пока hold не станет 0 (не дольше 10 с).
FAKE_API void fake_hold(const char *fn, int hold);
// Сколько вызовов fn уже начато и ждёт в fake_hold.
FAKE_API int fake_held_calls(const char *fn);

// Сколько раз звали fn (NULL - всего).
FAKE_API int fake_call_count(const char *fn);
// Аргументы каждого вызова fn, по строке на вызов, аргументы через \t.
// Буфер освобождается wa_free.
FAKE_API char *fake_calls(const char *fn, int *len);
FAKE_API void fake_clear_calls(void);

#ifdef __cplusplus
}
#endif
