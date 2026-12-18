#pragma once

namespace lens {
// Apply before creating Qt, reading mounts or starting any worker thread.
bool restrictFilesystem();
bool denyFileContents();
}
