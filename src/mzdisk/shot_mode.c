/**
 * @file shot_mode.c
 * @brief Implementace parseru voleb režimu deterministických snímků GUI.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shot_mode.h"
#include "config.h"
#include "disk_session.h"
#include "panels/panel_dir.h"
#include "panels/panel_hexdump.h"


_Static_assert ( MZDISK_SHOT_LAST_OP_MSG_MAX == sizeof ( ( (st_MZDISK_SESSION *) 0 )->last_op_msg ),
                 "MZDISK_SHOT_LAST_OP_MSG_MAX != sizeof st_MZDISK_SESSION::last_op_msg" );

/* filtr ze snímku se kopíruje do modelu adresáře beze ztráty; indexy výběru se vejdou do modelu */
_Static_assert ( MZDISK_SHOT_FILTER_MAX == PANEL_DIR_FILTER_MAX, "MZDISK_SHOT_FILTER_MAX != PANEL_DIR_FILTER_MAX" );
_Static_assert ( MZDISK_SHOT_SELECT_INDEX_MAX < PANEL_DIR_MAX_ROWS, "MZDISK_SHOT_SELECT_INDEX_MAX >= PANEL_DIR_MAX_ROWS" );


/**
 * @brief Zapíše chybovou hlášku do bufferu (pokud existuje).
 *
 * @param[out] err      Cílový buffer, může být NULL.
 * @param[in]  err_size Jeho velikost.
 * @param[in]  fmt      printf formát.
 * @param[in]  arg      Argument formátu (řetězec).
 */
static void set_err ( char *err, size_t err_size, const char *fmt, const char *arg )
{
    if ( err && err_size > 0 ) {
        snprintf ( err, err_size, fmt, arg );
    }
}


/**
 * @brief Zkopíruje řetězec do pole pevné velikosti; delší hodnotu odmítne.
 *
 * @param[out] dst      Cíl.
 * @param[in]  dst_size Velikost cíle.
 * @param[in]  src      Zdroj.
 * @return true při úspěchu, false pokud se hodnota nevejde.
 */
static bool copy_str ( char *dst, size_t dst_size, const char *src )
{
    if ( strlen ( src ) >= dst_size ) return false;
    strcpy ( dst, src );
    return true;
}


int mzdisk_shot_tab_from_name ( const char *name )
{
    static const struct {
        const char *name;
        int tab;
    } map[] = {
        { "info", MZDISK_TAB_INFO },
        { "geometry", MZDISK_TAB_GEOMETRY },
        { "geometry-edit", MZDISK_TAB_GEOMETRY },   /* alias: Geometry Edit je od D4 součástí Geometry */
        { "boot", MZDISK_TAB_BOOT_SECTOR },
        { "map", MZDISK_TAB_BLOCK_MAP },
        { "track", MZDISK_TAB_BLOCK_MAP },          /* alias: panel Track Quick Disku je ve slotu Block Map */
        { "hexdump", MZDISK_TAB_HEXDUMP },
        { "dir", MZDISK_TAB_FS_DIR },
        { "maint", MZDISK_TAB_FS_MAINT },
    };

    if ( !name ) return -1;
    for ( size_t i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
        if ( strcmp ( name, map[i].name ) == 0 ) return map[i].tab;
    }
    return -1;
}


