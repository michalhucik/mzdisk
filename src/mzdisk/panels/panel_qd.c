/**
 * @file panel_qd.c
 * @brief Panel Directory pro Quick Disk: datový model, texty buněk, pravidla akcí a úpravy (čisté C, bez ImGui).
 *
 * Úpravy volají operace modelu mzdsk_qd (běží na kopii a výsledek ověří),
 * takže při chybě zůstane dokument beze změny; panel po úspěchu model
 * znovu naplní z dokumentu a upraví výběr (Rename a Replace stejné číslo,
 * Delete nejbližší přeživší, Change order stejné soubory). Texty jsou anglické msgid, překládají se při
 * volání funkcí, které vracejí hotový text.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "panel_qd.h"
#include "config.h"
#include "dialogs.h"
#include "fs_utf8.h"
#include "i18n.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "libs/mzf/mzf.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"


/** @brief Příznaky položky výpisu v pořadí, v jakém je ukazuje sloupec Status (vzestupně podle hodnoty). */
static const uint16_t s_qd_flags[] = {
    QD_DIR_F_HEADER_KIND,
    QD_DIR_F_HEADER_TAIL,
    QD_DIR_F_BODY_MISSING,
    QD_DIR_F_BODY_KIND,
    QD_DIR_F_BODY_TAIL,
    QD_DIR_F_SIZE_MISMATCH
};

/** @brief Počet známých příznaků v s_qd_flags. */
#define QD_FLAG_COUNT ( (int) ( sizeof ( s_qd_flags ) / sizeof ( s_qd_flags[0] ) ) )


/**
 * @brief Zjistí, zda je řádek platný index souboru modelu.
 * @param d   Model.
 * @param row Index.
 * @return true pro 0 <= row < file_count.
 */
static bool qd_row_ok ( const st_PANEL_QD_DATA *d, int row )
{
    return d && row >= 0 && row < d->file_count;
}


/**
 * @brief Zjistí, zda má soubor platnou hlavičku (bez QD_DIR_F_HEADER_KIND).
 * @param f Soubor.
 * @return true = pole hlavičky jde ukázat.
 */
static bool qd_header_ok ( const st_PANEL_QD_FILE *f )
{
    return ( f->flags & QD_DIR_F_HEADER_KIND ) == 0;
}


/**
 * @brief Délka jednoho znaku UTF-8 s kontrolou pokračovacích bajtů.
 * @param p Začátek znaku (ne koncová nula).
 * @return 1 až 4; 0 = neplatná sekvence.
 */
static int qd_utf8_len ( const unsigned char *p )
{
    int n;
    if ( p[0] < 0x80 ) return 1;
    if ( p[0] >= 0xC2 && p[0] <= 0xDF ) n = 2;
    else if ( p[0] >= 0xE0 && p[0] <= 0xEF ) n = 3;
    else if ( p[0] >= 0xF0 && p[0] <= 0xF4 ) n = 4;
    else return 0;
    for ( int i = 1; i < n; i++ ) {
        if ( ( p[i] & 0xC0 ) != 0x80 ) return 0;
    }
    return n;
}


void panel_qd_load ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return;

    /* filtr, dočasný detail úzkého okna, stav dialogů a kódování jmen přežijí načtení */
    char filter[PANEL_DIR_FILTER_MAX];
    memcpy ( filter, d->dir.filter, sizeof ( filter ) );
    const bool narrow_on = d->dir.detail_narrow_on;
    const st_PANEL_QD_DLG dlg = d->dlg;
    const bool name_jp = d->name_jp;
    /* jiná revize dokumentu (přetažení, Put z jiného okna, Format): řádek dialogu
       může ukazovat na jiný soubor, proto se dialogy zavřou (nález M1 úkolu 7) */
    const bool revision_changed = d->is_loaded && doc && doc->img.data && d->revision != doc->revision;

    memset ( d, 0, sizeof ( *d ) );
    panel_dir_init ( &d->dir );
    memcpy ( d->dir.filter, filter, sizeof ( filter ) );
    d->dir.filter[sizeof ( filter ) - 1] = '\0';
    d->dir.detail_narrow_on = narrow_on;
    d->dlg = dlg;
    d->name_jp = name_jp;
    if ( revision_changed ) panel_qd_dlg_release ( d );

    if ( !doc || !doc->img.data ) return;

    d->is_loaded = true;
    d->revision = doc->revision;
    d->clean = mzdsk_qd_doc_is_clean ( doc );
    d->dir_ok = doc->dir_ok;
    if ( !doc->dir_ok ) return;

    const st_QD_LAYOUT *lay = &doc->dir.layout;
    d->has_count = lay->has_count != 0;
    d->n_blocks = lay->n_blocks;

    /* bloky za rozsahem počtu (blok 0 je počet, za ním `count` bloků souborů), mimo vzor po formátování */
    const uint32_t counted_end = d->has_count ? 1u + (uint32_t) lay->count : 0u;
    for ( uint32_t i = counted_end; i < lay->n_blocks; i++ ) {
        if ( lay->blocks[i].kind != QD_BLOCK_PATTERN ) d->extra_blocks++;
    }

    uint32_t n = doc->dir.n_entries;
    if ( n > PANEL_QD_MAX_FILES ) {
        n = PANEL_QD_MAX_FILES;
        d->truncated = true;
    }
    for ( uint32_t i = 0; i < n; i++ ) {
        const st_QD_DIR_ENTRY *e = &doc->dir.entries[i];
        st_PANEL_QD_FILE *f = &d->files[i];
        f->index = e->index;
        f->header_block = e->header_block;
        f->body_block = e->body_block;
        if ( ( e->flags & QD_DIR_F_HEADER_KIND ) == 0 ) f->hdr = e->hdr;
        f->body_size = e->body_size;
        f->body_flag = e->body_flag;
        f->flags = e->flags;
    }
    d->file_count = (int) n;
}


void panel_qd_dlg_release ( st_PANEL_QD_DATA *d )
{
    if ( !d ) return;
    panel_qd_mzt_cancel ( d );
    memset ( &d->dlg, 0, sizeof ( d->dlg ) );
    d->dlg.rename_index = -1;
    d->dlg.props.row = -1;
    d->dlg.replace.row = -1;
    d->dlg.props.hdr.file_idx = -1;
    memset ( &d->bulk_get, 0, sizeof ( d->bulk_get ) );
}


bool panel_qd_charset_jp ( int charset )
{
    return charset == MZDSK_NAME_CHARSET_JP_UTF8 || charset == MZDSK_NAME_CHARSET_JP_ASCII
           || charset == MZDSK_NAME_CHARSET_JP_CG1 || charset == MZDSK_NAME_CHARSET_JP_CG2;
}


int panel_qd_name_len ( const uint8_t name[17] )
{
    int n = 0;
    while ( n < MZDSK_QD_NAME_MAX && name[n] != MZDSK_QD_NAME_TERMINATOR ) n++;
    return n;
}


void panel_qd_name_utf8 ( const st_PANEL_QD_FILE *f, bool jp, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    out[0] = '\0';
    if ( !f ) return;
    if ( !qd_header_ok ( f ) ) {
        snprintf ( out, size, "?" );
        return;
    }
    mzdsk_qd_name_to_utf8 ( f->hdr.fname, jp, out, size );
}


