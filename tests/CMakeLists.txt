# ===========================================================================
#  Automatizované testy mzdsk projektu
#
#  Adresářová struktura:
#    tests/libs/  - testy knihoven z src/libs/
#    tests/gui/   - testy GUI logiky z src/mzdisk/ (bez SDL3; test_uikit.cpp s headless ImGui)
#    tests/cli/   - CLI integrační testy (bash skripty)
#
#  C testy se kompilují do build-tests/ a linkují .a z build-libs/.
# ===========================================================================

cmake_minimum_required(VERSION 3.16)
project(mzdsk-tests C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra -Wpedantic -pipe)

add_compile_definitions(GENERIC_DRIVER_NO_BASEUI)
add_compile_definitions(GENERIC_DRIVER_FILE_CB)
add_compile_definitions(GENERIC_DRIVER_MEMORY_CB)

# Include cesty:
#   src/          - pro "libs/dsk/dsk.h" atd.
#   src/mzdisk/   - pro "config.h", "panels/..." (GUI testy)
#   tests/        - pro "test_framework.h"
set(MZDSK_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../src)
include_directories(${MZDSK_SRC_DIR})
include_directories(${MZDSK_SRC_DIR}/mzdisk)
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Předkompilované knihovny z build-libs/
set(MZDSK_LIBS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../build-libs)

# Linker macOS (ld64) volby --start-group/--end-group nezná; statické
# knihovny prochází opakovaně sám, takže se na Apple platformě vynechávají.
if(APPLE)
    set(MZDSK_LINK_GROUP_START "")
    set(MZDSK_LINK_GROUP_END "")
else()
    set(MZDSK_LINK_GROUP_START "-Wl,--start-group")
    set(MZDSK_LINK_GROUP_END "-Wl,--end-group")
endif()

set(MZDSK_ALL_LIBS
    ${MZDSK_LINK_GROUP_START}
    ${MZDSK_LIBS_DIR}/libmzdsk_detect.a
    ${MZDSK_LIBS_DIR}/libmzdsk_global.a
    ${MZDSK_LIBS_DIR}/libmzdsk_ipldisk.a
    ${MZDSK_LIBS_DIR}/libmzdsk_cpm.a
    ${MZDSK_LIBS_DIR}/libmzdsk_mrs.a
    ${MZDSK_LIBS_DIR}/libmzdsk_hexdump.a
    ${MZDSK_LIBS_DIR}/libmzdsk_tools.a
    ${MZDSK_LIBS_DIR}/liboutput_format.a
    ${MZDSK_LIBS_DIR}/libdsk.a
    ${MZDSK_LIBS_DIR}/libmzdsk_qd.a
    ${MZDSK_LIBS_DIR}/libqd.a
    ${MZDSK_LIBS_DIR}/libmzf.a
    ${MZDSK_LIBS_DIR}/libgeneric_driver.a
    ${MZDSK_LIBS_DIR}/libendianity.a
    ${MZDSK_LIBS_DIR}/libsharpmz_ascii.a
    ${MZDSK_LINK_GROUP_END}
)

# Na Windows (MSYS2/MinGW) je gettext v separátní libintl.dll,
# na Linuxu je součástí glibc - není potřeba explicitně linkovat.
# Na macOS libintl v systému není; bere se z gettextu (např. Homebrew,
# keg-only - cestu předat přes CMAKE_PREFIX_PATH). GUI testy ji potřebují
# kvůli panel_*.c, které includují i18n.h.
if(WIN32)
    list(APPEND MZDSK_ALL_LIBS intl)
elseif(APPLE)
    find_package(Intl REQUIRED)
    include_directories(${Intl_INCLUDE_DIRS})
    list(APPEND MZDSK_ALL_LIBS ${Intl_LIBRARIES})
endif()

