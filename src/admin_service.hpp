#pragma once
#include "target.hpp"
#include "workload.hpp"
#include <systemd/sd-bus.h>

namespace lens::admin {
struct ScanRequest {
    bool external=false;
    Pacing pacing;
    ScanTarget target;
};
int decodeRequest(sd_bus_message *message,ScanRequest &result);
int serveRequest(sd_bus *bus,Inventory (*inventory)());
}
