#ifndef KEELSON_INTERNAL_SESSION_H
#define KEELSON_INTERNAL_SESSION_H

#include "keelson/keelson.h"
#include "slab.h"

#include <stddef.h>
#include <stdint.h>

struct kmrp_page_cache;
struct kmrp_rec_cache;
struct kmrp_strtab;
struct kmrp_decoder;
struct kmrp_section_dir;
struct kmrp_derived_index;
struct kmrp_checkpoint;

typedef struct kmrp_owned_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
    int      owned;
} kmrp_owned_buf;

struct kmrp_session {
    kmrp_options opts;
    kmrp_diag    diag;
    kmrp_stats   stats;
    uint32_t     epoch;
    int          open;
    int          legacy;
    int          index_ready;
    int          xrefs_ready;
    int          validated;

    kmrp_owned_buf package;
    kmrp_slab      slab;

    struct kmrp_section_dir *dir;
    struct kmrp_strtab      *strtab;
    struct kmrp_decoder     *decoder;
    struct kmrp_page_cache  *pages;
    struct kmrp_rec_cache   *rec_cache;
    struct kmrp_derived_index *derived;
    struct kmrp_checkpoint  *checkpoint;

    kmrp_handle aircraft;
    kmrp_handle meta;

    kmrp_handle *worklogs;
    uint32_t     worklog_len;
    uint32_t     worklog_cap;

    kmrp_handle *faults;
    uint32_t     fault_len;
    uint32_t     fault_cap;

    kmrp_handle *parts;
    uint32_t     part_len;
    uint32_t     part_cap;

    kmrp_handle *xrefs;
    uint32_t     xref_len;
    uint32_t     xref_cap;

    kmrp_handle *sensors;
    uint32_t     sensor_len;
    uint32_t     sensor_cap;

    kmrp_handle *exts;
    uint32_t     ext_len;
    uint32_t     ext_cap;

    kmrp_observer_fn observer;
    void            *observer_user;
};

void kmrp_session_emit(kmrp_session *s, kmrp_event ev, uint32_t a, uint32_t b);
void kmrp_session_note_slab_activity(kmrp_session *s);

kmrp_status kmrp_session_push_handle(kmrp_handle **arr, uint32_t *len,
                                     uint32_t *cap, kmrp_handle h);

#endif /* KEELSON_INTERNAL_SESSION_H */