# Matematická knihovna: v Linuxu a BSD je libm samostatná a C testy linkované
# přes gcc ji potřebují kvůli panel_settings.c (lroundf). C++ testy ji dostanou
# od g++ samy, MinGW má matematické funkce v CRT a macOS v libSystem.
if(UNIX AND NOT APPLE)
    list(APPEND MZDSK_ALL_LIBS m)
endif()

# memory_driver.c - standalone verze s realloc podporou
set(MEMORY_DRIVER_SRC ${MZDSK_SRC_DIR}/libs/generic_driver/memory_driver.c)

# GUI zdrojáky
set(MZDSK_GUI_SRC_DIR ${MZDSK_SRC_DIR}/mzdisk)


# =====================================================================
#  Knihovní testy (tests/libs/)
# =====================================================================

add_executable(test_dsk_tools libs/test_dsk_tools.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_dsk_tools ${MZDSK_ALL_LIBS})

add_executable(test_memory_driver libs/test_memory_driver.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_memory_driver ${MZDSK_ALL_LIBS})

add_executable(test_detect libs/test_detect.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_detect ${MZDSK_ALL_LIBS})

add_executable(test_cpm libs/test_cpm.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_cpm ${MZDSK_ALL_LIBS})

add_executable(test_mrs libs/test_mrs.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_mrs ${MZDSK_ALL_LIBS})

add_executable(test_fsmz libs/test_fsmz.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_fsmz ${MZDSK_ALL_LIBS})

add_executable(test_sharpmz_ascii libs/test_sharpmz_ascii.c)
target_link_libraries(test_sharpmz_ascii ${MZDSK_ALL_LIBS})

add_executable(test_mzf libs/test_mzf.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_mzf ${MZDSK_ALL_LIBS})

add_executable(test_qd libs/test_qd.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_qd ${MZDSK_ALL_LIBS})

add_executable(test_mzdsk_qd libs/test_mzdsk_qd.c)
target_link_libraries(test_mzdsk_qd ${MZDSK_ALL_LIBS})

add_executable(test_endianity libs/test_endianity.c)
target_link_libraries(test_endianity ${MZDSK_ALL_LIBS})

add_executable(test_output_format libs/test_output_format.c)
target_link_libraries(test_output_format ${MZDSK_ALL_LIBS})

add_executable(test_mzdsk_global libs/test_mzdsk_global.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_mzdsk_global ${MZDSK_ALL_LIBS})

add_executable(test_mzdsk_tools libs/test_mzdsk_tools.c ${MEMORY_DRIVER_SRC})
target_link_libraries(test_mzdsk_tools ${MZDSK_ALL_LIBS})

add_executable(test_mzdsk_hexdump libs/test_mzdsk_hexdump.c)
target_link_libraries(test_mzdsk_hexdump ${MZDSK_ALL_LIBS})


# =====================================================================
#  GUI testy (tests/gui/) - panel .c soubory bez ImGui závislostí
# =====================================================================

add_executable(test_gui_fs_utf8 gui/test_fs_utf8.c ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)

add_executable(test_gui_config_paths gui/test_config_paths.c ${MZDSK_GUI_SRC_DIR}/config_paths.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)

add_executable(test_gui_config gui/test_config.c ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)
target_link_libraries(test_gui_config ${MZDSK_ALL_LIBS})

add_executable(test_gui_dir_memory gui/test_dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)
target_link_libraries(test_gui_dir_memory ${MZDSK_ALL_LIBS})

add_executable(test_gui_panel_settings gui/test_panel_settings.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_settings.c
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/config_paths.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)
target_link_libraries(test_gui_panel_settings ${MZDSK_ALL_LIBS})

add_executable(test_gui_panel_geometry gui/test_panel_geometry.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_geometry.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_geometry ${MZDSK_ALL_LIBS})

# dialogs.c: chyby operací Boot Sectoru jdou do chybového modálu (pre-flight D5, N2);
# panel_dir.c kvůli panel_boot_toolbar_plan() (sdílené panel_dir_toolbar_wrap())
add_executable(test_gui_panel_boot gui/test_panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_boot ${MZDSK_ALL_LIBS})

