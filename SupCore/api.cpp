// The exports of SupCore.dll (Shared/sup_core.h). Each catches everything:
// nothing C++ - no exception, no type, no allocation - crosses the DLL; a
// failure is a code.
//
// One core per process: two would open one sup.db with two writers (and share
// paths, log and baileys' process-wide state). Sup's daemon held a lock file
// for this; in-process a flag does - a second sup_core_open is SUP_E_STATE
// until the first core is closed.

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <new>
#include <string>

#include "chat/sticker.h"
#include "chat/voicenote.h"
#include "host/corehost.h"
#include "paths.h"
#include "sup_core.h"
#include "utils/http.h"

struct sup_core {
    std::unique_ptr<sup::host::CoreHost> host;
};

namespace {
std::atomic<bool> g_open(false);  // a core is open in this process

bool readAll(const wchar_t *path, sup::voice::Bytes *out)
{
    FILE *f = ::_wfopen(path, L"rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool writeAll(const wchar_t *path, const sup::voice::Bytes &data)
{
    FILE *f = ::_wfopen(path, L"wb");
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}

// The file exports: read, convert, write.
int convertFile(const wchar_t *from, const wchar_t *to,
                 bool (*convert)(const sup::voice::Bytes &, sup::voice::Bytes *, std::string *))
{
    if (!from || !to) return SUP_E_ARG;
    try {
        sup::voice::Bytes in, out;
        if (!readAll(from, &in)) return SUP_E_IO;
        std::string error;
        if (!convert(in, &out, &error)) return SUP_E_INTERNAL;
        return writeAll(to, out) ? SUP_OK : SUP_E_IO;
    } catch (...) {
        return SUP_E_INTERNAL;
    }
}
}

extern "C" {

SUP_API unsigned SUP_CALL sup_core_abi(void)
{
    return SUP_CORE_ABI_VERSION;
}

SUP_API int SUP_CALL sup_core_open(const sup_core_config *config, sup_frame_fn fn, void *ctx,
                                   sup_core **out)
{
    if (!out)
        return SUP_E_ARG;
    *out = nullptr;
    if (!config || !fn || !config->data_dir)
        return SUP_E_ARG;
    if (config->size < offsetof(sup_core_config, media))  // ABI 1's config ends there
        return SUP_E_ABI;
    if (g_open.exchange(true))
        return SUP_E_STATE;
    try {
        sup::host::CoreConfig c;
        c.dataDir = config->data_dir;
        if (config->ca_file)
            c.caFile = config->ca_file;
        if (config->log_categories)
            c.logCategories = config->log_categories;
        if (config->size >= sizeof(sup_core_config)) {
            c.media = config->media;
            c.mediaCtx = config->media_ctx;
        }
        std::error_code ec;
        std::filesystem::create_directories(c.dataDir, ec);
        if (ec) {
            g_open = false;
            return SUP_E_IO;
        }
        auto core = std::make_unique<sup_core>();
        core->host = std::make_unique<sup::host::CoreHost>(std::move(c), fn, ctx);
        std::string error;
        if (!core->host->start(&error)) {
            core.reset();  // stops what start() got going
            g_open = false;
            return SUP_E_IO;
        }
        *out = core.release();
        return SUP_OK;
    } catch (...) {
        g_open = false;
        return SUP_E_INTERNAL;
    }
}

SUP_API int SUP_CALL sup_core_post(sup_core *core, const unsigned char *frame, unsigned len)
{
    if (!core || !frame || len == 0)
        return SUP_E_ARG;
    try {
        return core->host->post(frame, len) ? SUP_OK : SUP_E_STATE;
    } catch (...) {
        return SUP_E_INTERNAL;
    }
}

SUP_API int SUP_CALL sup_core_media_post(sup_core *core, unsigned kind, const char *call_id,
                                         const unsigned char *data, unsigned len, unsigned arg)
{
    if (!core || !call_id)
        return SUP_E_ARG;
    if ((kind == SUP_MEDIA_AUDIO || kind == SUP_MEDIA_VIDEO) && (!data || len == 0))
        return SUP_E_ARG;
    if (kind == SUP_MEDIA_AUDIO && len != 960 * 2)
        return SUP_E_ARG;
    try {
        core->host->postMedia(kind, call_id, data, len, arg);
        return SUP_OK;
    } catch (...) {
        return SUP_E_INTERNAL;
    }
}

SUP_API void SUP_CALL sup_core_close(sup_core *core)
{
    if (!core)
        return;
    try {
        delete core;  // ~CoreHost stops everything, joins every thread
    } catch (...) {
    }
    g_open = false;
}

SUP_API int SUP_CALL sup_voice_encode(const wchar_t *wav_path, const wchar_t *ogg_path)
{
    return convertFile(wav_path, ogg_path, sup::voice::encode);
}

SUP_API int SUP_CALL sup_voice_decode(const wchar_t *ogg_path, const wchar_t *wav_path)
{
    return convertFile(ogg_path, wav_path, sup::voice::decode);
}

SUP_API int SUP_CALL sup_image_webp_to_png(const wchar_t *webp_path, const wchar_t *png_path)
{
    return convertFile(webp_path, png_path, sup::sticker::toPng);
}

SUP_API int SUP_CALL sup_image_png_to_webp(const wchar_t *png_path, const wchar_t *webp_path)
{
    return convertFile(png_path, webp_path, sup::sticker::toWebp);
}

SUP_API int SUP_CALL sup_http_get(const char *url, const char *user_agent, const wchar_t *ca_file,
                                  const wchar_t *out_path)
{
    if (!url || !ca_file || !out_path) return SUP_E_ARG;
    try {
        wa::utils::HttpOptions opts;
        if (user_agent) opts.headers["User-Agent"] = user_agent;
        opts.tlsCaFile = sup::paths::utf8(std::filesystem::path(ca_file));
        opts.timeoutSecs = 20;
        opts.keepAlive = true;  // a map asks one host for many tiles
        const wa::utils::HttpResult r = wa::utils::httpRequest("GET", url, std::string(), opts);
        if (r.status != 200) return SUP_E_IO;
        return writeAll(out_path, sup::voice::Bytes(r.body.begin(), r.body.end())) ? SUP_OK : SUP_E_IO;
    } catch (...) {
        return SUP_E_INTERNAL;
    }
}

}  // extern "C"
