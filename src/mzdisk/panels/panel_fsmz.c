/**
 * @file panel_fsmz.c
 * @brief Naplnění datového modelu FSMZ adresáře a souborové operace.
 *
 * Čte adresářové položky přes fsmz_read_dir() iterátor a konvertuje
 * Sharp MZ ASCII názvy souborů na standardní ASCII. Implementuje
 * Get (export do MZF) a Put (import z MZF) operace.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdlib.h>
#include <string.h>
#include "panel_fsmz.h"
#include "dialogs.h"
#include "i18n.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


_Static_assert ( PANEL_FSMZ_MAX_FILES <= PANEL_DIR_MAX_ROWS, "model adresáře musí pojmout všechny FSMZ soubory" );


void panel_fsmz_load ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc )
{
    /* filtr, dočasný detail úzkého okna a stav dialogů přežijí načtení disku */
    char filter[PANEL_DIR_FILTER_MAX];
    memcpy ( filter, data->dir.filter, sizeof ( filter ) );
    const bool narrow_on = data->dir.detail_narrow_on;
    st_PANEL_FSMZ_DLG dlg = data->dlg;

    memset ( data, 0, sizeof ( *data ) );
    panel_dir_init ( &data->dir );
    memcpy ( data->dir.filter, filter, sizeof ( filter ) );
    data->dir.filter[sizeof ( filter ) - 1] = '\0';
    data->dir.detail_narrow_on = narrow_on;
    data->dlg = dlg;
    /* indexy souborů se mohly posunout: rozpracovaná pole hlavičky načte detail znovu */
    data->dlg.hdr.file_idx = -1;

    st_FSMZ_DIR dir;
    if ( fsmz_open_dir ( disc, &dir ) != MZDSK_RES_OK ) {
        return;
    }

    en_MZDSK_RES res;
    st_FSMZ_DIR_ITEM *item;

    while ( ( item = fsmz_read_dir ( disc, &dir, FSMZ_MAX_DIR_ITEMS, &res ) ) != NULL ) {
        if ( res != MZDSK_RES_OK ) break;

        /* přeskočit smazané položky (ftype == 0x00) */
        if ( item->ftype == 0x00 ) continue;

        if ( data->file_count >= PANEL_FSMZ_MAX_FILES ) break;

        st_PANEL_FSMZ_FILE *f = &data->files[data->file_count];
        /* Audit L-28: dir.position vždy >= 2 (po IPLPRO bloku), ale pojistka
           proti nekonzistentnímu stavu iterátoru. */
        f->index = ( dir.position >= 2 ) ? (uint8_t) ( dir.position - 2 ) : 0;
        f->ftype = item->ftype;
        f->size = item->fsize;
        f->start_addr = item->fstrt;
        f->exec_addr = item->fexec;
        f->block = item->block;
        f->locked = ( item->locked != 0 );

        /* uložit originální Sharp MZ jméno (pro get/put operace) */
        memcpy ( f->mz_fname, item->fname, FSMZ_FNAME_LENGTH );

        /* konverze Sharp MZ ASCII -> ASCII bajt po bajtu */
        int j = 0;
        while ( j < FSMZ_FNAME_LENGTH && item->fname[j] != FSMZ_FNAME_TERMINATOR && item->fname[j] >= 0x20 ) {
            f->name[j] = (char) sharpmz_cnv_from ( item->fname[j] );
            j++;
        }
        f->name[j] = '\0';

        data->file_count++;
    }

    data->is_loaded = true;
}


void panel_fsmz_dlg_release ( st_PANEL_FSMZ_DATA *data )
{
    if ( !data ) return;
    memset ( &data->dlg, 0, sizeof ( data->dlg ) );
    data->dlg.rename_index = -1;
    data->dlg.hdr.file_idx = -1;
    memset ( &data->bulk_get, 0, sizeof ( data->bulk_get ) );
}


