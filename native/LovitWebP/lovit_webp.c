/*
 * lovit_webp.c — разбор картинок WebP.
 *
 * Зачем. CDN мессенджера MAX отдаёт изображения только в WebP: и аватарки,
 * и фотографии, и стикеры. Windows Phone 8.1 этот формат не знает вовсе —
 * ни BitmapDecoder, ни BitmapImage его не открывают, и без своего разбора
 * в приложении не видно ни одного лица.
 *
 * Взято из Lovit-WP (native/LovitWebP) для клиента WhatsApp; здесь же
 * добавлены движущиеся WebP (стикеры WhatsApp) — в конце файла.
 *
 * Отдаём пиксели в BGRA с домноженной прозрачностью: ровно в таком виде их
 * ждёт WriteableBitmap, и перекладывать их потом в C# было бы лишней работой
 * над каждой картинкой.
 */

#include <stdlib.h>
#include <string.h>

#include "webp/decode.h"
#include "webp/demux.h"

#include "lovit_webp.h"

int __cdecl lovit_webp_is_webp(const unsigned char *data, int size)
{
    if (data == NULL || size < 12) return 0;

    return data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F'
        && data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P';
}

int __cdecl lovit_webp_size(const unsigned char *data, int size, int *width, int *height)
{
    if (!lovit_webp_is_webp(data, size)) return 0;
    return WebPGetInfo(data, (size_t)size, width, height);
}

unsigned char * __cdecl lovit_webp_decode(const unsigned char *data, int size,
                                          int *width, int *height)
{
    uint8_t *pixels;
    int w = 0;
    int h = 0;
    int count;
    int i;

    if (width != NULL) *width = 0;
    if (height != NULL) *height = 0;

    if (!lovit_webp_is_webp(data, size)) return NULL;

    pixels = WebPDecodeBGRA(data, (size_t)size, &w, &h);
    if (pixels == NULL || w <= 0 || h <= 0) {
        if (pixels != NULL) WebPFree(pixels);
        return NULL;
    }

    /*
     * Прозрачность домножается здесь же. WriteableBitmap считает пиксели уже
     * домноженными, и полупрозрачные края стикеров без этого светятся белым
     * ореолом — заметнее всего на тёмной теме.
     */
    count = w * h;
    for (i = 0; i < count; i++) {
        uint8_t *pixel = pixels + i * 4;
        unsigned int alpha = pixel[3];

        if (alpha == 255) continue;

        pixel[0] = (uint8_t)((pixel[0] * alpha + 127) / 255);
        pixel[1] = (uint8_t)((pixel[1] * alpha + 127) / 255);
        pixel[2] = (uint8_t)((pixel[2] * alpha + 127) / 255);
    }

    if (width != NULL) *width = w;
    if (height != NULL) *height = h;

    return pixels;
}

/*
 * Разбор сразу в нужный размер.
 *
 * Зачем отдельно от lovit_webp_decode. CDN отдаёт аватарку в полторы тысячи
 * точек, а показывается она квадратиком в семьдесят две. Развернуть её
 * целиком — это восемь мегабайт в памяти и сотня миллисекунд работы на
 * каждую; сорок чатов складывались в секунды ожидания и в расход, за который
 * телефон закрывал приложение.
 *
 * Здесь этого не происходит вовсе: libwebp умеет уменьшать по ходу разбора,
 * и полной картинки не существует ни мгновения. Уменьшение при этом честное,
 * с усреднением, а не выбрасыванием точек.
 *
 * max_side — предел по большей стороне; ноль или размер меньше предела
 * означают «как есть».
 */
