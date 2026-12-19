/**
 * @file app_frame.c
 * @brief Čistá logika rámu aplikace (bez ImGui) - viz app_frame.h.
 */

#include <string.h>
#include "app_frame.h"
#include "config.h"
#include "disk_session.h"
#include "i18n.h"
#include "libs/uikit/ui_scale.h"

/** @brief Maximální počet zobrazených nedávných souborů. */
#define FRAME_RECENT_MAX 6

/** @brief Minimální šířka navigace v logických px. */
#define FRAME_NAV_MIN_WIDTH 200.0f

/** @brief Rezerva k nejširšímu popisku (ikona, odsazení) v logických px. */
#define FRAME_NAV_PADDING 60.0f

/*
 * Kódy ikon jsou zkopírované z src/mzdisk/libs/uikit/IconsLucide.h
 * (hlavičku nevkládáme, aby se test linkoval bez uikit).
 */
#define FRAME_ICON_INFO         "\xee\x83\xb9"  /* ICON_LC_INFO */
#define FRAME_ICON_DISC         "\xee\x82\xaf"  /* ICON_LC_DISC */
#define FRAME_ICON_CIRCLE_PLAY  "\xee\x82\x80"  /* ICON_LC_CIRCLE_PLAY */
#define FRAME_ICON_GRID_3X3     "\xee\x83\xa9"  /* ICON_LC_GRID_3X3 */
#define FRAME_ICON_BINARY       "\xee\x87\xb2"  /* ICON_LC_BINARY */
#define FRAME_ICON_FOLDER       "\xee\x83\x97"  /* ICON_LC_FOLDER */
#define FRAME_ICON_WRENCH       "\xee\x86\xb1"  /* ICON_LC_WRENCH */
#define FRAME_ICON_ACTIVITY     "\xee\x80\xb8"  /* ICON_LC_ACTIVITY (U+E038, Track Quick Disku) */

/** @brief Počet položek navigace (MZDISK_TAB_COUNT bez Geometry Edit, sloučené do Geometry v D4). */
#define FRAME_NAV_COUNT ( MZDISK_TAB_COUNT - 1 )

/**
 * @brief Položky navigace v zobrazovaném pořadí (i pořadí zkratek Ctrl+1 až Ctrl+7).
 *
 * Index položky není tab: MZDISK_TAB_GEOMETRY_EDIT položku nemá (zůstává jen
 * kvůli kompatibilitě, mzdisk_frame_resolve_tab() ho převede na Geometry).
 */
static const st_MZDISK_NAV_ITEM s_nav_items[FRAME_NAV_COUNT] = {
    { MZDISK_TAB_INFO,          MZDISK_NAV_GROUP_DISK, N_("Info"),          FRAME_ICON_INFO },
    { MZDISK_TAB_GEOMETRY,      MZDISK_NAV_GROUP_DISK, N_("Geometry"),      FRAME_ICON_DISC },
    { MZDISK_TAB_BOOT_SECTOR,   MZDISK_NAV_GROUP_DISK, N_("Boot Sector"),   FRAME_ICON_CIRCLE_PLAY },
    { MZDISK_TAB_BLOCK_MAP,     MZDISK_NAV_GROUP_DATA, N_("Block Map"),     FRAME_ICON_GRID_3X3 },
    { MZDISK_TAB_HEXDUMP,       MZDISK_NAV_GROUP_DATA, N_("Hexdump"),       FRAME_ICON_BINARY },
    { MZDISK_TAB_FS_DIR,        MZDISK_NAV_GROUP_FS,   N_("Directory"),     FRAME_ICON_FOLDER },
    { MZDISK_TAB_FS_MAINT,      MZDISK_NAV_GROUP_FS,   N_("Maintenance"),   FRAME_ICON_WRENCH },
};


int mzdisk_frame_nav_items ( const st_MZDISK_NAV_ITEM **items )
{
    if ( items ) *items = s_nav_items;
    return FRAME_NAV_COUNT;
}


const char *mzdisk_frame_group_label ( int group )
{
    switch ( group ) {
        case MZDISK_NAV_GROUP_DISK: return N_("Disk");
        case MZDISK_NAV_GROUP_DATA: return N_("Data");
        case MZDISK_NAV_GROUP_FS:   return N_("Filesystem");
        default:                    return "";
    }
}


bool mzdisk_frame_tab_available ( int tab, bool fs_panels )
{
    if ( tab < 0 || tab >= MZDISK_TAB_COUNT ) return false;
    /* Geometry Edit není samostatný panel (alias Geometry, viz mzdisk_frame_resolve_tab()) */
    if ( tab == MZDISK_TAB_GEOMETRY_EDIT ) return false;
    if ( tab == MZDISK_TAB_FS_DIR || tab == MZDISK_TAB_FS_MAINT ) return fs_panels;
    return true;
}


