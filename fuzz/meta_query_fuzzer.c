#include "keelson/keelson.h"

#include <stddef.h>
#include <stdint.h>

static uint32_t byte_id(const uint8_t *data, size_t size, size_t off)
{
    if (off >= size)
        return 0u;
    return (uint32_t)data[off];
}

static uint32_t word_id(const uint8_t *data, size_t size, size_t off)
{
    uint32_t v = 0u;
    size_t i;
    for (i = 0; i < 4u && off + i < size; i++)
        v |= ((uint32_t)data[off + i]) << (i * 8u);
    return v;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_rec_view view;
    const char *str;
    size_t slen;
    uint32_t wid;
    uint32_t fid;
    uint32_t pid;
    uint32_t sidx;

    kmrp_options_init(&opt);
    s = kmrp_session_create(&opt);
    if (!s)
        return 0;

    if (kmrp_open_memory(s, data, size) != KMRP_OK) {
        kmrp_session_destroy(s);
        return 0;
    }

    (void)kmrp_resolve_xrefs(s);

    wid = word_id(data, size, 0);
    fid = word_id(data, size, 4);
    pid = word_id(data, size, 8);
    sidx = byte_id(data, size, 12);

    if (wid == 0u)
        wid = 1u;
    if (fid == 0u)
        fid = 100u;
    if (pid == 0u)
        pid = 200u;

    (void)kmrp_lookup_worklog(s, wid, &view);
    (void)kmrp_lookup_fault(s, fid, &view);
    (void)kmrp_lookup_part(s, pid, &view);
    (void)kmrp_get_aircraft(s, &view);
    (void)kmrp_get_meta(s, &view);
    (void)kmrp_string_at(s, sidx, &str, &slen);

    kmrp_session_destroy(s);
    return 0;
}