void panel_qd_dir_update ( st_PANEL_QD_DATA *d, int charset )
{
    if ( !d ) return;
    static bool match[PANEL_QD_MAX_FILES];
    const bool jp = panel_qd_charset_jp ( charset );
    d->name_jp = jp;
    for ( int i = 0; i < d->file_count; i++ ) {
        char name[PANEL_QD_NAME_UTF8_MAX];
        panel_qd_name_utf8 ( &d->files[i], jp, name, sizeof ( name ) );
        match[i] = panel_dir_name_match ( d->dir.filter, name );
    }
    panel_dir_update_visible ( &d->dir, d->selected, d->file_count, match );
}


bool panel_qd_reveal ( st_PANEL_QD_DATA *d, int file_index, int charset )
{
    if ( !d || file_index < 0 ) return false;
    int row = -1;
    for ( int i = 0; i < d->file_count; i++ ) {
        if ( d->files[i].index == (uint32_t) file_index ) {
            row = i;
            break;
        }
    }
    if ( row < 0 ) return false;
    d->dir.filter[0] = '\0';
    panel_qd_dir_update ( d, charset );
    panel_dir_select_only ( &d->dir, d->selected, row );
    d->dir.scroll_to_selected = true;
    return true;
}


void panel_qd_cell_text ( const st_PANEL_QD_DATA *d, int row, int col, bool jp, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !qd_row_ok ( d, row ) ) return;
    const st_PANEL_QD_FILE *f = &d->files[row];
    const bool hok = qd_header_ok ( f );

    switch ( col ) {
        case PANEL_QD_COL_NUM:
            snprintf ( buf, size, "%u", (unsigned) ( f->index + 1 ) );
            break;
        case PANEL_QD_COL_NAME:
            panel_qd_name_utf8 ( f, jp, buf, size );
            break;
        case PANEL_QD_COL_TYPE:
            if ( hok ) snprintf ( buf, size, "%02Xh", (unsigned) f->hdr.ftype );
            else snprintf ( buf, size, "?" );
            break;
        case PANEL_QD_COL_BYTES:
            if ( hok ) snprintf ( buf, size, "%u", (unsigned) f->hdr.fsize );
            else snprintf ( buf, size, "?" );
            break;
        case PANEL_QD_COL_START:
            if ( hok ) snprintf ( buf, size, "%04Xh", (unsigned) f->hdr.fstrt );
            else snprintf ( buf, size, "?" );
            break;
        case PANEL_QD_COL_EXEC:
            if ( hok ) snprintf ( buf, size, "%04Xh", (unsigned) f->hdr.fexec );
            else snprintf ( buf, size, "?" );
            break;
        case PANEL_QD_COL_BLOCKS:
            if ( f->body_block == QD_DIR_NO_BLOCK ) {
                snprintf ( buf, size, "%u / ?", (unsigned) f->header_block );
            } else {
                snprintf ( buf, size, "%u / %u", (unsigned) f->header_block, (unsigned) f->body_block );
            }
            break;
        case PANEL_QD_COL_STATUS:
            panel_qd_status_text ( f->flags, buf, size );
            break;
        default:
            break;
    }
}


const char *panel_qd_flag_msgid ( uint16_t flag )
{
    switch ( flag ) {
        case QD_DIR_F_HEADER_KIND: return N_ ( "Not a header block" );
        case QD_DIR_F_HEADER_TAIL: return N_ ( "Bad header end" );
        case QD_DIR_F_BODY_MISSING: return N_ ( "Body missing" );
        case QD_DIR_F_BODY_KIND: return N_ ( "Unusual body flag" );
        case QD_DIR_F_BODY_TAIL: return N_ ( "Bad body end" );
        case QD_DIR_F_SIZE_MISMATCH: return N_ ( "Size mismatch" );
        default: return N_ ( "Unknown problem" );
    }
}


int panel_qd_flag_count ( uint16_t flags )
{
    int n = 0;
    for ( int i = 0; i < QD_FLAG_COUNT; i++ ) {
        if ( flags & s_qd_flags[i] ) n++;
    }
    return n;
}


void panel_qd_status_text ( uint16_t flags, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    const int n = panel_qd_flag_count ( flags );
    if ( n == 0 ) {
        /* neznámé bity bez známých: knihovna je nevrací, ale nic se nezamlčí */
        snprintf ( buf, size, "%s", flags ? _ ( "Unknown problem" ) : _ ( "OK" ) );
        return;
    }
    const char *first = NULL;
    for ( int i = 0; i < QD_FLAG_COUNT && !first; i++ ) {
        if ( flags & s_qd_flags[i] ) first = panel_qd_flag_msgid ( s_qd_flags[i] );
    }
    if ( n == 1 ) snprintf ( buf, size, "%s", _ ( first ) );
    else snprintf ( buf, size, "%s (+%d)", _ ( first ), n - 1 );
}


int panel_qd_count_selected ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return 0;
    return panel_dir_count_selected ( &d->dir, d->selected );
}


bool panel_qd_action_enabled ( const st_PANEL_QD_DATA *d, int act, bool busy, const char **reason )
{
    if ( reason ) *reason = NULL;
    if ( !d || !d->is_loaded ) return false;
    if ( busy ) {
        if ( reason ) *reason = PANEL_DIR_BUSY_ACTION_TIP;
        return false;
    }

    const int sel = panel_qd_count_selected ( d );
    switch ( act ) {
        case PANEL_QD_ACT_PUT:
        case PANEL_QD_ACT_PUT_RAW:
        case PANEL_QD_ACT_IMPORT_MZT:
        case PANEL_QD_ACT_ORDER:
            if ( !d->clean ) {
                if ( reason ) *reason = PANEL_QD_NOT_CLEAN_TIP;
                return false;
            }
            return act != PANEL_QD_ACT_ORDER || ( d->file_count >= 2 && !d->truncated );

        case PANEL_QD_ACT_GET:
        case PANEL_QD_ACT_EXPORT_MZT:
            if ( sel == 0 ) return false;
            for ( int i = 0; i < d->file_count; i++ ) {
                if ( d->dir.visible[i] && d->selected[i] && d->files[i].flags != 0 ) {
                    if ( reason ) *reason = N_ ( "A selected file is damaged and cannot be copied." );
                    return false;
                }
            }
            return true;

        case PANEL_QD_ACT_RENAME:
        case PANEL_QD_ACT_PROPERTIES:
        case PANEL_QD_ACT_REPLACE:
        case PANEL_QD_ACT_DELETE:
            if ( !d->clean ) {
                if ( reason ) *reason = PANEL_QD_NOT_CLEAN_TIP;
                return false;
            }
            if ( act == PANEL_QD_ACT_DELETE ) return sel > 0;
            if ( sel != 1 ) return false;
            if ( act != PANEL_QD_ACT_RENAME ) {
                const int row = panel_dir_single_selected ( &d->dir, d->selected );
                if ( row < 0 || !qd_header_ok ( &d->files[row] ) ) return false;
            }
            return true;

        default:
            return false;
    }
}


int panel_qd_empty_state ( const st_PANEL_QD_DATA *d )
{
    if ( !d || !d->is_loaded || !d->dir_ok || !d->has_count ) return PANEL_QD_EMPTY_NO_COUNT;
    if ( d->file_count == 0 ) {
        return d->extra_blocks > 0 ? PANEL_QD_EMPTY_EXTRA_BLOCKS : PANEL_QD_EMPTY_NO_FILES;
    }
    if ( d->dir.visible_count == 0 ) return PANEL_QD_EMPTY_NO_MATCHES;
    return PANEL_QD_EMPTY_NONE;
}