# dialogs.c: chyba zápisu Hexdumpu jde do chybového modálu (pre-flight D5, N2)
add_executable(test_gui_panel_hexdump gui/test_panel_hexdump.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_hexdump.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_hexdump ${MZDSK_ALL_LIBS})

add_executable(test_gui_panel_dir gui/test_panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c)
target_link_libraries(test_gui_panel_dir ${MZDSK_ALL_LIBS})

# Hromadný Get společný panelům adresáře (bugy 2026-12-17-003 a 2026-12-17-006)
add_executable(test_gui_panel_bulk_get gui/test_panel_bulk_get.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_bulk_get.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)
target_link_libraries(test_gui_panel_bulk_get ${MZDSK_ALL_LIBS})

# dialogs.c: řádky chyb hromadných operací "jméno: důvod" (mzdisk_dlg_append_line(), mzdisk_dlg_res_reason())
add_executable(test_gui_panel_fsmz gui/test_panel_fsmz.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_fsmz.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_fsmz ${MZDSK_ALL_LIBS})

add_executable(test_gui_panel_cpm gui/test_panel_cpm.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_cpm.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_cpm ${MZDSK_ALL_LIBS})

# dialogs.c: řádky chyb Delete "JMÉNO.PŘÍPONA: důvod" (mzdisk_dlg_append_line(), mzdisk_dlg_res_reason())
add_executable(test_gui_panel_mrs gui/test_panel_mrs.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_mrs.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_mrs ${MZDSK_ALL_LIBS})

add_executable(test_gui_panel_map gui/test_panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_map ${MZDSK_ALL_LIBS})

# Model Info: obsazenost z modelu Block Map, bootstrap přes panel_boot_classify();
# dialogs.c a panel_dir.c kvůli panel_boot.c (pre-flight D5, N2; panel_boot_toolbar_plan())
add_executable(test_gui_panel_info gui/test_panel_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_info ${MZDSK_ALL_LIBS})

# Model Info Quick Disku (etapa A, úkol 6): souhrn, volné místo a nálezy z dokumentu mzdsk_qd
add_executable(test_gui_panel_qd_info gui/test_panel_qd_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_info.c)
target_link_libraries(test_gui_panel_qd_info ${MZDSK_ALL_LIBS})

# Track Quick Disku (etapa A, úkol 10): model mapy stopy, tabulky bloků, vlastníků, CRC a zvětšení
add_executable(test_gui_panel_qd_track gui/test_panel_qd_track.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_track.c)
target_link_libraries(test_gui_panel_qd_track ${MZDSK_ALL_LIBS})

# dialogs.c kvůli panel_hexdump.c (pre-flight D5, N2), panel_dir.c kvůli panel_hexdump_toolbar_plan()
add_executable(test_gui_panel_raw_io gui/test_panel_raw_io.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_raw_io.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_hexdump.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_raw_io ${MZDSK_ALL_LIBS})

# Session test - vyžaduje kompilaci všech panel .c souborů
set(MZDSK_ALL_PANELS
    ${MZDSK_GUI_SRC_DIR}/disk_session.c
    ${MZDSK_GUI_SRC_DIR}/bg_job.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_maint.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_track.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_hex.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_hexdump.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_geometry.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_fsmz.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_cpm.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_mrs.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_raw_io.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_settings.c
    # config.c kvůli panel_settings_reset_config() (mzdisk_config_init), fs_utf8.c kvůli config.c (R-P1)
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
)

