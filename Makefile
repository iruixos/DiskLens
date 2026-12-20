CXX ?= g++
CXXFLAGS ?= -O2 -g0
CPPFLAGS += -Isrc $(shell pkg-config --cflags Qt6Widgets Qt6Svg Qt6DBus libseccomp sm ice)
CXXFLAGS += -std=c++20 -Wall -Wextra -Wpedantic -pthread -fPIC
LDLIBS += $(shell pkg-config --libs Qt6Widgets Qt6Svg Qt6DBus libseccomp sm ice) -pthread
CORE = build/admin.o build/workload.o build/scanner.o build/volumes.o build/guard.o build/target.o build/file_types.o
RCC ?= $(shell pkg-config --variable=libexecdir Qt6Core)/rcc
UI = build/axi.o build/theme.o build/tree.o build/items.o build/desktop.o build/brandcredit.o build/assets.o build/header.o build/window.o build/widgets.o build/scandial.o build/logout.o build/preference.o build/navigation.o

UI += build/chooser.o build/folders.o build/profile.o build/activity.o build/settings.o build/installation.o
UI += build/theme_art.o build/theme_picker.o build/sorting.o
UI += build/storage_map.o build/dashboard.o build/drive_scope.o build/type_view.o build/filters.o build/filter_dialog.o
UI += build/helper_package.o build/helper_terminal.o build/comparison.o build/change_view.o build/change_summary.o
UI += build/updates.o build/update_view.o build/pyramid.o build/disk_stack.o build/drive_filter.o build/wayland_icons.o

all: build/disklens

# The Debian 13 Qt 6.8 Wayland shell has no xdg-toplevel-icon support.
# Keep QPA access confined to that Qt series. Newer Qt uses QWindow's icon.
QT_GUI_VERSION := $(shell pkg-config --modversion Qt6Gui)
ifneq ($(filter 6.8.%,$(QT_GUI_VERSION)),)
QT_GUI_PRIVATE := $(shell pkg-config --variable=includedir Qt6Gui)/QtGui/$(QT_GUI_VERSION)/QtGui
WAYLAND_DATA := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
ICON_XML := $(WAYLAND_DATA)/staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml
SHELL_XML := $(WAYLAND_DATA)/stable/xdg-shell/xdg-shell.xml
ifneq ($(and $(wildcard $(QT_GUI_PRIVATE)/qpa/qplatformnativeinterface.h),$(wildcard $(ICON_XML)),$(shell pkg-config --exists wayland-client wayland-scanner && echo yes)),)
UI += build/xdg-icon.o build/xdg-shell.o
LDLIBS += $(shell pkg-config --libs wayland-client)
build/wayland_icons.o: private CPPFLAGS += -DDISKLENS_WAYLAND_ICONS -Ibuild -I$(QT_GUI_PRIVATE) $(shell pkg-config --cflags wayland-client)
build/wayland_icons.o: build/xdg-icon.h
build/xdg-icon.h: $(ICON_XML)
	@mkdir -p build
	wayland-scanner client-header $< $@
build/xdg-icon.c: $(ICON_XML)
build/xdg-shell.c: $(SHELL_XML)
build/xdg-icon.c build/xdg-shell.c:
	@mkdir -p build
	wayland-scanner private-code $< $@
build/xdg-%.o: build/xdg-%.c
	$(CC) $(CFLAGS) -fPIC $(shell pkg-config --cflags wayland-client) -c $< -o $@
else ifeq ($(PORTABLE),1)
$(error Qt 6.8 portable builds require qt6-base-private-dev, libwayland-dev, libwayland-bin and wayland-protocols)
endif
endif

build/disklens: $(CORE) $(UI) build/main.o
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@

build/%.o: src/%.cpp
	@mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

TEST_WRAPS = -Wl,--wrap=statx,--wrap=ioctl,--wrap=fstatvfs
build/check build/admin-check: LDFLAGS += $(TEST_WRAPS)
SESSION_CALLS = SmcOpenConnection SmcCloseConnection SmcSetProperties SmcGetIceConnection \
    IceSetShutdownNegotiation IceConnectionNumber IceProcessMessages SmcInteractRequest \
    SmcInteractDone SmcSaveYourselfDone
