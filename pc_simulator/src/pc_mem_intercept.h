#ifndef PC_MEM_INTERCEPT_H
#define PC_MEM_INTERCEPT_H

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "pc_mem_tracker.h"

#undef malloc
#undef calloc
#undef realloc
#undef free

#define malloc(sz)       pc_mem_malloc((sz))
#define calloc(n, sz)    pc_mem_calloc((n), (sz))
#define realloc(ptr, sz) pc_mem_realloc((ptr), (sz))
#define free(ptr)        pc_mem_free((ptr))

#endif /* PC_MEM_INTERCEPT_H */
