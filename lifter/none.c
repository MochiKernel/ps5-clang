/* System functions that Python names and a PS5 app doesn't get. The lifter calls none of them. dread-ps5 (GPL-3.0) found most of them.
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <errno.h>
#define NONE(name) long name(void) { errno = ENOSYS; return -1; }
NONE(closefrom) NONE(faccessat) NONE(fexecve) NONE(getloadavg) NONE(getpgid) NONE(getpgrp) NONE(getresgid) NONE(getresuid) NONE(mkfifo)
NONE(mkfifoat) NONE(mknod) NONE(mknodat) NONE(pipe2) NONE(posix_fadvise) NONE(readlinkat) NONE(setgid) NONE(setresgid) NONE(setresuid) NONE(times)
NONE(chown) NONE(chroot) NONE(fchdir) NONE(fchown) NONE(fchownat) NONE(fpathconf) NONE(lchflags) NONE(lchmod) NONE(lchown) NONE(linkat) NONE(pathconf)
NONE(setpgid) NONE(setsid) NONE(symlinkat)
int __flt_rounds(void) { return 1; }   /* to the nearest */
