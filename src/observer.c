#include "observer.h"

void kmrp_observer_emit(kmrp_session *s, kmrp_event ev, uint32_t a, uint32_t b)
{
    if (!s)
        return;
    if (!s->opts.observe_events && !s->observer)
        return;
    kmrp_session_emit(s, ev, a, b);
}

int kmrp_observer_enabled(const kmrp_session *s)
{
    if (!s)
        return 0;
    return (s->observer != NULL) || (s->opts.observe_events != 0);
}

void kmrp_observer_open(kmrp_session *s, uint32_t package_len)
{
    kmrp_observer_emit(s, KMRP_EV_OPEN, package_len, s ? s->epoch : 0u);
}

void kmrp_observer_close(kmrp_session *s)
{
    kmrp_observer_emit(s, KMRP_EV_CLOSE, 0u, 0u);
}

void kmrp_observer_export(kmrp_session *s, uint32_t kind, uint32_t bytes)
{
    kmrp_observer_emit(s, KMRP_EV_EXPORT, kind, bytes);
}

void kmrp_observer_recover(kmrp_session *s, uint32_t tags, uint32_t records)
{
    kmrp_observer_emit(s, KMRP_EV_RECOVER, tags, records);
}

void kmrp_observer_cache_evict(kmrp_session *s, uint32_t count)
{
    kmrp_observer_emit(s, KMRP_EV_CACHE_EVICT, count, 0u);
}

void kmrp_observer_slab_grow(kmrp_session *s, uint32_t generation)
{
    kmrp_observer_emit(s, KMRP_EV_SLAB_GROW, generation, 0u);
}