const char *panel_qd_res_reason ( en_MZDSK_QD_RES res, en_QD_ERROR lib_err )
{
    if ( res == MZDSK_QD_ERR_LIB ) {
        switch ( lib_err ) {
            case QD_ERROR_NO_SPACE: return N_ ( "Not enough free space on the disk" );
            case QD_ERROR_LIMIT: return N_ ( "The disk has no room for another file" );
            case QD_ERROR_PROTECTED: return N_ ( "A protected block is in the way" );
            case QD_ERROR_ALLOC: return N_ ( "Out of memory" );
            default: break;
        }
    }
    return mzdisk_dlg_qd_res_reason ( res );
}


int panel_qd_dup_mode ( int mode )
{
    return mode;
}


/**
 * @brief Načte MZF z počítače do paměti.
 * @param path Cesta (UTF-8).
 * @return MZF (uvolní volající mzf_free()), nebo NULL (nejde číst, vadný formát).
 */
static st_MZF *qd_load_mzf ( const char *path )
{
    if ( !path || !path[0] ) return NULL;
    st_HANDLER *h = generic_driver_open_memory_from_file ( NULL, &g_memory_driver_realloc, path );
    if ( !h ) return NULL;
    generic_driver_set_handler_readonly_status ( h, 1 );
    en_MZF_ERROR merr = MZF_OK;
    st_MZF *mzf = mzf_load ( h, &merr );
    generic_driver_close ( h );
    free ( h );
    return mzf;
}


en_MZDSK_QD_RES panel_qd_put_mzf_file ( st_MZDSK_QD_DOC *doc, const char *mzf_path, bool auto_rename,
                                        char *name_utf8, size_t name_size )
{
    if ( name_utf8 && name_size > 0 ) name_utf8[0] = '\0';
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    st_MZF *mzf = qd_load_mzf ( mzf_path );
    if ( !mzf ) return MZDSK_QD_ERR_IO;

    /* jméno z MZF: bajty do první 0Dh (nejvýš 16) */
    uint8_t name[MZDSK_QD_NAME_SIZE];
    memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
    const uint8_t *src = (const uint8_t *) mzf->header.fname.name;
    for ( int i = 0; i < MZDSK_QD_NAME_MAX && src[i] != MZDSK_QD_NAME_TERMINATOR; i++ ) name[i] = src[i];
    if ( name_utf8 && name_size > 0 ) mzdsk_qd_name_to_utf8 ( name, false, name_utf8, name_size );

    en_MZDSK_QD_RES res = MZDSK_QD_OK;
    const uint8_t *override = NULL;
    uint8_t renamed[MZDSK_QD_NAME_SIZE];
    /* kolizi bez auto_rename ohlásí mzdsk_qd_put_mzf() (MZDSK_QD_ERR_EXISTS) */
    if ( auto_rename && doc->dir_ok && qd_dir_find ( &doc->dir, name ) >= 0 ) {
        res = mzdsk_qd_name_auto_rename ( doc, name, renamed );
        override = renamed;
    }
    if ( res == MZDSK_QD_OK ) res = mzdsk_qd_put_mzf ( doc, mzf, QD_CONV_PLAIN, override );
    mzf_free ( mzf );
    return res;
}


en_MZDSK_QD_RES panel_qd_get_file ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *path )
{
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !path || !path[0] ) return MZDSK_QD_ERR_IO;
    /* jedinečný výhradně vytvořený dočasný soubor a nahrazení cíle (finální review I2) */
    return mzdsk_qd_get_to_file ( doc, index, path );
}


en_MZDSK_QD_RES panel_qd_get_file_checked ( const st_MZDSK_QD_DOC *doc, uint32_t index, en_MZDISK_TARGET target,
                                            const char *path )
{
    if ( target != MZDISK_TARGET_OK ) return MZDSK_QD_ERR_SAME_PATH;
    return panel_qd_get_file ( doc, index, path );
}


void panel_qd_host_file_name ( const st_PANEL_QD_FILE *f, bool jp, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    out[0] = '\0';
    if ( !f ) return;

    char name[PANEL_QD_NAME_UTF8_MAX];
    name[0] = '\0';
    if ( qd_header_ok ( f ) ) mzdsk_qd_name_to_utf8 ( f->hdr.fname, jp, name, sizeof ( name ) );
    mzdisk_fs_safe_name ( name, sizeof ( name ) );

    if ( !name[0] ) snprintf ( out, size, "file%u.mzf", (unsigned) ( f->index + 1 ) );
    else snprintf ( out, size, "%s.mzf", name );
}


const char *panel_qd_name_invalid_reason ( const char *utf8, bool jp )
{
    if ( !utf8 || !utf8[0] ) return N_ ( "Enter a name." );
    uint8_t name[MZDSK_QD_NAME_SIZE];
    if ( mzdsk_qd_name_from_utf8 ( utf8, jp, name ) != MZDSK_QD_OK ) {
        return N_ ( "Use 1 to 16 characters of the Sharp MZ character set." );
    }
    return NULL;
}


/**
 * @brief Po úspěšné úpravě znovu naplní model z dokumentu a přepočte viditelnost.
 * @param d       Model.
 * @param doc     Dokument.
 * @param charset Režim kódování jmen (filtr).
 */
static void qd_reload ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc, int charset )
{
    panel_qd_load ( d, doc );
    panel_qd_dir_update ( d, charset );
}


en_MZDSK_QD_RES panel_qd_rename ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int row, const char *utf8, int charset )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    if ( !qd_row_ok ( d, row ) ) return MZDSK_QD_ERR_INDEX;
    uint8_t name[MZDSK_QD_NAME_SIZE];
    if ( !utf8 || mzdsk_qd_name_from_utf8 ( utf8, panel_qd_charset_jp ( charset ), name ) != MZDSK_QD_OK ) {
        return MZDSK_QD_ERR_NAME;
    }
    const en_MZDSK_QD_RES res = mzdsk_qd_rename ( doc, d->files[row].index, name );
    if ( res != MZDSK_QD_OK ) return res;

    qd_reload ( d, doc, charset );
    panel_dir_select_only ( &d->dir, d->selected, row );
    return MZDSK_QD_OK;
}


bool panel_qd_rename_open ( st_PANEL_QD_DATA *d, int row, bool jp )
{
    if ( !qd_row_ok ( d, row ) ) return false;
    d->dlg.rename_index = row;
    panel_qd_name_utf8 ( &d->files[row], jp, d->dlg.rename_buf, sizeof ( d->dlg.rename_buf ) );
    d->dlg.rename_error = NULL;
    d->dlg.rename_error_name[0] = '\0';
    d->dlg.pending_rename = true;
    return true;
}


en_MZDSK_QD_RES panel_qd_rename_submit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int charset )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    const en_MZDSK_QD_RES res = panel_qd_rename ( d, doc, d->dlg.rename_index, d->dlg.rename_buf, charset );
    if ( res == MZDSK_QD_OK ) {
        d->dlg.pending_rename = false;
        d->dlg.rename_index = -1;
        d->dlg.rename_error = NULL;
        d->dlg.rename_error_name[0] = '\0';
        return res;
    }
    /* modál zůstane otevřený s chybou, dokud uživatel jméno nezmění */
    const char *why = panel_qd_name_invalid_reason ( d->dlg.rename_buf, panel_qd_charset_jp ( charset ) );
    d->dlg.rename_error = why ? why : panel_qd_res_reason ( res, doc->lib_err );
    snprintf ( d->dlg.rename_error_name, sizeof ( d->dlg.rename_error_name ), "%s", d->dlg.rename_buf );
    d->dlg.pending_rename = true;
    return res;
}


