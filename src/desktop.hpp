#pragma once
#include <cstdint>
#include <functional>
#include <string>
class QWidget;
class QDBusMessage;

namespace lens {
class Desktop {
public:
    using Sender=std::function<void(QWidget *, const QDBusMessage &, std::function<void()>)>;
    explicit Desktop(Sender send={});
    static std::string homePath();
    enum class Website { Home, GitHub, Releases };
    void openWebsite(QWidget *owner,Website site=Website::Home);
    void openLocation(QWidget *owner,const std::string &path,uint64_t mount,bool folder);
private:
    Sender request;
};
}
