#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>
#include <string.h>

int test_parse(void)
{
    kmrp_fixture_buf pkg;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    int rc = 0;

    if (kmrp_fixture_build(&pkg, 4, 2, 2, 3, 1, 1, 1, 0, 42) != 0)
        return 1;

    kmrp_options_init(&opt);
    s = kmrp_session_create(&opt);
    if (!s) {
        kmrp_fixture_buf_free(&pkg);
        return 1;
    }

    st = kmrp_open_memory(s, pkg.data, pkg.len);
    if (st != KMRP_OK) {
        const kmrp_diag *d = kmrp_last_diag(s);
        fprintf(stderr, "parse open: %s %s\n", kmrp_status_string(st),
                d ? d->message : "");
        rc = 1;
        goto out;
    }

    if (kmrp_worklog_count(s) != 4u || kmrp_fault_count(s) != 2u ||
        kmrp_part_count(s) != 2u || kmrp_string_count(s) < 8u) {
        fprintf(stderr, "unexpected counts wl=%u f=%u p=%u s=%u\n",
                kmrp_worklog_count(s), kmrp_fault_count(s), kmrp_part_count(s),
                kmrp_string_count(s));
        rc = 1;
    }

    /* Malformed: bad magic */
    {
        uint8_t bad[16];
        memset(bad, 0, sizeof(bad));
        st = kmrp_open_memory(s, bad, sizeof(bad));
        if (st == KMRP_OK)
            rc = 1;
    }

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    return rc;
}