const char *panel_qd_rename_error ( const st_PANEL_QD_DATA *d, bool jp )
{
    if ( !d ) return NULL;
    const char *why = panel_qd_name_invalid_reason ( d->dlg.rename_buf, jp );
    if ( why ) return why;
    if ( d->dlg.rename_error && strcmp ( d->dlg.rename_buf, d->dlg.rename_error_name ) == 0 ) {
        return d->dlg.rename_error;
    }
    return NULL;
}


en_MZDSK_QD_RES panel_qd_delete_selected ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int charset )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    static uint32_t idx[PANEL_QD_MAX_FILES];
    uint32_t n = 0;
    int first = -1;
    for ( int i = 0; i < d->file_count; i++ ) {
        if ( d->dir.visible[i] && d->selected[i] ) {
            if ( first < 0 ) first = i;
            idx[n++] = d->files[i].index;
        }
    }
    if ( n == 0 ) return MZDSK_QD_ERR_INDEX;

    const en_MZDSK_QD_RES res = mzdsk_qd_delete ( doc, idx, n );
    if ( res != MZDSK_QD_OK ) return res;

    qd_reload ( d, doc, charset );
    if ( d->file_count == 0 ) return MZDSK_QD_OK;

    /* soubor na místě prvního smazaného, u konce seznamu poslední; skrytý filtrem: nejbližší zobrazený za ním, pak před ním */
    const int target = first < d->file_count ? first : d->file_count - 1;
    int pick = -1;
    for ( int i = target; i < d->file_count && pick < 0; i++ ) {
        if ( d->dir.visible[i] ) pick = i;
    }
    for ( int i = target - 1; i >= 0 && pick < 0; i-- ) {
        if ( d->dir.visible[i] ) pick = i;
    }
    if ( pick >= 0 ) panel_dir_select_only ( &d->dir, d->selected, pick );
    return MZDSK_QD_OK;
}


bool panel_qd_prop_editable ( int field )
{
    switch ( field ) {
        case PANEL_QD_PROP_NAME:
        case PANEL_QD_PROP_TYPE:
        case PANEL_QD_PROP_START:
        case PANEL_QD_PROP_EXEC:
        case PANEL_QD_PROP_COMMENT:
            return true;
        default:
            return false;
    }
}


void panel_qd_comment_utf8 ( const uint8_t *cmnt, bool jp, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    out[0] = '\0';
    if ( !cmnt ) return;
    size_t n = 0;
    while ( n < QD_HEADER_CMNT_SIZE && cmnt[n] >= 0x20 ) n++;
    sharpmz_str_to_utf8 ( cmnt, n, out, size, jp ? SHARPMZ_CHARSET_JP : SHARPMZ_CHARSET_EU );
}


bool panel_qd_comment_from_utf8 ( const char *utf8, bool jp, uint8_t *out )
{
    if ( !utf8 || !out ) return false;
    const sharpmz_charset_t cs = jp ? SHARPMZ_CHARSET_JP : SHARPMZ_CHARSET_EU;
    uint8_t tmp[QD_HEADER_CMNT_SIZE];
    /* výplň 00h je volba mzdisku [neověřeno]: bajt výplně komentáře vědomostní báze neurčuje */
    memset ( tmp, 0x00, sizeof ( tmp ) );
    size_t n = 0;
    const unsigned char *p = (const unsigned char *) utf8;
    while ( *p ) {
        const int cl = qd_utf8_len ( p );
        if ( cl == 0 || n >= QD_HEADER_CMNT_SIZE ) return false;
        char ch[5];
        memcpy ( ch, p, (size_t) cl );
        ch[cl] = '\0';
        const int code = sharpmz_from_utf8 ( ch, cs );
        /* -1 = znak v sadě není; kód pod 20h je řídicí */
        if ( code < 0x20 ) return false;
        tmp[n++] = (uint8_t) code;
        p += cl;
    }
    memcpy ( out, tmp, sizeof ( tmp ) );
    return true;
}


bool panel_qd_props_open ( st_PANEL_QD_DATA *d, int row, int charset )
{
    if ( !qd_row_ok ( d, row ) || !qd_header_ok ( &d->files[row] ) ) return false;
    const st_PANEL_QD_FILE *f = &d->files[row];
    st_PANEL_QD_PROPS *p = &d->dlg.props;
    memset ( p, 0, sizeof ( *p ) );
    p->open = true;
    p->row = row;
    p->charset = charset;
    const bool jp = panel_qd_charset_jp ( charset );
    mzdsk_qd_name_to_utf8 ( f->hdr.fname, jp, p->name_orig, sizeof ( p->name_orig ) );
    memcpy ( p->name, p->name_orig, sizeof ( p->name ) );
    panel_qd_comment_utf8 ( f->hdr.cmnt, jp, p->cmnt_orig, sizeof ( p->cmnt_orig ) );
    memcpy ( p->cmnt, p->cmnt_orig, sizeof ( p->cmnt ) );
    const unsigned int vals[3] = { f->hdr.ftype, f->hdr.fstrt, f->hdr.fexec };
    p->hdr.file_idx = -1;
    panel_dir_hdr_sync ( &p->hdr, row, vals, 3 );
    p->fsize = f->hdr.fsize;
    memcpy ( p->extra, f->hdr.extra, sizeof ( p->extra ) );
    return true;
}


const char *panel_qd_props_invalid_reason ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return N_ ( "Invalid file name" );
    const st_PANEL_QD_PROPS *p = &d->dlg.props;
    const bool jp = panel_qd_charset_jp ( p->charset );
    if ( strcmp ( p->name, p->name_orig ) != 0 ) {
        const char *r = panel_qd_name_invalid_reason ( p->name, jp );
        if ( r ) return r;
    }
    if ( p->hdr.value[0] > 0xFF ) return N_ ( "Type must be 00h to FFh." );
    if ( p->hdr.value[1] > 0xFFFF || p->hdr.value[2] > 0xFFFF ) return N_ ( "Address must be 0000h to FFFFh." );
    if ( strcmp ( p->cmnt, p->cmnt_orig ) != 0 ) {
        uint8_t c[QD_HEADER_CMNT_SIZE];
        if ( !panel_qd_comment_from_utf8 ( p->cmnt, jp, c ) ) {
            return N_ ( "Use at most 38 characters of the Sharp MZ character set in the comment." );
        }
    }
    return NULL;
}


const char *panel_qd_props_error ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return NULL;
    const char *why = panel_qd_props_invalid_reason ( d );
    return why ? why : d->dlg.props.error;
}


bool panel_qd_props_changed ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return false;
    const st_PANEL_QD_PROPS *p = &d->dlg.props;
    if ( strcmp ( p->name, p->name_orig ) != 0 || strcmp ( p->cmnt, p->cmnt_orig ) != 0 ) return true;
    for ( int i = 0; i < 3; i++ ) {
        if ( p->hdr.value[i] != p->hdr.orig[i] ) return true;
    }
    return false;
}