unsigned char * __cdecl lovit_webp_decode_scaled(const unsigned char *data, int size,
                                                 int max_side, int *width, int *height)
{
    WebPDecoderConfig config;
    uint8_t *pixels;
    size_t stride;
    size_t total;
    int w;
    int h;
    int side;

    if (width != NULL) *width = 0;
    if (height != NULL) *height = 0;

    if (!lovit_webp_is_webp(data, size)) return NULL;
    if (!WebPInitDecoderConfig(&config)) return NULL;

    if (WebPGetFeatures(data, (size_t)size, &config.input) != VP8_STATUS_OK) return NULL;

    w = config.input.width;
    h = config.input.height;
    if (w <= 0 || h <= 0) return NULL;

    side = (w > h) ? w : h;

    if (max_side > 0 && side > max_side) {
        /* Пропорции сохраняем; сторона меньше единицы не бывает. */
        if (w >= h) {
            h = (int)(((long long)h * max_side + w / 2) / w);
            w = max_side;
        } else {
            w = (int)(((long long)w * max_side + h / 2) / h);
            h = max_side;
        }

        if (w < 1) w = 1;
        if (h < 1) h = 1;

        config.options.use_scaling = 1;
        config.options.scaled_width = w;
        config.options.scaled_height = h;
    }

    stride = (size_t)w * 4;
    total = stride * (size_t)h;

    /*
     * Обычный malloc: WebPFree в этой версии библиотеки — это и есть free,
     * так что освобождение через lovit_webp_free остаётся верным. WebPMalloc
     * здесь ещё нет, он появился позже.
     */
    pixels = (uint8_t *)malloc(total);
    if (pixels == NULL) return NULL;

    /*
     * MODE_bgrA — сразу BGRA с домноженной прозрачностью, в том виде, в
     * каком её ждёт WriteableBitmap. Домножать вручную, как в разборе
     * целиком, здесь уже не нужно.
     */
    config.output.colorspace = MODE_bgrA;
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = pixels;
    config.output.u.RGBA.stride = (int)stride;
    config.output.u.RGBA.size = total;

    if (WebPDecode(data, (size_t)size, &config) != VP8_STATUS_OK) {
        WebPFree(pixels);
        return NULL;
    }

    if (width != NULL) *width = w;
    if (height != NULL) *height = h;

    return pixels;
}

void __cdecl lovit_webp_free(unsigned char *pixels)
{
    /* Своим free() освобождать нельзя: libwebp выделяет распределителем. */
    if (pixels != NULL) WebPFree(pixels);
}

/* ------------------------------------------------------------------ */
/* Движущиеся WebP                                                     */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *data;           /* своя копия файла: декодер читает из неё */
    WebPAnimDecoder *decoder;
    int canvas_width;
    int canvas_height;
    int width;               /* после уменьшения */
    int height;
    int last_timestamp;
} lovit_anim;

int __cdecl lovit_webp_is_animated(const unsigned char *data, int size)
{
    WebPBitstreamFeatures features;

    if (!lovit_webp_is_webp(data, size)) return 0;
    if (WebPGetFeatures(data, (size_t)size, &features) != VP8_STATUS_OK) return 0;
    return features.has_animation ? 1 : 0;
}

void * __cdecl lovit_webp_anim_open(const unsigned char *data, int size, int max_side,
                                    int *width, int *height, int *frames, int *loops)
{
    WebPAnimDecoderOptions options;
    WebPAnimInfo info;
    WebPData input;
    lovit_anim *anim;
    int w;
    int h;

    if (width != NULL) *width = 0;
    if (height != NULL) *height = 0;
    if (frames != NULL) *frames = 0;
    if (loops != NULL) *loops = 0;

    if (!lovit_webp_is_webp(data, size)) return NULL;
    if (!WebPAnimDecoderOptionsInit(&options)) return NULL;

    /* Сразу в том виде, какой ждёт WriteableBitmap. */
    options.color_mode = MODE_bgrA;
    options.use_threads = 0;

    anim = (lovit_anim *)calloc(1, sizeof(lovit_anim));
    if (anim == NULL) return NULL;

    anim->data = (uint8_t *)malloc((size_t)size);
    if (anim->data == NULL) {
        free(anim);
        return NULL;
    }
    memcpy(anim->data, data, (size_t)size);

    input.bytes = anim->data;
    input.size = (size_t)size;

    anim->decoder = WebPAnimDecoderNew(&input, &options);
    if (anim->decoder == NULL || !WebPAnimDecoderGetInfo(anim->decoder, &info)) {
        if (anim->decoder != NULL) WebPAnimDecoderDelete(anim->decoder);
        free(anim->data);
        free(anim);
        return NULL;
    }

    anim->canvas_width = (int)info.canvas_width;
    anim->canvas_height = (int)info.canvas_height;

    /* Уменьшение — тем же правилом, что и у неподвижных картинок. */
    w = anim->canvas_width;
    h = anim->canvas_height;
    if (max_side > 0 && (w > max_side || h > max_side)) {
        if (w >= h) {
            h = (int)(((long long)h * max_side + w / 2) / w);
            w = max_side;
        } else {
            w = (int)(((long long)w * max_side + h / 2) / h);
            h = max_side;
        }
        if (w < 1) w = 1;
        if (h < 1) h = 1;
    }
    anim->width = w;
    anim->height = h;

    if (width != NULL) *width = w;
    if (height != NULL) *height = h;
    if (frames != NULL) *frames = (int)info.frame_count;
    if (loops != NULL) *loops = (int)info.loop_count;

    return anim;
}

