/**
 * @file panel_cpm.c
 * @brief Naplnění datového modelu CP/M adresáře a souborové operace.
 *
 * Implementuje panel_cpm_load() - načtení directory listingu - a souborové
 * operace Get/Put/Delete/Rename/atributy volající knihovnu mzdsk_cpm,
 * viditelnost řádků (filtr jména a usera) a panel_cpm_reveal() pro
 * "Show in Directory" z Block Map. Vlastníky bloků a mapu disku počítá
 * od dávky D4 jen model Block Map (panel_map.c).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "panel_cpm.h"
#include "cpm_names.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "dialogs.h"
#include "i18n.h"


_Static_assert ( PANEL_CPM_MAX_FILES <= PANEL_DIR_MAX_ROWS, "model adresáře musí pojmout všechny CP/M soubory" );


void panel_cpm_load ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    /* zachovat error stav a filter_user přes reload */
    bool had_error = data->has_error;
    char saved_msg[512];
    if ( had_error ) strncpy ( saved_msg, data->error_msg, sizeof ( saved_msg ) );
    int saved_filter_user = data->filter_user;
    /* filtr jména, dočasný detail úzkého okna a stav dialogů přežijí načtení disku */
    char saved_filter[PANEL_DIR_FILTER_MAX];
    memcpy ( saved_filter, data->dir.filter, sizeof ( saved_filter ) );
    st_PANEL_CPM_DLG saved_dlg = data->dlg;
    const bool saved_narrow_on = data->dir.detail_narrow_on;

    /* rozpracovaný hromadný Get končí: memset by buffer jen zapomněl (únik) */
    free ( data->bulk_get.shared_buf );
    memset ( data, 0, sizeof ( *data ) );
    panel_dir_init ( &data->dir );
    memcpy ( data->dir.filter, saved_filter, sizeof ( saved_filter ) );
    data->dir.filter[sizeof ( saved_filter ) - 1] = '\0';
    /* dočasné zapnutí detailu v úzkém okně končí až rozšířením okna, ne zápisem na disk */
    data->dir.detail_narrow_on = saved_narrow_on;
    data->dlg = saved_dlg;
    data->filter_user = saved_filter_user;

    /* uložit kopii DPB a formátu pro souborové operace */
    memcpy ( &data->dpb, &detect->cpm_dpb, sizeof ( st_MZDSK_CPM_DPB ) );
    data->cpm_format = detect->cpm_format;

    data->file_count = mzdsk_cpm_read_directory_ex (
        disc, &detect->cpm_dpb, data->files, PANEL_CPM_MAX_FILES
    );

    if ( data->file_count < 0 ) {
        data->file_count = 0;
        return;
    }

    /* sanitizace jmen sdílená s klíčem souboru Block Map (panel_cpm_reveal()) */
    for ( int i = 0; i < data->file_count; i++ ) {
        cpm_names_sanitize ( &data->files[i] );
    }

    switch ( detect->cpm_format ) {
        case MZDSK_CPM_FORMAT_SD:
            strncpy ( data->preset_name, "SD (Lamac)", sizeof ( data->preset_name ) );
            break;
        case MZDSK_CPM_FORMAT_HD:
            strncpy ( data->preset_name, "HD (Lucky-Soft)", sizeof ( data->preset_name ) );
            break;
        case MZDSK_CPM_FORMAT_PCPM80:
            strncpy ( data->preset_name, "P-CP/M80 (Sharp)", sizeof ( data->preset_name ) );
            break;
        case MZDSK_CPM_FORMAT_PCPM80_10:
            strncpy ( data->preset_name, "P-CP/M80 10x512 (Sharp)", sizeof ( data->preset_name ) );
            break;
        default:
            strncpy ( data->preset_name, "Custom", sizeof ( data->preset_name ) );
            break;
    }

    data->is_loaded = true;

    /* obnovit error stav */
    if ( had_error ) {
        data->has_error = true;
        strncpy ( data->error_msg, saved_msg, sizeof ( data->error_msg ) );
    }
}


uint32_t panel_cpm_get_file_buffer_size ( const st_MZDSK_CPM_DPB *dpb )
{
    if ( dpb == NULL ) return 0;
    return (uint32_t) ( dpb->dsm + 1 ) * dpb->block_size;
}