en_MZDSK_QD_RES panel_qd_props_apply ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_PROPS *p = &d->dlg.props;
    if ( !qd_row_ok ( d, p->row ) ) return MZDSK_QD_ERR_INDEX;
    const uint32_t index = d->files[p->row].index;
    if ( !doc->dir_ok || index >= doc->dir.n_entries ) return MZDSK_QD_ERR_INDEX;
    /* formulář zůstane otevřený, dokud zápis neuspěje (modál ho při potvrzení zavřel) */
    p->open = true;
    if ( panel_qd_props_invalid_reason ( d ) ) return MZDSK_QD_ERR_NAME;

    const bool jp = panel_qd_charset_jp ( p->charset );
    /* velikost a bajty extra z hlavičky v dokumentu, ne z formuláře */
    st_QD_FILE_HEADER h = doc->dir.entries[index].hdr;
    if ( strcmp ( p->name, p->name_orig ) != 0
         && mzdsk_qd_name_from_utf8 ( p->name, jp, h.fname ) != MZDSK_QD_OK ) {
        return MZDSK_QD_ERR_NAME;
    }
    h.ftype = (uint8_t) p->hdr.value[0];
    h.fstrt = (uint16_t) p->hdr.value[1];
    h.fexec = (uint16_t) p->hdr.value[2];
    /* nezměněný komentář se nepřekóduje: bajty (i neznámé znaky) zůstanou */
    if ( strcmp ( p->cmnt, p->cmnt_orig ) != 0 && !panel_qd_comment_from_utf8 ( p->cmnt, jp, h.cmnt ) ) {
        return MZDSK_QD_ERR_NAME;
    }

    const en_MZDSK_QD_RES res = mzdsk_qd_set_header ( doc, index, &h );
    if ( res != MZDSK_QD_OK ) {
        p->error = panel_qd_res_reason ( res, doc->lib_err );
        return res;
    }
    p->error = NULL;

    const int row = p->row;
    const int charset = p->charset;
    p->open = false;
    p->row = -1;
    p->hdr.file_idx = -1;
    qd_reload ( d, doc, charset );
    panel_dir_select_only ( &d->dir, d->selected, row );
    return MZDSK_QD_OK;
}


void panel_qd_summary_text ( const st_PANEL_QD_INFO_DATA *info, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !info || !info->is_loaded ) return;

    if ( !info->space_ok ) {
        char v[PANEL_QD_INFO_VALUE_MAX];
        panel_qd_info_space_value ( info, PANEL_QD_SPACE_ROW_FREE, v, sizeof ( v ) );
        snprintf ( buf, size, "%s: %s", _ ( panel_qd_info_space_label ( PANEL_QD_SPACE_ROW_FREE ) ), v );
        return;
    }

    static const int rows[3] = { PANEL_QD_SPACE_ROW_FREE, PANEL_QD_SPACE_ROW_LARGEST, PANEL_QD_SPACE_ROW_FILES_LEFT };
    size_t len = 0;
    for ( int i = 0; i < 3 && len < size; i++ ) {
        char v[PANEL_QD_INFO_VALUE_MAX];
        panel_qd_info_space_value ( info, rows[i], v, sizeof ( v ) );
        const int w = snprintf ( buf + len, size - len, "%s%s: %s", i ? ", " : "",
                                 _ ( panel_qd_info_space_label ( rows[i] ) ), v );
        if ( w < 0 ) break;
        len += (size_t) w;
    }
    if ( info->blocked && len < size ) {
        char v[PANEL_QD_INFO_VALUE_MAX];
        panel_qd_info_space_value ( info, PANEL_QD_SPACE_ROW_LIMIT, v, sizeof ( v ) );
        snprintf ( buf + len, size - len, ", %s", v );
    }
}


unsigned panel_qd_hidden_columns ( float table_w, const float *fixed_w, float other_w, float name_min )
{
    if ( !fixed_w ) return 0;
    static const int order[3] = { PANEL_QD_COL_BLOCKS, PANEL_QD_COL_EXEC, PANEL_QD_COL_START };
    unsigned hidden = 0;
    for ( int step = 0; step <= 3; step++ ) {
        float need = other_w + name_min;
        for ( int c = 0; c < PANEL_QD_COL_COUNT; c++ ) {
            if ( c == PANEL_QD_COL_NAME || ( hidden & ( 1u << c ) ) ) continue;
            need += fixed_w[c];
        }
        if ( need <= table_w || step == 3 ) break;
        hidden |= 1u << order[step];
    }
    return hidden;
}


/* ------------------------------------------------------------------------
 * Replace
 * ------------------------------------------------------------------------ */


/**
 * @brief Znovu naplní model po úpravě a vybere jeden soubor (skrytý filtrem se nevybere).
 * @param d     Model.
 * @param doc   Dokument po úpravě.
 * @param index Pořadí souboru na disku od 0.
 */
static void qd_reload_select ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc, uint32_t index )
{
    qd_reload ( d, doc, d->name_jp ? MZDSK_NAME_CHARSET_JP_UTF8 : MZDSK_NAME_CHARSET_EU_UTF8 );
    if ( index < (uint32_t) d->file_count ) panel_dir_select_only ( &d->dir, d->selected, (int) index );
}


en_MZDSK_QD_RES panel_qd_replace_mzf ( st_MZDSK_QD_DOC *doc, uint32_t index, const char *path )
{
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    st_MZF *mzf = qd_load_mzf ( path );
    if ( !mzf ) return MZDSK_QD_ERR_IO;
    const en_MZDSK_QD_RES res = mzdsk_qd_replace_mzf ( doc, index, mzf, QD_CONV_PLAIN );
    mzf_free ( mzf );
    return res;
}


en_MZDSK_QD_RES panel_qd_replace_file ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, uint32_t index, const char *path )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    const en_MZDSK_QD_RES res = panel_qd_replace_mzf ( doc, index, path );
    if ( res == MZDSK_QD_OK ) qd_reload_select ( d, doc, index );
    return res;
}


en_MZDSK_QD_RES panel_qd_replace_prepare ( st_PANEL_QD_DATA *d, const char *path )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_REPLACE *r = &d->dlg.replace;
    r->open = false;
    if ( !qd_row_ok ( d, r->row ) ) return MZDSK_QD_ERR_INDEX;
    if ( !path || strlen ( path ) >= sizeof ( r->path ) ) return MZDSK_QD_ERR_IO;
    st_MZF *mzf = qd_load_mzf ( path );
    if ( !mzf ) return MZDSK_QD_ERR_IO;
    r->new_size = mzf->header.fsize;
    mzf_free ( mzf );
    snprintf ( r->path, sizeof ( r->path ), "%s", path );
    r->open = true;
    return MZDSK_QD_OK;
}


const char *panel_qd_exists_note ( bool can_replace )
{
    if ( can_replace ) {
        return _ ( "Auto rename keeps both files: the new one gets a ~N suffix. Replace keeps the name and position "
                   "of the file on the disk." );
    }
    return _ ( "Auto rename keeps both files: the new one gets a ~N suffix." );
}


/* ------------------------------------------------------------------------
 * Change order
 * ------------------------------------------------------------------------ */


bool panel_qd_order_open ( st_PANEL_QD_DATA *d )
{
    if ( !panel_qd_action_enabled ( d, PANEL_QD_ACT_ORDER, false, NULL ) ) return false;
    st_PANEL_QD_ORDER *o = &d->dlg.order;
    o->n = d->file_count;
    for ( int i = 0; i < o->n; i++ ) o->order[i] = i;
    const int row = panel_dir_single_selected ( &d->dir, d->selected );
    o->sel = row >= 0 ? row : 0;
    o->error = NULL;
    o->scroll_frames = PANEL_QD_ORDER_SCROLL_FRAMES;
    o->open = true;
    return true;
}


