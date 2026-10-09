#pragma once

// Стикеры на экране (Ui/StickerPlayer.cs и ShowStickerAsync из
// Ui/MessageBubble.cs C#-приложения).
//
// open() - файл стикера в то, что показать вместо превью:
//   * движение включено (настройка animateStickers) и стикер движется -
//     источник кадров из core/media/stickeranim (движущийся WebP или Lottie)
//     и его поверхность WriteableBitmap 160×160: одна на всё время, кадр
//     перезаписывает её (StickerClip);
//   * иначе неподвижный WebP - картинкой в размер (LovitWebP); Lottie без
//     движения остаётся превью из сообщения;
//   * не вышло - тоже превью (пусто в ответе).
// Файл читается на потоке окна асинхронно (FileIO), а разбор - на рабочем
// потоке: открыть сцену Lottie - это разобрать JSON в сотни килобайт, и
// прокрутка списка от этого дёргалась бы. Открытия - по одному, в очереди:
// список чата открывает десяток стикеров разом, и все сразу - это всплеск
// памяти (правило ImageLoader).
//
// Один таймер на 33 мс на все движущиеся стикеры экрана: каждая анимация
// сама знает, пришло ли время её кадра (WebP - по длительностям из файла,
// Lottie - по частоте сцены), таймер лишь будит их. Когда двигаться нечему,
// он стоит. Время - монотонные часы (QElapsedTimer): перевод системных часов
// не замораживает движение. Сорвалась отрисовка - стикер останавливается на
// последнем кадре.
//
// Останавливает пузырь (перестройка, переиспользование контейнера, Unloaded)
// и страница чата при уходе (stopAll). Остановленный освобождается сразу.
//
// Только поток окна.

#include <QtCore/QString>

#include <functional>
#include <memory>

#include "media/stickeranim.h"

namespace WhatsApp {

struct StickerClip {
    std::unique_ptr<wa::media::StickerFrames> frames;
    Windows::UI::Xaml::Media::Imaging::WriteableBitmap ^bitmap;
    bool playing;

    StickerClip() : playing(false) {}
};

typedef std::shared_ptr<StickerClip> StickerHandle;

class StickerPlayer
{
public:
    enum { kTickMs = 33, kSide = 160 };

    // picture - что показать (у движущегося - его поверхность), nullptr - не
    // вышло, пусть остаётся превью; clip - если движется (запустить - play).
    typedef std::function<void (Windows::UI::Xaml::Media::ImageSource ^picture, const StickerHandle &clip)> Opened;

    // Открыть скачанный файл стикера; key - id сообщения (запас сцен rlottie).
    static void open(const QString &path, bool lottie, const QString &key, bool animate, const Opened &done);

    static void play(const StickerHandle &clip);
    // Остановить и освободить.
    static void stop(const StickerHandle &clip);
    // Уход со страницы: всё останавливается и освобождается.
    static void stopAll();
    static int playingCount();
};

} // namespace WhatsApp