int mzdisk_shot_dialog_from_name ( const char *name )
{
    static const struct {
        const char *name;
        int dialog;
    } map[] = {
        { "settings", MZDISK_SHOT_DIALOG_SETTINGS },
        { "create", MZDISK_SHOT_DIALOG_CREATE },
        { "about", MZDISK_SHOT_DIALOG_ABOUT },
        { "raw-get", MZDISK_SHOT_DIALOG_RAW_GET },
        { "raw-put", MZDISK_SHOT_DIALOG_RAW_PUT },
        { "raw-block", MZDISK_SHOT_DIALOG_RAW_BLOCK },
        { "create-lemmings", MZDISK_SHOT_DIALOG_CREATE_LEMMINGS },
        { "create-map", MZDISK_SHOT_DIALOG_CREATE_MAP },
        { "create-rules", MZDISK_SHOT_DIALOG_CREATE_RULES },
        { "shortcuts", MZDISK_SHOT_DIALOG_SHORTCUTS },
        { "help-menu", MZDISK_SHOT_DIALOG_HELP_MENU },
        { "create-qd", MZDISK_SHOT_DIALOG_CREATE_QD },
        { "create-qd-blank", MZDISK_SHOT_DIALOG_CREATE_QD_BLANK },
        { "qd-order", MZDISK_SHOT_DIALOG_QD_ORDER },
        { "qd-put-raw", MZDISK_SHOT_DIALOG_QD_PUT_RAW },
        { "qd-block", MZDISK_SHOT_DIALOG_QD_BLOCK },
        { "dnd-loss", MZDISK_SHOT_DIALOG_DND_LOSS },
        { "file-changed", MZDISK_SHOT_DIALOG_FILE_CHANGED },
    };

    if ( !name ) return -1;
    for ( size_t i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
        if ( strcmp ( name, map[i].name ) == 0 ) return map[i].dialog;
    }
    return -1;
}


int mzdisk_shot_modal_from_name ( const char *name )
{
    static const struct {
        const char *name;
        int modal;
    } map[] = {
        { "confirm", MZDISK_SHOT_MODAL_CONFIRM },
        { "exists", MZDISK_SHOT_MODAL_EXISTS },
        { "error", MZDISK_SHOT_MODAL_ERROR },
        { "rename", MZDISK_SHOT_MODAL_RENAME },
        { "unsaved", MZDISK_SHOT_MODAL_UNSAVED },
        { "delete", MZDISK_SHOT_MODAL_DELETE },
        { "exit", MZDISK_SHOT_MODAL_EXIT },
        { "message", MZDISK_SHOT_MODAL_MESSAGE },
        { "attributes", MZDISK_SHOT_MODAL_ATTRIBUTES },
    };

    if ( !name ) return -1;
    for ( size_t i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
        if ( strcmp ( name, map[i].name ) == 0 ) return map[i].modal;
    }
    return -1;
}


int mzdisk_shot_maint_from_name ( const char *name )
{
    static const struct {
        const char *name;
        int maint;
    } map[] = {
        { "repair-ok", MZDISK_SHOT_MAINT_REPAIR_OK },
        { "check-err", MZDISK_SHOT_MAINT_CHECK_ERR },
        { "defrag-ok", MZDISK_SHOT_MAINT_DEFRAG_OK },
        { "defrag-fail", MZDISK_SHOT_MAINT_DEFRAG_FAIL },
        { "format-ok", MZDISK_SHOT_MAINT_FORMAT_OK },
        { "qd-check", MZDISK_SHOT_MAINT_QD_CHECK },
        { "qd-convert", MZDISK_SHOT_MAINT_QD_CONVERT },
        { "qd-format", MZDISK_SHOT_MAINT_QD_FORMAT },
        { "qd-format-ok", MZDISK_SHOT_MAINT_QD_FORMAT_OK },
        { "qd-compact", MZDISK_SHOT_MAINT_QD_COMPACT },
        { "qd-recover", MZDISK_SHOT_MAINT_QD_RECOVER },
        { "qd-expert", MZDISK_SHOT_MAINT_QD_EXPERT },
    };

    if ( !name ) return -1;
    for ( size_t i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
        if ( strcmp ( name, map[i].name ) == 0 ) return map[i].maint;
    }
    return -1;
}