bool panel_qd_order_move ( st_PANEL_QD_DATA *d, int delta )
{
    if ( !d || !d->dlg.order.open ) return false;
    st_PANEL_QD_ORDER *o = &d->dlg.order;
    bool moved = false;
    const int step = delta < 0 ? -1 : 1;
    for ( ; delta != 0 && o->sel + step >= 0 && o->sel + step < o->n; delta -= step ) {
        const int v = o->order[o->sel];
        o->order[o->sel] = o->order[o->sel + step];
        o->order[o->sel + step] = v;
        o->sel += step;
        moved = true;
    }
    if ( moved ) o->error = NULL;
    return moved;
}


bool panel_qd_order_changed ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return false;
    for ( int i = 0; i < d->dlg.order.n; i++ ) {
        if ( d->dlg.order.order[i] != i ) return true;
    }
    return false;
}


en_MZDSK_QD_RES panel_qd_order_apply ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_ORDER *o = &d->dlg.order;
    if ( o->n < 1 || o->n != d->file_count ) return MZDSK_QD_ERR_INDEX;

    uint32_t perm[PANEL_QD_MAX_FILES];
    for ( int i = 0; i < o->n; i++ ) perm[i] = d->files[o->order[i]].index;
    const uint32_t rev = doc->revision;
    const en_MZDSK_QD_RES res = mzdsk_qd_reorder ( doc, perm, (uint32_t) o->n );
    if ( res != MZDSK_QD_OK ) {
        /* modál zůstane otevřený s rozpracovaným pořadím */
        o->error = panel_qd_res_reason ( res, doc->lib_err );
        o->open = true;
        return res;
    }
    if ( doc->revision != rev ) {
        /* výběr a kotva jdou za svými soubory */
        bool sel[PANEL_QD_MAX_FILES];
        int anchor = -1;
        const int n = o->n;
        for ( int i = 0; i < n; i++ ) {
            sel[i] = d->selected[o->order[i]];
            if ( o->order[i] == d->dir.anchor ) anchor = i;
        }
        const int charset = d->name_jp ? MZDSK_NAME_CHARSET_JP_UTF8 : MZDSK_NAME_CHARSET_EU_UTF8;
        qd_reload ( d, doc, charset );
        for ( int i = 0; i < n && i < d->file_count; i++ ) d->selected[i] = sel[i];
        panel_qd_dir_update ( d, charset );
        if ( anchor >= 0 && anchor < d->file_count && d->dir.visible[anchor] ) d->dir.anchor = anchor;
        d->dir.scroll_to_selected = true;
    }
    memset ( &d->dlg.order, 0, sizeof ( d->dlg.order ) );
    return MZDSK_QD_OK;
}


/* ------------------------------------------------------------------------
 * Put raw data
 * ------------------------------------------------------------------------ */


bool panel_qd_parse_number ( const char *text, uint32_t max, uint32_t *out )
{
    if ( !text ) return false;
    const char *p = text;
    while ( *p == ' ' ) p++;
    size_t n = strlen ( p );
    while ( n > 0 && p[n - 1] == ' ' ) n--;

    uint32_t base = 10;
    if ( n > 2 && p[0] == '0' && ( p[1] == 'x' || p[1] == 'X' ) ) {
        base = 16;
        p += 2;
        n -= 2;
    } else if ( n > 1 && ( p[n - 1] == 'h' || p[n - 1] == 'H' ) ) {
        base = 16;
        n--;
    }
    if ( n == 0 ) return false;

    uint64_t v = 0;
    for ( size_t i = 0; i < n; i++ ) {
        uint32_t digit;
        if ( p[i] >= '0' && p[i] <= '9' ) digit = (uint32_t) ( p[i] - '0' );
        else if ( p[i] >= 'a' && p[i] <= 'f' ) digit = (uint32_t) ( p[i] - 'a' ) + 10;
        else if ( p[i] >= 'A' && p[i] <= 'F' ) digit = (uint32_t) ( p[i] - 'A' ) + 10;
        else return false;
        if ( digit >= base ) return false;
        v = v * base + digit;
        /* kontrola po každé číslici: hodnota nepřeteče */
        if ( v > max ) return false;
    }
    if ( out ) *out = (uint32_t) v;
    return true;
}


const char *panel_qd_put_raw_invalid_reason ( const char *name, bool jp, const char *type, const char *start,
                                              const char *exec, long long size )
{
    if ( size < 0 ) return N_ ( "The file cannot be read." );
    if ( size > PANEL_QD_RAW_MAX ) return PANEL_QD_TOO_LONG_REASON;
    const char *why = panel_qd_name_invalid_reason ( name, jp );
    if ( why ) return why;
    if ( !panel_qd_parse_number ( type, 0xFF, NULL ) ) return N_ ( "Type must be 00h to FFh." );
    if ( !panel_qd_parse_number ( start, 0xFFFF, NULL ) || !panel_qd_parse_number ( exec, 0xFFFF, NULL ) ) {
        return N_ ( "Address must be 0000h to FFFFh." );
    }
    return NULL;
}


en_MZDSK_QD_RES panel_qd_put_raw ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, const char *path, const char *name,
                                   const char *type, const char *start, const char *exec )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    if ( !path || !path[0] ) return MZDSK_QD_ERR_IO;
    uint8_t mz_name[MZDSK_QD_NAME_SIZE];
    uint32_t v[3];
    if ( panel_qd_name_invalid_reason ( name, d->name_jp )
         || mzdsk_qd_name_from_utf8 ( name, d->name_jp, mz_name ) != MZDSK_QD_OK
         || !panel_qd_parse_number ( type, 0xFF, &v[0] )
         || !panel_qd_parse_number ( start, 0xFFFF, &v[1] )
         || !panel_qd_parse_number ( exec, 0xFFFF, &v[2] ) ) {
        return MZDSK_QD_ERR_NAME;
    }

    uint8_t *data = NULL;
    uint32_t len = 0;
    if ( mzdsk_qd_fs_read_file ( path, PANEL_QD_RAW_MAX, &data, &len ) != 0 ) {
        return errno == EFBIG ? MZDSK_QD_ERR_LIMIT : MZDSK_QD_ERR_IO;
    }
    const en_MZDSK_QD_RES res = mzdsk_qd_put_raw ( doc, mz_name, (uint8_t) v[0], (uint16_t) v[1], (uint16_t) v[2],
                                                   data, len );
    free ( data );
    if ( res != MZDSK_QD_OK ) return res;
    qd_reload_select ( d, doc, doc->dir.n_entries - 1 );
    d->dir.scroll_to_selected = true;
    return MZDSK_QD_OK;
}


/**
 * @brief Část cesty za posledním oddělovačem adresářů.
 * @param path Cesta.
 * @return Ukazatel dovnitř @p path.
 */
static const char *qd_base_name ( const char *path )
{
    const char *base = path;
    for ( const char *p = path; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) base = p + 1;
    }
    return base;
}