/**
 * @brief Převede nejvýš FSMZ_FNAME_LENGTH bajtů jména Sharp MZ ASCII na UTF-8 (sada EU nebo JP podle režimu).
 *
 * @param mz       Surové bajty (končí terminátorem 0x0D, nulou nebo znakem pod 0x20).
 * @param charset  Režim kódování (en_MZDSK_NAME_CHARSET).
 * @param out      Výstupní buffer (out_size > 0), vždy ukončený nulou.
 * @param out_size Velikost bufferu.
 */
static void mzname_to_utf8 ( const uint8_t *mz, int charset, char *out, int out_size )
{
    out[0] = '\0';
    int len = 0;
    while ( len < FSMZ_FNAME_LENGTH && mz[len] != FSMZ_FNAME_TERMINATOR && mz[len] >= 0x20 ) len++;
    if ( len == 0 ) return;

    const bool eu = ( charset == MZDSK_NAME_CHARSET_EU_UTF8 || charset == MZDSK_NAME_CHARSET_EU_ASCII
                      || charset == MZDSK_NAME_CHARSET_EU_CG1 || charset == MZDSK_NAME_CHARSET_EU_CG2 );
    sharpmz_str_to_utf8 ( mz, (size_t) len, out, (size_t) out_size,
                          eu ? SHARPMZ_CHARSET_EU : SHARPMZ_CHARSET_JP );
}


void panel_fsmz_name_utf8 ( const st_PANEL_FSMZ_FILE *f, int charset, char *out, int out_size )
{
    if ( !out || out_size <= 0 ) return;
    out[0] = '\0';
    if ( !f ) return;
    mzname_to_utf8 ( f->mz_fname, charset, out, out_size );
}


void panel_fsmz_mzname_utf8 ( const char *mz_name, int charset, char *out, int out_size )
{
    if ( !out || out_size <= 0 ) return;
    out[0] = '\0';
    if ( !mz_name ) return;
    /* klíč mapy je ukončený nulou: nula (< 0x20) ukončí jméno jako terminátor */
    uint8_t raw[FSMZ_FNAME_LENGTH];
    memset ( raw, 0, sizeof ( raw ) );
    for ( int i = 0; i < FSMZ_FNAME_LENGTH && mz_name[i]; i++ ) raw[i] = (uint8_t) mz_name[i];
    mzname_to_utf8 ( raw, charset, out, out_size );
}


void panel_fsmz_dir_update ( st_PANEL_FSMZ_DATA *data, int charset )
{
    bool match[PANEL_FSMZ_MAX_FILES];
    int n = data->file_count;
    if ( n < 0 ) n = 0;
    if ( n > PANEL_FSMZ_MAX_FILES ) n = PANEL_FSMZ_MAX_FILES;

    for ( int i = 0; i < n; i++ ) {
        char name[80];
        panel_fsmz_name_utf8 ( &data->files[i], charset, name, (int) sizeof ( name ) );
        match[i] = panel_dir_name_match ( data->dir.filter, name );
    }
    panel_dir_update_visible ( &data->dir, data->selected, n, match );
}


bool panel_fsmz_reveal ( st_PANEL_FSMZ_DATA *data, int slot )
{
    if ( !data || slot < 0 ) return false;
    int n = data->file_count;
    if ( n > PANEL_FSMZ_MAX_FILES ) n = PANEL_FSMZ_MAX_FILES;

    int row = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( data->files[i].index == slot ) {
            row = i;
            break;
        }
    }
    if ( row < 0 ) return false;

    /* prázdný filtr vyhovuje každému jménu bez ohledu na kódování: viditelné jsou všechny řádky */
    data->dir.filter[0] = '\0';
    panel_dir_update_visible ( &data->dir, data->selected, n, NULL );
    panel_dir_select_only ( &data->dir, data->selected, row );
    data->dir.scroll_to_selected = true;
    return true;
}