en_MZDSK_RES panel_cpm_get_file_with_buffer ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                               const st_MZDSK_CPM_FILE_INFO_EX *file,
                                               const char *output_path,
                                               uint8_t *buffer, uint32_t buf_size )
{
    if ( disc == NULL || dpb == NULL || file == NULL ||
         output_path == NULL || buffer == NULL ) {
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    if ( buf_size < panel_cpm_get_file_buffer_size ( dpb ) ) {
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    uint32_t bytes_read = 0;
    en_MZDSK_RES res = mzdsk_cpm_read_file ( disc, dpb,
        file->filename, file->extension, file->user,
        buffer, buf_size, &bytes_read );
    if ( res != MZDSK_RES_OK ) return res;

    /* zapsat na lokální disk */
    FILE *fp = fopen ( output_path, "wb" );
    if ( !fp ) return MZDSK_RES_DSK_ERROR;

    size_t written = fwrite ( buffer, 1, bytes_read, fp );
    const bool closed = ( fclose ( fp ) == 0 );  /* plný svazek se může ohlásit až tady */

    return ( closed && written == bytes_read ) ? MZDSK_RES_OK : MZDSK_RES_DSK_ERROR;
}


en_MZDSK_RES panel_cpm_get_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                   const st_MZDSK_CPM_FILE_INFO_EX *file, const char *output_path )
{
    /* Audit M-36: jednorázová alokace bufferu pro single-file export.
       Pro bulk export (multi-select) volající alokuje buffer jednou
       přes panel_cpm_get_file_buffer_size() a reusuje přes
       panel_cpm_get_file_with_buffer(). */
    uint32_t buf_size = panel_cpm_get_file_buffer_size ( dpb );
    if ( buf_size == 0 ) return MZDSK_RES_UNKNOWN_ERROR;

    uint8_t *buffer = (uint8_t *) malloc ( buf_size );
    if ( buffer == NULL ) return MZDSK_RES_UNKNOWN_ERROR;

    en_MZDSK_RES res = panel_cpm_get_file_with_buffer ( disc, dpb, file,
                                                        output_path, buffer, buf_size );
    free ( buffer );
    return res;
}


en_MZDSK_RES panel_cpm_put_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                   const char *input_path,
                                   const char *cpm_name, const char *cpm_ext, uint8_t user )
{
    /* přečíst vstupní soubor */
    FILE *fp = fopen ( input_path, "rb" );
    if ( !fp ) return MZDSK_RES_DSK_ERROR;

    fseek ( fp, 0, SEEK_END );
    long file_size = ftell ( fp );
    fseek ( fp, 0, SEEK_SET );

    if ( file_size < 0 ) {
        fclose ( fp );
        return MZDSK_RES_DSK_ERROR;
    }
    /* mez jako mzdsk-cpm put: nejvýš kapacita disku (dřív 0xFFFF, mez těla MZF) */
    if ( (unsigned long) file_size > (unsigned long) ( dpb->dsm + 1 ) * dpb->block_size ) {
        fclose ( fp );
        return MZDSK_RES_DISK_FULL;
    }

    uint8_t *buffer = (uint8_t *) malloc ( (size_t) file_size );
    if ( !buffer ) {
        fclose ( fp );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    size_t read_count = fread ( buffer, 1, (size_t) file_size, fp );
    fclose ( fp );

    if ( (long) read_count != file_size ) {
        free ( buffer );
        return MZDSK_RES_DSK_ERROR;
    }

    en_MZDSK_RES res = mzdsk_cpm_write_file ( disc, dpb, cpm_name, cpm_ext, user,
                                                buffer, (uint32_t) file_size );
    free ( buffer );
    return res;
}


en_MZDSK_RES panel_cpm_get_file_mzf ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                       const st_MZDSK_CPM_FILE_INFO_EX *file, const char *output_path )
{
    /* přečíst data souboru */
    uint32_t buf_size = (uint32_t) ( dpb->dsm + 1 ) * dpb->block_size;
    uint8_t *buffer = (uint8_t *) malloc ( buf_size );
    if ( !buffer ) return MZDSK_RES_UNKNOWN_ERROR;

    uint32_t bytes_read = 0;
    en_MZDSK_RES res = mzdsk_cpm_read_file ( disc, dpb,
        file->filename, file->extension, file->user,
        buffer, buf_size, &bytes_read );

    if ( res != MZDSK_RES_OK ) {
        free ( buffer );
        return res;
    }

    /* zjistit atributy */
    uint8_t attrs = 0;
    if ( file->read_only ) attrs |= MZDSK_CPM_ATTR_READ_ONLY;
    if ( file->system )    attrs |= MZDSK_CPM_ATTR_SYSTEM;
    if ( file->archived )  attrs |= MZDSK_CPM_ATTR_ARCHIVED;

    /* zakódovat do MZF CPM-IC */
    uint8_t *mzf_data = NULL;
    uint32_t mzf_size = 0;
    res = mzdsk_cpm_mzf_encode ( buffer, bytes_read,
        file->filename, file->extension, attrs,
        MZDSK_CPM_MZF_DEFAULT_ADDR, &mzf_data, &mzf_size );
    free ( buffer );

    if ( res != MZDSK_RES_OK ) return res;

    /* zapsat na lokální disk */
    FILE *fp = fopen ( output_path, "wb" );
    if ( !fp ) {
        free ( mzf_data );
        return MZDSK_RES_DSK_ERROR;
    }

    size_t written = fwrite ( mzf_data, 1, mzf_size, fp );
    const bool closed = ( fclose ( fp ) == 0 );  /* plný svazek se může ohlásit až tady */
    free ( mzf_data );

    return ( closed && written == mzf_size ) ? MZDSK_RES_OK : MZDSK_RES_DSK_ERROR;
}