/* Уменьшение с усреднением: каждая точка результата — среднее прямоугольника
 * исходных. Кадр стикера 512×512 в пузыре занимает меньше двухсот точек. */
static void scale_down(const uint8_t *src, int sw, int sh, uint8_t *dst, int dw, int dh)
{
    int x;
    int y;

    for (y = 0; y < dh; y++) {
        int y0 = (int)((long long)y * sh / dh);
        int y1 = (int)((long long)(y + 1) * sh / dh);
        if (y1 <= y0) y1 = y0 + 1;

        for (x = 0; x < dw; x++) {
            int x0 = (int)((long long)x * sw / dw);
            int x1 = (int)((long long)(x + 1) * sw / dw);
            unsigned int sum[4] = { 0, 0, 0, 0 };
            unsigned int count;
            int yy;
            int xx;
            uint8_t *out = dst + ((size_t)y * dw + x) * 4;

            if (x1 <= x0) x1 = x0 + 1;
            count = (unsigned int)((x1 - x0) * (y1 - y0));

            for (yy = y0; yy < y1; yy++) {
                const uint8_t *row = src + ((size_t)yy * sw + x0) * 4;
                for (xx = x0; xx < x1; xx++) {
                    sum[0] += row[0];
                    sum[1] += row[1];
                    sum[2] += row[2];
                    sum[3] += row[3];
                    row += 4;
                }
            }

            out[0] = (uint8_t)(sum[0] / count);
            out[1] = (uint8_t)(sum[1] / count);
            out[2] = (uint8_t)(sum[2] / count);
            out[3] = (uint8_t)(sum[3] / count);
        }
    }
}

int __cdecl lovit_webp_anim_next(void *handle, unsigned char *buffer)
{
    lovit_anim *anim = (lovit_anim *)handle;
    uint8_t *frame = NULL;
    int timestamp = 0;
    int duration;

    if (anim == NULL || buffer == NULL) return -1;
    if (!WebPAnimDecoderHasMoreFrames(anim->decoder)) return 0;
    if (!WebPAnimDecoderGetNext(anim->decoder, &frame, &timestamp)) return -1;

    if (anim->width == anim->canvas_width && anim->height == anim->canvas_height) {
        memcpy(buffer, frame, (size_t)anim->width * anim->height * 4);
    } else {
        scale_down(frame, anim->canvas_width, anim->canvas_height, buffer, anim->width, anim->height);
    }

    /* timestamp — конец кадра от начала движения; длительность — разница. */
    duration = timestamp - anim->last_timestamp;
    anim->last_timestamp = timestamp;
    return duration > 0 ? duration : 100;
}

void __cdecl lovit_webp_anim_reset(void *handle)
{
    lovit_anim *anim = (lovit_anim *)handle;
    if (anim == NULL) return;
    WebPAnimDecoderReset(anim->decoder);
    anim->last_timestamp = 0;
}

void __cdecl lovit_webp_anim_close(void *handle)
{
    lovit_anim *anim = (lovit_anim *)handle;
    if (anim == NULL) return;
    WebPAnimDecoderDelete(anim->decoder);
    free(anim->data);
    free(anim);
}
