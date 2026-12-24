#pragma once
#include <QObject>
#include <memory>

namespace lens {
// Own the protocol objects only while Qt's display connection is live.
std::unique_ptr<QObject> waylandIcons();
}
