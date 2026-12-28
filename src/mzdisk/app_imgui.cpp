/**
 * @file app_imgui.cpp
 * @brief ImGui backend pro mzdisk GUI - SDL3 + OpenGL3.
 *
 * Layout hlavního i detached okna (společný rám render_session_frame()):
 *   - Menu bar (nahoře)
 *   - Nástrojová lišta (uikit ui_toolbar_* pod menu)
 *   - Content area (levá navigace a aktivní panel, vyplní zbytek)
 *   - Stavový řádek (uikit ui_statusline_tone() dole)
 *
 * Multi-window model: v jedné instanci lze mít několik DSK otevřených
 * v samostatných oknech. Primární session se renderuje v hlavním okně,
 * detached sessions mají vlastní ImGui okna s plným UI shell. Viz
 * `disk_session.h` pro sémantiku is_open/has_disk/is_primary.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_theme.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"
#include "libs/imgui/backends/imgui_impl_sdl3.h"
#include "libs/imgui/backends/imgui_impl_opengl3.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_places_imgui.h"
#include "x11_support_imgui.h"
#include "mac_menu.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

/* IGFD ikony - compressed base85 font data (static, proto #include .cpp) */
#include "libs/igfd/CustomFont.cpp"
#include "libs/igfd/CustomFont.h"

/* C hlavičky mzdisk */
extern "C" {
#include "app.h"
#include "i18n.h"
#include "disk_session.h"
#include "launch.h"
#include "instance_link.h"
#include "dragdrop.h"
#include "dnd_plan.h"
#include "shot_mode.h"
#include "app_frame.h"
#include "help_keys.h"
#include "panels/panel_info.h"
#include "panels/panel_qd_info_imgui.h"
#include "panels/panel_qd_imgui.h"
#include "panels/panel_qd_maint_imgui.h"
#include "panels/panel_qd_track_imgui.h"
#include "panels/panel_qd_hex_imgui.h"
#include "panels/panel_map.h"
#include "panels/panel_hexdump.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "panels/panel_mrs.h"
#include "panels/panel_geometry.h"
#include "panels/panel_boot.h"
#include "panels/panel_create.h"
#include "panels/panel_raw_io.h"
#include "panels/panel_settings.h"
#include "config.h"
#include "config_paths.h"
#include "fs_utf8.h"
#include "texture_utils.h"
#include "libs/generic_driver/memory_driver.h"
/* hlavičky knihoven pro verze v About dialogu */
#include "libs/mzf/mzf.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/endianity/endianity.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_hexdump/mzdsk_hexdump.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "libs/output_format/output_format.h"
#include "libs/mzglyphs/mzglyphs.h"
#include "libs/mz_vcode/mz_vcode.h"
#include "libs/qd/qd.h"

/* render funkce z C++ souborů panelů */
en_PANEL_INFO_ACTION panel_info_render ( const st_PANEL_INFO_DATA *data, const st_MZDISK_CONFIG *cfg, bool busy );
void panel_raw_io_render ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc,
                            st_PANEL_HEXDUMP_DATA *hd,
                            bool *is_dirty, st_MZDISK_CONFIG *cfg,
                            uint64_t owner_id, mzdisk_target_check_cb check );
void panel_fsmz_render ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, st_MZDISK_CONFIG *cfg, uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );
bool panel_fsmz_maintenance_render ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty,
                                     st_MZDISK_BG_JOB *job, bool busy );
void panel_cpm_render ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, st_MZDISK_CONFIG *cfg, uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );
bool panel_cpm_maintenance_render ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                    st_MZDSK_DETECT_RESULT *detect, bool *is_dirty,
                                    st_MZDISK_BG_JOB *job, bool busy );
void panel_mrs_render ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                        st_MZDSK_DETECT_RESULT *detect, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                        uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );
bool panel_mrs_maintenance_render ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                    st_MZDSK_DETECT_RESULT *detect, bool *is_dirty,
                                    st_MZDISK_BG_JOB *job, bool busy );
void panel_geometry_render ( st_PANEL_GEOMETRY_DATA *geom, st_PANEL_GEOM_EDIT_DATA *edit,
                             st_MZDSK_DISC *disc, bool busy, bool *is_dirty, bool *needs_reload );
void panel_settings_render ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg );
}

#include "ui_helpers.h"
#include "app_frame_imgui.h"
#include "dialogs_imgui.h"
#include "file_dialogs_imgui.h"
#include "save_flow_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "ui_probe.h"


/** @brief Session manager - v tomto okně je max 1 disk otevřený. */
static st_MZDISK_SESSION_MANAGER g_session_mgr;

/** @brief Klíč pro identifikaci Open Disk dialogu v IGFD. */
static const char *OPEN_DIALOG_KEY = "OpenDiskDlg";

/** @brief Klíč pro identifikaci Save As dialogu v IGFD. */
static const char *SAVEAS_DIALOG_KEY = "SaveAsDiskDlg";

/** @brief Klíč pro identifikaci Save Copy As dialogu v IGFD (není panelový, přepnutí panelu ho nezavře). */
static const char *SAVECOPY_DIALOG_KEY = "SaveCopyDiskDlg";

/**
 * @brief Session id, pro kterou je otevřený Open Disk dialog.
 *
 * IGFD je singleton - může být otevřený jen jeden dialog. Uložíme si id
 * session, ze které uživatel dialog otevřel; při zpracování výsledku
 * načteme DSK do té session (ne do aktuálně fokusované).
 *
 * 0 = dialog není otevřený nebo cíl byl zapomenut.
 */
static uint64_t g_open_dialog_target_id = 0;

/**
 * @brief Session id, pro kterou je otevřený Save As dialog.
 */
static uint64_t g_saveas_dialog_target_id = 0;

/**
 * @brief Session id, pro kterou je otevřený Save Copy As dialog (0 = žádný).
 */
static uint64_t g_savecopy_dialog_target_id = 0;

/**
 * @brief Session id, do které se otevře disk vytvořený v Create dialogu.
 *
 * 0 = použije se primární session (nebo se vytvoří nová).
 */
static uint64_t g_create_target_id = 0;

/** @brief Globální konfigurace aplikace (mzdisk.ini). */
static st_MZDISK_CONFIG g_config;

/** @brief Watch stav pro detekci externích změn mzdisk.ini z jiných instancí. */
static st_MZDISK_CONFIG_WATCH g_config_watch;

/**
 * @brief Adresář nastavení k zobrazení v Settings (UTF-8).
 *
 * Mimo režim snímků absolutní cesta zvoleného adresáře: SDL_GetPrefPath(),
 * MZDISK_CONFIG_DIR (relativní hodnota se spojí s pracovním adresářem
 * SDL_GetCurrentDirectory(), app_abs_display()), v nouzové cestě absolutní
 * pracovní adresář. Výjimky, kdy cesta absolutní není: selže-li
 * SDL_GetCurrentDirectory() nebo se spojení nevejde do bufferu, zůstane
 * relativní MZDISK_CONFIG_DIR beze změny a nouzová cesta je "." (Open Folder
 * pak ohlásí neúspěch). V režimu snímků neutrální text podle systému
 * (rozhodnutí R8), aby veřejný snímek neukázal jméno uživatele. Plní ho
 * app_config_dir_setup() nebo app_config_dir_shot_display() jednou při
 * startu, pak se nemění; do okna Settings se kopíruje do
 * st_PANEL_SETTINGS_DATA::config_dir (zobrazení a Open Folder).
 */
static char g_config_dir_display[MZDISK_CONFIG_PATH_MAX];

/**
 * @brief Cesta k mzdisk-imgui.ini v adresáři nastavení (cíl io.IniFilename).
 *
 * Prázdná v režimu snímků (rozložení oken se pak nečte ani neukládá) a při
 * oříznutí cesty; jinak "<adresář nastavení>/mzdisk-imgui.ini", v nouzové
 * cestě přesně "mzdisk-imgui.ini". Řetězec musí žít po celou dobu kontextu
 * ImGui (io.IniFilename se nekopíruje).
 */
static char g_imgui_ini_path[MZDISK_CONFIG_PATH_MAX];

/**
 * @brief Kořen zdrojů: "" = pracovní adresář, jinak adresář programu.
 *
 * Určen při startu přes mzdisk_paths_resource_root() (rozhodnutí R7),
 * čte se přes mzdisk_app_resource_root(). Relativní cesty zdrojů
 * ("ui_resources/imgui/...") se k němu připojují mzdisk_fs_path_join().
 */
static char g_resource_root[MZDISK_CONFIG_PATH_MAX];

/** @brief Stav okna "Create New Disk". */
static st_PANEL_CREATE_DATA g_create_data;

/** @brief Stav okna "Settings". */
static st_PANEL_SETTINGS_DATA g_settings_data;

/** @brief Id odpojeného okna, ze kterého se otevřelo Settings (0 = hlavní okno); po zavření se mu vrátí klávesnice. */
static uint64_t g_settings_caller_id = 0;

/* Rozsahy ručního měřítka v konfiguraci a rozsah --ui-dpi-scale musí
 * souhlasit s uikit (jediný zdroj pravdy je ui_scale.h). */
static_assert ( MZDISK_CONFIG_UI_SCALE_MIN == UI_SCALE_USER_MIN, "config min != uikit min" );
static_assert ( MZDISK_CONFIG_UI_SCALE_MAX == UI_SCALE_USER_MAX, "config max != uikit max" );
static_assert ( MZDISK_CONFIG_UI_SCALE_DEFAULT == UI_SCALE_USER_DEFAULT, "config default != uikit default" );
static_assert ( MZDISK_SHOT_DPI_SCALE_MIN == UI_SCALE_MONITOR_MIN, "shot dpi min != uikit monitor min" );
static_assert ( MZDISK_SHOT_DPI_SCALE_MAX == UI_SCALE_MONITOR_MAX, "shot dpi max != uikit monitor max" );
static_assert ( MZDISK_SHOT_MAP_BLOCK_MAX == PANEL_MAP_MAX_BLOCKS - 1, "shot map block max != map capacity" );

/** @brief Příznak: zobrazit About dialog. */
static bool g_show_about = false;

/**
 * @brief Příznak: zobrazit modál Keyboard Shortcuts (Help > Keyboard Shortcuts...).
 *
 * Nastavuje ho nabídka Help (a režim snímků `--shot-dialog shortcuts`),
 * spotřebuje ho render_shortcuts_modal() při volném zásobníku modálů.
 */
static bool g_show_shortcuts = false;

/**
 * @brief Režim snímků: nabídka Help hlavního okna se drží otevřená (`--shot-dialog help-menu`).
 *
 * Mimo režim snímků je vždy false.
 */
static bool g_shot_help_menu = false;

/** @brief Nejvyšší šířka sloupce akcí modálu Keyboard Shortcuts v logických px (delší akce se zalomí). */
#define SHORTCUTS_ACTION_MAX_W 380.0f

/** @brief Příznak: aplikace běží v režimu snímků (--shot-*); odkazy a příručka se pak neotevírají. */
static bool g_shot_mode = false;

/** @brief URL repozitáře projektu (About, Help > Project Website). */
static const char *const MZDISK_REPO_URL = "https://github.com/michalhucik/mzdisk";

/** @brief URL hlášení chyb (Help > Report a Bug). */
static const char *const MZDISK_ISSUES_URL = "https://github.com/michalhucik/mzdisk/issues";

/** @brief Textura loga aplikace pro About dialog a prázdný stav okna. */
static mzdisk_texture_t g_logo_texture = MZDISK_TEXTURE_INVALID;

/** @brief Šířka loga v pixelech. */
static int g_logo_width = 0;

/** @brief Výška loga v pixelech. */
static int g_logo_height = 0;

/** @brief Příznak: logo bylo načteno (nebo se pokus nezdařil). */
static bool g_logo_loaded = false;

/** @brief Cesta k PNG logu aplikace relativně ke kořeni zdrojů (g_resource_root). */
static const char *LOGO_PATH = "ui_resources/imgui/images/logo/mzdisk-logo.png";


/**
 * @brief Líně načte texturu loga (g_resource_root + LOGO_PATH) při prvním volání.
 *
 * Pokus o načtení proběhne jen jednou; při neúspěchu (i když se cesta
 * nevejde do bufferu) zůstane g_logo_texture == MZDISK_TEXTURE_INVALID
 * a volající logo vynechá.
 *
 * @pre Existuje kontext OpenGL (volá se uvnitř snímku); g_resource_root je určen.
 * @post g_logo_loaded == true; textura se uvolní na konci programu.
 */
static void logo_ensure_loaded ( void )
{
    if ( g_logo_loaded ) return;
    char path[MZDISK_CONFIG_PATH_MAX];
    if ( mzdisk_fs_path_join ( g_resource_root, LOGO_PATH, path, sizeof ( path ) ) == 0 ) {
        g_logo_texture = mzdisk_texture_load_png ( path, &g_logo_width, &g_logo_height );
    }
    g_logo_loaded = true;
}


extern "C" const char *mzdisk_app_resource_root ( void )
{
    return g_resource_root;
}


/**
 * @brief Zjistí absolutní pracovní adresář pro zobrazení a hlášky.
 *
 * @param[out] out      Cíl: výsledek SDL_GetCurrentDirectory() (UTF-8, končí
 *                      oddělovačem), při jeho chybě nebo oříznutí ".".
 * @param      out_size Velikost @p out včetně koncové nuly (> 0).
 *
 * @note Řetězec od SDL se uvolní SDL_free().
 */
static void app_cwd_display ( char *out, size_t out_size )
{
    char *cwd = SDL_GetCurrentDirectory ();
    if ( cwd != NULL && strlen ( cwd ) < out_size ) {
        snprintf ( out, out_size, "%s", cwd );
    } else {
        snprintf ( out, out_size, "%s", "." );
    }
    if ( cwd != NULL ) SDL_free ( cwd );
}


/** @brief Složka dialogů v režimu snímků; nemusí existovat, jen se zobrazí (New Disk, pole Directory). */
#define APP_SHOT_DIALOG_DIR "C:/mz800/disks"


/**
 * @brief Nastaví náhradní složku souborových dialogů (mzdisk_config_set_dialog_fallback()).
 *
 * Pracovní adresář, není-li kořenem (na macOS z Finderu je "/"), jinak
 * Dokumenty a domovská složka od SDL (UTF-8, existující), výběr
 * mzdisk_paths_dialog_fallback(). Dialog bez zapamatované složky pak
 * nezačne v kořeni disku.
 *
 * V režimu snímků je to vždy neutrální APP_SHOT_DIALOG_DIR: snímky jdou do
 * dokumentace a nesmí v nich být cesta z počítače, kde vznikly.
 *
 * @param shot_mode true = režim snímků (--shot-*).
 *
 * @note Řetězec SDL_GetCurrentDirectory() se uvolní SDL_free(); řetězce
 *       SDL_GetUserFolder() vlastní SDL.
 */
static void app_dialog_fallback_setup ( bool shot_mode )
{
    if ( shot_mode ) {
        mzdisk_config_set_dialog_fallback ( APP_SHOT_DIALOG_DIR );
        return;
    }
    char *cwd = SDL_GetCurrentDirectory ();
    mzdisk_config_set_dialog_fallback ( mzdisk_paths_dialog_fallback ( cwd, SDL_GetUserFolder ( SDL_FOLDER_DOCUMENTS ),
                                                                       SDL_GetUserFolder ( SDL_FOLDER_HOME ) ) );
    if ( cwd != NULL ) SDL_free ( cwd );
}


/**
 * @brief Zda je cesta absolutní ve smyslu mzdisk_paths_file_uri().
 *
 * Absolutní je cesta s písmenem disku ("C:...") nebo začínající '/' či '\\'.
 *
 * @param path Cesta (UTF-8); NULL = není absolutní.
 * @return true pro absolutní cestu.
 */
static bool app_path_is_absolute ( const char *path )
{
    if ( path == NULL ) return false;
    const unsigned char c0 = (unsigned char) path[0];
    const bool drive = ( ( c0 >= 'A' && c0 <= 'Z' ) || ( c0 >= 'a' && c0 <= 'z' ) ) && path[1] == ':';
    return drive || c0 == '/' || c0 == '\\';
}


/**
 * @brief Připraví absolutní podobu cesty pro zobrazení a file: URI (Open Folder).
 *
 * Absolutní @p path se zkopíruje beze změny. Relativní se spojí s pracovním
 * adresářem (SDL_GetCurrentDirectory() + mzdisk_fs_path_join()); když
 * SDL_GetCurrentDirectory() selže nebo se výsledek nevejde, zkopíruje se
 * @p path beze změny (oříznutá kopie, je-li delší než @p out).
 *
 * @param path     Cesta (UTF-8), nesmí být NULL.
 * @param[out] out Výsledek (UTF-8).
 * @param out_size Velikost @p out včetně koncové nuly (> 0).
 *
 * @note Řetězec od SDL se uvolní SDL_free(). Cesta se nenormalizuje
 *       (např. "./cfg" dá "<cwd>/./cfg").
 */
static void app_abs_display ( const char *path, char *out, size_t out_size )
{
    if ( !app_path_is_absolute ( path ) ) {
        char *cwd = SDL_GetCurrentDirectory ();
        const bool ok = ( cwd != NULL ) && mzdisk_fs_path_join ( cwd, path, out, out_size ) == 0;
        if ( cwd != NULL ) SDL_free ( cwd );
        if ( ok ) return;
    }
    snprintf ( out, out_size, "%s", path );
}


/**
 * @brief Najde první zdrojový adresář převzetí, který obsahuje mzdisk.ini.
 *
 * Stejné pořadí a stejný test jako mzdisk_paths_migrate_config(); slouží jen
 * ke složení hlášky při MZDISK_MIGRATE_FAILED (tehdy modul index nevrací).
 *
 * @param src_dirs  Zdrojové adresáře (prvek NULL se přeskočí, "" = pracovní adresář).
 * @param src_count Počet prvků @p src_dirs.
 * @return Index zdroje, nebo -1, když žádný mzdisk.ini nemá.
 */
static int app_migrate_find_source ( const char * const *src_dirs, int src_count )
{
    for ( int i = 0; i < src_count; i++ ) {
        char path[MZDISK_CONFIG_PATH_MAX];
        if ( src_dirs[i] == NULL ) continue;
        if ( mzdisk_fs_path_join ( src_dirs[i], MZDISK_CONFIG_FILENAME, path, sizeof ( path ) ) != 0 ) continue;
        if ( mzdisk_fs_is_file ( path ) ) return i;
    }
    return -1;
}


/**
 * @brief Zvolí adresář nastavení, převezme staré nastavení a připraví cesty (mimo režim snímků).
 *
 * Pořadí: MZDISK_CONFIG_DIR (SDL_getenv()) a výběr
 * mzdisk_paths_choose_config_dir(); jen když ENV není použitelná, teprve
 * SDL_GetPrefPath(NULL, "mzdisk") a druhý výběr nad PREF (výsledek je stejný
 * jako jeden výběr nad oběma, ale platná MZDISK_CONFIG_DIR uživatelský adresář
 * nezaloží); pak mzdisk_config_set_dir(). Pro ENV
 * a PREF pak převzetí mzdisk.ini (a mzdisk-imgui.ini) ze zdrojů
 * { pracovní adresář, adresář programu } (mzdisk_paths_migrate_config(),
 * rozhodnutí R3); v nouzové cestě (pracovní adresář, R2) se nic nepřebírá.
 * Nakonec naplní g_config_dir_display (absolutně, i pro relativní
 * MZDISK_CONFIG_DIR, viz app_abs_display()) a g_imgui_ini_path.
 *
 * Hlášky na stderr (anglicky): nepoužitelná zadaná MZDISK_CONFIG_DIR,
 * nouzová cesta do pracovního adresáře, provedené a nepovedené převzetí.
 * Chyba nikdy nezastaví start.
 *
 * @note Vedlejší efekty: SDL_GetPrefPath() (volaná jen bez použitelné
 *       MZDISK_CONFIG_DIR) zakládá uživatelský adresář;
 *       výběr může založit adresář MZDISK_CONFIG_DIR; převzetí zapisuje do
 *       zvoleného adresáře. Proto se v režimu snímků nevolá (rozhodnutí R4).
 * @note SDL_getenv() vrací UTF-8 i na Windows [neověřeno]: hlavička
 *       SDL_stdinc.h kódování neuvádí.
 * @pre Po SDL_Init(), UI vlákno, před mzdisk_config_load().
 * @post mzdisk_config_file_path() ukazuje do zvoleného adresáře;
 *       g_config_dir_display je neprázdný.
 */
static void app_config_dir_setup ( void )
{
    char cwd[MZDISK_CONFIG_PATH_MAX];
    app_cwd_display ( cwd, sizeof ( cwd ) );

    const char *env = SDL_getenv ( "MZDISK_CONFIG_DIR" );
    char dir[MZDISK_CONFIG_PATH_MAX];
    /* SDL_GetPrefPath() adresář zakládá, proto se volá až když MZDISK_CONFIG_DIR
     * chybí nebo je nepoužitelná; druhý výběr už zkouší jen PREF (ENV selhal). */
    en_MZDISK_CFGDIR_SOURCE source = mzdisk_paths_choose_config_dir ( env, NULL, dir, sizeof ( dir ) );
    if ( source != MZDISK_CFGDIR_ENV ) {
        char *pref = SDL_GetPrefPath ( NULL, "mzdisk" );
        source = mzdisk_paths_choose_config_dir ( NULL, pref, dir, sizeof ( dir ) );
        if ( pref != NULL ) SDL_free ( pref );
    }

    /* Výběr už ověřil délku s dočasným jménem, takže set_dir by neměl selhat;
     * kdyby přece, platí nouzová cesta do pracovního adresáře. */
    if ( source != MZDISK_CFGDIR_CWD && !mzdisk_config_set_dir ( dir ) ) {
        source = MZDISK_CFGDIR_CWD;
    }
    if ( source == MZDISK_CFGDIR_CWD ) {
        dir[0] = '\0';
        (void) mzdisk_config_set_dir ( "" );
    }
    if ( source == MZDISK_CFGDIR_CWD ) {
        snprintf ( g_config_dir_display, sizeof ( g_config_dir_display ), "%s", cwd );
    } else {
        /* relativní MZDISK_CONFIG_DIR: zobrazení a Open Folder potřebují absolutní cestu */
        app_abs_display ( dir, g_config_dir_display, sizeof ( g_config_dir_display ) );
    }

    if ( env != NULL && env[0] != '\0' && source != MZDISK_CFGDIR_ENV ) {
        fprintf ( stderr, "Warning: MZDISK_CONFIG_DIR '%s' is not usable, using '%s'.\n", env, g_config_dir_display );
    }
    if ( source == MZDISK_CFGDIR_CWD ) {
        fprintf ( stderr, "Warning: Cannot use the user settings folder, using the working directory.\n" );
    } else {
        const char * const src_dirs[2] = { "", SDL_GetBasePath () };
        int src_index = -1;
        en_MZDISK_MIGRATE mig = mzdisk_paths_migrate_config ( dir, src_dirs, 2, &src_index );
        if ( mig == MZDISK_MIGRATE_DONE ) {
            const char *from = ( src_index >= 0 && src_dirs[src_index][0] != '\0' ) ? src_dirs[src_index] : cwd;
            fprintf ( stderr, "Settings copied from '%s' to '%s'.\n", from, dir );
        } else if ( mig == MZDISK_MIGRATE_FAILED ) {
            int i = app_migrate_find_source ( src_dirs, 2 );
            const char *from = ( i >= 0 && src_dirs[i][0] != '\0' ) ? src_dirs[i] : cwd;
            fprintf ( stderr, "Warning: Cannot copy settings from '%s'; starting with defaults.\n", from );
        }
    }

    if ( mzdisk_fs_path_join ( dir, MZDISK_IMGUI_INI_FILENAME, g_imgui_ini_path, sizeof ( g_imgui_ini_path ) ) != 0 ) {
        g_imgui_ini_path[0] = '\0';
    }
}


/**
 * @brief Naplní g_config_dir_display pro režim snímků neutrálním textem (rozhodnutí R8).
 *
 * Windows `%APPDATA%\mzdisk\`, macOS `~/Library/Application Support/mzdisk/`,
 * jinak `~/.local/share/mzdisk/`. Nevolá SDL_GetPrefPath(), převzetí ani
 * mzdisk_config_set_dir() a na disk nesahá (rozhodnutí R4); g_imgui_ini_path
 * zůstává prázdná.
 */
static void app_config_dir_shot_display ( void )
{
#if defined ( _WIN32 )
    const char *text = "%APPDATA%\\mzdisk\\";
#elif defined ( __APPLE__ )
    const char *text = "~/Library/Application Support/mzdisk/";
#else
    const char *text = "~/.local/share/mzdisk/";
#endif
    snprintf ( g_config_dir_display, sizeof ( g_config_dir_display ), "%s", text );
    g_imgui_ini_path[0] = '\0';
}

static void raise_session_window ( st_MZDISK_SESSION *s );
static void session_window_name ( st_MZDISK_SESSION *s, char *buf, size_t size );
static void save_flow_open_save_as ( st_MZDISK_SESSION *s );
static void apply_pending_action ( st_MZDISK_SESSION *s );

/** @brief Dotazy při ukládání a ukončení (save_flow_imgui.h); `pending_exit` = čeká se na potvrzení ukončení aplikace. */
static st_MZDISK_SAVE_FLOW g_save_flow = { &g_session_mgr, false, false, 0, 0, raise_session_window,
                                           save_flow_open_save_as, apply_pending_action };

/** @brief Otevřené potvrzení "ukončit po dokončení defragmentace" (Exit během úlohy session). */
static bool g_exit_busy_open = false;

/** @brief Uživatel zvolil "Exit When Done": hlavní smyčka zavolá request_exit(), až žádná úloha neběží a žádné okno nečeká na odpověď (mzdisk_session_exit_must_wait()). */
static bool g_exit_when_idle = false;

/** @brief Write nebo Discard v #41 Hexdumpu uvolnil čekající ukončení (bug 2026-12-13-002): hlavní smyčka zavolá request_exit() znovu. */
static bool g_exit_retry = false;

/** @brief Některý Hexdump v tomto snímku edituje ASCII sloupec a chce znakovou frontu (st_PANEL_HEXDUMP_FRAME.wants_text_input); nuluje text_input_sync(). */
static bool g_text_input_wanted = false;

/** @brief Okno, na kterém rám sám zapnul textový vstup SDL (NULL = žádné); spravuje text_input_sync(). */
static SDL_Window *g_text_input_window = NULL;

/**
 * @brief Detached session, jejíž okno má render_session_window() v příštím snímku přenést do popředí (0 = žádná).
 *
 * Nastavuje raise_session_window(), když se modál otevře v jiném okně, než ve kterém uživatel právě je:
 * #41 Hexdumpu před ukončením (bug 2026-12-13-002), dotaz na soubor změněný na disku při ukončení a chyby
 * uložení po zrušeném ukončení (bug 2026-12-17-002, save_flow_imgui.h). Modál v okně za hlavním oknem nebo
 * v minimalizovaném okně by nebyl vidět a blokoval by vstup.
 */
static uint64_t g_raise_session_id = 0;

/** @brief Soubory k otevření z příkazové řádky, od druhého spuštění a puštěné do okna; zpracuje je open_queue_frame(). */
static st_MZDISK_PATHS g_open_files;

/** @brief Okno, které má u g_open_files přednost (kam se soubory pustily); 0 = žádné. */
static uint64_t g_open_prefer_id = 0;

/** @brief Druhé spuštění bez souboru: zvednout prázdné okno, nebo založit nové. */
static bool g_open_new_window = false;

/** @brief Přišla zpráva od druhého spuštění: hlavní smyčka obnoví minimalizované hlavní okno, bez něj se nekreslí. */
static bool g_open_wake = false;

/** @brief Zpráva od druhého spuštění ještě nemá žádnou viditelnou odezvu: když čeká na modál, open_queue_frame() přenese do popředí okno s ním. */
static bool g_open_alert = false;

/** @brief Otevřené okno se smí přenést do popředí (false s MZDISK_NO_WINDOW_RAISE). */
static bool g_open_raise = false;

/** @brief Spojení vedoucího procesu; NULL = tento proces zprávy nepřijímá. */
static st_MZDISK_INSTANCE *g_instance = NULL;

/**
 * @brief Soubory puštěné do okna ze systému, než je na konci snímku převezme system_drop_frame().
 *
 * Invariant: `complete` se nastaví až s koncem puštění (SDL_EVENT_DROP_COMPLETE), poloha patří k poslednímu souboru.
 */
static struct st_SYSTEM_DROP {
    st_MZDISK_PATHS files;      /**< Puštěné soubory (UTF-8). */
    SDL_WindowID window;        /**< Okno systému, kam se pustily. */
    float x;                    /**< Poloha v okně systému. */
    float y;                    /**< Poloha v okně systému. */
    bool complete;              /**< Puštění skončilo. */
    SDL_WindowID pos_window;    /**< Okno posledního SDL_EVENT_DROP_POSITION (0 = žádné od posledního puštění souborů). */
    float pos_x;                /**< Poslední poloha tahu v okně @c pos_window. */
    float pos_y;                /**< Poslední poloha tahu v okně @c pos_window. */
} g_system_drop;

/** @brief Text tooltipu a odmítnutí akcí nad zaneprázdněnou session (msgid; překládá se při použití). */
static const char *BUSY_ACTION_TIP = PANEL_DIR_BUSY_ACTION_TIP;


/** @brief Měřítko UI, při kterém byla naposledy nastavena šířka Places panelu IGFD. */
static float g_places_scale = 1.0f;

/**
 * @brief Převede šířku Places panelu IGFD (skutečné px) na "staré" px konfigurace.
 *
 * Používá měřítko, při kterém byla šířka nastavena (g_places_scale), takže
 * převod je stabilní i po změně měřítka za běhu.
 *
 * @return Šířka v "starých" px (písmo 28 px).
 */
static float places_width_legacy ( void )
{
    return ImGuiFileDialog::Instance ()->GetPlacesPaneWidth () / g_places_scale * 1.75f;
}

/**
 * @brief Nastaví šířku Places panelu IGFD z "starých" px při aktuálním měřítku UI.
 *
 * @param[in] legacy_px Šířka v "starých" px.
 * @post g_places_scale == aktuální měřítko UI.
 */
static void places_width_set_legacy ( float legacy_px )
{
    g_places_scale = ui_scale_get ();
    ImGuiFileDialog::Instance ()->SetPlacesPaneWidth ( LegacyPxToPx ( legacy_px ) );
}

/**
 * @brief Přenese měřítko UI do ImGui a zachová logickou šířku Places panelu.
 *
 * Zavolat po ui_scale_set_*(). Šířka se před aplikací převede na "staré" px
 * podle původního měřítka (g_places_scale) a znovu nastaví podle nového.
 */
static void apply_ui_scale_keep_places ( void )
{
    float legacy = places_width_legacy ();
    ui_scale_apply_to_imgui ();
    places_width_set_legacy ( legacy );
}

/* ==========================================================================
 *  Sdílení konfigurace mezi instancemi (mzdisk.ini watch)
 * ========================================================================== */

/**
 * @brief Uloží g_config a zaktualizuje baseline watch stavu.
 *
 * Wrapper nahrazující přímá volání mzdisk_config_save(&g_config) ve
 * všech call sites. Po úspěšném uložení zachytí novou signaturu souboru
 * jako baseline pro watch, takže vlastní zápis nevyvolá v
 * mzdisk_config_watch_poll() false-positive detekci externí změny.
 * V režimu deterministických snímků mzdisk_config_save() nic nezapisuje
 * (viz mzdisk_config_set_save_suppressed).
 *
 * Za otevřeného okna Settings zapíše mzdisk_config_save() kopii s poli
 * okna ze zálohy (filtr panel_settings_save_filter() zaregistrovaný při
 * startu), takže neuložený náhled se do INI ani do ostatních instancí
 * nedostane; totéž platí pro panely, které volají mzdisk_config_save()
 * přímo. Baseline watch posouvá i mzdisk_config_save() sám
 * (mzdisk_config_set_save_watch()); zde zůstává pro jistotu. g_config se nemění.
 */
static void save_and_mark ( void )
{
    if ( mzdisk_config_save ( &g_config ) ) {
        mzdisk_config_watch_mark_saved ( &g_config_watch );
    }
}


/**
 * @brief Aplikuje externí změnu konfigurace (z jiné běžící instance).
 *
 * Porovná pole mezi starou a novou konfigurací a pro změněné fieldy
 * vyvolá odpovídající handlery:
 * - jazyk: i18n_set_language
 * - last_create_dir (mění Create okno): panel_create_init (jen pokud
 *   dialog NENÍ otevřený, aby se nezmazal rozpracovaný stav uživatele)
 *
 * Ostatní fieldy (recent_files, ostatní paths, splittery,
 * charsety, export_dup_mode) se čtou per-frame, takže jejich
 * aktualizace v g_config (provedená volajícím) se projeví automaticky.
 *
 * @param old_cfg Aktuální stav v paměti před načtením z disku.
 * @param new_cfg Nový stav načtený z externě změněného mzdisk.ini.
 *
 * @pre old_cfg != NULL, new_cfg != NULL.
 */
static void apply_external_config_change ( const st_MZDISK_CONFIG *old_cfg,
                                            const st_MZDISK_CONFIG *new_cfg )
{
    if ( strcmp ( old_cfg->language, new_cfg->language ) != 0 ) {
        i18n_set_language ( new_cfg->language );
    }
    if ( old_cfg->ui_scale_percent != new_cfg->ui_scale_percent ) {
        ui_scale_set_user_percent ( new_cfg->ui_scale_percent );
        apply_ui_scale_keep_places ();
    }
    /* Re-init g_create_data, jen pokud dialog NENÍ otevřený - jinak
     * bychom smazali rozpracovaný stav. last_create_dir si dialog
     * natáhne při dalším otevření. */
    if ( !g_create_data.is_open &&
         strcmp ( old_cfg->last_create_dir, new_cfg->last_create_dir ) != 0 ) {
        panel_create_init ( &g_create_data, new_cfg );
    }
}


/* ==========================================================================
 *  Per-session operace (otevření, uložení, zavření, reload)
 *
 *  Všechny akce cílí na konkrétní "owner" session - tj. okno, ve kterém
 *  uživatel kliknul do menu/toolbaru. Tím se docílí, že File > Open
 *  v detached okně naplní právě tuto session, ne primární.
 * ========================================================================== */

/**
 * @brief Ohlásí neúspěšné otevření disku: stderr a chybový modál session.
 *
 * Důvod modálu zůstává text knihovny podle @p res (např. "Driver error").
 * Větu pod ním volí mzdisk_dlg_open_failure_note() podle toho, zda jde
 * soubor otevřít pro čtení (fopen ( filepath, "rb" ), stejně jako fallback
 * generic_driver v GUI): čitelný soubor s chybou DSK nebo formátu dostane
 * větu o poškozeném kontejneru DSK (mzdsk-dsk check, repair), jinak větu
 * o existenci souboru.
 *
 * Chybu Quick Disku (mzdisk_session_media_error() != NULL po
 * mzdisk_session_load()) ohlásí s tímto důvodem (msgid, překládá render)
 * a větou "Check that the file exists and is a valid Quick Disk image.".
 *
 * @param s        Session, do které se disk otevíral (modál se ukáže v jejím okně).
 * @param filepath Cesta k souboru média.
 * @param res      Kód chyby.
 * @post s->error_dialog je otevřený ("Open failed"), last_op FAILED.
 * @note Vedlejší efekt: soubor se krátce otevře pro čtení a hned zavře.
 */
static void report_open_error ( st_MZDISK_SESSION *s, const char *filepath, en_MZDSK_RES res )
{
    mzdisk_session_set_last_op ( s, LAST_OP_FAILED, N_ ( "Open" ) );
    const char *media_reason = mzdisk_session_media_error ( s );
    if ( media_reason ) {
        fprintf ( stderr, "Error opening disk '%s': %s\n", filepath, media_reason );
        mzdisk_dlg_error_set_reason ( &s->error_dialog, N_ ( "Open failed" ), filepath, media_reason,
                                      N_ ( "Check that the file exists and is a valid Quick Disk image." ) );
        return;
    }
    fprintf ( stderr, "Error opening disk '%s': %s\n", filepath, mzdsk_get_error ( res ) );
    bool readable = false;
    if ( filepath && filepath[0] ) {
        FILE *f = fopen ( filepath, "rb" );
        if ( f ) {
            readable = true;
            fclose ( f );
        }
    }
    mzdisk_dlg_error_set_res ( &s->error_dialog, N_ ( "Open failed" ), filepath, res,
                               mzdisk_dlg_open_failure_note ( res, readable ) );
}


/**
 * @brief Ohlásí, že nové okno nejde otevřít (dosažen MZDISK_MAX_SESSIONS): stderr a chybový modál.
 *
 * Důvod "At most %d windows can be open." se překládá už při vzniku chyby
 * (mzdisk_dlg_error_set_text() ukládá hotový reason_text), protože obsahuje
 * číslo; titulek a věta pod ním jsou msgid a překládají se při kreslení.
 * Změna jazyka za běhu otevřeného modálu tak důvod nepřeloží znovu
 * (ruling D6, uzavírá položku D2 "Důvod chyby limitu oken").
 *
 * @param origin Session okna, ze kterého akce vyšla; NULL = primární session.
 * @post Chybový modál cílové session je otevřený ("Cannot open a new window");
 *       bez cílové session jen stderr.
 */
static void report_window_limit ( st_MZDISK_SESSION *origin )
{
    fprintf ( stderr, "Error: maximum number of windows (%d) reached\n", MZDISK_MAX_SESSIONS );
    st_MZDISK_SESSION *t = origin ? origin : mzdisk_session_get_primary ( &g_session_mgr );
    if ( !t ) return;
    char reason[128];
    snprintf ( reason, sizeof ( reason ), _ ( "At most %d windows can be open." ), MZDISK_MAX_SESSIONS );
    mzdisk_dlg_error_set_text ( &t->error_dialog, N_ ( "Cannot open a new window" ), NULL, reason,
                                N_ ( "Close a window and try again." ) );
}


/**
 * @brief Načte DSK do zadané session, řeší dirty stav.
 *
 * Pokud owner má dirty disk, uloží si filepath do owner->pending_open_path.
 * Tím se v okně session otevře modál neuložených změn (render_session_modals()).
 * Po Save/Don't Save apply_pending_action nahraje DSK do session (replace
 * disk, okno zůstává).
 *
 * Nesmí se nastavit pending_close, protože user volil Open (= zaměnit
 * disk), ne Close (= zavřít okno). Jinak by se po Open otevřel druhý
 * unsaved dialog a Discard by okno zavřel.
 *
 * Pokud owner nemá disk (EMPTY) nebo má čistý disk, rovnou zavolá
 * mzdisk_session_load; chyba načtení jde na stderr a do chybového modálu
 * session (report_open_error()).
 *
 * Před tím chrání neuloženou editaci Hexdumpu (M4 dávky D6): load by ji
 * zahodil bez dotazu. Při mzdisk_session_hex_request() == true (session
 * přešla na Hexdump) uloží cestu do owner->pending_hex_open_path a skončí;
 * panel otevře #41 (Cancel, Discard, Write, u Quick Disku Save copy). Po Write
 * nebo Discard rám zavolá tuto funkci znovu (st_PANEL_HEXDUMP_FRAME::
 * replace_request == 1, st_PANEL_QD_HEX_FRAME::released); po Write je disk
 * dirty, takže následuje #2.
 *
 * @param owner Session, do které se DSK otevírá.
 * @param filepath Cesta k DSK souboru (zkopíruje se, smí být dočasná).
 */