en_MZDSK_RES panel_cpm_get_file_mzf_ex ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                           const st_MZDSK_CPM_FILE_INFO_EX *file,
                                           const char *output_path,
                                           const st_PANEL_CPM_MZF_EXPORT *opts )
{
    if ( !opts ) return MZDSK_RES_INVALID_PARAM;

    /* přečíst data souboru */
    uint32_t buf_size = (uint32_t) ( dpb->dsm + 1 ) * dpb->block_size;
    uint8_t *buffer = (uint8_t *) malloc ( buf_size );
    if ( !buffer ) return MZDSK_RES_UNKNOWN_ERROR;

    uint32_t bytes_read = 0;
    en_MZDSK_RES res = mzdsk_cpm_read_file ( disc, dpb,
        file->filename, file->extension, file->user,
        buffer, buf_size, &bytes_read );

    if ( res != MZDSK_RES_OK ) {
        free ( buffer );
        return res;
    }

    /* zjistit atributy */
    uint8_t attrs = 0;
    if ( file->read_only ) attrs |= MZDSK_CPM_ATTR_READ_ONLY;
    if ( file->system )    attrs |= MZDSK_CPM_ATTR_SYSTEM;
    if ( file->archived )  attrs |= MZDSK_CPM_ATTR_ARCHIVED;

    /* zakódovat do MZF s rozšířenými volbami */
    uint8_t *mzf_data = NULL;
    uint32_t mzf_size = 0;
    res = mzdsk_cpm_mzf_encode_ex ( buffer, bytes_read,
        file->filename, file->extension, attrs,
        (uint8_t) opts->ftype, (uint16_t) opts->exec_addr,
        (uint16_t) opts->strt_addr,
        ( opts->ftype == MZDSK_CPM_MZF_FTYPE && opts->encode_attrs ) ? 1 : 0,
        &mzf_data, &mzf_size );
    free ( buffer );

    if ( res != MZDSK_RES_OK ) return res;

    /* zapsat na lokální disk */
    FILE *fp = fopen ( output_path, "wb" );
    if ( !fp ) {
        free ( mzf_data );
        return MZDSK_RES_DSK_ERROR;
    }

    size_t written = fwrite ( mzf_data, 1, mzf_size, fp );
    const bool closed = ( fclose ( fp ) == 0 );  /* plný svazek se může ohlásit až tady */
    free ( mzf_data );

    return ( closed && written == mzf_size ) ? MZDSK_RES_OK : MZDSK_RES_DSK_ERROR;
}