bool mzdisk_frame_tab_reads_disk ( int tab )
{
    switch ( tab ) {
        case MZDISK_TAB_HEXDUMP:
        case MZDISK_TAB_BLOCK_MAP:
        case MZDISK_TAB_BOOT_SECTOR:
            return true;
        default:
            return false;
    }
}


bool mzdisk_frame_tab_is_view ( int tab )
{
    switch ( tab ) {
        case MZDISK_TAB_INFO:
        case MZDISK_TAB_BLOCK_MAP:
        case MZDISK_TAB_BOOT_SECTOR:
        case MZDISK_TAB_HEXDUMP:
            return true;
        default:
            return false;
    }
}


int mzdisk_frame_resolve_tab ( int requested, bool fs_panels )
{
    /* Geometry Edit (starší active_tab, --shot-tab geometry-edit) = sloučený panel Geometry */
    if ( requested == MZDISK_TAB_GEOMETRY_EDIT ) return MZDISK_TAB_GEOMETRY;
    return mzdisk_frame_tab_available ( requested, fs_panels ) ? requested : MZDISK_TAB_INFO;
}


int mzdisk_frame_tab_for_digit ( int digit )
{
    if ( digit < 1 || digit > FRAME_NAV_COUNT ) return -1;
    return s_nav_items[digit - 1].tab;
}


bool mzdisk_frame_tab_available_media ( int tab, en_MZDISK_MEDIA media, bool fs_panels )
{
    switch ( media ) {
        case MZDISK_MEDIA_DSK:
            return mzdisk_frame_tab_available ( tab, fs_panels );
        case MZDISK_MEDIA_QD:
            /* R5: QD panely ve slotech Info, Track (BLOCK_MAP), Hexdump, Directory, Maintenance */
            return tab == MZDISK_TAB_INFO || tab == MZDISK_TAB_BLOCK_MAP || tab == MZDISK_TAB_HEXDUMP
                   || tab == MZDISK_TAB_FS_DIR || tab == MZDISK_TAB_FS_MAINT;
        case MZDISK_MEDIA_EMPTY:
        default:
            return false;
    }
}


int mzdisk_frame_resolve_tab_media ( int requested, en_MZDISK_MEDIA media, bool fs_panels )
{
    if ( media == MZDISK_MEDIA_DSK ) return mzdisk_frame_resolve_tab ( requested, fs_panels );
    return mzdisk_frame_tab_available_media ( requested, media, fs_panels ) ? requested : MZDISK_TAB_INFO;
}


int mzdisk_frame_tab_for_digit_media ( int digit, en_MZDISK_MEDIA media, bool fs_panels )
{
    const int tab = mzdisk_frame_tab_for_digit ( digit );
    if ( tab < 0 ) return -1;
    return mzdisk_frame_tab_available_media ( tab, media, fs_panels ) ? tab : -1;
}


const char *mzdisk_frame_nav_label ( int tab, en_MZDISK_MEDIA media )
{
    if ( media == MZDISK_MEDIA_QD && tab == MZDISK_TAB_BLOCK_MAP ) return N_("Track");
    for ( int i = 0; i < FRAME_NAV_COUNT; i++ ) {
        if ( s_nav_items[i].tab == tab ) return s_nav_items[i].label;
    }
    return "";
}


const char *mzdisk_frame_nav_icon ( int tab, en_MZDISK_MEDIA media )
{
    if ( media == MZDISK_MEDIA_QD && tab == MZDISK_TAB_BLOCK_MAP ) return FRAME_ICON_ACTIVITY;
    for ( int i = 0; i < FRAME_NAV_COUNT; i++ ) {
        if ( s_nav_items[i].tab == tab ) return s_nav_items[i].icon;
    }
    return "";
}


const char *mzdisk_frame_group_label_media ( int group, en_MZDISK_MEDIA media )
{
    if ( media == MZDISK_MEDIA_QD && group == MZDISK_NAV_GROUP_FS ) return N_("Files");
    return mzdisk_frame_group_label ( group );
}


float mzdisk_frame_nav_width ( const float *label_widths_logical, int count )
{
    float widest = 0.0f;
    if ( label_widths_logical ) {
        for ( int i = 0; i < count; i++ ) {
            if ( label_widths_logical[i] > widest ) widest = label_widths_logical[i];
        }
    }
    float w = widest + FRAME_NAV_PADDING;
    return ( w > FRAME_NAV_MIN_WIDTH ) ? w : FRAME_NAV_MIN_WIDTH;
}


