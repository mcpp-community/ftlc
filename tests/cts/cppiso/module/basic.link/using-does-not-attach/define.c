#include "internal.h"
struct internal_s { int next; };
static struct internal_s the_one;
int init(stream* s) {
    s->in = &the_one;
    s->in->next = 7;
    return s->in->next;
}
