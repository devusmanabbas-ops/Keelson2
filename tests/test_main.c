#include "kmrp_fixture.h"

#include "keelson/keelson.h"

#include <stdio.h>
#include <string.h>

extern int test_parse(void);
extern int test_validate(void);
extern int test_cache(void);
extern int test_export(void);
extern int test_lifecycle(void);
extern int test_slab_contract(void);

typedef int (*test_fn)(void);

static int run(const char *name, test_fn fn)
{
    int rc = fn();
    printf("%s: %s\n", name, rc == 0 ? "ok" : "FAIL");
    return rc;
}

int main(void)
{
    int failed = 0;
    failed += run("parse", test_parse) != 0;
    failed += run("validate", test_validate) != 0;
    failed += run("cache", test_cache) != 0;
    failed += run("export", test_export) != 0;
    failed += run("lifecycle", test_lifecycle) != 0;
    failed += run("slab_contract", test_slab_contract) != 0;
    if (failed)
        fprintf(stderr, "%d test group(s) failed\n", failed);
    return failed ? 1 : 0;
}
