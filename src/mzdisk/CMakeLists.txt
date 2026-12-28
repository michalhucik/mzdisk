# ===========================================================================
#  mzdisk GUI - SDL3 + OpenGL + ImGui (docking + multi-viewport)
#
#  Linkuje proti předkompilovaným mzdsk knihovnám z build-libs/.
#  Volá se přes "cmake --preset gui".
# ===========================================================================

cmake_minimum_required(VERSION 3.16)
project(mzdisk-gui C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra -Wpedantic -pipe)
add_link_options(-pipe)

add_compile_definitions(GENERIC_DRIVER_NO_BASEUI)
add_compile_definitions(GENERIC_DRIVER_FILE_CB)
add_compile_definitions(GENERIC_DRIVER_MEMORY_CB)

# Include path pro hlavičky mzdsk knihoven
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/..)

# Cesta k předkompilovaným mzdsk .a souborům
set(MZDSK_LIBS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../build-libs)

# Linker macOS (ld64) volby --start-group/--end-group nezná; statické
# knihovny prochází opakovaně sám, takže se na Apple platformě vynechávají.
if(APPLE)
    set(MZDSK_LINK_GROUP_START "")
    set(MZDSK_LINK_GROUP_END "")
else()
    set(MZDSK_LINK_GROUP_START "-Wl,--start-group")
    set(MZDSK_LINK_GROUP_END "-Wl,--end-group")
endif()

# Všechny mzdsk knihovny jako link group (řeší vzájemné závislosti statických .a)
set(MZDSK_ALL_LIBS
    ${MZDSK_LINK_GROUP_START}
    ${MZDSK_LIBS_DIR}/libmzdsk_detect.a
    ${MZDSK_LIBS_DIR}/libmzdsk_cpm.a
    ${MZDSK_LIBS_DIR}/libmzdsk_mrs.a
    ${MZDSK_LIBS_DIR}/libmzdsk_ipldisk.a
    ${MZDSK_LIBS_DIR}/libmzdsk_global.a
    ${MZDSK_LIBS_DIR}/libmzdsk_hexdump.a
    ${MZDSK_LIBS_DIR}/libmzdsk_tools.a
    ${MZDSK_LIBS_DIR}/liboutput_format.a
    ${MZDSK_LIBS_DIR}/libdsk.a
    ${MZDSK_LIBS_DIR}/libmzdsk_qd.a
    ${MZDSK_LIBS_DIR}/libqd.a
    ${MZDSK_LIBS_DIR}/libmzf.a
    ${MZDSK_LIBS_DIR}/libendianity.a
    ${MZDSK_LIBS_DIR}/libsharpmz_ascii.a
    ${MZDSK_LIBS_DIR}/libgeneric_driver.a
    ${MZDSK_LINK_GROUP_END}
)

# Binárka přímo do kořene build adresáře
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# --- Závislosti ---

find_package(SDL3 REQUIRED)
find_package(OpenGL REQUIRED)

if(APPLE)
    # macOS: libintl v systému není, bere se z gettextu (např. Homebrew,
    # keg-only - cestu předat přes CMAKE_PREFIX_PATH) včetně hlavičky.
    find_package(Intl REQUIRED)
    include_directories(${Intl_INCLUDE_DIRS})
    set(INTL_LIBRARY ${Intl_LIBRARIES})
    # OpenGL je na macOS označené jako zastaralé, varování by zakryla ostatní.
    add_compile_definitions(GL_SILENCE_DEPRECATION)
else()
    find_library(INTL_LIBRARY intl)