/**
 * @brief Zpracuje desetinné číslo s tečkou nezávisle na aktuálním locale.
 *
 * strtof() by v lokalizacích s desetinnou čárkou (main.c volá setlocale)
 * "1.0" nepřečetlo celé, proto se čte ručně. Přijímá tvar `D+[.D*]`
 * nebo `.D+` bez znaménka a exponentu.
 *
 * @param[in]  s   Řetězec.
 * @param[out] out Výsledek.
 * @return true při platném tvaru.
 */
static bool parse_float_c ( const char *s, float *out )
{
    double v = 0.0, scale = 1.0;
    int digits = 0;
    const char *p = s;

    while ( *p >= '0' && *p <= '9' ) {
        v = v * 10.0 + ( *p++ - '0' );
        digits++;
    }
    if ( *p == '.' ) {
        p++;
        while ( *p >= '0' && *p <= '9' ) {
            scale /= 10.0;
            v += ( *p++ - '0' ) * scale;
            digits++;
        }
    }
    if ( digits == 0 || *p != '\0' ) return false;
    *out = (float) v;
    return true;
}


/**
 * @brief Zpracuje hodnotu `--shot-size` ve tvaru WxH.
 *
 * @param[in]  s Řetězec.
 * @param[out] w Šířka (> 0).
 * @param[out] h Výška (> 0).
 * @return true při platném tvaru a kladných rozměrech (max 16384).
 */
static bool parse_size ( const char *s, int *w, int *h )
{
    char *end = NULL;
    long lw = strtol ( s, &end, 10 );
    if ( end == s || ( *end != 'x' && *end != 'X' ) ) return false;
    const char *p = end + 1;
    long lh = strtol ( p, &end, 10 );
    if ( end == p || *end != '\0' ) return false;
    if ( lw <= 0 || lh <= 0 || lw > 16384 || lh > 16384 ) return false;
    *w = (int) lw;
    *h = (int) lh;
    return true;
}


/**
 * @brief Zpracuje hodnotu `--shot-last-op` ve tvaru STAV:TEXT.
 *
 * STAV je "ok" (LAST_OP_OK) nebo "failed" (LAST_OP_FAILED); dělí se na
 * první dvojtečce, TEXT za ní se bere doslova (smí obsahovat další dvojtečky).
 *
 * @param[in]  s        Hodnota volby.
 * @param[out] status   Hodnota en_LAST_OP_STATUS.
 * @param[out] msg      Cíl pro TEXT.
 * @param[in]  msg_size Velikost msg.
 * @return true při platném STAVu a neprázdném TEXTu, který se vejde do msg;
 *         při false jsou status a msg nezměněné.
 */
static bool parse_last_op ( const char *s, int *status, char *msg, size_t msg_size )
{
    const char *colon = strchr ( s, ':' );
    if ( !colon || colon[1] == '\0' ) return false;

    size_t st_len = (size_t) ( colon - s );
    int st;
    if ( st_len == 2 && strncmp ( s, "ok", 2 ) == 0 ) {
        st = LAST_OP_OK;
    } else if ( st_len == 6 && strncmp ( s, "failed", 6 ) == 0 ) {
        st = LAST_OP_FAILED;
    } else {
        return false;
    }
    if ( !copy_str ( msg, msg_size, colon + 1 ) ) return false;
    *status = st;
    return true;
}


/**
 * @brief Zpracuje hodnotu `--shot-hover` ve tvaru nav:JMÉNO nebo recent:N.
 *
 * JMÉNO je jméno panelu jako u `--shot-tab` (mzdisk_shot_tab_from_name()),
 * N je číslo řádku RECENT od 1 do MZDISK_CONFIG_RECENT_MAX (jen číslice).
 * Horní mez podle počtu voleb `--shot-recent` kontroluje volající.
 *
 * @param[in]  s     Hodnota volby.
 * @param[out] hover Hodnota en_MZDISK_SHOT_HOVER.
 * @param[out] index en_MZDISK_TAB (nav) nebo index řádku od 0 (recent).
 * @return true při platném tvaru; při false jsou hover a index nezměněné.
 */
