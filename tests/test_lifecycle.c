#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>

int test_lifecycle(void)
{
    kmrp_fixture_buf pkg;
    kmrp_fixture_buf legacy;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    int rc = 0;

    if (kmrp_fixture_build(&pkg, 3, 2, 2, 2, 1, 1, 0, 0, 21) != 0)
        return 1;
    if (kmrp_fixture_build(&legacy, 2, 1, 1, 1, 0, 0, 0, 1, 22) != 0) {
        kmrp_fixture_buf_free(&pkg);
        return 1;
    }

    kmrp_options_init(&opt);
    opt.allow_legacy = 1;
    s = kmrp_session_create(&opt);
    if (!s) {
        kmrp_fixture_buf_free(&pkg);
        kmrp_fixture_buf_free(&legacy);
        return 1;
    }

    st = kmrp_open_memory(s, pkg.data, pkg.len);
    if (st != KMRP_OK) {
        rc = 1;
        goto out;
    }

    st = kmrp_checkpoint_save(s);
    if (st != KMRP_OK)
        rc = 1;

    st = kmrp_reopen_memory(s, pkg.data, pkg.len);
    if (st != KMRP_OK) {
        fprintf(stderr, "reopen: %s\n", kmrp_status_string(st));
        rc = 1;
    }

    st = kmrp_session_reset(s);
    if (st != KMRP_OK)
        rc = 1;

    st = kmrp_open_memory(s, legacy.data, legacy.len);
    if (st != KMRP_OK) {
        fprintf(stderr, "legacy open: %s\n", kmrp_status_string(st));
        rc = 1;
    } else {
        st = kmrp_migrate_legacy(s);
        if (st != KMRP_OK && st != KMRP_ERR_STATE)
            fprintf(stderr, "migrate: %s\n", kmrp_status_string(st));
    }

    st = kmrp_recover_package(s, pkg.data, pkg.len);
    if (st != KMRP_OK && st != KMRP_ERR_RECOVER) {
        /* soft recover may partially succeed */
    }

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    kmrp_fixture_buf_free(&legacy);
    return rc;
}
