#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>
#include <string.h>

int test_export(void)
{
    kmrp_fixture_buf pkg;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_export_buf *buf;
    kmrp_status st;
    int rc = 0;

    if (kmrp_fixture_build(&pkg, 6, 2, 2, 2, 0, 0, 1, 0, 11) != 0)
        return 1;

    kmrp_options_init(&opt);
    opt.flags |= KMRP_OPT_F_PIN_HOT;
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

    (void)kmrp_warm_rec_cache(s);
    buf = kmrp_export_buf_create();
    if (!buf) {
        rc = 1;
        goto out;
    }

    st = kmrp_export_summary(s, buf);
    if (st != KMRP_OK || kmrp_export_buf_size(buf) == 0)
        rc = 1;

    kmrp_export_buf_clear(buf);
    st = kmrp_export_worklog_table(s, buf);
    if (st != KMRP_OK || kmrp_export_buf_size(buf) < 8)
        rc = 1;

    kmrp_export_buf_clear(buf);
    st = kmrp_export_package(s, buf);
    if (st != KMRP_OK || kmrp_export_buf_size(buf) < KMRP_HEADER_SIZE)
        rc = 1;

    kmrp_export_buf_destroy(buf);

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    return rc;
}
