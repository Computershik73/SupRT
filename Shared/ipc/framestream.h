// FrameStream (plan 2026-10-27-background-daemon-skeleton, task 2): собирает
// кадры из потока байт именованного канала. Формат на проводе:
// [u32 length little-endian][payload]. Кадр = payload БЕЗ префикса длины -
// те же кадры Shared/wire, что ходят через C ABI (дизайн §3, §14).
//
// Чистый C++ (без WinRT/Win32): компилируется и приложением (MSVC 2013, C++11),
// и демоном (llvm-mingw), и host-тестами - как Shared/wire. Держит состояние
// между feed(): граница чтения канала может разрезать и длину, и payload.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace sup {
namespace ipc {

class FrameStream {
public:
    // Накопить сырые байты; на каждый собранный кадр вызвать onFrame.
    void feed(const unsigned char *data, std::size_t len);

    // Вызывается по разу на кадр, по порядку.
    std::function<void(const std::string &frame)> onFrame;

    // Обернуть кадр для отправки: [u32 length LE][frame].
    static std::string wrap(const std::string &frame);

    // Несуразная длина (> kMaxFrame) считается порчей потока: кадры больше не
    // собираются, ok() становится false.
    static const std::uint32_t kMaxFrame = 8u * 1024u * 1024u;
    bool ok() const;

private:
    std::string _buf;
    bool _ok;

public:
    FrameStream() : _ok(true) {}
};

} // namespace ipc
} // namespace sup
