/**
 * @file panel_settings.c
 * @brief Logika Settings okna - inicializace, editační cyklus (záloha, Cancel, Save), reset nastavení,
 *        měřítko UI a jazyky.
 *
 * Obsahuje statická data (názvy jazyků a cesty k vlajkám).
 * Všechny jazyky převzaty z mz800new projektu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include "panels/panel_settings.h"


/* ====================================================================
 *  Statická data - jazyky (odpovídají vlajkám z mz800new)
 * ==================================================================== */


/** @brief Zobrazované názvy jazyků v UTF-8, každý ve svém jazyce (odpovídají lang_idx 0..11). */
static const char * const s_lang_names[PANEL_SETTINGS_LANG_COUNT] = {
    "Auto (system default)",
    "English",
    "Čeština",
    "Deutsch",
    "Español",
    "Français",
    "Italiano",
    "日本語",
    "Nederlands",
    "Polski",
    "Slovenčina",
    "Українська",
};

/** @brief Hodnoty jazyka pro INI soubor (odpovídají lang_idx 0..11). */
static const char * const s_lang_values[PANEL_SETTINGS_LANG_COUNT] = {
    "auto",
    "en",
    "cs",
    "de",
    "es",
    "fr",
    "it",
    "ja",
    "nl",
    "pl",
    "sk",
    "uk",
};

/** @brief Cesty k PNG vlajkám relativně ke kořeni zdrojů (odpovídají lang_idx 0..11). */
static const char * const s_flag_paths[PANEL_SETTINGS_LANG_COUNT] = {
    "ui_resources/imgui/images/flags/globe.png",
    "ui_resources/imgui/images/flags/gb.png",
    "ui_resources/imgui/images/flags/cz.png",
    "ui_resources/imgui/images/flags/de.png",
    "ui_resources/imgui/images/flags/es.png",
    "ui_resources/imgui/images/flags/fr.png",
    "ui_resources/imgui/images/flags/it.png",
    "ui_resources/imgui/images/flags/jp.png",
    "ui_resources/imgui/images/flags/nl.png",
    "ui_resources/imgui/images/flags/pl.png",
    "ui_resources/imgui/images/flags/sk.png",
    "ui_resources/imgui/images/flags/ua.png",
};


/* ====================================================================
 *  Veřejné funkce
 * ==================================================================== */


void panel_settings_init ( st_PANEL_SETTINGS_DATA *data )
{
    if ( data == NULL ) return;  /* audit L-25: defenzivní NULL kontrola */

    data->is_open = false;
    data->snapshot_valid = false;
    data->ui_scale_changed = false;
    data->lang_changed = false;
    data->save_requested = false;
    data->config_dir[0] = '\0';
    data->reset_confirm_open = false;
    data->reset_requested = false;
    data->open_folder_requested = false;
    data->folder_msg = PANEL_SETTINGS_FOLDER_MSG_NONE;
}


void panel_settings_begin_edit ( st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg )
{
    if ( data == NULL || cfg == NULL ) return;

    st_PANEL_SETTINGS_SNAPSHOT *snap = &data->snapshot;
    memset ( snap, 0, sizeof ( *snap ) );
    strncpy ( snap->language, cfg->language, sizeof ( snap->language ) - 1 );
    snap->ui_scale_percent = cfg->ui_scale_percent;
    snap->export_dup_mode = cfg->export_dup_mode;
    snap->dnd_dup_mode = cfg->dnd_dup_mode;
    snap->open_in_new_window = cfg->open_in_new_window;
    data->snapshot_valid = true;
    data->is_open = true;
    data->folder_msg = PANEL_SETTINGS_FOLDER_MSG_NONE;
}


void panel_settings_cancel ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    if ( data == NULL ) return;

    if ( data->snapshot_valid && cfg != NULL ) {
        const st_PANEL_SETTINGS_SNAPSHOT *snap = &data->snapshot;
        /* náhled jazyka a měřítka se už projevil: vrácení musí volající aplikovat */
        if ( strcmp ( cfg->language, snap->language ) != 0 ) data->lang_changed = true;
        if ( cfg->ui_scale_percent != snap->ui_scale_percent ) data->ui_scale_changed = true;

        memset ( cfg->language, 0, sizeof ( cfg->language ) );
        strncpy ( cfg->language, snap->language, sizeof ( cfg->language ) - 1 );
        cfg->ui_scale_percent = snap->ui_scale_percent;
        cfg->export_dup_mode = snap->export_dup_mode;
        cfg->dnd_dup_mode = snap->dnd_dup_mode;
        cfg->open_in_new_window = snap->open_in_new_window;
    }
    data->snapshot_valid = false;
    data->is_open = false;
}


void panel_settings_commit ( st_PANEL_SETTINGS_DATA *data )
{
    if ( data == NULL ) return;

    data->save_requested = true;
    data->snapshot_valid = false;
    data->is_open = false;
}


void panel_settings_config_for_save ( const st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg,
                                      st_MZDISK_CONFIG *out )
{
    if ( data == NULL || cfg == NULL || out == NULL || out == cfg ) return;
    *out = *cfg;
    if ( !data->snapshot_valid ) return;

    /* editace běží: neuložený náhled do INI nepatří */
    const st_PANEL_SETTINGS_SNAPSHOT *snap = &data->snapshot;
    memset ( out->language, 0, sizeof ( out->language ) );
    strncpy ( out->language, snap->language, sizeof ( out->language ) - 1 );
    out->ui_scale_percent = snap->ui_scale_percent;
    out->export_dup_mode = snap->export_dup_mode;
    out->dnd_dup_mode = snap->dnd_dup_mode;
    out->open_in_new_window = snap->open_in_new_window;
}


