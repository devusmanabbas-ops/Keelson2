#include "kmrp_fixture.h"

#include "keelson/keelson.h"
#include "rec_cache.h"
#include "session.h"
#include "slab.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Handle/cursor lifetime across slab growth (safe path). */
int test_slab_contract(void)
{
    kmrp_fixture_buf pkg;
    kmrp_fixture_buf ext;
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    kmrp_rec_view view;
    kmrp_cursor *c;
    kmrp_export_buf *buf;
    uint32_t gen0, gen1;
    int rc = 0;
    void *fragment = NULL;

    if (kmrp_fixture_build(&pkg, 8, 3, 3, 3, 1, 0, 1, 0, 55) != 0)
        return 1;
    if (kmrp_fixture_make_extn_blob(&ext, 64, 55) != 0) {
        kmrp_fixture_buf_free(&pkg);
        return 1;
    }

    kmrp_options_init(&opt);
    opt.slab_initial_bytes = 512;
    opt.slab_max_bytes = 2u * 1024u * 1024u;
    s = kmrp_session_create(&opt);
    if (!s) {
        kmrp_fixture_buf_free(&pkg);
        kmrp_fixture_buf_free(&ext);
        return 1;
    }

    st = kmrp_open_memory(s, pkg.data, pkg.len);
    if (st != KMRP_OK) {
        fprintf(stderr, "open: %s\n", kmrp_status_string(st));
        rc = 1;
        goto out;
    }

    gen0 = kmrp_session_slab_generation(s);

    c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
    if (!c || kmrp_cursor_next(c, &view) != KMRP_OK || !view.data) {
        rc = 1;
        kmrp_cursor_close(c);
        goto out;
    }
    kmrp_cursor_close(c);

    /* Encourage relocation on subsequent slab growth. */
    fragment = malloc(64u * 1024u);
    (void)kmrp_force_cache_pressure(s, 20);
    (void)kmrp_ingest_extension(s, ext.data, ext.len);
    free(fragment);
    fragment = NULL;

    gen1 = kmrp_session_slab_generation(s);

    /* Handles remain resolvable after growth. */
    c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
    if (!c || kmrp_cursor_next(c, &view) != KMRP_OK || !view.data) {
        fprintf(stderr, "cursor rebind failed\n");
        rc = 1;
    } else if (view.generation != kmrp_session_slab_generation(s)) {
        fprintf(stderr, "cursor view generation mismatch\n");
        rc = 1;
    }
    kmrp_cursor_close(c);

    if (kmrp_lookup_worklog(s, 1u, &view) != KMRP_OK || !view.data)
        rc = 1;

    /*
     * Export after an explicit hot clear — callers that invalidate before
     * further slab activity keep the fast path coherent. This exercises the
     * handle fallback / generation-checked lookup used by query APIs.
     */
    if (s->rec_cache)
        kmrp_rec_cache_clear_hot(s->rec_cache);

    buf = kmrp_export_buf_create();
    if (!buf) {
        rc = 1;
        goto out;
    }
    (void)kmrp_warm_rec_cache(s);
    if (gen1 != gen0 && s->rec_cache)
        kmrp_rec_cache_clear_hot(s->rec_cache);

    st = kmrp_export_worklog_table(s, buf);
    if (st != KMRP_OK || kmrp_export_buf_size(buf) == 0) {
        fprintf(stderr, "export failed after growth\n");
        rc = 1;
    }
    kmrp_export_buf_destroy(buf);

out:
    kmrp_session_destroy(s);
    kmrp_fixture_buf_free(&pkg);
    kmrp_fixture_buf_free(&ext);
    return rc;
}
