#pragma once

// LovitWebP.dll и LovitLottie.dll - разбор WebP (стикеры, их превью) и
// отрисовка Lottie (движущиеся стикеры), взятые из Lovit-WP (native/
// LovitWebP, native/LovitLottie). Здесь - их таблицы функций.
//
// Почему таблица, загружаемая по первой надобности, а не импорт-библиотека:
// так же было в C# (DllImport грузит лениво). Не загрузилась библиотека
// (нет в пакете, не нашёлся её импорт на этом телефоне) - стикеры остаются
// превью, а приложение живёт; связанная напрямую DLL закрыла бы его на
// заставке. LoadPackagedLibrary - из корня пакета; на столе (тесты) -
// LoadLibraryW рядом с тестом.
//
// Звать можно с любого потока: загрузка - один раз и под замком, дальше
// таблица только читается. Состояние - на уровне модуля, а не статическими
// переменными функций: MSVC 2013 не делает их потокобезопасными.
//
// Типы - ровно как в lovit_webp.h и lovit_lottie.cpp (cdecl, простой C).
// Пиксели обеих библиотек - BGRA с домноженной прозрачностью, то есть
// ровно то, что ждёт WriteableBitmap.

namespace wa { namespace media {

struct WebPApi {
    int (__cdecl *isWebP)(const unsigned char *data, int size);
    int (__cdecl *size)(const unsigned char *data, int size, int *width, int *height);
    unsigned char *(__cdecl *decodeScaled)(const unsigned char *data, int size, int maxSide,
                                           int *width, int *height);
    void (__cdecl *freePixels)(unsigned char *pixels);
    int (__cdecl *isAnimated)(const unsigned char *data, int size);
    void *(__cdecl *animOpen)(const unsigned char *data, int size, int maxSide,
                              int *width, int *height, int *frames, int *loops);
    // Сколько мс держать кадр; 0 - кадры кончились; -1 - отказ.
    int (__cdecl *animNext)(void *handle, unsigned char *buffer);
    void (__cdecl *animReset)(void *handle);
    void (__cdecl *animClose)(void *handle);
};

struct LottieApi {
    // json - строка с нулём на конце; key - для запаса разобранных сцен.
    void *(__cdecl *open)(const char *json, const char *key);
    int (__cdecl *frames)(void *handle);
    // Кадров в секунду, умноженное на сто.
    int (__cdecl *rate)(void *handle);
    // 1 - нарисовано; 0 - отказ (в том числе пойманный аппаратный сбой).
    int (__cdecl *render)(void *handle, int frame, unsigned char *buffer, int width, int height);
    // Код последнего аппаратного сбоя (0xC0000005 ...), 0 - не было.
    unsigned long (__cdecl *fault)();
    void (__cdecl *close)(void *handle);
};

// Таблица или nullptr, если библиотеки нет (причина - в журнале, один раз).
const WebPApi *webpApi();
const LottieApi *lottieApi();

}} // namespace wa::media
