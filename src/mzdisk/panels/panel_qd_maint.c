/**
 * @file panel_qd_maint.c
 * @brief Panel Maintenance pro Quick Disk: model karet Check, Convert copy, Compact, Recover, Expert a Format (viz panel_qd_maint.h).
 *
 * Obsah potvrzení Formatu, zprávy převodu a Compact odpovídá CLI
 * (`src/tools/mzdsk-qd/mzdsk_qd_tool.c`, cmd_format(), print_convert_report() a print_compact_report());
 * GUI kód CLI nelinkuje, logika je tu převzatá do modelu s překladem textů.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panel_qd_maint.h"
#include "libs/qd/qd_mzq.h"
#include "libs/qd/qd_qdf.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "panels/panel_qd.h"
#include "dialogs.h"
#include "i18n.h"


void panel_qd_maint_reset ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    qd_image_free ( &d->conv_img );
    qd_image_free ( &d->copy_img );
    panel_qd_maint_recover_discard ( d );
    memset ( d, 0, sizeof ( *d ) );
}


void panel_qd_maint_dlg_release ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    panel_qd_maint_convert_discard ( d );
    d->conv_open = false;
    d->format_open = false;
    d->conv_open_new = false;
    panel_qd_maint_copy_discard ( d );
    panel_qd_maint_recover_discard ( d );
    d->compact_open = false;
    d->compact_ready = false;
    for ( int i = 0; i < PANEL_QD_MAINT_COPY_OPS; i++ ) {
        d->copy_open[i] = false;
        d->saved[i].open_new = false;
    }
}


/* ------------------------------------------------------------------------
 * Check
 * ------------------------------------------------------------------------ */


int panel_qd_maint_check ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return PANEL_QD_MAINT_CHECK_ERROR;
    if ( !doc || !doc->img.data || doc->img.size == 0 ) {
        panel_qd_info_load ( &d->check, NULL );
        d->check_revision = doc ? doc->revision : 0;
        d->check_state = PANEL_QD_MAINT_CHECK_ERROR;
        return d->check_state;
    }
    /* dokument drží výpis a nálezy vždy podle aktuálních bajtů (mzdsk_qd_doc_refresh() po každé změně);
       snímek modelu Info je tedy kontrola bez zásahu do dokumentu */
    panel_qd_info_load ( &d->check, doc );
    d->check_revision = doc->revision;
    d->check_state = mzdsk_qd_doc_is_clean ( doc ) ? PANEL_QD_MAINT_CHECK_CLEAN : PANEL_QD_MAINT_CHECK_FINDINGS;
    return d->check_state;
}


int panel_qd_maint_check_tone ( const st_PANEL_QD_MAINT_DATA *d, int *count )
{
    if ( count ) *count = 0;
    if ( !d ) return PANEL_QD_MAINT_TONE_FAILED;
    switch ( d->check_state ) {
        case PANEL_QD_MAINT_CHECK_CLEAN:
            return PANEL_QD_MAINT_TONE_OK;
        case PANEL_QD_MAINT_CHECK_FINDINGS:
            if ( count ) *count = d->check.n_findings;
            return PANEL_QD_MAINT_TONE_WARN;
        default:
            return PANEL_QD_MAINT_TONE_FAILED;
    }
}


bool panel_qd_maint_check_current ( const st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d || !doc ) return false;
    return d->check_state != PANEL_QD_MAINT_CHECK_NONE && d->check_revision == doc->revision;
}


void panel_qd_maint_check_summary ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;

    char files[32], blocks[32];
    if ( d->check.dir_ok ) {
        snprintf ( files, sizeof ( files ), "%u", (unsigned) d->check.files );
        snprintf ( blocks, sizeof ( blocks ), "%u", (unsigned) d->check.blocks );
    } else {
        snprintf ( files, sizeof ( files ), "%s", _ ( "Unknown" ) );
        snprintf ( blocks, sizeof ( blocks ), "%s", _ ( "Unknown" ) );
    }
    switch ( d->check_state ) {
        case PANEL_QD_MAINT_CHECK_CLEAN:
            snprintf ( buf, size, _ ( "No findings: %s files, %s blocks." ), files, blocks );
            break;
        case PANEL_QD_MAINT_CHECK_FINDINGS:
            snprintf ( buf, size,
                       ngettext ( "%d finding: %s files, %s blocks.", "%d findings: %s files, %s blocks.",
                                  (unsigned long) d->check.n_findings ),
                       d->check.n_findings, files, blocks );
            break;
        case PANEL_QD_MAINT_CHECK_ERROR:
            snprintf ( buf, size, "%s", _ ( "Check could not run: the image has no data." ) );
            break;
        default:
            break;
    }
}


/* ------------------------------------------------------------------------
 * Convert copy
 * ------------------------------------------------------------------------ */


/**
 * @brief Jméno formátu obrazu pro zprávu ("QDF", "MZQ", jinak "?"); nepřekládá se.
 * @param format en_QD_FORMAT.
 * @return Statický řetězec.
 */
static const char *format_name ( int format )
{
    if ( format == QD_FORMAT_QDF ) return "QDF";
    if ( format == QD_FORMAT_MZQ ) return "MZQ";
    return "?";
}


en_QD_FORMAT panel_qd_maint_convert_target ( const st_MZDSK_QD_DOC *doc )
{
    if ( !doc ) return QD_FORMAT_UNKNOWN;
    if ( doc->img.format == QD_FORMAT_QDF ) return QD_FORMAT_MZQ;
    if ( doc->img.format == QD_FORMAT_MZQ ) return QD_FORMAT_QDF;
    return QD_FORMAT_UNKNOWN;
}


const char *panel_qd_maint_format_ext ( int format )
{
    if ( format == QD_FORMAT_QDF ) return ".qdf";
    if ( format == QD_FORMAT_MZQ ) return ".mzq";
    return "";
}


void panel_qd_maint_convert_discard ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    qd_image_free ( &d->conv_img );
    memset ( &d->conv_img, 0, sizeof ( d->conv_img ) );
    d->conv_ready = false;
    d->conv_accept = false;
    d->conv_reopen = false;
}


void panel_qd_maint_convert_reopen_later ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    d->conv_reopen = d->conv_ready;
}


bool panel_qd_maint_convert_reopen_poll ( st_PANEL_QD_MAINT_DATA *d, bool blocked )
{
    if ( !d || !d->conv_reopen ) return false;
    if ( !d->conv_ready ) {
        d->conv_reopen = false;
        return false;
    }
    if ( blocked ) return false;
    d->conv_reopen = false;
    d->conv_open = true;
    return true;
}


en_MZDSK_QD_RES panel_qd_maint_convert_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    panel_qd_maint_convert_discard ( d );
    memset ( &d->conv_info, 0, sizeof ( d->conv_info ) );
    d->conv_reason = NULL;

    const en_QD_FORMAT to = panel_qd_maint_convert_target ( doc );
    d->conv_from = doc ? (int) doc->img.format : (int) QD_FORMAT_UNKNOWN;
    d->conv_to = (int) to;
    d->conv_revision = doc ? doc->revision : 0;
    if ( !doc || to == QD_FORMAT_UNKNOWN ) {
        d->conv_info.lib_err = QD_ERROR_ARG;
        d->conv_prep_res = MZDSK_QD_ERR_LIB;
        return d->conv_prep_res;
    }

    /* mzdsk_qd_convert() výstup na začátku vynuluje a při chybě ho nechá vynulovaný */
    d->conv_prep_res = mzdsk_qd_convert ( doc, to, &d->conv_img, &d->conv_info );
    d->conv_ready = ( d->conv_prep_res == MZDSK_QD_OK );
    return d->conv_prep_res;
}


bool panel_qd_maint_convert_needs_accept ( const st_PANEL_QD_MAINT_DATA *d )
{
    return d && d->conv_ready && d->conv_info.needs_accept;
}


bool panel_qd_maint_convert_can_save ( const st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d || !d->conv_ready ) return false;
    return !d->conv_info.needs_accept || d->conv_accept;
}


/**
 * @brief Přidá řádek zprávy s číselnou hodnotou.
 * @param rows  Pole řádků.
 * @param n     Počet zapsaných řádků (zvýší se).
 * @param max   Kapacita.
 * @param label Popisek (msgid).
 * @param value Hodnota.
 */
static void conv_row_u ( st_PANEL_QD_MAINT_ROW *rows, int *n, int max, const char *label, uint32_t value )
{
    if ( *n >= max ) return;
    rows[*n].label = label;
    rows[*n].loss = false;
    snprintf ( rows[*n].value, sizeof ( rows[*n].value ), "%u", (unsigned) value );
    ( *n )++;
}


