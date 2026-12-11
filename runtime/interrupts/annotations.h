//
// The annotation lists the VM holds for std.reflect (annotations.cpp), as the
// garbage collector sees them.
//
#ifndef SHARP_ANNOTATIONS_H
#define SHARP_ANNOTATIONS_H

struct sharp_object;

/** call `mark` for every list held: a root of the collector (tracing_collector.cpp, mark_roots) */
void annotations_mark(void (*mark)(sharp_object *o));

#endif //SHARP_ANNOTATIONS_H
