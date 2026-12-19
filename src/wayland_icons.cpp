#include "wayland_icons.hpp"

#ifdef DISKLENS_WAYLAND_ICONS
#include "xdg-icon.h"
#include <QGuiApplication>
#include <QIcon>
#include <QWindow>
#include <qpa/qplatformnativeinterface.h>
#include <array>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace {
// The compositor cannot find an uninstalled AppImage's .desktop file inside
// its private mount. Give it the same themed pixels that Qt sends on X11.
wl_buffer *pixels(wl_shm *shm,const QIcon &icon,int size) {
    const auto image=icon.pixmap(QSize(size,size),1.).toImage()
        .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (image.size()!=QSize(size,size)) return nullptr;
    const int fd=memfd_create("disklens-icon",MFD_CLOEXEC);
    if (fd<0) return nullptr;
    wl_buffer *buffer=nullptr;
    if (write(fd,image.constBits(),image.sizeInBytes())==image.sizeInBytes()) {
        if (auto pool=wl_shm_create_pool(shm,fd,image.sizeInBytes())) {
            buffer=wl_shm_pool_create_buffer(pool,0,size,size,image.bytesPerLine(),WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
        }
    }
    close(fd);
    return buffer;
}

class WindowIcons final : public QObject {
    wl_registry *registry=nullptr;
    wl_shm *shm=nullptr;
    xdg_toplevel_icon_manager_v1 *manager=nullptr;
    static constexpr auto applied="_disklensWaylandIcon";

    void apply(QWindow *window) {
        if (!manager || !shm || !window->isExposed() || !window->handle()) return;
        const auto logo=QGuiApplication::windowIcon();
        if (logo.isNull() || window->property(applied).toLongLong()==logo.cacheKey()) return;
        auto platform=QGuiApplication::platformNativeInterface();
        auto top=static_cast<xdg_toplevel *>(platform->nativeResourceForWindow("xdg_toplevel",window));
        if (!top) return; // e.g. an xdg_popup
        auto icon=xdg_toplevel_icon_manager_v1_create_icon(manager);
        if (!icon) return;
        constexpr std::array sizes{16,24,32,48,64,96,128,256};
        std::array<wl_buffer *,sizes.size()> buffers{};
        size_t count=0;
        for (int size:sizes) {
            if (auto buffer=pixels(shm,logo,size)) {
                buffers[count++]=buffer;
                xdg_toplevel_icon_v1_add_buffer(icon,buffer,1);
            }
        }
        if (count) {
            xdg_toplevel_icon_manager_v1_set_icon(manager,top,icon);
            window->setProperty(applied,logo.cacheKey());
        }
        // The icon owns its buffers until destroy, even after set_icon.
        xdg_toplevel_icon_v1_destroy(icon);
        for (size_t i=0;i<count;++i) wl_buffer_destroy(buffers[i]);
    }

    static void global(void *data,wl_registry *registry,uint32_t name,const char *type,uint32_t) {
        auto &self=*static_cast<WindowIcons *>(data);
        if (!self.shm && !std::strcmp(type,wl_shm_interface.name))
            self.shm=static_cast<wl_shm *>(wl_registry_bind(registry,name,&wl_shm_interface,1));
        else if (!self.manager && !std::strcmp(type,xdg_toplevel_icon_manager_v1_interface.name))
            self.manager=static_cast<xdg_toplevel_icon_manager_v1 *>(
                wl_registry_bind(registry,name,&xdg_toplevel_icon_manager_v1_interface,1));
        else return;
        for (auto window:QGuiApplication::topLevelWindows()) self.apply(window);
    }

    bool eventFilter(QObject *object,QEvent *event) override {
        if (object==qGuiApp && event->type()==QEvent::ApplicationWindowIconChange) {
            for (auto window:QGuiApplication::topLevelWindows()) apply(window);
        } else if (object->isWindowType()) {
            auto window=static_cast<QWindow *>(object);
            if (event->type()==QEvent::Hide || event->type()==QEvent::PlatformSurface)
                window->setProperty(applied,{});
            if (event->type()==QEvent::Expose || event->type()==QEvent::WindowIconChange)
                apply(window);
        }
        return false;
    }
public:
    explicit WindowIcons(wl_display *display) {
        // Qt dispatches the registry asynchronously on its existing connection.
        // Never wait for a round trip or force a commit on a Qt-owned surface.
        static constexpr wl_registry_listener listener{global,[](void *,wl_registry *,uint32_t){}};
        registry=wl_display_get_registry(display);
        if (registry) {
            wl_registry_add_listener(registry,&listener,this);
            qGuiApp->installEventFilter(this);
        }
    }
    ~WindowIcons() override {
        if (manager) xdg_toplevel_icon_manager_v1_destroy(manager);
        if (shm) wl_shm_destroy(shm);
        if (registry) wl_registry_destroy(registry);
    }
};
}
#endif

std::unique_ptr<QObject> lens::waylandIcons() {
#ifdef DISKLENS_WAYLAND_ICONS
    // Use the QPA native resource accessor only on the matching Qt build.
    if (std::strcmp(qVersion(),QT_VERSION_STR)==0 && QGuiApplication::platformName().startsWith("wayland"))
        if (auto wayland=qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
            return std::make_unique<WindowIcons>(wayland->display());
#endif
    return {};
}
