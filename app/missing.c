/* Functions that LLVM names and neither the PS5 nor ps5-kit gives an app. None of them matters to compiling.
   dread-ps5 (GPL-3.0) found which ones. SPDX-License-Identifier: GPL-3.0-or-later */
#include <errno.h>
#include <stdint.h>

void *sbrk(intptr_t more) { /* only counts memory for statistics */
    (void)more;
    errno = ENOMEM;
    return (void *)-1;
}