const char *mzdisk_frame_split_path ( const char *path, char *dir, size_t dir_size )
{
    bool write_dir = ( dir != NULL && dir_size > 0 );
    if ( write_dir ) dir[0] = '\0';
    if ( path == NULL ) return "";

    const char *base = path;
    for ( const char *p = path; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) base = p + 1;
    }

    if ( write_dir && base != path ) {
        size_t len = (size_t) ( base - 1 - path );
        if ( len > dir_size - 1 ) len = dir_size - 1;
        memcpy ( dir, path, len );
        dir[len] = '\0';
    }
    return base;
}


int mzdisk_frame_recent_rows ( int recent_count )
{
    if ( recent_count < 0 ) return 0;
    return ( recent_count > FRAME_RECENT_MAX ) ? FRAME_RECENT_MAX : recent_count;
}


void mzdisk_frame_empty_fit ( float win_h, float top_px, float pad_px, float other_h,
                              float row_h, int rows, float *top_out, float *list_h_out )
{
    const float full = ( rows > 0 ) ? (float) rows * row_h : 0.0f;
    const float min_rows = ( rows > 2 ) ? 2.0f : (float) ( rows > 0 ? rows : 0 );
    /* nejvyšší odsazení, při kterém se vejde celý sloupec i dolní okraj */
    const float max_top = win_h - pad_px - other_h - full;
    float top = top_px;
    float list = full;

    if ( max_top < top_px ) {
        top = ( max_top > pad_px ) ? max_top : pad_px;
        if ( max_top < pad_px && rows > 0 ) {
            list = win_h - top - pad_px - other_h;
            if ( list < min_rows * row_h ) list = min_rows * row_h;
        }
    }
    *top_out = top;
    *list_h_out = list;
}


bool mzdisk_frame_is_shortcut_chord ( bool ctrl, bool alt )
{
    return ctrl && !alt;
}


en_MZDISK_FRAME_TEXT_INPUT mzdisk_frame_text_input_action ( bool want, bool has_focus, bool focus_active,
                                                            bool owned, bool owned_is_focus,
                                                            bool imgui_text_input )
{
    if ( owned && !( has_focus && owned_is_focus ) ) return MZDISK_FRAME_TEXT_INPUT_STOP;
    if ( want ) {
        return ( has_focus && !focus_active ) ? MZDISK_FRAME_TEXT_INPUT_START : MZDISK_FRAME_TEXT_INPUT_KEEP;
    }
    return ( owned && !imgui_text_input ) ? MZDISK_FRAME_TEXT_INPUT_STOP : MZDISK_FRAME_TEXT_INPUT_KEEP;
}


int mzdisk_frame_status_kind ( bool has_disk, int last_op_status )
{
    if ( last_op_status == LAST_OP_FAILED ) return MZDISK_FRAME_STATUS_OP_FAILED;
    if ( !has_disk ) return MZDISK_FRAME_STATUS_NO_DISK;
    if ( last_op_status == LAST_OP_OK ) return MZDISK_FRAME_STATUS_OP_OK;
    if ( last_op_status == LAST_OP_WARN ) return MZDISK_FRAME_STATUS_OP_WARN;
    return MZDISK_FRAME_STATUS_IDLE;
}


uint32_t mzdisk_frame_size_kb ( uint64_t bytes )
{
    const uint64_t kb = bytes / 1024u + ( ( bytes % 1024u ) >= 512u ? 1u : 0u );
    return ( kb > UINT32_MAX ) ? UINT32_MAX : (uint32_t) kb;
}


/**
 * @brief Předpony klíčů souborových dialogů panelů před "Dlg-<id>" (klíče v panel_*_imgui.cpp).
 *
 * Delší předpona se stejným začátkem (CpmGetMzf proti CpmGet) nevadí:
 * za předponou musí přesně následovat "Dlg-", jinak se zkouší další.
 */
static const char *const s_panel_dialog_prefixes[] = {
    "BootGet", "BootPut",
    "CpmGet", "CpmPut", "CpmGetMzf", "CpmPutMzf",
    "FsmzGet", "FsmzPut",
    "MrsGet", "MrsPut", "MrsGetRaw", "MrsPutRaw",
    "QdGet", "QdPut", "QdConv", "QdReplace", "QdRaw", "QdMztIn", "QdMztOut", "QdMaint",
    "QdHexCopy", "QdHexRange", "QdBlock",
};


