/* The heap of the Vulkan build is DolphinPS4's (see ps4-build/mesa.sh). */
#include <stddef.h>

#include "user_mem.h"

size_t ps4rt_heap_size(void);

void get_user_mem_size(size_t *max_mem, size_t *cur_mem)
{
   *max_mem += ps4rt_heap_size();
}
