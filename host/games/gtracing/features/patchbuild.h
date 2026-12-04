#ifndef GT_PATCHBUILD_H
#define GT_PATCHBUILD_H

#include "bootwin.h"
#include "filecheck.h"

void patch_build(filecheck *fc, const char *app_dir, boot_progress *p);
int patch_selftest(char *why, size_t len);

#endif
