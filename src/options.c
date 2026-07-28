#include "options.h"

#include "keelson/keelson.h"

#include <string.h>

void kmrp_options_init(kmrp_options *opt)
{
    if (!opt)
        return;
    memset(opt, 0, sizeof(*opt));
    opt->flags = KMRP_OPT_F_NONE;
    opt->page_cache_pages = 32u;
    opt->page_size = 4096u;
    /* Intentionally modest so slab growth is exercised under load. */
    opt->slab_initial_bytes = 2048u;
    opt->slab_max_bytes = 8u * 1024u * 1024u;
    opt->rec_cache_slots = 256u;
    opt->decoder_scratch = 4096u;
    opt->allow_legacy = 1;
    opt->strict_crc = 0;
    opt->build_derived_index = 1;
    opt->observe_events = 0;
}
