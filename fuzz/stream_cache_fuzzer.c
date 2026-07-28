#include "keelson/keelson.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_cursor *c;
    kmrp_rec_view view;
    uint32_t passes;

    kmrp_options_init(&opt);
    opt.page_cache_pages = 4u;
    opt.page_size = 256u;
    opt.rec_cache_slots = 16u;

    s = kmrp_session_create(&opt);
    if (!s)
        return 0;

    if (kmrp_open_memory(s, data, size) != KMRP_OK) {
        kmrp_session_destroy(s);
        return 0;
    }

    passes = 1u;
    if (size > 0u)
        passes = 1u + ((uint32_t)data[size - 1u] % 8u);

    (void)kmrp_force_cache_pressure(s, passes);

    c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
    while (c && kmrp_cursor_next(c, &view) == KMRP_OK)
        (void)view;
    kmrp_cursor_close(c);

    c = kmrp_cursor_open(s, KMRP_REC_FAULT);
    while (c && kmrp_cursor_next(c, &view) == KMRP_OK)
        (void)view;
    kmrp_cursor_close(c);

    (void)kmrp_warm_rec_cache(s);

    kmrp_session_destroy(s);
    return 0;
}