static bool parse_hover ( const char *s, int *hover, int *index )
{
    if ( strncmp ( s, "nav:", 4 ) == 0 ) {
        int tab = mzdisk_shot_tab_from_name ( s + 4 );
        if ( tab < 0 ) return false;
        *hover = MZDISK_SHOT_HOVER_NAV;
        *index = tab;
        return true;
    }
    if ( strncmp ( s, "recent:", 7 ) == 0 ) {
        const char *p = s + 7;
        int n = 0;
        if ( *p == '\0' ) return false;
        for ( ; *p; p++ ) {
            if ( *p < '0' || *p > '9' ) return false;
            n = n * 10 + ( *p - '0' );
            if ( n > MZDISK_CONFIG_RECENT_MAX ) return false;
        }
        if ( n < 1 ) return false;
        *hover = MZDISK_SHOT_HOVER_RECENT;
        *index = n - 1;
        return true;
    }
    return false;
}



/**
 * @brief Zpracuje hodnotu `--shot-select`: čárkami oddělené indexy řádků (např. "3,4,5").
 *
 * @param[in]  s     Hodnota volby.
 * @param[out] sel   Pole indexů (kapacita MZDISK_SHOT_SELECT_MAX).
 * @param[out] count Počet zapsaných indexů.
 * @return true při platném tvaru (1 až MZDISK_SHOT_SELECT_MAX nezáporných
 *         celých čísel nejvýš MZDISK_SHOT_SELECT_INDEX_MAX, bez prázdných
 *         položek); při false je obsah sel a count nedefinovaný.
 */
static bool parse_select ( const char *s, int *sel, int *count )
{
    *count = 0;
    const char *p = s;
    if ( *p == '\0' ) return false;
    for ( ;; ) {
        if ( *p < '0' || *p > '9' ) return false;
        long n = 0;
        while ( *p >= '0' && *p <= '9' ) {
            n = n * 10 + ( *p - '0' );
            if ( n > MZDISK_SHOT_SELECT_INDEX_MAX ) return false;
            p++;
        }
        if ( *count >= MZDISK_SHOT_SELECT_MAX ) return false;
        sel[( *count )++] = (int) n;
        if ( *p == '\0' ) return true;
        if ( *p != ',' ) return false;
        p++;
    }
}


/**
 * @brief Zpracuje hodnotu `--shot-user`: celé číslo 0 až 15.
 *
 * @param[in]  s    Hodnota volby.
 * @param[out] user Načtený user (jen při true).
 * @return true při platné hodnotě.
 */
static bool parse_user ( const char *s, int *user )
{
    int n = 0;
    if ( *s == '\0' ) return false;
    for ( const char *p = s; *p; p++ ) {
        if ( *p < '0' || *p > '9' ) return false;
        n = n * 10 + ( *p - '0' );
        if ( n > 15 ) return false;
    }
    *user = n;
    return true;
}


/**
 * @brief Zpracuje hodnotu `--shot-map-select`: celé číslo 0 až MZDISK_SHOT_MAP_BLOCK_MAX.
 *
 * @param[in]  s     Hodnota volby.
 * @param[out] block Načtený blok (jen při true).
 * @return true při platné hodnotě.
 */
static bool parse_map_block ( const char *s, int *block )
{
    int n = 0;
    if ( *s == '\0' ) return false;
    for ( const char *p = s; *p; p++ ) {
        if ( *p < '0' || *p > '9' ) return false;
        n = n * 10 + ( *p - '0' );
        if ( n > MZDISK_SHOT_MAP_BLOCK_MAX ) return false;
    }
    *block = n;
    return true;
}


