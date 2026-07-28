#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>

int test_validate(void)
{
    kmrp_fixture_buf pkg;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    int rc = 0;

    if (kmrp_fixture_build(&pkg, 5, 3, 3, 4, 1, 0, 1, 0, 7) != 0)
        return 1;

    kmrp_options_init(&opt);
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

    st = kmrp_resolve_xrefs(s);
    if (st != KMRP_OK) {
        fprintf(stderr, "xref: %s\n", kmrp_status_string(st));
        rc = 1;
    }

    st = kmrp_validate(s);
    if (st != KMRP_OK) {
        const kmrp_diag *d = kmrp_last_diag(s);
        fprintf(stderr, "validate: %s %s\n", kmrp_status_string(st),
                d ? d->message : "");
        /* warnings may still return OK; hard errors fail */
        if (st == KMRP_ERR_VALIDATE || st == KMRP_ERR_XREF)
            rc = 1;
    }

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    return rc;
}