static void open_disk_in_session ( st_MZDISK_SESSION *owner, const char *filepath )
{
    if ( !owner || !filepath || filepath[0] == '\0' ) return;

    /* neuložená editace Hexdumpu: přepnout na Hexdump a nechat rozhodnout #41 (M4 D6) */
    if ( mzdisk_session_hex_request ( owner, HEXDUMP_PENDING_OPEN ) ) {
        snprintf ( owner->pending_hex_open_path, sizeof ( owner->pending_hex_open_path ), "%s", filepath );
        g_session_mgr.active_id = owner->id;
        return;
    }

    if ( mzdisk_session_has_media ( owner ) && owner->is_dirty ) {
        /* Dirty - unsaved dialog. Po Save/Don't Save se v
         * apply_pending_action načte nový disk do TÉTO session
         * (replace disk, okno zůstává otevřené). Případné čekající
         * zavření okna tím zaniká (platí novější požadavek). */
        mzdisk_session_request_pending_open ( owner, filepath );
        g_session_mgr.active_id = owner->id;
        return;
    }

    /* Čistá session nebo EMPTY - načíst přímo. */
    en_MZDSK_RES res = mzdisk_session_load ( owner, filepath );
    if ( res != MZDSK_RES_OK ) {
        report_open_error ( owner, filepath, res );
        return;
    }
    mzdisk_config_add_recent ( &g_config, filepath );
    save_and_mark ();
    mzdisk_session_set_last_op ( owner, LAST_OP_OK, N_ ( "Open" ) );
}


/**
 * @brief Vytvoří nové detached okno (prázdná session bez disku).
 *
 * Výsledné okno má kompletní UI shell (menu + toolbar + welcome + statusbar)
 * a uživatel v něm může File > Open Disk nebo File > New Disk.
 *
 * @param origin Session okna, ze kterého akce vyšla (cíl chybového modálu
 *               při dosažení MZDISK_MAX_SESSIONS); NULL = primární session.
 */
static void create_new_window ( st_MZDISK_SESSION *origin )
{
    /* allow_primary = false: New Window vždy vytvoří detached okno,
     * i když by primární slot zrovna nebyl obsazen. Primární slot je
     * rezervovaný pro hlavní okno, které se inicializuje při startu. */
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &g_session_mgr, false );
    if ( !s ) report_window_limit ( origin );
}


/* ==========================================================================
 *  Menu bar
 * ========================================================================== */

/**
 * @brief Spustí samostatný proces mzdisk (File > Duplicate Process).
 *
 * Předá mu `--new-process`, jinak by jen otevřel okno v tomto procesu.
 *
 * Na macOS bere cestu programu od systému: v aplikaci `.app` je SDL_GetBasePath() složka Resources, ne složka programu.
 */
static void spawn_new_window ( void )
{
#ifdef _WIN32
    const char *exe = SDL_GetBasePath ();
    /* cesta od SDL je v UTF-8, úzké CreateProcessA by ji četlo v kódové stránce ANSI */
    char cmd[2048];
    wchar_t wcmd[2048];
    snprintf ( cmd, sizeof ( cmd ), "\"%smzdisk.exe\" --new-process", exe ? exe : "" );
    if ( MultiByteToWideChar ( CP_UTF8, 0, cmd, -1, wcmd, 2048 ) <= 0 ) return;
    STARTUPINFOW si;
    memset ( &si, 0, sizeof ( si ) );
    si.cb = sizeof ( si );
    PROCESS_INFORMATION pi;
    if ( CreateProcessW ( nullptr, wcmd, nullptr, nullptr, FALSE,
                          0, nullptr, nullptr, &si, &pi ) ) {
        CloseHandle ( pi.hThread );
        CloseHandle ( pi.hProcess );
    }
#else
    /* POSIX: fork + execl s absolutní cestou (audit M-40). Dříve se
     * volalo `system(cmd)` s uzavřenou cestou v uvozovkách a `&` pro
     * asynchronní běh - command injection přes shell metaznaky v cestě
     * (nepravděpodobné v praxi, ale zbytečné riziko). Bez shellu je
     * escape triviální - exec nezpracovává žádný path expansion. */
    char exe_path[1024];
#ifdef __APPLE__
    uint32_t exe_size = sizeof ( exe_path );
    if ( _NSGetExecutablePath ( exe_path, &exe_size ) != 0 ) return;
#else
    const char *exe = SDL_GetBasePath ();
    snprintf ( exe_path, sizeof ( exe_path ), "%smzdisk", exe ? exe : "" );
#endif
    pid_t pid = fork ();
    if ( pid == 0 ) {
        /* child: double-fork pro odpojení od parent process tree,
         * aby dítě neodeslalo SIGCHLD parentu. */
        pid_t pid2 = fork ();
        if ( pid2 == 0 ) {
            execl ( exe_path, exe_path, "--new-process", (char *) NULL );
            _exit ( 127 );
        }
        _exit ( 0 );
    } else if ( pid > 0 ) {
        int status;
        waitpid ( pid, &status, 0 );
    }
#endif
}


/**
 * @brief Sestaví filtr souborového dialogu Open (IGFD kolekce s přeloženými jmény).
 *
 * Pořadí: "Disk images (*.dsk *.mzq *.qdf)" (výchozí), "DSK images (*.dsk)",
 * "Quick Disk images (*.mzq *.qdf)", "All files". Jméno kolekce nesmí obsahovat
 * `{`, `}` ani `,` (syntaxe IGFD); "All files" je regulární výraz `((.*))`,
 * protože `.*` by IGFD vzal jako příponu s tečkou.
 *
 * @param buf  Výstup.
 * @param size Velikost @p buf.
 */
static void open_dialog_filters ( char *buf, size_t size )
{
    snprintf ( buf, size, "%s{.dsk,.mzq,.qdf},%s{.dsk},%s{.mzq,.qdf},%s{((.*))}",
               _ ( "Disk images (*.dsk *.mzq *.qdf)" ), _ ( "DSK images (*.dsk)" ),
               _ ( "Quick Disk images (*.mzq *.qdf)" ), _ ( "All files" ) );
}


/**
 * @brief Sestaví filtr dialogu Save As a Save Copy As podle média session.
 *
 * DSK: "DSK images (*.dsk)"; Quick Disk jen svůj formát ("QDF images (*.qdf)"
 * nebo "MZQ images (*.mzq)"), protože jiný formát vyrábí Convert copy.
 *
 * @param s    Session s médiem.
 * @param buf  Výstup.
 * @param size Velikost @p buf.
 */
static void save_dialog_filters ( const st_MZDISK_SESSION *s, char *buf, size_t size )
{
    if ( s->media == MZDISK_MEDIA_QD && s->qd && s->qd->img.format == QD_FORMAT_QDF ) {
        snprintf ( buf, size, "%s{.qdf}", _ ( "QDF images (*.qdf)" ) );
    } else if ( s->media == MZDISK_MEDIA_QD ) {
        snprintf ( buf, size, "%s{.mzq}", _ ( "MZQ images (*.mzq)" ) );
    } else {
        snprintf ( buf, size, "%s{.dsk}", _ ( "DSK images (*.dsk)" ) );
    }
}


/**
 * @brief Otevře file dialog pro výběr média (DSK, Quick Disk) do zadané session.
 *
 * Uloží si owner id do g_open_dialog_target_id - po potvrzení v dialogu
 * se médium načte do této session (filtr open_dialog_filters()). Uživatel tak může ze libovolného okna
 * otevřít Open dialog a výsledek přistane v tom konkrétním okně.
 * Nad zaneprázdněnou session (běží defragmentace) nedělá nic.
 *
 * @param owner Session, do které se po potvrzení DSK načte.
 */
static void open_file_dialog ( st_MZDISK_SESSION *owner )
{
    if ( !owner || mzdisk_session_is_busy ( owner ) ) return;
    g_open_dialog_target_id = owner->id;

    IGFD::FileDialogConfig config;
    config.path = mzdisk_config_dialog_dir ( &g_config, g_config.last_open_dir );
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal
                 | ImGuiFileDialogFlags_DontShowHiddenFiles
                 | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    char filters[512];
    open_dialog_filters ( filters, sizeof ( filters ) );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog (
        OPEN_DIALOG_KEY, _ ( "Open Disk Image" ), filters, config
    );
}


/**
 * @brief Otevře okno Create New Disk s cílem v zadaném okně.
 *
 * Společná akce položky File > New Disk..., tlačítka New Disk v liště
 * a tlačítka New Disk... prázdného stavu okna. Po vytvoření se disk
 * automaticky otevře do session g_create_target_id (viz hlavní smyčka).
 *
 * @param owner Session okna, ve kterém byla akce vyvolána; NULL = bez cíle
 *              (g_create_target_id = 0).
 * @post g_create_data je znovu inicializované z g_config a otevřené,
 *       g_create_target_id = owner->id nebo 0.
 */
static void open_create_dialog ( const st_MZDISK_SESSION *owner )
{
    panel_create_init ( &g_create_data, &g_config );
    g_create_data.is_open = true;
    g_create_target_id = owner ? owner->id : 0;
}


/**
 * @brief Kontrola cíle New Disk pro panel_create_render() (bugy 2026-12-16-007 a 2026-12-17-001).
 * @param path Cesta nového souboru (UTF-8).
 * @return mzdisk_session_check_new_disk() pro okno g_create_target_id.
 */
static en_MZDISK_TARGET create_check_target ( const char *path )
{
    return mzdisk_session_check_new_disk ( &g_session_mgr, g_create_target_id, path );
}


/**
 * @brief Kontrola cíle Get z diskety: soubor žádného okna se nepřepíše (RB7, bug 2026-12-17-003).
 * @param session_id Okno panelu.
 * @param path       Cílová cesta (UTF-8).
 * @return mzdisk_session_check_target() pro okno @p session_id.
 */
static en_MZDISK_TARGET panel_check_target ( uint64_t session_id, const char *path )
{
    return mzdisk_session_check_target ( &g_session_mgr, mzdisk_session_get_by_id ( &g_session_mgr, session_id ), path );
}


/**
 * @brief Session, v jejímž okně se kreslí okno Create New Disk.
 *
 * Okno Create se kreslí na konci render_session_frame() cílové session
 * (g_create_target_id), aby se postavilo nad okno, ze kterého bylo
 * otevřeno (mzdisk_dlg_place_next_window()). Neexistuje-li cíl (0, nebo
 * session mezitím zanikla), kreslí se v ##MainWindow.
 *
 * @return Otevřená session s id g_create_target_id; NULL = kreslit v ##MainWindow.
 */
static st_MZDISK_SESSION *create_window_host ( void )
{
    if ( g_create_target_id == 0 ) return NULL;
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &g_session_mgr, g_create_target_id );
    return ( s && s->is_open ) ? s : NULL;
}


/**
 * @brief Otevře disk ze seznamu posledních souborů.
 *
 * Společná akce položek File > Open Recent a řádků posledních souborů
 * v prázdném stavu okna. Disk se otevře do nového detached okna, když
 * platí aspoň jedno z: @p new_window (Shift+klik), owner == NULL, nebo
 * je v Settings zapnuté open_in_new_window a owner už disk má (bez disku
 * by nové okno vedle prázdného bylo matoucí). Jinak se disk otevře do
 * @p owner přes open_disk_in_session() (s neuloženými změnami se položí
 * dotaz na uložení).
 *
 * Cesta se před otevřením zkopíruje, protože typicky ukazuje do
 * g_config.recent_files, které open_disk_in_session() přeskládá
 * (mzdisk_config_add_recent()).
 *
 * @param owner      Session okna, ve kterém uživatel klikl; smí být NULL.
 * @param path       Cesta k DSK; NULL nebo prázdná = nic se nestane.
 * @param new_window true = otevřít v novém okně (Shift při kliknutí).
 * @note Při dosažení MZDISK_MAX_SESSIONS se nové okno nevytvoří; chyba jde
 *       na stderr a do chybového modálu @p owner (bez owner primární
 *       session). Vedlejší efekty: ty z open_disk_in_session()
 *       (načtení disku, změna recent_files, uložení konfigurace).
 */
static void open_recent_file ( st_MZDISK_SESSION *owner, const char *path, bool new_window )
{
    if ( !path || path[0] == '\0' ) return;

    char path_copy[MZDISK_CONFIG_PATH_MAX];
    snprintf ( path_copy, sizeof ( path_copy ), "%s", path );

    const bool use_new = new_window || !owner
                         || ( g_config.open_in_new_window && mzdisk_session_has_media ( owner ) );
    if ( !use_new ) {
        open_disk_in_session ( owner, path_copy );
        return;
    }
    st_MZDISK_SESSION *new_s = mzdisk_session_create_empty ( &g_session_mgr, false );
    if ( new_s ) {
        open_disk_in_session ( new_s, path_copy );
    } else {
        report_window_limit ( owner );
    }
}


/**
 * @brief Uloží disk dané session.
 *
 * Při chybě vypíše hlášku na stderr a otevře chybový modál session
 * (mzdisk_save_flow_report_error()); disk zůstává otevřený s neuloženými změnami.
 * Nad zaneprázdněnou session (běží defragmentace) nedělá nic. S neuloženou
 * editací Hexdumpu neuloží: přepne session na Hexdump a panel otevře #41
 * Unsaved Changes (panel_hexdump_request_save(), K12); po Discard rám
 * zavolá tuto funkci znovu (st_PANEL_HEXDUMP_FRAME::save_request).
 * Soubor, který se na disku od načtení změnil, nepřepíše: otevře dotaz
 * Cancel / Save As... / Overwrite (mzdisk_save_flow_session_modals(), bug 2026-12-17-002).
 *
 * @param owner Session, jejíž disk se má uložit.
 */
static void save_session_disk ( st_MZDISK_SESSION *owner )
{
    if ( !owner || !mzdisk_session_has_media ( owner ) ) return;
    if ( mzdisk_session_is_busy ( owner ) ) return;
    /* neuložená editace Hexdumpu: přepnout na Hexdump a nechat rozhodnout #41 (K12) */
    if ( owner->has_disk && panel_hexdump_request_save ( &owner->hexdump_data, false ) ) {
        owner->active_tab = MZDISK_TAB_HEXDUMP;
        return;
    }
    if ( !owner->is_dirty ) return;
    en_MZDSK_RES res = MZDSK_RES_OK;
    const en_MZDISK_SAVE_STEP step = mzdisk_session_save_or_ask ( &g_session_mgr, owner, MZDISK_SAVE_ASK_SAVE, &res );
    if ( step == MZDISK_SAVE_STEP_FAILED ) {
        mzdisk_save_flow_report_error ( owner, res, N_ ( "Save" ) );
    } else if ( step == MZDISK_SAVE_STEP_SAVED ) {
        mzdisk_session_set_last_op ( owner, LAST_OP_OK, N_ ( "Save" ) );
    }
}


/**
 * @brief Otevře Save As file dialog pro danou session.
 *
 * Nad zaneprázdněnou session (běží defragmentace) nedělá nic. S neuloženou
 * editací Hexdumpu dialog neotevře: přepne session na Hexdump a panel
 * otevře #41 (panel_hexdump_request_save(), K12); po Discard rám zavolá
 * tuto funkci znovu (st_PANEL_HEXDUMP_FRAME::save_request).
 *
 * Filtr podle média (save_dialog_filters()); se @p copy jde o Save Copy As
 * (klíč SAVECOPY_DIALOG_KEY, cíl g_savecopy_dialog_target_id): kopie média do
 * jiného souboru, okno zůstává u původního. Neuloženou editaci Hexdumpu hlídá
 * i Save Copy As (panel_hexdump_request_save_copy(), #41 Cancel / Discard),
 * protože kopie bere obraz v paměti bez ní; po Discard rám zavolá tuto
 * funkci s @p copy znovu (save_request == 3).
 *
 * @param owner Session, jejíž disk se má uložit pod jiným jménem.
 * @param copy  true = Save Copy As, false = Save As.
 */
static void save_as_dialog ( st_MZDISK_SESSION *owner, bool copy = false )
{
    if ( !owner || !mzdisk_session_has_media ( owner ) || mzdisk_session_is_busy ( owner ) ) return;
    /* neuložená editace Hexdumpu: přepnout na Hexdump a nechat rozhodnout #41 (K12) */
    const bool blocked = owner->has_disk && ( copy ? panel_hexdump_request_save_copy ( &owner->hexdump_data )
                                                   : panel_hexdump_request_save ( &owner->hexdump_data, true ) );
    if ( blocked ) {
        owner->active_tab = MZDISK_TAB_HEXDUMP;
        return;
    }
    if ( copy ) {
        g_savecopy_dialog_target_id = owner->id;
    } else {
        g_saveas_dialog_target_id = owner->id;
    }

    IGFD::FileDialogConfig config;
    config.path = mzdisk_config_dialog_dir ( &g_config, g_config.last_open_dir );
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal
                 | ImGuiFileDialogFlags_DontShowHiddenFiles
                 | ImGuiFileDialogFlags_ConfirmOverwrite
                 | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;

    /* navrhnout aktuální jméno souboru */
    const char *name = strrchr ( owner->filepath, '/' );
    if ( !name ) name = strrchr ( owner->filepath, '\\' );
    config.fileName = name ? name + 1 : owner->filepath;

    char filters[256];
    save_dialog_filters ( owner, filters, sizeof ( filters ) );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog (
        copy ? SAVECOPY_DIALOG_KEY : SAVEAS_DIALOG_KEY, copy ? _ ( "Save Disk Copy As" ) : _ ( "Save Disk As" ),
        filters, config
    );
}


/**
 * @brief Otevře dialog Save As z dotazu na změněný soubor (st_MZDISK_SAVE_FLOW::open_save_as).
 * @param s Session, jejíž disk se má uložit pod jiným jménem (save_as_dialog()).
 */
static void save_flow_open_save_as ( st_MZDISK_SESSION *s )
{
    save_as_dialog ( s );
}


/**
 * @brief Obnoví z minimalizace a přenese nahoru OS okno viewportu ImGui.
 *
 * PlatformHandle viewportu je u backendu SDL3 SDL_WindowID
 * (imgui_impl_sdl3.cpp); okno se dohledá přes SDL_GetWindowFromID().
 *
 * @param vp Viewport okna; NULL nebo viewport bez OS okna = bez efektu.
 * @pre UI vlákno, po inicializaci backendu SDL3.
 * @note Vedlejší efekt: změna stavu a pořadí OS oken (SDL_RestoreWindow(), SDL_RaiseWindow()).
 */
static void raise_viewport_window ( ImGuiViewport *vp )
{
    if ( !vp || !vp->PlatformHandle ) return;
    SDL_Window *w = SDL_GetWindowFromID ( (SDL_WindowID) (intptr_t) vp->PlatformHandle );
    if ( !w ) return;
    if ( SDL_GetWindowFlags ( w ) & SDL_WINDOW_MINIMIZED ) SDL_RestoreWindow ( w );
    SDL_RaiseWindow ( w );
}


/**
 * @brief Je kromě hlavního okna vidět ještě jiné okno systému tohoto programu?
 * @return true = aspoň jeden další viewport ImGui má okno systému a není minimalizovaný.
 * @pre UI vlákno, po ImGui::UpdatePlatformWindows().
 */
static bool other_window_visible ( void )
{
    const ImGuiPlatformIO &pio = ImGui::GetPlatformIO ();
    for ( int i = 1; i < pio.Viewports.Size; i++ ) {
        const ImGuiViewport *vp = pio.Viewports[i];
        if ( vp->PlatformWindowCreated && !( vp->Flags & ImGuiViewportFlags_IsMinimized ) ) return true;
    }
    return false;
}


/**
 * @brief Obnoví minimalizované okno, ve kterém čeká modál (bug 2026-12-19-005).
 *
 * Modál blokuje všechna okna programu. V minimalizovaném okně by nebyl vidět a ostatní okna by vypadala zamrzle.
 * Okno se obnoví, když se v něm modál právě otevřel (dotaz při ukončení, About z odpojeného okna) a při kliknutí
 * do jiného okna programu. Minimalizovat okno s otevřeným modálem tedy jde.
 *
 * @pre UI vlákno, uvnitř snímku ImGui po vykreslení oken.
 * @note Vedlejší efekt: raise_viewport_window().
 */
static void reveal_minimized_modal ( void )
{
    static ImGuiID s_last_modal = 0;
    ImGuiWindow *modal = ImGui::GetTopMostPopupModal ();
    const ImGuiID id = modal ? modal->ID : 0;
    const bool appeared = id != s_last_modal;
    s_last_modal = id;
    if ( !modal || !modal->Viewport || !( modal->Viewport->Flags & ImGuiViewportFlags_IsMinimized ) ) return;
    if ( appeared || ImGui::IsMouseClicked ( ImGuiMouseButton_Left ) ) raise_viewport_window ( modal->Viewport );
}


/**
 * @brief Přenese okno session do popředí, aby byl vidět modál, který se v něm otevře (bugy 2026-12-13-002 a 2026-12-17-002).
 *
 * Volá se po zavření Settings otevřeného z odpojeného okna, z request_exit() (#41 Hexdumpu, okno s čekajícím dotazem na
 * změněný soubor) a jako st_MZDISK_SAVE_FLOW::raise_window: po Save All
 * okno, které se ptá první, po odpovědi další tázané okno, nebo hlavní okno
 * se seznamem zbylých disků, a po zrušeném ukončení okna s chybou uložení.
 *
 * Primární session žije v hlavním okně: to se přenese hned. Detached
 * session má vlastní okno ImGui, které existuje až v jejím snímku:
 * nastaví g_raise_session_id a fokus i přenesení OS okna provede
 * render_session_window() v příštím snímku.
 *
 * @param s Session; NULL = bez efektu.
 * @pre UI vlákno.
 */
static void raise_session_window ( st_MZDISK_SESSION *s )
{
    if ( !s ) return;
    if ( s->is_primary ) {
        raise_viewport_window ( ImGui::GetMainViewport () );
    } else {
        g_raise_session_id = s->id;
    }
}


/**
 * @brief Po zavření Settings vrátí klávesnici odpojenému oknu, ze kterého se otevřelo.
 *
 * Okno, které uživatel mezitím minimalizoval nebo zavřel, se nemění.
 *
 * @pre UI vlákno, snímek ImGui; volá se, když Settings není otevřené.
 * @post g_settings_caller_id == 0.
 */
static void settings_return_focus ( void )
{
    if ( g_settings_caller_id == 0 ) return;
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &g_session_mgr, g_settings_caller_id );
    g_settings_caller_id = 0;
    if ( !s ) return;
    char title[320];
    session_window_name ( s, title, sizeof ( title ) );
    const ImGuiWindow *w = ImGui::FindWindowByName ( title );
    if ( w && w->Viewport && ( w->Viewport->Flags & ImGuiViewportFlags_IsMinimized ) ) return;
    raise_session_window ( s );
}


/**
 * @brief Zavře session (okno i případný disk), s dialogem pokud dirty.
 *
 * Pokud je to primární session, zavře se jen disk a hlavní okno zůstane
 * s prázdnou primární session (welcome screen, Open a Recent míří do něj;
 * mzdisk_session_close_disk_by_id(), bug 2026-12-10-001).
 * Pokud je to detached session, její OS okno se zavře.
 * Zaneprázdněnou session (běží defragmentace, bug 2026-12-10-006)
 * nezavře a otevře modál "okno nejde zavřít" (busy_notice_open).
 *
 * Neuloženou editaci Hexdumpu chrání stejně jako Open (bug 2026-12-13-002):
 * s ní přepne session na Hexdump a panel otevře #41 (Cancel, Discard,
 * Write); po Write nebo Discard rám nastaví pending_hex_close a na konci
 * snímku session zavolá tuto funkci znovu (po Write je disk dirty, takže
 * následuje #2). Cancel i neúspěšný Write (chybový modál) zavření zruší,
 * editace zůstane. Čeká-li už v #41 jiná akce, nepřepíše ji: jen přepne
 * na Hexdump a zavření zruší.
 *
 * @param owner Session k zavření.
 */
static void close_session_window ( st_MZDISK_SESSION *owner )
{
    if ( !owner ) return;
    /* Bez disku - "Close Disk" ztrácí smysl. Prázdné primární okno už
     * je ve výchozím stavu, detached by se zavřelo celé, což je
     * nečekané chování (user klikl na Close Disk, ne Close Window). */
    if ( !mzdisk_session_has_media ( owner ) ) return;
    if ( mzdisk_session_is_busy ( owner ) ) {
        owner->busy_notice_open = true;
        return;
    }
    /* neuložená editace Hexdumpu: přepnout na Hexdump a nechat rozhodnout #41 (bug 2026-12-13-002);
       už otevřený #41 jiné akce se nepřepisuje */
    if ( mzdisk_session_hex_request ( owner, HEXDUMP_PENDING_CLOSE ) ) {
        g_session_mgr.active_id = owner->id;
        return;
    }
    if ( owner->is_dirty ) {
        mzdisk_session_request_pending_close ( owner );
        g_session_mgr.active_id = owner->id;
    } else {
        mzdisk_session_close_disk_by_id ( &g_session_mgr, owner->id );
    }
}


/**
 * @brief Požádá o ukončení aplikace (s konfirmačním dialogem pokud dirty).
 *
 * Prochází všechny otevřené sessions. Pokud aspoň jedna je dirty,
 * nastaví g_save_flow.pending_exit = true a unsaved dialog se bude sekvenčně
 * spouštět pro každou dirty session (bulk dialog je plánován pro Fázi 3).
 *
 * Běží-li úloha některé session (defragmentace), aplikace se neukončí:
 * otevře se potvrzení g_exit_busy_open ("Exit When Done"); po potvrzení
 * hlavní smyčka zavolá request_exit() znovu, až žádná úloha neběží a žádné
 * okno nečeká na odpověď na dotaz (mzdisk_session_exit_must_wait()).
 *
 * Před dotazem na neuložené disky projde okna s neuloženou editací
 * Hexdumpu (bug 2026-12-13-002), jedno po druhém, aktivní okno první:
 * první takové přepne na Hexdump, přenese do popředí
 * (raise_session_window()) a panel otevře #41 (Cancel, Discard, Write).
 * Po Write nebo Discard nastaví rám g_exit_retry a hlavní smyčka zavolá
 * request_exit() znovu (další okno s editací, pak #3 nebo konec); Cancel
 * i neúspěšný Write (chybový modál) ukončení zruší. Čeká-li už v některém
 * okně #41 jiná akce, ukončení se zruší: okno se přepne na Hexdump
 * a přenese do popředí, čekající akce se nepřepíše a uživatel ukončení
 * zopakuje po jejím vyřízení.
 *
 * Totéž platí pro okno, které čeká na odpověď, zda přepsat soubor změněný
 * na disku (mzdisk_session_save_ask_first()): přenese se do popředí
 * a ukončení nic dalšího neotevře; ukončení, ze kterého dotaz vyšel, běží dál.
 */
static void request_exit ( bool *running )
{
    if ( mzdisk_session_any_busy ( &g_session_mgr ) ) {
        g_exit_busy_open = true;
        return;
    }
    if ( st_MZDISK_SESSION *asked = mzdisk_session_save_ask_first ( &g_session_mgr ) ) {
        raise_session_window ( asked );
        return;
    }
    /* pořadí: aktivní okno (odkud ukončení nejspíš přišlo), pak ostatní */
    st_MZDISK_SESSION *order[MZDISK_MAX_SESSIONS + 1];
    int n = 0;
    st_MZDISK_SESSION *active = mzdisk_session_get_by_id ( &g_session_mgr, g_session_mgr.active_id );
    if ( active ) order[n++] = active;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( &g_session_mgr.sessions[i] != active ) order[n++] = &g_session_mgr.sessions[i];
    }
    for ( int i = 0; i < n; i++ ) {
        st_MZDISK_SESSION *s = order[i];
        if ( !s->is_open ) continue;
        /* #41 už je otevřený (jiná čekající akce) nebo ho otevře stráž: rozhodne se tam */
        if ( mzdisk_session_hex_request ( s, HEXDUMP_PENDING_EXIT ) ) {
            g_session_mgr.active_id = s->id;
            raise_session_window ( s );
            return;
        }
    }
    bool any_dirty = false;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( g_session_mgr.sessions[i].is_open &&
             g_session_mgr.sessions[i].is_dirty ) {
            any_dirty = true;
            break;
        }
    }
    if ( any_dirty ) {
        g_save_flow.pending_exit = true;
    } else {
        *running = false;
    }
}


/**
 * @brief Určí kód jazyka rozhraní pro výběr příručky ("auto" se vyhodnotí).
 *
 * Jazyk se bere z hlavičky skutečně načteného gettext katalogu (gettext("")
 * s prázdným msgid); řádek Language: z ní vytáhne mzdisk_paths_lang_from_po_header()
 * (bez regionu, např. "cs"). Příručka tak odpovídá jazyku, ve kterém rozhraní
 * opravdu je, ať ho vybralo g_config.language nebo "auto". Bez katalogu
 * (angličtina, katalog nenalezen) je hlavička prázdná a výsledek "" (příručka
 * pak vybere angličtinu).
 *
 * @param[out] out Kód jazyka (UTF-8, nejvýš out_size - 1 bajtů); "" = bez katalogu.
 * @param out_size Velikost @p out včetně koncové nuly (> 0).
 */
static void app_ui_language ( char *out, size_t out_size )
{
    /* prázdný msgid přes proměnnou: xgettext na literál _("") varuje (rezervováno pro hlavičku) */
    const char *header_msgid = "";
    mzdisk_paths_lang_from_po_header ( gettext ( header_msgid ), out, out_size );
}


/**
 * @brief Otevře URL v systémovém prohlížeči; při selhání ukáže chybový modál.
 *
 * V režimu snímků nedělá nic.
 *
 * @param url    Adresa (UTF-8) k otevření přes SDL_OpenURL().
 * @param origin Session okna, ze kterého akce vyšla; NULL = primární session.
 * @post Selhání SDL_OpenURL() otevře chybový modál cílové session
 *       ("Cannot open the link"; adresa je v textu důvodu, řádek File se
 *       nepoužije), bez cílové session jen stderr.
 */
static void app_open_url ( const char *url, st_MZDISK_SESSION *origin )
{
    if ( g_shot_mode ) return;
    if ( SDL_OpenURL ( url ) ) return;
    fprintf ( stderr, "Error: cannot open %s: %s\n", url, SDL_GetError () );
    st_MZDISK_SESSION *t = origin ? origin : mzdisk_session_get_primary ( &g_session_mgr );
    if ( !t ) return;
    char reason[MZDISK_DLG_REASON_MAX];
    snprintf ( reason, sizeof ( reason ), _ ( "Could not open %s: %s" ), url, SDL_GetError () );
    mzdisk_dlg_error_set_text ( &t->error_dialog, N_ ( "Cannot open the link" ), NULL, reason,
                                N_ ( "Open the address in a web browser manually." ) );
}


/**
 * @brief Otevře uživatelskou příručku GUI v systémovém prohlížeči (Help > User Manual, F1).
 *
 * Soubor hledá mzdisk_paths_manual() v kořenech SDL_GetBasePath()
 * a "" (pracovní adresář) pro jazyk z app_ui_language(); relativní nález se
 * převede na absolutní (app_abs_display()), file: URI vyrobí
 * mzdisk_paths_file_uri() a otevře SDL_OpenURL(). V režimu snímků nic.
 *
 * @param origin Session okna, ze kterého akce vyšla; NULL = primární session.
 * @post Příručka nenalezena nebo se nepodařilo ji otevřít: chybový modál
 *       cílové session ("Cannot open the user manual"), bez cílové session jen stderr.
 *       Byla-li příručka nalezena, ale systém ji neotevřel, je její absolutní
 *       cesta v řádku File modálu (k ručnímu otevření) a SDL_GetError() jde na stderr.
 */
static void app_open_manual ( st_MZDISK_SESSION *origin )
{
    if ( g_shot_mode ) return;

    char lang[MZDISK_CONFIG_LANG_MAX];
    app_ui_language ( lang, sizeof ( lang ) );
    const char *base = SDL_GetBasePath ();
    const char *roots[2] = { base ? base : "", "" };
    char found[MZDISK_CONFIG_PATH_MAX];
    char abs_path[MZDISK_CONFIG_PATH_MAX];
    static char uri[MZDISK_CONFIG_PATH_MAX * 3 + 16];

    const char *reason = NULL;
    const char *file = NULL;
    if ( mzdisk_paths_manual ( roots, base ? 2 : 1, lang, found, sizeof ( found ) ) != 0 ) {
        reason = N_ ( "The user manual was not found next to the program." );
    } else {
        app_abs_display ( found, abs_path, sizeof ( abs_path ) );
        file = abs_path;
        if ( mzdisk_paths_file_uri ( abs_path, uri, sizeof ( uri ) ) != 0 ) {
            reason = N_ ( "The system could not open the user manual file." );
        } else if ( !SDL_OpenURL ( uri ) ) {
            reason = N_ ( "The system could not open the user manual file." );
            fprintf ( stderr, "Error: cannot open %s: %s\n", uri, SDL_GetError () );
        }
    }
    if ( reason == NULL ) return;

    fprintf ( stderr, "Error: %s\n", reason );
    st_MZDISK_SESSION *t = origin ? origin : mzdisk_session_get_primary ( &g_session_mgr );
    if ( !t ) return;
    mzdisk_dlg_error_set_text ( &t->error_dialog, N_ ( "Cannot open the user manual" ), file, _ ( reason ),
                                N_ ( "The manual is in the docs folder of the distribution." ) );
}


/**
 * @brief Zapne nebo vypne textový vstup SDL podle editace ASCII sloupce Hexdumpu (bug 2026-12-10-002).
 *
 * SDL3 plní io.InputQueueCharacters jen se zapnutým textovým vstupem okna a backend ImGui
 * ho zapíná jen pro aktivní InputText; Hexdump ale všechny znaky ASCII sloupce bere jen ze
 * znakové fronty (bugy 2026-12-14-010 a -011). Rozhodnutí dělá mzdisk_frame_text_input_action(); vstup
 * se zapíná na okně s klávesovým fokusem (SDL_GetKeyboardFocus(), jako backend) a io.WantTextInput
 * se nemění, takže zkratky aplikace dál platí. Volá se jednou za snímek po vykreslení všech oken.
 *
 * @post g_text_input_wanted == false; g_text_input_window ukazuje na okno se vstupem zapnutým rámem, nebo NULL.
 * @note V režimu snímků se nevolá (bez klávesnice).
 */
static void text_input_sync ( void )
{
    const bool want = g_text_input_wanted;
    g_text_input_wanted = false;
    SDL_Window *focus = SDL_GetKeyboardFocus ();
    const en_MZDISK_FRAME_TEXT_INPUT act = mzdisk_frame_text_input_action (
        want, focus != NULL, focus != NULL && SDL_TextInputActive ( focus ),
        g_text_input_window != NULL, g_text_input_window == focus, ImGui::GetIO ().WantTextInput );
    if ( act == MZDISK_FRAME_TEXT_INPUT_START ) {
        if ( SDL_StartTextInput ( focus ) ) g_text_input_window = focus;
    } else if ( act == MZDISK_FRAME_TEXT_INPUT_STOP ) {
        /* okno mohlo mezitím zaniknout (odpojené okno); SDL neplatné okno odmítne chybou */
        (void) SDL_StopTextInput ( g_text_input_window );
        g_text_input_window = NULL;
    }
}


/**
 * @brief Zpracuje globální klávesové zkratky.
 *
 * Volá se každý frame. Zkratky fungují i když menu není otevřené.
 * Cílí na aktuálně fokusované okno (active_id) - pokud žádné není,
 * na primární session. Při io.WantTextInput ani při otevřeném modálu
 * (mzdisk_dlg_modal_busy(): potvrzení, formulář, file dialog, About,
 * Keyboard Shortcuts) se
 * neuplatní žádná, aby zkratka nezavřela okno nebo nevyměnila disk pod
 * otevřeným dialogem.
 *
 * Zkratky Ctrl+klávesa platí jen pro Ctrl bez Alt
 * (mzdisk_frame_is_shortcut_chord()): AltGr se na Windows hlásí jako
 * Ctrl+Alt a píše znaky (např. @ { } [ ]), takže AltGr+písmeno nebo
 * AltGr+číslice nesmí vyvolat Ctrl+písmeno (Exit, Close, ...) ani přepnout
 * panel.
 *
 * Ctrl+1 až Ctrl+7 (bez Shift, pořadí položek navigace) nastaví active_tab
 * cílové session s médiem na panel mzdisk_frame_tab_for_digit_media(), jen je-li
 * pro médium dostupný (u Quick Disku Ctrl+2 a Ctrl+3 nic) a není otevřený žádný popup ani modál
 * (ImGui::IsPopupOpen() s ImGuiPopupFlags_AnyPopupId
 * | ImGuiPopupFlags_AnyPopupLevel); jinak se nic nezmění.
 *
 * @param[out] running Příznak běhu smyčky.
 */
static void process_shortcuts ( bool *running )
{
    ImGuiIO &io = ImGui::GetIO ();

    /* ignorovat zkratky pokud je otevřený dialog nebo textový input */
    if ( io.WantTextInput ) return;

    /* otevřený modál (potvrzení, formulář, file dialog, About) má klávesnici pro sebe:
       Ctrl+W/O/S/N/Q ani Ctrl+1..7 nesmí pod ním zavřít okno nebo vyměnit disk */
    if ( mzdisk_dlg_modal_busy () ) return;

    /* Ctrl bez Alt - Ctrl+Alt je na Windows AltGr (psaní znaků), ne zkratka */
    const bool ctrl = mzdisk_frame_is_shortcut_chord ( io.KeyCtrl, io.KeyAlt );

    /* Aktuální cíl zkratky - naposled fokusované okno. */
    st_MZDISK_SESSION *target = mzdisk_session_get_active ( &g_session_mgr );
    if ( !target ) target = mzdisk_session_get_primary ( &g_session_mgr );

    /* Ctrl+N: New Window (prázdné detached okno).
     * Ctrl+Shift+N: Duplicate Process (samostatná instance mzdisk). */
    if ( ctrl && io.KeyShift && ImGui::IsKeyPressed ( ImGuiKey_N ) ) spawn_new_window ();
    else if ( ctrl && ImGui::IsKeyPressed ( ImGuiKey_N ) )           create_new_window ( target );

    /* Ctrl+O, Ctrl+S a Ctrl+Shift+S nad zaneprázdněnou session nedělají nic
       (funkce samy odmítnou); Ctrl+W otevře modál "okno nejde zavřít". */
    if ( ctrl && ImGui::IsKeyPressed ( ImGuiKey_O ) )   open_file_dialog ( target );
    if ( ctrl && io.KeyShift && ImGui::IsKeyPressed ( ImGuiKey_S ) ) save_as_dialog ( target );
    else if ( ctrl && ImGui::IsKeyPressed ( ImGuiKey_S ) )        save_session_disk ( target );
    if ( ctrl && ImGui::IsKeyPressed ( ImGuiKey_W ) )             close_session_window ( target );
    if ( ctrl && ImGui::IsKeyPressed ( ImGuiKey_Q ) )   request_exit ( running );

    /* F1 (bez modifikátorů): uživatelská příručka; stejná brána jako Ctrl+O výše
       (ne v textovém poli, ne pod modálem), v režimu snímků nic */
    if ( !io.KeyCtrl && !io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed ( ImGuiKey_F1, false ) ) {
        app_open_manual ( target );
    }

    /* Ctrl+1 až Ctrl+7 (bez Shift): přepnout panel cílové session,
     * jen na dostupný panel (FS panely jen u disku s FS) a jen bez
     * otevřeného popupu či modálu (menu, dialog), aby se panel pod
     * dialogem nepřepínal */
    const bool any_popup = ImGui::IsPopupOpen ( nullptr, ImGuiPopupFlags_AnyPopupId
                                                         | ImGuiPopupFlags_AnyPopupLevel );
    if ( ctrl && !io.KeyShift && !any_popup && target && mzdisk_session_has_media ( target ) ) {
        const bool fs_panels = mzdisk_session_has_fs_panels ( target );
        const int n_items = mzdisk_frame_nav_items ( NULL );
        for ( int d = 1; d <= n_items; d++ ) {
            if ( !ImGui::IsKeyPressed ( (ImGuiKey) ( ImGuiKey_1 + ( d - 1 ) ), false ) ) continue;
            const int tab = mzdisk_frame_tab_for_digit_media ( d, target->media, fs_panels );
            if ( tab >= 0 ) (void) mzdisk_session_request_tab ( target, tab );
        }
    }
}