bool mzdisk_shot_hex_cursor ( const char *hex, int *pos )
{
    static const char prefix[] = "cursor:";
    if ( !hex || strncmp ( hex, prefix, sizeof ( prefix ) - 1 ) != 0 ) return false;
    const char *p = hex + sizeof ( prefix ) - 1;
    if ( *p == '\0' ) return false;
    int n = 0;
    for ( ; *p; p++ ) {
        if ( *p < '0' || *p > '9' ) return false;
        n = n * 10 + ( *p - '0' );
        if ( n > MZDISK_SHOT_HEX_CURSOR_MAX ) return false;
    }
    if ( pos ) *pos = n;
    return true;
}


bool mzdisk_shot_charset_lookup ( const char *code, int *name_charset, int *hex_charset )
{
    /* pořadí jako combo kódování Hexdumpu (CHARSET_ORDER v panel_hexdump_imgui.cpp) */
    static const struct {
        const char *code;
        int name_cs;    /* en_MZDSK_NAME_CHARSET; -1 = jména beze změny */
        int hex_cs;     /* en_HEXDUMP_CHARSET */
    } map[] = {
        { "raw", -1, HEXDUMP_CHARSET_RAW },
        { "eu-utf8", MZDSK_NAME_CHARSET_EU_UTF8, HEXDUMP_CHARSET_SHARPMZ_EU_UTF8 },
        { "jp-utf8", MZDSK_NAME_CHARSET_JP_UTF8, HEXDUMP_CHARSET_SHARPMZ_JP_UTF8 },
        { "eu-ascii", MZDSK_NAME_CHARSET_EU_ASCII, HEXDUMP_CHARSET_SHARPMZ_EU_ASCII },
        { "jp-ascii", MZDSK_NAME_CHARSET_JP_ASCII, HEXDUMP_CHARSET_SHARPMZ_JP_ASCII },
        { "eu-cg1", MZDSK_NAME_CHARSET_EU_CG1, HEXDUMP_CHARSET_SHARPMZ_EU_CG1 },
        { "eu-cg2", MZDSK_NAME_CHARSET_EU_CG2, HEXDUMP_CHARSET_SHARPMZ_EU_CG2 },
        { "jp-cg1", MZDSK_NAME_CHARSET_JP_CG1, HEXDUMP_CHARSET_SHARPMZ_JP_CG1 },
        { "jp-cg2", MZDSK_NAME_CHARSET_JP_CG2, HEXDUMP_CHARSET_SHARPMZ_JP_CG2 },
    };

    if ( !code ) return false;
    for ( size_t i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
        if ( strcmp ( code, map[i].code ) == 0 ) {
            if ( name_charset ) *name_charset = map[i].name_cs;
            if ( hex_charset ) *hex_charset = map[i].hex_cs;
            return true;
        }
    }
    return false;
}


