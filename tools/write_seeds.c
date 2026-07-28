/* Write seed KMRP packages into corpora/ for ClusterFuzzLite / libFuzzer. */
#include "kmrp_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>

static int ensure_dir(const char *path)
{
    if (mkdir(path, 0755) == 0 || errno == EEXIST)
        return 0;
    perror(path);
    return -1;
}

static int write_file(const char *path, const uint8_t *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return -1;
    }
    if (fwrite(data, 1, len, f) != len) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static int emit_pkg(const char *dir, const char *name,
                    uint32_t worklogs, uint32_t faults, uint32_t parts,
                    uint32_t xrefs, int sensors, int ext, int idx,
                    int legacy, uint32_t seed)
{
    kmrp_fixture_buf pkg;
    char path[512];
    int rc;

    if (kmrp_fixture_build(&pkg, worklogs, faults, parts, xrefs,
                           sensors, ext, idx, legacy, seed) != 0)
        return -1;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    rc = write_file(path, pkg.data, pkg.len);
    kmrp_fixture_buf_free(&pkg);
    return rc;
}

static int emit_extn(const char *dir, const char *name,
                     uint32_t nrecs, uint32_t seed)
{
    kmrp_fixture_buf blob;
    char path[512];
    int rc;

    if (kmrp_fixture_make_extn_blob(&blob, nrecs, seed) != 0)
        return -1;
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    rc = write_file(path, blob.data, blob.len);
    kmrp_fixture_buf_free(&blob);
    return rc;
}

int main(void)
{
    const char *targets[] = {
        "corpora/shared",
        "corpora/package_session_fuzzer",
        "corpora/meta_query_fuzzer",
        "corpora/stream_cache_fuzzer",
        "corpora/export_rebuild_fuzzer",
        "corpora/repair_reopen_fuzzer",
        NULL
    };
    size_t i;

    if (ensure_dir("corpora") != 0)
        return 1;
    for (i = 0; targets[i]; i++) {
        if (ensure_dir(targets[i]) != 0)
            return 1;
    }

    /* Shared valid packages of varying sizes. */
    if (emit_pkg("corpora/shared", "tiny.kmrp",
                 1, 1, 1, 1, 0, 0, 0, 0, 1) != 0)
        return 1;
    if (emit_pkg("corpora/shared", "small.kmrp",
                 4, 2, 2, 2, 1, 0, 1, 0, 7) != 0)
        return 1;
    if (emit_pkg("corpora/shared", "medium.kmrp",
                 16, 8, 8, 8, 1, 1, 1, 0, 42) != 0)
        return 1;
    if (emit_pkg("corpora/shared", "large.kmrp",
                 64, 32, 32, 32, 1, 1, 1, 0, 99) != 0)
        return 1;
    if (emit_pkg("corpora/shared", "legacy.kmrp",
                 3, 2, 2, 2, 0, 0, 0, 1, 21) != 0)
        return 1;

    /* Per-target extras. */
    if (emit_pkg("corpora/package_session_fuzzer", "indexed.kmrp",
                 8, 4, 4, 4, 1, 1, 1, 0, 11) != 0)
        return 1;

    if (emit_pkg("corpora/meta_query_fuzzer", "lookup.kmrp",
                 6, 4, 4, 6, 0, 0, 1, 0, 33) != 0)
        return 1;

    if (emit_pkg("corpora/stream_cache_fuzzer", "cache.kmrp",
                 24, 12, 8, 8, 1, 0, 1, 0, 55) != 0)
        return 1;

    if (emit_pkg("corpora/export_rebuild_fuzzer", "export.kmrp",
                 12, 6, 6, 6, 1, 1, 1, 0, 77) != 0)
        return 1;
    if (emit_extn("corpora/export_rebuild_fuzzer", "extn.bin",
                  4, 88) != 0)
        return 1;

    /* Combined package + extension trailer for multi-step export harnesses. */
    {
        kmrp_fixture_buf pkg;
        kmrp_fixture_buf ext;
        kmrp_fixture_buf combo;
        if (kmrp_fixture_build(&pkg, 20, 8, 8, 8, 1, 0, 1, 0, 101) != 0)
            return 1;
        if (kmrp_fixture_make_extn_blob(&ext, 48, 101) != 0) {
            kmrp_fixture_buf_free(&pkg);
            return 1;
        }
        kmrp_fixture_buf_init(&combo);
        if (pkg.len + ext.len + 2u > 0) {
            uint8_t *merged = (uint8_t *)malloc(pkg.len + ext.len + 2u);
            if (!merged) {
                kmrp_fixture_buf_free(&pkg);
                kmrp_fixture_buf_free(&ext);
                return 1;
            }
            memcpy(merged, pkg.data, pkg.len);
            memcpy(merged + pkg.len, ext.data, ext.len);
            merged[pkg.len + ext.len] = (uint8_t)(5);      /* pressure passes entropy */
            merged[pkg.len + ext.len + 1u] = (uint8_t)(ext.len & 0xffu);
            if (write_file("corpora/export_rebuild_fuzzer/export_with_ext.kmrp",
                           merged, pkg.len + ext.len + 2u) != 0) {
                free(merged);
                kmrp_fixture_buf_free(&pkg);
                kmrp_fixture_buf_free(&ext);
                return 1;
            }
            free(merged);
        }
        kmrp_fixture_buf_free(&pkg);
        kmrp_fixture_buf_free(&ext);
        (void)combo;
    }

    /* Slightly larger shared seed for cache pressure gradients. */
    if (emit_pkg("corpora/shared", "pressure.kmrp",
                 32, 12, 12, 12, 1, 1, 1, 0, 120) != 0)
        return 1;

    if (emit_pkg("corpora/repair_reopen_fuzzer", "reopen.kmrp",
                 5, 3, 3, 3, 1, 1, 0, 0, 66) != 0)
        return 1;
    if (emit_pkg("corpora/repair_reopen_fuzzer", "legacy_reopen.kmrp",
                 4, 2, 2, 2, 0, 0, 0, 1, 67) != 0)
        return 1;

    puts("seed corpora written under corpora/");
    return 0;
}