void panel_cpm_mzf_export_init ( st_PANEL_CPM_MZF_EXPORT *opts )
{
    if ( !opts ) return;
    memset ( opts, 0, sizeof ( *opts ) );
    opts->ftype = MZDSK_CPM_MZF_FTYPE;
    opts->exec_addr = MZDSK_CPM_MZF_DEFAULT_ADDR;
    opts->strt_addr = MZDSK_CPM_MZF_DEFAULT_ADDR;
    opts->encode_attrs = true;
}


en_MZDSK_RES panel_cpm_put_file_mzf_ex ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                          const char *mzf_path,
                                          const char *override_name,
                                          const char *override_ext,
                                          uint8_t user )
{
    /* přečíst MZF soubor */
    FILE *fp = fopen ( mzf_path, "rb" );
    if ( !fp ) return MZDSK_RES_DSK_ERROR;

    fseek ( fp, 0, SEEK_END );
    long file_size = ftell ( fp );
    fseek ( fp, 0, SEEK_SET );

    if ( file_size < 128 ) {
        fclose ( fp );
        return MZDSK_RES_FORMAT_ERROR;
    }

    uint8_t *mzf_data = (uint8_t *) malloc ( (size_t) file_size );
    if ( !mzf_data ) {
        fclose ( fp );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    size_t read_count = fread ( mzf_data, 1, (size_t) file_size, fp );
    fclose ( fp );

    if ( (long) read_count != file_size ) {
        free ( mzf_data );
        return MZDSK_RES_DSK_ERROR;
    }

    /* dekódovat MZF CPM-IC */
    char cpm_name[9], cpm_ext[4];
    uint8_t cpm_attrs = 0;
    uint8_t *data = NULL;
    uint32_t data_size = 0;

    en_MZDSK_RES res = mzdsk_cpm_mzf_decode ( mzf_data, (uint32_t) file_size,
        cpm_name, cpm_ext, &cpm_attrs, NULL, &data, &data_size );
    free ( mzf_data );

    if ( res != MZDSK_RES_OK ) return res;

    /* Pokud volající poskytl override, přepíšeme jméno/příponu z MZF hlavičky.
       Volající (GUI dialog) je zodpovědný za validaci - tady jen kopírujeme. */
    if ( override_name != NULL ) {
        strncpy ( cpm_name, override_name, sizeof ( cpm_name ) - 1 );
        cpm_name[sizeof ( cpm_name ) - 1] = '\0';
        if ( override_ext != NULL ) {
            strncpy ( cpm_ext, override_ext, sizeof ( cpm_ext ) - 1 );
            cpm_ext[sizeof ( cpm_ext ) - 1] = '\0';
        } else {
            cpm_ext[0] = '\0';
        }
    }

    /* zapsat soubor na CP/M disk */
    res = mzdsk_cpm_write_file ( disc, dpb, cpm_name, cpm_ext, user, data, data_size );
    free ( data );

    if ( res != MZDSK_RES_OK ) return res;

    /* nastavit atributy pokud nějaké jsou */
    if ( cpm_attrs ) {
        mzdsk_cpm_set_attributes ( disc, dpb, cpm_name, cpm_ext, user, cpm_attrs );
    }

    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_cpm_put_file_mzf ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                        const char *mzf_path, uint8_t user )
{
    return panel_cpm_put_file_mzf_ex ( disc, dpb, mzf_path, NULL, NULL, user );
}


en_MZDSK_RES panel_cpm_delete_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                      const st_MZDSK_CPM_FILE_INFO_EX *file )
{
    return mzdsk_cpm_delete_file ( disc, dpb, file->filename, file->extension, file->user );
}


en_MZDSK_RES panel_cpm_rename_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                      const st_MZDSK_CPM_FILE_INFO_EX *file,
                                      const char *new_name, const char *new_ext )
{
    return mzdsk_cpm_rename_file ( disc, dpb,
        file->filename, file->extension, file->user,
        new_name, new_ext );
}


en_MZDSK_RES panel_cpm_set_attrs ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                    const st_MZDSK_CPM_FILE_INFO_EX *file, uint8_t attributes )
{
    return mzdsk_cpm_set_attributes ( disc, dpb, file->filename, file->extension,
                                       file->user, attributes );
}


