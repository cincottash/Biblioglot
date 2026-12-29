// MuPDF includes this on every Apple system, but an iPad's has no such file. Random bytes from the function it does have.
#pragma once

#include <stdlib.h>

static inline int getentropy(void* buffer, size_t size)
{
    arc4random_buf(buffer, size);
    return 0;
}
