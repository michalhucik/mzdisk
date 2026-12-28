/**
 * @file config.c
 * @brief Implementace konfigurace - čtení/zápis mzdisk.ini v adresáři nastavení.
 *
 * Jednoduchý INI parser ve formátu [sekce] + klíč=hodnota.
 * Nepoužívá externí knihovnu. Adresář nastavení (výchozí je pracovní
 * adresář) se volí přes mzdisk_config_set_dir(); všechny souborové operace
 * jdou přes fs_utf8, takže cesta smí obsahovat diakritiku (UTF-8).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include "config.h"
#include "dir_memory.h"
#include "fs_utf8.h"


/** @brief Plná cesta k mzdisk.ini odvozená z adresáře nastavení (viz mzdisk_config_set_dir); výchozí je holé jméno souboru. */
static char s_config_path[MZDISK_CONFIG_PATH_MAX] = MZDISK_CONFIG_FILENAME;


bool mzdisk_config_set_dir ( const char *dir )
{
    char path[MZDISK_CONFIG_PATH_MAX];
    const char *d = ( dir != NULL ) ? dir : "";

    if ( mzdisk_fs_path_join ( d, MZDISK_CONFIG_FILENAME, path, sizeof ( path ) ) != 0 ) return false;

    /* Dočasný soubor zápisu "<cesta>.tmp.<pid>" se musí vejít do MZDISK_CONFIG_PATH_MAX. */
    char suffix[40];
    int sl = snprintf ( suffix, sizeof ( suffix ), ".tmp.%d", (int) getpid () );
    if ( sl < 0 || strlen ( path ) + (size_t) sl >= MZDISK_CONFIG_PATH_MAX ) return false;

    snprintf ( s_config_path, sizeof ( s_config_path ), "%s", path );
    return true;
}


const char *mzdisk_config_file_path ( void )
{
    return s_config_path;
}


/** @brief Klíče pro tab visibility v INI souboru (odpovídá en_MZDISK_TAB). */
static const char *s_tab_keys[MZDISK_TAB_COUNT] = {
    "tab_info",
    "tab_geometry",
    "tab_geometry_edit",
    "tab_boot_sector",
    "tab_block_map",
    "tab_hexdump",
    "tab_fs_dir",
    "tab_fs_maint",
};


void mzdisk_config_init ( st_MZDISK_CONFIG *cfg )
{
    if ( cfg == NULL ) return;  /* audit L-25: defenzivní NULL kontrola */

    strncpy ( cfg->last_open_dir, ".", MZDISK_CONFIG_PATH_MAX );
    strncpy ( cfg->last_get_dir, ".", MZDISK_CONFIG_PATH_MAX );
    strncpy ( cfg->last_put_dir, ".", MZDISK_CONFIG_PATH_MAX );
    strncpy ( cfg->last_create_dir, ".", MZDISK_CONFIG_PATH_MAX );

    /* výchozí: všechny taby viditelné */
    for ( int i = 0; i < MZDISK_TAB_COUNT; i++ ) {
        cfg->tab_visible[i] = true;
    }

    /* výchozí: prázdný seznam posledních souborů */
    cfg->recent_count = 0;
    for ( int i = 0; i < MZDISK_CONFIG_RECENT_MAX; i++ ) {
        cfg->recent_files[i][0] = '\0';
    }

    /* výchozí paměť souborového dialogu: prázdná, jen Devices rozbalené */
    cfg->recent_dir_count = 0;
    for ( int i = 0; i < MZDISK_CONFIG_RECENT_DIRS_MAX; i++ ) {
        cfg->recent_dirs[i][0] = '\0';
    }
    cfg->bookmark_count = 0;
    memset ( cfg->bookmarks, 0, sizeof ( cfg->bookmarks ) );
    cfg->places_bookmarks_open = false;
    cfg->places_recent_open = false;
    cfg->places_devices_open = true;

    /* výchozí nastavení Settings */
    strncpy ( cfg->language, "auto", MZDISK_CONFIG_LANG_MAX );
    cfg->ui_scale_percent = MZDISK_CONFIG_UI_SCALE_DEFAULT;

    /* výchozí kódování jmen: EU UTF-8 */
    cfg->boot_name_charset = MZDSK_NAME_CHARSET_EU_UTF8;
    cfg->fsmz_name_charset = MZDSK_NAME_CHARSET_EU_UTF8;

    /* výchozí režim duplicit: dotázat se uživatele */
    cfg->export_dup_mode = MZDSK_EXPORT_DUP_ASK;

    /* DnD má vlastní dup_mode (výchozí Ask) - odděleno od Export
     * protože kontext je jiný (DnD mezi FS sessions vs. Export do hostu). */
    cfg->dnd_dup_mode = MZDSK_EXPORT_DUP_ASK;

    /* výchozí šířky splitterů */
    cfg->create_splitter_w = 220.0f;
    cfg->filebrowser_splitter_w = 200.0f;
    cfg->dir_detail_visible = true;

    /* multi-window: ve výchozím stavu nahrazujeme disk v aktuálním okně
     * (klasické chování) */
    cfg->open_in_new_window = false;
}