build/check: LDFLAGS += $(foreach call,$(SESSION_CALLS) lstat readlink,-Wl,--wrap=$(call))
CHECKS = check large storage logout settings visualization file_types rankings filters sizes terminal helper_packages changes themes drives sorting
build/tests/%.o: tests/%.cpp
	@mkdir -p build/tests
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(shell pkg-config --cflags Qt6Test) -UNDEBUG -MMD -MP -c $< -o $@
build/check: $(addprefix build/tests/,$(addsuffix .o,$(CHECKS))) $(CORE) $(UI)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) $(shell pkg-config --libs Qt6Test) -o $@

test: build/check build/disklens
	python3 -B tests/run.py

.PHONY: benchmark-search
benchmark-search: build/check
	./build/check --benchmark-search

.PHONY: benchmark-changes
benchmark-changes: build/check
	./build/check --benchmark-changes

.PHONY: benchmark-large
benchmark-large: build/check
	DISKLENS_BENCHMARK_LARGE=1 ./build/check --benchmark-search
	DISKLENS_BENCHMARK_LARGE=1 ./build/check --benchmark-changes

.PHONY: benchmark-profiles
benchmark-profiles: build/profile-benchmark
	python3 -B tests/profiles.py

build/profile-benchmark: tests/profiles.cpp $(CORE)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG $(LDFLAGS) -Wl,--wrap=statx $^ $(LDLIBS) -o $@

release: test
	python3 -B package.py

appimage: test
	python3 -B packaging/appimage/build.py $(if $(filter 1,$(PORTABLE)),--portable)
	python3 -B package.py

# Build one baseline scanner for all three packages. Only makepkg runs
# on the Arch host. Rebuild the desktop after the resource list changes.
portable: test-updates test-admin build/disklens
	python3 -B packaging/appimage/portable.py --check
	python3 -B packaging/appimage/portable.py
	$(MAKE) test-release

# Verify an already packaged native, AppImage, source and helper release.
# Do not regenerate the packages or their checksum files during verification.
test-release: test test-admin test-updates
	python3 -B tests/release.py

.PHONY: test-updates
test-updates:
	python3 -B -m unittest discover -s tests -p 'test_*.py'

.PHONY: test-update-pilot
test-update-pilot:
	python3 -B tests/upgrade_pilot.py

-include $(wildcard build/*.d build/tests/*.d)
.PHONY: all test release appimage portable test-release

# A normal desktop build needs no system packaging tools. Only explicitly
# staged packages for this version belong in its Qt resources.
APP_VERSION := $(shell sed -n 's/.*constexpr auto version="\(.*\)";/\1/p' src/window.hpp)
ADMIN_RESOURCE := $(wildcard build/admin-$(APP_VERSION).qrc)
ADMIN_PACKAGES := $(if $(ADMIN_RESOURCE),$(wildcard build/disklens-admin-$(APP_VERSION)-* build/disklens-admin_$(APP_VERSION)-*))
build/assets.cpp: Makefile src/window.hpp assets/resources.qrc $(wildcard assets/*.svg assets/*.png assets/licenses/*) assets/LICENSE-iruixos.txt $(wildcard packaging/appimage/runtime-licenses/*) $(ADMIN_RESOURCE) $(ADMIN_PACKAGES)
	@mkdir -p build
	SOURCE_DATE_EPOCH=1704067200 $(RCC) -name disklens assets/resources.qrc $(ADMIN_RESOURCE) -o $@
build/assets.o: build/assets.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

build/disklens-scan: $(CORE) build/admin_service.o build/helper.o
	$(CXX) $(LDFLAGS) $^ -lseccomp -lsystemd -pthread -o $@

build/admin-check: build/tests/admin_check.o build/tests/storage.o $(CORE) $(UI) build/admin_service.o
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -lsystemd -o $@

# Only this test executable substitutes in-memory transport for the message bus.
BUS_CALLS = add_object_vtable request_name process call_method reply_method_errorf reply_method_return flush
build/authorization-check: tests/authorization.cpp $(CORE) build/admin_service.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG $(LDFLAGS) $(foreach call,$(BUS_CALLS),-Wl,--wrap=sd_bus_$(call)) $^ -lseccomp -lsystemd -pthread -o $@

test-admin: build/admin-check build/authorization-check build/disklens-scan
	python3 -B tests/admin.py
.PHONY: test-admin

test-admin-bus: build/admin-check
	python3 -B tests/admin.py --bus

admin-package: test-admin build/disklens
	python3 -B packaging/admin/build.py
	$(MAKE) build/disklens
.PHONY: test-admin-bus admin-package
