#ifndef VIEW_H
#define VIEW_H

#include "probe.h"

void view_dump(pid_t pid, const Range *ranges, size_t count, uintptr_t addr);
void view_hits(const Hit4 *hits, size_t count);

#endif