/**
 * @brief Ukáže tooltip BUSY_ACTION_TIP nad posledním (i zakázaným) prvkem, je-li session zaneprázdněná.
 *
 * @param busy true = session okna je zaneprázdněná (mzdisk_session_is_busy()).
 * @pre Voláno hned za prvkem ImGui (MenuItem, BeginMenu, tlačítko).
 */
static void busy_item_tooltip ( bool busy )
{
    if ( busy && ImGui::IsItemHovered ( ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ImGui::SetTooltip ( "%s", _ ( BUSY_ACTION_TIP ) );
    }
}


/**
 * @brief Vykreslí menu bar pro konkrétní okno.
 *
 * Menu je per-okno: akce (Open, Save, Close, Reload) cílí na owner session.
 * Menu View obsahuje panely v pořadí navigace se zkratkami Ctrl+1 až Ctrl+7
 * (číslo = pořadí položky, ne tab);
 * vybraný je aktivní panel, klik nastaví owner->active_tab, nedostupné
 * panely (bez média, FS panely bez FS, u Quick Disku Geometry a Boot Sector,
 * mzdisk_frame_tab_available_media()) jsou zakázané; popisek podle média
 * (mzdisk_frame_nav_label(), u Quick Disku "Track").
 * Save, Save As, Save Copy As a Close Disk platí pro každé médium (DSK i Quick Disk).
 * Nad zaneprázdněnou session (běží defragmentace) jsou Open Disk, Open
 * Recent, Save, Save As, Save Copy As a Close Disk zakázané s tooltipem BUSY_ACTION_TIP.
 * Globální akce (Settings, About, Duplicate Process, Exit) jsou stejné
 * ve všech oknech.
 *
 * @param running Pointer na main loop flag (pro File > Exit).
 * @param owner Session, které toto menu patří (NULL = hlavní okno bez primární).
 */
static void render_main_menu ( bool *running, st_MZDISK_SESSION *owner )
{
    /* médium okna (DSK i Quick Disk): Save, Save As, Save Copy As, Close Disk, View */
    const bool has_media = mzdisk_session_has_media ( owner );
    /* běží defragmentace: Open, Open Recent, Save, Save As a Close Disk zakázané s tooltipem */
    const bool busy = mzdisk_session_is_busy ( owner );

    if ( ImGui::BeginMenu ( _ ( "File" ) ) ) {

            /* New Window deaktivovat při dosažení MZDISK_MAX_SESSIONS. */
            bool can_open_new = ( g_session_mgr.count < MZDISK_MAX_SESSIONS );
            if ( ImGui::MenuItem ( _ ( "New Window" ), mzdisk_keys_text ( "Ctrl+N" ), false,
                                    can_open_new ) )
                create_new_window ( owner );
            if ( !can_open_new && ImGui::IsItemHovered () ) {
                ImGui::SetTooltip ( "%s",
                    _ ( "Maximum number of windows reached." ) );
            }

            if ( ImGui::MenuItem ( _ ( "New Disk..." ) ) ) {
                open_create_dialog ( owner );
            }

            if ( ImGui::MenuItem ( _ ( "Open Disk..." ), mzdisk_keys_text ( "Ctrl+O" ), false, owner != nullptr && !busy ) )
                open_file_dialog ( owner );
            busy_item_tooltip ( busy );

            const bool recent_open = ImGui::BeginMenu ( _ ( "Open Recent" ), g_config.recent_count > 0 && !busy );
            busy_item_tooltip ( busy );
            if ( recent_open ) {
                bool shift = ImGui::GetIO ().KeyShift;
                /* Detekce duplicitních basename - pokud má více záznamů
                 * stejný název souboru, přidáme k duplicitním parent
                 * adresář pro rozlišení. ImGui::MenuItem používá label
                 * jako ID, takže duplicitní labely musí být vždy
                 * rozlišeny ##index suffixem kvůli kolizi ID. */
                bool is_dup[MZDISK_CONFIG_RECENT_MAX] = { false };
                const char *names[MZDISK_CONFIG_RECENT_MAX] = { nullptr };
                for ( int i = 0; i < g_config.recent_count; i++ ) {
                    const char *p = g_config.recent_files[i];
                    const char *n = strrchr ( p, '/' );
                    if ( !n ) n = strrchr ( p, '\\' );
                    names[i] = n ? ( n + 1 ) : p;
                }
                for ( int i = 0; i < g_config.recent_count; i++ ) {
                    for ( int j = i + 1; j < g_config.recent_count; j++ ) {
                        if ( strcmp ( names[i], names[j] ) == 0 ) {
                            is_dup[i] = true;
                            is_dup[j] = true;
                        }
                    }
                }
                for ( int i = 0; i < g_config.recent_count; i++ ) {
                    const char *path = g_config.recent_files[i];
                    const char *name = names[i];
                    /* Pokud je název duplicitní, přidáme parent adresář
                     * v závorce, aby uživatel rozlišil položky. ##i
                     * zajišťuje unikátní ImGui ID i pro duplicity. */
                    char label[MZDISK_CONFIG_PATH_MAX + 64];
                    if ( is_dup[i] ) {
                        /* najít parent dir name */
                        size_t name_off = (size_t) ( name - path );
                        char parent[128] = "";
                        if ( name_off >= 2 ) {
                            size_t sep_pos = name_off - 1;
                            size_t end = sep_pos;
                            size_t start = 0;
                            for ( size_t k = sep_pos; k > 0; k-- ) {
                                if ( path[k - 1] == '/' || path[k - 1] == '\\' ) {
                                    start = k;
                                    break;
                                }
                            }
                            size_t plen = end - start;
                            if ( plen >= sizeof ( parent ) ) plen = sizeof ( parent ) - 1;
                            memcpy ( parent, path + start, plen );
                            parent[plen] = '\0';
                        }
                        if ( parent[0] ) {
                            snprintf ( label, sizeof ( label ), "%s  (%s)##%d",
                                       name, parent, i );
                        } else {
                            snprintf ( label, sizeof ( label ), "%s##%d", name, i );
                        }
                    } else {
                        snprintf ( label, sizeof ( label ), "%s##%d", name, i );
                    }
                    if ( ImGui::MenuItem ( label ) ) {
                        open_recent_file ( owner, path, shift );
                    }
                    if ( ImGui::IsItemHovered () ) {
                        ImGui::SetTooltip ( "%s\n\n%s", path,
                                            _ ( "Shift+click to open in a new window" ) );
                    }
                }
                ImGui::Separator ();
                if ( ImGui::MenuItem ( _ ( "Clear Recent" ) ) ) {
                    mzdisk_config_clear_recent ( &g_config );
                    save_and_mark ();
                }
                ImGui::EndMenu ();
            }

            if ( ImGui::MenuItem ( _ ( "Save" ), mzdisk_keys_text ( "Ctrl+S" ), false, has_media && owner->is_dirty && !busy ) )
                save_session_disk ( owner );
            busy_item_tooltip ( busy );

            if ( ImGui::MenuItem ( _ ( "Save As..." ), mzdisk_keys_text ( "Ctrl+Shift+S" ), false, has_media && !busy ) )
                save_as_dialog ( owner );
            busy_item_tooltip ( busy );

            /* kopie média do jiného souboru, okno zůstává u původního */
            if ( ImGui::MenuItem ( _ ( "Save Copy As..." ), nullptr, false, has_media && !busy ) )
                save_as_dialog ( owner, true );
            busy_item_tooltip ( busy );

            /* Close Disk enabled jen pokud je skutečně médium načtené.
             * Bez média by Close na EMPTY session zavřela okno
             * (riziko ztráty kontextu bez varování). */
            if ( ImGui::MenuItem ( _ ( "Close Disk" ), mzdisk_keys_text ( "Ctrl+W" ), false, has_media && !busy ) )
                close_session_window ( owner );
            busy_item_tooltip ( busy );

            ImGui::Separator ();

            if ( ImGui::MenuItem ( _ ( "Settings..." ) ) ) {
                /* už otevřené okno se jen vrátí do popředí, záloha pro Cancel zůstává z prvního otevření */
                if ( !g_settings_data.is_open ) panel_settings_begin_edit ( &g_settings_data, &g_config );
                else ImGui::SetWindowFocus ( "###settings" );
                /* Settings leží nad hlavním oknem; odpojené okno, ze kterého se otevírá, by ho zakrylo (bug 2026-12-17-027) */
                g_settings_caller_id = ( owner && !owner->is_primary ) ? owner->id : 0;
                if ( g_settings_caller_id != 0 ) raise_viewport_window ( ImGui::GetMainViewport () );
            }

            ImGui::Separator ();

            /* Duplicate Process - spustí druhou nezávislou instanci mzdisk. */
            if ( ImGui::MenuItem ( _ ( "Duplicate Process" ), mzdisk_keys_text ( "Ctrl+Shift+N" ) ) )
                spawn_new_window ();

            if ( ImGui::MenuItem ( _ ( "Exit" ), mzdisk_keys_text ( "Ctrl+Q" ) ) )
                request_exit ( running );

            ImGui::EndMenu ();
        }

    /* View: panely v pořadí navigace; vybraný = aktivní panel okna,
     * nedostupný (bez disku, FS panely bez FS) je zakázaný */
    if ( ImGui::BeginMenu ( _ ( "View" ) ) ) {
        const bool fs_panels = mzdisk_session_has_fs_panels ( owner );
        const en_MZDISK_MEDIA media = owner ? owner->media : MZDISK_MEDIA_EMPTY;
        const int active = has_media ? mzdisk_frame_resolve_tab_media ( owner->active_tab, media, fs_panels ) : -1;
        const st_MZDISK_NAV_ITEM *items = nullptr;
        const int n_items = mzdisk_frame_nav_items ( &items );
        for ( int i = 0; i < n_items; i++ ) {
            char shortcut[16];
            snprintf ( shortcut, sizeof ( shortcut ), "Ctrl+%d", i + 1 );
            const bool enabled = has_media && mzdisk_frame_tab_available_media ( items[i].tab, media, fs_panels );
            /* popisek podle média; bez média popisek DSK */
            const char *label = mzdisk_frame_nav_label ( items[i].tab,
                                                         has_media ? media : MZDISK_MEDIA_DSK );
            if ( ImGui::MenuItem ( _ ( label ), mzdisk_keys_text ( shortcut ), items[i].tab == active, enabled ) ) {
                (void) mzdisk_session_request_tab ( owner, items[i].tab );
            }
        }
        ImGui::EndMenu ();
    }

    /* režim snímků (--shot-dialog help-menu): nabídka Help hlavního okna zůstane rozbalená;
       OpenPopup() má v liště menu stejné ID jako BeginMenu() se stejným popiskem */
    if ( g_shot_help_menu && owner && owner->is_primary && !ImGui::IsPopupOpen ( _ ( "Help" ) ) ) {
        ImGui::OpenPopup ( _ ( "Help" ) );
    }
    if ( ImGui::BeginMenu ( _ ( "Help" ) ) ) {
        if ( ImGui::MenuItem ( _ ( "User Manual" ), "F1" ) ) {
            app_open_manual ( owner );
        }
        if ( ImGui::MenuItem ( _ ( "Keyboard Shortcuts..." ) ) ) {
            g_show_shortcuts = true;
        }
        ImGui::Separator ();
        if ( ImGui::MenuItem ( _ ( "Project Website" ) ) ) {
            app_open_url ( MZDISK_REPO_URL, owner );
        }
        if ( ImGui::MenuItem ( _ ( "Report a Bug" ) ) ) {
            app_open_url ( MZDISK_ISSUES_URL, owner );
        }
        ImGui::Separator ();
        if ( ImGui::MenuItem ( _ ( "About mzdisk..." ) ) ) {
            g_show_about = true;
        }
        ImGui::EndMenu ();
    }
}


/* ==========================================================================
 *  About dialog
 * ========================================================================== */

/* ==========================================================================
 *  Modály neuložených změn, Reload, DnD, chyb a About (vrstva dialogů)
 * ========================================================================== */

/**
 * @brief Aplikuje odloženou akci (close okna nebo replace disku) pro session.
 *
 * Volá se po Save / Don't Save v modálu neuložených změn (render_session_modals()).
 * Akci vyzvedne mzdisk_session_take_pending(), která oba příznaky vynuluje,
 * takže se provede právě jedna (souběh Open a zavření okna, nález M5):
 *   - MZDISK_PENDING_OPEN -> nahradit disk v TÉTO session; při chybě
 *     zůstává dosavadní disk a otevře se chybový modál (report_open_error()).
 *   - MZDISK_PENDING_CLOSE -> mzdisk_session_close_disk_by_id(): detached okno
 *     se zavře celé, hlavní okno si ponechá prázdnou primární session
 *     (bug 2026-12-10-001).
 *   - MZDISK_PENDING_NONE -> nic.
 *
 * @param s Session, jejíž pending akce se má provést.
 * @post s->pending_close == false a s->pending_open_path je prázdná
 *       (pokud session nebyla zavřena; primární session se nezavírá, jen přijde o disk).
 */
static void apply_pending_action ( st_MZDISK_SESSION *s )
{
    if ( !s ) return;

    char path[MZDISK_MAX_PATH];
    const en_MZDISK_PENDING_ACTION action = mzdisk_session_take_pending ( s, path, sizeof ( path ) );
    if ( action == MZDISK_PENDING_OPEN ) {
        en_MZDSK_RES res = mzdisk_session_load ( s, path );
        if ( res != MZDSK_RES_OK ) {
            report_open_error ( s, path, res );
        } else {
            mzdisk_config_add_recent ( &g_config, path );
            save_and_mark ();
            mzdisk_session_set_last_op ( s, LAST_OP_OK, N_ ( "Open" ) );
        }
    } else if ( action == MZDISK_PENDING_CLOSE ) {
        mzdisk_session_close_disk_by_id ( &g_session_mgr, s->id );
    }
}


/**
 * @brief Provede reload disku v dané session ze souboru.
 *
 * Znovu načte médium (DSK nebo Quick Disk) do existující session
 * (mzdisk_session_reload()). Session samotná (okno) i zobrazený panel
 * zůstávají, mění se jen data média. Při úspěchu jsou všechny
 * neuložené změny zahozeny.
 *
 * Když soubor zmizel nebo už není platný, mzdisk_session_reload() médium
 * v paměti ponechá (i s neuloženými změnami) a tato funkce chybu ohlásí:
 * stderr, last_op FAILED a chybový modál session s titulkem "Reload failed"
 * (u chyby Quick Disku důvod mzdisk_session_media_error()).
 *
 * @param owner Session s otevřeným médiem; NULL nebo session bez média = nic.
 * @post Při chybě: médium session zůstává, owner->error_dialog je otevřený.
 */
static void reload_session_disk ( st_MZDISK_SESSION *owner )
{
    if ( !owner || !mzdisk_session_has_media ( owner ) ) return;
    /* běží defragmentace: Reload je v liště zakázaný, load by ho odmítl */
    if ( mzdisk_session_is_busy ( owner ) ) return;

    char path[MZDISK_MAX_PATH];
    strncpy ( path, owner->filepath, MZDISK_MAX_PATH - 1 );
    path[MZDISK_MAX_PATH - 1] = '\0';

    en_MZDSK_RES res = mzdisk_session_reload ( owner );
    if ( res != MZDSK_RES_OK ) {
        mzdisk_session_set_last_op ( owner, LAST_OP_FAILED, N_ ( "Reload" ) );
        const char *media_reason = mzdisk_session_media_error ( owner );
        if ( media_reason ) {
            fprintf ( stderr, "Error reloading disk '%s': %s\n", path, media_reason );
            mzdisk_dlg_error_set_reason ( &owner->error_dialog, N_ ( "Reload failed" ), path, media_reason,
                                          N_ ( "Check that the file exists and is a valid Quick Disk image." ) );
            return;
        }
        fprintf ( stderr, "Error reloading disk '%s': %s\n", path, mzdsk_get_error ( res ) );
        mzdisk_dlg_error_set_res ( &owner->error_dialog, N_ ( "Reload failed" ), path, res,
                                   N_ ( "Check that the file exists and is a valid DSK image." ) );
        return;
    }
    mzdisk_session_set_last_op ( owner, LAST_OP_OK, N_ ( "Reload" ) );
}


/**
 * @brief Reload disku session s dotazem při neuložených změnách disku (#4).
 *
 * Společná cesta tlačítka Reload v liště a pokračování po #41 Hexdumpu
 * (st_PANEL_HEXDUMP_FRAME::replace_request == 2 po Discard, M4 D6). S neuloženými
 * změnami disku jen nastaví pending_reload a active_id (dotaz položí modál
 * Reload v render_session_modals()), jinak disk rovnou znovu načte
 * (reload_session_disk()). Neuloženou editaci Hexdumpu musí volající
 * vyřešit předem (mzdisk_session_hex_request()).
 *
 * @param owner Session s diskem; NULL = nic.
 * @note Vedlejší efekty: ty z reload_session_disk(), změna g_session_mgr.active_id.
 */
static void request_reload ( st_MZDISK_SESSION *owner )
{
    if ( !owner ) return;
    if ( owner->is_dirty ) {
        owner->pending_reload = true;
        g_session_mgr.active_id = owner->id;
    } else {
        reload_session_disk ( owner );
    }
}


/**
 * @brief Dotaz na ztracené údaje při přesunu s Quick Diskem (Ctrl+drop) do této session.
 *
 * Seznam obsahuje jen nepřeskočené soubory, u kterých se něco ztratí, nad ním je jejich počet z celku. Když
 * ze zdroje nejde mazat (st_DND_PLAN::copy_only_reason), modál ukáže důvod
 * a nabídne jen Copy a Cancel.
 *
 * @param s Session okna; nesmí být NULL.
 * @pre Uvnitř okna session, UI vlákno.
 * @post Po odpovědi je přesun provedený nebo odmítnutý a panely obou oken přenačtené.
 */
static void render_dnd_loss_modal ( const st_MZDISK_SESSION *s )
{
    static char details[DND_MAX_FILES][256];
    const char *items[DND_MAX_FILES];
    const char *lines[DND_MAX_FILES];
    bool loss_open = ( dnd_get_loss_target_session_id () == s->id );
    const st_DND_PLAN *plan = loss_open ? dnd_get_loss_plan () : NULL;
    const char *reason = plan ? plan->copy_only_reason : NULL;
    int n = 0;
    for ( int k = 0; plan && k < plan->count; k++ ) {
        const st_DND_PLAN_ITEM *it = &plan->items[k];
        if ( it->action == DND_PLAN_ACT_SKIP || it->loss == 0 ) continue;
        dnd_loss_text ( it->loss, details[n], sizeof ( details[n] ) );
        items[n] = it->source_name;
        lines[n] = details[n];
        n++;
    }
    char head[512];
    const char *text = reason ? _ ( reason ) : NULL;
    if ( n ) {
        /* seznam ukazuje jen dotčené soubory: bez počtu by nebylo znát, že ostatní nic neztratí (P15) */
        int total = 0;
        const int lossy = dnd_plan_loss_count ( plan, &total );
        char count[160];
        snprintf ( count, sizeof ( count ), _ ( "Files that lose details: %d of %d" ), lossy, total );
        snprintf ( head, sizeof ( head ), "%s\n%s", count, _ ( "The target cannot store these file details:" ) );
        text = head;
    }
    const char *note = NULL;
    if ( n ) note = reason ? _ ( reason ) : _ ( "Copy keeps the files in the source, Move anyway deletes them." );
    const int r = mzdisk_dlg_move_loss ( "dnd_loss", &loss_open, text, items, lines, n, note, reason == NULL );
    if ( r == MZDISK_DLG_LOSS_CANCEL ) dnd_cancel_ask ();
    else if ( r != MZDISK_DLG_LOSS_PENDING ) dnd_user_chose_loss ( r == MZDISK_DLG_LOSS_MOVE );
}


/**
 * @brief Modály session v jejím okně: neuložené změny (#2), soubor změněný na disku, Reload (#4), soubor existuje při DnD (#5) a chybový modál.
 *
 * Volá se na konci rámu session (render_session_frame()), takže modál
 * stojí nad oknem, kterého se týká; frontu modálů drží vrstva dialogů
 * (nový modál čeká, dokud je otevřený jiný).
 *
 * - #2 (pending_close nebo pending_open_path): Cancel zruší odloženou
 *   akci, Don't Save ji provede bez uložení, Save uloží a pak ji provede;
 *   chyba uložení zůstane v patičce modálu (last_save_error). Dotaz na
 *   soubor změněný na disku má přednost (mzdisk_save_flow_session_modals()).
 * - #4 (pending_reload): potvrzení zahození změn a načtení disku ze souboru.
 * - #5 (čekající DnD dotaz s cílem v této session): volba
 *   Skip / Rename / Overwrite (+ Apply to all) -> dnd_user_chose_ask(),
 *   Cancel -> dnd_cancel_ask(); session s Quick Diskem Skip / Auto rename /
 *   Replace (bez Replace, když má kolidující jméno víc souborů,
 *   dnd_get_ask_can_overwrite()).
 * - Dotaz přesunu s Quick Diskem s cílem v této session
 *   (dnd_get_loss_plan()): ztracené údaje nebo důvod, proč ze zdroje nejde
 *   mazat; Copy a Move anyway -> dnd_user_chose_loss(), Cancel -> dnd_cancel_ask().
 * - Chybový modál session (s->error_dialog, mzdisk_save_flow_error_modal()).
 * - Oznámení "okno nejde zavřít během defragmentace" (s->busy_notice_open).
 *
 * @param s Session okna; nesmí být NULL.
 * @pre Uvnitř okna session (hlavní okno nebo detached okno), UI vlákno.
 * @post Session mohla být zavřena (apply_pending_action() při pending_close);
 *       volající pak na ni už nesahá.
 */
static void render_session_modals ( st_MZDISK_SESSION *s )
{
    char text[MZDISK_MAX_PATH + 128];
    const char *file_name = mzdisk_save_flow_file_name ( s );

    /* #2 neuložené změny a soubor změněný na disku */
    mzdisk_save_flow_session_modals ( &g_save_flow, s );
    if ( !s->is_open ) return;

    /* #4 Reload ze souboru se zahozením změn */
    bool reload_open = s->pending_reload;
    snprintf ( text, sizeof ( text ), _ ( "Reload \"%s\" from the file?" ), file_name );
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = _ ( "Reload" );
    c.text = text;
    c.warning = _ ( "All unsaved changes will be discarded!" );
    c.warning_tone = UI_FOOTER_TONE_WARN;
    c.confirm_label = _L ( "Reload" );
    c.destructive = true;
    const int rr = mzdisk_dlg_confirm ( "session_reload", &reload_open, &c );
    if ( rr == 1 ) {
        s->pending_reload = false;
        reload_session_disk ( s );
    } else if ( rr == 0 ) {
        s->pending_reload = false;
    }

    /* #5 DnD a Put: soubor v cíli už existuje (dup režim Ask; Put se ptá vždy, dnd_import_files()) */
    static bool s_dnd_apply_all = false;
    bool ask_open = ( dnd_get_ask_target_session_id () == s->id );
    /* Quick Disk: Overwrite je Replace na místě (RB2) */
    const bool ask_qd = ( s->media == MZDISK_MEDIA_QD );
    const int dr = ask_qd
                   ? mzdisk_dlg_file_exists_ex ( "dnd_ask", &ask_open, dnd_get_ask_conflict_name (),
                                                 panel_qd_exists_note ( dnd_get_ask_can_overwrite () ),
                                                 &s_dnd_apply_all, _L ( "Auto rename" ), _L ( "Replace" ),
                                                 dnd_get_ask_can_overwrite () )
                   : mzdisk_dlg_file_exists ( "dnd_ask", &ask_open, dnd_get_ask_conflict_name (),
                                              _ ( "Rename keeps both files: the new one gets a ~N suffix." ),
                                              &s_dnd_apply_all );
    if ( dr == MZDISK_DLG_DUP_CANCEL ) {
        dnd_cancel_ask ();
    } else if ( dr != MZDISK_DLG_DUP_PENDING ) {
        dnd_user_chose_ask ( mzdisk_dlg_dup_to_mode ( dr ), s_dnd_apply_all );
    }
    render_dnd_loss_modal ( s );

    /* chybový modál session (otevření, uložení, limit oken, DnD, Put) */
    mzdisk_save_flow_error_modal ( &g_save_flow, s );

    /* okno nejde zavřít, dokud běží defragmentace (křížek detached okna, Ctrl+W;
       File > Close Disk je během ní zakázané, modál neotevře) */
    (void) mzdisk_dlg_message ( "busy_close", &s->busy_notice_open, _ ( "Defragmentation" ),
                                _ ( "The window cannot be closed while the disk is being defragmented." ) );
}


/**
 * @brief Potvrzení ukončení během defragmentace (g_exit_busy_open).
 *
 * Otevírá ho request_exit(), když běží úloha některé session. "Exit When
 * Done" nastaví g_exit_when_idle: hlavní smyčka pak request_exit()
 * zopakuje, až žádná úloha neběží a žádné okno nečeká na odpověď na dotaz
 * (mzdisk_session_exit_must_wait()); případný modál neuložených změn
 * proběhne až potom. Cancel nic nemění.
 *
 * @pre Uvnitř ##MainWindow, UI vlákno.
 */
static void render_exit_busy_modal ( void )
{
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = _ ( "Defragmentation in progress" );
    c.text = _ ( "mzdisk will exit when the defragmentation finishes." );
    c.confirm_label = _L ( "Exit When Done##exit_busy" );
    c.destructive = false;
    if ( mzdisk_dlg_confirm ( "exit_busy", &g_exit_busy_open, &c ) == 1 ) {
        g_exit_when_idle = true;
    }
}


/**
 * @brief Šířka těla modálu About v px: nejširší z titulku, podtitulku a formuláře s hodnotami.
 *
 * Počítá se v témže snímku před otevřením okna, aby rozbalení oddílu
 * knihoven šířku neměnilo.
 *
 * @param labels      Popisky řádků formuláře (přeložené).
 * @param label_count Počet popisků.
 * @param control_px  Šířka nejširší hodnoty v px.
 * @param title       Text titulku (měří se tučným písmem 1,4x).
 * @return Šířka v px.
 */
static float about_body_width ( const char *const *labels, int label_count, float control_px, const char *title )
{
    float w = ui_px ( ui_form_fit_window_width ( 0.0f, labels, label_count, control_px ) - 2.0f * UI_WINDOW_PAD );
    ImFont *head_font = ui_font_bold () ? ui_font_bold () : ui_font_text ();
    ImGui::PushFont ( head_font, ImGui::GetStyle ().FontSizeBase * 1.4f );
    const float tw = ImGui::CalcTextSize ( title ).x;
    ImGui::PopFont ();
    if ( tw > w ) w = tw;
    const float sw = ImGui::CalcTextSize ( _ ( "Sharp MZ disk image manager" ) ).x;
    if ( sw > w ) w = sw;
    return ceilf ( w );
}


/**
 * @brief Text vystředěný na šířku obsahu okna.
 * @param text Text (UTF-8).
 */
static void about_centered_text ( const char *text )
{
    const float tw = ImGui::CalcTextSize ( text ).x;
    const float avail = ImGui::GetContentRegionAvail ().x;
    if ( avail > tw ) ImGui::SetCursorPosX ( ImGui::GetCursorPosX () + floorf ( ( avail - tw ) * 0.5f ) );
    ImGui::TextUnformatted ( text );
}


/**
 * @brief Hodnota řádku formuláře About: neproporcionální písmo, vedlejší barva.
 * @param value Text hodnoty.
 */
static void about_mono_value ( const char *value )
{
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
    {
        UiMonoFontScope mono;
        ImGui::TextUnformatted ( value );
    }
    ImGui::PopStyleColor ();
}


/** @brief Jméno a verze knihovny pro sbalitelné oddíly modálu About. */
typedef struct st_ABOUT_LIB {
    const char *name;    /**< Jméno knihovny (nepřekládá se). */
    const char *version; /**< Verze (řetězec makra *_VERSION nebo naformátovaná). */
} st_ABOUT_LIB;


/**
 * @brief Modál About mzdisk (#1, vzor form-b).
 *
 * Otevírá se z Help > About (g_show_about), jen při volném zásobníku
 * modálů (mzdisk_dlg_modal_busy()). Obsah: logo, název s verzí,
 * podtitulek, řádky formuláře Author / Copyright / License / Source code
 * (odkaz ui_link(), klik SDL_OpenURL(), bublina s URL) a dva sbalitelné
 * oddíly verzí knihoven (řádky formuláře s hodnotou mono). Patička
 * `_L("Close##about")` PRIMARY (Enter); Esc mimo aktivní prvek zavře.
 * Titulek má křížek (BeginPopupModal s p_open): klik zavře modál stejně
 * jako tlačítko Close.
 *
 * @pre Uvnitř ##MainWindow, UI vlákno.
 * @post Po otevření je g_show_about false; modál zavřený tlačítkem, Esc
 *       nebo křížkem zamkne Enter a Esc do konce snímku.
 */
static void render_about_modal ( void )
{
    static int s_frames = 0;
    char name[128];
    snprintf ( name, sizeof ( name ), "%s###about", _ ( "About mzdisk" ) );
    const ImGuiID pid = ImGui::GetCurrentWindow ()->GetID ( name );

    if ( g_show_about ) {
        if ( ImGui::IsPopupOpen ( pid, ImGuiPopupFlags_None ) ) {
            g_show_about = false;
        } else if ( !mzdisk_dlg_modal_busy () ) {
            mzdisk_dlg_focus_host ();
            ImGui::OpenPopupEx ( pid );
            s_frames = UI_MODAL_RECENTER_FRAMES;
            g_show_about = false;
        }
    }
    if ( !ImGui::IsPopupOpen ( pid, ImGuiPopupFlags_None ) ) return;

    const char *repo_url = MZDISK_REPO_URL;
    static const char *author = "Michal Hucik <hucik@ordoz.com>";
    static const char *copyright = "2018-2026 Michal Hucik";
    static const char *license = "GNU General Public License v3 (GPLv3)";

    int sdl_ver = SDL_GetVersion ();
    char sdl_buf[32];
    snprintf ( sdl_buf, sizeof ( sdl_buf ), "%d.%d.%d", SDL_VERSIONNUM_MAJOR ( sdl_ver ),
               SDL_VERSIONNUM_MINOR ( sdl_ver ), SDL_VERSIONNUM_MICRO ( sdl_ver ) );
    const st_ABOUT_LIB libs[] = {
        { "dsk",            DSK_VERSION },
        { "dsk_tools",      DSK_TOOLS_VERSION },
        { "generic_driver", GENERIC_DRIVER_VERSION },
        { "mzdsk_global",   MZDSK_GLOBAL_VERSION },
        { "mzdsk_detect",   MZDSK_DETECT_VERSION },
        { "mzdsk_ipldisk",  MZDSK_IPLDISK_VERSION },
        { "mzdsk_cpm",      MZDSK_CPM_VERSION },
        { "mzdsk_cpm_mzf",  MZDSK_CPM_MZF_VERSION },
        { "mzdsk_mrs",      MZDSK_MRS_VERSION },
        { "mzdsk_qd",       MZDSK_QD_VERSION },
        { "qd",             QD_VERSION },
        { "mzdsk_tools",    MZDSK_TOOLS_VERSION },
        { "mzdsk_hexdump",  MZDSK_HEXDUMP_VERSION },
        { "mzf",            MZF_VERSION },
        { "sharpmz_ascii",  SHARPMZ_ASCII_VERSION },
        { "endianity",      ENDIANITY_VERSION },
        { "output_format",  OUTPUT_FORMAT_VERSION },
        { "mzglyphs",       MZGLYPHS_VERSION },
        { "mz_vcode",       MZ_VCODE_VERSION },
    };
    const int lib_count = (int) ( sizeof ( libs ) / sizeof ( libs[0] ) );
    const st_ABOUT_LIB ext[] = {
        { "Dear ImGui", IMGUI_VERSION },
        { "SDL",        sdl_buf },
    };
    const int ext_count = (int) ( sizeof ( ext ) / sizeof ( ext[0] ) );

    /* popisky formuláře: čtyři řádky údajů a jména knihoven (sloupec popisků je společný) */
    const int info_count = 4;
    const char *labels[4 + 19 + 2];
    labels[0] = _ ( "Author" );
    labels[1] = _ ( "Copyright" );
    labels[2] = _ ( "License" );
    labels[3] = _ ( "Source code" );
    int label_count = info_count;
    for ( int i = 0; i < lib_count && label_count < (int) ( sizeof ( labels ) / sizeof ( labels[0] ) ); i++ )
        labels[label_count++] = libs[i].name;
    for ( int i = 0; i < ext_count && label_count < (int) ( sizeof ( labels ) / sizeof ( labels[0] ) ); i++ )
        labels[label_count++] = ext[i].name;

    /* nejširší hodnota: odkaz, licence, autor (proporcionálně), verze (mono) */
    float control_px = 0.0f;
    const char *values[4] = { author, copyright, license, repo_url };
    for ( const char *v : values ) {
        const float w = ImGui::CalcTextSize ( v ).x;
        if ( w > control_px ) control_px = w;
    }
    {
        UiMonoFontScope mono;
        for ( int i = 0; i < lib_count; i++ ) {
            const float w = ImGui::CalcTextSize ( libs[i].version ).x;
            if ( w > control_px ) control_px = w;
        }
        for ( int i = 0; i < ext_count; i++ ) {
            const float w = ImGui::CalcTextSize ( ext[i].version ).x;
            if ( w > control_px ) control_px = w;
        }
    }

    char title_buf[64];
    snprintf ( title_buf, sizeof ( title_buf ), "mzdisk %s", MZDISK_VERSION );
    const float body_w = about_body_width ( labels, label_count, control_px, title_buf );

    ui_modal_center_next ( &s_frames );
    mzdisk_dlg_window_class ();
    ImGui::SetNextWindowContentSize ( ImVec2 ( body_w, 0.0f ) );
    /* rozbalené knihovny se při velkém měřítku nevejdou: výška nejvýš 90 % pracovní plochy, dál posuvník */
    ImGui::SetNextWindowSizeConstraints ( ImVec2 ( 0.0f, 0.0f ),
                                          ImVec2 ( FLT_MAX, ImGui::GetMainViewport ()->WorkSize.y * 0.9f ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( UI_WINDOW_PAD ), ui_px ( UI_WINDOW_PAD ) ) );
    bool about_open = true;
    const bool visible = ImGui::BeginPopupModal ( name, &about_open,
                                                  ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings );
    ImGui::PopStyleVar ();
    if ( !about_open ) {
        /* klik na křížek: ImGui popup už zavřel, zbývá zámek kláves jako u Close */
        ui_modal_consume_keys ();
        return;
    }
    if ( !visible ) return;
    ui_layout_push ();

    /* logo aplikace (40 % původní velikosti při měřítku 1,75, tj. ~22,9 % při 1,0) */
    logo_ensure_loaded ();
    if ( g_logo_texture != MZDISK_TEXTURE_INVALID && g_logo_width > 0 && g_logo_height > 0 ) {
        const float logo_h = (float) g_logo_height * ui_scale_get () * ( 0.4f / 1.75f );
        const float logo_w = (float) g_logo_width * ui_scale_get () * ( 0.4f / 1.75f );
        const float avail_w = ImGui::GetContentRegionAvail ().x;
        if ( avail_w > logo_w ) ImGui::SetCursorPosX ( ImGui::GetCursorPosX () + floorf ( ( avail_w - logo_w ) * 0.5f ) );
        mzdisk_texture_image_mipmapped ( g_logo_texture, logo_w, logo_h );
    }

    /* název s verzí: tučné písmo uikit 1,4x (chybí-li soubor, základní písmo) */
    {
        ImFont *head_font = ui_font_bold () ? ui_font_bold () : ui_font_text ();
        ImGui::PushFont ( head_font, ImGui::GetStyle ().FontSizeBase * 1.4f );
        about_centered_text ( title_buf );
        ImGui::PopFont ();
    }
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
    about_centered_text ( _ ( "Sharp MZ disk image manager" ) );
    about_centered_text ( "FSMZ, CP/M, MRS, Quick Disk" );
    ImGui::PopStyleColor ();
    ui_gap ( UI_GROUP_GAP );

    ui_form_set_next_control_need ( control_px );
    if ( ui_form_begin ( "about_form", labels, label_count ) ) {
        ui_form_row ( labels[0] );
        ImGui::TextUnformatted ( author );
        ui_form_row ( labels[1] );
        ImGui::TextUnformatted ( copyright );
        ui_form_row ( labels[2] );
        ImGui::TextUnformatted ( license );
        ui_form_row ( labels[3] );
        if ( ui_link ( repo_url ) ) SDL_OpenURL ( repo_url );
        if ( ImGui::IsItemHovered () ) ui_tooltip_show ( repo_url );

        ui_form_row_wide ();
        if ( ImGui::TreeNodeEx ( _ ( "Library versions" ), ImGuiTreeNodeFlags_NoTreePushOnOpen ) ) {
            for ( int i = 0; i < lib_count; i++ ) {
                ui_form_row ( libs[i].name );
                about_mono_value ( libs[i].version );
            }
        }
        ui_form_row_wide ();
        if ( ImGui::TreeNodeEx ( _ ( "External dependencies" ), ImGuiTreeNodeFlags_NoTreePushOnOpen ) ) {
            for ( int i = 0; i < ext_count; i++ ) {
                ui_form_row ( ext[i].name );
                about_mono_value ( ext[i].version );
            }
        }
        ui_form_end ();
    }

    const char *footer[1] = { _L ( "Close##about" ) };
    ui_dialog_footer_begin ( NULL, footer, 1 );
    bool close = ui_dialog_footer_button ( footer[0], UI_BUTTON_PRIMARY );
    ui_dialog_footer_end ();
    if ( ImGui::IsKeyPressed ( ImGuiKey_Escape, false ) && !ImGui::IsAnyItemActive () ) close = true;

    ui_layout_pop ();
    if ( close ) {
        ImGui::CloseCurrentPopup ();
        ui_modal_consume_keys ();
    }
    ImGui::EndPopup ();
}


/**
 * @brief Modál Keyboard Shortcuts (Help > Keyboard Shortcuts...).
 *
 * Otevírá se z g_show_shortcuts, jen při volném zásobníku modálů
 * (mzdisk_dlg_modal_busy()), stejně jako About. Obsah je tabulka
 * mzdisk_help_key_groups(): každá skupina je oddíl formuláře
 * (ui_form_section()), řádek má klávesu neproporcionálním písmem
 * v levém sloupci a akci vpravo (zalomenou nad SHORTCUTS_ACTION_MAX_W).
 * Klávesy, akce i titulky skupin jsou msgid a překládají se zde při
 * kreslení. Okraj UI_WINDOW_PAD, výška nejvýš 90 % pracovní plochy
 * hlavního viewportu, dál posuvník. Zavírá tlačítko
 * `_L("Close##shortcuts")` PRIMARY (Enter), Esc mimo aktivní prvek
 * a křížek v titulku (BeginPopupModal s p_open).
 *
 * @pre Uvnitř ##MainWindow, UI vlákno.
 * @post Po otevření je g_show_shortcuts false; modál zavřený tlačítkem,
 *       Esc nebo křížkem zamkne Enter a Esc do konce snímku
 *       (ui_modal_consume_keys()).
 */
static void render_shortcuts_modal ( void )
{
    static int s_frames = 0;
    char name[128];
    snprintf ( name, sizeof ( name ), "%s###shortcuts", _ ( "Keyboard Shortcuts" ) );
    const ImGuiID pid = ImGui::GetCurrentWindow ()->GetID ( name );

    if ( g_show_shortcuts ) {
        if ( ImGui::IsPopupOpen ( pid, ImGuiPopupFlags_None ) ) {
            g_show_shortcuts = false;
        } else if ( !mzdisk_dlg_modal_busy () ) {
            mzdisk_dlg_focus_host ();
            ImGui::OpenPopupEx ( pid );
            s_frames = UI_MODAL_RECENTER_FRAMES;
            g_show_shortcuts = false;
        }
    }
    if ( !ImGui::IsPopupOpen ( pid, ImGuiPopupFlags_None ) ) return;

    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n_groups = mzdisk_help_key_groups ( &groups );

    /* sloupec kláves: nejširší přeložená klávesa (mono); sloupec akcí: nejširší akce, nejvýš SHORTCUTS_ACTION_MAX_W */
    float keys_w = 0.0f;
    float action_w = 0.0f;
    {
        UiMonoFontScope mono;
        for ( int g = 0; g < n_groups; g++ ) {
            for ( int i = 0; i < groups[g].count; i++ ) {
                const float w = ImGui::CalcTextSize ( mzdisk_keys_text ( _ ( groups[g].items[i].keys ) ) ).x;
                if ( w > keys_w ) keys_w = w;
            }
        }
    }
    for ( int g = 0; g < n_groups; g++ ) {
        for ( int i = 0; i < groups[g].count; i++ ) {
            const float w = ImGui::CalcTextSize ( mzdisk_keys_text ( _ ( groups[g].items[i].action ) ) ).x;
            if ( w > action_w ) action_w = w;
        }
    }
    if ( action_w > ui_px ( SHORTCUTS_ACTION_MAX_W ) ) action_w = ui_px ( SHORTCUTS_ACTION_MAX_W );
    const float col_gap = ui_px ( UI_GROUP_GAP );
    const float body_w = ceilf ( keys_w + col_gap + action_w );

    ui_modal_center_next ( &s_frames );
    mzdisk_dlg_window_class ();
    ImGui::SetNextWindowContentSize ( ImVec2 ( body_w, 0.0f ) );
    /* všechny skupiny se při velkém měřítku nevejdou: výška nejvýš 90 % pracovní plochy, dál posuvník */
    ImGui::SetNextWindowSizeConstraints ( ImVec2 ( 0.0f, 0.0f ),
                                          ImVec2 ( FLT_MAX, ImGui::GetMainViewport ()->WorkSize.y * 0.9f ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( UI_WINDOW_PAD ), ui_px ( UI_WINDOW_PAD ) ) );
    bool shortcuts_open = true;
    const bool visible = ImGui::BeginPopupModal ( name, &shortcuts_open,
                                                  ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings );
    ImGui::PopStyleVar ();
    if ( !shortcuts_open ) {
        /* klik na křížek: ImGui popup už zavřel, zbývá zámek kláves jako u Close */
        ui_modal_consume_keys ();
        return;
    }
    if ( !visible ) return;
    ui_layout_push ();

    if ( ui_form_begin ( "shortcuts_form", NULL, 0 ) ) {
        for ( int g = 0; g < n_groups; g++ ) {
            ui_form_section ( _ ( groups[g].title ) );
            for ( int i = 0; i < groups[g].count; i++ ) {
                ui_form_row_wide ();
                const ImVec2 row = ImGui::GetCursorScreenPos ();
                {
                    UiMonoFontScope mono;
                    ImGui::TextUnformatted ( mzdisk_keys_text ( _ ( groups[g].items[i].keys ) ) );
                }
                ImGui::SameLine ();
                ImGui::SetCursorScreenPos ( ImVec2 ( row.x + keys_w + col_gap, row.y ) );
                ImGui::PushTextWrapPos ( 0.0f );
                ImGui::TextUnformatted ( mzdisk_keys_text ( _ ( groups[g].items[i].action ) ) );
                ImGui::PopTextWrapPos ();
            }
        }
        ui_form_end ();
    }

    const char *footer[1] = { _L ( "Close##shortcuts" ) };
    ui_dialog_footer_begin ( NULL, footer, 1 );
    bool close = ui_dialog_footer_button ( footer[0], UI_BUTTON_PRIMARY );
    ui_dialog_footer_end ();
    if ( ImGui::IsKeyPressed ( ImGuiKey_Escape, false ) && !ImGui::IsAnyItemActive () ) close = true;

    ui_layout_pop ();
    if ( close ) {
        ImGui::CloseCurrentPopup ();
        ui_modal_consume_keys ();
    }
    ImGui::EndPopup ();
}


/* ==========================================================================
 *  File dialog
 * ========================================================================== */

/**
 * @brief Jméno okna ImGui session: hlavní okno, nebo odpojené okno s ID podle id session.
 * @param s    Session; NULL = hlavní okno.
 * @param buf  Výstup.
 * @param size Velikost bufferu.
 */
static void session_window_name ( st_MZDISK_SESSION *s, char *buf, size_t size )
{
    if ( !s || s->is_primary ) {
        snprintf ( buf, size, "##MainWindow" );
        return;
    }
    /* viditelná část titulku ("mzdisk #NN [- name.dsk]") + "###" + stálý klíč pro stav ImGui */
    char title_visible[280];
    mzdisk_session_format_window_title ( s, title_visible, sizeof ( title_visible ) );
    snprintf ( buf, size, "%s###mzdisk-session-%llu", title_visible, (unsigned long long) s->id );
}


/**
 * @brief Vykreslí souborový dialog rámu (Open, Save As, Save Copy As) nad oknem session, pro kterou je otevřený.
 * @param key       Klíč dialogu.
 * @param target_id Id cílové session; session, která už není, nahradí hlavní okno.
 * @return Viz mzdisk_file_dialog_display().
 */
static bool session_file_dialog_display ( const char *key, uint64_t target_id )
{
    char name[320];
    session_window_name ( mzdisk_session_get_by_id ( &g_session_mgr, target_id ), name, sizeof ( name ) );
    return mzdisk_file_dialog_display ( key, name );
}


/**
 * @brief Vykreslí souborové dialogy rámu a provede potvrzenou akci (Open, Save As, Save Copy As).
 * @pre UI vlákno, mimo okna, po vykreslení všech oken session.
 */
static void process_file_dialog ( void )
{
    /* výrazný rámeček a titulek pro file dialog */
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowBorderSize, ui_px ( 1 ) );
    ImGui::PushStyleColor ( ImGuiCol_TitleBg, ImVec4 ( 0.10f, 0.14f, 0.30f, 1.0f ) );
    ImGui::PushStyleColor ( ImGuiCol_TitleBgActive, ImVec4 ( 0.14f, 0.20f, 0.42f, 1.0f ) );

    if ( session_file_dialog_display ( OPEN_DIALOG_KEY, g_open_dialog_target_id ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            std::string filepath = ImGuiFileDialog::Instance ()->GetFilePathName ();
            std::string dirpath = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            /* Cíl dialogu byl zaznamenán při open_file_dialog(owner). */
            st_MZDISK_SESSION *target = mzdisk_session_get_by_id ( &g_session_mgr,
                                                                   g_open_dialog_target_id );
            if ( target ) {
                /* Settings: pokud je open_in_new_window zapnuto, otevřeme
                 * disk do nové detached session místo nahrazení v current.
                 * Výjimka: cílová session ještě nemá médium (EMPTY) - pak
                 * otevřeme rovnou do ní, aby uživatel nedostal druhé okno
                 * tam, kde první ještě nic nedělá. */
                if ( g_config.open_in_new_window && mzdisk_session_has_media ( target ) ) {
                    st_MZDISK_SESSION *new_s =
                        mzdisk_session_create_empty ( &g_session_mgr, false );
                    if ( new_s ) {
                        open_disk_in_session ( new_s, filepath.c_str () );
                    } else {
                        report_window_limit ( target );
                    }
                } else {
                    open_disk_in_session ( target, filepath.c_str () );
                }
            }
            g_open_dialog_target_id = 0;
            /* zapamatovat poslední adresář a uložit config */
            strncpy ( g_config.last_open_dir, dirpath.c_str (), sizeof ( g_config.last_open_dir ) - 1 );
            g_config.last_open_dir[sizeof ( g_config.last_open_dir ) - 1] = '\0';
            save_and_mark ();
        } else {
            g_open_dialog_target_id = 0;
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Save As dialog */
    if ( session_file_dialog_display ( SAVEAS_DIALOG_KEY, g_saveas_dialog_target_id ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            std::string filepath = ImGuiFileDialog::Instance ()->GetFilePathName ();
            std::string dirpath = ImGuiFileDialog::Instance ()->GetCurrentPath ();

            st_MZDISK_SESSION *target = mzdisk_session_get_by_id ( &g_session_mgr,
                                                                   g_saveas_dialog_target_id );
            if ( target && mzdisk_session_has_media ( target ) ) {
                /* cestu session, display_name a Recent přepsat až po úspěšném
                   uložení (mzdisk_session_save_as); při chybě disk dál patří
                   původnímu souboru */
                en_MZDSK_RES res = mzdisk_session_save_as ( &g_session_mgr, target, filepath.c_str () );
                if ( res != MZDSK_RES_OK ) {
                    /* odmítnutý cíl (soubor jiného okna, jiný formát) nic neříká o neuložených změnách */
                    mzdisk_save_flow_report_error ( target, res, N_ ( "Save As" ), filepath.c_str (),
                                        mzdisk_session_media_error ( target ) ? N_ ( "The window keeps the original file." )
                                                                              : NULL );
                } else {
                    mzdisk_session_set_last_op ( target, LAST_OP_OK, N_ ( "Save As" ) );
                    mzdisk_config_add_recent ( &g_config, target->filepath );
                }
            }
            g_saveas_dialog_target_id = 0;

            strncpy ( g_config.last_open_dir, dirpath.c_str (), sizeof ( g_config.last_open_dir ) - 1 );
            g_config.last_open_dir[sizeof ( g_config.last_open_dir ) - 1] = '\0';
            save_and_mark ();
        } else {
            g_saveas_dialog_target_id = 0;
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Save Copy As dialog: kopie média, okno zůstává u původního souboru (Recent beze změny) */
    if ( session_file_dialog_display ( SAVECOPY_DIALOG_KEY, g_savecopy_dialog_target_id ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            std::string filepath = ImGuiFileDialog::Instance ()->GetFilePathName ();
            std::string dirpath = ImGuiFileDialog::Instance ()->GetCurrentPath ();

            st_MZDISK_SESSION *target = mzdisk_session_get_by_id ( &g_session_mgr,
                                                                   g_savecopy_dialog_target_id );
            if ( target && mzdisk_session_has_media ( target ) ) {
                en_MZDSK_RES res = mzdisk_session_save_copy_as ( &g_session_mgr, target, filepath.c_str () );
                if ( res != MZDSK_RES_OK ) {
                    mzdisk_save_flow_report_error ( target, res, N_ ( "Save Copy As" ), filepath.c_str (),
                                        N_ ( "The window keeps the original file." ) );
                } else {
                    mzdisk_session_set_last_op ( target, LAST_OP_OK, N_ ( "Save Copy As" ) );
                }
            }
            g_savecopy_dialog_target_id = 0;

            strncpy ( g_config.last_open_dir, dirpath.c_str (), sizeof ( g_config.last_open_dir ) - 1 );
            g_config.last_open_dir[sizeof ( g_config.last_open_dir ) - 1] = '\0';
            save_and_mark ();
        } else {
            g_savecopy_dialog_target_id = 0;
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    ImGui::PopStyleColor ( 2 );
    ImGui::PopStyleVar ();
}


/* ==========================================================================
 *  Rám okna: lišta a stavový řádek
 * ========================================================================== */

/**
 * @brief Svislý vnitřní okraj pásu lišty nad a pod tlačítky v logických px.
 *
 * Pás lišty je vysoký ui_px ( UI_CONTROL_H + 2 x FRAME_TOOLBAR_PAD_Y ),
 * tj. 40 logických px jako v konceptu d1-nav-b-v2.
 */
#define FRAME_TOOLBAR_PAD_Y 6.0f

/* výšku pásu lišty zná i okno Create New Disk (MZDISK_FRAME_TOOLBAR_H v app_frame.h) */
static_assert ( UI_CONTROL_H + 2.0f * FRAME_TOOLBAR_PAD_Y == MZDISK_FRAME_TOOLBAR_H,
                "MZDISK_FRAME_TOOLBAR_H does not match the toolbar band" );

/** @brief Vodorovný vnitřní okraj pásu lišty v logických px (přičítá se k WindowPadding.x okna). */
#define FRAME_TOOLBAR_PAD_X 5.0f

/**
 * @brief Svislý vnitřní okraj rozbalených nabídek menubaru v logických px.
 *
 * Okno rámu (##MainWindow i odpojená okna) se otevírá s WindowPadding.y = 0
 * a rozbalené nabídky by tuto hodnotu zdědily (poslední položka na spodním
 * rámečku, oříznuté dotahy písmen). Hodnota odpovídá výchozímu okraji tématu
 * (UI_THEME_WINDOW_PAD).
 */
#define MENU_POPUP_PAD_Y 8.0f


/**
 * @brief Vykreslí nástrojovou lištu rámu okna (uikit ui_toolbar_*).
 *
 * Zleva: Open, Save, Reload (jen ikona), oddělovač, New Disk, New Window
 * (jen ikona). Lišta nemá vyplněné (hlavní) tlačítko. Akce cílí na session
 * @p owner, tedy na okno, ve kterém lišta je:
 *   - Open otevře souborový dialog pro @p owner (zakázané bez session),
 *   - Save uloží disk (povolené jen s médiem, DSK nebo Quick Disk, a neuloženými změnami),
 *   - Reload načte médium znovu (request_reload(), tooltip "Reload DSK image"
 *     nebo "Reload Quick Disk image"); s neuloženými změnami jen
 *     nastaví pending_reload a active_id a dotaz položí modál Reload
 *     v render_session_modals(); s neuloženou editací Hexdumpu nejdřív
 *     přepne na Hexdump a nechá rozhodnout #41 (M4 D6, jen Cancel
 *     a Discard), po Discard pokračuje rám přes request_reload(),
 *   - New Disk otevře okno Create New Disk s cílem g_create_target_id,
 *   - Open, Save a Reload jsou nad zaneprázdněnou session (běží
 *     defragmentace) zakázané s tooltipem BUSY_ACTION_TIP,
 *   - New Window vytvoří prázdné detached okno (create_new_window()),
 *     povolené jen pod limitem MZDISK_MAX_SESSIONS.
 *
 * @param owner Session okna; NULL = Open zakázaný a ostatní akce jako bez disku.
 * @pre Uvnitř okna (zde vnořené okno ##Toolbar z render_session_frame()),
 *      mimo jinou nástrojovou lištu.
 * @post Kurzor okna je pod lištou.
 * @note Vedlejší efekty stisků: viz výčet akcí (otevření dialogu, uložení
 *       nebo nové načtení disku, nové okno, změna g_create_data a
 *       g_session_mgr.active_id).
 */
static void render_toolbar ( st_MZDISK_SESSION *owner )
{
    const bool has_media = mzdisk_session_has_media ( owner );
    const bool is_qd = has_media && owner->media == MZDISK_MEDIA_QD;
    /* běží defragmentace: Open, Save a Reload zakázané, tooltip vysvětlí proč */
    const bool busy = mzdisk_session_is_busy ( owner );
    const char *busy_tip = _ ( BUSY_ACTION_TIP );

    ui_toolbar_begin ( "##frame_toolbar" );

    if ( ui_toolbar_button ( _ ( "Open" ), ICON_LC_FOLDER_OPEN, owner != NULL && !busy,
                             busy ? busy_tip : mzdisk_keys_text ( _ ( "Open Disk... (Ctrl+O)" ) ) ) ) {
        open_file_dialog ( owner );
    }

    if ( ui_toolbar_button ( _ ( "Save" ), ICON_LC_SAVE, has_media && owner->is_dirty && !busy,
                             busy ? busy_tip : mzdisk_keys_text ( _ ( "Save (Ctrl+S)" ) ) ) ) {
        save_session_disk ( owner );
    }

    if ( ui_toolbar_icon_button ( "##reload", ICON_LC_ROTATE_CCW, "R", has_media && !busy,
                                  busy ? busy_tip
                                       : ( is_qd ? _ ( "Reload Quick Disk image" ) : _ ( "Reload DSK image" ) ) ) ) {
        /* neuložená editace Hexdumpu: přepnout na Hexdump a nechat rozhodnout #41 (M4 D6) */
        if ( mzdisk_session_hex_request ( owner, HEXDUMP_PENDING_RELOAD ) ) {
            g_session_mgr.active_id = owner->id;
        } else {
            request_reload ( owner );
        }
    }

    ui_toolbar_separator ();

    if ( ui_toolbar_button ( _ ( "New Disk" ), ICON_LC_FILE_PLUS, true, _ ( "New Disk..." ) ) ) {
        open_create_dialog ( owner );
    }

    if ( ui_toolbar_icon_button ( "##newwin", ICON_LC_APP_WINDOW, "W",
                                  g_session_mgr.count < MZDISK_MAX_SESSIONS,
                                  mzdisk_keys_text ( _ ( "New Window (Ctrl+N)" ) ) ) ) {
        create_new_window ( owner );
    }

    ui_toolbar_end ();
}


/**
 * @brief Vykreslí stavový řádek rámu okna (ui_statusline_tone()).
 *
 * Obsah levé části určuje mzdisk_frame_status_kind():
 * - bez disku: "No disk loaded" vedlejší barvou, kromě selhané operace
 *   (LAST_OP_FAILED, např. neúspěšné otevření z RECENT nebo File > Open),
 *   která se ukáže stejně jako s diskem;
 * - s diskem: výsledek poslední operace z mzdisk_session_last_op_text()
 *   ("<op> - OK" zeleně, "<op> - N files with errors" jantarově
 *   UI_STATUS_WARN, "<op> - FAILED" červeně; při LAST_OP_NONE prázdný text,
 *   tón UI_STATUS_IDLE).
 * Vpravo jen s diskem počet stop z disc.tracks_rules->total_tracks
 * ("%d track"/"%d tracks" přes ngettext), bez pravidel stop nic; s Quick
 * Diskem formát a délka souboru ("QDF, 81936 B"); bez média vpravo nic.
 * Levá část se s Quick Diskem chová jako s diskem (mzdisk_session_has_media()).
 * Během úlohy session (defragmentace) je vlevo místo výsledku operace
 * "Defragmenting N / M" (průběh ze zpráv úlohy, mzdisk_bg_job_progress()), jinak
 * "Defragmenting...", tónem UI_STATUS_WARN.
 *
 * @param owner Session okna; NULL = jako bez disku.
 * @pre Uvnitř okna, kurzor nad spodním okrajem obsahu okna; nad řádkem
 *      zbývá výška ui_statusline_height() (řádek se kreslí ke spodnímu okraji).
 */
static void render_statusline ( st_MZDISK_SESSION *owner )
{
    const bool has_disk = ( owner && owner->has_disk );
    const int kind = mzdisk_frame_status_kind ( mzdisk_session_has_media ( owner ),
                                                owner ? (int) owner->last_op_status
                                                                 : (int) LAST_OP_NONE );
    if ( kind == MZDISK_FRAME_STATUS_NO_DISK ) {
        ui_statusline_tone ( _ ( "No disk loaded" ), UI_STATUS_IDLE, NULL );
        return;
    }

    char left[192] = "";
    en_UI_STATUS tone = UI_STATUS_IDLE;
    if ( mzdisk_session_is_busy ( owner ) ) {
        /* běžící defragmentace má přednost před výsledkem poslední operace */
        int done = 0, total = 0;
        if ( mzdisk_bg_job_progress ( &owner->job, &done, &total ) ) {
            snprintf ( left, sizeof ( left ), _ ( "Defragmenting %d / %d" ), done, total );
        } else {
            snprintf ( left, sizeof ( left ), "%s", _ ( "Defragmenting..." ) );
        }
        tone = UI_STATUS_WARN;
    } else if ( kind == MZDISK_FRAME_STATUS_OP_OK || kind == MZDISK_FRAME_STATUS_OP_FAILED
                || kind == MZDISK_FRAME_STATUS_OP_WARN ) {
        /* text (přeložený název, počet nálezů, done/total) skládá logika session */
        mzdisk_session_last_op_text ( owner, left, sizeof ( left ) );
        if ( kind == MZDISK_FRAME_STATUS_OP_OK ) {
            tone = UI_STATUS_OK;
        } else if ( kind == MZDISK_FRAME_STATUS_OP_WARN ) {
            tone = UI_STATUS_WARN;
        } else {
            tone = UI_STATUS_ERROR;
        }
    }

    char right[64] = "";
    if ( has_disk && owner->disc.tracks_rules ) {
        int n = (int) owner->disc.tracks_rules->total_tracks;
        snprintf ( right, sizeof ( right ),
                   ngettext ( "%d track", "%d tracks", (unsigned long) n ), n );
    } else if ( owner && owner->media == MZDISK_MEDIA_QD ) {
        char size[32];
        snprintf ( size, sizeof ( size ), _ ( "%u B" ), (unsigned) owner->qd_info.file_size );
        snprintf ( right, sizeof ( right ), "%s, %s", mzdisk_session_qd_format_str ( owner ), size );
    }

    ui_statusline_tone ( left, tone, right );
}



/* ==========================================================================
 *  Content area - panely pro aktivní disk
 * ========================================================================== */


/**
 * @brief Zkontroluje, zda panel právě změnil dirty/error stav, a aktualizuje last_op.
 *
 * Volá se po render funkci panelu. Porovná aktuální dirty/error stav s hodnotami
 * před voláním panelu a pokud došlo ke změně, nastaví last_op_status. Nová chyba
 * panelu se zapíše vždy (CP/M hromadný Put s neplatnými jmény hlásí "CP/M - FAILED"
 * i po importu platných); změnu dirty už nepřepisuje výsledek, který během renderu
 * nastavil panel sám (Put přes dnd_import_files() hlásí "Put"), pozná se podle
 * změny session->last_op_seq.
 *
 * @param s Session.
 * @param seq_before Hodnota s->last_op_seq před voláním panelu.
 * @param was_dirty Hodnota is_dirty před voláním panelu.
 * @param had_error Hodnota has_error panelu před voláním (nebo false pokud panel nemá has_error).
 * @param now_has_error Aktuální has_error panelu (nebo false).
 * @param panel_name Krátký název panelu pro last_op_msg: vlastní jméno bez značky
 *                   ("FSMZ", "CP/M", "MRS", "Raw I/O"); ukládá se nepřeložené
 *                   a gettextem při kreslení stavového řádku projde beze změny.
 */
static void check_panel_last_op ( st_MZDISK_SESSION *s, uint32_t seq_before, bool was_dirty,
                                   bool had_error, bool now_has_error,
                                   const char *panel_name )
{
    if ( now_has_error && !had_error ) {
        mzdisk_session_set_last_op ( s, LAST_OP_FAILED, panel_name );
    } else if ( s->is_dirty && !was_dirty && s->last_op_seq == seq_before ) {
        mzdisk_session_set_last_op ( s, LAST_OP_OK, panel_name );
    }
}


/**
 * @brief Pruh upozornění "běží defragmentace" místo panelu, který čte disk, v zaneprázdněné session.
 *
 * Kreslí ho jen render_active_panel() pro záložky s mzdisk_frame_tab_reads_disk();
 * ostatní záložky se kreslí dál; panel adresáře (všechny FS) si pruh kreslí
 * sám (panel_dir_imgui_busy_notice() se stejným msgid).
 */
static void busy_notice_bar ( void )
{
    (void) ui_notice_bar ( "busy_notice",
                           _ ( "Defragmentation in progress. The disk cannot be read or changed until it finishes." ),
                           NULL, NULL );
}


/**
 * @brief Vykreslí adresář FS session (FSMZ, CP/M nebo MRS) a vyhodnotí výsledek jeho operace.
 *
 * @param s                Session s načteným diskem.
 * @param owner_session_id Id session pro drag&drop a klíče souborových dialogů (0 = DnD zdroj i cíl vypnuté).
 * @param busy             true = session je zaneprázdněná; panel adresáře (sdílený vzor D3) pak
 *                         ukáže pruh pod lištou, zakáže akce, detail a drag&drop.
 */
static void render_fs_dir ( st_MZDISK_SESSION *s, uint64_t owner_session_id, bool busy )
{
    if ( s->detect_result.type == MZDSK_FS_FSMZ && s->fsmz_data.is_loaded ) {
        const uint32_t seq = s->last_op_seq;
        bool wd = s->is_dirty;
        bool we = s->fsmz_data.has_error;
        panel_fsmz_render ( &s->fsmz_data, &s->disc, &s->is_dirty, &g_config, owner_session_id, busy, panel_check_target );
        check_panel_last_op ( s, seq, wd, we, s->fsmz_data.has_error, "FSMZ" );
    } else if ( s->detect_result.type == MZDSK_FS_CPM && s->cpm_data.is_loaded ) {
        const uint32_t seq = s->last_op_seq;
        bool wd = s->is_dirty;
        bool we = s->cpm_data.has_error;
        panel_cpm_render ( &s->cpm_data, &s->disc, &s->is_dirty, &g_config, owner_session_id, busy, panel_check_target );
        check_panel_last_op ( s, seq, wd, we, s->cpm_data.has_error, "CP/M" );
    } else if ( s->detect_result.type == MZDSK_FS_MRS && s->mrs_data.is_loaded ) {
        const uint32_t seq = s->last_op_seq;
        bool wd = s->is_dirty;
        bool we = s->mrs_data.has_error;
        panel_mrs_render ( &s->mrs_data, &s->detect_result.mrs_config,
                          &s->detect_result, &s->is_dirty, &g_config, owner_session_id, busy, panel_check_target );
        check_panel_last_op ( s, seq, wd, we, s->mrs_data.has_error, "MRS" );
    }
}


/**
 * @brief Vykreslí panel session podle záložky a vyhodnotí výsledek jeho operace.
 *
 * Volá render funkci panelu, po ní check_panel_last_op() (u panelů, které
 * mění disk). Geometry (sloučené s Geometry Edit, D4) hlásí dokončenou operaci
 * sám přes geom_edit_data.last_op (stavový řádek "Change Track - OK" i na
 * disku, který už dirty byl) a při požadavku na nové načtení se volá
 * mzdisk_session_reload_panels(). FS_DIR a FS_MAINT vybírají panel podle
 * detect_result.type (FSMZ, CP/M, MRS); bez načtených dat FS se nevykreslí nic.
 * Boot Sector a Hexdump po zápisu panely znovu nenačítají: dostanou lokální
 * příznak zápisu a při jeho nastavení se volá mzdisk_session_note_write()
 * (dirty a zahození výsledku Check CP/M, K16); stejně to dělá rám okna pro
 * Raw I/O. Boot Sector vrací st_PANEL_BOOT_FRAME: zápis (wrote) a výsledek
 * každé operace (op_done, ok) pro stavový řádek "Boot"; chyby operací jdou
 * do chybového modálu session (s->error_dialog). Hexdump vrací
 * st_PANEL_HEXDUMP_FRAME: wrote i u Write, který selhal až po prvním
 * zapsaném sektoru (final I1 D5), write_failed pro stavový řádek "Hexdump".
 *
 * Během úlohy session (mzdisk_session_is_busy(), defragmentace):
 * - panely, které čtou disk (mzdisk_frame_tab_reads_disk()), se nevykreslí;
 *   místo nich je jen pruh upozornění,
 * - adresář FSMZ, CP/M i MRS (sdílený vzor D3) dostane `busy`: pruh
 *   upozornění pod lištou, akce a detail zakázané, filtr (a User, Encoding)
 *   a výběr fungují, DnD zdroj i cíl vypnuté; tažený soubor nad adresářem
 *   ukáže tooltip BUSY_ACTION_TIP,
 * - Maintenance dostane `busy` (tlačítka zakázaná, průběh a log úlohy),
 * - Geometry dostane `busy`: tabulka stop zůstává (data z načtení), Append
 *   a Shrink jsou zakázané a sloupec úprav nahradí pruh upozornění,
 * - Info dostane `busy`: kreslí data z načtení s pruhem upozornění nad
 *   souhrnem, "Show in Boot Sector" je zakázané s bublinou důvodu.
 * Akci Info PANEL_INFO_ACTION_SHOW_BOOT vyřídí rám přepnutím session na
 * Boot Sector (s->active_tab, stejně jako Ctrl+3).
 * Akci Block Map PANEL_MAP_ACTION_SHOW_IN_DIR vyřídí mzdisk_session_show_in_dir()
 * (výběr souboru v adresáři, přepnutí na Directory, bez nového načtení).
 * Potvrzení defragmentace na kartě Maintenance spustí
 * mzdisk_session_start_defrag(); výsledek defragmentace i synchronních
 * Repair a Format (zapsaný mzdisk_bg_job_set_result()) ohlásí do stavového
 * řádku mzdisk_session_poll_job() (proto u Maintenance chybí
 * check_panel_last_op()). Výsledek Check Extents (CP/M) převezme rám přes
 * panel_cpm_check_take_report() hned po kartě a zapíše ho do stavového
 * řádku jménem PANEL_CPM_CHECK_OP_NAME (jednou na kontrolu): bez nálezů
 * LAST_OP_OK, s nálezy LAST_OP_WARN s počtem souborů s chybou.
 *
 * @param s   Session s načteným diskem.
 * @param tab Záložka (en_MZDISK_TAB) - už rozlišená přes mzdisk_frame_resolve_tab().
 * @pre s != NULL, s->has_disk == true; uvnitř okna plochy panelu.
 * @note Vedlejší efekty: ty z render funkce panelu (změna disku, is_dirty),
 *       last_op_status/last_op_msg session, případné nové načtení panelů,
 *       start úlohy session.
 */
static void render_active_panel ( st_MZDISK_SESSION *s, int tab )
{
    const bool busy = mzdisk_session_is_busy ( s );
    if ( busy && mzdisk_frame_tab_reads_disk ( tab ) ) {
        busy_notice_bar ();
        return;
    }

    switch ( tab ) {
        case MZDISK_TAB_INFO:
            /* "Show in Boot Sector" přepne session na Boot Sector stejně jako Ctrl+3 */
            if ( panel_info_render ( &s->info_data, &g_config, busy ) == PANEL_INFO_ACTION_SHOW_BOOT ) {
                s->active_tab = MZDISK_TAB_BOOT_SECTOR;
            }
            break;

        case MZDISK_TAB_GEOMETRY: {
            bool needs_reload = false;
            s->geom_edit_data.last_op = NULL;
            panel_geometry_render ( &s->geometry_data, &s->geom_edit_data, &s->disc, busy,
                                    &s->is_dirty, &needs_reload );
            /* výsledek operace do stavového řádku, i když disk už dirty byl; last_op je msgid
               (N_()), session ho ukládá nepřeložený a překládá ho stavový řádek (D6) */
            if ( s->geom_edit_data.last_op ) {
                mzdisk_session_set_last_op ( s, s->geom_edit_data.is_error ? LAST_OP_FAILED : LAST_OP_OK,
                                             s->geom_edit_data.last_op );
                s->geom_edit_data.last_op = NULL;
            }
            if ( needs_reload ) {
                mzdisk_session_reload_panels ( s );
            }
            break;
        }

        case MZDISK_TAB_BOOT_SECTOR: {
            const st_PANEL_BOOT_FRAME bf = panel_boot_render ( &s->boot_data, &s->disc, &s->detect_result,
                                                               &g_config, s->id, busy, &s->error_dialog, panel_check_target );
            /* zápis: dirty a zahození výsledku Check (K16); model Boot si panel_boot_run() přenačetl sám */
            if ( bf.wrote ) mzdisk_session_note_write ( s );
            /* každá operace (i Get a i neúspěšná) do stavového řádku; chybu ukáže chybový modál session */
            if ( bf.op_done ) {
                mzdisk_session_set_last_op ( s, bf.ok ? LAST_OP_OK : LAST_OP_FAILED, N_ ( "Boot Sector" ) );
            }
            break;
        }

        case MZDISK_TAB_BLOCK_MAP:
            if ( panel_map_render ( &s->map_data, &s->disc, g_config.fsmz_name_charset )
                 == PANEL_MAP_ACTION_SHOW_IN_DIR ) {
                (void) mzdisk_session_show_in_dir ( s );
            }
            break;

        case MZDISK_TAB_HEXDUMP: {
            const st_PANEL_HEXDUMP_FRAME hf = panel_hexdump_render ( &s->hexdump_data, &s->disc, &s->detect_result,
                                                                     &s->raw_io_data, busy, &s->error_dialog );
            /* zápis (i částečný po chybě uprostřed bloku, final I1 D5): dirty, zahození výsledku
               Check (K16) a přepočet pohledů */
            if ( hf.wrote ) mzdisk_session_note_write ( s );
            if ( hf.wants_text_input ) g_text_input_wanted = true;
            /* stavový řádek "Hexdump - OK" i při dalším zápisu (výhrada R6 z D4) */
            if ( hf.write_failed ) {
                mzdisk_session_set_last_op ( s, LAST_OP_FAILED, N_ ( "Hexdump" ) );
            } else if ( hf.wrote ) {
                mzdisk_session_set_last_op ( s, LAST_OP_OK, N_ ( "Hexdump" ) );
            }
            /* Discard v #41 u čekajícího uložení: uložení proběhne teď */
            if ( hf.save_request == 1 ) save_session_disk ( s );
            else if ( hf.save_request == 2 ) save_as_dialog ( s );
            else if ( hf.save_request == 3 ) save_as_dialog ( s, true );
            /* Write (ne u Reload) nebo Discard v #41 u čekajícího Open, Reload (M4 D6), zavření nebo
               ukončení (bug 2026-12-13-002); zápis výše už disk označil dirty, takže akce se pak
               zeptá na uložení disku (#2, u ukončení #3) */
            if ( hf.replace_request == 1 ) {
                char path[MZDISK_MAX_PATH];
                snprintf ( path, sizeof ( path ), "%s", s->pending_hex_open_path );
                s->pending_hex_open_path[0] = '\0';
                open_disk_in_session ( s, path );
            } else if ( hf.replace_request == 2 ) {
                request_reload ( s );
            } else if ( hf.replace_request == 3 ) {
                /* zavření až na konci snímku session (render_session_frame()), ne uprostřed kreslení panelu */
                s->pending_hex_close = true;
            } else if ( hf.replace_request == 4 ) {
                g_exit_retry = true;
            }
            break;
        }

        case MZDISK_TAB_FS_DIR:
            if ( !busy ) {
                render_fs_dir ( s, s->id, false );
                break;
            }
            {
                /* sdílený vzor adresáře (D3, všechny FS): pruh, zakázané akce a vypnutý DnD řeší panel sám */
                render_fs_dir ( s, s->id, true );
                const ImGuiPayload *payload = ImGui::GetDragDropPayload ();
                if ( payload && payload->IsDataType ( DND_PAYLOAD_FILE )
                     && ImGui::IsWindowHovered ( ImGuiHoveredFlags_ChildWindows
                                                 | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem ) ) {
                    ImGui::SetTooltip ( "%s", _ ( BUSY_ACTION_TIP ) );
                }
            }
            break;

        case MZDISK_TAB_FS_MAINT: {
            bool start = false;
            if ( s->detect_result.type == MZDSK_FS_FSMZ && s->fsmz_data.is_loaded ) {
                start = panel_fsmz_maintenance_render ( &s->fsmz_data, &s->disc, &s->is_dirty,
                                                        &s->job, busy );
            } else if ( s->detect_result.type == MZDSK_FS_CPM && s->cpm_data.is_loaded ) {
                start = panel_cpm_maintenance_render ( &s->cpm_data, &s->disc,
                                                       &s->detect_result, &s->is_dirty,
                                                       &s->job, busy );
                /* Check do stavového řádku jako ostatní operace údržby (posudek N4 D3);
                   nálezy jsou WARN s počtem souborů, FAILED jen pro nedoběhlou kontrolu (D6) */
                int check_errors = 0;
                if ( panel_cpm_check_take_report ( &s->cpm_data, &check_errors ) ) {
                    mzdisk_session_set_last_op_count ( s, check_errors ? LAST_OP_WARN : LAST_OP_OK,
                                                       PANEL_CPM_CHECK_OP_NAME, check_errors, -1, -1 );
                }
            } else if ( s->detect_result.type == MZDSK_FS_MRS && s->mrs_data.is_loaded ) {
                start = panel_mrs_maintenance_render ( &s->mrs_data, &s->detect_result.mrs_config,
                                                       &s->detect_result, &s->is_dirty,
                                                       &s->job, busy );
            }
            if ( start ) (void) mzdisk_session_start_defrag ( s );
            break;
        }

        default:
            break;
    }
}


/* ==========================================================================
 *  Prázdný stav okna (okno bez disku)
 *
 *  Podle konceptu devdocs/mzdisk/10-redesign/concepts/d1-empty-v2.png
 *  a zadání d1-empty.spec.md. Rozměry jsou v logických px (ui_px()).
 * ========================================================================== */

/** @brief Šířka sloupce prázdného stavu (zúží se, když se nevejde do okna). */
#define EMPTY_COL_W 480.0f

/** @brief Svislý začátek sloupce jako podíl výšky plochy obsahu okna. */
#define EMPTY_TOP_FRAC 0.18f

/** @brief Strana čtverce, do kterého se vepíše logo. */
#define EMPTY_LOGO_SIZE 48.0f

/** @brief Vodorovná mezera mezi logem a textem záhlaví. */
#define EMPTY_LOGO_GAP UI_GROUP_GAP

/** @brief Velikost písma názvu "mzdisk". */
#define EMPTY_TITLE_FONT 24.0f

/** @brief Vodorovná mezera mezi názvem a verzí. */
#define EMPTY_VERSION_GAP UI_ROW_GAP

/** @brief Svislá mezera mezi názvem a podtitulkem. */
#define EMPTY_SUBTITLE_GAP UI_ROW_GAP

/** @brief Svislá mezera mezi záhlavím a řadou tlačítek. */
#define EMPTY_HEAD_GAP UI_GROUP_GAP

/** @brief Svislá mezera před oddílem (Recent, Disclaimer). */
#define EMPTY_SECTION_GAP 24.0f

/** @brief Svislá mezera mezi popiskem oddílu a jeho obsahem. */
#define EMPTY_CAPTION_GAP UI_ROW_GAP

/** @brief Výška řádku posledního souboru. */
#define EMPTY_RECENT_ROW_H 32.0f

/** @brief Vodorovný vnitřní okraj řádku posledního souboru (vlevo před ikonou, vpravo za složkou). */
#define EMPTY_RECENT_PAD_X UI_ROW_GAP

/** @brief Strana čtverce ikony řádku posledního souboru. */
#define EMPTY_RECENT_ICON 16.0f

/** @brief Vodorovná mezera mezi ikonou, jménem a složkou v řádku posledního souboru. */
#define EMPTY_RECENT_GAP 12.0f

/**
 * @brief Velikost neproporcionálního písma složky v řádku posledního souboru (ImGui px).
 *
 * 14 px ImGui = 10,6 px em JetBrains Mono (dříve UI_FONT_SMALL = 9,1 px em) - ruling V1
 * posudku výsledku D1 (Michal 2026-12-10, DECISIONS.md). Místní konstanta: uikit
 * velikost 14 px nemá a sdílené tokeny se nemění. Jméno souboru zůstává v základní
 * velikosti (UI_FONT_BASE).
 */
#define EMPTY_RECENT_PATH_FONT 14.0f

/** @brief Svislá mezera mezi odstavci upozornění. */
#define EMPTY_PARA_GAP 4.0f

/** @brief Velikost bufferu popisku oddílu převedeného na verzálky. */
#define EMPTY_UPPER_MAX 128


/**
 * @brief Popisek oddílu prázdného stavu: verzálky, UI_FONT_SMALL, vedlejší barva.
 *
 * Proložení písmen (letter-spacing) z konceptu ImGui neumí, kreslí se bez něj.
 *
 * @param text Přeložený popisek (na verzálky ho převede ui_text_upper()).
 * @pre Uvnitř okna.
 * @post Kurzor je pod popiskem.
 */
static void empty_caption ( const char *text )
{
    char upper[EMPTY_UPPER_MAX];
    ui_text_upper ( upper, (int) sizeof ( upper ), text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( upper );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Záhlaví prázdného stavu: logo, název s verzí a podtitulek.
 *
 * Logo (g_logo_texture, líně načtené) je vepsané se zachovaným poměrem
 * stran do čtverce EMPTY_LOGO_SIZE; když se nenačte, vynechá se a text
 * začíná u levého okraje sloupce. Vpravo od loga: "mzdisk" tučným písmem
 * (ui_font_bold(), bez něj základní) velikosti EMPTY_TITLE_FONT, za ním
 * "v" MZDISK_VERSION vedlejší barvou zarovnané na účaří názvu, pod nimi
 * podtitulek zalomený na pravý okraj sloupce.
 *
 * @pre Uvnitř okna sloupce prázdného stavu (ItemSpacing 0), kurzor
 *      na levém okraji sloupce.
 * @post Kurzor je na levém okraji sloupce pod logem i textem (pod nižším
 *       z nich).
 */
static void empty_header ( void )
{
    const ImVec2 p0 = ImGui::GetCursorScreenPos ();
    const float logo_box = ui_px ( EMPTY_LOGO_SIZE );
    float text_x = p0.x;
    float bottom = p0.y;

    logo_ensure_loaded ();
    if ( g_logo_texture != MZDISK_TEXTURE_INVALID && g_logo_width > 0 && g_logo_height > 0 ) {
        float w = logo_box;
        float h = logo_box;
        if ( g_logo_width >= g_logo_height ) {
            h = logo_box * (float) g_logo_height / (float) g_logo_width;
        } else {
            w = logo_box * (float) g_logo_width / (float) g_logo_height;
        }
        ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( p0.x + ( logo_box - w ) * 0.5f ),
                                             floorf ( p0.y + ( logo_box - h ) * 0.5f ) ) );
        mzdisk_texture_image_mipmapped ( g_logo_texture, w, h );
        text_x = p0.x + logo_box + ui_px ( EMPTY_LOGO_GAP );
        bottom = p0.y + logo_box;
    }

    ImGui::SetCursorScreenPos ( ImVec2 ( text_x, p0.y ) );
    ImGui::BeginGroup ();

    /* název a verze na společném účaří */
    ImGui::PushFont ( ui_font_bold (), EMPTY_TITLE_FONT );
    const float title_ascent = ImGui::GetFontBaked ()->Ascent;
    ImGui::TextUnformatted ( "mzdisk" );
    const ImVec2 title_max = ImGui::GetItemRectMax ();
    ImGui::PopFont ();

    char version[32];
    snprintf ( version, sizeof ( version ), "v%s", MZDISK_VERSION );
    const float version_ascent = ImGui::GetFontBaked ()->Ascent;
    ImGui::SetCursorScreenPos ( ImVec2 ( title_max.x + ui_px ( EMPTY_VERSION_GAP ),
                                         floorf ( p0.y + title_ascent - version_ascent ) ) );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( version );

    /* podtitulek zalomený na pravý okraj sloupce (lokální x okna sloupce) */
    ImGui::SetCursorScreenPos ( ImVec2 ( text_x, title_max.y + ui_px ( EMPTY_SUBTITLE_GAP ) ) );
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::TextUnformatted ( _ ( "Sharp MZ disk image manager. Open a disk image to begin." ) );
    ImGui::PopTextWrapPos ();
    ImGui::PopStyleColor ();

    ImGui::EndGroup ();
    if ( ImGui::GetItemRectMax ().y > bottom ) bottom = ImGui::GetItemRectMax ().y;

    ImGui::SetCursorScreenPos ( ImVec2 ( p0.x, bottom ) );
}


/**
 * @brief Index řádku RECENT s vynuceným vzhledem najetí, -1 = žádný.
 *
 * Nastavuje jen režim snímků z volby `--shot-hover recent:N` (N - 1).
 */
static int g_shot_hover_recent = -1;


/**
 * @brief Řádek posledního souboru v prázdném stavu.
 *
 * Celý řádek (šířka sloupce, výška EMPTY_RECENT_ROW_H) je jedno tlačítko:
 * při najetí plocha UI_COL_RAISED (v režimu snímků i při index ==
 * g_shot_hover_recent, bez bubliny), při stisku UI_COL_PRESSED, fokus
 * klávesnice rámečkem navigace ImGui. Zleva ikona ICON_LC_FILE (písmo ikon
 * ui_font_icons() přes ui_draw_icon(), vedlejší barva), jméno souboru
 * neproporcionálním písmem hlavní barvou (oříznuté na pravý okraj řádku)
 * a složka přes ui_path_text_colored() písmem EMPTY_RECENT_PATH_FONT vedlejší
 * barvou zarovnaná vpravo; složka, která se nevejde vedle jména, se
 * zkrátí uprostřed. Bublina: plná cesta a nápověda Shift+klik; nad
 * zkrácenou složkou ukazuje bublinu s celou složkou ui_path_text_colored()
 * (dvě bubliny najednou by se slily do jedné).
 *
 * Klik otevře soubor přes open_recent_file() (Shift = nové okno), tedy
 * stejně jako položka File > Open Recent.
 *
 * @param owner Session okna; smí být NULL (soubor se pak otevře v novém okně).
 * @param index Index v g_config.recent_files (< g_config.recent_count).
 * @param col_w Šířka řádku v px (šířka sloupce, při posuvníku zúžená o jeho šířku).
 * @pre Uvnitř okna sloupce prázdného stavu (ItemSpacing 0), kurzor na
 *      levém okraji sloupce.
 * @post Kurzor je na levém okraji sloupce pod řádkem.
 * @note Vedlejší efekty kliknutí: ty z open_recent_file() (mimo jiné
 *       přeskládání g_config.recent_files).
 */
static void empty_recent_row ( st_MZDISK_SESSION *owner, int index, float col_w )
{
    const char *path = g_config.recent_files[index];
    char dir[MZDISK_CONFIG_PATH_MAX];
    const char *name = mzdisk_frame_split_path ( path, dir, sizeof ( dir ) );

    const float row_h = ui_px ( EMPTY_RECENT_ROW_H );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const ImVec2 q ( p.x + col_w, p.y + row_h );

    char id[32];
    snprintf ( id, sizeof ( id ), "##recent%d", index );
    const bool clicked = ImGui::InvisibleButton ( id, ImVec2 ( col_w, row_h ), ImGuiButtonFlags_EnableNav );
    const bool hovered = ImGui::IsItemHovered () || index == g_shot_hover_recent;
    const bool held = ImGui::IsItemActive ();
    const bool row_tip = ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip );
    const ImGuiID row_id = ImGui::GetItemID ();
    ImDrawList *dl = ImGui::GetWindowDrawList ();

    ImGui::RenderNavCursor ( ImRect ( p, q ), row_id );
    if ( hovered || held ) {
        dl->AddRectFilled ( p, q, ui_col ( held ? UI_COL_PRESSED : UI_COL_RAISED ),
                            ui_px ( UI_RADIUS_CONTROL ) );
    }

    const float pad = ui_px ( EMPTY_RECENT_PAD_X );
    const float gap = ui_px ( EMPTY_RECENT_GAP );
    const float icon_sz = ui_px ( EMPTY_RECENT_ICON );
    const float icon_x = p.x + pad;
    const float right = q.x - pad;
    ui_draw_icon ( dl, ImVec2 ( icon_x, floorf ( p.y + ( row_h - icon_sz ) * 0.5f ) ), icon_sz,
                   ICON_LC_FILE, ui_col ( UI_COL_TEXT_SECONDARY ) );

    /* jméno: neproporcionální písmo základní velikosti */
    const float name_x = icon_x + icon_sz + gap;
    ImGui::PushFont ( ui_font_mono (), 0.0f );
    const float name_w = ImGui::CalcTextSize ( name ).x;
    const float name_y = floorf ( p.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    dl->PushClipRect ( ImVec2 ( name_x, p.y ), ImVec2 ( right, q.y ), true );
    dl->AddText ( ImVec2 ( name_x, name_y ), ui_col ( UI_COL_TEXT ), name );
    dl->PopClipRect ();
    ImGui::PopFont ();

    /* složka: zarovnaná vpravo; zkrácená zabere celé místo vedle jména */
    bool path_tip = false;
    const float path_max = floorf ( right - ( name_x + name_w + gap ) );
    if ( dir[0] != '\0' && path_max > 0.0f ) {
        ImGui::PushFont ( ui_font_mono (), EMPTY_RECENT_PATH_FONT );
        const float dir_w = ImGui::CalcTextSize ( dir ).x;
        const bool elided = dir_w > path_max + 0.5f;
        const float path_x = elided ? right - path_max : right - dir_w;
        const float path_y = floorf ( p.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
        ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( path_x ), path_y ) );
        ui_path_text_colored ( dir, path_max, UI_COL_TEXT_SECONDARY );
        path_tip = elided && ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip );
        ImGui::PopFont ();
    }
    ImGui::SetCursorScreenPos ( ImVec2 ( p.x, q.y ) );

    if ( row_tip && !path_tip ) {
        ui_tooltip_showf ( "%s\n\n%s", path, _ ( "Shift+click to open in a new window" ) );
    }
    if ( clicked ) {
        open_recent_file ( owner, path, ImGui::GetIO ().KeyShift );
    }
}


/**
 * @brief Vykreslí prázdný stav okna (okno bez disku).
 *
 * Sloupec šířky EMPTY_COL_W (v úzkém okně šířka okna bez okrajů
 * UI_WINDOW_PAD) vodorovně na středu okna obsahu. Horní odsazení je
 * EMPTY_TOP_FRAC výšky okna, v nízkém okně se zmenšuje nejvýš na
 * UI_WINDOW_PAD (mzdisk_frame_empty_fit()). Shora: záhlaví (empty_header()),
 * tlačítka Open Disk... (UI_BUTTON_PRIMARY, open_file_dialog(); bez session
 * zakázané) a New Disk... (UI_BUTTON_DEFAULT, open_create_dialog()),
 * oddíl RECENT s mzdisk_frame_recent_rows() řádky empty_recent_row()
 * (při prázdném seznamu se nekreslí ani popisek) a oddíl DISCLAIMER se
 * třemi odstavci UI_FONT_SMALL vedlejší barvou zalomenými na šířku sloupce.
 *
 * Řádky RECENT jsou ve vlastním podokně (BeginChild) s výškou z
 * mzdisk_frame_empty_fit(); nevejdou-li se, má podokno svislý posuvník
 * (kolečko myši nad seznamem roluje seznam) a řádky jsou užší o jeho šířku.
 * Výška sloupce bez řádků (other_h) se měří při kreslení jako rozdíl
 * kurzoru, uloží se do úložiště stavu okna těla (ImGui::GetStateStorage(),
 * každé okno má vlastní hodnotu) a použije se až v dalším snímku
 * (jednosnímkové zpoždění po změně měřítka, jazyka nebo šířky).
 *
 * Tlačítka mají výšku UI_CONTROL_H z ui_action_button() (koncept uvádí
 * 32 px, uikit výšku tlačítka akce volit nedovoluje).
 *
 * @param s Session okna; NULL = okno bez session (Open Disk... zakázané,
 *          poslední soubory se otevírají v novém okně).
 * @pre Uvnitř okna těla (##Content z render_session_frame()).
 * @note Vedlejší efekty: ty z open_file_dialog(), open_create_dialog()
 *       a open_recent_file().
 */
static void render_empty_state ( st_MZDISK_SESSION *s )
{
    const ImVec2 wpos = ImGui::GetWindowPos ();
    const ImVec2 wsize = ImGui::GetWindowSize ();
    float col_w = ui_px ( EMPTY_COL_W );
    const float fit_w = wsize.x - 2.0f * ui_px ( UI_WINDOW_PAD );
    if ( col_w > fit_w ) col_w = fit_w;
    if ( col_w < 1.0f ) col_w = 1.0f;
    col_w = floorf ( col_w );

    /* výška sloupce bez řádků Nedávných se měří při kreslení a platí pro další snímek
     * (odsazení se určuje před BeginChild; měřítko, jazyk a šířka se mění zřídka);
     * hodnota je v úložišti stavu okna těla, takže každé okno má svou */
    ImGuiStorage *st = ImGui::GetStateStorage ();
    const ImGuiID other_h_key = ImGui::GetID ( "empty_other_h" );
    const float other_h = st->GetFloat ( other_h_key, 0.0f );
    const int rows = mzdisk_frame_recent_rows ( g_config.recent_count );
    const float row_h = ui_px ( EMPTY_RECENT_ROW_H );
    float top = 0.0f;
    float list_h = 0.0f;
    mzdisk_frame_empty_fit ( wsize.y, floorf ( wsize.y * EMPTY_TOP_FRAC ), ui_px ( UI_WINDOW_PAD ),
                             other_h, row_h, rows, &top, &list_h );
    list_h = floorf ( list_h );
    const bool list_scrolls = rows > 0 && list_h < (float) rows * row_h - 0.5f;

    ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( wpos.x + ( wsize.x - col_w ) * 0.5f ),
                                         floorf ( wpos.y + top ) ) );

    /* WindowPadding se čte při otevření okna sloupce (bubliny a modály ho
     * pak dědí ze stylu volajícího), ItemSpacing 0 platí po celý sloupec,
     * mezery dávají explicitní Dummy() */
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( 0.0f, 0.0f ) );
    const bool open = ImGui::BeginChild ( "##empty", ImVec2 ( col_w, 0.0f ),
                                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened,
                                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                                          | ImGuiWindowFlags_NoBackground );
    ImGui::PopStyleVar ();
    if ( open ) {
        ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( 0.0f, 0.0f ) );
        const float content_y0 = ImGui::GetCursorScreenPos ().y;
        float drawn_list_h = 0.0f;

        empty_header ();
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_HEAD_GAP ) ) );

        ImGui::BeginDisabled ( s == nullptr );
        if ( ui_action_button ( _ ( "Open Disk..." ), UI_BUTTON_PRIMARY, 0.0f, nullptr ) ) {
            open_file_dialog ( s );
        }
        ImGui::EndDisabled ();
        ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
        if ( ui_action_button ( _ ( "New Disk..." ), UI_BUTTON_DEFAULT, 0.0f, nullptr ) ) {
            open_create_dialog ( s );
        }

        if ( rows > 0 ) {
            ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_SECTION_GAP ) ) );
            empty_caption ( _ ( "Recent" ) );
            ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_CAPTION_GAP ) ) );

            /* oblast řádků: svislý posuvník jen při přetečení, řádek se pak zúží o jeho šířku */
            ImGuiWindowFlags list_flags = ImGuiWindowFlags_NoBackground;
            if ( !list_scrolls ) list_flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
            ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( 0.0f, 0.0f ) );
            const bool list_open = ImGui::BeginChild ( "##empty_recent", ImVec2 ( col_w, list_h ),
                                                       ImGuiChildFlags_NavFlattened, list_flags );
            ImGui::PopStyleVar ();
            if ( list_open ) {
                const float row_w = list_scrolls ? col_w - ImGui::GetStyle ().ScrollbarSize : col_w;
                for ( int i = 0; i < rows; i++ ) {
                    empty_recent_row ( s, i, row_w );
                }
            }
            ImGui::EndChild ();
            drawn_list_h = list_h;
        }

        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_SECTION_GAP ) ) );
        empty_caption ( _ ( "Disclaimer" ) );
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_CAPTION_GAP ) ) );

        const char *paragraphs[] = {
            _ ( "Always work on a copy of your DSK image, never on the original." ),
            _ ( "The author provides no warranty and accepts no liability for "
                "data loss or damage resulting from use of the mzdisk project tools." ),
            _ ( "Distributed under the GPLv3 license, without warranty." ),
        };
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::PushTextWrapPos ( 0.0f );
        for ( size_t i = 0; i < sizeof ( paragraphs ) / sizeof ( paragraphs[0] ); i++ ) {
            if ( i > 0 ) ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( EMPTY_PARA_GAP ) ) );
            ImGui::TextUnformatted ( paragraphs[i] );
        }
        ImGui::PopTextWrapPos ();
        ImGui::PopStyleColor ();
        ImGui::PopFont ();

        st->SetFloat ( other_h_key, ImGui::GetCursorScreenPos ().y - content_y0 - drawn_list_h );
        ImGui::PopStyleVar ();
    }
    ImGui::EndChild ();
}