/**
 * @brief Odstraní koncový whitespace z řetězce (in-place).
 *
 * @param s Řetězec k oříznutí.
 */
static void trim_trailing ( char *s )
{
    int len = (int) strlen ( s );
    while ( len > 0 && ( s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ' || s[len - 1] == '\t' ) ) {
        s[--len] = '\0';
    }
}


/**
 * @brief Velikost bufferu řádku mzdisk.ini při čtení (včetně konce řádku a nuly).
 *
 * Záložka se jménem do 127 bajtů a cestou do 1023 bajtů se vejde vždy.
 * Delší řádek se při načtení zahodí celý.
 */
#define CONFIG_LINE_MAX ( MZDISK_CONFIG_PATH_MAX + MZDISK_CONFIG_BOOKMARK_NAME_MAX + 64 )


/**
 * @brief Rozebere indexovaný klíč "<prefix><N>".
 *
 * @param key    Klíč z INI.
 * @param prefix Očekávaná předpona (např. "bookmark_").
 * @param max    Nejvyšší povolený index.
 * @return N v rozsahu 1..max; 0, když klíč nemá předponu, za ní nejsou jen číslice
 *         nebo je N mimo rozsah.
 */
static int config_key_index ( const char *key, const char *prefix, int max )
{
    size_t pl = strlen ( prefix );
    if ( strncmp ( key, prefix, pl ) != 0 ) return 0;
    const char *num = key + pl;
    if ( *num == '\0' ) return 0;
    char *end = NULL;
    long v = strtol ( num, &end, 10 );
    if ( *end != '\0' || v < 1 || v > max ) return 0;
    return (int) v;
}


bool mzdisk_config_load ( st_MZDISK_CONFIG *cfg )
{
    FILE *f = mzdisk_fs_fopen ( s_config_path, "r" );
    if ( !f ) return false;

    char line[CONFIG_LINE_MAX];
    char current_section[64] = "";
    int recent_idx = 0;
    int recent_dir_idx = 0;
    int bookmark_idx = 0;

    while ( fgets ( line, sizeof ( line ), f ) ) {
        /* řádek delší než buffer (bez konce řádku a ne poslední v souboru) se zahodí
         * celý včetně zbytku, aby se zbytek nikdy nevyhodnotil jako další klíč */
        size_t ll = strlen ( line );
        if ( ll > 0 && line[ll - 1] != '\n' && !feof ( f ) ) {
            int ch;
            while ( ( ch = fgetc ( f ) ) != EOF && ch != '\n' ) {}
            continue;
        }
        trim_trailing ( line );

        /* přeskočit prázdné řádky a komentáře */
        if ( line[0] == '\0' || line[0] == '#' ) continue;

        /* detekce sekce */
        if ( line[0] == '[' ) {
            char *end = strchr ( line, ']' );
            if ( end ) {
                *end = '\0';
                strncpy ( current_section, line + 1, sizeof ( current_section ) - 1 );
                current_section[sizeof ( current_section ) - 1] = '\0';
            }
            continue;
        }

        char *eq = strchr ( line, '=' );
        if ( !eq ) continue;

        *eq = '\0';
        char *key = line;
        char *val = eq + 1;

        /* sekce [recent] - klíče recent_0 .. recent_9 */
        if ( strcmp ( current_section, "recent" ) == 0 ) {
            if ( strncmp ( key, "recent_", 7 ) == 0 && val[0] != '\0' ) {
                if ( recent_idx < MZDISK_CONFIG_RECENT_MAX ) {
                    strncpy ( cfg->recent_files[recent_idx], val, MZDISK_CONFIG_PATH_MAX - 1 );
                    cfg->recent_files[recent_idx][MZDISK_CONFIG_PATH_MAX - 1] = '\0';
                    recent_idx++;
                }
            }
            continue;
        }

        /* ostatní klíče (paths, tabs, settings) */
        if ( strcmp ( key, "last_open_dir" ) == 0 ) {
            strncpy ( cfg->last_open_dir, val, MZDISK_CONFIG_PATH_MAX - 1 );
            cfg->last_open_dir[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
        } else if ( strcmp ( key, "last_get_dir" ) == 0 ) {
            strncpy ( cfg->last_get_dir, val, MZDISK_CONFIG_PATH_MAX - 1 );
            cfg->last_get_dir[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
        } else if ( strcmp ( key, "last_put_dir" ) == 0 ) {
            strncpy ( cfg->last_put_dir, val, MZDISK_CONFIG_PATH_MAX - 1 );
            cfg->last_put_dir[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
        } else if ( strcmp ( key, "last_create_dir" ) == 0 ) {
            strncpy ( cfg->last_create_dir, val, MZDISK_CONFIG_PATH_MAX - 1 );
            cfg->last_create_dir[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
        } else if ( strcmp ( key, "language" ) == 0 ) {
            strncpy ( cfg->language, val, MZDISK_CONFIG_LANG_MAX - 1 );
            cfg->language[MZDISK_CONFIG_LANG_MAX - 1] = '\0';
        } else if ( strcmp ( key, "ui_scale_percent" ) == 0 ) {
            /* Nečíselná hodnota = výchozí; číselná se ořízne do povoleného rozsahu.
             * Staré klíče theme/font_family/font_size se ignorují (spadnou do else). */
            char *end = NULL;
            long v = strtol ( val, &end, 10 );
            if ( end == val || *end != '\0' ) {
                cfg->ui_scale_percent = MZDISK_CONFIG_UI_SCALE_DEFAULT;
            } else if ( v < MZDISK_CONFIG_UI_SCALE_MIN ) {
                cfg->ui_scale_percent = MZDISK_CONFIG_UI_SCALE_MIN;
            } else if ( v > MZDISK_CONFIG_UI_SCALE_MAX ) {
                cfg->ui_scale_percent = MZDISK_CONFIG_UI_SCALE_MAX;
            } else {
                cfg->ui_scale_percent = (int) v;
            }
        } else if ( strcmp ( key, "boot_name_charset" ) == 0 ) {
            int v = atoi ( val );
            if ( v >= 0 && v < MZDSK_NAME_CHARSET_COUNT ) cfg->boot_name_charset = v;
        } else if ( strcmp ( key, "fsmz_name_charset" ) == 0 ) {
            int v = atoi ( val );
            if ( v >= 0 && v < MZDSK_NAME_CHARSET_COUNT ) cfg->fsmz_name_charset = v;
        } else if ( strcmp ( key, "export_dup_mode" ) == 0 ) {
            int v = atoi ( val );
            if ( v >= 0 && v < MZDSK_EXPORT_DUP_COUNT ) cfg->export_dup_mode = v;
        } else if ( strcmp ( key, "dnd_dup_mode" ) == 0 ) {
            int v = atoi ( val );
            if ( v >= 0 && v < MZDSK_EXPORT_DUP_COUNT ) cfg->dnd_dup_mode = v;
        } else if ( strcmp ( key, "create_splitter_w" ) == 0 ) {
            /* Sjednocený min 10.0f pro splitter (audit L-18). Kontrola
             * isfinite odmítne NaN/Inf vstup z poškozeného INI. */
            float v = (float) atof ( val );
            if ( isfinite ( v ) && v >= 10.0f && v <= 2000.0f ) cfg->create_splitter_w = v;
        } else if ( strcmp ( key, "filebrowser_splitter_w" ) == 0 ) {
            float v = (float) atof ( val );
            if ( isfinite ( v ) && v >= 10.0f && v <= 2000.0f ) cfg->filebrowser_splitter_w = v;
        } else if ( strcmp ( key, "dir_detail_visible" ) == 0 ) {
            cfg->dir_detail_visible = ( atoi ( val ) != 0 );
        } else if ( strcmp ( key, "open_in_new_window" ) == 0 ) {
            cfg->open_in_new_window = ( atoi ( val ) != 0 );
        } else if ( strcmp ( key, "places_bookmarks_open" ) == 0 ) {
            cfg->places_bookmarks_open = ( atoi ( val ) != 0 );
        } else if ( strcmp ( key, "places_recent_open" ) == 0 ) {
            cfg->places_recent_open = ( atoi ( val ) != 0 );
        } else if ( strcmp ( key, "places_devices_open" ) == 0 ) {
            cfg->places_devices_open = ( atoi ( val ) != 0 );
        } else if ( config_key_index ( key, "recent_dir_", MZDISK_CONFIG_RECENT_DIRS_MAX ) > 0 ) {
            /* neplatná cesta (normalizace selže) se přeskočí, pořadí souboru se zachová */
            if ( recent_dir_idx < MZDISK_CONFIG_RECENT_DIRS_MAX
                 && mzdisk_dirs_normalize ( val, cfg->recent_dirs[recent_dir_idx], MZDISK_CONFIG_PATH_MAX ) ) {
                recent_dir_idx++;
            }
        } else if ( config_key_index ( key, "bookmark_", MZDISK_CONFIG_BOOKMARKS_MAX ) > 0 ) {
            /* formát "<jméno><TAB><cesta>"; bez TAB nebo s neplatnou cestou se přeskočí */
            char *tab = strchr ( val, '\t' );
            if ( tab != NULL && bookmark_idx < MZDISK_CONFIG_BOOKMARKS_MAX ) {
                *tab = '\0';
                if ( mzdisk_dirs_bookmark_set ( &cfg->bookmarks[bookmark_idx], val, tab + 1 ) ) bookmark_idx++;
            }
        } else {
            /* tab visibility klíče */
            for ( int i = 0; i < MZDISK_TAB_COUNT; i++ ) {
                if ( strcmp ( key, s_tab_keys[i] ) == 0 ) {
                    cfg->tab_visible[i] = ( atoi ( val ) != 0 );
                    break;
                }
            }
        }
    }

    cfg->recent_count = recent_idx;
    cfg->recent_dir_count = recent_dir_idx;
    cfg->bookmark_count = bookmark_idx;

    fclose ( f );
    return true;
}


/** @brief Potlačení zápisu konfigurace (viz mzdisk_config_set_save_suppressed). */
static bool g_save_suppressed = false;


void mzdisk_config_set_save_suppressed ( bool suppressed )
{
    g_save_suppressed = suppressed;
}


/** @brief Registrovaný filtr zápisu (viz mzdisk_config_set_save_filter); NULL = bez filtru. */
static mzdisk_config_save_filter_cb_t g_save_filter = NULL;

/** @brief Ukazatel předávaný g_save_filter. */
static void *g_save_filter_user = NULL;

/** @brief Watch, jehož baseline se posouvá po zápisu (viz mzdisk_config_set_save_watch); NULL = žádný. */
static st_MZDISK_CONFIG_WATCH *g_save_watch = NULL;


void mzdisk_config_set_save_filter ( mzdisk_config_save_filter_cb_t fn, void *user )
{
    g_save_filter = fn;
    g_save_filter_user = fn ? user : NULL;
}


void mzdisk_config_set_save_watch ( st_MZDISK_CONFIG_WATCH *w )
{
    g_save_watch = w;
}


/**
 * @brief Zapíše konfiguraci do mzdisk.ini v adresáři nastavení (dočasný soubor + náhrada cíle přejmenováním).
 *
 * @param cfg Konfigurace k zápisu (už po filtru).
 * @return true při úspěchu, false při chybě zápisu nebo přejmenování (dočasný soubor se smaže).
 */
static bool config_write_file ( const st_MZDISK_CONFIG *cfg )
{
    /* Zápis přes dočasný soubor: nejprve do souboru s PID suffixem,
     * pak přejmenování na cílové jméno. PID suffix zabrání kolizi, pokud
     * současně zapisuje více instancí mzdisk. Na POSIX rename() soubor
     * nahradí atomicky; že čtenář (watch poll v jiné instanci) na Windows
     * nikdy nevidí chybějící nebo částečně zapsaný soubor, není ověřeno
     * [neověřeno]. */
    char tmp[MZDISK_CONFIG_PATH_MAX + 32];
    snprintf ( tmp, sizeof ( tmp ), "%s.tmp.%d",
               s_config_path, (int) getpid () );

    FILE *f = mzdisk_fs_fopen ( tmp, "w" );
    if ( !f ) return false;

    fprintf ( f, "[paths]\n" );
    fprintf ( f, "last_open_dir=%s\n", cfg->last_open_dir );
    fprintf ( f, "last_get_dir=%s\n", cfg->last_get_dir );
    fprintf ( f, "last_put_dir=%s\n", cfg->last_put_dir );
    fprintf ( f, "last_create_dir=%s\n", cfg->last_create_dir );
    fprintf ( f, "\n[tabs]\n" );
    for ( int i = 0; i < MZDISK_TAB_COUNT; i++ ) {
        fprintf ( f, "%s=%d\n", s_tab_keys[i], cfg->tab_visible[i] ? 1 : 0 );
    }

    /* sekce recent - uložit jen neprázdné položky */
    if ( cfg->recent_count > 0 ) {
        fprintf ( f, "\n[recent]\n" );
        for ( int i = 0; i < cfg->recent_count; i++ ) {
            fprintf ( f, "recent_%d=%s\n", i, cfg->recent_files[i] );
        }
    }

    /* paměť souborového dialogu: Recent a záložky jen neprázdné, příznaky vždy */
    fprintf ( f, "\n[places]\n" );
    fprintf ( f, "places_bookmarks_open=%d\n", cfg->places_bookmarks_open ? 1 : 0 );
    fprintf ( f, "places_recent_open=%d\n", cfg->places_recent_open ? 1 : 0 );
    fprintf ( f, "places_devices_open=%d\n", cfg->places_devices_open ? 1 : 0 );
    for ( int i = 0; i < cfg->recent_dir_count && i < MZDISK_CONFIG_RECENT_DIRS_MAX; i++ ) {
        fprintf ( f, "recent_dir_%d=%s\n", i + 1, cfg->recent_dirs[i] );
    }
    for ( int i = 0; i < cfg->bookmark_count && i < MZDISK_CONFIG_BOOKMARKS_MAX; i++ ) {
        fprintf ( f, "bookmark_%d=%s\t%s\n", i + 1, cfg->bookmarks[i].name, cfg->bookmarks[i].path );
    }

    fprintf ( f, "\n[settings]\n" );
    fprintf ( f, "language=%s\n", cfg->language );
    fprintf ( f, "ui_scale_percent=%d\n", cfg->ui_scale_percent );
    fprintf ( f, "boot_name_charset=%d\n", cfg->boot_name_charset );
    fprintf ( f, "fsmz_name_charset=%d\n", cfg->fsmz_name_charset );
    fprintf ( f, "export_dup_mode=%d\n", cfg->export_dup_mode );
    fprintf ( f, "dnd_dup_mode=%d\n", cfg->dnd_dup_mode );

    fprintf ( f, "\n[layout]\n" );
    fprintf ( f, "create_splitter_w=%.0f\n", cfg->create_splitter_w );
    fprintf ( f, "filebrowser_splitter_w=%.0f\n", cfg->filebrowser_splitter_w );
    fprintf ( f, "dir_detail_visible=%d\n", cfg->dir_detail_visible ? 1 : 0 );

    fprintf ( f, "\n[window]\n" );
    fprintf ( f, "open_in_new_window=%d\n", cfg->open_in_new_window ? 1 : 0 );

    /* zápisy výše návratovou hodnotu nekontrolují; neúplný soubor nesmí nahradit dosavadní nastavení */
    if ( mzdisk_fs_close_written ( f ) != 0 ) {
        mzdisk_fs_remove ( tmp );
        return false;
    }

    /* mzdisk_fs_rename_replace() cíl nahradí (POSIX rename(), Windows
     * MoveFileExW s MOVEFILE_REPLACE_EXISTING); atomicita náhrady na Windows
     * je [neověřeno]. */
    if ( mzdisk_fs_rename_replace ( tmp, s_config_path ) != 0 ) {
        mzdisk_fs_remove ( tmp );
        return false;
    }
    return true;
}


bool mzdisk_config_save ( const st_MZDISK_CONFIG *cfg )
{
    if ( g_save_suppressed ) return true;
    if ( !cfg ) return false;

    const st_MZDISK_CONFIG *to_write = cfg;
    if ( g_save_filter ) {
        /* statická kopie: konfigurace je velká (seznam posledních souborů, cesty); UI je jednovláknové */
        static st_MZDISK_CONFIG s_filtered;
        g_save_filter ( cfg, &s_filtered, g_save_filter_user );
        to_write = &s_filtered;
    }
    if ( !config_write_file ( to_write ) ) return false;
    /* vlastní zápis se nesmí v pollu hlásit jako externí změna */
    if ( g_save_watch ) mzdisk_config_watch_mark_saved ( g_save_watch );
    return true;
}


void mzdisk_config_add_recent ( st_MZDISK_CONFIG *cfg, const char *filepath )
{
    if ( !cfg || !filepath || filepath[0] == '\0' ) return;

    /* kopie předem: filepath smí ukazovat přímo do recent_files */
    char path[MZDISK_CONFIG_PATH_MAX];
    snprintf ( path, sizeof ( path ), "%s", filepath );

    /* vyřadit všechny zápisy téhož souboru (i s jinými oddělovači) */
    int count = 0;
    for ( int i = 0; i < cfg->recent_count; i++ ) {
        if ( mzdisk_fs_paths_same ( cfg->recent_files[i], path ) ) continue;
        if ( i != count ) memcpy ( cfg->recent_files[count], cfg->recent_files[i], MZDISK_CONFIG_PATH_MAX );
        count++;
    }

    /* vložit na začátek, z plného seznamu vypadne nejstarší */
    if ( count >= MZDISK_CONFIG_RECENT_MAX ) count = MZDISK_CONFIG_RECENT_MAX - 1;
    if ( count > 0 ) memmove ( cfg->recent_files[1], cfg->recent_files[0], (size_t) count * MZDISK_CONFIG_PATH_MAX );
    memcpy ( cfg->recent_files[0], path, sizeof ( path ) );
    count++;
    for ( int i = count; i < cfg->recent_count; i++ ) cfg->recent_files[i][0] = '\0';
    cfg->recent_count = count;
}


void mzdisk_config_clear_recent ( st_MZDISK_CONFIG *cfg )
{
    if ( !cfg ) return;
    cfg->recent_count = 0;
    for ( int i = 0; i < MZDISK_CONFIG_RECENT_MAX; i++ ) {
        cfg->recent_files[i][0] = '\0';
    }
}


/**
 * @brief Načte signaturu (mtime + size) zadaného souboru.
 *
 * Pokud soubor neexistuje nebo jej nelze zjistit přes mzdisk_fs_stat(),
 * výstupní parametry se nastaví na hodnoty indikující "neznámo"
 * (size = -1, mtime = 0).
 *
 * @param[in]  path      Cesta k souboru.
 * @param[out] mtime_sec Výstup: sekundy mtime, 0 pokud neexistuje.
 * @param[out] mtime_nsec Výstup: nanosekundy mtime (0 na FS bez podpory).
 * @param[out] size      Výstup: velikost v bajtech, -1 pokud neexistuje.
 */
static void config_stat_file ( const char *path, long long *mtime_sec,
                                long long *mtime_nsec, long long *size )
{
    if ( !mzdisk_fs_stat ( path, mtime_sec, mtime_nsec, size ) ) {
        *mtime_sec = 0;
        *mtime_nsec = 0;
        *size = -1;
    }
}


void mzdisk_config_watch_init ( st_MZDISK_CONFIG_WATCH *w, const char *ini_path )
{
    if ( !w || !ini_path ) return;
    strncpy ( w->path, ini_path, MZDISK_CONFIG_PATH_MAX - 1 );
    w->path[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
    w->last_mtime_sec = 0;
    w->last_mtime_nsec = 0;
    w->last_size = -1;
    w->last_check_ms = 0;
    w->poll_interval_ms = 500;
}


void mzdisk_config_watch_mark_saved ( st_MZDISK_CONFIG_WATCH *w )
{
    if ( !w ) return;
    config_stat_file ( w->path, &w->last_mtime_sec, &w->last_mtime_nsec, &w->last_size );
}


bool mzdisk_config_watch_poll ( st_MZDISK_CONFIG_WATCH *w, unsigned now_ms )
{
    if ( !w ) return false;

    /* throttling - vyhnout se stat() při každém frame.
     * Rozdíl (now_ms - last_check_ms) používá unsigned wraparound
     * korektně i při přetečení 32-bit SDL_GetTicks() počítadla. */
    if ( w->last_check_ms != 0 &&
         ( now_ms - w->last_check_ms ) < w->poll_interval_ms ) {
        return false;
    }
    w->last_check_ms = now_ms;

    long long cur_mtime_sec, cur_mtime_nsec, cur_size;
    config_stat_file ( w->path, &cur_mtime_sec, &cur_mtime_nsec, &cur_size );

    /* soubor neexistuje - žádná změna k hlášení */
    if ( cur_size < 0 ) return false;

    /* baseline ještě neznámá - zachytit a neohlašovat změnu */
    if ( w->last_size < 0 ) {
        w->last_mtime_sec = cur_mtime_sec;
        w->last_mtime_nsec = cur_mtime_nsec;
        w->last_size = cur_size;
        return false;
    }

    /* porovnání podpisu - změna v mtime nebo velikosti */
    if ( cur_mtime_sec != w->last_mtime_sec ||
         cur_mtime_nsec != w->last_mtime_nsec ||
         cur_size != w->last_size ) {
        w->last_mtime_sec = cur_mtime_sec;
        w->last_mtime_nsec = cur_mtime_nsec;
        w->last_size = cur_size;
        return true;
    }
    return false;
}


/**
 * @brief Ověří existenci souboru na hostitelském FS.
 *
 * @param[in] path  Cesta k souboru. Nesmí být NULL.
 * @return 1 pokud soubor existuje, 0 pokud ne.
 */
static int config_file_exists ( const char *path )
{
    FILE *f = mzdisk_fs_fopen ( path, "rb" );
    if ( f ) { fclose ( f ); return 1; }
    return 0;
}


int mzdisk_config_export_rename_candidate ( const char *path, char *out, int out_size )
{
    if ( !path || !out || out_size <= 0 ) return -1;
    out[0] = '\0';

    /* Cesta delší než pracovní kopie by se ořízla - kandidát by byl jiný soubor. */
    if ( strlen ( path ) >= MZDISK_CONFIG_PATH_MAX ) return -1;

    /* Najít pozici poslední tečky (přípona) a posledního '/' (adresář) */
    const char *last_slash = strrchr ( path, '/' );
    const char *last_bslash = strrchr ( path, '\\' );
    if ( last_bslash && ( !last_slash || last_bslash > last_slash ) ) last_slash = last_bslash;

    const char *last_dot = strrchr ( path, '.' );
    /* Tečka musí být za posledním separátorem (jinak je v adresáři) */
    if ( last_dot && last_slash && last_dot < last_slash ) last_dot = NULL;

    for ( int n = 2; n < 1000; n++ ) {
        int len;
        if ( last_dot ) {
            /* NAME.EXT -> NAME~N.EXT */
            int prefix_len = (int) ( last_dot - path );
            len = snprintf ( out, out_size, "%.*s~%d%s", prefix_len, path, n, last_dot );
        } else {
            /* NAME -> NAME~N */
            len = snprintf ( out, out_size, "%s~%d", path, n );
        }
        if ( len < 0 || len >= out_size ) {
            out[0] = '\0';
            return -1;
        }
        if ( !config_file_exists ( out ) ) return 0;
    }
    out[0] = '\0';
    return -1;
}


int mzdisk_config_resolve_export_dup ( char *path, int path_size, int dup_mode )
{
    if ( !config_file_exists ( path ) ) return 0;

    switch ( dup_mode ) {
        case MZDSK_EXPORT_DUP_OVERWRITE:
            return 0;
        case MZDSK_EXPORT_DUP_SKIP:
            return 1;
        case MZDSK_EXPORT_DUP_RENAME: {
            /* Cesta, která se nevejde do pracovní kopie, by se ořízla a kandidát by patřil jinému souboru. */
            if ( strlen ( path ) >= MZDISK_CONFIG_PATH_MAX ) {
                if ( path_size > 0 ) path[0] = '\0';
                return -1;
            }
            /* Kandidát ~N se počítá z kopie, path je zároveň výstup. */
            char orig[MZDISK_CONFIG_PATH_MAX];
            strncpy ( orig, path, sizeof ( orig ) - 1 );
            orig[sizeof ( orig ) - 1] = '\0';
            return mzdisk_config_export_rename_candidate ( orig, path, path_size );
        }
        default:
            return 0;
    }
}


/** @brief Náhradní složka souborových dialogů (mzdisk_config_set_dialog_fallback()); "" = žádná. */
static char s_dialog_fallback[MZDISK_CONFIG_PATH_MAX];


void mzdisk_config_set_dialog_fallback ( const char *dir )
{
    snprintf ( s_dialog_fallback, sizeof ( s_dialog_fallback ), "%s", dir ? dir : "" );
    /* koncový oddělovač pryč (SDL ho dává), ať cíl New Disk není "...\\/new_disk.dsk"; kořen zůstane */
    size_t n = strlen ( s_dialog_fallback );
    while ( n > 1 && ( s_dialog_fallback[n - 1] == '/' || s_dialog_fallback[n - 1] == '\\' )
            && !( n == 3 && s_dialog_fallback[1] == ':' ) ) {
        s_dialog_fallback[--n] = '\0';
    }
}


/**
 * @brief Je složka zapamatovaná: neprázdná, ne výchozí "." z mzdisk_config_init() a existuje.
 * @param dir Složka, nebo NULL.
 * @return true = použitelná složka dialogu.
 */
static bool config_dir_remembered ( const char *dir )
{
    if ( !dir || dir[0] == '\0' ) return false;
    /* "." je výchozí hodnota, ne volba uživatele: znamenala pracovní adresář ("/" z Finderu) */
    if ( dir[0] == '.' && ( dir[1] == '\0' || ( ( dir[1] == '/' || dir[1] == '\\' ) && dir[2] == '\0' ) ) ) return false;
    return mzdisk_fs_is_dir ( dir );
}


const char *mzdisk_config_dialog_dir ( const st_MZDISK_CONFIG *cfg, const char *remembered )
{
    if ( config_dir_remembered ( remembered ) ) return remembered;
    if ( cfg && config_dir_remembered ( cfg->last_open_dir ) ) return cfg->last_open_dir;
    return s_dialog_fallback;
}
