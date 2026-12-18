#pragma once
#include <QByteArray>
#include <QObject>
#include <functional>
#include <memory>

namespace lens {
// The registration lasts only for the scan. It has no saved session state.
std::unique_ptr<QObject> watchLogout(const QByteArray &addresses,
    std::function<void()> cancelled, std::function<void()> disconnected);
}