/**
 * @brief Export block panelu Track: otevře souborový dialog a po potvrzení zapíše bajty bloku.
 *
 * Rozsah se spočítá až při zápisu z modelu Track (panel_qd_track_block_range()),
 * cíl se těsně před ním porovná se soubory oken. Výsledek jde do stavového
 * řádku, chyba do chybového modálu session.
 *
 * @param s     Session s Quick Diskem; kreslí se Track.
 * @param block Blok potvrzeného formuláře (st_PANEL_QD_TRACK_FRAME::export_block); -1 = nic nového.
 * @pre Volat každý snímek panelu Track (kreslí otevřený dialog).
 */
static void render_qd_block_export ( st_MZDISK_SESSION *s, int block )
{
    const std::string key = "QdBlockDlg-" + std::to_string ( (unsigned long long) s->id );
    const bool body = s->qd_track.export_body;
    if ( block >= 0 ) {
        char name[MZDISK_MAX_PATH];
        panel_qd_track_export_name ( s->filepath, (uint32_t) block, body, name, sizeof ( name ) );
        mzdisk_file_dialog_open_save ( key, _ ( "Export block" ), ".bin,((.*))", name, &g_config );
    }
    std::string path;
    if ( mzdisk_file_dialog_poll_save ( key, &g_config, &path ) != 1 ) return;
    uint32_t from = 0, len = 0;
    (void) panel_qd_track_block_range ( &s->qd_track, s->qd_track.export_block, body, &from, &len );
    const en_MZDISK_TARGET target = mzdisk_session_check_target ( &g_session_mgr, s, path.c_str () );
    const en_MZDSK_QD_RES res = panel_qd_hex_export_bytes ( s->qd->img.data, s->qd->img.size, from, len, target, path.c_str () );
    mzdisk_session_set_last_op ( s, res == MZDSK_QD_OK ? LAST_OP_OK : LAST_OP_FAILED, N_ ( "Export block" ) );
    if ( res != MZDSK_QD_OK ) {
        const bool other = target != MZDISK_TARGET_OK;
        mzdisk_dlg_error_set_reason ( &s->error_dialog, N_ ( "Export block failed" ), path.c_str (),
                                      other ? mzdisk_dlg_target_reason ( target ) : mzdisk_dlg_qd_res_reason ( res ),
                                      other ? N_ ( "Choose another file name." ) : NULL );
    }
}


