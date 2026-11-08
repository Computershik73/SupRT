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
#include <exception>
#include <filesystem>
#include <memory>
#include <new>
#include <string>

#include "host/corehost.h"
#include "sup_core.h"

struct sup_core {
    std::unique_ptr<sup::host::CoreHost> host;
};

namespace {
std::atomic<bool> g_open(false);  // a core is open in this process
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

}  // extern "C"