/**
 * @brief Přidá řádek s počtem ztracených dat, nenulový s příznakem ztráty.
 * @param rows  Pole řádků.
 * @param n     Počet zapsaných řádků (zvýší se).
 * @param max   Kapacita.
 * @param label Popisek (msgid).
 * @param value Počet ztracených bloků nebo bajtů.
 */
static void conv_row_loss ( st_PANEL_QD_MAINT_ROW *rows, int *n, int max, const char *label, uint32_t value )
{
    if ( *n >= max ) return;
    conv_row_u ( rows, n, max, label, value );
    rows[*n - 1].loss = value > 0;
}


/**
 * @brief Přidá řádek zprávy s textovou hodnotou.
 * @param rows  Pole řádků.
 * @param n     Počet zapsaných řádků (zvýší se).
 * @param max   Kapacita.
 * @param label Popisek (msgid).
 * @param value Hodnota (už přeložená, nebo nepřekládaná).
 */
static void conv_row_s ( st_PANEL_QD_MAINT_ROW *rows, int *n, int max, const char *label, const char *value )
{
    if ( *n >= max ) return;
    rows[*n].label = label;
    rows[*n].loss = false;
    snprintf ( rows[*n].value, sizeof ( rows[*n].value ), "%s", value );
    ( *n )++;
}


int panel_qd_maint_convert_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max )
{
    if ( !d || !rows || max <= 0 || !d->conv_ready ) return 0;
    const st_QD_CONV_REPORT *r = &d->conv_info.rep;
    int n = 0;
    char conv[32];
    snprintf ( conv, sizeof ( conv ), "%s -> %s", format_name ( d->conv_from ), format_name ( d->conv_to ) );
    conv_row_s ( rows, &n, max, N_ ( "Conversion" ), conv );
    conv_row_u ( rows, &n, max, N_ ( "Blocks in" ), r->blocks_in );
    conv_row_u ( rows, &n, max, N_ ( "Blocks out" ), r->blocks_out );
    snprintf ( conv, sizeof ( conv ), _ ( "%u B" ), (unsigned) d->conv_img.size );
    conv_row_s ( rows, &n, max, N_ ( "Result size" ), conv );
    if ( r->dropped ) conv_row_loss ( rows, &n, max, N_ ( "Truncated block dropped (in the count)" ), r->dropped );
    if ( r->extra_dropped ) {
        conv_row_loss ( rows, &n, max, N_ ( "Truncated block dropped (after the count)" ), r->extra_dropped );
    }
    if ( r->bad_tails ) conv_row_u ( rows, &n, max, N_ ( "Bad tails made valid" ), r->bad_tails );
    if ( r->extra_bad_tails ) conv_row_u ( rows, &n, max, N_ ( "Bad tails after the count" ), r->extra_bad_tails );
    if ( r->raw_blocks ) conv_row_u ( rows, &n, max, N_ ( "Raw blocks (unknown marker)" ), r->raw_blocks );
    if ( d->conv_info.unknown_dropped ) {
        conv_row_loss ( rows, &n, max, N_ ( "Unknown bytes dropped" ), d->conv_info.unknown_dropped );
    }
    if ( r->stray_bytes ) conv_row_u ( rows, &n, max, N_ ( "Non-zero bytes outside blocks (not converted)" ), r->stray_bytes );
    if ( r->layout_differs ) conv_row_s ( rows, &n, max, N_ ( "Block layout" ), _ ( "Differs from the source" ) );
    conv_row_s ( rows, &n, max, N_ ( "Data loss" ),
                 d->conv_info.needs_accept ? _ ( "Yes, needs your consent" ) : _ ( "No" ) );
    if ( n > 0 ) rows[n - 1].loss = d->conv_info.needs_accept;
    return n;
}


const char *panel_qd_maint_convert_note ( void )
{
    return N_ ( "CRCs, gaps and block positions follow from the target format; this is not a loss." );
}


/**
 * @brief Porovná řetězce ASCII bez ohledu na velikost písmen.
 * @param a První řetězec.
 * @param b Druhý řetězec.
 * @return true při shodě.
 */
static bool ext_iequal ( const char *a, const char *b )
{
    while ( *a && *b ) {
        char ca = *a++, cb = *b++;
        if ( ca >= 'A' && ca <= 'Z' ) ca = (char) ( ca - 'A' + 'a' );
        if ( cb >= 'A' && cb <= 'Z' ) cb = (char) ( cb - 'A' + 'a' );
        if ( ca != cb ) return false;
    }
    return *a == *b;
}


bool panel_qd_maint_target_ext_ok ( const char *path, int format )
{
    if ( !path ) return false;
    /* přípona posledního úseku cesty (oddělovače '/' i '\\') */
    const char *name = path;
    for ( const char *p = path; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) name = p + 1;
    }
    const char *dot = strrchr ( name, '.' );
    const char *ext = dot ? dot + 1 : "";
    if ( ext_iequal ( ext, "dsk" ) ) return false;
    if ( ext_iequal ( ext, "qdf" ) ) return format == QD_FORMAT_QDF;
    if ( ext_iequal ( ext, "mzq" ) ) return format == QD_FORMAT_MZQ;
    return true;
}


/**
 * @brief Důvod odmítnuté přípony cíle podle formátu kopie.
 * @param format en_QD_FORMAT kopie.
 * @return Statický msgid.
 */
static const char *target_ext_reason ( int format )
{
    return ( format == QD_FORMAT_QDF )
           ? N_ ( "The file extension does not match the target format. Use .qdf for a QDF copy." )
           : N_ ( "The file extension does not match the target format. Use .mzq for an MZQ copy." );
}


/**
 * @brief Uloží obraz (mzdsk_qd_save_image()) a při selhání popíše fázi a obnovovací kopii.
 *
 * @param img         Obraz.
 * @param path        Cíl (UTF-8), nový i existující.
 * @param error       Výstup: "<fáze>[: <strerror>]", jinak beze změny.
 * @param error_size  Velikost @p error.
 * @param rescue_path Výstup: cesta obnovovací kopie, pokud vznikla, jinak beze změny.
 * @param rescue_size Velikost @p rescue_path.
 * @return Výsledek mzdsk_qd_save_image().
 * @note Obnovovací kopie zůstane na disku; model ji dál nevede, cestu ukáže výsledek.
 */
static en_MZDSK_QD_RES save_image ( const st_QD_IMAGE *img, const char *path, char *error, size_t error_size,
                                    char *rescue_path, size_t rescue_size )
{
    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    const en_MZDSK_QD_RES res = mzdsk_qd_save_image ( img, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    if ( res != MZDSK_QD_OK ) {
        const char *phase = generic_driver_save_phase_name ( rescue.fail_phase );
        if ( rescue.fail_errno != 0 ) {
            snprintf ( error, error_size, "%s: %s", phase, strerror ( rescue.fail_errno ) );
        } else {
            snprintf ( error, error_size, "%s", phase );
        }
        const char *rp = generic_driver_rescue_path ( &rescue );
        if ( rp ) snprintf ( rescue_path, rescue_size, "%s", rp );
    }
    generic_driver_rescue_forget ( &rescue );
    return res;
}


/**
 * @brief Složí důvod selhání uložení: důvod, detail zápisu a cesta obnovovací kopie (přeložené).
 * @param buf          Výstup; nesmí být NULL.
 * @param size         Velikost @p buf (> 0).
 * @param reason       Důvod (msgid).
 * @param save_error   Detail zápisu; "" = žádný.
 * @param rescue_title Věta před cestou obnovovací kopie (msgid).
 * @param rescue       Cesta obnovovací kopie; "" = žádná.
 */
static void failure_text ( char *buf, size_t size, const char *reason, const char *save_error, const char *rescue_title,
                           const char *rescue )
{
    int len = 0;
    mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( reason ) );
    if ( save_error[0] != '\0' ) mzdisk_dlg_append_line ( buf, size, &len, " (%s)", save_error );
    if ( rescue[0] != '\0' ) {
        mzdisk_dlg_append_line ( buf, size, &len, "\n%s", _ ( rescue_title ) );
        mzdisk_dlg_append_line ( buf, size, &len, "\n%s", rescue );
    }
}