/**
 * @brief Vykreslí tělo okna pro konkrétní session.
 *
 * Bez média (s == NULL nebo EMPTY session) zobrazí prázdný stav okna bez
 * navigace (render_empty_state()). S médiem vlevo navigační sloupec (mzdisk_frame_render_nav())
 * a vpravo vnořené okno ##Panel s okrajem UI_WINDOW_PAD, ve kterém se
 * vykreslí panel mzdisk_frame_resolve_tab_media(s->active_tab, s->media,
 * mzdisk_session_has_fs_panels(s)): u DSK přes render_active_panel(), u Quick
 * Disku Info (panel_qd_info_render()), Directory (panel_qd_render(); zápis -> mzdisk_session_note_write(),
 * operace do stavového řádku, akce pruhu a prázdného stavu přepne panel), Maintenance
 * (panel_qd_maint_render(); Format -> mzdisk_session_note_write() a přenačtení panelů, Check s nálezy
 * -> mzdisk_session_set_last_op_findings() (LAST_OP_WARN), Show on track
 * přepne na Track a vybere první blok s nálezem, Open in new window otevře převedenou kopii
 * v novém okně), Track ve slotu Block Map (panel_qd_track_render(); Show in Info a Open
 * Maintenance přepnou panel, View bytes otevře Hexdump QD na značce bloku přes
 * panel_qd_hex_reveal(), Show in Directory vybere vlastníka přes panel_qd_reveal())
 * a Hexdump (panel_qd_hex_render(); akci uvolněnou dotazem na neuloženou
 * editaci kopie - přepnutí panelu, Open, Reload, zavření, ukončení - provede tato funkce);
 * Export block z Track uloží render_qd_block_export(). Klik v navigaci
 * přepne panel hned v tomto snímku (mzdisk_session_request_tab(), u Quick
 * Disku s neuloženou editací až po dotazu).
 * s->active_tab se při nedostupném panelu nepřepisuje, aby se po načtení
 * disku s FS vrátil dříve zvolený FS panel.
 *
 * Funkce je použitelná jak pro primární session v hlavním okně, tak pro
 * detached session v samostatných oknech.
 *
 * @param s Session, pro kterou se má vykreslit obsah (NULL nebo EMPTY = prázdný stav).
 * @pre Uvnitř okna těla (##Content z render_session_frame()).
 * @note Vedlejší efekty: změna s->active_tab, mzdisk_session_views_frame()
 *       (views_stale, přepočet pohledů Info, Block Map, Boot Sector a Hexdump po zápisu) a ty
 *       z render_active_panel() a render_empty_state().
 */
static void render_content_for ( st_MZDISK_SESSION *s )
{
    if ( !mzdisk_session_has_media ( s ) ) {
        /* žádné médium - prázdný stav bez navigace */
        render_empty_state ( s );
        return;
    }

    /* levý navigační sloupec, vpravo vedle něj aktivní panel */
    const bool fs_panels = mzdisk_session_has_fs_panels ( s );
    int tab = mzdisk_frame_resolve_tab_media ( s->active_tab, s->media, fs_panels );
    int clicked = mzdisk_frame_render_nav ( s );
    if ( clicked >= 0 ) {
        /* opuštění Hexdumpu QD s neuloženou editací čeká na dotaz panelu (RB8 plánu etapy B) */
        (void) mzdisk_session_request_tab ( s, clicked );
        tab = s->active_tab;
    }

    ImGui::SameLine ( 0.0f, 0.0f );
    /* okraj plochy panelu platí jen pro toto okno; vnořená okna a modály
     * panelů dál dědí WindowPadding z render_session_frame() */
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding,
                          ImVec2 ( ui_px ( UI_WINDOW_PAD ), ui_px ( UI_WINDOW_PAD ) ) );
    ImGui::BeginChild ( "##Panel", ImVec2 ( 0, 0 ), ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoScrollbar );
    ImGui::PopStyleVar ();
    if ( s->media == MZDISK_MEDIA_QD ) {
        /* Quick Disk: Info, Track, Hexdump, Directory a Maintenance */
        const bool qd_jp = panel_qd_charset_jp ( g_config.fsmz_name_charset );
        if ( tab == MZDISK_TAB_INFO ) {
            panel_qd_info_render ( &s->qd_info );
        } else if ( tab == MZDISK_TAB_FS_DIR ) {
            const st_PANEL_QD_FRAME qf = panel_qd_render ( &s->qd_dir, s->qd, &s->qd_info, &g_config,
                                                           &g_session_mgr, s, s->id,
                                                           mzdisk_session_is_busy ( s ), &s->error_dialog );
            /* úprava: dirty a nový model Info (volné místo); model Directory si panel naplnil sám */
            if ( qf.wrote ) mzdisk_session_note_write ( s );
            if ( qf.op_msgid ) {
                /* Import MZT nese počty "(hotovo/celkem)", ostatní operace -1 */
                mzdisk_session_set_last_op_count ( s, qf.ok ? LAST_OP_OK : LAST_OP_FAILED, qf.op_msgid, -1,
                                                   qf.op_done, qf.op_total );
            }
            /* akce pruhu nálezů a prázdného stavu: přepnutí panelu (od dalšího snímku) */
            if ( qf.show_tab >= 0 ) s->active_tab = qf.show_tab;
        } else if ( tab == MZDISK_TAB_FS_MAINT ) {
            const st_PANEL_QD_MAINT_FRAME mf = panel_qd_maint_render ( &s->qd_maint, s->qd, &g_session_mgr, s,
                                                                       &g_config, mzdisk_session_is_busy ( s ),
                                                                       &s->error_dialog );
            /* Format a Compact: dirty a nové modely Info a Directory (výsledek operace drží model Maintenance) */
            if ( mf.wrote ) {
                mzdisk_session_note_write ( s );
                mzdisk_session_reload_panels ( s );
            }
            if ( mf.op_msgid ) {
                /* Check s nálezy: jantarově "Check - N findings" (LAST_OP_WARN jako Check Extents CP/M) */
                if ( mf.tone == PANEL_QD_MAINT_TONE_WARN ) {
                    mzdisk_session_set_last_op_findings ( s, mf.op_msgid, mf.count );
                } else {
                    mzdisk_session_set_last_op ( s, mf.tone == PANEL_QD_MAINT_TONE_OK ? LAST_OP_OK : LAST_OP_FAILED,
                                                 mf.op_msgid );
                }
            }
            /* Show on track: slot Track a výběr prvního bloku s nálezem (bez něj jen přepnutí) */
            if ( mf.show_tab >= 0 ) {
                s->active_tab = mf.show_tab;
                if ( mf.show_tab == MZDISK_TAB_BLOCK_MAP ) {
                    (void) panel_qd_track_load ( &s->qd_track, s->qd );
                    const int fb = panel_qd_track_first_finding_block ( &s->qd_track );
                    if ( fb >= 0 ) (void) panel_qd_track_select ( &s->qd_track, fb );
                }
            }
            /* Show in Hexdump z přeskočených bloků Recover: dialog uvádí offsety souboru, Hexdump je drží také */
            if ( mf.hex_offset != UINT32_MAX ) {
                panel_qd_hex_reveal ( &s->qd_hex, s->qd, mf.hex_offset, PANEL_QD_HEX_OFF_FILE );
                s->active_tab = MZDISK_TAB_HEXDUMP;
            }
            if ( mf.open_path ) {
                /* uložená kopie v novém okně; zdrojová session se nemění */
                char path_copy[MZDISK_MAX_PATH];
                snprintf ( path_copy, sizeof ( path_copy ), "%s", mf.open_path );
                st_MZDISK_SESSION *new_s = mzdisk_session_create_empty ( &g_session_mgr, false );
                if ( new_s ) {
                    open_disk_in_session ( new_s, path_copy );
                } else {
                    report_window_limit ( s );
                }
            }
        } else if ( tab == MZDISK_TAB_BLOCK_MAP ) {
            const st_PANEL_QD_TRACK_FRAME tf = panel_qd_track_render ( &s->qd_track, s->qd, &s->qd_info, qd_jp );
            /* přepnutí panelu od dalšího snímku; model Track zůstává (výběr a zvětšení přežijí) */
            if ( tf.show_tab >= 0 ) s->active_tab = tf.show_tab;
            if ( tf.hex_offset != UINT32_MAX ) {
                panel_qd_hex_reveal ( &s->qd_hex, s->qd, tf.hex_offset, PANEL_QD_HEX_OFF_TRACK );
                s->active_tab = MZDISK_TAB_HEXDUMP;
            }
            if ( tf.reveal_file >= 0 ) {
                /* model Directory musí odpovídat revizi dokumentu, jinak by ho render po výběru přenačetl */
                if ( !s->qd_dir.is_loaded || s->qd_dir.revision != s->qd->revision ) panel_qd_load ( &s->qd_dir, s->qd );
                (void) panel_qd_reveal ( &s->qd_dir, tf.reveal_file, g_config.fsmz_name_charset );
                s->active_tab = MZDISK_TAB_FS_DIR;
            }
            render_qd_block_export ( s, tf.export_block );
        } else {
            /* slot Hexdump (mzdisk_frame_resolve_tab_media() jiný panel QD nevrátí) */
            const st_PANEL_QD_HEX_FRAME hf = panel_qd_hex_render ( &s->qd_hex, s->qd, qd_jp, &g_session_mgr, s,
                                                                   &g_config, &s->error_dialog );
            if ( hf.wants_text_input ) g_text_input_wanted = true;
            if ( hf.op_msgid ) mzdisk_session_set_last_op ( s, hf.ok ? LAST_OP_OK : LAST_OP_FAILED, hf.op_msgid );
            /* akce uvolněná Discard nebo uloženou kopií; editace už neběží, stráž ji tedy pustí */
            switch ( hf.released ) {
                case PANEL_QD_HEX_PENDING_TAB:
                    (void) mzdisk_session_request_tab ( s, hf.released_tab );
                    break;
                case PANEL_QD_HEX_PENDING_OPEN: {
                    char path[MZDISK_MAX_PATH];
                    snprintf ( path, sizeof ( path ), "%s", s->pending_hex_open_path );
                    s->pending_hex_open_path[0] = '\0';
                    open_disk_in_session ( s, path );
                    break;
                }
                case PANEL_QD_HEX_PENDING_RELOAD:
                    request_reload ( s );
                    break;
                case PANEL_QD_HEX_PENDING_CLOSE:
                    s->pending_hex_close = true;        /* až na konci snímku session (render_session_frame()) */
                    break;
                case PANEL_QD_HEX_PENDING_EXIT:
                    g_exit_retry = true;
                    break;
                default:
                    break;
            }
        }
        ImGui::EndChild ();
        return;
    }
    /* pohledy (Info, Block Map, Boot Sector, Hexdump) po zápisu na disk: skryté
     * označit, zobrazené přepočítat ještě před kreslením (bug 2026-12-11-001, D5;
     * během úlohy čeká) */
    (void) mzdisk_session_views_frame ( s, mzdisk_frame_tab_is_view ( tab ) );
    render_active_panel ( s, tab );
    ImGui::EndChild ();
}


/**
 * @brief Vykreslí rám okna session: menubar, lištu, tělo a stavový řádek.
 *
 * Společná cesta hlavního okna (##MainWindow) i detached oken: kreslí do
 * aktuálního okna, které volající otevřel přes ImGui::Begin() s příznakem
 * ImGuiWindowFlags_MenuBar. Nejdřív (jen pro @p s != NULL) zavře souborový
 * dialog panelu session, pokud session od minulého snímku přepnula panel
 * (mzdisk_session_take_tab_switch(), mzdisk_file_dialogs_close_panel(),
 * M7 D6), a vymaže cestu Open čekající na #41 Hexdumpu, když už nečeká
 * (pending_hex_open_path). Shora dolů:
 *   - menubar (render_main_menu()) - akce cílí na @p s,
 *   - pás lišty přes celou šířku okna mezi svislými rámečky okna
 *     (WindowBorderSize; plocha UI_COL_CARD, linka
 *     UI_COL_BORDER u spodní hrany) s vnořeným oknem ##Toolbar
 *     a render_toolbar(),
 *   - tělo ve vnořeném okně ##Content přes celou šířku okna mezi svislými
 *     rámečky (render_content_for(): navigace a panel), které nechá
 *     dole ui_statusline_height(),
 *   - stavový řádek (render_statusline()),
 *   - nemodální formulářová okna session (jen pro @p s != NULL): Create New
 *     Disk, je-li @p s jeho cílem (create_window_host()), a Raw I/O, má-li
 *     @p s načtený disk a otevřené raw_io_data,
 *   - modály session (render_session_modals(); jen pro @p s != NULL),
 *   - zavření disku nebo okna uvolněné v #41 Hexdumpu (pending_hex_close,
 *     close_session_window(); bug 2026-12-13-002).
 *
 * Okenní příznaky, titulek, sledování fokusu, zavírání okna a styl na úrovni
 * okna (WindowPadding, ItemSpacing kolem Begin()) zůstávají na volajícím.
 *
 * @param s       Session okna; NULL = okno bez session (welcome, akce bez cíle).
 * @param running Příznak běhu smyčky (File > Exit v menu okna).
 * @pre Uvnitř okna otevřeného ImGui::Begin() (vrátil true) s ImGuiWindowFlags_MenuBar.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené.
 * @note Vedlejší efekty: ty z render_main_menu(), render_toolbar(),
 *       render_content_for(), panel_create_render(), panel_raw_io_render()
 *       a render_session_modals() (akce uživatele nad session; Raw I/O Put
 *       zapisuje na disk a nastaví is_dirty; session může po modálu
 *       neuložených změn nebo po #41 Hexdumpu u zavření zaniknout).
 */
static void render_session_frame ( st_MZDISK_SESSION *s, bool *running )
{
    if ( s ) {
        /* M7 D6: po přepnutí panelu zavřít souborový dialog panelu session, jinak osiří
           (IGFD je singleton, kreslí ho jen panel, který ho otevřel); Raw I/O, Open a Save As zůstanou */
        if ( mzdisk_session_take_tab_switch ( s ) ) (void) mzdisk_file_dialogs_close_panel ( s->id );
        /* Open čekající na #41 Hexdumpu zanikl (Cancel, neúspěšný Write, nové načtení disku) */
        if ( !mzdisk_session_hex_open_waits ( s ) ) s->pending_hex_open_path[0] = '\0';
    }

    /* menubar - potřebuje normální ItemSpacing; WindowPadding platí jen pro rozbalené
     * nabídky (menubar sám bere okraj z Begin okna): okno rámu se otevírá se svislým
     * okrajem 0 a nabídky by ho zdědily, poslední položka by pak ležela na spodním
     * rámečku a dolní dotahy písmen by byly oříznuté */
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( 5 ), ui_px ( 2 ) ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding,
                          ImVec2 ( ui_px ( 7 ), ui_px ( MENU_POPUP_PAD_Y ) ) );
    if ( ImGui::BeginMenuBar () ) {
        render_main_menu ( running, s );
        ImGui::EndMenuBar ();
    }
    ImGui::PopStyleVar ( 2 );

    /* prázdný stav: lišta, tlačítka i řádky Recent jsou jedna plocha klávesové navigace (Tab, šipky, Enter).
     * S načteným médiem mají panely vlastní klávesy, jejich okna proto zůstávají oddělená. */
    const ImGuiChildFlags nav_flat = mzdisk_session_has_media ( s ) ? ImGuiChildFlags_None : ImGuiChildFlags_NavFlattened;

    /* pás lišty: plocha a spodní linka přes celou šířku okna mezi svislými
     * rámečky okna (WindowBorderSize), mimo ořez vnitřního okraje okna;
     * kreslí se do okna pod vnořeným oknem lišty */
    const ImVec2 wpos = ImGui::GetWindowPos ();
    const ImVec2 wsize = ImGui::GetWindowSize ();
    const float wborder = ImGui::GetStyle ().WindowBorderSize;
    const float x_left = wpos.x + wborder;
    const float x_right = wpos.x + wsize.x - wborder;
    {
        const float band_h = ui_px ( UI_CONTROL_H + 2.0f * FRAME_TOOLBAR_PAD_Y );
        const float y0 = ImGui::GetCursorScreenPos ().y;
        ImDrawList *dl = ImGui::GetWindowDrawList ();
        dl->PushClipRect ( ImVec2 ( x_left, wpos.y ), ImVec2 ( x_right, wpos.y + wsize.y ), false );
        dl->AddRectFilled ( ImVec2 ( x_left, y0 ), ImVec2 ( x_right, y0 + band_h ),
                            ui_col ( UI_COL_CARD ) );
        dl->AddRectFilled ( ImVec2 ( x_left, y0 + band_h - ui_border_px () ),
                            ImVec2 ( x_right, y0 + band_h ), ui_col ( UI_COL_BORDER ) );
        dl->PopClipRect ();

        /* WindowPadding platí pro okno lišty (AlwaysUseWindowPadding) i pro její bubliny */
        ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding,
                              ImVec2 ( ui_px ( FRAME_TOOLBAR_PAD_X ), ui_px ( FRAME_TOOLBAR_PAD_Y ) ) );
        ImGui::BeginChild ( "##Toolbar", ImVec2 ( 0, band_h ), ImGuiChildFlags_AlwaysUseWindowPadding | nav_flat,
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
        render_toolbar ( s );
        ImGui::EndChild ();
        ImGui::PopStyleVar ();
    }

    /* tělo - přes celou šířku okna mezi svislými rámečky (navigace začíná
     * u levé hrany), zabere vše kromě stavového řádku; WindowPadding
     * a ItemSpacing platí i pro vnořená okna a modály panelů */
    ImGui::SetCursorScreenPos ( ImVec2 ( x_left, ImGui::GetCursorScreenPos ().y ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( 9 ), ui_px ( 5 ) ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( 5 ), ui_px ( 2 ) ) );
    ImGui::BeginChild ( "##Content", ImVec2 ( x_right - x_left, -ui_statusline_height () ),
                        nav_flat, ImGuiWindowFlags_NoScrollbar );
    render_content_for ( s );
    ImGui::EndChild ();
    ImGui::PopStyleVar ( 2 );

    render_statusline ( s );

    if ( s ) {
        /* nemodální formulářová okna session nad jejím oknem (horní hrana na 12 % jeho výšky):
         * Create New Disk, když byla otevřena z tohoto okna, a Raw I/O načteného disku */
        if ( g_create_data.is_open && create_window_host () == s ) {
            panel_create_render ( &g_create_data, &g_config, create_check_target );
        }
        if ( s->has_disk && s->raw_io_data.is_open && !mzdisk_session_is_busy ( s ) ) {
            const uint32_t seq = s->last_op_seq;
            const bool wd = s->is_dirty;
            bool wrote = false;
            panel_raw_io_render ( &s->raw_io_data, &s->disc, &s->hexdump_data, &wrote, &g_config, s->id, panel_check_target );
            /* zápis bez znovunačtení panelů: dirty a zahození výsledku Check (K16) */
            if ( wrote ) mzdisk_session_note_write ( s );
            check_panel_last_op ( s, seq, wd, false, false, "Raw I/O" );
        }

        /* modály session nad jejím oknem (neuložené změny, Reload, DnD, chyba) */
        render_session_modals ( s );

        /* zavření uvolněné v #41 Hexdumpu (bug 2026-12-13-002); modály mohly session zavřít */
        if ( s->is_open && s->pending_hex_close ) {
            s->pending_hex_close = false;
            close_session_window ( s );
        }
    }
}


/* ==========================================================================
 *  Detached session okna (Fáze 2 multi-window)
 * ========================================================================== */

