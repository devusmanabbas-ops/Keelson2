#include "keelson/keelson.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    kmrp_session *s;
    kmrp_options opt;
    kmrp_status st;
    kmrp_cursor *c;
    kmrp_rec_view view;

    if (argc < 2) {
        fprintf(stderr, "usage: %s <package.kmrp>\n", argv[0]);
        return 2;
    }

    kmrp_options_init(&opt);
    s = kmrp_session_create(&opt);
    if (!s)
        return 1;

    st = kmrp_open_file(s, argv[1]);
    if (st != KMRP_OK) {
        fprintf(stderr, "open: %s\n", kmrp_status_string(st));
        kmrp_session_destroy(s);
        return 1;
    }

    printf("package open — %u worklogs\n", kmrp_worklog_count(s));
    (void)kmrp_resolve_xrefs(s);
    (void)kmrp_validate(s);

    c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
    while (c && kmrp_cursor_next(c, &view) == KMRP_OK) {
        const kmrp_worklog *w = (const kmrp_worklog *)view.data;
        if (!w)
            break;
        printf("  work #%u status=%u severity=%u\n", w->id, w->status,
               w->severity);
    }
    kmrp_cursor_close(c);
    kmrp_session_destroy(s);
    return 0;
}