en_MZDSK_QD_RES panel_qd_maint_convert_save ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                                              en_MZDISK_TARGET target, const char *out_path )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    d->conv_save_error[0] = '\0';
    d->conv_rescue[0] = '\0';
    d->conv_reason = NULL;
    snprintf ( d->conv_path, sizeof ( d->conv_path ), "%s", out_path ? out_path : "" );

    en_MZDSK_QD_RES res;
    if ( !d->conv_ready ) {
        res = MZDSK_QD_ERR_LIB;
    } else if ( !doc || doc->revision != d->conv_revision ) {
        /* dokument se od přípravy změnil: zastaralý výsledek neukládat, převod se zahodí a uživatel ho spustí znovu */
        panel_qd_maint_convert_discard ( d );
        d->conv_reason = N_ ( "The image changed after the conversion was prepared. Run Convert copy again." );
        res = MZDSK_QD_ERR_LIB;
    } else if ( !out_path || out_path[0] == '\0' ) {
        res = MZDSK_QD_ERR_IO;
    } else if ( target != MZDISK_TARGET_OK ) {
        /* převod nesmí přepsat svůj zdroj ani soubor jiného okna (RB7) */
        d->conv_reason = mzdisk_dlg_target_reason ( target );
        res = MZDSK_QD_ERR_SAME_PATH;
    } else if ( !panel_qd_maint_target_ext_ok ( out_path, d->conv_to ) ) {
        /* stejné pravidlo jako Save Copy As: přípona musí odpovídat cílovému formátu */
        d->conv_reason = target_ext_reason ( d->conv_to );
        res = MZDSK_QD_ERR_NAME;
    } else if ( d->conv_info.needs_accept && !d->conv_accept ) {
        res = MZDSK_QD_ERR_LOSS;
    } else {
        res = save_image ( &d->conv_img, out_path, d->conv_save_error, sizeof ( d->conv_save_error ), d->conv_rescue,
                           sizeof ( d->conv_rescue ) );
    }

    d->conv_res = res;
    d->conv_result = ( res == MZDSK_QD_OK ) ? PANEL_QD_MAINT_RESULT_OK : PANEL_QD_MAINT_RESULT_FAILED;
    if ( res == MZDSK_QD_OK ) panel_qd_maint_convert_discard ( d );
    return res;
}


void panel_qd_maint_convert_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;
    if ( d->conv_result == PANEL_QD_MAINT_RESULT_OK ) {
        snprintf ( buf, size, _ ( "Saved a %s copy: %s" ), format_name ( d->conv_to ), d->conv_path );
    } else if ( d->conv_result == PANEL_QD_MAINT_RESULT_FAILED ) {
        int len = snprintf ( buf, size, "%s", _ ( "Convert copy failed: " ) );
        if ( len < 0 ) len = 0;
        if ( (size_t) len >= size ) len = (int) ( size - 1 );
        panel_qd_maint_convert_failure_text ( d, buf + len, size - (size_t) len );
    }
}


void panel_qd_maint_convert_failure_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || d->conv_result != PANEL_QD_MAINT_RESULT_FAILED ) return;
    failure_text ( buf, size, d->conv_reason ? d->conv_reason : mzdisk_dlg_qd_res_reason ( d->conv_res ),
                   d->conv_save_error, N_ ( "A complete copy of the converted image was saved to:" ), d->conv_rescue );
}


const char *panel_qd_maint_take_open_new ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return NULL;
    if ( d->conv_open_new ) {
        d->conv_open_new = false;
        return ( d->conv_result == PANEL_QD_MAINT_RESULT_OK && d->conv_path[0] != '\0' ) ? d->conv_path : NULL;
    }
    for ( int i = 0; i < PANEL_QD_MAINT_COPY_OPS; i++ ) {
        st_PANEL_QD_MAINT_SAVED *s = &d->saved[i];
        if ( !s->open_new ) continue;
        s->open_new = false;
        return ( s->result == PANEL_QD_MAINT_RESULT_OK && s->path[0] != '\0' ) ? s->path : NULL;
    }
    return NULL;
}


/* ------------------------------------------------------------------------
 * Připravená kopie (Compact copy, Recover, Fix CRC, Set count)
 * ------------------------------------------------------------------------ */


/**
 * @brief Ověří číslo operace kopie.
 * @param op en_PANEL_QD_MAINT_COPY.
 * @return true = platná operace.
 */
static bool copy_op_ok ( int op )
{
    return op >= 0 && op < PANEL_QD_MAINT_COPY_OPS;
}


/**
 * @brief Vynuluje výsledek operace a zapíše kód a důvod neúspěchu.
 * @param d      Model.
 * @param op     Operace.
 * @param res    Kód chyby.
 * @param reason Důvod (msgid), nebo NULL (platí text kódu).
 * @return @p res.
 */
static en_MZDSK_QD_RES copy_fail ( st_PANEL_QD_MAINT_DATA *d, int op, en_MZDSK_QD_RES res, const char *reason )
{
    st_PANEL_QD_MAINT_SAVED *s = &d->saved[op];
    memset ( s, 0, sizeof ( *s ) );
    s->result = PANEL_QD_MAINT_RESULT_FAILED;
    s->res = res;
    s->reason = reason;
    return res;
}


/**
 * @brief Označí `copy_img` za připravenou kopii operace.
 * @param d   Model s naplněným `copy_img`.
 * @param doc Zdrojový dokument.
 * @param op  Operace.
 */
static void copy_set_ready ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc, int op )
{
    d->copy_op = op;
    d->copy_revision = doc->revision;
    d->copy_ready = true;
}


void panel_qd_maint_copy_discard ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    qd_image_free ( &d->copy_img );
    memset ( &d->copy_img, 0, sizeof ( d->copy_img ) );
    d->copy_ready = false;
    d->copy_reopen = false;
}


en_MZDSK_QD_RES panel_qd_maint_write_copy ( const st_QD_IMAGE *img, en_MZDISK_TARGET target, const char *path,
                                            const char *doc_path, st_PANEL_QD_MAINT_SAVED *s )
{
    memset ( s, 0, sizeof ( *s ) );
    en_MZDSK_QD_RES res;
    if ( !img || !img->data ) {
        res = MZDSK_QD_ERR_LIB;
    } else if ( target != MZDISK_TARGET_OK ) {
        res = MZDSK_QD_ERR_SAME_PATH;
        s->reason = mzdisk_dlg_target_reason ( target );
    } else if ( !path || path[0] == '\0' ) {
        res = MZDSK_QD_ERR_IO;
    } else if ( doc_path && doc_path[0] != '\0' && mzdsk_qd_fs_same_target ( path, doc_path ) ) {
        res = MZDSK_QD_ERR_SAME_PATH;
    } else if ( !panel_qd_maint_target_ext_ok ( path, img->format ) ) {
        res = MZDSK_QD_ERR_NAME;
        s->reason = target_ext_reason ( img->format );
    } else {
        res = save_image ( img, path, s->save_error, sizeof ( s->save_error ), s->rescue, sizeof ( s->rescue ) );
    }
    s->result = ( res == MZDSK_QD_OK ) ? PANEL_QD_MAINT_RESULT_OK : PANEL_QD_MAINT_RESULT_FAILED;
    s->res = res;
    s->format = img ? (int) img->format : 0;
    snprintf ( s->path, sizeof ( s->path ), "%s", path ? path : "" );
    return res;
}


en_MZDSK_QD_RES panel_qd_maint_save_copy ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                                           const st_QD_IMAGE *img, const char *path, const char *doc_path )
{
    if ( !d || !copy_op_ok ( d->copy_op ) ) return MZDSK_QD_ERR_LIB;
    const int op = d->copy_op;
    if ( !d->copy_ready || !img || !img->data ) return copy_fail ( d, op, MZDSK_QD_ERR_LIB, NULL );
    if ( !doc || doc->revision != d->copy_revision ) {
        panel_qd_maint_copy_discard ( d );
        return copy_fail ( d, op, MZDSK_QD_ERR_LIB, N_ ( "The image changed after the copy was prepared. Start the operation again." ) );
    }

    const char *consent = ( op == PANEL_QD_MAINT_COPY_COMPACT ) ? panel_qd_maint_compact_copy_error ( d ) : NULL;
    if ( consent ) {
        copy_fail ( d, op, MZDSK_QD_ERR_LOSS, consent );
        snprintf ( d->saved[op].path, sizeof ( d->saved[op].path ), "%s", path ? path : "" );
        return MZDSK_QD_ERR_LOSS;
    }
    const en_MZDSK_QD_RES res = panel_qd_maint_write_copy ( img, MZDISK_TARGET_OK, path, doc_path, &d->saved[op] );
    if ( res == MZDSK_QD_OK ) {
        panel_qd_maint_copy_discard ( d );
        if ( op == PANEL_QD_MAINT_COPY_RECOVER ) panel_qd_maint_recover_discard ( d );
        if ( op == PANEL_QD_MAINT_COPY_COMPACT ) d->compact_result = PANEL_QD_MAINT_RESULT_NONE;
    }
    return res;
}


en_MZDSK_QD_RES panel_qd_maint_copy_refuse ( st_PANEL_QD_MAINT_DATA *d, en_MZDISK_TARGET target, const char *path )
{
    if ( !d || !copy_op_ok ( d->copy_op ) ) return MZDSK_QD_ERR_SAME_PATH;
    copy_fail ( d, d->copy_op, MZDSK_QD_ERR_SAME_PATH, mzdisk_dlg_target_reason ( target ) );
    snprintf ( d->saved[d->copy_op].path, sizeof ( d->saved[d->copy_op].path ), "%s", path ? path : "" );
    return MZDSK_QD_ERR_SAME_PATH;
}