/**
 * @brief Vykreslí jednu detached session v samostatném ImGui okně.
 *
 * Detached okno má stejný rám jako hlavní okno (render_session_frame()):
 *   - menubar (File/View/Help) - akce cílí na TUTO session
 *   - lišta (Open/Save/Reload/New Disk/New Window) - akce cílí na TUTO session
 *   - content area (welcome bez média, jinak levá navigace
 *     a aktivní panel)
 *   - stavový řádek (stav TÉTO session)
 *
 * Počáteční pozice je umístěna mimo main viewport, aby multi-viewport
 * spawn-nul vlastní OS okno (platform viewport). Titulek obsahuje ###id
 * suffix - oddělí viditelnou část od stabilního ID pro ImGui window state.
 *
 * Focus tracking: pokud uživatel interaguje s tímto oknem, nastaví
 * mgr->active_id na jeho id. Zkratky pak cílí na toto okno.
 *
 * Křížek okna: window_open -> false spustí close flow (čistá session
 * zavřít okamžitě, dirty přes unsaved dialog). Zaneprázdněná session
 * (běží defragmentace) se nezavře: okno zůstane a otevře se modál
 * busy_notice_open. S neuloženou editací Hexdumpu okno zůstane, session
 * přepne na Hexdump a rozhodne #41; po Write nebo Discard okno zavře rám
 * přes pending_hex_close (bug 2026-12-13-002).
 *
 * Přenesení do popředí: je-li s->id == g_raise_session_id (modál v tomto
 * okně, raise_session_window()), okno dostane fokus ImGui a jeho OS okno se obnoví
 * z minimalizace a přenese nahoru (SDL_RestoreWindow(), SDL_RaiseWindow());
 * g_raise_session_id se vynuluje, jakmile okno své okno systému má.
 *
 * @param s Session, která se má vykreslit. Musí být is_open a !is_primary.
 * @param running Pointer na main loop flag (pro File > Exit v menu okna).
 */
static void render_session_window ( st_MZDISK_SESSION *s, bool *running )
{
    if ( !s || !s->is_open || s->is_primary ) return;

    /* Okno disku je od začátku samostatné okno systému (NoAutoMerge), stejně velké jako hlavní a posunuté podle id, aby
     * další okna neležela přesně na sobě (bug 2026-12-19-003). Kde samostatná okna nejdou (Wayland bez X11), zůstane
     * uvnitř hlavního a plochou je jeho vnitřek. */
    const ImGuiViewport *main_vp = ImGui::GetMainViewport ();
    const bool os_windows = ( ImGui::GetIO ().BackendFlags & ImGuiBackendFlags_PlatformHasViewports ) != 0;
    ImVec2 work_pos = main_vp->WorkPos, work_size = main_vp->WorkSize;
    if ( os_windows ) {
        ImGuiWindowClass wc;
        wc.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass ( &wc );
        const ImGuiPlatformMonitor *mon = ImGui::GetViewportPlatformMonitor ( ImGui::GetMainViewport () );
        work_pos = mon->WorkSize.x > 0.0f ? mon->WorkPos : mon->MainPos;
        work_size = mon->WorkSize.x > 0.0f ? mon->WorkSize : mon->MainSize;
    }
    const int offset = (int) ui_px ( 34.0f + 17.0f * (float) ( s->id % 6 ) );
    int x, y, w, h;
    mzdisk_frame_new_window_axis ( (int) main_vp->Pos.x, (int) main_vp->Size.x, (int) ui_px ( MZDISK_DEFAULT_WINDOW_WIDTH ),
                                   (int) work_pos.x, (int) work_size.x, offset, &x, &w );
    mzdisk_frame_new_window_axis ( (int) main_vp->Pos.y, (int) main_vp->Size.y, (int) ui_px ( MZDISK_DEFAULT_WINDOW_HEIGHT ),
                                   (int) work_pos.y, (int) work_size.y, offset, &y, &h );
    ImGui::SetNextWindowSize ( ImVec2 ( (float) w, (float) h ), ImGuiCond_FirstUseEver );
    ImGui::SetNextWindowPos ( ImVec2 ( (float) x, (float) y ), ImGuiCond_FirstUseEver );

    /* Titulek: viditelná část ("mzdisk #NN [- name.dsk]") + ### +
     * klíč pro ImGui state. Klíč je odvozen ze session->id, které
     * je monotónní a stabilní přes celou dobu života session - i když
     * se v ní mění EMPTY → LOADED stav. Dříve používaný hash-by-filepath
     * vedl k poskakování okna při načtení DSK (okno dostalo nové ImGui
     * ID a ztratilo pozici). Za cenu: pozice okna se neukládá persistently
     * mezi spuštěními aplikace, což je akceptovatelný trade-off.
     *
     * NoSavedSettings používáme pro všechny detached sessions - id je
     * monotónní counter, následující spuštění by ho stejně neznalo. */
    char title[320];
    session_window_name ( s, title, sizeof ( title ) );

    ImGuiWindowFlags wflags = ImGuiWindowFlags_NoCollapse
                            | ImGuiWindowFlags_MenuBar
                            | ImGuiWindowFlags_NoSavedSettings;

    /* Padding sladěný s hlavním oknem. */
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( 7 ), 0 ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( 0, 0 ) );

    bool was_open = s->window_open;
    bool opened = ImGui::Begin ( title, &s->window_open, wflags );

    /* #41 před ukončením v tomto okně (bug 2026-12-13-002): okno nahoru, i z minimalizace */
    if ( g_raise_session_id == s->id ) {
        ImGuiViewport *vp = ImGui::GetWindowViewport ();
        ImGui::SetWindowFocus ();
        raise_viewport_window ( vp );
        /* nové okno dostane okno systému až po prvním snímku: zopakovat */
        if ( vp && vp->PlatformHandle ) g_raise_session_id = 0;
    }

    if ( opened ) {
        /* Focus tracking - cílení globálních akcí na naposled fokusované okno. */
        if ( ImGui::IsWindowFocused ( ImGuiFocusedFlags_RootAndChildWindows ) ) {
            g_session_mgr.active_id = s->id;
        }

        render_session_frame ( s, running );
    }
    ImGui::End ();
    ImGui::PopStyleVar ( 2 );

    /* session zavřel rám (#2 nebo #41 Hexdumpu, pending_hex_close): křížek už neřešit */
    if ( !s->is_open ) return;

    /* Křížek okna stisknut - Begin přepnul window_open na false. */
    if ( was_open && !s->window_open ) {
        if ( mzdisk_session_is_busy ( s ) ) {
            /* běží defragmentace (bug 2026-12-10-006): okno zůstává, modál vysvětlí proč */
            s->window_open = true;
            s->busy_notice_open = true;
            g_session_mgr.active_id = s->id;
        } else if ( mzdisk_session_hex_request ( s, HEXDUMP_PENDING_CLOSE ) ) {
            /* neuložená editace Hexdumpu (bug 2026-12-13-002): okno zůstává, rozhodne #41;
               už otevřený #41 jiné akce (např. po Alt+F4 pod modálem) se nepřepisuje */
            s->window_open = true;
            g_session_mgr.active_id = s->id;
        } else if ( mzdisk_session_has_media ( s ) && s->is_dirty ) {
            /* Dirty: okno zůstává otevřené, dialog unsaved se rozběhne. */
            s->window_open = true;
            mzdisk_session_request_pending_close ( s );
            g_session_mgr.active_id = s->id;
        } else {
            /* Čisté okno (ať už s čistým diskem nebo EMPTY) - zavřít. */
            mzdisk_session_close_by_id ( &g_session_mgr, s->id );
        }
    }
}


/**
 * @brief Vykreslí všechna detached session okna (non-primární otevřené).
 *
 * @par Pozn. iterace přes pole sessions[] indexem: render_session_window
 * může způsobit close_by_id (u čisté session při křížku), což vynuluje
 * slot. Nemění to platnost dalších indexů, protože pole je statické.
 */
static void render_detached_session_windows ( bool *running )
{
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = &g_session_mgr.sessions[i];
        if ( s->is_open && !s->is_primary ) {
            render_session_window ( s, running );
        }
    }
}


/* ==========================================================================
 *  Otevírání souborů zvenku: příkazová řádka, druhé spuštění, puštění do okna
 *  (devdocs/mzdisk/15-spousteni/README.md)
 * ========================================================================== */

/**
 * @brief Zpráva od druhého spuštění (mzdisk_instance_message_cb_t): jen ji zařadí, vyřídí ji open_queue_frame().
 * @param data Zpráva z mzdisk_launch_pack().
 * @param size Délka.
 * @param user Nepoužito.
 * @return false pro neplatnou zprávu a když program čeká na potvrzení ukončení: odesílatel pak spustí vlastní
 *         proces, jinak by o soubory při ukončení přišel.
 */
static bool instance_message ( const void *data, size_t size, void *user )
{
    (void) user;
    if ( g_save_flow.pending_exit || g_exit_busy_open || g_exit_when_idle || g_exit_retry ) return false;
    const int n = mzdisk_launch_unpack ( data, size, &g_open_files );
    if ( n < 0 ) return false;
    if ( n == 0 ) g_open_new_window = true;
    g_open_prefer_id = 0;
    g_open_wake = true;
    g_open_alert = true;
    return true;
}


/**
 * @brief Předá soubory běžícímu programu, nebo se stane vedoucím procesem.
 *
 * @param launch Parametry spuštění s absolutními cestami.
 * @return true = běžící program je převzal, tento proces má skončit.
 * @pre Adresář nastavení je zvolený (app_config_dir_setup()).
 * @post Při false je g_instance spojení vedoucího, nebo NULL (vedoucí je jiný proces, nebo spojení nejde).
 */
static bool instance_hand_over ( const st_MZDISK_LAUNCH *launch )
{
    /* druhý pokus: vedoucí mezi zjištěním a odesláním skončil */
    for ( int attempt = 0; attempt < 2; attempt++ ) {
        const en_MZDISK_INSTANCE_ROLE role = mzdisk_instance_open ( g_config_dir_display, instance_message, NULL, &g_instance );
        if ( role != MZDISK_INSTANCE_OTHER || launch->new_process ) return false;
        size_t size = 0;
        char *msg = mzdisk_launch_pack ( &launch->files, &size );
        if ( !msg ) break;
        const Uint64 start = SDL_GetTicks ();
        const bool sent = mzdisk_instance_send ( g_config_dir_display, msg, size, MZDISK_INSTANCE_TIMEOUT_MS );
        free ( msg );
        if ( sent ) return true;
        if ( SDL_GetTicks () - start >= MZDISK_INSTANCE_TIMEOUT_MS ) break;
    }
    fprintf ( stderr, "Warning: the running mzdisk did not take the files over, starting a separate process.\n" );
    return false;
}


/**
 * @brief Přenese okno, ve kterém se něco otevřelo zvenku, do popředí a dá mu fokus.
 * @param s Session (ne NULL).
 * @pre Uvnitř snímku ImGui, mimo okna.
 */
static void open_show_session ( st_MZDISK_SESSION *s )
{
    g_session_mgr.active_id = s->id;
    if ( s->is_primary ) ImGui::SetWindowFocus ( "##MainWindow" );
    if ( g_open_raise ) raise_session_window ( s );
}


/**
 * @brief Session, ve které se ukáže chyba otevření zvenku.
 * @param prefer Okno s předností; NULL = aktivní, pak primární.
 * @return Otevřená session, nebo NULL.
 */
static st_MZDISK_SESSION *open_error_session ( st_MZDISK_SESSION *prefer )
{
    if ( prefer ) return prefer;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &g_session_mgr );
    return s ? s : mzdisk_session_get_primary ( &g_session_mgr );
}


/**
 * @brief Ohlásí, že soubor MZF není obraz disku a kam patří.
 * @param s    Okno hlášky; NULL = jen stderr.
 * @param path Cesta k souboru.
 */
static void report_mzf_not_image ( st_MZDISK_SESSION *s, const char *path )
{
    const char *reason = N_ ( "This is an MZF file, not a disk image." );
    fprintf ( stderr, "Error opening '%s': %s\n", path, reason );
    if ( !s ) return;
    mzdisk_dlg_error_set_reason ( &s->error_dialog, N_ ( "Open failed" ), path, reason,
                                  N_ ( "Drop MZF files on the Directory panel of an open disk." ) );
}


/**
 * @brief Otevře jeden soubor zvenku: zvedne okno, které ho už má, jinak ho načte do prázdného nebo nového okna.
 *
 * Nové okno, do kterého se soubor nenačetl, se zavře a chyba se ukáže v dosavadním okně.
 *
 * @param path Absolutní cesta (UTF-8, vlastní kopie volajícího).
 */
static void open_external_file ( const char *path )
{
    st_MZDISK_SESSION *prefer = g_open_prefer_id ? mzdisk_session_get_by_id ( &g_session_mgr, g_open_prefer_id ) : NULL;
    st_MZDISK_SESSION *s = mzdisk_session_find_by_file ( &g_session_mgr, path );
    if ( s ) {
        open_show_session ( s );
        return;
    }
    st_MZDISK_SESSION *origin = open_error_session ( prefer );
    if ( mzdisk_launch_file_kind ( path ) == MZDISK_FILE_MZF ) {
        report_mzf_not_image ( origin, path );
        if ( origin ) open_show_session ( origin );
        return;
    }
    s = mzdisk_session_find_empty ( &g_session_mgr, g_open_prefer_id );
    const bool created = ( s == NULL );
    if ( created ) s = mzdisk_session_create_empty ( &g_session_mgr, origin == NULL );
    if ( !s ) {
        report_window_limit ( origin );
        mzdisk_paths_clear ( &g_open_files ); /* další by skončily stejně */
        if ( origin ) open_show_session ( origin );
        return;
    }
    open_disk_in_session ( s, path );
    if ( created && origin && !mzdisk_session_has_media ( s ) ) {
        origin->error_dialog = s->error_dialog;
        mzdisk_session_set_last_op ( origin, LAST_OP_FAILED, N_ ( "Open" ) );
        (void) mzdisk_session_close_by_id ( &g_session_mgr, s->id );
        s = origin;
    }
    open_show_session ( s );
}


/**
 * @brief Vyřídí požadavky zvenku: nové okno a nejvýš jeden soubor z g_open_files za snímek.
 *
 * Pod otevřeným modálem nebo s čekající chybou počká na další snímek. Po zprávě
 * od druhého spuštění při tom jednou přenese do popředí okno s modálem, aby
 * uživatel viděl, na co se čeká.
 *
 * @pre Uvnitř snímku ImGui, po vykreslení oken.
 */
static void open_queue_frame ( void )
{
    if ( !g_open_new_window && g_open_files.count == 0 ) return;
    if ( mzdisk_dlg_modal_busy () ) {
        const ImGuiWindow *modal = ImGui::GetTopMostPopupModal ();
        if ( g_open_alert && g_open_raise ) {
            raise_viewport_window ( modal && modal->Viewport ? modal->Viewport : ImGui::GetMainViewport () );
        }
        g_open_alert = false;
        return;
    }
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( g_session_mgr.sessions[i].is_open && g_session_mgr.sessions[i].error_dialog.open ) return;
    }
    g_open_alert = false;
    if ( g_open_new_window ) {
        g_open_new_window = false;
        st_MZDISK_SESSION *s = mzdisk_session_find_empty ( &g_session_mgr, 0 );
        if ( !s ) s = mzdisk_session_create_empty ( &g_session_mgr, false );
        if ( !s ) {
            s = open_error_session ( NULL );
            report_window_limit ( s );
        }
        if ( s ) open_show_session ( s );
        return;
    }
    char path[MZDISK_MAX_PATH];
    if ( mzdisk_paths_pop ( &g_open_files, path, sizeof ( path ) ) ) {
        if ( path[0] != '\0' ) {
            open_external_file ( path );
        } else {
            fprintf ( stderr, "Error: file path is too long\n" );
        }
    }
    if ( g_open_files.count == 0 ) g_open_prefer_id = 0;
}


/**
 * @brief Zapíše okno a polohu puštění; chybějící polohu (0, 0) nahradí poslední polohou tahu v témž okně.
 * @param event Událost SDL_EVENT_DROP_FILE nebo SDL_EVENT_DROP_TEXT.
 */
static void system_drop_set_pos ( const SDL_Event *event )
{
    g_system_drop.window = event->drop.windowID;
    g_system_drop.x = event->drop.x;
    g_system_drop.y = event->drop.y;
    if ( mzdisk_launch_drop_use_last_pos ( event->drop.windowID, event->drop.x, event->drop.y, g_system_drop.pos_window ) ) {
        g_system_drop.x = g_system_drop.pos_x;
        g_system_drop.y = g_system_drop.pos_y;
    }
}


/**
 * @brief Převezme událost puštění souborů ze systému (SDL_EVENT_DROP_*); ostatní události nechá být.
 *
 * Soubor přijde jako SDL_EVENT_DROP_FILE, ze Souborů a jiných programů GTK 4 pod X11 ale jako text s cestou nebo URI
 * (bug 2026-12-18-002): řádek textu, který je cestou k existujícímu souboru, se bere jako soubor, jiný text se zahodí.
 * Tah z programu pod Waylandem přijde přes GNOME jako puštění bez polohy, platí pak poslední poloha tahu
 * (mzdisk_launch_drop_use_last_pos()).
 *
 * Puštění bez okna (`windowID` 0) posílá SDL na macOS, když uživatel pustí soubor na ikonu programu nebo ho otevře
 * z Finderu. Každý soubor má vlastní začátek i konec a uživatel se nemusí dívat na okno mzdisku. Takové soubory jdou
 * proto rovnou do fronty g_open_files, kde pod otevřeným modálem počkají; puštění do okna se pod ním zahodí.
 *
 * @param event Událost SDL.
 */
static void system_drop_event ( const SDL_Event *event )
{
    if ( event->type >= SDL_EVENT_DROP_FILE && event->type <= SDL_EVENT_DROP_POSITION && event->drop.windowID == 0 ) {
        if ( event->type == SDL_EVENT_DROP_FILE ) (void) mzdisk_paths_add ( &g_open_files, event->drop.data );
        return;
    }
    if ( event->type == SDL_EVENT_DROP_BEGIN ) {
        mzdisk_paths_clear ( &g_system_drop.files );
        g_system_drop.complete = false;
    } else if ( event->type == SDL_EVENT_DROP_POSITION ) {
        g_system_drop.pos_window = event->drop.windowID;
        g_system_drop.pos_x = event->drop.x;
        g_system_drop.pos_y = event->drop.y;
    } else if ( event->type == SDL_EVENT_DROP_FILE ) {
        (void) mzdisk_paths_add ( &g_system_drop.files, event->drop.data );
        system_drop_set_pos ( event );
    } else if ( event->type == SDL_EVENT_DROP_TEXT ) {
        /* SDL pod X11 posílá text po řádcích, jiné ovladače celý: řádky proto dělí i tady */
        const char *text = event->drop.data ? event->drop.data : "";
        while ( *text ) {
            const size_t n = strcspn ( text, "\r\n" );
            std::string line ( text, n );
            text += n;
            while ( *text == '\r' || *text == '\n' ) text++;
            char path[MZDISK_MAX_PATH];
            if ( !mzdisk_launch_drop_text_path ( line.c_str (), path, sizeof ( path ) ) ) continue;
            if ( !mzdisk_fs_is_file ( path ) ) continue;
            (void) mzdisk_paths_add ( &g_system_drop.files, path );
            system_drop_set_pos ( event );
        }
    } else if ( event->type == SDL_EVENT_DROP_COMPLETE ) {
        g_system_drop.complete = true;
        /* poloha tahu patří jen k tomuto puštění; prázdné puštění (most GNOME) ji nechá dalšímu */
        if ( g_system_drop.files.count > 0 ) g_system_drop.pos_window = 0;
    }
}


/**
 * @brief Okno session pod místem, kam se soubory pustily.
 *
 * V jednom okně systému může být hlavní okno i odpojená okna ImGui nad ním,
 * rozhoduje proto pořadí oken ImGui. Ostatní okna (New Disk, Settings) propustí
 * puštění na okno session pod sebou.
 *
 * @return Session, nebo NULL.
 */
static st_MZDISK_SESSION *system_drop_session ( void )
{
    const ImGuiContext &g = *GImGui;
    for ( int i = g.Windows.Size - 1; i >= 0; i-- ) {
        const ImGuiWindow *w = g.Windows[i];
        if ( !w->WasActive || w->Hidden || w->RootWindow != w || !w->Viewport ) continue;
        if ( (SDL_WindowID) (intptr_t) w->Viewport->PlatformHandle != g_system_drop.window ) continue;
        const ImVec2 p ( w->Viewport->Pos.x + g_system_drop.x, w->Viewport->Pos.y + g_system_drop.y );
        if ( !w->Rect ().Contains ( p ) ) continue;
        for ( int k = 0; k < MZDISK_MAX_SESSIONS; k++ ) {
            st_MZDISK_SESSION *s = &g_session_mgr.sessions[k];
            if ( !s->is_open ) continue;
            char name[320];
            session_window_name ( s, name, sizeof ( name ) );
            if ( w->ID == ImHashStr ( name ) ) return s;
        }
    }
    return NULL;
}


/**
 * @brief Vyřídí puštění souborů do okna: MZF zapíše na disk (Put), ostatní zařadí k otevření.
 *
 * Put jde jen do okna s otevřeným panelem Directory, přes dnd_import_files()
 * s dotazem při existujícím jménu (CP/M do uživatele zvoleného v panelu, u All
 * do 0 jako tlačítko Put). Jinak MZF ohlásí, kam patří. Puštění pod otevřeným
 * modálem se zahodí.
 *
 * @pre Uvnitř snímku ImGui, po vykreslení oken.
 */
static void system_drop_frame ( void )
{
    if ( !g_system_drop.complete ) return;
    g_system_drop.complete = false;
    st_MZDISK_PATHS files = g_system_drop.files;
    g_system_drop.files = st_MZDISK_PATHS ();
    if ( files.count == 0 || mzdisk_dlg_modal_busy () ) {
        mzdisk_paths_clear ( &files );
        return;
    }

    st_MZDISK_SESSION *s = system_drop_session ();
    std::vector<st_DND_IMPORT_ITEM> items;
    for ( int i = 0; i < files.count; i++ ) {
        if ( mzdisk_launch_file_kind ( files.items[i] ) != MZDISK_FILE_MZF ) {
            (void) mzdisk_paths_add ( &g_open_files, files.items[i] );
            continue;
        }
        st_DND_IMPORT_ITEM it;
        memset ( &it, 0, sizeof ( it ) );
        it.kind = DND_IMPORT_MZF;
        /* delší cesta zůstane prázdná a Put ji ohlásí jako chybu; zkrácená by ukazovala na jiný soubor */
        if ( strlen ( files.items[i] ) < sizeof ( it.path ) ) snprintf ( it.path, sizeof ( it.path ), "%s", files.items[i] );
        if ( s && s->cpm_data.filter_user >= 0 ) it.cpm_user = (uint8_t) s->cpm_data.filter_user;
        items.push_back ( it );
    }
    mzdisk_paths_clear ( &files );
    g_open_prefer_id = s ? s->id : 0;

    if ( items.empty () ) return;
    const bool directory = mzdisk_session_has_media ( s )
                           && mzdisk_frame_resolve_tab_media ( s->active_tab, s->media, mzdisk_session_has_fs_panels ( s ) )
                                  == MZDISK_TAB_FS_DIR;
    if ( s ) open_show_session ( s );
    if ( !directory ) {
        report_mzf_not_image ( open_error_session ( s ), items[0].path );
        return;
    }
    char err[256] = { 0 };
    if ( dnd_import_files ( s->id, items.data (), (int) items.size (), MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) )
         != MZDSK_RES_OK ) {
        fprintf ( stderr, "Put failed: %s\n", err );
    }
}


/**
 * @brief Vzorový modál režimu snímků (en_MZDISK_SHOT_MODAL), NONE = žádný.
 *
 * Nastavuje jen volba `--shot-modal`; kreslí render_shot_modal().
 */
static int g_shot_modal = MZDISK_SHOT_MODAL_NONE;


/**
 * @brief Použije volby `--shot-select` a `--shot-detail` na model adresáře (sdílený vzor D3).
 *
 * Řádky vybírá v pořadí zadání (první obyčejným klikem, další s Ctrl),
 * takže výsledek odpovídá skutečnému výběru myší. Filtr musí být už
 * použitý (viditelnost přepočtená), protože vybrat jde jen zobrazený řádek.
 *
 * @param shot       Volby režimu snímků.
 * @param dir        Stav adresáře panelu (viditelnost po dir_update).
 * @param selected   Pole výběru panelu.
 * @param file_count Počet souborů v adresáři.
 * @return true = všechny indexy byly zobrazené řádky; false = aspoň jeden
 *         nebyl (chybová hláška na stderr, ostatní řádky se vyberou).
 * @post Při `shot->detail != -1` je `g_config.dir_detail_visible`
 *       i `dir->detail_narrow_on` podle volby (konfigurace se v režimu
 *       snímků neukládá).
 */
static bool shot_apply_dir ( const st_MZDISK_SHOT_OPTS *shot, st_PANEL_DIR_STATE *dir, bool *selected,
                             int file_count )
{
    bool ok = true;
    bool first = true;
    for ( int k = 0; k < shot->select_count; k++ ) {
        const int idx = shot->select[k];
        if ( idx < 0 || idx >= file_count || !dir->visible[idx] ) {
            fprintf ( stderr, "Error: --shot-select row %d is not a displayed row\n", idx );
            ok = false;
            continue;
        }
        panel_dir_click ( dir, selected, idx, first ? PANEL_DIR_CLICK_PLAIN : PANEL_DIR_CLICK_CTRL );
        first = false;
    }
    if ( shot->detail != -1 ) {
        g_config.dir_detail_visible = ( shot->detail == 1 );
        dir->detail_narrow_on = ( shot->detail == 1 );
    }
    return ok;
}


/**
 * @brief Log běžící defragmentace CP/M pro `--shot-busy` (koncept d3-maint.spec.md, buňka D).
 *
 * Hlášky knihovny CP/M (`mzdsk_cpm.c`, mzdsk_cpm_defrag()); poslední
 * "file 24/65" dává stavovému řádku "Defragmenting 24 / 65" (d3-busy-v2).
 */
static const char SHOT_BUSY_LOG[] =
    "Defrag: reading directory\n"
    "Defrag: read file 65/65: BOOT.COM (128 B)\n"
    "Defrag: formatting directory\n"
    "Defrag: writing files\n"
    "Defrag: wrote file 24/65: SETUP.COM\n";

/** @brief Log neúspěšné defragmentace pro `--shot-maint defrag-fail` (buňka E, 3 řádky). */
static const char SHOT_DEFRAG_FAIL_LOG[] =
    "Defrag: reading directory\n"
    "Defrag: read file 65/65: BOOT.COM (128 B)\n"
    "Defrag: formatting directory\n";

/**
 * @brief Log Check Extents pro `--shot-maint check-err` (buňka B; hypotetická data, cpmsd.dsk chyby nemá).
 *
 * Formát řádků jako panel_cpm_check_extents() (řádek na chybný soubor,
 * prázdný řádek a souhrn).
 */
static const char SHOT_CHECK_ERR_LOG[] =
    "ARC.COM (U0): read error\n"
    "SETUP.COM (U0): 1 missing extent(s)\n"
    "\n"
    "--- 65 file(s) checked, 63 OK, 2 error(s) ---\n";


/**
 * @brief Nastaví stav panelu Hexdump pro snímek: `--shot-hex edit|edit-high|edit-pending|block|cursor:N`.
 *
 * - edit: editace, bajty 0x10 až 0x12 změněné (XOR 0x5A, jen v paměti,
 *   na disk se nezapíše), kurzor na 0x12 na dolním nibblu (buňka A
 *   konceptu d5-hexdump-states).
 * - edit-high: totéž s kurzorem na horním nibblu (V02, měření obou nibblů).
 * - edit-pending: jako edit a navíc refresh_pending (disk se změnil jinde,
 *   přepočet čeká): pod lištou pruh M3 dávky D6.
 * - block: režim Block s předvolbou CP/M Blocks na CP/M disku, jinak
 *   Whole Disk, kurzor na 0x001 (buňka B).
 * - cursor:N: kurzor na bajt N (model ho ořízne na data).
 *
 * @param shot Volby režimu snímků (shot_mode.c zaručí platnou hodnotu a disk).
 * @param s    Session s načteným diskem.
 * @pre s != NULL, s->has_disk; UI vlákno před hlavní smyčkou.
 * @post Hexdump session je ve zvoleném stavu; disk ani is_dirty se nemění.
 */
static void shot_apply_hex ( const st_MZDISK_SHOT_OPTS *shot, st_MZDISK_SESSION *s )
{
    st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;
    int pos = 0;
    const bool edit_high = ( strcmp ( shot->hex, "edit-high" ) == 0 );
    const bool edit_pending = ( strcmp ( shot->hex, "edit-pending" ) == 0 );
    if ( strcmp ( shot->hex, "edit" ) == 0 || edit_high || edit_pending ) {
        panel_hexdump_enter_edit ( hd );
        if ( hd->edit_mode && hd->data_size > 0x12 ) {
            for ( int i = 0x10; i <= 0x12; i++ ) hd->data[i] = (uint8_t) ( hd->data[i] ^ 0x5A );
            hd->edit_dirty = true;
            hd->cursor_pos = 0x12;
            hd->cursor_high_nibble = edit_high;
            /* M3 D6: změna disku jinde během neuložené editace (views_frame příznak drží) */
            if ( edit_pending ) hd->refresh_pending = true;
        }
    } else if ( strcmp ( shot->hex, "block" ) == 0 ) {
        st_HEXDUMP_BLOCK_CONFIG saved = hd->block_config;
        if ( s->detect_result.type == MZDSK_FS_CPM ) panel_hexdump_preset_cpm ( hd, &s->detect_result.cpm_dpb );
        else panel_hexdump_preset_whole_disk ( hd );
        const st_HEXDUMP_BLOCK_CONFIG cfg = hd->block_config;
        hd->block_config = saved;
        (void) panel_hexdump_set_block_config ( hd, &s->disc, &cfg );
        st_HEXDUMP_NAV nav;
        memset ( &nav, 0, sizeof ( nav ) );
        nav.kind = HEXDUMP_NAV_MODE;
        nav.mode = HEXDUMP_ADDR_BLOCK;
        (void) panel_hexdump_navigate ( hd, &s->disc, &nav );
        hd->cursor_pos = 1;
    } else if ( mzdisk_shot_hex_cursor ( shot->hex, &pos ) ) {
        hd->cursor_pos = pos;
        if ( hd->data_size == 0 ) hd->cursor_pos = 0;
        else if ( hd->cursor_pos >= (int) hd->data_size ) hd->cursor_pos = (int) hd->data_size - 1;
    }
}


/**
 * @brief Otevře dotaz na ztracené údaje pro snímek (--shot-dialog dnd-loss).
 *
 * Zdrojem je Quick Disk v paměti se třemi ukázkovými soubory v pomocné
 * session; plán si z ní přečte, co potřebuje, a session se hned zavře.
 * Dotaz pak čeká v okně @p s, nic se nezapisuje.
 *
 * @param s Session s načtenou disketou (cíl).
 * @return false = dotaz nejde otevřít (chyba je na stderr).
 */
static bool shot_open_dnd_loss ( st_MZDISK_SESSION *s )
{
    static const struct {
        const char *name;       /* jméno */
        uint8_t type;           /* typ */
        uint16_t addr;          /* start i exec */
        uint8_t extra;          /* bajt 12h */
        const char *cmnt;       /* komentář */
    } files[] = {
        { "LOADER", 0x01, 0x1200, 0x01, "Sample loader" },
        { "SCREEN", 0x03, 0x8000, 0x00, "Title picture" },
        { "NOTES", 0x03, 0x2000, 0x00, "" },
    };
    const uint8_t body[256] = { 0 };
    char err[256] = "not a disk with a filesystem";
    st_MZDISK_SESSION *src = mzdisk_session_create_empty ( &g_session_mgr, false );
    if ( src ) src->qd = (st_MZDSK_QD_DOC *) calloc ( 1, sizeof ( *src->qd ) );
    bool ok = src && src->qd && mzdsk_qd_create ( src->qd, QD_FORMAT_MZQ, false ) == MZDSK_QD_OK;
    if ( src && src->qd ) src->media = MZDISK_MEDIA_QD;
    for ( const auto &f : files ) {
        st_QD_FILE_HEADER hdr;
        memset ( &hdr, 0, sizeof ( hdr ) );
        hdr.ftype = f.type;
        memset ( hdr.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( hdr.fname ) );
        memcpy ( hdr.fname, f.name, strlen ( f.name ) );
        hdr.extra[0] = f.extra;
        hdr.fsize = sizeof ( body );
        hdr.fstrt = f.addr;
        hdr.fexec = f.addr;
        memcpy ( hdr.cmnt, f.cmnt, strlen ( f.cmnt ) );
        ok = ok && mzdsk_qd_put_entry ( src->qd, &hdr, body, sizeof ( body ) ) == MZDSK_QD_OK;
    }
    if ( ok ) {
        bool sel[3] = { true, true, true };
        st_DND_FILE_PAYLOAD p;
        dnd_fill_payload_qd ( &p, src->id, src->qd->revision, 0, sel, 3 );
        ok = dnd_handle_drop ( &p, s->id, true, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) ) == MZDSK_RES_OK
             && dnd_get_loss_target_session_id () == s->id;
    }
    if ( src ) mzdisk_session_close_by_id ( &g_session_mgr, src->id );
    mzdisk_session_set_active_by_id ( &g_session_mgr, s->id );
    if ( !ok ) fprintf ( stderr, "Error: --shot-dialog dnd-loss: %s\n", err );
    return ok;
}


/**
 * @brief Otevře modál Quick Disku pro snímek (--shot-dialog qd-order, qd-put-raw, qd-block).
 *
 * qd-order: poslední soubor (nebo jediný vybraný) posunutý o místo, aby
 * bylo vidět nové a dosavadní číslo i povolené Apply. qd-put-raw: formulář
 * s ukázkovými hodnotami; soubor na disku neexistuje a nečte se. qd-block:
 * formulář Export block panelu Track nad vybraným blokem (bez výběru blok 0).
 *
 * @param shot Volby snímku.
 * @param s    Session s načteným obrazem a naplněným modelem adresáře.
 * @return false = modál nejde otevřít (chyba je na stderr); bez těchto voleb true.
 */
static bool shot_apply_qd_dialog ( const st_MZDISK_SHOT_OPTS *shot, st_MZDISK_SESSION *s )
{
    st_PANEL_QD_DATA *d = &s->qd_dir;
    if ( shot->dialog == MZDISK_SHOT_DIALOG_QD_ORDER ) {
        const bool has_row = ( panel_dir_single_selected ( &d->dir, d->selected ) >= 0 );
        if ( !panel_qd_order_open ( d ) ) {
            fprintf ( stderr, "Error: --shot-dialog qd-order needs a clean image with at least two files\n" );
            return false;
        }
        if ( !has_row ) d->dlg.order.sel = d->dlg.order.n - 1;
        if ( !panel_qd_order_move ( d, -1 ) ) (void) panel_qd_order_move ( d, 1 );
        s->active_tab = MZDISK_TAB_FS_DIR;
    } else if ( shot->dialog == MZDISK_SHOT_DIALOG_QD_PUT_RAW ) {
        st_PANEL_QD_RAW *r = &d->dlg.raw;
        memset ( r, 0, sizeof ( *r ) );
        snprintf ( r->path, sizeof ( r->path ), "%s", "C:/mz800/files/SCREEN.BIN" );
        snprintf ( r->name, sizeof ( r->name ), "%s", "SCREEN" );
        snprintf ( r->type, sizeof ( r->type ), "%s", PANEL_QD_RAW_TYPE_DEFAULT );
        snprintf ( r->start, sizeof ( r->start ), "%s", PANEL_QD_RAW_ADDR_DEFAULT );
        snprintf ( r->exec, sizeof ( r->exec ), "%s", PANEL_QD_RAW_ADDR_DEFAULT );
        r->size = 8000;
        r->open = true;
        s->active_tab = MZDISK_TAB_FS_DIR;
    } else if ( shot->dialog == MZDISK_SHOT_DIALOG_QD_BLOCK ) {
        (void) panel_qd_track_load ( &s->qd_track, s->qd );
        if ( !panel_qd_track_select ( &s->qd_track, shot->map_select >= 0 ? shot->map_select : 0 ) ) {
            fprintf ( stderr, "Error: --shot-dialog qd-block needs an image with that block\n" );
            return false;
        }
        s->qd_track.export_open = true;
        s->active_tab = MZDISK_TAB_BLOCK_MAP;
    }
    return true;
}


/**
 * @brief Nastaví stav Hexdumpu Quick Disku pro snímek (`--shot-hex` nad obrazem QD).
 *
 * - cursor:N: kurzor na offsetu souboru N a offsety stopy (jako View bytes).
 * - edit: editace kopie, 3 změněné bajty za první značkou A5h, kurzor na
 *   posledním z nich na dolním nibblu; edit-pending: navíc jiná výchozí
 *   revize, jako by se dokument mezitím změnil (pruh o dřívějším stavu).
 * - find: řádek hledání se vzorem `16 A5` a druhým nálezem.
 * - range: formulář Export range od první značky.
 * - unsaved: edit s dotazem před přepnutím na Directory.
 *
 * Dokument ani soubor se nemění.
 *
 * @param shot Volby režimu snímků (neprázdné `hex`).
 * @param s    Session s načteným obrazem Quick Disku.
 * @return false = stav pro Quick Disk neexistuje (chyba je na stderr).
 */
static bool shot_apply_qd_hex ( const st_MZDISK_SHOT_OPTS *shot, st_MZDISK_SESSION *s )
{
    st_PANEL_QD_HEX_DATA *d = &s->qd_hex;
    int pos = -1;
    if ( mzdisk_shot_hex_cursor ( shot->hex, &pos ) ) {
        panel_qd_hex_reveal ( d, s->qd, (uint32_t) pos, PANEL_QD_HEX_OFF_TRACK );
        return true;
    }
    const bool unsaved = strcmp ( shot->hex, "unsaved" ) == 0;
    const bool pending = strcmp ( shot->hex, "edit-pending" ) == 0;
    const bool edit = unsaved || pending || strcmp ( shot->hex, "edit" ) == 0;
    const bool find = strcmp ( shot->hex, "find" ) == 0;
    if ( !edit && !find && strcmp ( shot->hex, "range" ) != 0 ) {
        fprintf ( stderr, "Error: --shot-hex on a Quick Disk image accepts only edit, edit-pending, find, range, unsaved and cursor:N\n" );
        return false;
    }
    (void) panel_qd_hex_load ( d, s->qd );
    static const uint8_t mark[2] = { 0x16, 0xA5 };
    (void) panel_qd_hex_find ( d, s->qd, mark, 2, false );
    d->scroll_to_cursor = true;
    if ( find ) {
        snprintf ( d->find_buf, sizeof ( d->find_buf ), "%s", "16 A5" );
        d->find_open = true;
        (void) panel_qd_hex_find_next ( d, s->qd, false, false );
    } else if ( edit ) {
        if ( !panel_qd_hex_edit_begin ( d, s->qd ) ) return false;
        const uint32_t from = d->cursor + 4;
        for ( uint32_t i = from; i < from + 3 && i < d->file_size; i++ ) {
            (void) panel_qd_hex_edit_set_byte ( d, i, (uint8_t) ( d->edit_data[i] ^ 0x5A ) );
        }
        panel_qd_hex_set_cursor ( d, from + 2 );
        d->cursor_low_nibble = true;
        if ( pending ) d->base_revision--;
        if ( unsaved ) (void) panel_qd_hex_request ( d, PANEL_QD_HEX_PENDING_TAB, MZDISK_TAB_FS_DIR );
    } else {
        panel_qd_hex_export_show ( d );
    }
    return true;
}


