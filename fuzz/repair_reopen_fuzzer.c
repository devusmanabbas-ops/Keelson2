#include "keelson/keelson.h"

#include <stddef.h>
#include <stdint.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_export_buf *buf;
    kmrp_status st;
    int opened = 0;

    kmrp_options_init(&opt);
    opt.allow_legacy = 1;
    opt.flags |= KMRP_OPT_F_RECOVER_SOFT;

    s = kmrp_session_create(&opt);
    if (!s)
        return 0;

    st = kmrp_open_memory(s, data, size);
    if (st == KMRP_OK) {
        opened = 1;
        (void)kmrp_checkpoint_save(s);
        (void)kmrp_close(s);
        opened = 0;

        st = kmrp_reopen_memory(s, data, size);
        if (st == KMRP_OK) {
            opened = 1;
            (void)kmrp_migrate_legacy(s);
        } else {
            st = kmrp_recover_package(s, data, size);
            if (st == KMRP_OK)
                opened = 1;
        }
    } else {
        st = kmrp_recover_package(s, data, size);
        if (st == KMRP_OK) {
            opened = 1;
            (void)kmrp_migrate_legacy(s);
        }
    }

    if (opened) {
        buf = kmrp_export_buf_create();
        if (buf) {
            (void)kmrp_export_summary(s, buf);
            kmrp_export_buf_destroy(buf);
        }
    }

    kmrp_session_destroy(s);
    return 0;
}