void panel_qd_maint_copy_reopen_later ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    d->copy_reopen = d->copy_ready;
}


bool panel_qd_maint_copy_reopen_poll ( st_PANEL_QD_MAINT_DATA *d, bool blocked )
{
    if ( !d || !d->copy_reopen ) return false;
    if ( !d->copy_ready || !copy_op_ok ( d->copy_op ) ) {
        d->copy_reopen = false;
        return false;
    }
    if ( blocked ) return false;
    d->copy_reopen = false;
    d->copy_open[d->copy_op] = true;
    return true;
}


const char *panel_qd_maint_copy_name ( int op )
{
    switch ( op ) {
        case PANEL_QD_MAINT_COPY_COMPACT: return N_ ( "Compact copy" );
        case PANEL_QD_MAINT_COPY_RECOVER: return N_ ( "Recover" );
        case PANEL_QD_MAINT_COPY_FIX_CRC: return N_ ( "Fix CRC" );
        case PANEL_QD_MAINT_COPY_SET_COUNT: return N_ ( "Set count" );
        default: return "";
    }
}


const char *panel_qd_maint_copy_fail_title ( int op )
{
    switch ( op ) {
        case PANEL_QD_MAINT_COPY_COMPACT: return N_ ( "Compact copy failed" );
        case PANEL_QD_MAINT_COPY_RECOVER: return N_ ( "Recover failed" );
        case PANEL_QD_MAINT_COPY_FIX_CRC: return N_ ( "Fix CRC failed" );
        case PANEL_QD_MAINT_COPY_SET_COUNT: return N_ ( "Set count failed" );
        default: return "";
    }
}


const char *panel_qd_maint_copy_suffix ( int op )
{
    switch ( op ) {
        case PANEL_QD_MAINT_COPY_COMPACT: return "-compact";
        case PANEL_QD_MAINT_COPY_RECOVER: return "-recovered";
        case PANEL_QD_MAINT_COPY_FIX_CRC: return "-crc";
        case PANEL_QD_MAINT_COPY_SET_COUNT: return "-count";
        default: return "";
    }
}


void panel_qd_maint_saved_failure_text ( const st_PANEL_QD_MAINT_SAVED *s, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !s || s->result != PANEL_QD_MAINT_RESULT_FAILED ) return;
    failure_text ( buf, size, s->reason ? s->reason : mzdisk_dlg_qd_res_reason ( s->res ), s->save_error,
                   N_ ( "A complete copy of the new image was saved to:" ), s->rescue );
}


void panel_qd_maint_copy_failure_text ( const st_PANEL_QD_MAINT_DATA *d, int op, char *buf, size_t size )
{
    panel_qd_maint_saved_failure_text ( ( d && copy_op_ok ( op ) ) ? &d->saved[op] : NULL, buf, size );
}


void panel_qd_maint_copy_file_name ( const char *src_path, const char *suffix, const char *ext, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    const char *name = src_path ? src_path : "";
    for ( const char *p = name; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) name = p + 1;
    }
    const char *dot = strrchr ( name, '.' );
    const int len = dot ? (int) ( dot - name ) : (int) strlen ( name );
    snprintf ( out, size, "%.*s%s%s", len > 0 ? len : 4, len > 0 ? name : "copy", suffix ? suffix : "", ext ? ext : "" );
}


void panel_qd_maint_copy_result_text ( const st_PANEL_QD_MAINT_DATA *d, int op, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !copy_op_ok ( op ) ) return;
    const st_PANEL_QD_MAINT_SAVED *s = &d->saved[op];
    if ( s->result == PANEL_QD_MAINT_RESULT_OK ) {
        snprintf ( buf, size, _ ( "Saved a %s copy: %s" ), format_name ( s->format ), s->path );
    } else if ( s->result == PANEL_QD_MAINT_RESULT_FAILED ) {
        int len = 0;
        mzdisk_dlg_append_line ( buf, size, &len, "%s: ", _ ( panel_qd_maint_copy_fail_title ( op ) ) );
        panel_qd_maint_copy_failure_text ( d, op, buf + len, size - (size_t) len );
    }
}


/* ------------------------------------------------------------------------
 * Compact
 * ------------------------------------------------------------------------ */


void panel_qd_maint_state_load ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return;
    const bool has_data = doc && doc->img.data && doc->img.size > 0;
    if ( has_data && d->state_doc == doc && d->state_data == doc->img.data && d->state_revision == doc->revision ) return;
    d->state_doc = has_data ? doc : NULL;
    d->state_data = has_data ? doc->img.data : NULL;
    d->state_revision = doc ? doc->revision : 0;
    d->blank = has_data && doc->dir.layout.n_blocks == 0;
    d->compact_block = UINT32_MAX;
    d->compact_state = mzdsk_qd_compact_check ( doc, &d->compact_block );
    const bool possible = d->compact_state == MZDSK_QD_COMPACT_OK || d->compact_state == MZDSK_QD_COMPACT_PROTECTED;
    d->compact_mode = !possible                        ? PANEL_QD_MAINT_COMPACT_BLOCKED
                      : mzdsk_qd_doc_is_clean ( doc ) ? PANEL_QD_MAINT_COMPACT_IN_PLACE
                                                      : PANEL_QD_MAINT_COMPACT_COPY;
    /* počet 0 je na každé stopě s blokem počtu platný: neúspěch znamená, že blok počtu chybí */
    st_QD_IMAGE probe;
    d->has_count = has_data && mzdsk_qd_set_count ( doc, 0, &probe, NULL ) == MZDSK_QD_OK;
    if ( d->has_count ) qd_image_free ( &probe );
}


const char *panel_qd_maint_compact_state_label ( en_MZDSK_QD_COMPACT_STATE st )
{
    switch ( st ) {
        case MZDSK_QD_COMPACT_OK: return N_ ( "The image can be compacted" );
        case MZDSK_QD_COMPACT_NO_COUNT: return N_ ( "The track has no block count" );
        case MZDSK_QD_COMPACT_COUNT_INVALID: return N_ ( "The block count is not valid" );
        case MZDSK_QD_COMPACT_BLOCKS_MISSING: return N_ ( "Counted blocks are missing" );
        case MZDSK_QD_COMPACT_TRUNCATED: return N_ ( "The last counted block runs past the end of the track" );
        case MZDSK_QD_COMPACT_BAD_TAIL: return N_ ( "A counted block has a bad CRC" );
        case MZDSK_QD_COMPACT_PROTECTED: return N_ ( "The image has protected blocks" );
    }
    return N_ ( "Unknown state" );
}


void panel_qd_maint_compact_reason ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || d->compact_mode != PANEL_QD_MAINT_COMPACT_BLOCKED ) return;
    if ( d->blank ) {
        /* prázdná stopa: Recover nemá co zachránit */
        snprintf ( buf, size, "%s", _ ( panel_qd_maint_no_count_reason ( d ) ) );
        return;
    }
    const char *state = _ ( panel_qd_maint_compact_state_label ( d->compact_state ) );
    int len = 0;
    if ( d->compact_block != UINT32_MAX ) {
        mzdisk_dlg_append_line ( buf, size, &len, _ ( "%s (block %u)." ), state, (unsigned) d->compact_block );
    } else {
        mzdisk_dlg_append_line ( buf, size, &len, "%s.", state );
    }
    mzdisk_dlg_append_line ( buf, size, &len, " %s", _ ( "Use Recover to copy the readable files to a new image." ) );
}


en_MZDSK_QD_RES panel_qd_maint_compact_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    panel_qd_maint_state_load ( d, doc );
    panel_qd_maint_copy_discard ( d );
    memset ( &d->compact_rep, 0, sizeof ( d->compact_rep ) );
    d->compact_ready = false;
    d->compact_keep = false;
    d->compact_free_ok = false;

    const bool in_place = d->compact_mode == PANEL_QD_MAINT_COMPACT_IN_PLACE;
    const en_MZDSK_QD_RES res = mzdsk_qd_compact_to ( doc, true, &d->copy_img, &d->compact_rep );
    if ( res != MZDSK_QD_OK ) {
        const char *why = panel_qd_res_reason ( res, d->compact_rep.lib_err );
        if ( in_place ) {
            d->compact_result = PANEL_QD_MAINT_RESULT_FAILED;
            d->compact_error = why;
            return res;
        }
        return copy_fail ( d, PANEL_QD_MAINT_COPY_COMPACT, res, why );
    }

    /* volné místo po Compact spočítá model nad výsledkem stejně jako nad otevřeným obrazem */
    st_MZDSK_QD_DOC after;
    memset ( &after, 0, sizeof ( after ) );
    if ( mzdsk_qd_doc_from_buffer ( &after, d->copy_img.format, d->copy_img.data, d->copy_img.size ) == MZDSK_QD_OK
         && after.space_ok && doc->space_ok ) {
        d->compact_free_ok = true;
        d->compact_free_old = doc->space.free_bytes;
        d->compact_free_new = after.space.free_bytes;
    }
    mzdsk_qd_doc_free ( &after );

    d->compact_unknown = doc->findings.n[MZDSK_QD_F_UNKNOWN_DATA];
    d->compact_revision = doc->revision;
    d->compact_ready = true;
    if ( in_place ) {
        panel_qd_maint_copy_discard ( d );
    } else {
        copy_set_ready ( d, doc, PANEL_QD_MAINT_COPY_COMPACT );
    }
    return MZDSK_QD_OK;
}