/**
 * @brief Nastaví stav panelu Maintenance Quick Disku pro snímek (`--shot-maint qd-*`).
 *
 * - qd-check: Check nad dokumentem (panel_qd_maint_check()) a stavový řádek
 *   jako po kliknutí (OK, nebo "Check - N findings" jantarově).
 * - qd-convert: připravený převod a otevřený modál zprávy
 *   (panel_qd_maint_convert_prepare()); obraz bez bloků = chyba.
 * - qd-compact: čistý obraz otevřené potvrzení Compact, s nálezy modál
 *   Compact copy; nejde-li setřást, jen karta s důvodem.
 * - qd-recover: otevřený dialog Recover.
 * - qd-expert: s `--shot-map-select N` modál Fix CRC bloku N (neopravitelný
 *   blok = jen karta s důvodem), jinak modál Set count (bez bloku počtu jen
 *   karta).
 * - qd-format: otevřené potvrzení Formatu se seznamem ztrát.
 * - qd-format-ok: Format provedený jen v paměti (soubor se nezapisuje),
 *   session dirty a přenačtené panely jako po skutečném Formatu.
 *
 * @param shot Volby režimu snímků.
 * @param s    Session s načteným obrazem Quick Disku.
 * @return true = stav nastaven (nebo nic nezadáno); false = volba nepatří
 *         Quick Disku nebo se nepovedla (hláška na stderr).
 * @pre s != NULL, s->media == MZDISK_MEDIA_QD; UI vlákno před hlavní smyčkou.
 */
static bool shot_apply_qd_maint ( const st_MZDISK_SHOT_OPTS *shot, st_MZDISK_SESSION *s )
{
    st_PANEL_QD_MAINT_DATA *m = &s->qd_maint;
    switch ( shot->maint ) {
        case MZDISK_SHOT_MAINT_NONE:
            return true;
        case MZDISK_SHOT_MAINT_QD_CHECK: {
            /* stavový řádek jako po kliknutí: OK, nebo WARN s počtem nálezů */
            (void) panel_qd_maint_check ( m, s->qd );
            int count = 0;
            const int tone = panel_qd_maint_check_tone ( m, &count );
            if ( tone == PANEL_QD_MAINT_TONE_WARN ) {
                mzdisk_session_set_last_op_findings ( s, N_ ( "Check" ), count );
            } else {
                mzdisk_session_set_last_op ( s, tone == PANEL_QD_MAINT_TONE_OK ? LAST_OP_OK : LAST_OP_FAILED,
                                             N_ ( "Check" ) );
            }
            return true;
        }
        case MZDISK_SHOT_MAINT_QD_CONVERT:
            if ( panel_qd_maint_convert_prepare ( m, s->qd ) != MZDSK_QD_OK ) {
                fprintf ( stderr, "Error: --shot-maint qd-convert: the image cannot be converted\n" );
                return false;
            }
            m->conv_open = true;
            return true;
        case MZDISK_SHOT_MAINT_QD_COMPACT:
            panel_qd_maint_state_load ( m, s->qd );
            if ( m->compact_mode == PANEL_QD_MAINT_COMPACT_BLOCKED ) return true;
            if ( panel_qd_maint_compact_prepare ( m, s->qd ) != MZDSK_QD_OK ) {
                fprintf ( stderr, "Error: --shot-maint qd-compact: compact failed\n" );
                return false;
            }
            if ( m->compact_mode == PANEL_QD_MAINT_COMPACT_COPY ) m->copy_open[PANEL_QD_MAINT_COPY_COMPACT] = true;
            else m->compact_open = true;
            return true;
        case MZDISK_SHOT_MAINT_QD_RECOVER:
            if ( panel_qd_maint_recover_open ( m, s->qd ) != MZDSK_QD_OK ) {
                fprintf ( stderr, "Error: --shot-maint qd-recover: the scan failed\n" );
                return false;
            }
            return true;
        case MZDISK_SHOT_MAINT_QD_EXPERT:
            panel_qd_maint_state_load ( m, s->qd );
            if ( shot->map_select >= 0 ) {
                /* výběr bloku se jinak nastaví až po stavu údržby (chybu hlásí --shot-map-select) */
                (void) panel_qd_track_load ( &s->qd_track, s->qd );
                (void) panel_qd_track_select ( &s->qd_track, shot->map_select );
                if ( !panel_qd_maint_crc_reason ( m, &s->qd_track, s->qd ) ) {
                    m->copy_open[PANEL_QD_MAINT_COPY_FIX_CRC] =
                        panel_qd_maint_crc_prepare ( m, s->qd, (uint32_t) shot->map_select ) == MZDSK_QD_OK;
                }
            } else if ( m->has_count ) {
                (void) panel_qd_maint_count_open ( m, s->qd );
            }
            return true;
        case MZDISK_SHOT_MAINT_QD_FORMAT:
            m->format_open = true;
            return true;
        case MZDISK_SHOT_MAINT_QD_FORMAT_OK:
            if ( panel_qd_maint_format_run ( m, s->qd ) != MZDSK_QD_OK ) {
                fprintf ( stderr, "Error: --shot-maint qd-format-ok: format failed\n" );
                return false;
            }
            mzdisk_session_note_write ( s );
            mzdisk_session_reload_panels ( s );
            mzdisk_session_set_last_op ( s, LAST_OP_OK, N_ ( "Format" ) );
            return true;
        default:
            fprintf ( stderr, "Error: this --shot-maint result needs a DSK disk, not a Quick Disk image\n" );
            return false;
    }
}


/**
 * @brief Nastaví session stav údržby pro snímek: `--shot-busy` nebo `--shot-maint`.
 *
 * - busy: úloha session běží v režimu snímků (mzdisk_bg_job_begin_shot(),
 *   defragmentace se SHOT_BUSY_LOG); okno je zaneprázdněné až do konce.
 * - repair-ok (jen FSMZ), defrag-ok, defrag-fail (MZDSK_RES_DSK_ERROR
 *   + SHOT_DEFRAG_FAIL_LOG), format-ok: výsledek přes
 *   mzdisk_bg_job_set_result(); stavový řádek ho převezme
 *   mzdisk_session_poll_job() jako po skutečné operaci.
 * - check-err (jen CP/M): výsledek Check v datech panelu (2 chybné soubory,
 *   SHOT_CHECK_ERR_LOG); stavový řádek "Check Extents - 2 files with errors"
 *   (LAST_OP_WARN, jantarově) převezme panel_cpm_check_take_report() jako po
 *   skutečné kontrole.
 * - qd-* (jen Quick Disk, shot_apply_qd_maint()): na DSK disku chyba.
 *
 * @param shot Volby režimu snímků (shot_mode.c zaručí busy a maint jen s diskem a ne zároveň).
 * @param s    Session s načteným diskem.
 * @return true = stav nastaven (nebo nic nezadáno); false = výsledek nepatří FS
 *         disku (hláška na stderr).
 * @pre s != NULL, s->has_disk; UI vlákno před hlavní smyčkou.
 */
static bool shot_apply_maint ( const st_MZDISK_SHOT_OPTS *shot, st_MZDISK_SESSION *s )
{
    const en_MZDSK_FS_TYPE fs = s->detect_result.type;
    if ( shot->maint >= MZDISK_SHOT_MAINT_QD_CHECK ) {
        fprintf ( stderr, "Error: --shot-maint qd-* needs a Quick Disk image\n" );
        return false;
    }
    if ( shot->busy ) {
        mzdisk_bg_job_begin_shot ( &s->job, MZDISK_MAINT_OP_DEFRAG, SHOT_BUSY_LOG );
    }
    switch ( shot->maint ) {
        case MZDISK_SHOT_MAINT_REPAIR_OK:
            if ( fs != MZDSK_FS_FSMZ ) {
                fprintf ( stderr, "Error: --shot-maint repair-ok needs an FSMZ disk\n" );
                return false;
            }
            mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_REPAIR, MZDSK_RES_OK );
            break;
        case MZDISK_SHOT_MAINT_CHECK_ERR: {
            if ( fs != MZDSK_FS_CPM || !s->cpm_data.is_loaded ) {
                fprintf ( stderr, "Error: --shot-maint check-err needs a CP/M disk\n" );
                return false;
            }
            st_PANEL_CPM_CHECK *chk = &s->cpm_data.check;
            memset ( chk, 0, sizeof ( *chk ) );
            chk->done = true;
            chk->report_pending = true; /* stavový řádek jako po skutečné kontrole */
            chk->errors = 2;
            chk->log_len = snprintf ( chk->log, sizeof ( chk->log ), "%s", SHOT_CHECK_ERR_LOG );
            break;
        }
        case MZDISK_SHOT_MAINT_DEFRAG_OK:
            mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_DEFRAG, MZDSK_RES_OK );
            break;
        case MZDISK_SHOT_MAINT_DEFRAG_FAIL:
            mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_DEFRAG, MZDSK_RES_DSK_ERROR );
            mzdisk_bg_job_set_log ( &s->job, SHOT_DEFRAG_FAIL_LOG );
            break;
        case MZDISK_SHOT_MAINT_FORMAT_OK:
            mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
            break;
        default:
            break;
    }
    return true;
}


/**
 * @brief Nakreslí vzorový modál vrstvy dialogů pro snímek `--shot-modal`.
 *
 * Texty odpovídají konceptu `d2-modals-v2.png` (buňky A až F) a používají
 * stejné msgid jako skutečná volání vrstvy (dnešní kód a plán D2):
 * A Format File Area (CP/M), B KEYB.COM, C Save failed, D Rename,
 * E Unsaved Changes, F Delete 12 souborů, exit = E se seznamem tří disků,
 * message = ui_message_modal; attributes nekreslí nic (je to skutečný
 * formulář panelu CP/M nebo FSMZ otevřený při startu, tady se jen ustálí ztmavení).
 * Modál je otevřený od prvního snímku
 * (statický stav), klávesy režim snímků neposílá, takže zůstává otevřený
 * až do pořízení snímku.
 *
 * Vedlejší efekt: nastaví ztmavení pozadí modálu (GImGui->DimBgRatio) na
 * ustálenou hodnotu 1, aby snímek nezávisel na rychlosti snímků.
 *
 * @param modal Hodnota en_MZDISK_SHOT_MODAL; NONE nebo neznámá = nic.
 * @pre Uvnitř okna `##MainWindow` (modál stojí nad hlavním oknem), UI vlákno.
 */
static void render_shot_modal ( int modal )
{
    static bool s_open = true;
    char buf[256];

    /* ztmavení pod modálem ImGui náběhuje asi 1/6 s (DimBgRatio podle DeltaTime); snímek po
     * SHOT_CAPTURE_FRAMES snímcích by ho zachytil v náhodné fázi, proto ustálený stav hned */
    GImGui->DimBgRatio = 1.0f;

    switch ( modal ) {
        case MZDISK_SHOT_MODAL_CONFIRM: {
            st_MZDISK_DLG_CONFIRM c;
            memset ( &c, 0, sizeof ( c ) );
            c.title = _ ( "Format File Area" );
            c.text = _ ( "This will erase the entire CP/M directory. All files will become inaccessible. System tracks will be preserved." );
            c.warning = _ ( "WARNING: This operation cannot be undone!" );
            c.warning_tone = UI_FOOTER_TONE_ERROR;
            c.confirm_label = _L ( "Format" );
            c.destructive = true;
            (void) mzdisk_dlg_confirm ( "shot_confirm", &s_open, &c );
            break;
        }
        case MZDISK_SHOT_MODAL_EXISTS: {
            static bool s_apply_all = false;
            snprintf ( buf, sizeof ( buf ), _ ( "Rename keeps both files: the new one is saved as %s." ), "KEYB~2.COM" );
            (void) mzdisk_dlg_file_exists ( "shot_exists", &s_open, "KEYB.COM", buf, &s_apply_all );
            break;
        }
        case MZDISK_SHOT_MODAL_ERROR: {
            static st_MZDISK_ERROR_DIALOG s_err;
            static bool s_err_set = false;
            if ( !s_err_set ) {
                mzdisk_dlg_error_set_res ( &s_err, N_ ( "Save failed" ), "C:/mz800/disks/cpmsd.dsk",
                                           MZDSK_RES_WRITE_PROTECTED,
                                           N_ ( "The disk stays open with unsaved changes." ) );
                s_err_set = true;
            }
            (void) mzdisk_dlg_error ( "shot_error", &s_err );
            break;
        }
        case MZDISK_SHOT_MODAL_RENAME: {
            static char s_name[32] = "KEYB2.COM";
            (void) mzdisk_dlg_rename ( "shot_rename", &s_open, "KEYB.COM", _ ( "New name (NAME.EXT)" ), s_name,
                                       (int) sizeof ( s_name ), NULL );
            break;
        }
        case MZDISK_SHOT_MODAL_UNSAVED:
            snprintf ( buf, sizeof ( buf ), _ ( "Disk \"%s\" has unsaved changes." ), "cpmsd.dsk" );
            (void) mzdisk_dlg_unsaved ( "shot_unsaved", &s_open, _ ( "Unsaved Changes" ), buf, NULL, NULL, 0,
                                        _L ( "Don't Save" ), _L ( "Save" ), NULL );
            break;
        case MZDISK_SHOT_MODAL_DELETE: {
            static const char *const names[12] = { "CMT.COM", "DEFKEY.COM", "FORMAT.COM", "KEYB.COM",
                                                   "ARC.COM", "TIME.COM", "MLOAD.COM", "MSAVE.COM",
                                                   "PIP.COM", "STAT.COM", "SUBMIT.COM", "XSUB.COM" };
            static char s_items[12][96];
            const char *items[12];
            for ( int i = 0; i < 12; i++ ) {
                /* stejný msgid jako seznam modálu Delete v panelu CP/M */
                snprintf ( s_items[i], sizeof ( s_items[i] ), _ ( "%s (user %d)" ), names[i], 0 );
                items[i] = s_items[i];
            }
            snprintf ( buf, sizeof ( buf ), ngettext ( "Delete %d file?", "Delete %d files?", 12 ), 12 );
            (void) mzdisk_dlg_confirm_list ( "shot_delete", &s_open, buf, items, 12, _L ( "Delete" ) );
            break;
        }
        case MZDISK_SHOT_MODAL_EXIT: {
            static const char *const disks[3] = { "cpmsd.dsk", "basic.dsk", "mrs.dsk" };
            char err[128];
            snprintf ( err, sizeof ( err ), "%s: %s", _ ( "Save failed" ),
                       _ ( mzdisk_dlg_res_reason ( MZDSK_RES_WRITE_PROTECTED ) ) );
            const char *errors[3] = { NULL, err, NULL };
            (void) mzdisk_dlg_unsaved ( "shot_exit", &s_open, _ ( "Unsaved Changes" ),
                                        _ ( "These disks have unsaved changes:" ), disks, errors, 3,
                                        _L ( "Discard All" ), _L ( "Save All" ), NULL );
            break;
        }
        case MZDISK_SHOT_MODAL_MESSAGE: {
            /* ui_message_modal() otevírá popup bez fronty: začít kreslit, až je zásobník modálů volný */
            static bool s_msg_started = false;
            if ( !s_msg_started && s_open && !mzdisk_dlg_modal_busy () ) s_msg_started = true;
            if ( s_msg_started ) {
                (void) ui_message_modal ( "shot_message", &s_open, _ ( "Error" ),
                                          _ ( mzdisk_dlg_res_reason ( MZDSK_RES_DISK_FULL ) ) );
            }
            break;
        }
        default:
            break;
    }
}


/* ==========================================================================
 *  Hlavní vstupní bod
 * ========================================================================== */

/**
 * @brief Jednou po startu vynese hlavní okno nad spouštěcí konzoli a srovná fokus SDL.
 *
 * Spuštění z konzole na Windows nechá okno pod ní: konzole drží popředí a holé
 * SDL_RaiseWindow() ho nepřevezme, přestože vrátí úspěch. Postup je převzatý
 * ze zardozu (engine_window_raise_step(), ZAR-194 a ZAR-195, změřeno Michalem):
 * nápověda SDL_HINT_FORCE_RAISEWINDOW zapnutá jen na dobu tohoto jednoho
 * vynesení (trvale by znamenala právo brát fokus kdykoli) a hned potom,
 * když je okno v popředí systému, ale SDL o fokusu neví (SDL 3.4 zahodí
 * WM_ACTIVATE a WM_SETFOCUS, které přijdou během změny popředí), jedna
 * synchronní WM_SETFOCUS; SDL fokus vyhodnotí samo a vydá
 * SDL_EVENT_WINDOW_FOCUS_GAINED.
 *
 * @param window Hlavní okno; volá se až za SDL_GL_SwapWindow(), aby okno mělo
 *        aspoň jeden prezentovaný snímek (dřív systém vynesení nebere).
 * @param wanted Výsledek mzdisk_frame_window_raise_wanted() (režim snímků
 *        a MZDISK_NO_WINDOW_RAISE vynesení vypínají).
 *
 * @pre Hlavní vlákno, uvnitř hlavní smyčky.
 * @post Pokus proběhne nejvýš jednou za běh programu (i při selhání), za běhu
 *       si tedy okno fokus nikdy nebere. Selhání vynesení vypíše varování na
 *       stderr; srovnání fokusu informační hlášku.
 * @note Srovnání fokusu lze odstranit, až novější SDL po vynesení samo
 *       vydá SDL_EVENT_WINDOW_FOCUS_GAINED (ověřit ručním testem z konzole).
 */
static void app_window_raise_once ( SDL_Window *window, bool wanted )
{
    static bool done = false;
    if ( done ) return;
    done = true;
    if ( !wanted || window == nullptr ) return;
    SDL_ClearError ();
    (void) SDL_SetHint ( SDL_HINT_FORCE_RAISEWINDOW, "1" );
    const bool raised = SDL_RaiseWindow ( window );
    (void) SDL_SetHint ( SDL_HINT_FORCE_RAISEWINDOW, "0" );
    if ( !raised ) {
        fprintf ( stderr, "Warning: main window could not be raised above the launching console: %s\n",
                  SDL_GetError () );
        return;
    }
#ifdef _WIN32
    HWND hwnd = (HWND) SDL_GetPointerProperty ( SDL_GetWindowProperties ( window ),
                                                SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr );
    if ( hwnd != nullptr
         && mzdisk_frame_focus_resync_needed ( GetForegroundWindow () == hwnd,
                                               SDL_GetKeyboardFocus () == window ) ) {
        (void) SendMessageW ( hwnd, WM_SETFOCUS, 0, 0 );
        fprintf ( stderr, "Info: main window was raised but SDL missed the focus change; focus resynchronized.\n" );
    }
#endif
}


/**
 * @brief Přečte back buffer hlavního okna a uloží ho jako PNG.
 *
 * Řádky z glReadPixels (počátek vlevo dole) se obracejí. Při SDL starším
 * než 3.4.0 (bez SDL_SavePNG) se ukládá BMP pod zadaným názvem s varováním.
 *
 * @param[in] path Cílový soubor.
 * @param[in] w    Šířka back bufferu v pixelech.
 * @param[in] h    Výška back bufferu v pixelech.
 * @return true při úspěšném zápisu, jinak false (hláška na stderr).
 */
static bool shot_save_backbuffer ( const char *path, int w, int h )
{
    SDL_Surface *surf = SDL_CreateSurface ( w, h, SDL_PIXELFORMAT_RGBA32 );
    if ( !surf ) {
        fprintf ( stderr, "Error: SDL_CreateSurface failed: %s\n", SDL_GetError () );
        return false;
    }
    std::vector<unsigned char> buf ( (size_t) w * (size_t) h * 4 );
    glPixelStorei ( GL_PACK_ALIGNMENT, 1 );
    glReadBuffer ( GL_BACK );
    glReadPixels ( 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf.data () );
    for ( int y = 0; y < h; y++ ) {
        memcpy ( (unsigned char *) surf->pixels + (size_t) y * (size_t) surf->pitch,
                 buf.data () + (size_t) ( h - 1 - y ) * (size_t) w * 4, (size_t) w * 4 );
    }
#if SDL_VERSION_ATLEAST ( 3, 4, 0 )
    bool ok = SDL_SavePNG ( surf, path );
#else
    fprintf ( stderr, "Warning: SDL < 3.4.0, saving BMP data into '%s'\n", path );
    bool ok = SDL_SaveBMP ( surf, path );
#endif
    if ( !ok ) {
        fprintf ( stderr, "Error: cannot save screenshot '%s': %s\n", path, SDL_GetError () );
    }
    SDL_DestroySurface ( surf );
    return ok;
}


/** @brief Počet vykreslených snímků před pořízením screenshotu. */
#define SHOT_CAPTURE_FRAMES 5

/* modál vrstvy dialogů se otevírá v prvním snímku a UI_MODAL_RECENTER_FRAMES snímků
 * se vystřeďuje (automatická velikost se ustálí); snímek se pořizuje až po nich */
static_assert ( SHOT_CAPTURE_FRAMES > UI_MODAL_RECENTER_FRAMES, "shot captured before modal settles" );

/**
 * @brief Index presetu "Sharp Lemmings" v tabulce panel_create_get_presets() pro snímky create-lemmings a create-map.
 *
 * Nestandardní stopa 16 s vlastní mapou sektorů. Musí odpovídat pořadí
 * presetů v panel_create.c (Custom, MZ-BASIC, CP/M SD, CP/M HD, MRS, Lemmings).
 */
#define SHOT_CREATE_PRESET_LEMMINGS 5

static_assert ( SHOT_CREATE_PRESET_LEMMINGS < PANEL_CREATE_PRESET_COUNT, "Lemmings preset index out of range" );

/**
 * @brief Index pravidla presetu Lemmings s vlastní mapou sektorů (stopa 16, 10 sektorů) pro snímek create-map.
 *
 * Musí odpovídat s_rules_lemmings v panel_create.c (pravidla od stop 0, 1, 2, 16, 17).
 */
#define SHOT_CREATE_LEMMINGS_MAP_RULE 3

/**
 * @brief Počet pravidel okna Create pro snímek create-rules (víc než 5 = tabulka pravidel s posuvníkem).
 *
 * Lemmings má 5 pravidel, zbytek doplní panel_create_add_rule() (preset Custom).
 */
#define SHOT_CREATE_RULES_COUNT 10

static_assert ( SHOT_CREATE_RULES_COUNT <= PANEL_CREATE_MAX_RULES, "create-rules count out of range" );


/**
 * @brief Callback uvolnění (mzdisk_session_set_release_hook()): zahodí stav dialogů panelů session (`data->dlg`).
 *
 * Session ztrácí nebo mění disk (zavření, načtení disku, nové načtení
 * panelů); čekající nebo otevřené potvrzení FSMZ, CP/M, MRS, Directory a Maintenance Quick Disku této
 * session (a rozpracovaný hromadný Get) se tím zruší, aby se po recyklaci
 * slotu neotevřelo nad jiným diskem. Dialogy jiných session zůstávají
 * (každý panel má stav ve svých datech).
 *
 * @param s Session, která ztrácí nebo mění disk; nesmí být NULL.
 * @pre UI vlákno.
 */
static void release_session_panel_dialogs ( st_MZDISK_SESSION *s )
{
    panel_fsmz_dlg_release ( &s->fsmz_data );
    panel_cpm_dlg_release ( &s->cpm_data );
    panel_mrs_dlg_release ( &s->mrs_data );
    panel_qd_dlg_release ( &s->qd_dir );
    panel_qd_maint_dlg_release ( &s->qd_maint );
}


/* ==========================================================================
 *  Backend vláken úloh session (SDL3) - bg_job.c sám SDL nepoužívá
 * ========================================================================== */

/**
 * @brief Spustí pracovní vlákno úlohy přes SDL_CreateThread().
 *
 * @param entry Vstupní bod vlákna.
 * @param arg   Argument vstupního bodu (úloha).
 * @return SDL_Thread jako void *, nebo NULL, když vlákno nevzniklo.
 */
static void *bg_sdl_thread_start ( int ( *entry ) ( void * ), void *arg )
{
    return (void *) SDL_CreateThread ( entry, "mzdisk_bg", arg );
}

/**
 * @brief Počká na konec vlákna a uvolní ho (SDL_WaitThread()).
 *
 * @param thread SDL_Thread z bg_sdl_thread_start().
 */
static void bg_sdl_thread_wait ( void *thread )
{
    SDL_WaitThread ( (SDL_Thread *) thread, nullptr );
}

/**
 * @brief Vytvoří mutex (SDL_CreateMutex()).
 *
 * @return SDL_Mutex jako void *, nebo NULL při chybě.
 */
static void *bg_sdl_mutex_create ( void )
{
    return (void *) SDL_CreateMutex ();
}

/** @brief Zamkne mutex (SDL_LockMutex()). @param m SDL_Mutex. */
static void bg_sdl_mutex_lock ( void *m )
{
    SDL_LockMutex ( (SDL_Mutex *) m );
}

/**
 * @brief Odemkne mutex (SDL_UnlockMutex()).
 *
 * V sestavení se sondou UI pak pracovní vlákno volitelně zdrží (ui_probe_job_delay()), aby
 * harness stihl vyzkoušet zaneprázdněné okno.
 *
 * @param m SDL_Mutex.
 */
static void bg_sdl_mutex_unlock ( void *m )
{
    SDL_UnlockMutex ( (SDL_Mutex *) m );
#ifdef MZDSK_UI_PROBE
    ui_probe_job_delay ();
#endif
}

/** @brief Zruší mutex (SDL_DestroyMutex()). @param m SDL_Mutex. */
static void bg_sdl_mutex_destroy ( void *m )
{
    SDL_DestroyMutex ( (SDL_Mutex *) m );
}

/** @brief Backend vláken a mutexů úloh session nad SDL3 (registruje ho mzdisk_app_run()). */
static const st_MZDISK_BG_BACKEND g_bg_sdl_backend = {
    bg_sdl_thread_start,
    bg_sdl_thread_wait,
    bg_sdl_mutex_create,
    bg_sdl_mutex_lock,
    bg_sdl_mutex_unlock,
    bg_sdl_mutex_destroy,
};


/**
 * @brief Měřítko UI podle monitoru okna, bez hustoty pixelů.
 *
 * SDL_GetWindowDisplayScale() je u okna se SDL_WINDOW_HIGH_PIXEL_DENSITY součin měřítka obsahu a hustoty pixelů (Retina
 * 2,0). Rozměry UI jsou v souřadnicích okna a hustotu do nich přidá až ImGui při kreslení (DisplayFramebufferScale),
 * jinak by se UI zvětšilo dvakrát. Okno bez příznaku má hustotu 1 a hodnota se nemění.
 *
 * @param window Okno (nesmí být NULL).
 * @return Měřítko; při chybě SDL 0 (ui_scale_set_monitor() ho bere jako 1,0).
 */
static float app_monitor_scale ( SDL_Window *window )
{
    const float density = SDL_GetWindowPixelDensity ( window );
    const float scale = SDL_GetWindowDisplayScale ( window );
    return density > 0.0f ? scale / density : scale;
}


/**
 * @brief Bezpečnostní limit režimu snímků v ms od startu smyčky.
 *
 * Pokud do této doby nedojde k pořízení snímku (např. okno se nevykresluje),
 * program vypíše chybu na stderr a skončí kódem 1, aby nikdy nezůstal viset.
 */
#define SHOT_TIMEOUT_MS 20000