add_executable(test_gui_session gui/test_session.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_session ${MZDSK_ALL_LIBS})
# MZDISK_TEST_LOCALE_DIR: přeložené .mo z `make gui` (locale/); bez nich test msgid v last_op v de jen ohlásí přeskočení
target_compile_definitions(test_gui_session PRIVATE
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")

add_executable(test_gui_dragdrop gui/test_dragdrop.c
    ${MZDSK_GUI_SRC_DIR}/dragdrop.c
    ${MZDSK_GUI_SRC_DIR}/dnd_plan.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_dragdrop ${MZDSK_ALL_LIBS})

# Přesun s Quick Diskem (etapa B, úkol 8): plán, dotaz ztráty údajů, provedení s návratem obou oken
add_executable(test_gui_dnd_plan gui/test_dnd_plan.c
    ${MZDSK_GUI_SRC_DIR}/dragdrop.c
    ${MZDSK_GUI_SRC_DIR}/dnd_plan.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_dnd_plan ${MZDSK_ALL_LIBS})

# Directory Quick Disku (etapa A, úkol 7): model panelu a Put přes dnd_import_files() do session s obrazem QD
add_executable(test_gui_panel_qd gui/test_panel_qd.c
    ${MZDSK_GUI_SRC_DIR}/dragdrop.c
    ${MZDSK_GUI_SRC_DIR}/dnd_plan.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd ${MZDSK_ALL_LIBS})

# Maintenance Quick Disku (etapa A, úkol 8): Check, Convert copy a Format nad dokumentem a session s obrazem QD
add_executable(test_gui_panel_qd_maint gui/test_panel_qd_maint.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd_maint ${MZDSK_ALL_LIBS})

# Hexdump Quick Disku: pohled, hledání, export rozsahu a editace kopie; session (MZDSK_ALL_PANELS) kvůli
# stráži neuložené editace a uložení kopie přes panel_qd_maint.c
add_executable(test_gui_panel_qd_hex gui/test_panel_qd_hex.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd_hex ${MZDSK_ALL_LIBS})

# dialogs.c: text selhání uložení MRS a Quick Disku s cestou obnovovací kopie (mzdisk_dlg_save_failure_text());
# session (MZDSK_ALL_PANELS) kvůli testu, že selhání nového Quick Disku nezmění dokument okna
add_executable(test_gui_panel_create gui/test_panel_create.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_create.c
    ${MZDSK_ALL_PANELS}
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_create ${MZDSK_ALL_LIBS})

add_executable(test_gui_bg_job gui/test_bg_job.c ${MZDSK_GUI_SRC_DIR}/bg_job.c)
target_link_libraries(test_gui_bg_job ${MZDSK_ALL_LIBS})

add_executable(test_gui_dialogs gui/test_dialogs.c ${MZDSK_GUI_SRC_DIR}/dialogs.c)
target_link_libraries(test_gui_dialogs ${MZDSK_ALL_LIBS})

add_executable(test_gui_shot_mode gui/test_shot_mode.c ${MZDSK_GUI_SRC_DIR}/shot_mode.c)

add_executable(test_gui_app_frame gui/test_app_frame.c ${MZDSK_GUI_SRC_DIR}/app_frame.c)

add_executable(test_gui_help_keys gui/test_help_keys.c ${MZDSK_GUI_SRC_DIR}/help_keys.c)

add_executable(test_gui_x11_support gui/test_x11_support.c ${MZDSK_GUI_SRC_DIR}/x11_support.c)

add_executable(test_gui_launch gui/test_launch.c ${MZDSK_GUI_SRC_DIR}/launch.c)

add_executable(test_gui_instance_link gui/test_instance_link.c ${MZDSK_GUI_SRC_DIR}/instance_link.c)

# =====================================================================
#  Sdílený UI modul uikit (src/mzdisk/libs/uikit) - headless testy
#
#  ImGui se kompiluje bez backendů (žádné SDL3 ani OpenGL) do statické
#  knihovny; testuje se část uikit bez závislosti na ImGuiFileDialog
#  (měřítko, téma, písma, UTF-8 pomocné funkce, posuvník a přepínač lišty).
# =====================================================================

set(MZDISK_IMGUI_DIR ${MZDSK_GUI_SRC_DIR}/libs/imgui)
set(MZDISK_UIKIT_DIR ${MZDSK_GUI_SRC_DIR}/libs/uikit)

add_library(imgui_headless STATIC
    ${MZDISK_IMGUI_DIR}/imgui.cpp
    ${MZDISK_IMGUI_DIR}/imgui_draw.cpp
    ${MZDISK_IMGUI_DIR}/imgui_tables.cpp
    ${MZDISK_IMGUI_DIR}/imgui_widgets.cpp
)
target_include_directories(imgui_headless PUBLIC ${MZDISK_IMGUI_DIR})
target_compile_options(imgui_headless PRIVATE -w)

add_executable(test_gui_uikit gui/test_uikit.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp)
target_link_libraries(test_gui_uikit imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_uikit PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")

# Render vrstvy dialogů (dialogs_imgui.cpp) - headless ImGui jako test_gui_uikit,
# navíc ui_form, ui_widgets, ui_table_tool (patička, zaškrtávátko, modály)
# a gettext (i18n.h, _L()).
add_executable(test_gui_dialogs_imgui gui/test_dialogs_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp)
target_link_libraries(test_gui_dialogs_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_dialogs_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")

# Dotazy při ukládání více oken (save_flow_imgui.cpp): pořadí modálů při ukončení nad skutečnými session
# a soubory DSK, klávesnicí i myší - headless ImGui jako test_gui_dialogs_imgui.
add_executable(test_gui_save_flow_imgui gui/test_save_flow_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_ALL_PANELS}
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/save_flow_imgui.cpp
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_save_flow_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_save_flow_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")

# Klávesy sdíleného vzoru adresáře (panel_dir_imgui.cpp) - headless ImGui jako
# test_gui_dialogs_imgui, navíc logika adresáře a akord Ctrl (app_frame.c).
add_executable(test_gui_panel_dir_imgui gui/test_panel_dir_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp)
target_link_libraries(test_gui_panel_dir_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_dir_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")

# Klávesy Block Map (panel_map_imgui.cpp) - headless ImGui jako test_gui_panel_dir_imgui;
# buňku jména FSMZ (panel_fsmz_imgui.cpp) nahrazuje test, model se skládá bez disku.
add_executable(test_gui_panel_map_imgui gui/test_panel_map_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp)
target_link_libraries(test_gui_panel_map_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_map_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")


# Panel Info (panel_info_imgui.cpp): karty podle stavu disku, busy, úzké okno - headless ImGui
# jako test_gui_panel_map_imgui; model Info ze skutečného disku v paměti (gui/fx_disk.h).
add_executable(test_gui_panel_info_imgui gui/test_panel_info_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_info_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/mzname_display_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_info_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_info_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui")


# Panel Geometry (panel_geometry_imgui.cpp): šipky tabulky stop, busy, řádek výsledku
# panel_maint_result_line() - headless ImGui jako test_gui_panel_map_imgui; geometrie bez disku.
add_executable(test_gui_panel_geometry_imgui gui/test_panel_geometry_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/bg_job.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_maint_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_geometry.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_geometry_imgui.cpp)
target_link_libraries(test_gui_panel_geometry_imgui imgui_headless ${MZDSK_ALL_LIBS})
# MZDISK_TEST_LOCALE_DIR: přeložené .mo z `make gui` (locale/); bez nich test důvodu v cs a de jen ohlásí přeskočení
target_compile_definitions(test_gui_panel_geometry_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Panel Hexdump (panel_hexdump_imgui.cpp): inspektor, klávesy, Ctrl+Enter, #41, lišta v úzkém okně,
# klávesy bez navigace ImGui - headless ImGui jako test_gui_panel_info_imgui; FSMZ disk v paměti (gui/fx_disk.h).
add_executable(test_gui_panel_hexdump_imgui gui/test_panel_hexdump_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_raw_io.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_hexdump.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_hexdump_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/help_keys.c
    ${MZDSK_GUI_SRC_DIR}/panels/hex_keys_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_hexdump_imgui imgui_headless ${MZDSK_ALL_LIBS})
# MZDISK_TEST_LOCALE_DIR: přeložené .mo z `make gui` (locale/); bez nich test lišty v de a uk jen ohlásí přeskočení
target_compile_definitions(test_gui_panel_hexdump_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Panel Track Quick Disku (panel_qd_track_imgui.cpp): úzké okno, detail, stavy bez bloků a s chráněným
# blokem - headless ImGui jako test_gui_panel_map_imgui; dokumenty v paměti (gui/fx_qd.h).
add_executable(test_gui_panel_qd_track_imgui gui/test_panel_qd_track_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_info.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_track.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_track_imgui.cpp)
target_link_libraries(test_gui_panel_qd_track_imgui imgui_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_qd_track_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# ImGuiFileDialog nad headless ImGui (ruling N1 dávky D5): stejné zdroje a volby jako knihovny igfd
# a imwidgets GUI (src/mzdisk/CMakeLists.txt; konfigurace IGFD kreslí tlačítka a combo z ImWidgets),
# jen linkuje imgui_headless místo imgui s backendy. Panel Boot Sector kreslí souborové dialogy Get
# a Put každý snímek (ImGuiFileDialog::Display()).
add_library(igfd_headless STATIC
    ${MZDSK_GUI_SRC_DIR}/libs/igfd/ImGuiFileDialog.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/imwidgets/ImWidgets.cpp)
target_include_directories(igfd_headless PUBLIC ${MZDSK_GUI_SRC_DIR}/libs/igfd ${MZDSK_GUI_SRC_DIR}/libs/imwidgets)
target_include_directories(igfd_headless PRIVATE ${MZDSK_GUI_SRC_DIR})
target_link_libraries(igfd_headless PUBLIC imgui_headless)
target_compile_options(igfd_headless PRIVATE -w)


# Panel Boot Sector (panel_boot_imgui.cpp): karty podle FS, společný sloupec hodnot, zakázaná karta
# BOTTOM BOOTSTRAP, úzké okno, zkracování lišty, F2 a Delete (K22), zavření souborového dialogu
# panelu po přepnutí panelu (file_dialogs_imgui.cpp, M7 D6) a výběr dialogu Put s napsaným jménem
# (mzdisk_file_dialog_pick(), bug 2026-12-15-002) - headless ImGui jako
# test_gui_panel_info_imgui; model ze skutečného disku v paměti (gui/fx_disk.h). file_places_imgui.cpp
# kvůli hooku mzdisk_places_before_open() před OpenDialog.
add_executable(test_gui_panel_boot_imgui gui/test_panel_boot_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c
    ${MZDSK_GUI_SRC_DIR}/dialogs.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map.c
    ${MZDSK_GUI_SRC_DIR}/panels/cpm_names.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_boot_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/mzname_display_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_boot_imgui imgui_headless igfd_headless ${MZDSK_ALL_LIBS})
# MZDISK_TEST_LOCALE_DIR: přeložené .mo z `make gui` (locale/); bez nich test karet v 10 jazycích jen ohlásí přeskočení
target_compile_definitions(test_gui_panel_boot_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Directory Quick Disku (panel_qd_imgui.cpp): klávesy a potvrzení modálů nabídky More (Change order, Put raw
# data, Import MZT, Replace) - headless ImGui a IGFD jako test_gui_panel_boot_imgui; MZDSK_ALL_PANELS kvůli
# dragdrop.c a kontrole cíle v disk_session.c, dokumenty v paměti (gui/fx_qd.h).
add_executable(test_gui_panel_qd_imgui gui/test_panel_qd_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_ALL_PANELS}
    ${MZDSK_GUI_SRC_DIR}/dragdrop.c
    ${MZDSK_GUI_SRC_DIR}/dnd_plan.c
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_bulk_get.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_bulk_get_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/mzname_display_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd_imgui imgui_headless igfd_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_qd_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Maintenance Quick Disku (panel_qd_maint_imgui.cpp): modál Recover v nízkém a úzkém okně a bez nalezených
# souborů, pravé hrany tlačítek karet - headless ImGui a IGFD jako test_gui_panel_qd_imgui.
add_executable(test_gui_panel_qd_maint_imgui gui/test_panel_qd_maint_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_ALL_PANELS}
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_maint_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_maint_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/mzname_display_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd_maint_imgui imgui_headless igfd_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_qd_maint_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Hexdump Quick Disku (panel_qd_hex_imgui.cpp): Ctrl+F a F3, editace klávesami, dotaz na neuloženou editaci,
# lišta v úzkém okně - headless ImGui a IGFD jako test_gui_panel_qd_imgui.
add_executable(test_gui_panel_qd_hex_imgui gui/test_panel_qd_hex_imgui.cpp
    ${MZDISK_UIKIT_DIR}/ui_scale.cpp
    ${MZDISK_UIKIT_DIR}/ui_theme.cpp
    ${MZDISK_UIKIT_DIR}/ui_fonts.cpp
    ${MZDISK_UIKIT_DIR}/ui_font_loader.cpp
    ${MZDISK_UIKIT_DIR}/ui_utf8.cpp
    ${MZDISK_UIKIT_DIR}/ui_form.cpp
    ${MZDISK_UIKIT_DIR}/ui_widgets.cpp
    ${MZDISK_UIKIT_DIR}/ui_table_tool.cpp
    ${MZDSK_ALL_PANELS}
    ${MZDSK_GUI_SRC_DIR}/dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/app_frame.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_dir_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_map_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/panel_qd_hex_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/help_keys.c
    ${MZDSK_GUI_SRC_DIR}/panels/hex_keys_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_dialogs_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/panels/mzname_display_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/libs/mzglyphs/mzglyphs.c
    ${MZDSK_GUI_SRC_DIR}/libs/mz_vcode/mz_vcode.c
    ${MEMORY_DRIVER_SRC})
target_link_libraries(test_gui_panel_qd_hex_imgui imgui_headless igfd_headless ${MZDSK_ALL_LIBS})
target_compile_definitions(test_gui_panel_qd_hex_imgui PRIVATE
    MZDISK_TEST_UI_RES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../ui_resources/imgui"
    MZDISK_TEST_LOCALE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../locale")


# Kopie ImGuiFileDialog z emulátoru (src/mzdisk/libs/igfd): výpis složky s diakritikou a skupina Bookmarks
# nad headless ImGui bez SDL3 a bez okna.
add_executable(test_gui_igfd_utf8 gui/test_igfd_utf8.cpp ${MZDSK_GUI_SRC_DIR}/fs_utf8.c)
target_link_libraries(test_gui_igfd_utf8 imgui_headless igfd_headless ${MZDSK_ALL_LIBS})


# Synchronizace záložek, Recent a rozbalení skupin Places mezi konfigurací a IGFD
# (file_places_imgui.cpp) nad headless ImGui a kopií IGFD; konfigurace jen v paměti,
# panel_settings.c kvůli panel_settings_reset_config() (Reset Settings).
add_executable(test_gui_file_places_imgui gui/test_file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/file_places_imgui.cpp
    ${MZDSK_GUI_SRC_DIR}/dir_memory.c
    ${MZDSK_GUI_SRC_DIR}/config.c
    ${MZDSK_GUI_SRC_DIR}/config_paths.c
    ${MZDSK_GUI_SRC_DIR}/fs_utf8.c
    ${MZDSK_GUI_SRC_DIR}/panels/panel_settings.c)
target_link_libraries(test_gui_file_places_imgui imgui_headless igfd_headless ${MZDSK_ALL_LIBS})
