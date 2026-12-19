#include "window.hpp"
#include "guard.hpp"
#include "preference.hpp"
#include "wayland_icons.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QWindow>
#include <cstdio>
#include <optional>
#include <unistd.h>
#include <string_view>
#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif

// A loader-only test misses Qt plugin, display and sandbox failures. Exercise
// the normal window without opening a settings file or accepting user input.
static int checkDesktop(lens::Window &window) {
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.show();
    QElapsedTimer elapsed;
    elapsed.start();
    do {
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (window.windowHandle() && window.windowHandle()->isExposed()) {
            if (window.grab().isNull()) break;
            std::printf("DiskLens %s | Linux %s | %s",lens::version,
                        qPrintable(QSysInfo::kernelVersion()),qPrintable(QSysInfo::currentCpuArchitecture()));
#ifdef __GLIBC__
            std::printf(" | glibc %s",gnu_get_libc_version());
#endif
            const auto setup=lens::HelperSetup::local();
            const auto manager=setup.managerName();
            const auto helper=manager.isEmpty()?QString("no matching installer"):
                manager+(setup.package().isEmpty()?" (separate package)":setup.runEmbedded?" (in-app)":" (terminal)");
            std::printf(" | Qt %s | platform %s | Landlock and seccomp active | dashboard rendered | helper installer %s\n",
                        qVersion(),qPrintable(QApplication::platformName()),qPrintable(helper));
            return 0;
        }
        QThread::msleep(10);
    } while (elapsed.elapsed()<5000);
    std::fputs("DiskLens could not display the dashboard on this platform.\n",stderr);
    return 1;
}

int main(int argc,char **argv) {
    const bool check=argc==2 && std::string_view(argv[1])=="--check-compatibility";
    if (argc>1) {
        std::string_view command=argv[1];
        if (command=="--version") {std::printf("DiskLens %s\n",lens::version);return 0;}
        if (command=="--help") {
            std::puts("disklens [--version | --help | --check-compatibility | --choose-target | --system-scale |\n"
                      "          --progress=circular | --progress=classic | --progress=pyramid | --progress=disk-stack]\n"
                      "Use --check-compatibility to test read-only protections and render the dashboard without scanning or saving settings.\n"
                      "DiskLens waits for you to start a scan. Use --choose-target to open the target picker on launch.\n"
                      "Use --system-scale to ignore the saved interface size for this launch.\n"
                      "Use --progress for one launch. Circular is the default. Pyramid and Disk Stack are experimental.\n"
                      "Start the read-only disk usage dashboard. External drives are opt-in.");
            return 0;
        }
        constexpr std::string_view prefix="--progress=";
        bool indicator=false;
        if (command.starts_with(prefix))
            for (const auto &option:lens::indicators)
                if (command.substr(prefix.size())==option.id) indicator=true;
        if (argc!=2 || (!check && !indicator &&
                        command!="--choose-target" && command!="--system-scale")) {
            std::fputs("Unknown argument. See disklens --help.\n",stderr);
            return 2;
        }
    }
    if (getuid()==0 || geteuid()==0) {
        std::fputs("Run DiskLens as your normal user. Protected scans require the DiskLens admin helper.\n",stderr);
        return 1;
    }
    std::optional<lens::Preferences> preference;
    if (!check) preference.emplace();
    if (!lens::restrictFilesystem()) {
        std::fputs("DiskLens could not enable its read-only protections. "
            "Linux with Landlock ABI 3 or later and seccomp is required. Scan cancelled.\n",stderr);
        return 1;
    }
    // Give terminal users an actionable failure instead of letting Qt abort.
    // An explicit offscreen test is useful, but cannot confirm a live display.
    if (check && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
        qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
        qEnvironmentVariableIsEmpty("WAYLAND_SOCKET")) {
        std::fputs("No desktop display detected. Run this check in a Wayland or X11 session, "
                   "or set QT_QPA_PLATFORM=offscreen for a display-free test.\n",stderr);
        return 1;
    }
    if (preference && (argc==1 || std::string_view(argv[1])!="--system-scale"))
        lens::applyScale(preference->load().scale);
    QApplication app(argc,argv);
    lens::configureApp();
    const auto icons=lens::waylandIcons();
    lens::Window window(preference?&*preference:nullptr);
    if (check) return checkDesktop(window);
    window.show();
    window.startUpdates();
    return app.exec();
}