void panel_settings_merge_external ( st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg,
                                     const st_MZDISK_CONFIG *ext, st_MZDISK_CONFIG *out )
{
    if ( data == NULL || cfg == NULL || ext == NULL || out == NULL ) return;

    /* pracovní kopie: out smí být alias cfg i ext */
    st_MZDISK_CONFIG merged = *ext;
    if ( data->snapshot_valid ) {
        /* externí hodnoty polí okna patří do zálohy (Cancel je vrátí) */
        st_PANEL_SETTINGS_SNAPSHOT *snap = &data->snapshot;
        memset ( snap->language, 0, sizeof ( snap->language ) );
        strncpy ( snap->language, ext->language, sizeof ( snap->language ) - 1 );
        snap->ui_scale_percent = ext->ui_scale_percent;
        snap->export_dup_mode = ext->export_dup_mode;
        snap->dnd_dup_mode = ext->dnd_dup_mode;
        snap->open_in_new_window = ext->open_in_new_window;

        /* náhled okna v cfg zůstává */
        memset ( merged.language, 0, sizeof ( merged.language ) );
        strncpy ( merged.language, cfg->language, sizeof ( merged.language ) - 1 );
        merged.ui_scale_percent = cfg->ui_scale_percent;
        merged.export_dup_mode = cfg->export_dup_mode;
        merged.dnd_dup_mode = cfg->dnd_dup_mode;
        merged.open_in_new_window = cfg->open_in_new_window;
    }
    *out = merged;
}


void panel_settings_reset_config ( const st_MZDISK_CONFIG *cur, st_MZDISK_CONFIG *out )
{
    if ( cur == NULL || out == NULL ) return;

    /* pracovní kopie: out smí být alias cur */
    st_MZDISK_CONFIG reset;
    mzdisk_config_init ( &reset );
    memcpy ( reset.recent_files, cur->recent_files, sizeof ( reset.recent_files ) );
    reset.recent_count = cur->recent_count;
    memcpy ( reset.last_open_dir, cur->last_open_dir, sizeof ( reset.last_open_dir ) );
    memcpy ( reset.last_get_dir, cur->last_get_dir, sizeof ( reset.last_get_dir ) );
    memcpy ( reset.last_put_dir, cur->last_put_dir, sizeof ( reset.last_put_dir ) );
    memcpy ( reset.last_create_dir, cur->last_create_dir, sizeof ( reset.last_create_dir ) );
    /* paměť souborového dialogu: Recent a záložky zůstanou, rozbalení skupin Places je výchozí (z init) */
    memcpy ( reset.recent_dirs, cur->recent_dirs, sizeof ( reset.recent_dirs ) );
    reset.recent_dir_count = cur->recent_dir_count;
    memcpy ( reset.bookmarks, cur->bookmarks, sizeof ( reset.bookmarks ) );
    reset.bookmark_count = cur->bookmark_count;
    *out = reset;
}


void panel_settings_apply_reset ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    if ( data == NULL || cfg == NULL ) return;

    panel_settings_reset_config ( cfg, cfg );
    if ( data->snapshot_valid ) {
        /* R6: záloha = reset, Cancel ani filtr zápisu staré hodnoty nevrátí */
        st_PANEL_SETTINGS_SNAPSHOT *snap = &data->snapshot;
        memset ( snap, 0, sizeof ( *snap ) );
        strncpy ( snap->language, cfg->language, sizeof ( snap->language ) - 1 );
        snap->ui_scale_percent = cfg->ui_scale_percent;
        snap->export_dup_mode = cfg->export_dup_mode;
        snap->dnd_dup_mode = cfg->dnd_dup_mode;
        snap->open_in_new_window = cfg->open_in_new_window;
    }
    data->lang_changed = true;
    data->ui_scale_changed = true;
    data->reset_requested = true;
}


en_PANEL_SETTINGS_FOLDER_MSG panel_settings_reset_msg ( bool saved, bool layout_ok )
{
    if ( !saved ) return PANEL_SETTINGS_FOLDER_MSG_SAVE_FAILED;
    if ( !layout_ok ) return PANEL_SETTINGS_FOLDER_MSG_LAYOUT_FAILED;
    return PANEL_SETTINGS_FOLDER_MSG_RESET_DONE;
}


void panel_settings_save_filter ( const st_MZDISK_CONFIG *cfg, st_MZDISK_CONFIG *out, void *user )
{
    if ( cfg == NULL || out == NULL || out == cfg ) return;
    if ( user == NULL ) {
        *out = *cfg;
        return;
    }
    panel_settings_config_for_save ( (const st_PANEL_SETTINGS_DATA *) user, cfg, out );
}


int panel_settings_lang_str_to_idx ( const char *lang )
{
    for ( int i = 0; i < PANEL_SETTINGS_LANG_COUNT; i++ ) {
        if ( strcmp ( lang, s_lang_values[i] ) == 0 ) return i;
    }
    return 0; /* auto */
}


const char * panel_settings_lang_idx_to_str ( int idx )
{
    if ( idx < 0 || idx >= PANEL_SETTINGS_LANG_COUNT ) return "auto";
    return s_lang_values[idx];
}


const char * const * panel_settings_get_lang_names ( void )
{
    return s_lang_names;
}


const char * const * panel_settings_get_flag_paths ( void )
{
    return s_flag_paths;
}