int panel_fsmz_delete_selected ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, en_MZDSK_RES *first_err,
                                 char *err, int err_size )
{
    int failed = 0;
    if ( first_err ) *first_err = MZDSK_RES_OK;
    if ( err && err_size > 0 ) err[0] = '\0';

    for ( int i = data->file_count - 1; i >= 0; i-- ) {
        if ( !data->selected[i] ) continue;
        en_MZDSK_RES res = panel_fsmz_delete_file ( disc, &data->files[i] );
        if ( res == MZDSK_RES_OK ) {
            data->selected[i] = false;
        } else {
            if ( failed == 0 && first_err ) *first_err = res;
            /* každý soubor svůj důvod (dřív všechny řádky dostaly důvod první chyby) */
            if ( err && err_size > 0 ) {
                (void) mzdisk_dlg_append_file_error ( err, (size_t) err_size, data->files[i].name, res, true );
            }
            failed++;
        }
    }
    return failed;
}


en_MZDSK_RES panel_fsmz_get_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, const char *mzf_path )
{
    /* Heap místo stacku - viz komentář v panel_boot.c. Audit H-24. */
    uint8_t *body = malloc ( 0xFFFF );
    if ( !body ) return MZDSK_RES_UNKNOWN_ERROR;

    /* data podle rozložení (řetěz 03h, záznamy 04h, jinak souvisle);
       pozice v adresáři = index + 1 */
    uint32_t size = 0;
    en_MZDSK_RES err = fsmz_read_file_by_position ( disc, FSMZ_MAX_DIR_ITEMS, (uint8_t) ( file->index + 1 ),
                                                    body, 0xFFFF, &size, NULL );
    if ( err != MZDSK_RES_OK ) {
        free ( body );
        return err;
    }

    /* MZF hlavička z adresářové položky, délka = délka přečtených dat */
    st_MZF_HEADER *mzfhdr = mzf_tools_create_mzfhdr (
        file->ftype, (uint16_t) size, file->start_addr, file->exec_addr,
        (const uint8_t *) file->mz_fname, FSMZ_FNAME_LENGTH - 1, NULL
    );
    if ( !mzfhdr ) {
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* paměťový handler pro MZF soubor */
    st_HANDLER *handler = generic_driver_open_memory ( NULL, &g_memory_driver_realloc, 1 );
    if ( !handler ) {
        free ( mzfhdr );
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    handler->spec.memspec.swelling_enabled = 1;

    /* zapsat MZF hlavičku */
    if ( EXIT_SUCCESS != mzf_write_header ( handler, mzfhdr ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    if ( EXIT_SUCCESS != mzf_write_body ( handler, body, (uint16_t) size ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* uložit na lokální disk */
    if ( EXIT_SUCCESS != generic_driver_save_memory ( handler, (char *) mzf_path ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    generic_driver_close ( handler );
    free ( handler );
    free ( mzfhdr );
    free ( body );
    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_fsmz_put_file ( st_MZDSK_DISC *disc, const char *mzf_path )
{
    /* načíst MZF soubor do paměti */
    st_HANDLER *handler = generic_driver_open_memory_from_file ( NULL, &g_memory_driver_realloc, mzf_path );
    if ( !handler ) return MZDSK_RES_UNKNOWN_ERROR;

    generic_driver_set_handler_readonly_status ( handler, 1 );

    /* přečíst MZF hlavičku */
    st_MZF_HEADER mzfhdr;
    if ( EXIT_SUCCESS != mzf_read_header ( handler, &mzfhdr ) ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* Heap místo stacku - viz komentář výše. Audit H-24. */
    uint8_t *data = malloc ( 0xFFFF );
    if ( !data ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* přečíst MZF tělo */
    if ( EXIT_SUCCESS != mzf_read_body ( handler, data, mzfhdr.fsize ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( data );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    generic_driver_close ( handler );
    free ( handler );

    /* zapsat soubor na FSMZ disk */
    en_MZDSK_RES write_res = fsmz_write_file (
        disc, mzfhdr.ftype,
        MZF_UINT8_FNAME ( mzfhdr.fname ),
        mzfhdr.fsize, mzfhdr.fstrt, mzfhdr.fexec,
        data, FSMZ_MAX_DIR_ITEMS
    );
    free ( data );
    return write_res;
}


en_MZDSK_RES panel_fsmz_delete_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file )
{
    /* fsmz_unlink_file očekává mutable pointer */
    uint8_t mz_fname[FSMZ_FNAME_LENGTH];
    memcpy ( mz_fname, file->mz_fname, FSMZ_FNAME_LENGTH );
    /* GUI ctí lock flag; force=0 znamená, že uzamčený soubor nelze smazat */
    return fsmz_unlink_file ( disc, mz_fname, FSMZ_MAX_DIR_ITEMS, 0 );
}


en_MZDSK_RES panel_fsmz_rename_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, const char *new_ascii_name )
{
    uint8_t old_mz[FSMZ_FNAME_LENGTH];
    uint8_t new_mz[FSMZ_FNAME_LENGTH];

    memcpy ( old_mz, file->mz_fname, FSMZ_FNAME_LENGTH );
    fsmz_tool_convert_ascii_to_mzfname ( new_mz, (char *) new_ascii_name, 0 );

    /* GUI ctí lock flag; force=0 znamená, že uzamčený soubor nelze přejmenovat */
    return fsmz_rename_file ( disc, old_mz, new_mz, FSMZ_MAX_DIR_ITEMS, 0 );
}


en_MZDSK_RES panel_fsmz_set_addr ( st_MZDSK_DISC *disc,
                                    const st_PANEL_FSMZ_FILE *file,
                                    uint16_t fstrt, uint16_t fexec,
                                    uint8_t ftype )
{
    if ( disc == NULL || file == NULL ) return MZDSK_RES_INVALID_PARAM;
    if ( ftype == 0x00 ) return MZDSK_RES_INVALID_PARAM;

    uint8_t mz_fname[FSMZ_FNAME_LENGTH];
    memcpy ( mz_fname, file->mz_fname, FSMZ_FNAME_LENGTH );

    /* GUI ctí lock flag (force=0) */
    return fsmz_set_addr ( disc, mz_fname, &fstrt, &fexec, &ftype,
                            FSMZ_MAX_DIR_ITEMS, 0 );
}


en_MZDSK_RES panel_fsmz_lock_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, bool locked )
{
    en_MZDSK_RES err;
    st_FSMZ_DIR dir;

    /* najít položku v adresáři podle ID */
    st_FSMZ_DIR_ITEM *item = fsmz_tool_get_diritem_pointer_and_dir_by_id (
        disc, file->index, &dir, FSMZ_MAX_DIR_ITEMS, &err
    );
    if ( !item || err != MZDSK_RES_OK ) return err ? err : MZDSK_RES_UNKNOWN_ERROR;

    /* nastavit příznak a zapsat blok zpět */
    item->locked = locked ? 1 : 0;
    return fsmz_write_dirblock ( disc, &dir, FSMZ_MAX_DIR_ITEMS );
}


const char* panel_fsmz_type_str ( uint8_t ftype )
{
    switch ( ftype ) {
        case 0x01: return "OBJ";
        case 0x02: return "BTX";
        case 0x03: return "BSD";
        case 0x04: return "BRD";
        case 0x05: return "RB";
        default:   return "???";
    }
}


int panel_fsmz_free_entries ( const st_PANEL_FSMZ_DATA *data )
{
    if ( !data ) return 0;
    const int free_entries = FSMZ_MAX_DIR_ITEMS - data->file_count;
    return ( free_entries > 0 ) ? free_entries : 0;
}


bool panel_fsmz_type_valid ( unsigned int ftype )
{
    return ftype >= 0x01 && ftype <= 0xFF;
}


/**
 * @brief Znovu načte adresář se zachováním stavu adresáře a výběru.
 *
 * Pro zápisy, které nemění pozice souborů (pole hlavičky, zámek): jména
 * zůstávají, takže viditelnost řádků podle filtru platí dál. Když se počet
 * souborů změnil (disk změnil někdo jiný), nechá výsledek panel_fsmz_load()
 * (prázdný výběr; viditelnost přepočítá další panel_fsmz_dir_update()).
 *
 * @param data Datový model.
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @post `dlg.hdr.file_idx == -1` (viz panel_fsmz_load()).
 */
static void fsmz_reload_keep_view ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc )
{
    const st_PANEL_DIR_STATE dir = data->dir;
    bool selected[PANEL_FSMZ_MAX_FILES];
    memcpy ( selected, data->selected, sizeof ( selected ) );
    const int count = data->file_count;

    panel_fsmz_load ( data, disc );
    if ( data->file_count != count ) return;
    data->dir = dir;
    memcpy ( data->selected, selected, sizeof ( selected ) );
}


en_MZDSK_RES panel_fsmz_commit_header ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, int file_idx,
                                        int field, unsigned int value )
{
    if ( !data || !disc ) return MZDSK_RES_INVALID_PARAM;
    if ( file_idx < 0 || file_idx >= data->file_count ) return MZDSK_RES_INVALID_PARAM;
    const st_PANEL_FSMZ_FILE *f = &data->files[file_idx];
    unsigned int ftype = f->ftype;
    unsigned int fstrt = f->start_addr;
    unsigned int fexec = f->exec_addr;
    switch ( field ) {
        case 0:
            if ( !panel_fsmz_type_valid ( value ) ) return MZDSK_RES_INVALID_PARAM;
            ftype = value;
            break;
        case 1:
            if ( value > 0xFFFF ) return MZDSK_RES_INVALID_PARAM;
            fstrt = value;
            break;
        case 2:
            if ( value > 0xFFFF ) return MZDSK_RES_INVALID_PARAM;
            fexec = value;
            break;
        default:
            return MZDSK_RES_INVALID_PARAM;
    }

    const en_MZDSK_RES res = panel_fsmz_set_addr ( disc, f, (uint16_t) fstrt, (uint16_t) fexec, (uint8_t) ftype );
    if ( res != MZDSK_RES_OK ) return res;

    fsmz_reload_keep_view ( data, disc );
    if ( file_idx < data->file_count && data->dir.visible[file_idx] ) {
        panel_dir_select_only ( &data->dir, data->selected, file_idx );
    }
    return MZDSK_RES_OK;
}


int panel_fsmz_lock_selected ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, int tri, en_MZDSK_RES *first_err,
                               char *err, int err_size )
{
    if ( first_err ) *first_err = MZDSK_RES_OK;
    if ( err && err_size > 0 ) err[0] = '\0';
    if ( !data || !disc ) return 0;
    if ( tri != PANEL_DIR_TRI_SET && tri != PANEL_DIR_TRI_CLEAR ) return 0;
    const bool locked = ( tri == PANEL_DIR_TRI_SET );

    int writes = 0;
    for ( int i = 0; i < data->file_count; i++ ) {
        if ( !data->selected[i] || !data->dir.visible[i] ) continue;
        if ( data->files[i].locked == locked ) continue;
        const en_MZDSK_RES res = panel_fsmz_lock_file ( disc, &data->files[i], locked );
        if ( res == MZDSK_RES_OK ) {
            writes++;
        } else {
            if ( first_err && *first_err == MZDSK_RES_OK ) *first_err = res;
            /* jméno ještě ze starých dat: nové načtení níže může pořadí změnit */
            if ( err && err_size > 0 ) {
                (void) mzdisk_dlg_append_file_error ( err, (size_t) err_size, data->files[i].name, res, false );
            }
        }
    }
    if ( writes > 0 ) fsmz_reload_keep_view ( data, disc );
    return writes;
}


en_MZDSK_RES panel_fsmz_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                     mzdisk_bg_log_fn_t log, void *log_data )
{
    if ( !disc || !args ) return MZDSK_RES_INVALID_PARAM;
    st_PANEL_FSMZ_DEFRAG_ARGS a;
    memcpy ( &a, args, sizeof ( a ) );
    return fsmz_tool_defrag ( disc, a.dir_items, log, log_data );
}
