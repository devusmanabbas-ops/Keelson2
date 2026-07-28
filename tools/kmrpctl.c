/* kmrpctl — inspect and export Keelson maintenance record packages. */
#include "keelson/keelson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s <command> <package.kmrp> [out]\n"
            "commands:\n"
            "  info      print package summary\n"
            "  validate  run structural validation\n"
            "  export    write worklog table to stdout or file\n"
            "  dump      write text summary\n",
            argv0);
}

static int cmd_info(kmrp_session *s)
{
    const kmrp_stats *st = kmrp_session_stats(s);
    printf("keelson %s\n", kmrp_version_string());
    printf("strings:  %u\n", kmrp_string_count(s));
    printf("worklogs: %u\n", kmrp_worklog_count(s));
    printf("faults:   %u\n", kmrp_fault_count(s));
    printf("parts:    %u\n", kmrp_part_count(s));
    printf("xrefs:    %u\n", kmrp_xref_count(s));
    printf("sensors:  %u\n", kmrp_sensor_count(s));
    printf("epoch:    %u\n", kmrp_session_epoch(s));
    printf("slabgen:  %u\n", kmrp_session_slab_generation(s));
    if (st) {
        printf("bytes:    %llu\n", (unsigned long long)st->bytes_read);
        printf("grows:    %llu\n", (unsigned long long)st->slab_grows);
    }
    return 0;
}

static int write_buf(const char *path, const uint8_t *data, size_t len)
{
    FILE *f;
    if (!path || strcmp(path, "-") == 0) {
        if (fwrite(data, 1, len, stdout) != len)
            return 1;
        return 0;
    }
    f = fopen(path, "wb");
    if (!f)
        return 1;
    if (fwrite(data, 1, len, f) != len) {
        fclose(f);
        return 1;
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    kmrp_options opt;
    kmrp_session *s;
    kmrp_status st;
    const char *cmd;
    const char *path;
    const char *outpath = "-";
    kmrp_export_buf *buf;
    int rc = 0;

    if (argc < 3) {
        usage(argv[0]);
        return 2;
    }
    cmd = argv[1];
    path = argv[2];
    if (argc >= 4)
        outpath = argv[3];

    kmrp_options_init(&opt);
    opt.flags |= KMRP_OPT_F_PIN_HOT;
    s = kmrp_session_create(&opt);
    if (!s) {
        fprintf(stderr, "session create failed\n");
        return 1;
    }

    st = kmrp_open_file(s, path);
    if (st != KMRP_OK) {
        const kmrp_diag *d = kmrp_last_diag(s);
        fprintf(stderr, "open failed: %s (%s)\n", kmrp_status_string(st),
                d && d->message[0] ? d->message : "");
        kmrp_session_destroy(s);
        return 1;
    }

    if (strcmp(cmd, "info") == 0) {
        rc = cmd_info(s);
    } else if (strcmp(cmd, "validate") == 0) {
        st = kmrp_validate(s);
        if (st != KMRP_OK) {
            fprintf(stderr, "validate: %s\n", kmrp_status_string(st));
            rc = 1;
        } else {
            printf("ok\n");
        }
    } else if (strcmp(cmd, "export") == 0 || strcmp(cmd, "dump") == 0) {
        buf = kmrp_export_buf_create();
        if (!buf) {
            rc = 1;
        } else {
            (void)kmrp_warm_rec_cache(s);
            if (strcmp(cmd, "export") == 0)
                st = kmrp_export_worklog_table(s, buf);
            else
                st = kmrp_export_summary(s, buf);
            if (st != KMRP_OK) {
                fprintf(stderr, "export failed: %s\n", kmrp_status_string(st));
                rc = 1;
            } else {
                rc = write_buf(outpath, kmrp_export_buf_data(buf),
                               kmrp_export_buf_size(buf));
            }
            kmrp_export_buf_destroy(buf);
        }
    } else {
        usage(argv[0]);
        rc = 2;
    }

    kmrp_session_destroy(s);
    return rc;
}