en_MZDSK_RES panel_cpm_set_user ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                   const st_MZDSK_CPM_FILE_INFO_EX *file, uint8_t new_user )
{
    return mzdsk_cpm_set_user ( disc, dpb, file->filename, file->extension,
                                 file->user, new_user );
}


void panel_cpm_dlg_release ( st_PANEL_CPM_DATA *data )
{
    if ( !data ) return;
    free ( data->bulk_get.shared_buf );
    memset ( &data->bulk_get, 0, sizeof ( data->bulk_get ) );
    memset ( &data->dlg, 0, sizeof ( data->dlg ) );
    data->dlg.rename_index = -1;
}


void panel_cpm_dir_update ( st_PANEL_CPM_DATA *data )
{
    bool match[PANEL_CPM_MAX_FILES];
    int n = data->file_count;
    if ( n < 0 ) n = 0;
    if ( n > PANEL_CPM_MAX_FILES ) n = PANEL_CPM_MAX_FILES;

    for ( int i = 0; i < n; i++ ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[i];
        char name[32];
        cpm_names_key_name ( f, name, sizeof ( name ) );
        match[i] = ( data->filter_user < 0 || f->user == (uint8_t) data->filter_user )
                   && panel_dir_name_match ( data->dir.filter, name );
    }
    panel_dir_update_visible ( &data->dir, data->selected, n, match );
}


bool panel_cpm_reveal ( st_PANEL_CPM_DATA *data, int user, const char *name )
{
    if ( !data || !name || user < 0 || user > 15 ) return false;
    int n = data->file_count;
    if ( n > PANEL_CPM_MAX_FILES ) n = PANEL_CPM_MAX_FILES;

    int row = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( data->files[i].user != (uint8_t) user ) continue;
        char full[32];
        cpm_names_key_name ( &data->files[i], full, sizeof ( full ) );
        if ( strcmp ( full, name ) == 0 ) {
            row = i;
            break;
        }
    }
    if ( row < 0 ) return false;

    data->dir.filter[0] = '\0';
    data->filter_user = user;
    panel_cpm_dir_update ( data );
    panel_dir_select_only ( &data->dir, data->selected, row );
    data->dir.scroll_to_selected = true;
    return true;
}


/**
 * @brief Připojí řádek chyby souboru CP/M "JMÉNO.EXT (user N): <důvod>" do bufferu chyb.
 *
 * Společný tvar jména pro chyby Delete i Attributes (oprava M3 review vlny 2):
 * jméno sanitizované cpm_names_key_name() (stejné jako klíč Block Map)
 * a user přes přeložený msgid "%s (user %d)" (stejný jako seznam modálu
 * Delete). User je v řádku vždy, protože adresář s filtrem "All users"
 * může mít stejné jméno ve více userech. Řádek a důvod skládá
 * mzdisk_dlg_append_file_error().
 *
 * @param err      Buffer chyb (ukončený nulou) nebo NULL (pak bez efektu).
 * @param err_size Velikost bufferu; <= 0 = bez efektu.
 * @param f        Soubor, u kterého operace selhala; NULL = bez efektu.
 * @param res      Kód chyby knihovní operace souboru.
 * @param trailing true = řádek končí '\n' (Delete); false = řádky odděluje '\n' (Attributes).
 * @post `err` zůstane ukončený nulou; ořez po celých znacích UTF-8.
 */
static void cpm_err_append ( char *err, int err_size, const st_MZDSK_CPM_FILE_INFO_EX *f, en_MZDSK_RES res,
                             bool trailing )
{
    if ( !err || err_size <= 0 || !f ) return;
    char fn[16];
    cpm_names_key_name ( f, fn, sizeof ( fn ) );
    char who[96];
    snprintf ( who, sizeof ( who ), _ ( "%s (user %d)" ), fn, (int) f->user );
    (void) mzdisk_dlg_append_file_error ( err, (size_t) err_size, who, res, trailing );
}


