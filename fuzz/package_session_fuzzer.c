#include "keelson/keelson.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;

    kmrp_options_init(&opt);
    s = kmrp_session_create(&opt);
    if (!s)
        return 0;

    st = kmrp_open_memory(s, data, size);
    if (st == KMRP_OK) {
        (void)kmrp_build_index(s);
        (void)kmrp_validate(s);
        (void)kmrp_close(s);
    }

    kmrp_session_destroy(s);
    return 0;
}