/**
 * @brief Přidá řádek s velikostí před a po operaci ("N -> M bytes").
 * @param rows  Pole řádků.
 * @param n     Počet zapsaných řádků (zvýší se).
 * @param max   Kapacita.
 * @param label Popisek (msgid).
 * @param from  Hodnota před.
 * @param to    Hodnota po.
 */
static void row_change ( st_PANEL_QD_MAINT_ROW *rows, int *n, int max, const char *label, uint32_t from, uint32_t to )
{
    char text[64];
    snprintf ( text, sizeof ( text ), _ ( "%u -> %u bytes" ), (unsigned) from, (unsigned) to );
    conv_row_s ( rows, n, max, label, text );
}


int panel_qd_maint_compact_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max )
{
    if ( !d || !rows || max <= 0 || !d->compact_ready ) return 0;
    const st_MZDSK_QD_COMPACT *r = &d->compact_rep;
    int n = 0;
    row_change ( rows, &n, max, N_ ( "Image size" ), r->old_size, r->new_size );
    if ( d->compact_free_ok ) {
        row_change ( rows, &n, max, N_ ( "Free space" ), d->compact_free_old, d->compact_free_new );
    }
    /* v čistém obrazu nejsou mimo bloky žádná data, jen zbytky formátování a zápisu */
    conv_row_u ( rows, &n, max, d->compact_mode == PANEL_QD_MAINT_COMPACT_IN_PLACE
                                ? N_ ( "Remains of formatting (dropped bytes)" )
                                : N_ ( "Non-zero bytes outside blocks (dropped)" ), r->dropped_outside );
    conv_row_loss ( rows, &n, max, N_ ( "Unknown bytes among them" ), d->compact_unknown );
    conv_row_loss ( rows, &n, max, N_ ( "Blocks after the count (dropped)" ), r->dropped_blocks );
    if ( r->kept_protected ) {
        conv_row_u ( rows, &n, max, N_ ( "Protected blocks kept" ), r->kept_protected );
        char text[96], from[PANEL_QD_OFFSET_MAX], to[PANEL_QD_OFFSET_MAX];
        snprintf ( text, sizeof ( text ), _ ( "file offset %s -> %s" ),
                   panel_qd_offset_text ( r->protected_old_offset, from, sizeof ( from ) ),
                   panel_qd_offset_text ( r->protected_new_offset, to, sizeof ( to ) ) );
        conv_row_s ( rows, &n, max, N_ ( "First protected block" ), text );
    }
    return n;
}


const char *panel_qd_maint_compact_warning ( const st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d || !d->compact_ready || d->compact_unknown == 0 ) return NULL;
    return N_ ( "The unknown bytes may be a whole protected block that was not recognized." );
}


bool panel_qd_maint_compact_drops ( const st_PANEL_QD_MAINT_DATA *d )
{
    return d && d->compact_ready && ( d->compact_unknown || d->compact_rep.dropped_blocks );
}


void panel_qd_maint_compact_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !d->compact_ready ) return;
    const bool in_place = d->compact_mode == PANEL_QD_MAINT_COMPACT_IN_PLACE;
    int len = 0;
    /* nejdůležitější sdělení první: mění se otevřený obraz */
    if ( in_place ) {
        mzdisk_dlg_append_line ( buf, size, &len, "%s\n", _ ( "Changes the open image; the file changes after Save." ) );
    }
    mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( "The files keep their order and content." ) );
    if ( in_place && !panel_qd_maint_compact_drops ( d ) ) {
        mzdisk_dlg_append_line ( buf, size, &len, "\n%s",
                                 _ ( "The bytes outside blocks are only remains of formatting, no data is lost." ) );
    }
    if ( d->compact_free_ok && d->compact_free_new == d->compact_free_old ) {
        mzdisk_dlg_append_line ( buf, size, &len, "\n%s", _ ( "No free space is gained." ) );
    }
}


void panel_qd_maint_compact_protected_note ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !d->compact_ready || !d->compact_rep.kept_protected ) return;
    const char *note = _ ( "Protected blocks are copied byte for byte, but their position can change. "
                           "Software that expects them at a fixed place may stop working." );
    if ( d->compact_rep.protected_old_offset == d->compact_rep.protected_new_offset ) {
        snprintf ( buf, size, "%s %s", note, _ ( "In this copy the first one stays where it is." ) );
    } else {
        snprintf ( buf, size, "%s", note );
    }
}


const char *panel_qd_maint_compact_copy_error ( const st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d || !d->compact_rep.kept_protected || d->compact_keep ) return NULL;
    return N_ ( "Confirm the note above to save." );
}


en_MZDSK_QD_RES panel_qd_maint_compact_run ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    en_MZDSK_QD_RES res;
    d->compact_error = NULL;
    if ( doc && !mzdsk_qd_doc_is_clean ( doc ) ) {
        res = MZDSK_QD_ERR_NOT_CLEAN;
    } else if ( !doc || !d->compact_ready || doc->revision != d->compact_revision ) {
        /* potvrzení patří předpovědi nad jiným obsahem */
        d->compact_error = N_ ( "The image changed in the meantime. Start Compact again." );
        res = MZDSK_QD_ERR_LIB;
    } else {
        st_MZDSK_QD_COMPACT rep;
        res = mzdsk_qd_compact ( doc, &rep );
        if ( res == MZDSK_QD_OK ) {
            d->compact_rep = rep;
            d->compact_ready = false;
            d->compact_done_free_ok = d->compact_free_ok;
            d->compact_done_free_old = d->compact_free_old;
            d->compact_done_free_new = d->compact_free_new;
            memset ( &d->saved[PANEL_QD_MAINT_COPY_COMPACT], 0, sizeof ( d->saved[0] ) );
        } else {
            d->compact_error = panel_qd_res_reason ( res, rep.lib_err );
        }
    }
    d->compact_result = ( res == MZDSK_QD_OK ) ? PANEL_QD_MAINT_RESULT_OK : PANEL_QD_MAINT_RESULT_FAILED;
    if ( res != MZDSK_QD_OK && !d->compact_error ) d->compact_error = mzdisk_dlg_qd_res_reason ( res );
    return res;
}


void panel_qd_maint_compact_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;
    int len = 0;
    if ( d->compact_result == PANEL_QD_MAINT_RESULT_OK ) {
        mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( "Compacted." ) );
        if ( d->compact_done_free_ok ) {
            mzdisk_dlg_append_line ( buf, size, &len, " " );
            mzdisk_dlg_append_line ( buf, size, &len, _ ( "Free space: %u -> %u bytes." ),
                                     (unsigned) d->compact_done_free_old, (unsigned) d->compact_done_free_new );
        }
    } else if ( d->compact_result == PANEL_QD_MAINT_RESULT_FAILED ) {
        mzdisk_dlg_append_line ( buf, size, &len, "%s: %s", _ ( "Compact failed" ),
                                 _ ( d->compact_error ? d->compact_error : "Unknown error" ) );
        mzdisk_dlg_append_line ( buf, size, &len, " %s", _ ( "The image was not changed." ) );
    }
}


/* ------------------------------------------------------------------------
 * Recover
 * ------------------------------------------------------------------------ */


void panel_qd_maint_recover_discard ( st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return;
    mzdsk_qd_recover_free ( &d->recover.rec );
    free ( d->recover.order );
    free ( d->recover.pick );
    free ( d->recover.same );
    memset ( &d->recover, 0, sizeof ( d->recover ) );
    d->copy_open[PANEL_QD_MAINT_COPY_RECOVER] = false;
}


/**
 * @brief Porovná jména dvou hlaviček po ukončovací znak 0Dh (jako recover v CLI).
 * @param a První jméno (MZDSK_QD_NAME_SIZE bajtů).
 * @param b Druhé jméno.
 * @return true = stejná jména.
 */
static bool same_name ( const uint8_t *a, const uint8_t *b )
{
    for ( unsigned k = 0; k < MZDSK_QD_NAME_SIZE; k++ ) {
        if ( a[k] != b[k] ) return false;
        if ( a[k] == MZDSK_QD_NAME_TERMINATOR ) break;
    }
    return true;
}


