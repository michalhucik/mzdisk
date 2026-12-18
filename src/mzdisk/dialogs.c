/**
 * @file dialogs.c
 * @brief Implementace logiky sdílené vrstvy dialogů (bez ImGui).
 *
 * Tabulka důvodů chyb pro kódy en_MZDSK_RES, plnění a čištění stavu
 * chybového modálu a převod volby modálu "soubor existuje" na režim
 * duplicit a sběr řádků chyb s ořezem (UTF-8). Viz dialogs.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "dialogs.h"
#include "i18n.h"


/**
 * @brief GUI kopie textů důvodů chyb, indexovaná `res - MZDSK_RES_WRITE_PROTECTED`.
 *
 * Znění a pořadí odpovídá tabulce v `mzdsk_get_error()`
 * (`src/libs/mzdsk_global/mzdsk_global.c`), tj. kódům
 * `MZDSK_RES_WRITE_PROTECTED` (-2) až `MZDSK_RES_UNKNOWN_ERROR`.
 * Shodu hlídá test `test_dlg_res_reason_table`. Texty jsou značené
 * `N_()`, aby se dostaly do katalogu `mzdisk`; knihovna zůstává
 * beze změny (DECISIONS D2, K12).
 */
static const char *s_dlg_res_reason[] = {
    N_("Write protected"),
    N_("Driver error"),
    N_("OK"),
    N_("File not found"),
    N_("File exists"),
    N_("Bad name"),
    N_("Disc full (size)"),
    N_("No space (fragmentation)"),
    N_("Directory is full"),
    N_("Invalid parameter"),
    N_("Buffer too small"),
    N_("Format error"),
    N_("File is locked"),
    N_("Unknown error")
};

/* Tabulka musí pokrýt celý rozsah en_MZDSK_RES. */
_Static_assert ( sizeof ( s_dlg_res_reason ) / sizeof ( s_dlg_res_reason[0] )
                 == (size_t) ( MZDSK_RES_UNKNOWN_ERROR - MZDSK_RES_WRITE_PROTECTED + 1 ),
                 "s_dlg_res_reason must cover all en_MZDSK_RES values" );


const char *mzdisk_dlg_res_reason ( en_MZDSK_RES res )
{
    int r = (int) res;
    if ( r < (int) MZDSK_RES_WRITE_PROTECTED || r > (int) MZDSK_RES_UNKNOWN_ERROR ) {
        r = (int) MZDSK_RES_UNKNOWN_ERROR;
    }
    return s_dlg_res_reason[r - (int) MZDSK_RES_WRITE_PROTECTED];
}


/**
 * @brief GUI kopie důvodů chyb Quick Disku, indexovaná en_MZDSK_QD_RES.
 *
 * Znění a pořadí odpovídá mzdsk_qd_res_string() (`src/libs/mzdsk_qd/mzdsk_qd.c`)
 * od `MZDSK_QD_OK` po `MZDSK_QD_ERR_UNSUPPORTED`; shodu hlídá test
 * `test_dlg_qd_res_reason_table`.
 */
static const char *s_dlg_qd_res_reason[] = {
    N_("OK"),
    N_("Quick Disk library error"),
    N_("Cannot read or write the file"),
    N_("File is too large for a Quick Disk image"),
    N_("Not a Quick Disk image"),
    N_("Image has findings, editing is not allowed"),
    N_("Verification of the result failed"),
    N_("Index out of range"),
    N_("Invalid file name"),
    N_("A file with this name already exists"),
    N_("File entry is damaged"),
    N_("Image contains no blocks"),
    N_("Conversion would lose data"),
    N_("Source and target are the same file"),
    N_("Data are not a valid MZT file"),
    N_("Not available for this image format")
};

/* Tabulka musí pokrýt celý rozsah en_MZDSK_QD_RES. */
_Static_assert ( sizeof ( s_dlg_qd_res_reason ) / sizeof ( s_dlg_qd_res_reason[0] )
                 == (size_t) MZDSK_QD_ERR_UNSUPPORTED + 1,
                 "s_dlg_qd_res_reason must cover all en_MZDSK_QD_RES values" );


