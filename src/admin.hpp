#pragma once
#include "scanner.hpp"

namespace lens::admin {
inline constexpr char service[]="com.iruixos.DiskLens1";
inline constexpr char path[]="/com/iruixos/DiskLens1";

// The service creates both one-way streams. Only one-byte controls go to the
// helper. The desktop gets metadata, never a privileged file handle.
struct Channel {int input,output;};
void serve(Channel channel,const Inventory &,bool external,Progress &progress);
Report receive(Channel channel,bool external,Progress &progress,std::stop_token stop,unsigned &unknown);
}