bool panel_qd_raw_open ( st_PANEL_QD_DATA *d, const char *path )
{
    if ( !d || !path || !path[0] || strlen ( path ) >= sizeof ( d->dlg.raw.path ) ) return false;
    st_PANEL_QD_RAW *r = &d->dlg.raw;
    memset ( r, 0, sizeof ( *r ) );
    snprintf ( r->path, sizeof ( r->path ), "%s", path );
    if ( !mzdisk_fs_stat ( path, NULL, NULL, &r->size ) ) r->size = -1;
    snprintf ( r->type, sizeof ( r->type ), "%s", PANEL_QD_RAW_TYPE_DEFAULT );
    snprintf ( r->start, sizeof ( r->start ), "%s", PANEL_QD_RAW_ADDR_DEFAULT );
    snprintf ( r->exec, sizeof ( r->exec ), "%s", PANEL_QD_RAW_ADDR_DEFAULT );

    /* jméno souboru bez přípony, nejvýš 16 znaků (ne bajtů UTF-8) */
    const char *base = qd_base_name ( path );
    const char *dot = strrchr ( base, '.' );
    const size_t end = dot && dot != base ? (size_t) ( dot - base ) : strlen ( base );
    size_t len = 0;
    for ( int chars = 0; len < end && chars < MZDSK_QD_NAME_MAX; chars++ ) {
        const int cl = qd_utf8_len ( (const unsigned char *) base + len );
        if ( cl == 0 || len + (size_t) cl >= sizeof ( r->name ) ) break;
        len += (size_t) cl;
    }
    memcpy ( r->name, base, len );
    r->name[len] = '\0';
    if ( panel_qd_name_invalid_reason ( r->name, d->name_jp ) ) r->name[0] = '\0';
    r->open = true;
    return true;
}


const char *panel_qd_raw_error ( const st_PANEL_QD_DATA *d )
{
    if ( !d ) return NULL;
    const st_PANEL_QD_RAW *r = &d->dlg.raw;
    const char *why = panel_qd_put_raw_invalid_reason ( r->name, d->name_jp, r->type, r->start, r->exec, r->size );
    return why ? why : r->error;
}


en_MZDSK_QD_RES panel_qd_raw_submit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_RAW *r = &d->dlg.raw;
    const en_MZDSK_QD_RES res = panel_qd_put_raw ( d, doc, r->path, r->name, r->type, r->start, r->exec );
    if ( res == MZDSK_QD_OK ) {
        memset ( r, 0, sizeof ( *r ) );
        return res;
    }
    /* soubor mohl od otevření formuláře narůst: důvod podle skutečného výsledku */
    if ( res == MZDSK_QD_ERR_LIMIT ) r->error = PANEL_QD_TOO_LONG_REASON;
    else r->error = panel_qd_res_reason ( res, doc->lib_err );
    r->open = true;
    return res;
}


/* ------------------------------------------------------------------------
 * Export MZT
 * ------------------------------------------------------------------------ */


en_MZDSK_QD_RES panel_qd_export_mzt ( const st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc, en_MZDISK_TARGET target,
                                      const char *path, uint32_t *n_files, uint32_t *lost_extra )
{
    if ( n_files ) *n_files = 0;
    if ( lost_extra ) *lost_extra = 0;
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    if ( target != MZDISK_TARGET_OK ) return MZDSK_QD_ERR_SAME_PATH;

    uint32_t idx[PANEL_QD_MAX_FILES];
    uint32_t n = 0;
    for ( int i = 0; i < d->file_count; i++ ) {
        if ( d->dir.visible[i] && d->selected[i] ) idx[n++] = d->files[i].index;
    }
    const en_MZDSK_QD_RES res = mzdsk_qd_export_mzt ( doc, idx, n, path, lost_extra );
    if ( res == MZDSK_QD_OK && n_files ) *n_files = n;
    return res;
}


void panel_qd_mzt_file_name ( const st_PANEL_QD_DATA *d, const char *image_path, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    char base[256] = "";
    const int row = d ? panel_dir_single_selected ( &d->dir, d->selected ) : -1;
    if ( row >= 0 ) panel_qd_host_file_name ( &d->files[row], d->name_jp, base, sizeof ( base ) );
    else if ( image_path ) snprintf ( base, sizeof ( base ), "%s", qd_base_name ( image_path ) );
    char *dot = strrchr ( base, '.' );
    if ( dot && dot != base ) *dot = '\0';
    snprintf ( out, size, "%s.mzt", base[0] ? base : "files" );
}


/* ------------------------------------------------------------------------
 * Import MZT
 * ------------------------------------------------------------------------ */


int panel_qd_name_matches ( const st_MZDSK_QD_DOC *doc, const uint8_t *name, uint32_t *first )
{
    if ( !doc || !doc->dir_ok || !name ) return 0;
    int n = 0;
    uint32_t from = 0;
    while ( from < doc->dir.n_entries ) {
        /* zbytek výpisu se hledá stejným pravidlem knihovny jako celý */
        st_QD_DIR rest = doc->dir;
        rest.entries += from;
        rest.n_entries -= from;
        const int found = qd_dir_find ( &rest, name );
        if ( found < 0 ) break;
        if ( n == 0 && first ) *first = from + (uint32_t) found;
        n++;
        from += (uint32_t) found + 1;
    }
    return n;
}


/**
 * @brief Uvolní rozpracovaný import MZT.
 * @param m Import; NULL = nic.
 */
static void qd_mzt_free ( st_PANEL_QD_MZT *m )
{
    if ( !m ) return;
    mzdsk_qd_mzt_free ( &m->rec );
    mzdsk_qd_doc_free ( &m->work );
    free ( m->act );
    free ( m->replaced );
    free ( m->data );
    free ( m );
}


void panel_qd_mzt_cancel ( st_PANEL_QD_DATA *d )
{
    if ( !d ) return;
    qd_mzt_free ( d->dlg.mzt );
    d->dlg.mzt = NULL;
    d->dlg.mzt_apply_all = false;
}


en_MZDSK_QD_RES panel_qd_mzt_begin ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc, const char *path )
{
    if ( !d || !doc ) return MZDSK_QD_ERR_LIB;
    panel_qd_mzt_cancel ( d );
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !path || !path[0] ) return MZDSK_QD_ERR_IO;

    st_PANEL_QD_MZT *m = (st_PANEL_QD_MZT *) calloc ( 1, sizeof ( *m ) );
    if ( !m ) return MZDSK_QD_ERR_LIB;
    en_MZDSK_QD_RES res = MZDSK_QD_OK;
    if ( mzdsk_qd_fs_read_file ( path, MZDSK_QD_LOAD_MAX, &m->data, &m->size ) != 0 ) {
        res = errno == EFBIG ? MZDSK_QD_ERR_LIMIT : MZDSK_QD_ERR_IO;
    }
    if ( res == MZDSK_QD_OK ) res = mzdsk_qd_mzt_parse ( m->data, m->size, &m->rec );
    if ( res == MZDSK_QD_OK ) res = mzdsk_qd_doc_clone ( doc, &m->work );
    if ( res == MZDSK_QD_OK ) {
        m->revision = doc->revision;
        m->base = doc->dir.n_entries;
        m->act = (en_MZDSK_QD_ITEM *) calloc ( m->rec.n, sizeof ( *m->act ) );
        m->replaced = (bool *) calloc ( m->base ? m->base : 1, sizeof ( *m->replaced ) );
        if ( !m->act || !m->replaced ) res = MZDSK_QD_ERR_LIB;
    }
    if ( res != MZDSK_QD_OK ) {
        qd_mzt_free ( m );
        return res;
    }
    d->dlg.mzt = m;
    return MZDSK_QD_OK;
}


/**
 * @brief Rozhodne záznam `pos` a provede ho na pracovní kopii.
 *
 * Když záznam nejde provést (málo místa), další se už nezkouší: akce zůstane
 * zapsaná a stejnou chybu na stejném záznamu ohlásí panel_qd_mzt_commit().
 *
 * @param m   Import, `pos` < `rec.n`.
 * @param act Akce.
 * @post `pos` je o jeden dál, nebo na konci (`rec.n`).
 */
