cmake_minimum_required(VERSION 3.21)
# C as well as CXX: wayland-scanner emits a C source file, and a CXX-only
# project skips it without complaint — which shows up much later as an
# undefined reference to the protocol interface.
project(symbiote-shell-qt VERSION 0.1 LANGUAGES C CXX)

# Qt6 + QML instead of Electron.
#
# The Electron shell needed ~550 MB across two processes and pinned a core to
# animate the desktop, because the browser re-rasterises what moves. Qt Quick
# uploads it to the GPU once and animates it with a matrix, which is what this UI
# actually needs.
#
# QtDBus also replaces dbus-next, removing the native usocket module that never
# built against current Node.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Quick Qml DBus OpenGL ShaderTools)

# ── Wayland: what windows are open ─────────────────────────────────────────
# The taskbar could only ever show what had been pinned to it, because nothing
# asked the compositor what was actually on screen. That question is only
# answerable over a Wayland protocol.
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
# The calculator counts with three hundred digits.
pkg_check_modules(MPFR REQUIRED IMPORTED_TARGET mpfr)
# The files of the office programs are zip archives.
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
# Phones, and folders of other computers.
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

set(WLR_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml")
set(WLR_HEADER "${CMAKE_CURRENT_BINARY_DIR}/wlr-foreign-toplevel-management-client-protocol.h")
set(WLR_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/wlr-foreign-toplevel-management-protocol.c")

# Generated at build time from the vendored XML rather than committed, so the
# generator and the client library can never disagree about the wire format.
add_custom_command(
    OUTPUT "${WLR_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${WLR_XML}" "${WLR_HEADER}"
    DEPENDS "${WLR_XML}" VERBATIM)
add_custom_command(
    OUTPUT "${WLR_SOURCE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${WLR_XML}" "${WLR_SOURCE}"
    DEPENDS "${WLR_XML}" VERBATIM)

# The same for the one that reserves room for the taskbar; see WorkArea.h.
set(LAYER_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml")
set(LAYER_HEADER "${CMAKE_CURRENT_BINARY_DIR}/wlr-layer-shell-unstable-v1-client-protocol.h")
set(LAYER_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/wlr-layer-shell-unstable-v1-protocol.c")
add_custom_command(
    OUTPUT "${LAYER_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${LAYER_XML}" "${LAYER_HEADER}"
    DEPENDS "${LAYER_XML}" VERBATIM)
add_custom_command(
    OUTPUT "${LAYER_SOURCE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${LAYER_XML}" "${LAYER_SOURCE}"
    DEPENDS "${LAYER_XML}" VERBATIM)

# And the one that sets the colour of the screen; see NightLight.h.
set(GAMMA_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-gamma-control-unstable-v1.xml")
set(GAMMA_HEADER "${CMAKE_CURRENT_BINARY_DIR}/wlr-gamma-control-unstable-v1-client-protocol.h")
set(GAMMA_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/wlr-gamma-control-unstable-v1-protocol.c")
add_custom_command(
    OUTPUT "${GAMMA_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${GAMMA_XML}" "${GAMMA_HEADER}"
    DEPENDS "${GAMMA_XML}" VERBATIM)
add_custom_command(
    OUTPUT "${GAMMA_SOURCE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${GAMMA_XML}" "${GAMMA_SOURCE}"
    DEPENDS "${GAMMA_XML}" VERBATIM)

# What has been copied; see ClipboardService.h.
set(CLIP_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-data-control-unstable-v1.xml")
set(CLIP_HEADER "${CMAKE_CURRENT_BINARY_DIR}/wlr-data-control-unstable-v1-client-protocol.h")
set(CLIP_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/wlr-data-control-unstable-v1-protocol.c")
add_custom_command(
    OUTPUT "${CLIP_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${CLIP_XML}" "${CLIP_HEADER}"
    DEPENDS "${CLIP_XML}" VERBATIM)
add_custom_command(
    OUTPUT "${CLIP_SOURCE}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${CLIP_XML}" "${CLIP_SOURCE}"
    DEPENDS "${CLIP_XML}" VERBATIM)

qt_standard_project_setup(REQUIRES 6.4)

# NOT cosmetic. Without this the module's resources land under ':/Symbiote/'
# while the engine only searches ':/qt/qml/', and loadFromModule fails with
# "Module Symbiote contains no type named Main" — a correct qmldir in a place
# nothing looks.
qt_policy(SET QTP0001 NEW)

include_directories("${CMAKE_CURRENT_BINARY_DIR}")

qt_add_executable(symbiote-shell-qt
    src/main.cpp
    src/SystemMonitor.cpp
    src/SecurityMonitor.cpp
    src/ProcessMonitor.cpp
    src/BusMirror.cpp
    src/Lens.cpp
    src/apps/AppMain.cpp
    src/apps/FileJob.cpp
    src/apps/Elsewhere.cpp
    src/apps/Elsewhere.h
    src/apps/FileWork.cpp
    src/apps/Folder.cpp
    src/apps/Desk.cpp
    src/apps/Document.cpp
    src/apps/Real.cpp
    src/apps/Sums.cpp
    src/apps/Scan.cpp
    src/apps/Backup.cpp
    src/apps/Shop.cpp
    src/apps/Tasks.cpp
    src/apps/Pictures.h
    src/apps/Capture.cpp
    src/ClipboardService.cpp
    src/Above.cpp
    src/Recorder.h
    src/NetworkService.cpp
    src/BluetoothService.cpp
    src/DisplayService.cpp
    src/TimeService.cpp
    src/RegionService.cpp
    src/Greeter.cpp
    src/UpdateService.cpp
    src/Authority.cpp
    src/Printers.cpp
    src/Defaults.cpp
    src/Playing.cpp
    src/Sound.cpp
    src/Hardware.cpp
    src/AccountService.cpp
    src/NotificationService.cpp
    src/VpnService.cpp
    src/BluetoothAgent.cpp
    src/PacedAnimationDriver.h
    src/PowerActions.h
    src/Leaving.h
    src/Reminder.h
    src/PixelIcons.h
    src/WorkArea.cpp
    src/PrefsStore.h
    src/ToplevelManager.cpp
    src/MediaService.cpp
    src/KeyboardService.cpp
    src/LiveMedium.cpp
    ${WLR_HEADER}
    ${WLR_SOURCE}
    ${LAYER_HEADER}
    ${LAYER_SOURCE}
    ${GAMMA_HEADER}
    ${GAMMA_SOURCE}
    "${CLIP_HEADER}"
    "${CLIP_SOURCE}"
    src/NightLight.cpp
    src/DropService.cpp
    src/FileManagerService.h
    src/ThemeService.h
    src/PowerService.cpp
    src/Modes.cpp
    src/CardDriver.cpp
    src/Firmware.cpp
    src/Fingers.cpp
    src/Monitors.cpp
    src/Inputs.cpp
    src/Starter.cpp
    src/AppLauncher.cpp
)

# Qt derives a QML type's name from the file's path relative to the module
# root. Listed as qml/Main.qml and qml/components/Panel.qml, nothing landed at
# the root, and the engine reported: Module "Symbiote" contains no type named
# "Main". QT_RESOURCE_ALIAS flattens them so every component is a type of the
# module regardless of where its source lives on disk.
# The mark for the launcher button, the spider in the pieces it walks with, and
# one strip of static for machines that cannot generate their own.
qt_add_resources(symbiote-shell-qt "assets"
    PREFIX "/assets"
    # Without BASE the paths keep their directory and land at
    # /assets/assets/..., which fails at runtime as "Cannot open" and nowhere
    # earlier.
    BASE "assets"
    FILES
        assets/symbiote-64.png
        assets/symbiote-128.png
        assets/symbiote-128-dark.png
        assets/static.png
        assets/static-dark.png
        assets/spider/body.png
        assets/spider/body-dark.png
        assets/spider/leg-0.png
        assets/spider/leg-0-dark.png
        assets/spider/leg-1.png
        assets/spider/leg-1-dark.png
        assets/spider/leg-2.png
        assets/spider/leg-2-dark.png
)

# The signal behind the desktop and the glass in front of it. Compiled here, for
# every graphics API Qt might pick, rather than on the machine at start.
qt_add_shaders(symbiote-shell-qt "shaders"
    PREFIX "/shaders"
    BASE "shaders"
    FILES
        shaders/ground.frag
        shaders/glass.frag
        shaders/round.frag
)

set(SYMBIOTE_QML
    qml/Main.qml
    qml/Theme.qml
    qml/Prefs.qml
    qml/Fx.qml
    qml/components/Ground.qml
    qml/components/Spider.qml
    qml/components/Glass.qml
    qml/components/ScanFill.qml
    qml/components/Sparks.qml
    qml/components/StateTag.qml
    qml/components/Panel.qml
    qml/components/GlyphIcon.qml
    qml/components/AppLauncher.qml
    qml/components/BluetoothPanel.qml
    qml/components/ContextMenu.qml
    qml/components/WifiPopup.qml
    qml/components/ClipboardPopup.qml
    qml/components/BluetoothPopup.qml
    qml/components/BluetoothQuestion.qml
    qml/components/PasswordWindow.qml
    qml/components/BatteryGauge.qml
    qml/components/PowerMenu.qml
    qml/components/AppIcon.qml
    qml/components/BarCard.qml
    qml/components/SignalIcon.qml
    qml/components/KeyedModel.qml
    qml/components/FactRow.qml
    qml/components/WindowButton.qml
    qml/components/MediaPopup.qml
    qml/components/DropPopup.qml
    qml/components/Notifications.qml
    qml/components/MicroReadout.qml
    qml/components/StatusList.qml
    qml/components/ProcessList.qml
    qml/components/Waveform.qml
    qml/components/DesktopIcons.qml
    qml/components/Taskbar.qml
    qml/components/SettingsWindow.qml
    qml/components/HudButton.qml
    qml/components/HudSlider.qml
    qml/components/HudToggle.qml
    qml/components/HudDropdown.qml
    qml/components/HudSegmented.qml
    qml/components/HudField.qml
    qml/components/SettingRow.qml
    qml/components/SettingGroup.qml
    qml/components/TraySheet.qml
    qml/components/NetworkPanel.qml
    qml/apps/AppWindow.qml
    qml/apps/AppDialog.qml
    qml/apps/ConnectForm.qml
    qml/apps/PrintDialog.qml
    qml/apps/Scroller.qml
    qml/apps/ScanPaper.qml
    qml/apps/Capsule.qml
    qml/apps/ToolButton.qml
    qml/apps/Graph.qml
    qml/apps/FilePicker.qml
    qml/apps/FilesApp.qml
    qml/apps/EditorApp.qml
    qml/apps/PicturesApp.qml
    qml/apps/MonitorApp.qml
    qml/apps/CalculatorApp.qml
    qml/apps/CaptureApp.qml
    qml/apps/ScanApp.qml
    qml/apps/BackupApp.qml
    qml/apps/StoreApp.qml
    qml/apps/SignIn.qml
)
# Writer, Sheet and Slides.
file(GLOB OFFICE_QML RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS qml/office/*.qml)
file(GLOB OFFICE_SRC CONFIGURE_DEPENDS src/office/*.cpp src/office/*.h)
list(APPEND SYMBIOTE_QML ${OFFICE_QML})
target_sources(symbiote-shell-qt PRIVATE ${OFFICE_SRC})
# Clock, and what else is opened every day.
file(GLOB DAILY_QML RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS qml/daily/*.qml)
file(GLOB DAILY_SRC CONFIGURE_DEPENDS src/daily/*.cpp src/daily/*.h)
list(APPEND SYMBIOTE_QML ${DAILY_QML})
target_sources(symbiote-shell-qt PRIVATE ${DAILY_SRC})

foreach(f IN LISTS SYMBIOTE_QML)
    get_filename_component(base "${f}" NAME)
    set_source_files_properties("${f}" PROPERTIES QT_RESOURCE_ALIAS "${base}")
endforeach()

# Theme is `pragma Singleton`; without this the engine refuses to resolve it.
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Prefs.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Fx.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(symbiote-shell-qt
    URI Symbiote
    VERSION 1.0
    QML_FILES ${SYMBIOTE_QML}
)

target_link_libraries(symbiote-shell-qt PRIVATE
    Qt6::Core Qt6::Gui Qt6::Quick Qt6::Qml Qt6::DBus Qt6::OpenGL
    Qt6::GuiPrivate
    PkgConfig::WAYLAND_CLIENT
    PkgConfig::MPFR
    PkgConfig::ZLIB
    PkgConfig::GIO
)

# What reads PDF. A file of its own, which only the reader opens: this program is
# also the desktop, and that one should not carry it.
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
add_library(symbiote-pdf MODULE src/pdf/Poppler.cpp)
set_target_properties(symbiote-pdf PROPERTIES PREFIX "" AUTOMOC OFF CXX_VISIBILITY_PRESET hidden)
target_link_libraries(symbiote-pdf PRIVATE Qt6::Core Qt6::Gui PkgConfig::POPPLER)
add_dependencies(symbiote-shell-qt symbiote-pdf)

# Only for checking the shell by script; see main.cpp.
option(SYMBIOTE_TESTING "Let SYMBIOTE_STEPS drive the interface" OFF)
if(SYMBIOTE_TESTING)
    target_compile_definitions(symbiote-shell-qt PRIVATE SYMBIOTE_TESTING)
endif()

install(TARGETS symbiote-shell-qt symbiote-pdf RUNTIME DESTINATION /opt/symbiote/shell-qt LIBRARY DESTINATION /opt/symbiote/shell-qt)