const char *mzdisk_dlg_qd_res_reason ( en_MZDSK_QD_RES res )
{
    const int r = (int) res;
    if ( r < (int) MZDSK_QD_OK || r > (int) MZDSK_QD_ERR_UNSUPPORTED ) return N_("Unknown error");
    return s_dlg_qd_res_reason[r];
}


const char *mzdisk_dlg_target_reason ( en_MZDISK_TARGET target )
{
    if ( target == MZDISK_TARGET_OK ) return NULL;
    if ( target == MZDISK_TARGET_IS_SOURCE ) return mzdisk_dlg_qd_res_reason ( MZDSK_QD_ERR_SAME_PATH );
    if ( target == MZDISK_TARGET_UNSAVED ) {
        return N_ ( "The file is open with unsaved changes. Save or discard them first, or choose another file name." );
    }
    return N_ ( "The file is open in another window." );
}


const char *mzdisk_dlg_file_changed_reason ( void )
{
    return N_ ( "The file on disk has changed since it was loaded." );
}


const char *mzdisk_dlg_open_failure_note ( en_MZDSK_RES res, bool file_readable )
{
    if ( file_readable && ( res == MZDSK_RES_DSK_ERROR || res == MZDSK_RES_FORMAT_ERROR ) ) {
        return N_ ( "The DSK container may be damaged. Check it with mzdsk-dsk check and repair it with mzdsk-dsk repair." );
    }
    return N_ ( "Check that the file exists and is a valid DSK image." );
}


/**
 * @brief Společná část setterů: přepíše stav modálu a otevře ho.
 *
 * Vynuluje celý stav (předchozí otevřená chyba se ztratí), uloží
 * ukazatele na msgid a zkopíruje cestu s ořezem na velikost bufferu.
 * Důvod (`reason_msgid` / `reason_text`) doplní volající.
 *
 * @param e           Stav modálu. Nesmí být NULL.
 * @param title_msgid Nepřeložený titulek se statickou životností.
 * @param file        Cesta pro řádek File; NULL = bez řádku.
 * @param note_msgid  Nepřeložená věta pod řádky; NULL = bez věty.
 *
 * @post `e->open == true`, `e->reason_msgid == NULL`, `e->reason_text` prázdný.
 */
static void dlg_error_open ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                             const char *file, const char *note_msgid )
{
    mzdisk_dlg_error_clear ( e );
    e->title_msgid = title_msgid;
    e->note_msgid = note_msgid;
    if ( file ) snprintf ( e->file, sizeof ( e->file ), "%s", file );
    e->open = true;
}


void mzdisk_dlg_error_set_res ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                const char *file, en_MZDSK_RES res, const char *note_msgid )
{
    if ( !e ) return;
    dlg_error_open ( e, title_msgid, file, note_msgid );
    e->reason_msgid = mzdisk_dlg_res_reason ( res );
}


void mzdisk_dlg_error_set_text ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                 const char *file, const char *reason_text,
                                 const char *note_msgid )
{
    if ( !e ) return;
    dlg_error_open ( e, title_msgid, file, note_msgid );
    if ( reason_text ) snprintf ( e->reason_text, sizeof ( e->reason_text ), "%s", reason_text );
}


void mzdisk_dlg_error_set_reason ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                   const char *file, const char *reason_msgid,
                                   const char *note_msgid )
{
    if ( !e ) return;
    dlg_error_open ( e, title_msgid, file, note_msgid );
    e->reason_msgid = reason_msgid;
}


void mzdisk_dlg_error_clear ( st_MZDISK_ERROR_DIALOG *e )
{
    if ( !e ) return;
    e->open = false;
    e->title_msgid = NULL;
    e->note_msgid = NULL;
    e->reason_msgid = NULL;
    e->file[0] = '\0';
    e->reason_text[0] = '\0';
}


int mzdisk_dlg_dup_to_mode ( int choice )
{
    switch ( choice ) {
        case MZDISK_DLG_DUP_SKIP:      return MZDSK_EXPORT_DUP_SKIP;
        case MZDISK_DLG_DUP_RENAME:    return MZDSK_EXPORT_DUP_RENAME;
        case MZDISK_DLG_DUP_OVERWRITE: return MZDSK_EXPORT_DUP_OVERWRITE;
        default:                       return -1;
    }
}


