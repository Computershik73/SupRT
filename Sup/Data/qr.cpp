#include "Data/qr.h"

#include "qr/qrcodegen.h"

namespace sup { namespace data {

bool encodeQr(const std::string &text, QrModules *out)
{
    std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_MAX), code(qrcodegen_BUFFER_LEN_MAX);
    if (!qrcodegen_encodeText(text.c_str(), &temp[0], &code[0], qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return false;
    const int size = qrcodegen_getSize(&code[0]);
    out->size = size;
    out->dark.resize(static_cast<size_t>(size) * size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            out->dark[static_cast<size_t>(y) * size + x] = qrcodegen_getModule(&code[0], x, y) ? 1 : 0;
    return true;
}

void rasterizeQr(const QrModules &q, int targetPx, int quietModules, std::vector<uint32_t> *bgra, int *sidePx)
{
    const int modules = q.size + 2 * quietModules;
    int unit = modules > 0 ? targetPx / modules : 1;
    if (unit < 1)
        unit = 1;
    const int side = unit * modules;
    bgra->assign(static_cast<size_t>(side) * side, 0xFFFFFFFFu);
    for (int y = 0; y < q.size; ++y)
        for (int x = 0; x < q.size; ++x)
        {
            if (!q.dark[static_cast<size_t>(y) * q.size + x])
                continue;
            const int top = (y + quietModules) * unit, left = (x + quietModules) * unit;
            for (int py = top; py < top + unit; ++py)
                for (int px = left; px < left + unit; ++px)
                    (*bgra)[static_cast<size_t>(py) * side + px] = 0xFF000000u;
        }
    *sidePx = side;
}

}} // namespace sup::data
