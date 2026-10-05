#include <malloc.h>

#include "core/arena.h"
#include "core/log.h"
#include "scene/wireframe.h"

#define MAX_MODELS 1024

typedef struct Lines {
    u64 key;
    u8 *list;
    u32 size;
} Lines;

static Arena s_arena;
static Lines s_lines[MAX_MODELS];
static int s_count;
static bool s_full;  /* dropped at the start of the next frame */
static bool s_tried; /* the buffer was asked for */

void wireframe_begin_frame(void)
{
    if (!s_full)
        return;
    arena_reset(&s_arena);
    s_count = 0;
    s_full = false;
}

bool wireframe_lines(const Model *model, u64 key, u8 **list, u32 *size)
{
    if (!s_tried) {
        s_tried = true;
        void *memory = memalign(32, WIREFRAME_BUFFER_SIZE);
        if (!memory)
            log_warn("model", "no memory for wireframes (%u KB)",
                     (unsigned)(WIREFRAME_BUFFER_SIZE / 1024));
        arena_init(&s_arena, "wireframe", memory, WIREFRAME_BUFFER_SIZE);
    }
    for (int i = 0; i < s_count; i++) {
        if (s_lines[i].key == key) {
            *list = s_lines[i].list;
            *size = s_lines[i].size;
            return *list != NULL;
        }
    }
    if (s_full || s_count >= MAX_MODELS) {
        s_full = true;
        return false;
    }
    /* A model without triangles keeps an empty entry, so it isn't tried
     * again each frame. */
    size_t mark = arena_mark(&s_arena);
    Lines *l = &s_lines[s_count];
    l->key = key;
    l->list = NULL;
    l->size = 0;
    if (!model_build_wireframe(model, &s_arena, &l->list, &l->size)) {
        arena_rewind(&s_arena, mark);
        if (model_triangle_count(model) > 0) { /* no room: start over next frame */
            s_full = true;
            return false;
        }
    }
    s_count++;
    *list = l->list;
    *size = l->size;
    return l->list != NULL;
}