static void qd_mzt_decide ( st_PANEL_QD_MZT *m, en_MZDSK_QD_ITEM act )
{
    const uint8_t *rec = m->data + m->rec.offset[m->pos];
    const uint32_t len = MZF_HEADER_SIZE + ( rec[0x12] | ( (uint32_t) rec[0x13] << 8 ) );
    m->act[m->pos] = act;
    if ( act != MZDSK_QD_ITEM_SKIP ) {
        uint32_t found = 0;
        const bool replace = act == MZDSK_QD_ITEM_REPLACE && panel_qd_name_matches ( &m->work, rec + 1, &found ) == 1;
        if ( mzdsk_qd_put_mzt ( &m->work, rec, len, QD_CONV_PLAIN, &act, NULL ) != MZDSK_QD_OK ) {
            m->pos = m->rec.n;
            return;
        }
        if ( replace && found < m->base ) m->replaced[found] = true;
    }
    m->pos++;
}


bool panel_qd_mzt_next_collision ( st_PANEL_QD_DATA *d )
{
    st_PANEL_QD_MZT *m = d ? d->dlg.mzt : NULL;
    if ( !m ) return false;
    while ( !m->asking && m->pos < m->rec.n ) {
        const uint8_t *name = m->data + m->rec.offset[m->pos] + 1;
        uint32_t found = 0;
        const int count = panel_qd_name_matches ( &m->work, name, &found );
        if ( count == 0 ) {
            qd_mzt_decide ( m, MZDSK_QD_ITEM_PUT );
            continue;
        }
        const bool can = count == 1 && found < m->base && !m->replaced[found];
        if ( m->has_all && m->act_all != MZDSK_QD_ITEM_REPLACE ) {
            qd_mzt_decide ( m, m->act_all );
        } else if ( m->has_all && count == 1 ) {
            /* jediný soubor toho jména zapsal sám import: nepřepíše se */
            qd_mzt_decide ( m, can ? MZDSK_QD_ITEM_REPLACE : MZDSK_QD_ITEM_RENAME );
        } else {
            memcpy ( m->name, name, sizeof ( m->name ) );
            m->can_replace = can;
            m->asking = true;
        }
    }
    return m->asking;
}


bool panel_qd_mzt_choose ( st_PANEL_QD_DATA *d, en_MZDSK_QD_ITEM act, bool apply_all )
{
    st_PANEL_QD_MZT *m = d ? d->dlg.mzt : NULL;
    if ( !m || !m->asking ) return false;
    if ( act != MZDSK_QD_ITEM_SKIP && act != MZDSK_QD_ITEM_RENAME && act != MZDSK_QD_ITEM_REPLACE ) return false;
    if ( act == MZDSK_QD_ITEM_REPLACE && !m->can_replace ) return false;
    if ( apply_all ) {
        m->has_all = true;
        m->act_all = act;
    }
    m->asking = false;
    qd_mzt_decide ( m, act );
    return true;
}


en_MZDSK_QD_RES panel_qd_mzt_commit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, st_PANEL_QD_MZT_RESULT *out )
{
    if ( !out ) return MZDSK_QD_ERR_LIB;
    memset ( out, 0, sizeof ( *out ) );
    st_PANEL_QD_MZT *m = d ? d->dlg.mzt : NULL;
    if ( !m || !doc || m->asking || m->pos < m->rec.n ) {
        out->reason = mzdisk_dlg_qd_res_reason ( MZDSK_QD_ERR_LIB );
        panel_qd_mzt_cancel ( d );
        return MZDSK_QD_ERR_LIB;
    }
    out->total = m->rec.n;
    if ( doc->revision != m->revision ) {
        out->reason = N_ ( "The disk changed in the meantime. Start the import again." );
        panel_qd_mzt_cancel ( d );
        return MZDSK_QD_ERR_VERIFY;
    }

    st_MZDSK_QD_MZT_REPORT rep;
    const en_MZDSK_QD_RES res = mzdsk_qd_put_mzt ( doc, m->data, m->size, QD_CONV_PLAIN, m->act, &rep );
    if ( res == MZDSK_QD_OK ) {
        out->added = rep.added;
        out->replaced = rep.replaced;
        out->skipped = rep.skipped;
        out->lost_comment = rep.lost_comment;
        out->skipped_speed = m->rec.skipped_speed;
    } else {
        out->reason = panel_qd_res_reason ( res, doc->lib_err );
        if ( rep.failed_record < m->rec.n ) {
            out->failed_record = (int) rep.failed_record + 1;
            memcpy ( out->failed_name, m->data + m->rec.offset[rep.failed_record] + 1, sizeof ( out->failed_name ) );
        }
    }
    const bool changed = doc->revision != m->revision;
    panel_qd_mzt_cancel ( d );
    if ( changed ) qd_reload ( d, doc, d->name_jp ? MZDSK_NAME_CHARSET_JP_UTF8 : MZDSK_NAME_CHARSET_EU_UTF8 );
    return res;
}


/**
 * @brief Přidá odstavec ke zprávě po importu nebo exportu MZT a zprávu otevře.
 * @param d     Model.
 * @param title Titulek (msgid).
 * @param fmt   Přeložený formát s jedním %u.
 * @param n     Počet.
 */
static void qd_note_add ( st_PANEL_QD_DATA *d, const char *title, const char *fmt, uint32_t n )
{
    st_PANEL_QD_DLG *g = &d->dlg;
    const size_t len = strlen ( g->note );
    if ( len + 2 >= sizeof ( g->note ) ) return;
    char line[512];
    snprintf ( line, sizeof ( line ), fmt, (unsigned) n );
    snprintf ( g->note + len, sizeof ( g->note ) - len, "%s%s", len ? "\n\n" : "", line );
    g->note_title = title;
    g->note_open = true;
}


void panel_qd_note_import ( st_PANEL_QD_DATA *d, const st_PANEL_QD_MZT_RESULT *r )
{
    if ( !d || !r ) return;
    d->dlg.note[0] = '\0';
    d->dlg.note_open = false;
    const char *title = N_ ( "Import MZT" );
    if ( r->skipped_speed ) {
        qd_note_add ( d, title, ngettext ( "%u tape speed header (CMTSPEED) was skipped; a Quick Disk does not use it.",
                                           "%u tape speed headers (CMTSPEED) were skipped; a Quick Disk does not use them.",
                                           (unsigned long) r->skipped_speed ), r->skipped_speed );
    }
    if ( r->lost_comment ) {
        qd_note_add ( d, title,
                      ngettext ( "%u file lost the end of its MZF comment; a Quick Disk header keeps only the first 38 bytes.",
                                 "%u files lost the end of their MZF comment; a Quick Disk header keeps only the first 38 bytes.",
                                 (unsigned long) r->lost_comment ), r->lost_comment );
    }
}


void panel_qd_note_export ( st_PANEL_QD_DATA *d, uint32_t lost_extra )
{
    if ( !d || lost_extra == 0 ) return;
    d->dlg.note[0] = '\0';
    qd_note_add ( d, N_ ( "Export MZT" ),
                  ngettext ( "%u file has non-zero header bytes 12h or 13h, which MZT cannot store.",
                             "%u files have non-zero header bytes 12h or 13h, which MZT cannot store.",
                             (unsigned long) lost_extra ), lost_extra );
}