/**
 * @brief Přepočítá počet vybraných a upozornění na stejná jména; zruší chybu minulého sestavení.
 * @param r Dialog Recover s rozborem.
 */
static void recover_recount ( st_PANEL_QD_MAINT_RECOVER *r )
{
    r->n_picked = 0;
    r->same_picked = false;
    r->error = NULL;
    for ( int i = 0; i < r->n; i++ ) {
        if ( !r->pick[i] ) continue;
        r->n_picked++;
        for ( int j = 0; j < i && !r->same_picked; j++ ) r->same_picked = r->pick[j] && r->same[j] == r->same[i];
    }
}


en_MZDSK_QD_RES panel_qd_maint_recover_open ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_MAINT_RECOVER *r = &d->recover;
    panel_qd_maint_copy_discard ( d );
    if ( r->ready && doc && r->revision == doc->revision ) {
        d->copy_open[PANEL_QD_MAINT_COPY_RECOVER] = true;
        return MZDSK_QD_OK;
    }
    panel_qd_maint_recover_discard ( d );
    if ( !doc ) return copy_fail ( d, PANEL_QD_MAINT_COPY_RECOVER, MZDSK_QD_ERR_LIB, NULL );
    const en_MZDSK_QD_RES res = mzdsk_qd_recover_scan ( doc, &r->rec );
    if ( res != MZDSK_QD_OK ) return copy_fail ( d, PANEL_QD_MAINT_COPY_RECOVER, res, NULL );

    const size_t n = r->rec.n_cand;
    r->order = (int *) malloc ( ( n ? n : 1 ) * sizeof ( int ) );
    r->pick = (bool *) malloc ( ( n ? n : 1 ) * sizeof ( bool ) );
    r->same = (int *) malloc ( ( n ? n : 1 ) * sizeof ( int ) );
    if ( !r->order || !r->pick || !r->same ) {
        panel_qd_maint_recover_discard ( d );
        return copy_fail ( d, PANEL_QD_MAINT_COPY_RECOVER, MZDSK_QD_ERR_LIB, N_ ( "Out of memory" ) );
    }
    r->n = (int) n;
    for ( int i = 0; i < r->n; i++ ) {
        r->order[i] = i;
        r->pick[i] = true;
        r->same[i] = i;
        for ( int j = 0; j < i; j++ ) {
            if ( same_name ( r->rec.cand[i].hdr.fname, r->rec.cand[j].hdr.fname ) ) {
                r->same[i] = j;
                break;
            }
        }
    }
    r->ready = true;
    r->revision = doc->revision;
    r->track_base = ( doc->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
    r->format = (int) doc->img.format;
    r->sel = r->n > 0 ? 0 : -1;
    r->skip_sel = r->rec.n_skip > 0 ? 0 : -1;
    recover_recount ( r );
    d->copy_open[PANEL_QD_MAINT_COPY_RECOVER] = true;
    return MZDSK_QD_OK;
}


void panel_qd_maint_recover_pick ( st_PANEL_QD_MAINT_DATA *d, int cand, bool on )
{
    if ( !d || !d->recover.ready || cand < 0 || cand >= d->recover.n ) return;
    d->recover.pick[cand] = on;
    recover_recount ( &d->recover );
}


bool panel_qd_maint_recover_move ( st_PANEL_QD_MAINT_DATA *d, int delta )
{
    if ( !d || !d->recover.ready ) return false;
    st_PANEL_QD_MAINT_RECOVER *r = &d->recover;
    const int to = r->sel + delta;
    if ( ( delta != 1 && delta != -1 ) || r->sel < 0 || to < 0 || to >= r->n ) return false;
    const int tmp = r->order[to];
    r->order[to] = r->order[r->sel];
    r->order[r->sel] = tmp;
    r->sel = to;
    return true;
}


uint32_t panel_qd_maint_recover_offset ( const st_PANEL_QD_MAINT_DATA *d, int cand )
{
    if ( !d || !d->recover.ready || cand < 0 || cand >= d->recover.n ) return 0;
    return d->recover.track_base + d->recover.rec.cand[cand].sync_offset;
}


void panel_qd_maint_recover_note ( const st_PANEL_QD_MAINT_DATA *d, int cand, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !d->recover.ready || cand < 0 || cand >= d->recover.n ) return;
    const st_MZDSK_QD_CANDIDATE *c = &d->recover.rec.cand[cand];
    int len = 0;
    if ( c->resynced ) {
        mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( "found by search" ) );
    } else if ( !c->in_count ) {
        mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( "after the count" ) );
    }
    if ( d->recover.same[cand] != cand ) {
        if ( len > 0 ) mzdisk_dlg_append_line ( buf, size, &len, ", " );
        mzdisk_dlg_append_line ( buf, size, &len, _ ( "same name as %d" ), d->recover.same[cand] + 1 );
    }
}


const char *panel_qd_maint_recover_error ( const st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d || !d->recover.ready || d->recover.n == 0 ) return N_ ( "No files to recover were found." );
    if ( d->recover.n_picked == 0 ) return N_ ( "Select at least one file." );
    return d->recover.error;
}


const char *panel_qd_maint_skip_label ( en_MZDSK_QD_SKIP reason )
{
    switch ( reason ) {
        case MZDSK_QD_SKIP_BAD_TAIL: return N_ ( "bad tail (CRC does not match)" );
        case MZDSK_QD_SKIP_NO_BODY: return N_ ( "header without a usable body" );
        case MZDSK_QD_SKIP_NO_HEADER: return N_ ( "body without a usable header" );
        case MZDSK_QD_SKIP_SIZE_MISMATCH: return N_ ( "header and body sizes differ" );
        case MZDSK_QD_SKIP_TRUNCATED: return N_ ( "runs past the end of the track" );
        case MZDSK_QD_SKIP_HIDDEN_HEADER: return N_ ( "header inside other data" );
        case MZDSK_QD_SKIP_OTHER: break;
    }
    return N_ ( "not a file block (protected, raw or unknown)" );
}


void panel_qd_maint_skip_reason ( const st_MZDSK_QD_SKIPPED *s, char *buf, size_t size )
{
    /* důvod opakovaného těla (vadný konec) zůstává, shodu nese řádek hlavičky před ním */
    const bool header = s->reason == MZDSK_QD_SKIP_NO_BODY || s->reason == MZDSK_QD_SKIP_SIZE_MISMATCH
                        || s->reason == MZDSK_QD_SKIP_HIDDEN_HEADER;
    if ( s->same_as && header ) snprintf ( buf, size, _ ( "same header as file %u" ), (unsigned) s->same_as );
    else if ( s->lost == MZDSK_QD_LOST_REPEATED && header ) snprintf ( buf, size, "%s", _ ( "same header as another skipped block" ) );
    else snprintf ( buf, size, "%s", _ ( panel_qd_maint_skip_label ( s->reason ) ) );
}


const char *panel_qd_maint_skip_owner_label ( en_MZDSK_QD_LOST lost )
{
    if ( lost == MZDSK_QD_LOST_KNOWN || lost == MZDSK_QD_LOST_REPEATED ) return NULL;
    return lost == MZDSK_QD_LOST_UNCERTAIN ? _ ( "not certain" ) : "-";
}


bool panel_qd_maint_recover_summary ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return false;
    buf[0] = '\0';
    if ( !d || !d->recover.ready ) return false;
    const st_MZDSK_QD_RECOVER *rec = &d->recover.rec;
    const bool missing = rec->n_missing || rec->n_unknown;
    int len = 0;
    if ( !missing && !rec->n_unsure ) {
        mzdisk_dlg_append_line ( buf, size, &len, _ ( "Files that can be saved: %u, files that cannot: %u." ),
                                 (unsigned) rec->n_cand, (unsigned) rec->n_lost );
        return rec->n_lost > 0;
    }
    if ( rec->n_lost ) {
        mzdisk_dlg_append_line ( buf, size, &len, _ ( "Files that can be saved: %u, files that cannot: at least %u." ),
                                 (unsigned) rec->n_cand, (unsigned) rec->n_lost );
    } else {
        mzdisk_dlg_append_line ( buf, size, &len, _ ( "Files that can be saved: %u." ), (unsigned) rec->n_cand );
    }
    mzdisk_dlg_append_line ( buf, size, &len, " " );
    const char *more = !missing ? N_ ( "Skipped blocks may contain other files." )
                       : rec->n_unsure ? N_ ( "Other files may be missing or in skipped blocks; see Check." )
                                       : N_ ( "Other files may be missing; see Check." );
    mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( more ) );
    return true;
}


