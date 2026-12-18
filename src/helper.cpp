#include "admin_service.hpp"
#include "guard.hpp"
#include <cstdio>
#include <linux/capability.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
bool limitPrivileges() {
    // Read/search permission and O_NOATIME on directories owned by others.
    __user_cap_header_struct header{_LINUX_CAPABILITY_VERSION_3,0};
    __user_cap_data_struct caps[2]{};
    caps[0].effective=caps[0].permitted=(1u<<CAP_DAC_READ_SEARCH)|(1u<<CAP_FOWNER);
    return syscall(SYS_capset,&header,caps)==0 && prctl(PR_SET_DUMPABLE,0)==0;
}
}

int main(int argc,char **) {
    if (argc!=1 || getuid()!=0 || geteuid()!=0 || !limitPrivileges() || !lens::restrictFilesystem()) {
        std::fputs("The DiskLens helper requires system activation and read-only protections.\n",stderr);
        return 1;
    }
    sd_bus *bus=nullptr;
    if (sd_bus_open_system(&bus)<0) return 1;
    int result=lens::admin::serveRequest(bus,[]{return lens::discover();});
    sd_bus_flush_close_unref(bus);
    return result;
}
