#include "keelson/keelson.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_export_buf *buf;
    const uint8_t *pkg = data;
    size_t pkg_len = size;
    const uint8_t *ext = NULL;
    size_t ext_len = 0;
    uint32_t passes;

    if (size == 0u)
        return 0;

    /* When input is large enough, treat a trailing slice as an extension blob. */
    if (size >= 64u) {
        size_t take = 28u + ((size_t)data[size - 1u] % 96u);
        if (take > 0u && take < size / 2u) {
            pkg_len = size - take;
            ext = data + pkg_len;
            ext_len = take;
        }
    }

    kmrp_options_init(&opt);
    opt.slab_initial_bytes = 1024u;
    opt.flags |= KMRP_OPT_F_PIN_HOT;

    s = kmrp_session_create(&opt);
    if (!s)
        return 0;

    if (kmrp_open_memory(s, pkg, pkg_len) != KMRP_OK) {
        kmrp_session_destroy(s);
        return 0;
    }

    (void)kmrp_warm_rec_cache(s);

    passes = 1u;
    if (size > 1u)
        passes = 1u + ((uint32_t)data[size - 2u] % 6u);
    (void)kmrp_force_cache_pressure(s, passes);

    if (ext && ext_len > 0u)
        (void)kmrp_ingest_extension(s, ext, ext_len);

    buf = kmrp_export_buf_create();
    if (buf) {
        (void)kmrp_export_summary(s, buf);
        kmrp_export_buf_clear(buf);
        (void)kmrp_export_worklog_table(s, buf);
        kmrp_export_buf_clear(buf);
        (void)kmrp_export_package(s, buf);
        kmrp_export_buf_destroy(buf);
    }

    kmrp_session_destroy(s);
    return 0;
}