extern "C" int mzdisk_app_run ( int argc, char *argv[] )
{
    st_MZDISK_SHOT_OPTS shot;
    char shot_err[256];
    if ( !mzdisk_shot_parse ( argc, argv, &shot, shot_err, sizeof ( shot_err ) ) ) {
        fprintf ( stderr, "Error: %s\n", shot_err );
        return EXIT_FAILURE;
    }
    st_MZDISK_LAUNCH launch;
    mzdisk_launch_parse ( argc, argv, &launch );
    if ( launch.unknown ) fprintf ( stderr, "Warning: unknown option '%s' ignored.\n", launch.unknown );
    mzdisk_config_set_save_suppressed ( shot.enabled );
    g_shot_mode = shot.enabled;
    int shot_frames = 0;
    int shot_rc = EXIT_SUCCESS;

    mzdisk_session_manager_init ( &g_session_mgr );
    dnd_init ( &g_session_mgr );
    mzdisk_session_set_release_hook ( release_session_panel_dialogs );
    mzdisk_bg_set_backend ( &g_bg_sdl_backend );

    /* --- SDL3 inicializace --- */

    /* Linux/BSD: o ovladač x11 (XWayland) kvůli oknům mimo hlavní okno, viz x11_support.h */
    const char *requested_driver = mzdisk_video_driver_apply ( shot.video_driver );
    if ( !SDL_Init ( SDL_INIT_VIDEO ) ) {
        if ( requested_driver != nullptr ) {
            fprintf ( stderr, "Error: SDL_Init failed with --video-driver %s: %s\n", requested_driver,
                      SDL_GetError () );
        } else {
            fprintf ( stderr, "Error: SDL_Init failed: %s\n", SDL_GetError () );
        }
        return EXIT_FAILURE;
    }
    /* macOS: Cmd+W patří naší zkratce Close Disk, ne položce Close v nabídce SDL, která by hned nato
     * požádala o zavření okna, tedy u hlavního okna o konec programu (bug 2026-12-28-003) */
    (void) desktop::releaseCloseShortcut ();
    {
        const char *driver = SDL_GetCurrentVideoDriver ();
        fprintf ( stderr, "SDL video driver: %s\n", driver != nullptr ? driver : "(none)" );
    }

    if ( !shot.enabled ) {
        /* adresář nastavení (ENV, PREF, pracovní adresář) a převzetí starého mzdisk.ini; musí být
         * známý před oknem, protože podle něj se pozná běžící program */
        app_config_dir_setup ();
        if ( !mzdisk_launch_make_absolute ( &launch.files ) ) launch.new_process = true;
        if ( instance_hand_over ( &launch ) ) {
            mzdisk_paths_clear ( &launch.files );
            SDL_Quit ();
            return EXIT_SUCCESS;
        }
        g_open_files = launch.files; /* otevře je open_queue_frame() po prvním snímku */
    } else {
        mzdisk_paths_clear ( &launch.files );
    }

    SDL_GL_SetAttribute ( SDL_GL_CONTEXT_MAJOR_VERSION, 3 );
    SDL_GL_SetAttribute ( SDL_GL_CONTEXT_MINOR_VERSION, 3 );
    SDL_GL_SetAttribute ( SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE );
    SDL_GL_SetAttribute ( SDL_GL_DOUBLEBUFFER, 1 );
    SDL_GL_SetAttribute ( SDL_GL_DEPTH_SIZE, 24 );
    SDL_GL_SetAttribute ( SDL_GL_STENCIL_SIZE, 8 );

    /* Režim snímků: okno = width x height x měřítko monitoru (vynucené
     * --ui-dpi-scale, jinak měřítko primárního displeje), aby logická
     * velikost obsahu odpovídala --shot-size. */
    float shot_scale = 1.0f;
    if ( shot.enabled ) {
        shot_scale = shot.dpi_scale;
        if ( shot_scale <= 0.0f ) {
            shot_scale = SDL_GetDisplayContentScale ( SDL_GetPrimaryDisplay () );
        }
        if ( !( shot_scale >= UI_SCALE_MONITOR_MIN && shot_scale <= UI_SCALE_MONITOR_MAX ) ) shot_scale = 1.0f;
    }

    /* Velikost okna. Režim snímků viz výše. Běžný režim: výchozí logická
     * velikost krát měřítko UI z monitoru (--ui-dpi-scale, jinak content scale
     * primárního displeje), oříznutá na část jeho využitelné plochy. Obsah se
     * kreslí v měřítku displeje, velikost okna je v souřadnicích okna; pod
     * XWaylandem s měřítkem 2,0 by pevných 1280 x 800 dalo jen polovinu
     * logické velikosti. */
    int win_w = 0, win_h = 0;
    if ( shot.enabled ) {
        win_w = (int) ( shot.width * shot_scale + 0.5f );
        win_h = (int) ( shot.height * shot_scale + 0.5f );
    } else {
        const SDL_DisplayID display = SDL_GetPrimaryDisplay ();
        SDL_Rect usable = { 0, 0, 0, 0 };
        if ( !SDL_GetDisplayUsableBounds ( display, &usable ) ) usable.w = usable.h = 0;
        const float scale = ( shot.dpi_scale > 0.0f ) ? shot.dpi_scale : SDL_GetDisplayContentScale ( display );
        mzdisk_frame_initial_window_size ( MZDISK_DEFAULT_WINDOW_WIDTH, MZDISK_DEFAULT_WINDOW_HEIGHT,
                                           scale, usable.w, usable.h, &win_w, &win_h );
    }

    SDL_WindowFlags win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
#ifdef __APPLE__
    /* Retina: bez příznaku by systém obraz v poloviční hustotě zvětšil a text by byl rozmazaný. Velikost okna, poloha
     * myši i měřítko UI zůstávají v bodech (app_monitor_scale()), viewporty si příznak berou z hlavního okna. */
    win_flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    SDL_Window *window = SDL_CreateWindow (
        MZDISK_APP_NAME " v" MZDISK_VERSION,
        win_w,
        win_h,
        win_flags
    );
    if ( !window ) {
        fprintf ( stderr, "Error: SDL_CreateWindow failed: %s\n", SDL_GetError () );
        SDL_Quit ();
        return EXIT_FAILURE;
    }

    SDL_GLContext gl_context = SDL_GL_CreateContext ( window );
    if ( !gl_context ) {
        fprintf ( stderr, "Error: SDL_GL_CreateContext failed: %s\n", SDL_GetError () );
        SDL_DestroyWindow ( window );
        SDL_Quit ();
        return EXIT_FAILURE;
    }

    SDL_GL_MakeCurrent ( window, gl_context );
    SDL_GL_SetSwapInterval ( 1 );

    /* Posunout okno o malý offset - každá instance bude jinde.
     * Seed kombinuje SDL_GetTicks (hrubá milisekundová granularita)
     * s PID (nízké 16 bitů), aby rychlý spawn dvou instancí nedával
     * stejný offset (audit L-20). Výsledná poloha se omezí na využitelnou
     * plochu displeje i s rámem okna, aby velké okno nevyjelo z obrazovky. */
    if ( !shot.enabled ) {
        static unsigned seed = 0;
        if ( !seed ) {
            unsigned ticks = (unsigned) SDL_GetTicks ();
#ifdef _WIN32
            unsigned pid = (unsigned) GetCurrentProcessId ();
#else
            unsigned pid = (unsigned) getpid ();
#endif
            seed = ticks ^ ( pid << 8 ) ^ pid;
            if ( !seed ) seed = 1u; /* never 0 */
        }
        int offset_x = 30 + (int) ( seed % 120 );
        int offset_y = 30 + (int) ( ( seed * 7 ) % 80 );
        int wx = 0, wy = 0, ww = 0, wh = 0;
        SDL_GetWindowPosition ( window, &wx, &wy );
        SDL_GetWindowSize ( window, &ww, &wh );
        int b_top = 0, b_left = 0, b_bottom = 0, b_right = 0;
        if ( !SDL_GetWindowBordersSize ( window, &b_top, &b_left, &b_bottom, &b_right ) ) {
            b_top = b_left = b_bottom = b_right = 0;
        }
        SDL_Rect usable = { 0, 0, 0, 0 };
        if ( !SDL_GetDisplayUsableBounds ( SDL_GetDisplayForWindow ( window ), &usable ) ) usable.w = usable.h = 0;
        wx = mzdisk_frame_clamp_window_axis ( wx + offset_x, ww, b_left, b_right, usable.x, usable.w );
        wy = mzdisk_frame_clamp_window_axis ( wy + offset_y, wh, b_top, b_bottom, usable.y, usable.h );
        SDL_SetWindowPosition ( window, wx, wy );
    }

    /* --- Inicializace driverů a konfigurace --- */
    memory_driver_init ();
    mzdisk_config_init ( &g_config );
    /* kořen zdrojů (písma, logo, vlajky): pracovní adresář, jinak adresář programu */
    mzdisk_paths_resource_root ( SDL_GetBasePath (), g_resource_root, sizeof ( g_resource_root ) );
    /* souborové dialogy bez zapamatované složky: ne kořen disku (macOS z Finderu) */
    app_dialog_fallback_setup ( shot.enabled );
    if ( shot.enabled ) {
        /* Deterministický snímek: jen výchozí konfigurace, bez čtení
         * mzdisk.ini, bez watch a bez zápisu (viz save_and_mark).
         * Na uživatelský adresář nesahá (bez SDL_GetPrefPath a převzetí, R4). */
        app_config_dir_shot_display ();
        snprintf ( g_config.language, sizeof ( g_config.language ), "%s",
                   shot.lang[0] ? shot.lang : "en" );
        /* --shot-recent: seznam posledních souborů jen v paměti */
        for ( int i = 0; i < shot.recent_count; i++ ) {
            snprintf ( g_config.recent_files[i], sizeof ( g_config.recent_files[i] ), "%s",
                       shot.recent[i] );
        }
        g_config.recent_count = shot.recent_count;
        /* --shot-charset: kódování jmen FSMZ jen v paměti (raw jména nemění, viz shot_mode.h) */
        int shot_name_cs = -1;
        if ( shot.charset[0] != '\0'
             && mzdisk_shot_charset_lookup ( shot.charset, &shot_name_cs, NULL ) && shot_name_cs >= 0 ) {
            g_config.fsmz_name_charset = shot_name_cs;
        }
    } else {
        mzdisk_config_load ( &g_config );
        /* Watch baseline zachytí aktuální signaturu mzdisk.ini, aby
         * následné vlastní ani externí změny byly správně detekovány.
         * Plná cesta: druhá instance nad stejným adresářem nastavení
         * změnu uvidí bez ohledu na pracovní adresář. */
        mzdisk_config_watch_init ( &g_config_watch, mzdisk_config_file_path () );
        mzdisk_config_watch_mark_saved ( &g_config_watch );
        /* zápis z panelů (přímé mzdisk_config_save) nesmí vypadat jako externí změna */
        mzdisk_config_set_save_watch ( &g_config_watch );
    }
    panel_create_init ( &g_create_data, &g_config );
    panel_settings_init ( &g_settings_data );
    /* adresář nastavení k zobrazení v Settings (v režimu snímků neutrální text, R8) */
    snprintf ( g_settings_data.config_dir, sizeof ( g_settings_data.config_dir ), "%s", g_config_dir_display );
    /* každý zápis configu (i přímo z panelů) za otevřeného Settings zapíše zálohu, ne náhled */
    mzdisk_config_set_save_filter ( panel_settings_save_filter, &g_settings_data );

    /* nastavit locale podle uloženého jazyka */
    i18n_set_language ( g_config.language );

    /* --- ImGui inicializace --- */

    IMGUI_CHECKVERSION ();
    ImGui::CreateContext ();
#ifdef MZDSK_UI_PROBE
    ui_probe_init (); /* jen build gui-probe: prvky UI do JSON pro harness */
#endif

    ImGuiIO &io = ImGui::GetIO ();
    /* rozložení oken v adresáři nastavení; v režimu snímků (prázdná cesta) se nečte ani neukládá */
    io.IniFilename = ( shot.enabled || g_imgui_ini_path[0] == '\0' ) ? NULL : g_imgui_ini_path;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;  /* pro modální dialogy mimo hlavní okno */
    /* Doba dvojkliku podle systému, jinde 0,5 s jako SDL. Výchozích 0,3 s ImGui by pomalejší dvojklik systému vzalo
     * jako dva samostatné kliky (bug 2026-12-17-014). */
#ifdef _WIN32
    io.MouseDoubleClickTime = (float) GetDoubleClickTime () / 1000.0f;
#else
    io.MouseDoubleClickTime = 0.5f;
#endif
    io.MouseSingleClickDelay = io.MouseDoubleClickTime + 0.1f;      /* ImGui vyžaduje delší než doba dvojkliku */

    /* Písma uikit (Inter, JetBrains Mono, Lucide + NotoSansJP, IGFD ikony, mzglyphs).
     * Chybějící soubor aplikaci neukončí; základním písmem je pak vestavěné.
     * Adresář je "<kořen zdrojů>ui_resources/imgui" (R7); varování vypisuje skutečnou cestu. */
    {
        char res_dir[MZDISK_CONFIG_PATH_MAX];
        char font_dir[MZDISK_CONFIG_PATH_MAX];
        const bool res_ok = mzdisk_fs_path_join ( g_resource_root, "ui_resources/imgui", res_dir, sizeof ( res_dir ) ) == 0;
        /* písma leží v "<res_dir>/fonts"; když se ani to nevejde, hláška uvede res_dir */
        if ( res_ok && mzdisk_fs_path_join ( res_dir, "fonts", font_dir, sizeof ( font_dir ) ) != 0 ) {
            snprintf ( font_dir, sizeof ( font_dir ), "%s", res_dir );
        }
        if ( !ui_fonts_load ( io.Fonts, res_ok ? res_dir : NULL ) ) {
            if ( res_ok ) {
                fprintf ( stderr, "Warning: Cannot load font '%s' from '%s', using built-in font.\n",
                          UI_FONTS_BASE_FILE, font_dir );
            } else {
                /* cesta ke zdrojům se nevešla do bufferu: žádný soubor se nezkoušel */
                fprintf ( stderr, "Warning: Resource folder path is too long, using built-in font.\n" );
            }
        }
    }

    /* Téma (WindowBg je neprůhledné, viewporty mají krycí pozadí) a měřítko UI. */
    ui_theme_apply ( 1.0f );
    ui_scale_set_user_percent ( g_config.ui_scale_percent );
    float monitor_scale = shot.dpi_scale;
    if ( monitor_scale <= 0.0f ) monitor_scale = app_monitor_scale ( window );
    ui_scale_set_monitor ( monitor_scale );
    ui_scale_apply_to_imgui ();
    /* šířka Places panelu z konfigurace ("staré" px) přepočtená aktuálním měřítkem */
    places_width_set_legacy ( g_config.filebrowser_splitter_w );

    ImGui_ImplSDL3_InitForOpenGL ( window, gl_context );
    ImGui_ImplOpenGL3_Init ( "#version 330" );

    /* IGFD ikony pro typy souborů */
    {
        ImVec4 dsk_color = ImGui::ColorConvertU32ToFloat4 ( UI_COL_ACCENT_TEXT );
        ImVec4 mzf_color = ImGui::ColorConvertU32ToFloat4 ( UI_COL_ACCENT_TEXT );

        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".dsk", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".DSK", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        /* obrazy Quick Disku: stejná barva a ikona disku */
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".mzq", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".MZQ", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".qdf", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".QDF", dsk_color, ICON_MZGLYPH_FLOPPY_DISC );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".mzf", mzf_color, ICON_MZGLYPH_CASETTE );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".MZF", mzf_color, ICON_MZGLYPH_CASETTE );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".m12", mzf_color, ICON_MZGLYPH_CASETTE );
        ImGuiFileDialog::Instance ()->SetFileStyle ( IGFD_FileStyleByExtention, ".M12", mzf_color, ICON_MZGLYPH_CASETTE );
    }

    /* Prázdná primární session pro hlavní okno - uživatel tak hned vidí
     * welcome screen a File > Open / New Window funguje v hlavním menu.
     * Bez toho by se první kliknutí na New Window "ztratilo" tím, že by
     * naplnilo primární slot místo otevření detached okna. */
    st_MZDISK_SESSION *shot_session = mzdisk_session_create_empty ( &g_session_mgr, true );

    if ( shot.enabled && shot.dsk_path[0] ) {
        en_MZDSK_RES lres = shot_session ? mzdisk_session_load ( shot_session, shot.dsk_path )
                                         : MZDSK_RES_UNKNOWN_ERROR;
        if ( lres != MZDSK_RES_OK ) {
            const char *media_reason = shot_session ? mzdisk_session_media_error ( shot_session ) : NULL;
            fprintf ( stderr, "Error opening disk '%s': %s\n", shot.dsk_path,
                      media_reason ? media_reason : mzdsk_get_error ( lres ) );
            shot_rc = EXIT_FAILURE;
        } else if ( shot.tab >= 0
                    && !mzdisk_frame_tab_available_media ( shot.tab, shot_session->media,
                                                           mzdisk_session_has_fs_panels ( shot_session ) ) ) {
            fprintf ( stderr, "Error: panel is not available for this disk filesystem\n" );
            shot_rc = EXIT_FAILURE;
        } else if ( shot.hover == MZDISK_SHOT_HOVER_NAV
                    && !mzdisk_frame_tab_available_media ( shot.hover_index, shot_session->media,
                                                           mzdisk_session_has_fs_panels ( shot_session ) ) ) {
            fprintf ( stderr, "Error: --shot-hover nav panel is not available for this disk filesystem\n" );
            shot_rc = EXIT_FAILURE;
        } else if ( shot_session->media == MZDISK_MEDIA_QD ) {
            /* Quick Disk (etapa A): panel, dirty, poslední operace, najetí navigace a výběr,
               filtr a detail adresáře, stav Maintenance (--shot-maint qd-*), vybraný blok Track
               (--shot-map-select) a stav Hexdumpu (--shot-hex, shot_apply_qd_hex()); volby stavu panelů
               DSK (Attributes, user, režimy Hexdumpu, úloha, údržba DSK, Raw I/O) se odmítnou */
            if ( shot.modal == MZDISK_SHOT_MODAL_ATTRIBUTES
                 || shot.cpm_user != -2 || shot.busy
                 || shot.dialog == MZDISK_SHOT_DIALOG_RAW_GET
                 || shot.dialog == MZDISK_SHOT_DIALOG_RAW_PUT || shot.dialog == MZDISK_SHOT_DIALOG_RAW_BLOCK
                 || shot.dialog == MZDISK_SHOT_DIALOG_DND_LOSS ) {
                fprintf ( stderr, "Error: this option needs a DSK disk, not a Quick Disk image\n" );
                shot_rc = EXIT_FAILURE;
            }
            if ( shot.tab >= 0 ) shot_session->active_tab = shot.tab;
            if ( shot.dirty ) shot_session->is_dirty = true;
            if ( shot.last_op_status != LAST_OP_NONE ) {
                mzdisk_session_set_last_op ( shot_session, (en_LAST_OP_STATUS) shot.last_op_status,
                                             shot.last_op_msg );
            }
            if ( shot.hover == MZDISK_SHOT_HOVER_NAV ) mzdisk_frame_set_shot_hover_tab ( shot.hover_index );
            /* --shot-select, --shot-filter, --shot-detail: adresář Quick Disku */
            st_PANEL_QD_DATA *qdd = &shot_session->qd_dir;
            snprintf ( qdd->dir.filter, sizeof ( qdd->dir.filter ), "%s", shot.filter );
            panel_qd_dir_update ( qdd, g_config.fsmz_name_charset );
            if ( !shot_apply_dir ( &shot, &qdd->dir, qdd->selected, qdd->file_count ) ) shot_rc = EXIT_FAILURE;
            /* --shot-dialog qd-*: modály nabídky More (po výběru, aby ho Change order převzal) a Export block */
            if ( !shot_apply_qd_dialog ( &shot, shot_session ) ) shot_rc = EXIT_FAILURE;
            /* --shot-maint qd-*: stav panelu Maintenance Quick Disku */
            if ( !shot_apply_qd_maint ( &shot, shot_session ) ) shot_rc = EXIT_FAILURE;
            /* --shot-map-select N: vybraný blok N panelu Track (model se naplní hned) */
            if ( shot.map_select >= 0 ) {
                (void) panel_qd_track_load ( &shot_session->qd_track, shot_session->qd );
                if ( !panel_qd_track_select ( &shot_session->qd_track, shot.map_select ) ) {
                    fprintf ( stderr, "Error: --shot-map-select: the track has no block %d\n", shot.map_select );
                    shot_rc = EXIT_FAILURE;
                }
            }
            /* --shot-hex: stav Hexdumpu Quick Disku */
            if ( shot.hex[0] != '\0' && !shot_apply_qd_hex ( &shot, shot_session ) ) shot_rc = EXIT_FAILURE;
        } else if ( shot.dialog == MZDISK_SHOT_DIALOG_QD_ORDER || shot.dialog == MZDISK_SHOT_DIALOG_QD_PUT_RAW
                    || shot.dialog == MZDISK_SHOT_DIALOG_QD_BLOCK ) {
            fprintf ( stderr, "Error: --shot-dialog qd-order, qd-put-raw and qd-block need a Quick Disk image\n" );
            shot_rc = EXIT_FAILURE;
        } else if ( strcmp ( shot.hex, "find" ) == 0 || strcmp ( shot.hex, "range" ) == 0 || strcmp ( shot.hex, "unsaved" ) == 0 ) {
            fprintf ( stderr, "Error: --shot-hex find, range and unsaved need a Quick Disk image\n" );
            shot_rc = EXIT_FAILURE;
        } else {
            /* --shot-tab: aktivní panel načtené session */
            if ( shot.tab >= 0 ) shot_session->active_tab = shot.tab;
            /* --shot-dirty, --shot-last-op: stav session jako po úpravě
             * a operaci (shot_mode.c povoluje --shot-dirty a ok:TEXT jen
             * s --shot-open) */
            if ( shot.dirty ) shot_session->is_dirty = true;
            if ( shot.last_op_status != LAST_OP_NONE ) {
                mzdisk_session_set_last_op ( shot_session, (en_LAST_OP_STATUS) shot.last_op_status,
                                             shot.last_op_msg );
            }
            /* --shot-hover nav: vynucené najetí položky navigace */
            if ( shot.hover == MZDISK_SHOT_HOVER_NAV ) mzdisk_frame_set_shot_hover_tab ( shot.hover_index );
            /* --shot-filter, --shot-select, --shot-detail, --shot-modal attributes: stav adresáře
             * (sdílený vzor D3) CP/M, FSMZ a MRS; --shot-user jen CP/M, attributes jen CP/M a FSMZ */
            const en_MZDSK_FS_TYPE shot_fs = shot_session->detect_result.type;
            if ( shot.cpm_user != -2 && shot_fs != MZDSK_FS_CPM ) {
                fprintf ( stderr, "Error: --shot-user needs a CP/M disk\n" );
                shot_rc = EXIT_FAILURE;
            }
            if ( shot_fs == MZDSK_FS_CPM && shot_session->cpm_data.is_loaded ) {
                st_PANEL_CPM_DATA *cd = &shot_session->cpm_data;
                snprintf ( cd->dir.filter, sizeof ( cd->dir.filter ), "%s", shot.filter );
                if ( shot.cpm_user != -2 ) cd->filter_user = shot.cpm_user;
                panel_cpm_dir_update ( cd );
                if ( !shot_apply_dir ( &shot, &cd->dir, cd->selected, cd->file_count ) ) shot_rc = EXIT_FAILURE;
                if ( shot.modal == MZDISK_SHOT_MODAL_ATTRIBUTES ) {
                    memset ( &cd->dlg.attr, 0, sizeof ( cd->dlg.attr ) );
                    cd->dlg.attr.user = -1;
                    cd->dlg.attr.ro = PANEL_DIR_TRI_KEEP;
                    cd->dlg.attr.sys = PANEL_DIR_TRI_KEEP;
                    cd->dlg.attr.arc = PANEL_DIR_TRI_KEEP;
                    cd->dlg.attr.open = true;
                }
            } else if ( shot_fs == MZDSK_FS_FSMZ && shot_session->fsmz_data.is_loaded ) {
                st_PANEL_FSMZ_DATA *fd = &shot_session->fsmz_data;
                snprintf ( fd->dir.filter, sizeof ( fd->dir.filter ), "%s", shot.filter );
                panel_fsmz_dir_update ( fd, g_config.fsmz_name_charset );
                if ( !shot_apply_dir ( &shot, &fd->dir, fd->selected, fd->file_count ) ) shot_rc = EXIT_FAILURE;
                if ( shot.modal == MZDISK_SHOT_MODAL_ATTRIBUTES ) {
                    fd->dlg.attr_locked = PANEL_DIR_TRI_KEEP;
                    fd->dlg.attr_open = true;
                }
            } else if ( shot_fs == MZDSK_FS_MRS && shot_session->mrs_data.is_loaded ) {
                st_PANEL_MRS_DATA *md = &shot_session->mrs_data;
                snprintf ( md->dir.filter, sizeof ( md->dir.filter ), "%s", shot.filter );
                panel_mrs_dir_update ( md );
                if ( !shot_apply_dir ( &shot, &md->dir, md->selected, md->file_count ) ) shot_rc = EXIT_FAILURE;
                if ( shot.modal == MZDISK_SHOT_MODAL_ATTRIBUTES ) {
                    fprintf ( stderr, "Error: --shot-modal attributes needs a CP/M or FSMZ disk\n" );
                    shot_rc = EXIT_FAILURE;
                }
            } else if ( shot.select_count > 0 || shot.filter[0] || shot.modal == MZDISK_SHOT_MODAL_ATTRIBUTES ) {
                fprintf ( stderr, "Error: --shot-select, --shot-filter and --shot-modal attributes "
                                  "need a CP/M, FSMZ or MRS disk\n" );
                shot_rc = EXIT_FAILURE;
            }
            /* --shot-map-select: vybraný soubor Block Map podle bloku mřížky (koncept d4-map-v2);
               jako klik do mřížky požádá FILES o posun na vybraný řádek (scroll_files, R01) */
            if ( shot.map_select >= 0 ) {
                if ( panel_map_select_block ( &shot_session->map_data, shot.map_select ) ) {
                    shot_session->map_data.scroll_files = true;
                } else {
                    fprintf ( stderr, "Error: --shot-map-select block %d does not belong to a file\n", shot.map_select );
                    shot_rc = EXIT_FAILURE;
                }
            }
            /* --shot-charset: kódování ASCII sloupce Hexdumpu (jména už nastavila konfigurace) */
            int shot_hex_cs = HEXDUMP_CHARSET_RAW;
            if ( shot.charset[0] != '\0' && mzdisk_shot_charset_lookup ( shot.charset, NULL, &shot_hex_cs ) ) {
                shot_session->hexdump_data.charset = (en_HEXDUMP_CHARSET) shot_hex_cs;
            }
            /* --shot-hex: stav Hexdumpu (koncepty d5-hexdump-v2, d5-hexdump-states) */
            if ( shot.hex[0] != '\0' ) shot_apply_hex ( &shot, shot_session );
            /* --shot-busy, --shot-maint: úloha a výsledek údržby (koncepty d3-busy-v2, d3-maint-v2) */
            if ( !shot_apply_maint ( &shot, shot_session ) ) shot_rc = EXIT_FAILURE;
        }
    } else if ( shot.enabled && shot.tab >= 0 ) {
        fprintf ( stderr, "Error: --shot-tab requires --shot-open\n" );
        shot_rc = EXIT_FAILURE;
    } else if ( shot.enabled && shot.last_op_status != LAST_OP_NONE && shot_session ) {
        /* --shot-last-op failed:TEXT bez disku: okno po neúspěšném otevření
         * (shot_mode.c bez --shot-open připustí jen LAST_OP_FAILED) */
        mzdisk_session_set_last_op ( shot_session, (en_LAST_OP_STATUS) shot.last_op_status,
                                     shot.last_op_msg );
    }

    /* --shot-hover recent: vynucené najetí řádku RECENT; řádek musí být
     * mezi zobrazenými (prázdný stav jich kreslí nejvýš
     * mzdisk_frame_recent_rows()) */
    if ( shot.enabled && shot.hover == MZDISK_SHOT_HOVER_RECENT ) {
        if ( shot.hover_index >= mzdisk_frame_recent_rows ( g_config.recent_count ) ) {
            fprintf ( stderr, "Error: --shot-hover recent:%d is not a displayed row\n",
                      shot.hover_index + 1 );
            shot_rc = EXIT_FAILURE;
        } else {
            g_shot_hover_recent = shot.hover_index;
        }
    }

    /* --shot-dialog: modální okno se otevře hned v prvním snímku */
    if ( shot.enabled ) {
        switch ( shot.dialog ) {
            case MZDISK_SHOT_DIALOG_SETTINGS:
                panel_settings_begin_edit ( &g_settings_data, &g_config );
                break;
            case MZDISK_SHOT_DIALOG_CREATE:
                panel_create_init ( &g_create_data, &g_config );
                g_create_data.is_open = true;
                break;
            case MZDISK_SHOT_DIALOG_ABOUT:
                g_show_about = true;
                break;
            case MZDISK_SHOT_DIALOG_CREATE_QD:
            case MZDISK_SHOT_DIALOG_CREATE_QD_BLANK:
                /* médium Quick Disk: výchozí QDF naformátovaný, create-qd-blank MZQ Blank s větou o formátu */
                panel_create_init ( &g_create_data, &g_config );
                panel_create_set_medium ( &g_create_data, PANEL_CREATE_MEDIUM_QD );
                if ( shot.dialog == MZDISK_SHOT_DIALOG_CREATE_QD_BLANK ) {
                    g_create_data.qd_format = QD_FORMAT_MZQ;
                    g_create_data.qd_blank = true;
                }
                g_create_data.is_open = true;
                break;
            case MZDISK_SHOT_DIALOG_SHORTCUTS:
                g_show_shortcuts = true;
                break;
            case MZDISK_SHOT_DIALOG_DND_LOSS:
                if ( shot_session && shot_session->has_disk && !shot_open_dnd_loss ( shot_session ) ) shot_rc = EXIT_FAILURE;
                break;
            case MZDISK_SHOT_DIALOG_FILE_CHANGED:
                /* jen stav dotazu: soubor se nemění ani neukládá; s větou o jiném okně (nejvyšší podoba) */
                if ( shot_session ) {
                    shot_session->is_dirty = true;
                    shot_session->save_ask = MZDISK_SAVE_ASK_SAVE;
                    shot_session->save_ask_elsewhere = true;
                }
                break;
            case MZDISK_SHOT_DIALOG_HELP_MENU:
                g_shot_help_menu = true;
                break;
            case MZDISK_SHOT_DIALOG_CREATE_LEMMINGS:
            case MZDISK_SHOT_DIALOG_CREATE_MAP:
            case MZDISK_SHOT_DIALOG_CREATE_RULES:
                /* preset Lemmings: nestandardní stopa 16 s vlastní mapou sektorů;
                 * create-map navíc otevře modál Custom Sector Map pravidla stopy 16,
                 * create-rules doplní pravidla nad 5 (posuvník tabulky pravidel) */
                panel_create_init ( &g_create_data, &g_config );
                panel_create_load_preset ( &g_create_data, SHOT_CREATE_PRESET_LEMMINGS );
                g_create_data.is_open = true;
                if ( shot.dialog == MZDISK_SHOT_DIALOG_CREATE_MAP ) {
                    panel_create_open_map ( &g_create_data, SHOT_CREATE_LEMMINGS_MAP_RULE );
                }
                if ( shot.dialog == MZDISK_SHOT_DIALOG_CREATE_RULES ) {
                    while ( g_create_data.count_rules < SHOT_CREATE_RULES_COUNT ) {
                        if ( !panel_create_add_rule ( &g_create_data ) ) break;
                    }
                }
                break;
            case MZDISK_SHOT_DIALOG_RAW_GET:
            case MZDISK_SHOT_DIALOG_RAW_PUT:
            case MZDISK_SHOT_DIALOG_RAW_BLOCK:
                /* shot_mode.c povolí raw-* jen s --shot-open; disk se načetl výše
                 * (při chybě načtení se smyčka nespustí) */
                if ( shot_session && shot_session->has_disk ) {
                    /* block_config po panel_hexdump_init(): počátek 0/1, 1 sektor na blok,
                     * pořadí podle ID - platná konfigurace pro celý disk */
                    if ( shot.dialog == MZDISK_SHOT_DIALOG_RAW_BLOCK ) {
                        shot_session->hexdump_data.addr_mode = HEXDUMP_ADDR_BLOCK;
                    }
                    panel_raw_io_open_from_hexdump ( &shot_session->raw_io_data, &shot_session->hexdump_data,
                                                     shot.dialog == MZDISK_SHOT_DIALOG_RAW_PUT ? RAW_IO_ACTION_PUT
                                                                                               : RAW_IO_ACTION_GET );
                    snprintf ( shot_session->raw_io_data.filepath, sizeof ( shot_session->raw_io_data.filepath ),
                               "%s", "C:/mz800/export/track01.bin" );
                }
                break;
            default:
                break;
        }
        /* --shot-modal: vzorový modál vrstvy dialogů na konci ##MainWindow */
        g_shot_modal = shot.modal;
    }

    /* --- Hlavní smyčka --- */

    bool running = ( shot_rc == EXIT_SUCCESS );
    const Uint64 shot_start_ms = SDL_GetTicks ();
    /* vynesení okna nad konzoli po prvním snímku (ne v režimu snímků ani s MZDISK_NO_WINDOW_RAISE) */
    const bool raise_wanted = mzdisk_frame_window_raise_wanted ( shot.enabled, SDL_getenv ( "MZDISK_NO_WINDOW_RAISE" ) );

    g_open_raise = raise_wanted;

    while ( running ) {

        if ( shot.enabled && SDL_GetTicks () - shot_start_ms > SHOT_TIMEOUT_MS ) {
            fprintf ( stderr, "Error: screenshot not captured within %d ms, giving up\n",
                      SHOT_TIMEOUT_MS );
            shot_rc = EXIT_FAILURE;
            break;
        }

        SDL_Event event;
        while ( SDL_PollEvent ( &event ) ) {
            mzdisk_x11_key_up_fix_event ( &event, window );
            mzdisk_x11_key_mods_fix_event ( &event );
            ImGui_ImplSDL3_ProcessEvent ( &event );
            mzdisk_x11_mouse_fix_event ( &event );
            system_drop_event ( &event );
            if ( event.type == SDL_EVENT_QUIT )
                request_exit ( &running );
            if ( event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
                 && event.window.windowID == SDL_GetWindowID ( window ) )
                request_exit ( &running );
            /* Změna měřítka displeje hlavního okna (Windows, přesun na jiný
             * monitor); při vynuceném --ui-dpi-scale se ignoruje. */
            if ( event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED
                 && event.window.windowID == SDL_GetWindowID ( window )
                 && shot.dpi_scale <= 0.0f ) {
                ui_scale_set_monitor ( app_monitor_scale ( window ) );
                apply_ui_scale_keep_places ();
            }
        }

        /* zprávy dalších spuštění programu (na Windows už je doručil SDL_PollEvent() výše); minimalizované hlavní okno se obnoví */
        mzdisk_instance_poll ( g_instance );
        if ( g_open_wake ) {
            g_open_wake = false;
            if ( SDL_GetWindowFlags ( window ) & SDL_WINDOW_MINIMIZED ) SDL_RestoreWindow ( window );
        }

        /* Minimalizované hlavní okno snímek nevynechá: kreslí se v něm i odpojená okna, přebírají úlohy a otevírají
         * dotazy při ukončení (bug 2026-12-19-005). Režim snímků minimalizaci ignoruje. */
        const bool main_minimized = !shot.enabled && ( SDL_GetWindowFlags ( window ) & SDL_WINDOW_MINIMIZED );

        /* Poll externí změny mzdisk.ini (jiná instance GUI zapsala
         * config). Throttlováno interně na ~2 Hz. Při detekci se načte
         * nový config, diff proti stávajícímu g_config a apply (jazyk, měřítko UI,
         * last_create_dir). Za otevřeného okna Settings jdou pole okna do
         * jeho zálohy a náhled zůstává (panel_settings_merge_external). */
        if ( !shot.enabled && mzdisk_config_watch_poll ( &g_config_watch, SDL_GetTicks () ) ) {
            st_MZDISK_CONFIG new_cfg;
            mzdisk_config_init ( &new_cfg );
            if ( mzdisk_config_load ( &new_cfg ) ) {
                panel_settings_merge_external ( &g_settings_data, &g_config, &new_cfg, &new_cfg );
                apply_external_config_change ( &g_config, &new_cfg );
                g_config = new_cfg;
            }
        }

        /* Záložky, Recent a rozbalení skupin Places souborového dialogu: výsledek OK do Recent,
         * úprava uživatele v IGFD do g_config (uložit hned), změna g_config zvenku (jiná
         * instance výše, Reset Settings) do IGFD. Mimo Display(), proto před NewFrame. */
        if ( mzdisk_places_frame ( &g_config ) ) save_and_mark ();

        ImGui_ImplOpenGL3_NewFrame ();
        ImGui_ImplSDL3_NewFrame ();
        /* X11: poloha myši a puštění tlačítek z globálního stavu, dokud je tlačítko stisknuté
         * (jinak se tah okna ImGui zasekne, když kurzor vyjede z okna) */
        mzdisk_x11_mouse_fix_new_frame ( window );
        /* X11: okno, které správce oken posunul jinam, než ImGui chtěla, bez události přesunu */
        mzdisk_x11_viewport_pos_fix_new_frame ();
        ImGui::NewFrame ();
        /* hlavní okno aktivované titulkem nebo Alt+Tab nesmí zůstat bez fokusu ImGui (bug 2026-12-18-005) */
        mzdisk_dlg_main_focus_new_frame ( "##MainWindow" );
        float frame_font_size = ImGui::GetFontSize (); /* uvnitř snímku, pro diagnostiku v režimu snímku */

        /* globální klávesové zkratky */
        process_shortcuts ( &running );

        /* DnD dotaz, jehož cílové okno mezitím zaniklo, by nikdo nenakreslil: getter ho zruší */
        (void) dnd_get_ask_target_session_id ();
        (void) dnd_get_loss_target_session_id ();

        /* --- Fullscreen okno přes celý viewport --- */

        ImGuiViewport *vp = ImGui::GetMainViewport ();
        ImGui::SetNextWindowPos ( vp->WorkPos );
        ImGui::SetNextWindowSize ( vp->WorkSize );

        ImGuiWindowFlags wflags = ImGuiWindowFlags_NoTitleBar
                                | ImGuiWindowFlags_NoResize
                                | ImGuiWindowFlags_NoMove
                                | ImGuiWindowFlags_NoCollapse
                                | ImGuiWindowFlags_NoBringToFrontOnFocus
                                | ImGuiWindowFlags_NoScrollbar
                                | ImGuiWindowFlags_NoScrollWithMouse
                                | ImGuiWindowFlags_MenuBar;

        ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( 7 ), 0 ) );
        ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( 0, 0 ) );
        ImGui::Begin ( "##MainWindow", nullptr, wflags );

        /* Hlavní okno patří primární session (nebo NULL pokud žádná). */
        st_MZDISK_SESSION *main_owner = mzdisk_session_get_primary ( &g_session_mgr );

        /* Focus tracking jako u odpojených oken (render_session_window()): fokus hlavního
           okna nebo jeho dětí (i popupu z něj otevřeného) přepne cíl globálních zkratek na primární
           session. Bez toho zůstal active_id po práci v odpojeném okně na něm a Ctrl+W/S/O v hlavním
           okně zavřely nebo uložily jiný disk (bug 2026-12-14-007). */
        if ( main_owner && ImGui::IsWindowFocused ( ImGuiFocusedFlags_RootAndChildWindows ) ) {
            g_session_mgr.active_id = main_owner->id;
        }

        /* Aktualizovat SDL titulek hlavního OS okna - reflektuje stav disku. */
        {
            char wt[280];
            mzdisk_session_format_window_title ( main_owner, wt, sizeof ( wt ) );
            /* SDL_SetWindowTitle je volné - nastavuje jen pokud se liší. */
            static char last_wt[280] = "";
            if ( strcmp ( wt, last_wt ) != 0 ) {
                SDL_SetWindowTitle ( window, wt );
                strncpy ( last_wt, wt, sizeof ( last_wt ) - 1 );
                last_wt[sizeof ( last_wt ) - 1] = '\0';
            }
        }

        /* menubar, lišta, tělo a stavový řádek primární session (main_owner) */
        render_session_frame ( main_owner, &running );

        ImGui::PopStyleVar ( 2 ); /* WindowPadding + ItemSpacing z Begin */

        /* Settings okno (nemodální): kreslí se uvnitř ##MainWindow, aby se umístilo nad hlavním
         * oknem; změny se zobrazují jako náhled, Save je uloží, Cancel / Esc / křížek vrátí jen
         * pole okna (panel_settings_cancel) */
        panel_settings_render ( &g_settings_data, &g_config );
        if ( !g_settings_data.is_open ) settings_return_focus ();

        /* Create New Disk bez cílové session (nebo zavřené, kvůli detekci příštího otevření)
         * v ##MainWindow; s cílem ho kreslí render_session_frame() cíle */
        if ( !g_create_data.is_open || create_window_host () == NULL ) {
            panel_create_render ( &g_create_data, &g_config, create_check_target );
        }

        /* globální modály nad hlavním oknem: neuložené změny při ukončení,
         * ukončení během defragmentace, About, Keyboard Shortcuts */
        mzdisk_save_flow_exit_modal ( &g_save_flow, &running );
        render_exit_busy_modal ();
        render_about_modal ();
        render_shortcuts_modal ();

        /* režim snímků: vzorový modál nad hlavním oknem (--shot-modal) */
        if ( g_shot_modal != MZDISK_SHOT_MODAL_NONE ) render_shot_modal ( g_shot_modal );

        ImGui::End (); /* ##MainWindow */

        /* detached session okna - každá neprimární otevřená session má
         * vlastní ImGui okno s plným UI shell (menubar/toolbar/content/
         * statusbar). Multi-viewport je spawn-ne jako OS okna. */
        render_detached_session_windows ( &running );

        /* file dialog */
        process_file_dialog ();

        /* soubory puštěné do okna, z příkazové řádky a od dalších spuštění programu */
        system_drop_frame ();
        open_queue_frame ();

        /* Zpracovat change flags (preview refresh) - spouští se jak při
         * interaktivní úpravě uvnitř dialogu, tak při Cancel restore. */
        if ( g_settings_data.ui_scale_changed ) {
            ui_scale_set_user_percent ( g_config.ui_scale_percent );
            apply_ui_scale_keep_places ();
            g_settings_data.ui_scale_changed = false;
        }
        if ( g_settings_data.lang_changed ) {
            i18n_set_language ( g_config.language );
            g_settings_data.lang_changed = false;
        }
        /* Save uloží config do INI + oznámí přes file watch. */
        if ( g_settings_data.save_requested ) {
            save_and_mark ();
            g_settings_data.save_requested = false;
        }
        /* Settings Folder > Open Folder: adresář nastavení ve správci souborů
         * (v režimu snímků nic, R8); výsledek jako hláška pod tlačítky (R5) */
        if ( g_settings_data.open_folder_requested ) {
            g_settings_data.open_folder_requested = false;
            if ( !shot.enabled ) {
                static char s_folder_uri[MZDISK_CONFIG_PATH_MAX * 3 + 16];
                const bool opened = mzdisk_paths_file_uri ( g_settings_data.config_dir, s_folder_uri,
                                                            sizeof ( s_folder_uri ) ) == 0
                                    && SDL_OpenURL ( s_folder_uri );
                g_settings_data.folder_msg = opened ? PANEL_SETTINGS_FOLDER_MSG_NONE
                                                    : PANEL_SETTINGS_FOLDER_MSG_OPEN_FAILED;
            }
        }
        /* Settings Folder > Reset Settings: až po aplikaci jazyka a měřítka výše.
         * Config v paměti už je resetovaný (panel_settings_apply_reset), zde se
         * uloží (za otevřeného okna přes filtr se zálohou = reset, R6), smaže se
         * mzdisk-imgui.ini a ImGui rozložení oken už neuloží, takže po restartu
         * je výchozí. V režimu snímků zápis potlačený a g_imgui_ini_path prázdná:
         * nic se nezapíše ani nesmaže (R8). Neúspěch uložení nechá v paměti reset.
         * mzdisk_fs_remove() vrací -1 i pro neexistující soubor, proto selhání
         * smazání = -1 a soubor dál existuje; hláška podle panel_settings_reset_msg(). */
        if ( g_settings_data.reset_requested ) {
            g_settings_data.reset_requested = false;
            /* šířka Places se při ukončení zapisuje zpět z IGFD: vrátit i ji */
            places_width_set_legacy ( g_config.filebrowser_splitter_w );
            const bool saved = mzdisk_config_save ( &g_config );
            if ( saved ) mzdisk_config_watch_mark_saved ( &g_config_watch );
            bool layout_ok = true;
            if ( g_imgui_ini_path[0] != '\0' ) {
                layout_ok = !( mzdisk_fs_remove ( g_imgui_ini_path ) != 0 && mzdisk_fs_is_file ( g_imgui_ini_path ) );
            }
            g_settings_data.folder_msg = panel_settings_reset_msg ( saved, layout_ok );
            ImGui::GetIO ().IniFilename = NULL;
        }

        /* Auto-open po vytvoření nového disku - cíl je session, ze které byla
         * akce vyvolána (g_create_target_id). Pokud target neexistuje nebo
         * byl mezitím zavřen, otevře se do primární (nebo nové) session.
         * Zaneprázdněný cíl (běží defragmentace) disk nevymění: nový disk
         * se otevře v novém okně (na limitu oken chybový modál cíle). */
        if ( g_create_data.created ) {
            g_create_data.created = false;
            g_create_data.is_open = false;
            /* totéž okno bere jako "vlastní" kontrola cíle (create_check_target()) */
            st_MZDISK_SESSION *target = mzdisk_session_new_disk_window ( &g_session_mgr, g_create_target_id );
            if ( !target ) {
                st_MZDISK_SESSION *busy_target = mzdisk_session_get_by_id ( &g_session_mgr, g_create_target_id );
                if ( !busy_target ) busy_target = mzdisk_session_get_primary ( &g_session_mgr );
                /* cíl defragmentuje (disk nejde vyměnit): nový disk do nového okna;
                 * bez jakéhokoli okna vznikne nová primární session */
                target = mzdisk_session_create_empty ( &g_session_mgr, busy_target == NULL );
                if ( !target && busy_target ) report_window_limit ( busy_target );
            }
            g_create_target_id = 0;
            if ( target ) {
                /* prázdný Quick Disk (Blank) se otevře na Track jako každý QD bez platného výpisu
                 * (rozhodnutí R-J, design.md; volbu panelu dělá načtení session) */
                open_disk_in_session ( target, g_create_data.created_filepath );
            }
            /* Uložit last_create_dir do configu */
            strncpy ( g_config.last_create_dir, g_create_data.directory,
                      sizeof ( g_config.last_create_dir ) - 1 );
            g_config.last_create_dir[sizeof ( g_config.last_create_dir ) - 1] = '\0';
            save_and_mark ();
        }

        /* Úlohy session (defragmentace): převzít skončené a ohlásit výsledek
         * i u session, jejíž panel Maintenance se právě nekreslí. Po
         * "Exit When Done" zopakovat ukončení, až žádná úloha neběží a žádné okno
         * nečeká na odpověď na dotaz (volba by se jinak ztratila). */
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
            if ( g_session_mgr.sessions[i].is_open ) {
                (void) mzdisk_session_poll_job ( &g_session_mgr.sessions[i] );
            }
        }
        /* #41 Hexdumpu uvolnil ukončení (bug 2026-12-13-002): další okno s editací, #3 nebo konec */
        if ( g_exit_retry ) {
            g_exit_retry = false;
            request_exit ( &running );
        }
        if ( g_exit_when_idle && !mzdisk_session_exit_must_wait ( &g_session_mgr ) ) {
            g_exit_when_idle = false;
            request_exit ( &running );
        }

        reveal_minimized_modal ();

        /* --- OpenGL rendering --- */

        ImGui::Render ();
        /* textový vstup SDL pro editaci ASCII sloupce Hexdumpu (AltGr, bug 2026-12-10-002) */
        if ( !g_shot_mode ) text_input_sync ();
        glViewport ( 0, 0, (int) ( io.DisplaySize.x * io.DisplayFramebufferScale.x ),
                     (int) ( io.DisplaySize.y * io.DisplayFramebufferScale.y ) );
        {
            const ImVec4 clear = ImGui::ColorConvertU32ToFloat4 ( UI_COL_PANEL );
            glClearColor ( clear.x, clear.y, clear.z, 1.0f );
        }
        glClear ( GL_COLOR_BUFFER_BIT );
        ImGui_ImplOpenGL3_RenderDrawData ( ImGui::GetDrawData () );

        /* multi-viewport: renderování oken mimo hlavní okno (file dialog, atd.) */
        if ( io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable ) {
            SDL_GLContext backup_context = SDL_GL_GetCurrentContext ();
            SDL_Window *backup_window = SDL_GL_GetCurrentWindow ();
            ImGui::UpdatePlatformWindows ();
            ImGui::RenderPlatformWindowsDefault ();
            SDL_GL_MakeCurrent ( backup_window, backup_context );
        }
#ifdef MZDSK_UI_PROBE
        ui_probe_frame_end (); /* po UpdatePlatformWindows: aktuální poloha a HWND viewportů */
#endif

        /* Snímek: po několika vykreslených snímcích (ustálení layoutu,
         * výběr záložky) přečíst back buffer před výměnou bufferů.
         * Okno Create se ukazuje až po ustálení výšky (skryté snímky
         * před tím se nepočítají) a modál mapy se otevírá v jeho prvním
         * viditelném snímku; snímek proto čeká SHOT_CAPTURE_FRAMES
         * viditelných snímků okna Create. Ostatní snímky to nezdrží. */
        const bool shot_create_ready = !g_create_data.is_open
                                       || g_create_data.settle.visible_frames >= SHOT_CAPTURE_FRAMES;
        if ( shot.enabled && ++shot_frames >= SHOT_CAPTURE_FRAMES && shot_create_ready ) {
            int pw = 0, ph = 0;
            SDL_GetWindowSizeInPixels ( window, &pw, &ph );
            /* diagnostika měřítka: velikost základního písma a měřítko UI */
            fprintf ( stderr, "shot: font size %.1f px, ui scale %.2f\n",
                      frame_font_size, ui_scale_get () );
            if ( !shot_save_backbuffer ( shot.out_path, pw, ph ) ) {
                shot_rc = EXIT_FAILURE;
            }
            running = false;
        }

        if ( main_minimized ) {
            /* výměna bufferů minimalizovaného okna podle systému nečeká, nebo naopak blokuje: tempo dá pauza */
            SDL_Delay ( mzdisk_frame_minimized_delay_ms ( true, other_window_visible () ) );
        } else {
            SDL_GL_SwapWindow ( window );
            /* jednorázové vynesení nad spouštěcí konzoli až po prvním prezentovaném snímku */
            app_window_raise_once ( window, raise_wanted );
        }
    }

    /* --- Úklid --- */

    mzdisk_instance_close ( g_instance ); /* další spuštění už dostane vlastní proces */
    g_instance = NULL;
    for ( int i = 0; !shot.enabled && i < g_open_files.count; i++ ) {
        fprintf ( stderr, "Warning: '%s' was not opened, mzdisk is exiting.\n", g_open_files.items[i] );
    }
    mzdisk_paths_clear ( &g_open_files );
    mzdisk_paths_clear ( &g_system_drop.files );

    g_config.filebrowser_splitter_w = places_width_legacy ();
    /* ukončení s otevřeným Settings = Cancel: náhled se neukládá */
    if ( g_settings_data.is_open ) panel_settings_cancel ( &g_settings_data, &g_config );
    save_and_mark ();
    mzdisk_session_close_all ( &g_session_mgr );

    /* uvolnění textury loga */
    mzdisk_texture_free ( g_logo_texture );

    /* uvolnění textur vlajek v panel_settings (audit M-33) */
    panel_settings_shutdown ();

    ImGui_ImplOpenGL3_Shutdown ();
    ImGui_ImplSDL3_Shutdown ();
    ImGui::DestroyContext ();

    SDL_GL_DestroyContext ( gl_context );
    SDL_DestroyWindow ( window );
    SDL_Quit ();

    return shot_rc;
}