endif()
if(NOT INTL_LIBRARY)
    # V glibc (Linux) je gettext přímo v libc a samostatná libintl tam není
    # potřeba; varovat jen tam, kde gettext chybí úplně. Zkouší se překlad
    # i slinkování skutečného volání: GNU libintl.h může gettext definovat
    # jako makro (libintl_gettext) a pouhá kontrola symbolu by pak prošla
    # bez knihovny.
    include(CheckCSourceCompiles)
    check_c_source_compiles("
#include <libintl.h>
int main ( void ) { return gettext ( \"\" ) == 0; }
" MZDISK_GETTEXT_IN_LIBC)
    if(NOT MZDISK_GETTEXT_IN_LIBC)
        message(WARNING "libintl not found, i18n will not work")
    endif()
    set(INTL_LIBRARY "")
endif()

# --- ImGui (statická knihovna) ---

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/imgui)

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)
target_link_libraries(imgui PUBLIC SDL3::SDL3 OpenGL::GL)
target_compile_options(imgui PRIVATE -w)

# Sonda UI pro externí harness (devtools/gui-harness/): zvláštní build `make gui-probe`
# do build-gui-probe/. Zapne háčky ImGui Test Engine (bez knihovny Test Engine)
# a přidá src/mzdisk/ui_probe.cpp. Produkční build (výchozí OFF) se nemění.
option(MZDSK_UI_PROBE "Build with UI probe for the GUI test harness" OFF)
if(MZDSK_UI_PROBE)
    target_compile_definitions(imgui PUBLIC IMGUI_ENABLE_TEST_ENGINE MZDSK_UI_PROBE)
endif()

# --- ImGuiFileDialog (statická knihovna) ---

set(IGFD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/igfd)

add_library(igfd STATIC
    ${IGFD_DIR}/ImGuiFileDialog.cpp
)
target_include_directories(igfd PUBLIC ${IGFD_DIR})
target_include_directories(igfd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(igfd PUBLIC imgui)
target_compile_options(igfd PRIVATE -w)

# --- ImWidgets (statická knihovna) ---

set(IMWIDGETS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/imwidgets)

add_library(imwidgets STATIC
    ${IMWIDGETS_DIR}/ImWidgets.cpp
)
target_include_directories(imwidgets PUBLIC ${IMWIDGETS_DIR})
target_include_directories(imwidgets PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(imwidgets PUBLIC imgui)
target_compile_options(imwidgets PRIVATE -w)

# --- mzdisk GUI binárka ---

# --- Windows ikona (.rc -> .o přes windres) ---

if(WIN32)
    enable_language(RC)
    set(MZDISK_RC mzdisk.rc)
endif()

add_executable(mzdisk
    main.c
    launch.c
    instance_link.c
    shot_mode.c
    app_frame.c
    app_frame_imgui.cpp
    help_keys.c
    x11_support.c
    x11_support_imgui.cpp
    ${MZDISK_RC}
    disk_session.c
    bg_job.c
    panels/panel_info.c
    panels/panel_info_imgui.cpp
    panels/panel_qd_info.c
    panels/panel_qd_info_imgui.cpp
    panels/panel_qd.c
    panels/panel_qd_imgui.cpp
    panels/panel_qd_maint.c
    panels/panel_qd_maint_imgui.cpp
    panels/panel_qd_track.c
    panels/panel_qd_track_imgui.cpp
    panels/panel_qd_hex.c
    panels/panel_qd_hex_imgui.cpp
    panels/mzname_display_imgui.cpp
    panels/panel_map.c
    panels/panel_map_imgui.cpp
    panels/cpm_names.c
    panels/panel_hexdump.c
    panels/hex_keys_imgui.cpp
    panels/panel_hexdump_imgui.cpp
    panels/panel_dir.c
    panels/panel_bulk_get.c
    panels/panel_bulk_get_imgui.cpp
    panels/panel_dir_imgui.cpp
    panels/panel_maint_imgui.cpp
    panels/panel_fsmz.c
    panels/panel_fsmz_imgui.cpp
    panels/panel_cpm.c
    panels/panel_cpm_imgui.cpp
    panels/panel_mrs.c
    panels/panel_mrs_imgui.cpp
    panels/panel_geometry.c
    panels/panel_geometry_imgui.cpp
    panels/panel_boot.c
    panels/panel_boot_imgui.cpp
    panels/panel_create.c
    panels/panel_create_imgui.cpp
    panels/panel_raw_io.c
    panels/panel_raw_io_imgui.cpp
    panels/panel_settings.c
    panels/panel_settings_imgui.cpp
    config.c
    dir_memory.c
    config_paths.c
    fs_utf8.c
    dialogs.c
    dialogs_imgui.cpp
    file_dialogs_imgui.cpp
    save_flow_imgui.cpp
    file_places_imgui.cpp
    dragdrop.c
    dnd_plan.c
    texture_utils.cpp
    app_imgui.cpp
    libs/mzglyphs/mzglyphs.c
    libs/mz_vcode/mz_vcode.c
    libs/uikit/ui_scale.cpp
    libs/uikit/ui_theme.cpp
    libs/uikit/ui_fonts.cpp
    libs/uikit/ui_font_loader.cpp
    libs/uikit/ui_utf8.cpp
    libs/uikit/ui_window.cpp
    libs/uikit/ui_form.cpp
    libs/uikit/ui_widgets.cpp
    libs/uikit/ui_table_tool.cpp
)

if(MZDSK_UI_PROBE)
    target_sources(mzdisk PRIVATE ui_probe.cpp)
endif()

target_include_directories(mzdisk PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/libs/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/libs/imgui/backends
)

target_link_libraries(mzdisk PRIVATE
    imgui
    igfd
    imwidgets
    # mzdsk knihovny (předkompilované v build-libs/)
    ${MZDSK_ALL_LIBS}
    # systémové
    SDL3::SDL3
    OpenGL::GL
    ${INTL_LIBRARY}
)

if(WIN32)
    target_link_options(mzdisk PRIVATE -mwindows)
endif()

if(APPLE)
    # Nabídku na macOS zakládá SDL, upravit ji jde jen přes AppKit.
    # mac_menu.mm, mac_menu.hpp i test jsou beze změny z TapeMZ (tmz-format d11a51b), oprav je tam.
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    target_sources(mzdisk PRIVATE mac_menu.mm)
    target_link_libraries(mzdisk PRIVATE "-framework AppKit")
    # Potřebuje přihlášenou plochu, proto není v `make test`; spouští ho krok CI.
    add_executable(test_mac_menu EXCLUDE_FROM_ALL ../../tests/gui/test_mac_menu.mm mac_menu.mm)
    target_include_directories(test_mac_menu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_mac_menu PRIVATE SDL3::SDL3 "-framework AppKit")
endif()