bool mzdisk_shot_parse ( int argc, char **argv, st_MZDISK_SHOT_OPTS *opts,
                         char *err, size_t err_size )
{
    memset ( opts, 0, sizeof ( *opts ) );
    opts->tab = -1;
    opts->last_op_status = LAST_OP_NONE;
    opts->hover = MZDISK_SHOT_HOVER_NONE;
    opts->hover_index = -1;
    opts->cpm_user = -2;
    opts->detail = -1;
    opts->map_select = -1;
    opts->width = MZDISK_SHOT_DEFAULT_WIDTH;
    opts->height = MZDISK_SHOT_DEFAULT_HEIGHT;
    if ( err && err_size > 0 ) err[0] = '\0';

    for ( int i = 1; i < argc; i++ ) {
        const char *a = argv[i];
        bool is_shot = strncmp ( a, "--shot-", 7 ) == 0;
        if ( !is_shot && strcmp ( a, "--ui-dpi-scale" ) != 0 && strcmp ( a, "--video-driver" ) != 0 ) continue;

        /* volby bez hodnoty */
        if ( strcmp ( a, "--shot-dirty" ) == 0 ) {
            opts->dirty = true;
            opts->enabled = true;
            continue;
        }
        if ( strcmp ( a, "--shot-busy" ) == 0 ) {
            opts->busy = true;
            opts->enabled = true;
            continue;
        }

        if ( i + 1 >= argc ) {
            set_err ( err, err_size, "Missing value for %s", a );
            return false;
        }
        const char *v = argv[++i];

        if ( strcmp ( a, "--shot-open" ) == 0 ) {
            if ( !copy_str ( opts->dsk_path, sizeof ( opts->dsk_path ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-out" ) == 0 ) {
            if ( !copy_str ( opts->out_path, sizeof ( opts->out_path ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-lang" ) == 0 ) {
            if ( !copy_str ( opts->lang, sizeof ( opts->lang ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-recent" ) == 0 ) {
            if ( opts->recent_count >= MZDISK_CONFIG_RECENT_MAX ) {
                char max_str[16];
                snprintf ( max_str, sizeof ( max_str ), "%d", MZDISK_CONFIG_RECENT_MAX );
                set_err ( err, err_size, "Too many --shot-recent options (max %s)", max_str );
                return false;
            }
            if ( !copy_str ( opts->recent[opts->recent_count],
                             sizeof ( opts->recent[0] ), v ) ) goto too_long;
            opts->recent_count++;
        } else if ( strcmp ( a, "--shot-tab" ) == 0 ) {
            opts->tab = mzdisk_shot_tab_from_name ( v );
            if ( opts->tab < 0 ) {
                set_err ( err, err_size, "Unknown panel name for --shot-tab: %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-dialog" ) == 0 ) {
            opts->dialog = mzdisk_shot_dialog_from_name ( v );
            if ( opts->dialog < 0 ) {
                set_err ( err, err_size, "Unknown dialog name for --shot-dialog: %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-modal" ) == 0 ) {
            opts->modal = mzdisk_shot_modal_from_name ( v );
            if ( opts->modal < 0 ) {
                set_err ( err, err_size, "Unknown modal name for --shot-modal: %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-maint" ) == 0 ) {
            opts->maint = mzdisk_shot_maint_from_name ( v );
            if ( opts->maint < 0 ) {
                opts->maint = MZDISK_SHOT_MAINT_NONE;
                set_err ( err, err_size, "Unknown result name for --shot-maint: %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-last-op" ) == 0 ) {
            if ( !parse_last_op ( v, &opts->last_op_status, opts->last_op_msg,
                                  sizeof ( opts->last_op_msg ) ) ) {
                set_err ( err, err_size,
                          "Invalid --shot-last-op (expected ok:TEXT or failed:TEXT, TEXT non-empty and not too long): %s",
                          v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-hover" ) == 0 ) {
            if ( !parse_hover ( v, &opts->hover, &opts->hover_index ) ) {
                set_err ( err, err_size, "Invalid --shot-hover (expected nav:PANEL or recent:N): %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-select" ) == 0 ) {
            if ( !parse_select ( v, opts->select, &opts->select_count ) ) {
                opts->select_count = 0;
                set_err ( err, err_size, "Invalid --shot-select (expected up to 16 row indexes like 3,4,5): %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-filter" ) == 0 ) {
            if ( !copy_str ( opts->filter, sizeof ( opts->filter ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-user" ) == 0 ) {
            if ( !parse_user ( v, &opts->cpm_user ) ) {
                set_err ( err, err_size, "Invalid --shot-user (expected 0 to 15): %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-map-select" ) == 0 ) {
            if ( !parse_map_block ( v, &opts->map_select ) ) {
                /* horní mez z MZDISK_SHOT_MAP_BLOCK_MAX (set_err bere jen jeden %s) */
                if ( err && err_size > 0 ) {
                    snprintf ( err, err_size, "Invalid --shot-map-select (expected 0 to %d): %s",
                               MZDISK_SHOT_MAP_BLOCK_MAX, v );
                }
                return false;
            }
        } else if ( strcmp ( a, "--shot-hex" ) == 0 ) {
            if ( strcmp ( v, "edit" ) != 0 && strcmp ( v, "edit-high" ) != 0 && strcmp ( v, "edit-pending" ) != 0
                 && strcmp ( v, "block" ) != 0 && strcmp ( v, "find" ) != 0 && strcmp ( v, "range" ) != 0
                 && strcmp ( v, "unsaved" ) != 0 && !mzdisk_shot_hex_cursor ( v, NULL ) ) {
                set_err ( err, err_size,
                          "Invalid --shot-hex (expected edit, edit-high, edit-pending, block, find, range, unsaved or "
                          "cursor:N): %s", v );
                return false;
            }
            if ( !copy_str ( opts->hex, sizeof ( opts->hex ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-charset" ) == 0 ) {
            if ( !mzdisk_shot_charset_lookup ( v, NULL, NULL ) ) {
                set_err ( err, err_size,
                          "Invalid --shot-charset (expected raw, eu-utf8, jp-utf8, eu-ascii, jp-ascii, "
                          "eu-cg1, eu-cg2, jp-cg1 or jp-cg2): %s", v );
                return false;
            }
            if ( !copy_str ( opts->charset, sizeof ( opts->charset ), v ) ) goto too_long;
        } else if ( strcmp ( a, "--shot-detail" ) == 0 ) {
            if ( strcmp ( v, "on" ) == 0 ) {
                opts->detail = 1;
            } else if ( strcmp ( v, "off" ) == 0 ) {
                opts->detail = 0;
            } else {
                set_err ( err, err_size, "Invalid --shot-detail (expected on or off): %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--shot-size" ) == 0 ) {
            if ( !parse_size ( v, &opts->width, &opts->height ) ) {
                set_err ( err, err_size, "Invalid --shot-size (expected WxH): %s", v );
                return false;
            }
        } else if ( strcmp ( a, "--ui-dpi-scale" ) == 0 ) {
            float f = 0.0f;
            if ( !parse_float_c ( v, &f ) || f < MZDISK_SHOT_DPI_SCALE_MIN
                 || f > MZDISK_SHOT_DPI_SCALE_MAX ) {
                set_err ( err, err_size, "Invalid --ui-dpi-scale (expected 0.5 to 4.0): %s", v );
                return false;
            }
            opts->dpi_scale = f;
            continue; /* nezapíná režim snímků */
        } else if ( strcmp ( a, "--video-driver" ) == 0 ) {
            /* hodnota jde do SDL doslova (x11_support.h); prázdná nebo "auto" = výchozí pravidlo */
            if ( !copy_str ( opts->video_driver, sizeof ( opts->video_driver ), v ) ) goto too_long;
            continue; /* nezapíná režim snímků */
        } else {
            set_err ( err, err_size, "Unknown option: %s", a );
            return false;
        }
        opts->enabled = true;
        continue;

too_long:
        set_err ( err, err_size, "Value too long for %s", a );
        return false;
    }

    if ( opts->enabled && opts->out_path[0] == '\0' ) {
        set_err ( err, err_size, "%s", "--shot-out is required with --shot-* options" );
        return false;
    }

    /* závislosti voleb: stav session se nastavuje jen nad načteným diskem
     * (výjimka: failed:TEXT bez disku = okno po neúspěšném otevření),
     * řádky RECENT kreslí jen okno bez disku */
    const bool has_disk = opts->dsk_path[0] != '\0';
    if ( opts->dirty && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-dirty requires --shot-open" );
        return false;
    }
    if ( opts->last_op_status == LAST_OP_OK && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-last-op ok:TEXT requires --shot-open" );
        return false;
    }
    /* jeden snímek ukazuje jedno okno nebo jeden modál */
    if ( opts->modal != MZDISK_SHOT_MODAL_NONE && opts->dialog != MZDISK_SHOT_DIALOG_NONE ) {
        set_err ( err, err_size, "%s", "--shot-modal cannot be combined with --shot-dialog" );
        return false;
    }
    /* okno Raw I/O patří načtenému disku */
    if ( ( opts->dialog == MZDISK_SHOT_DIALOG_RAW_GET || opts->dialog == MZDISK_SHOT_DIALOG_RAW_PUT
           || opts->dialog == MZDISK_SHOT_DIALOG_RAW_BLOCK ) && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-dialog raw-get, raw-put and raw-block require --shot-open" );
        return false;
    }
    /* modály adresáře Quick Disku patří načtenému obrazu (druh média ověří až aplikace) */
    if ( ( opts->dialog == MZDISK_SHOT_DIALOG_QD_ORDER || opts->dialog == MZDISK_SHOT_DIALOG_QD_PUT_RAW
           || opts->dialog == MZDISK_SHOT_DIALOG_QD_BLOCK )
         && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-dialog qd-order, qd-put-raw and qd-block require --shot-open" );
        return false;
    }
    /* dotaz přesunu se kreslí v okně cíle, tedy v načteném disku */
    if ( opts->dialog == MZDISK_SHOT_DIALOG_DND_LOSS && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-dialog dnd-loss requires --shot-open" );
        return false;
    }
    /* dotaz na změněný soubor patří oknu s načteným obrazem */
    if ( opts->dialog == MZDISK_SHOT_DIALOG_FILE_CHANGED && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-dialog file-changed requires --shot-open" );
        return false;
    }
    /* stav adresáře patří načtenému disku */
    if ( ( opts->select_count > 0 || opts->filter[0] != '\0' || opts->cpm_user != -2 || opts->detail != -1 )
         && !has_disk ) {
        set_err ( err, err_size, "%s",
                  "--shot-select, --shot-filter, --shot-user and --shot-detail require --shot-open" );
        return false;
    }
    /* výběr v mapě bloků patří načtenému disku */
    if ( opts->map_select >= 0 && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-map-select requires --shot-open" );
        return false;
    }
    /* stav Hexdumpu patří načtenému disku */
    if ( opts->hex[0] != '\0' && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-hex requires --shot-open" );
        return false;
    }
    /* kódování Hexdumpu se nastavuje nad načteným diskem */
    if ( opts->charset[0] != '\0' && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-charset requires --shot-open" );
        return false;
    }
    /* úloha a výsledek údržby patří session načteného disku; úloha session je jedna */
    if ( ( opts->busy || opts->maint != MZDISK_SHOT_MAINT_NONE ) && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-busy and --shot-maint require --shot-open" );
        return false;
    }
    if ( opts->busy && opts->maint != MZDISK_SHOT_MAINT_NONE ) {
        set_err ( err, err_size, "%s", "--shot-maint cannot be combined with --shot-busy" );
        return false;
    }
    /* skutečný modál panelu Attributes... se otevírá jen nad výběrem aspoň 2 souborů */
    if ( opts->modal == MZDISK_SHOT_MODAL_ATTRIBUTES && ( !has_disk || opts->select_count < 2 ) ) {
        set_err ( err, err_size, "%s", "--shot-modal attributes requires --shot-open and --shot-select with 2 or more rows" );
        return false;
    }
    if ( opts->hover == MZDISK_SHOT_HOVER_NAV && !has_disk ) {
        set_err ( err, err_size, "%s", "--shot-hover nav:PANEL requires --shot-open" );
        return false;
    }
    if ( opts->hover == MZDISK_SHOT_HOVER_RECENT ) {
        if ( has_disk ) {
            set_err ( err, err_size, "%s", "--shot-hover recent:N cannot be combined with --shot-open" );
            return false;
        }
        if ( opts->hover_index >= opts->recent_count ) {
            set_err ( err, err_size, "%s",
                      "--shot-hover recent:N exceeds the number of --shot-recent options" );
            return false;
        }
    }
    return true;
}
