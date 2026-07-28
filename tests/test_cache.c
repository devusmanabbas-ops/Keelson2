#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>

int test_cache(void)
{
    kmrp_fixture_buf pkg;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    kmrp_cursor *c;
    kmrp_rec_view view;
    int rc = 0;
    uint32_t n = 0;

    if (kmrp_fixture_build(&pkg, 8, 4, 4, 4, 1, 1, 1, 0, 99) != 0)
        return 1;

    kmrp_options_init(&opt);
    opt.page_cache_pages = 4;
    opt.page_size = 256;
    s = kmrp_session_create(&opt);
    if (!s) {
        kmrp_fixture_buf_free(&pkg);
        return 1;
    }

    st = kmrp_open_memory(s, pkg.data, pkg.len);
    if (st != KMRP_OK) {
        rc = 1;
        goto out;
    }

    st = kmrp_force_cache_pressure(s, 3);
    if (st != KMRP_OK && st != KMRP_ERR_FULL) {
        fprintf(stderr, "pressure: %s\n", kmrp_status_string(st));
        rc = 1;
    }

    c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
    while (c && kmrp_cursor_next(c, &view) == KMRP_OK) {
        if (!view.data) {
            rc = 1;
            break;
        }
        n++;
    }
    kmrp_cursor_close(c);
    if (n != kmrp_worklog_count(s))
        rc = 1;

    st = kmrp_warm_rec_cache(s);
    if (st != KMRP_OK)
        rc = 1;

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    return rc;
}
