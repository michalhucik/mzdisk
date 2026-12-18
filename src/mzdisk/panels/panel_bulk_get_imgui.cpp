/**
 * @file panel_bulk_get_imgui.cpp
 * @brief Dotaz "soubor existuje" hromadného Get společný panelům adresáře (ImGui, C++).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cstdio>

extern "C" {
#include "config.h"
#include "dialogs.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_bulk_get_imgui.h"


bool panel_bulk_get_ask ( const char *id, st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src )
{
    const char *name = b->conflict_path;
    char note[PANEL_BULK_GET_PATH_MAX + 128] = "";
    if ( b->ask_pending ) {
        for ( const char *p = b->conflict_path; *p; p++ ) {
            if ( *p == '/' || *p == '\\' ) name = p + 1;
        }
        /* jméno, které Rename vytvoří (stejný výpočet jako mzdisk_config_resolve_export_dup()) */
        char candidate[PANEL_BULK_GET_PATH_MAX];
        if ( mzdisk_config_export_rename_candidate ( b->conflict_path, candidate, (int) sizeof ( candidate ) ) != 0 )
            candidate[0] = '\0';
        mzdisk_dlg_rename_note ( candidate, note, (int) sizeof ( note ) );
    }

    const int choice = mzdisk_dlg_file_exists ( id, &b->ask_pending, name, note, &b->apply_all );
    if ( choice == MZDISK_DLG_DUP_PENDING ) return false;
    return panel_bulk_get_answer ( b, src, ( choice == MZDISK_DLG_DUP_CANCEL ) ? -1 : mzdisk_dlg_dup_to_mode ( choice ),
                                   b->apply_all );
}