bool mzdisk_frame_dialog_key_is_panel ( const char *key, uint64_t session_id )
{
    if ( !key ) return false;
    static const char tail[] = "Dlg-";
    const size_t n_prefixes = sizeof ( s_panel_dialog_prefixes ) / sizeof ( s_panel_dialog_prefixes[0] );
    for ( size_t i = 0; i < n_prefixes; i++ ) {
        const size_t plen = strlen ( s_panel_dialog_prefixes[i] );
        if ( strncmp ( key, s_panel_dialog_prefixes[i], plen ) != 0 ) continue;
        if ( strncmp ( key + plen, tail, sizeof ( tail ) - 1 ) != 0 ) continue;

        /* id: jen desítkové číslice, aspoň jedna, bez přetečení uint64_t */
        const char *p = key + plen + sizeof ( tail ) - 1;
        if ( *p == '\0' ) return false;
        uint64_t id = 0;
        for ( ; *p != '\0'; p++ ) {
            if ( *p < '0' || *p > '9' ) return false;
            const uint64_t d = (uint64_t) ( *p - '0' );
            if ( id > ( UINT64_MAX - d ) / 10u ) return false;
            id = id * 10u + d;
        }
        return id == session_id;
    }
    return false;
}


bool mzdisk_frame_window_raise_wanted ( bool shot_mode, const char *env_no_raise )
{
    if ( shot_mode ) return false;
    if ( env_no_raise != NULL && env_no_raise[0] != '\0' && strcmp ( env_no_raise, "0" ) != 0 ) return false;
    return true;
}


unsigned mzdisk_frame_minimized_delay_ms ( bool main_minimized, bool other_visible )
{
    if ( !main_minimized ) return 0;
    return other_visible ? MZDISK_FRAME_DELAY_OTHER_MS : MZDISK_FRAME_DELAY_HIDDEN_MS;
}


bool mzdisk_frame_focus_resync_needed ( bool os_foreground_is_window, bool sdl_keyboard_focus_is_window )
{
    return os_foreground_is_window && !sdl_keyboard_focus_is_window;
}


/**
 * @brief Jeden rozměr okna: základ krát měřítko, oříznutý na podíl využitelné plochy.
 *
 * @param base Výchozí rozměr v logických px.
 * @param scale Platné měřítko displeje (už ověřené volajícím).
 * @param usable Využitelný rozměr displeje; <= 0 = neznámý, neořezává se.
 * @return Rozměr v souřadnicích okna, nejvýš usable * MZDISK_FRAME_WINDOW_USABLE_PCT / 100, aspoň 1.
 */
static int initial_window_dim ( int base, float scale, int usable )
{
    int dim = (int) ( (float) base * scale + 0.5f );
    if ( usable > 0 ) {
        const int max_dim = (int) ( (long) usable * MZDISK_FRAME_WINDOW_USABLE_PCT / 100 );
        if ( dim > max_dim ) dim = max_dim;
    }
    return ( dim < 1 ) ? 1 : dim;
}


void mzdisk_frame_initial_window_size ( int base_w, int base_h, float scale,
                                        int usable_w, int usable_h, int *out_w, int *out_h )
{
    /* stejné meze jako ui_scale_set_monitor(); zápis s ! zachytí i NaN */
    if ( !( scale >= UI_SCALE_MONITOR_MIN && scale <= UI_SCALE_MONITOR_MAX ) ) scale = 1.0f;
    *out_w = initial_window_dim ( base_w, scale, usable_w );
    *out_h = initial_window_dim ( base_h, scale, usable_h );
}


int mzdisk_frame_clamp_window_axis ( int pos, int len, int border_lo, int border_hi,
                                     int usable_pos, int usable_len )
{
    if ( usable_len <= 0 ) return pos;
    if ( border_lo < 0 ) border_lo = 0;
    if ( border_hi < 0 ) border_hi = 0;
    const int lo = usable_pos + border_lo;
    const int hi = usable_pos + usable_len - len - border_hi;
    if ( pos > hi ) pos = hi;
    /* až po horní mezi: když se okno nevejde, vyhraje začátek (titulek zůstane vidět) */
    if ( pos < lo ) pos = lo;
    return pos;
}


void mzdisk_frame_new_window_axis ( int main_pos, int main_len, int default_len, int work_pos, int work_len,
                                    int offset, int *pos, int *len )
{
    int l = main_len > 0 ? main_len : default_len;
    if ( work_len > 0 ) {
        const int max = (int) ( (long long) work_len * MZDISK_FRAME_WINDOW_USABLE_PCT / 100 );
        if ( l > max ) l = max;
    }
    if ( l < 1 ) l = 1;
    *len = l;
    *pos = mzdisk_frame_clamp_window_axis ( main_pos + offset, l, 0, 0, work_pos, work_len );
}