int panel_cpm_delete_selected ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, en_MZDSK_RES *first_err,
                                char *err, int err_size )
{
    int failed = 0;
    if ( first_err ) *first_err = MZDSK_RES_OK;
    if ( err && err_size > 0 ) err[0] = '\0';

    for ( int i = data->file_count - 1; i >= 0; i-- ) {
        if ( !data->selected[i] ) continue;
        en_MZDSK_RES res = panel_cpm_delete_file ( disc, &data->dpb, &data->files[i] );
        if ( res == MZDSK_RES_OK ) {
            data->selected[i] = false;
        } else {
            if ( failed == 0 && first_err ) *first_err = res;
            /* každý soubor svůj důvod (dřív všechny řádky dostaly důvod první chyby) */
            cpm_err_append ( err, err_size, &data->files[i], res, true );
            failed++;
        }
    }
    return failed;
}


int panel_cpm_find ( const st_PANEL_CPM_DATA *data, const char *name, const char *ext, int user )
{
    if ( !data || !name || !ext ) return -1;
    for ( int i = 0; i < data->file_count; i++ ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[i];
        if ( (int) f->user == user && strcmp ( f->filename, name ) == 0 && strcmp ( f->extension, ext ) == 0 ) {
            return i;
        }
    }
    return -1;
}


/**
 * @brief Identita souboru přežívající nové načtení adresáře (indexy v files[] se mění).
 */
typedef struct st_CPM_ATTR_TARGET {
    char name[9];               /**< Jméno bez přípony (jako v st_MZDSK_CPM_FILE_INFO_EX). */
    char ext[4];                /**< Přípona. */
    int user;                   /**< User po operaci (původní, nebo nový při úspěšné změně). */
} st_CPM_ATTR_TARGET;


int panel_cpm_apply_attr_form ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                const st_PANEL_CPM_ATTR_FORM *f, int *writes, char *err, int err_size )
{
    st_CPM_ATTR_TARGET targets[PANEL_CPM_MAX_FILES];
    int target_count = 0;
    int failed = 0;
    if ( err && err_size > 0 ) err[0] = '\0';
    if ( writes ) *writes = 0;
    if ( !data || !disc || !f ) return 0;

    for ( int i = 0; i < data->file_count && i < PANEL_CPM_MAX_FILES; i++ ) {
        if ( !data->selected[i] || !data->dir.visible[i] ) continue;
        const st_MZDSK_CPM_FILE_INFO_EX *file = &data->files[i];
        bool ok = true;
        int user_after = file->user;

        /* 1) atributy: stávající bity upravené třístavovými volbami */
        uint8_t bits = 0;
        if ( file->read_only ) bits |= MZDSK_CPM_ATTR_READ_ONLY;
        if ( file->system ) bits |= MZDSK_CPM_ATTR_SYSTEM;
        if ( file->archived ) bits |= MZDSK_CPM_ATTR_ARCHIVED;
        uint8_t nbits = panel_dir_tri_apply ( bits, MZDSK_CPM_ATTR_READ_ONLY, f->ro );
        nbits = panel_dir_tri_apply ( nbits, MZDSK_CPM_ATTR_SYSTEM, f->sys );
        nbits = panel_dir_tri_apply ( nbits, MZDSK_CPM_ATTR_ARCHIVED, f->arc );
        if ( nbits != bits ) {
            en_MZDSK_RES res = panel_cpm_set_attrs ( disc, &data->dpb, file, nbits );
            if ( res == MZDSK_RES_OK ) {
                if ( writes ) ( *writes )++;
            } else {
                cpm_err_append ( err, err_size, file, res, false );
                ok = false;
            }
        }

        /* 2) user: jen při volbě jiného usera, než má soubor */
        if ( f->user >= 0 && f->user <= 15 && f->user != (int) file->user ) {
            en_MZDSK_RES res = panel_cpm_set_user ( disc, &data->dpb, file, (uint8_t) f->user );
            if ( res == MZDSK_RES_OK ) {
                user_after = f->user;
                if ( writes ) ( *writes )++;
            } else {
                cpm_err_append ( err, err_size, file, res, false );
                ok = false;
            }
        }

        if ( !ok ) failed++;
        st_CPM_ATTR_TARGET *t = &targets[target_count++];
        snprintf ( t->name, sizeof ( t->name ), "%s", file->filename );
        snprintf ( t->ext, sizeof ( t->ext ), "%s", file->extension );
        t->user = user_after;
    }

    /* znovu načíst adresář a vybrat dotčené soubory (pokud jsou zobrazené) */
    st_MZDSK_DETECT_RESULT det;
    memset ( &det, 0, sizeof ( det ) );
    memcpy ( &det.cpm_dpb, &data->dpb, sizeof ( det.cpm_dpb ) );
    det.cpm_format = data->cpm_format;
    panel_cpm_load ( data, disc, &det );
    panel_cpm_dir_update ( data );
    for ( int k = 0; k < target_count; k++ ) {
        int idx = panel_cpm_find ( data, targets[k].name, targets[k].ext, targets[k].user );
        if ( idx >= 0 && data->dir.visible[idx] ) data->selected[idx] = true;
    }
    return failed;
}