void mzdisk_dlg_rename_note ( const char *candidate_path, char *out, int out_size )
{
    if ( !out || out_size <= 0 ) return;
    if ( !candidate_path || !candidate_path[0] ) {
        snprintf ( out, (size_t) out_size, "%s", _ ( "Rename keeps both files: the new one gets a ~N suffix." ) );
        return;
    }
    const char *base = candidate_path;
    for ( const char *p = candidate_path; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) base = p + 1;
    }
    snprintf ( out, (size_t) out_size, _ ( "Rename keeps both files: the new one is saved as %s." ), base );
}


size_t mzdisk_dlg_utf8_cut_len ( const char *s, size_t len )
{
    if ( !s ) return 0;
    /* úvodní bajt poslední sekvence hledáme nejvýš 4 bajty od konce */
    size_t i = len;
    size_t back = 0;
    while ( i > 0 && back < 4 ) {
        const unsigned char c = (unsigned char) s[i - 1];
        if ( ( c & 0xC0 ) != 0x80 ) {
            if ( c < 0xC0 ) return len;                 /* ASCII: konec je celý */
            size_t need = 2;
            if ( c >= 0xF0 ) need = 4;
            else if ( c >= 0xE0 ) need = 3;
            const size_t have = len - ( i - 1 );
            return ( have < need ) ? ( i - 1 ) : len;
        }
        i--;
        back++;
    }
    return len;                                         /* bez úvodního bajtu: nechat */
}


bool mzdisk_dlg_append_line ( char *buf, size_t size, int *len, const char *fmt, ... )
{
    if ( !buf || size == 0 || !len || !fmt ) return false;
    size_t cur = ( *len > 0 ) ? (size_t) *len : 0;
    if ( cur > size - 1 ) cur = size - 1;
    if ( cur >= size - 1 ) {
        buf[cur] = '\0';
        *len = (int) cur;
        return false;
    }

    va_list ap;
    va_start ( ap, fmt );
    const int n = vsnprintf ( buf + cur, size - cur, fmt, ap );
    va_end ( ap );

    if ( n < 0 ) {
        buf[cur] = '\0';
        *len = (int) cur;
        return false;
    }
    if ( (size_t) n >= size - cur ) {
        /* ořez: nechat jen celé znaky UTF-8 */
        const size_t cut = mzdisk_dlg_utf8_cut_len ( buf, size - 1 );
        buf[cut] = '\0';
        *len = (int) cut;
        return false;
    }
    *len = (int) ( cur + (size_t) n );
    return true;
}


bool mzdisk_dlg_append_file_error ( char *buf, size_t size, const char *who, en_MZDSK_RES res, bool trailing )
{
    if ( !buf || size == 0 || !who ) return false;
    int len = (int) strlen ( buf );
    return mzdisk_dlg_append_line ( buf, size, &len, "%s%s: %s%s", ( !trailing && len > 0 ) ? "\n" : "", who,
                                    _ ( mzdisk_dlg_res_reason ( res ) ), trailing ? "\n" : "" );
}


void mzdisk_dlg_save_failure_text ( char *buf, size_t size, en_MZDSK_RES res,
                                    const char *detail, const char *rescue_path,
                                    bool rescue_current )
{
    if ( !buf || size == 0 ) return;
    int len = 0;
    buf[0] = '\0';
    if ( !mzdisk_dlg_append_line ( buf, size, &len, "%s", _ ( mzdisk_dlg_res_reason ( res ) ) ) ) return;
    if ( detail && detail[0] ) {
        if ( !mzdisk_dlg_append_line ( buf, size, &len, " (%s)", detail ) ) return;
    }
    if ( rescue_path && rescue_path[0] ) {
        (void) mzdisk_dlg_append_line ( buf, size, &len, "\n\n" );
        /* překlad musí zachovat jediné %s; cesta jde jako argument */
        const char *sentence = rescue_current
            ? _ ( "A complete copy of the modified image was saved to:\n%s" )
            : _ ( "A complete copy from an earlier failed save (without the latest changes) is at:\n%s" );
        (void) mzdisk_dlg_append_line ( buf, size, &len, sentence, rescue_path );
    }
}
