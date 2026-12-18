#include "guard.hpp"
#include <cerrno>
#include <cstdint>
#include <initializer_list>
#include <linux/landlock.h>
#include <seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

// The running kernel must still support ABI 3. Older distro headers can
// build against these stable Linux UAPI numbers on x86-64 and arm64.
#ifndef LANDLOCK_ACCESS_FS_TRUNCATE
#define LANDLOCK_ACCESS_FS_TRUNCATE (1ULL << 14)
#endif
#if defined(__x86_64__) || defined(__aarch64__)
#ifndef SYS_fchmodat2
#define SYS_fchmodat2 452
#endif
#ifndef SYS_setxattrat
#define SYS_setxattrat 463
#endif
#ifndef SYS_removexattrat
#define SYS_removexattrat 466
#endif
#endif

namespace lens {

bool restrictFilesystem() {
    if (syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION) < 3)
        return false;
    landlock_ruleset_attr rules{};
    rules.handled_access_fs = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_TRUNCATE |
        LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REFER |
        LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_SYM |
        LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_CHAR |
        LANDLOCK_ACCESS_FS_MAKE_BLOCK;
    // No writable paths. The UI has already opened its one preference file.
    int fd = syscall(SYS_landlock_create_ruleset, &rules, sizeof(rules.handled_access_fs), 0);
    if (fd < 0) return false;
    bool ok = prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 &&
              syscall(SYS_landlock_restrict_self, fd, 0) == 0;
    close(fd);
    if (!ok) return false;

    // Landlock's write restriction does not cover metadata changes such as chmod.
    scmp_filter_ctx filter = seccomp_init(SCMP_ACT_ALLOW);
    if (!filter) return false;
    for (int call : {SCMP_SYS(chmod), SCMP_SYS(fchmod), SCMP_SYS(fchmodat), SYS_fchmodat2,
                     SCMP_SYS(chown), SCMP_SYS(lchown), SCMP_SYS(fchown), SCMP_SYS(fchownat),
                     SCMP_SYS(utime), SCMP_SYS(utimes), SCMP_SYS(futimesat), SCMP_SYS(utimensat),
                     SCMP_SYS(setxattr), SCMP_SYS(lsetxattr), SCMP_SYS(fsetxattr),
                     SCMP_SYS(removexattr), SCMP_SYS(lremovexattr), SCMP_SYS(fremovexattr),
                     SYS_setxattrat, SYS_removexattrat, SCMP_SYS(mount), SCMP_SYS(umount2)}) {
        if (seccomp_rule_add(filter, SCMP_ACT_ERRNO(EPERM), call, 0) != 0) ok = false;
    }
    if (ok) ok = seccomp_load(filter) == 0;
    seccomp_release(filter);
    return ok;
}
}

// Once the helper has read the mount inventory, even opening a regular file
// for reading is unnecessary. Directory traversal and statx remain available.
bool lens::denyFileContents() {
    landlock_ruleset_attr rules{};
    rules.handled_access_fs=LANDLOCK_ACCESS_FS_READ_FILE;
    int fd=syscall(SYS_landlock_create_ruleset,&rules,sizeof(rules.handled_access_fs),0);
    if (fd<0) return false;
    const bool ok=syscall(SYS_landlock_restrict_self,fd,0)==0;
    close(fd);
    return ok;
}