en_MZDSK_QD_RES panel_qd_maint_recover_build ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    st_PANEL_QD_MAINT_RECOVER *r = &d->recover;
    panel_qd_maint_copy_discard ( d );
    if ( !r->ready || !doc || r->revision != doc->revision ) {
        r->error = N_ ( "The image changed in the meantime. Start Recover again." );
        return MZDSK_QD_ERR_LIB;
    }
    if ( r->n_picked == 0 ) return MZDSK_QD_ERR_NO_BLOCKS;

    st_MZDSK_QD_CANDIDATE *pick = (st_MZDSK_QD_CANDIDATE *) malloc ( (size_t) r->n_picked * sizeof ( *pick ) );
    if ( !pick ) {
        r->error = N_ ( "Out of memory" );
        return MZDSK_QD_ERR_LIB;
    }
    uint32_t n = 0;
    for ( int i = 0; i < r->n; i++ ) {
        if ( r->pick[r->order[i]] ) pick[n++] = r->rec.cand[r->order[i]];
    }
    const en_MZDSK_QD_RES res = mzdsk_qd_recover_build ( doc, pick, n, (en_QD_FORMAT) r->format, &d->copy_img );
    free ( pick );
    if ( res == MZDSK_QD_OK ) {
        r->error = NULL;
        copy_set_ready ( d, doc, PANEL_QD_MAINT_COPY_RECOVER );
    } else {
        r->error = ( res == MZDSK_QD_ERR_LIMIT ) ? N_ ( "The selected files do not fit on one Quick Disk." )
                                                 : mzdisk_dlg_qd_res_reason ( res );
    }
    return res;
}


/* ------------------------------------------------------------------------
 * Expert
 * ------------------------------------------------------------------------ */


const char *panel_qd_maint_no_count_reason ( const st_PANEL_QD_MAINT_DATA *d )
{
    /* počet nejde opravit: cesta je Recover, u stopy bez jediného bloku není co zachránit */
    return ( d && d->blank ) ? N_ ( "The track has no blocks. Use Format to write an empty directory." )
                             : N_ ( "The track has no usable block count. Use Recover instead." );
}


int panel_qd_maint_crc_selected ( const st_PANEL_QD_TRACK_DATA *track, const st_MZDSK_QD_DOC *doc )
{
    if ( !track || !doc || panel_qd_track_stale ( track, doc ) ) return -1;
    return ( track->sel >= 0 && (uint32_t) track->sel < track->n_blocks ) ? track->sel : -1;
}


const char *panel_qd_maint_crc_reason ( const st_PANEL_QD_MAINT_DATA *d, const st_PANEL_QD_TRACK_DATA *track,
                                        const st_MZDSK_QD_DOC *doc )
{
    if ( doc && doc->img.format == QD_FORMAT_MZQ ) return N_ ( "MZQ images have no CRC to fix." );
    if ( d && d->blank ) return panel_qd_maint_no_count_reason ( d );
    const int sel = panel_qd_maint_crc_selected ( track, doc );
    if ( sel < 0 ) return N_ ( "Select a block in the Track panel first." );
    if ( sel == 0 && ( !d || !d->has_count ) ) return panel_qd_maint_no_count_reason ( d );
    const st_PANEL_QD_TRACK_BLOCK *b = &track->blocks[sel];
    if ( b->b.tail != QD_TAIL_CRC_OK && b->b.tail != QD_TAIL_CRC_BAD ) {
        return N_ ( "The selected block runs past the end of the track." );
    }
    if ( b->b.tail == QD_TAIL_CRC_OK ) return N_ ( "The CRC of the selected block is already correct." );
    return NULL;
}


en_MZDSK_QD_RES panel_qd_maint_crc_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc, uint32_t block )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    panel_qd_maint_copy_discard ( d );
    d->crc_block = block;
    const en_MZDSK_QD_RES res = mzdsk_qd_fix_crc ( doc, block, &d->copy_img, &d->crc_stored, &d->crc_computed );
    if ( res != MZDSK_QD_OK ) {
        const bool no_count = res == MZDSK_QD_ERR_INDEX && block == 0;
        return copy_fail ( d, PANEL_QD_MAINT_COPY_FIX_CRC, res, no_count ? panel_qd_maint_no_count_reason ( d ) : NULL );
    }
    copy_set_ready ( d, doc, PANEL_QD_MAINT_COPY_FIX_CRC );
    return MZDSK_QD_OK;
}


int panel_qd_maint_crc_rows ( const st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                              st_PANEL_QD_MAINT_ROW *rows, int max )
{
    if ( !d || !doc || !rows || max <= 0 || !d->copy_ready || d->copy_op != PANEL_QD_MAINT_COPY_FIX_CRC
         || d->copy_revision != doc->revision || d->crc_block >= doc->dir.layout.n_blocks ) {
        return 0;
    }
    int n = 0;
    char text[16];
    conv_row_u ( rows, &n, max, N_ ( "Block" ), d->crc_block );
    /* zápis jako detail bloku v panelu Track */
    snprintf ( text, sizeof ( text ), "%04Xh", (unsigned) d->crc_stored );
    conv_row_s ( rows, &n, max, N_ ( "Stored CRC" ), text );
    snprintf ( text, sizeof ( text ), "%04Xh", (unsigned) d->crc_computed );
    conv_row_s ( rows, &n, max, N_ ( "Computed CRC" ), text );
    /* "File offset" je v dialozích QD začátek bloku, tohle je poloha přepsaných bajtů */
    panel_qd_offset_text ( QD_QDF_HEADER_SIZE + doc->dir.layout.blocks[d->crc_block].tail_offset, text, sizeof ( text ) );
    conv_row_s ( rows, &n, max, N_ ( "CRC file offset" ), text );
    return n;
}


uint32_t panel_qd_maint_count_max ( const st_PANEL_QD_MAINT_DATA *d )
{
    if ( !d ) return 0;
    const uint32_t n = d->count_after < QD_COUNT_MAX ? d->count_after : QD_COUNT_MAX;
    return n & ~(uint32_t) 1;
}


en_MZDSK_QD_RES panel_qd_maint_count_open ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    panel_qd_maint_state_load ( d, doc );
    panel_qd_maint_copy_discard ( d );
    if ( !d->has_count ) {
        return copy_fail ( d, PANEL_QD_MAINT_COPY_SET_COUNT, MZDSK_QD_ERR_NO_BLOCKS, panel_qd_maint_no_count_reason ( d ) );
    }
    d->count_old = doc->dir.layout.count;
    d->count_after = doc->dir.layout.n_blocks - 1;
    snprintf ( d->count_text, sizeof ( d->count_text ), "%u", (unsigned) d->count_old );
    (void) panel_qd_maint_count_update ( d, doc );
    d->copy_open[PANEL_QD_MAINT_COPY_SET_COUNT] = true;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES panel_qd_maint_count_update ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    panel_qd_maint_copy_discard ( d );
    memset ( &d->count_rep, 0, sizeof ( d->count_rep ) );
    uint32_t v = 0;
    d->count_res = MZDSK_QD_ERR_INDEX;
    if ( !panel_qd_parse_number ( d->count_text, QD_COUNT_MAX, &v ) ) return d->count_res;
    d->count_res = mzdsk_qd_set_count ( doc, (uint8_t) v, &d->copy_img, &d->count_rep );
    if ( d->count_res != MZDSK_QD_OK ) return d->count_res;
    copy_set_ready ( d, doc, PANEL_QD_MAINT_COPY_SET_COUNT );
    /* stejný počet opraví nejvýš CRC bloku počtu; beze změny bajtů není co ukládat */
    if ( d->copy_img.size == doc->img.size && memcmp ( d->copy_img.data, doc->img.data, doc->img.size ) == 0 ) {
        panel_qd_maint_copy_discard ( d );
    }
    return MZDSK_QD_OK;
}


/**
 * @brief Zjistí, zda pole nového počtu obsahuje dosavadní počet (i neplatný, jako po otevření dialogu).
 * @param d Model po panel_qd_maint_count_open().
 * @return true = číslo se rovná `count_old`.
 */
static bool count_unchanged ( const st_PANEL_QD_MAINT_DATA *d )
{
    uint32_t v = 0;
    /* vadný blok počtu může obsahovat i 255, víc než QD_COUNT_MAX */
    return panel_qd_parse_number ( d->count_text, UINT8_MAX, &v ) && v == d->count_old;
}


void panel_qd_maint_count_rule ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    snprintf ( buf, size, _ ( "Even number, at most %u." ), (unsigned) panel_qd_maint_count_max ( d ) );
}


bool panel_qd_maint_count_error ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( buf && size > 0 ) buf[0] = '\0';
    if ( !d || !buf || size == 0 ) return false;
    const bool ready = d->copy_ready && d->copy_op == PANEL_QD_MAINT_COPY_SET_COUNT;
    if ( !ready && count_unchanged ( d ) ) return false;
    if ( d->count_res == MZDSK_QD_ERR_INDEX ) {
        snprintf ( buf, size, _ ( "Enter an even number of blocks, at most %u." ), (unsigned) panel_qd_maint_count_max ( d ) );
        return false;
    }
    if ( d->count_res != MZDSK_QD_OK ) {
        snprintf ( buf, size, "%s", _ ( mzdisk_dlg_qd_res_reason ( d->count_res ) ) );
        return false;
    }
    return ready;
}