/**
 * @brief Připíše text do logu kontroly, pokud se vejde (jinak ho zahodí).
 *
 * @param chk Výsledek kontroly.
 * @param fmt printf formát.
 * @post `chk->log` je ukončený nulou, `log_len < sizeof ( chk->log )`.
 */
static void check_log_append ( st_PANEL_CPM_CHECK *chk, const char *fmt, ... )
{
    size_t cap = sizeof ( chk->log );
    if ( (size_t) chk->log_len >= cap - 1 ) return;
    va_list ap;
    va_start ( ap, fmt );
    int n = vsnprintf ( chk->log + chk->log_len, cap - (size_t) chk->log_len, fmt, ap );
    va_end ( ap );
    if ( n < 0 ) return;
    if ( (size_t) n >= cap - (size_t) chk->log_len ) {
        chk->log_len = (int) ( cap - 1 );
    } else {
        chk->log_len += n;
    }
}


void panel_cpm_check_extents ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc )
{
    st_PANEL_CPM_CHECK *chk = &data->check;
    memset ( chk, 0, sizeof ( *chk ) );

    int total_ok = 0;
    for ( int i = 0; i < data->file_count; i++ ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[i];
        st_MZDSK_CPM_EXTENT_CHECK result;

        /* jméno a příponu chce knihovna ořezané, jak je vrací výpis adresáře: se jménem doplněným mezerami
         * nenajde žádný extent a soubor ohlásí jako v pořádku (bug 2026-12-17-020) */
        int rc = mzdsk_cpm_check_extents ( disc, &data->dpb, f->filename, f->extension, f->user, &result );
        if ( rc < 0 ) {
            check_log_append ( chk, "%s.%s (U%d): read error\n", f->filename, f->extension, f->user );
            chk->errors++;
        } else if ( result.count > 0 ) {
            check_log_append ( chk, "%s.%s (U%d): %d missing extent(s)\n",
                               f->filename, f->extension, f->user, result.count );
            chk->errors++;
        } else {
            total_ok++;
        }
    }

    check_log_append ( chk, "\n--- %d file(s) checked, %d OK, %d error(s) ---\n",
                       data->file_count, total_ok, chk->errors );
    chk->done = true;
    chk->report_pending = true;
}


bool panel_cpm_check_take_report ( st_PANEL_CPM_DATA *data, int *errors )
{
    if ( !data || !data->check.done || !data->check.report_pending ) return false;
    data->check.report_pending = false;
    if ( errors ) *errors = data->check.errors;
    return true;
}


en_MZDSK_RES panel_cpm_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                    mzdisk_bg_log_fn_t log, void *log_data )
{
    if ( !disc || !args ) return MZDSK_RES_INVALID_PARAM;
    st_PANEL_CPM_DEFRAG_ARGS a;
    memcpy ( &a, args, sizeof ( a ) );
    return mzdsk_cpm_defrag ( disc, &a.dpb, log, log_data );
}


void panel_cpm_check_invalidate ( st_PANEL_CPM_DATA *data )
{
    if ( !data ) return;
    memset ( &data->check, 0, sizeof ( data->check ) );
}


void panel_cpm_size_text ( uint64_t size, bool exact, char *out, int out_size )
{
    if ( !out || out_size <= 0 ) return;
    if ( !exact && size >= 1024 ) {
        snprintf ( out, (size_t) out_size, "%llu KB", (unsigned long long) ( size / 1024 ) );
    } else {
        snprintf ( out, (size_t) out_size, "%llu B", (unsigned long long) size );
    }
}
