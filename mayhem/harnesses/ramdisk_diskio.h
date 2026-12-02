#pragma once
#include <stddef.h>
#include "integer.h"
#ifdef __cplusplus
extern "C" {
#endif
void ramdisk_attach(BYTE* buf, size_t len);
#ifdef __cplusplus
}
#endif
/* Largest volume image used per input; trailing bytes beyond it are ignored. */
#define RAMDISK_MAX_BYTES (4u * 1024u * 1024u)