int panel_qd_maint_count_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max )
{
    if ( !d || !rows || max <= 0 ) return 0;
    int n = 0;
    conv_row_u ( rows, &n, max, N_ ( "Current count" ), d->count_old );
    conv_row_u ( rows, &n, max, N_ ( "Blocks that can be counted" ), d->count_after );
    char text[192] = "-";
    const st_MZDSK_QD_COUNT_FIX *r = &d->count_rep;
    if ( d->count_res == MZDSK_QD_OK && r->added_from ) {
        if ( r->added_from == r->added_to ) {
            snprintf ( text, sizeof ( text ), _ ( "Block %u is added to the count" ), (unsigned) r->added_from );
        } else {
            snprintf ( text, sizeof ( text ), _ ( "Blocks %u to %u are added to the count" ), (unsigned) r->added_from,
                       (unsigned) r->added_to );
        }
    } else if ( d->count_res == MZDSK_QD_OK && r->removed_from ) {
        if ( r->removed_from == r->removed_to ) {
            snprintf ( text, sizeof ( text ), _ ( "Block %u is no longer counted" ), (unsigned) r->removed_from );
        } else {
            snprintf ( text, sizeof ( text ), _ ( "Blocks %u to %u are no longer counted" ), (unsigned) r->removed_from,
                       (unsigned) r->removed_to );
        }
    } else if ( d->copy_ready && d->copy_op == PANEL_QD_MAINT_COPY_SET_COUNT ) {
        snprintf ( text, sizeof ( text ), "%s", count_unchanged ( d ) ? _ ( "Only the CRC of the count block" )
                                                                      : _ ( "Only the count, the same blocks stay counted" ) );
    } else if ( count_unchanged ( d ) ) {
        snprintf ( text, sizeof ( text ), "%s", _ ( "Nothing, this is the current count" ) );
    }
    conv_row_s ( rows, &n, max, N_ ( "What changes" ), text );
    return n;
}


/* ------------------------------------------------------------------------
 * Format
 * ------------------------------------------------------------------------ */


bool panel_qd_maint_format_predict ( const st_MZDSK_QD_DOC *doc, uint32_t *new_size, bool *hdr_reset )
{
    uint32_t ns = 0;
    bool hr = false;
    bool change = false;
    if ( doc && doc->img.data && doc->img.size > 0 ) {
        const uint32_t old = doc->img.size;
        if ( doc->img.format == QD_FORMAT_MZQ ) {
            /* nad mezí R-E nový obraz, pod naformátovanou délkou doplnění nulami (qd_dir_format()) */
            ns = ( old > QD_MZQ_MAX_SIZE || old < QD_MZQ_FORMATTED_SIZE ) ? QD_MZQ_FORMATTED_SIZE : old;
        } else if ( doc->img.format == QD_FORMAT_QDF ) {
            ns = QD_QDF_FILE_SIZE;
            if ( old >= QD_QDF_HEADER_SIZE ) {
                for ( int i = QD_QDF_SIGNATURE_SIZE; i < QD_QDF_HEADER_SIZE; i++ ) {
                    if ( doc->img.data[i] != QD_QDF_RESERVED_BYTE ) hr = true;
                }
            }
        } else {
            ns = old;
        }
        change = ( ns != old ) || hr;
    }
    if ( new_size ) *new_size = ns;
    if ( hdr_reset ) *hdr_reset = hr;
    return change;
}


int panel_qd_maint_format_items ( const st_MZDSK_QD_DOC *doc, bool jp, char ( *items )[PANEL_QD_MAINT_LINE_MAX],
                                  int max )
{
    if ( !doc || !items || max < 2 ) return 0;

    /* řádky za soubory: kolik jich bude, aby se vešly i při dlouhém seznamu */
    uint32_t new_size = 0;
    bool hdr_reset = false;
    const bool change = panel_qd_maint_format_predict ( doc, &new_size, &hdr_reset );
    const bool len_change = change && new_size != doc->img.size;
    const uint32_t prot = doc->dir_ok ? doc->dir.n_protected : 0;
    const uint32_t xtails = doc->findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS];
    const uint32_t unknown = doc->findings.n[MZDSK_QD_F_UNKNOWN_DATA];
    const int tail = ( prot ? 1 : 0 ) + ( xtails ? 1 : 0 ) + ( unknown ? 1 : 0 ) + ( len_change ? 1 : 0 )
                     + ( hdr_reset ? 1 : 0 );

    int n = 0;
    if ( !doc->dir_ok ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, "%s", _ ( "All data (the file listing cannot be read)" ) );
    } else if ( doc->dir.n_entries == 0 ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, "%s", _ ( "No files" ) );
    } else {
        int room = max - tail;
        if ( room < 1 ) room = 1;
        const uint32_t total = doc->dir.n_entries;
        /* nevejdou-li se všechny soubory, poslední místo dostane "... and N more" */
        const uint32_t shown = ( total <= (uint32_t) room ) ? total : (uint32_t) ( room - 1 );
        for ( uint32_t i = 0; i < shown; i++ ) {
            const st_QD_DIR_ENTRY *e = &doc->dir.entries[i];
            char name[80];
            if ( e->flags & QD_DIR_F_HEADER_KIND ) {
                snprintf ( name, sizeof ( name ), "?" );
            } else {
                mzdsk_qd_name_to_utf8 ( e->hdr.fname, jp, name, sizeof ( name ) );
            }
            snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, _ ( "%u: %s (%u bytes)" ), (unsigned) ( i + 1 ), name,
                       (unsigned) e->body_size );
        }
        if ( shown < total ) {
            snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, _ ( "... and %u more" ), (unsigned) ( total - shown ) );
        }
    }
    if ( prot && n < max ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX,
                   ngettext ( "%u protected block after the count", "%u protected blocks after the count",
                              (unsigned long) prot ),
                   (unsigned) prot );
    }
    if ( xtails && n < max ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX,
                   ngettext ( "%u block with a bad CRC after the count", "%u blocks with a bad CRC after the count",
                              (unsigned long) xtails ),
                   (unsigned) xtails );
    }
    if ( unknown && n < max ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX,
                   ngettext ( "%u unknown byte outside blocks", "%u unknown bytes outside blocks",
                              (unsigned long) unknown ),
                   (unsigned) unknown );
    }
    if ( len_change && n < max ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, _ ( "File length changes: %u -> %u bytes" ),
                   (unsigned) doc->img.size, (unsigned) new_size );
    }
    if ( hdr_reset && n < max ) {
        snprintf ( items[n++], PANEL_QD_MAINT_LINE_MAX, "%s", _ ( "Header reserve bytes are reset to standard" ) );
    }
    return n;
}


en_MZDSK_QD_RES panel_qd_maint_format_run ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return MZDSK_QD_ERR_LIB;
    const uint32_t old_size = doc ? doc->img.size : 0;
    bool hdr_reset = false;
    (void) panel_qd_maint_format_predict ( doc, NULL, &hdr_reset );

    const en_MZDSK_QD_RES res = mzdsk_qd_format ( doc );
    d->format_res = res;
    d->format_result = ( res == MZDSK_QD_OK ) ? PANEL_QD_MAINT_RESULT_OK : PANEL_QD_MAINT_RESULT_FAILED;
    if ( res == MZDSK_QD_OK ) {
        d->format_old_size = old_size;
        d->format_new_size = doc->img.size;
        d->format_hdr_reset = hdr_reset;
    }
    return res;
}


void panel_qd_maint_format_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;
    if ( d->format_result == PANEL_QD_MAINT_RESULT_OK ) {
        int len = snprintf ( buf, size, "%s", _ ( "Formatted." ) );
        if ( len < 0 ) len = 0;
        if ( (size_t) len >= size ) len = (int) ( size - 1 );
        if ( d->format_new_size != d->format_old_size ) {
            mzdisk_dlg_append_line ( buf, size, &len, " " );
            mzdisk_dlg_append_line ( buf, size, &len, _ ( "File length changed: %u -> %u bytes." ),
                                    (unsigned) d->format_old_size, (unsigned) d->format_new_size );
        }
        if ( d->format_hdr_reset ) {
            mzdisk_dlg_append_line ( buf, size, &len, " %s", _ ( "Header reserve bytes reset to standard." ) );
        }
    } else if ( d->format_result == PANEL_QD_MAINT_RESULT_FAILED ) {
        snprintf ( buf, size, "%s%s %s", _ ( "Format failed: " ), _ ( mzdisk_dlg_qd_res_reason ( d->format_res ) ),
                   _ ( "The image was not changed." ) );
    }
}
