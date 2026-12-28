/**
 * @file panel_mrs.c
 * @brief Naplnění datového modelu MRS adresáře a souborové operace.
 *
 * Čte adresář z MRS konfigurace detekce, řídí viditelnost řádků (filtr
 * jména) a panel_mrs_reveal() pro "Show in Directory" z Block Map. Mapu
 * bloků podle FAT počítá od dávky D4 jen model Block Map (panel_map.c).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "panel_mrs.h"
#include "dialogs.h"
#include "i18n.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


_Static_assert ( PANEL_MRS_MAX_FILES <= PANEL_DIR_MAX_ROWS, "model adresáře musí pojmout všechny MRS soubory" );


void panel_mrs_load ( st_PANEL_MRS_DATA *data, st_MZDSK_DETECT_RESULT *detect )
{
    /* zachovat error stav */
    bool had_error = data->has_error;
    char saved_msg[512];
    if ( had_error ) strncpy ( saved_msg, data->error_msg, sizeof ( saved_msg ) );
    /* filtr jména, dočasný detail úzkého okna a stav dialogů přežijí načtení disku */
    char saved_filter[PANEL_DIR_FILTER_MAX];
    memcpy ( saved_filter, data->dir.filter, sizeof ( saved_filter ) );
    const bool saved_narrow_on = data->dir.detail_narrow_on;
    st_PANEL_MRS_DLG saved_dlg = data->dlg;

    memset ( data, 0, sizeof ( *data ) );
    panel_dir_init ( &data->dir );
    memcpy ( data->dir.filter, saved_filter, sizeof ( saved_filter ) );
    data->dir.filter[sizeof ( saved_filter ) - 1] = '\0';
    data->dir.detail_narrow_on = saved_narrow_on;
    data->dlg = saved_dlg;
    /* indexy souborů se mohly posunout: rozpracovaná pole hlavičky načte detail znovu */
    data->dlg.hdr.file_idx = -1;

    st_FSMRS_CONFIG *config = &detect->mrs_config;
    data->free_blocks = config->free_blocks;

    for ( int i = 0; i < config->max_files && data->file_count < PANEL_MRS_MAX_FILES; i++ ) {
        st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, (uint16_t) i );
        if ( !item ) continue;
        if ( !fsmrs_is_dir_item_active ( item ) ) continue;

        st_PANEL_MRS_FILE *f = &data->files[data->file_count];
        f->index = (uint8_t) i;
        f->file_id = item->file_id;
        f->bsize = item->bsize;
        f->size_bytes = (uint32_t) item->bsize * FSMRS_SECTOR_SIZE;
        f->start_addr = item->fstrt;
        f->exec_addr = item->fexec;

        /* název - 8 znaků, sanitizovat non-ASCII, oříznout jen koncové mezery jako CLI
           (mezera uvnitř jména zůstane, bug 2026-12-14-003) */
        int j = 0;
        for ( ; j < 8; j++ ) {
            const uint8_t c = item->fname[j];
            f->name[j] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : ' ';
        }
        while ( j > 0 && f->name[j - 1] == ' ' ) j--;
        f->name[j] = '\0';

        /* přípona - 3 znaky, sanitizovat non-ASCII */
        for ( j = 0; j < 3; j++ ) {
            uint8_t c = item->ext[j];
            f->ext[j] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : ' ';
        }
        f->ext[3] = '\0';

        data->file_count++;
    }

    data->is_loaded = true;

    if ( had_error ) {
        data->has_error = true;
        strncpy ( data->error_msg, saved_msg, sizeof ( data->error_msg ) );
    }
}


en_MZDSK_RES panel_mrs_get_file ( st_FSMRS_CONFIG *config,
                                   const st_PANEL_MRS_FILE *file, const char *output_path )
{
    /* najít dir item v MRS konfiguraci */
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_UNKNOWN_ERROR;

    /* přečíst data souboru */
    uint32_t data_size = (uint32_t) file->bsize * FSMRS_SECTOR_SIZE;
    uint8_t *buffer = (uint8_t *) malloc ( data_size );
    if ( !buffer ) return MZDSK_RES_UNKNOWN_ERROR;

    en_MZDSK_RES res = fsmrs_read_file ( config, item, buffer, data_size );
    if ( res != MZDSK_RES_OK ) {
        free ( buffer );
        return res;
    }

    /* zapsat na lokální disk */
    FILE *fp = fopen ( output_path, "wb" );
    if ( !fp ) {
        free ( buffer );
        return MZDSK_RES_DSK_ERROR;
    }

    size_t written = fwrite ( buffer, 1, data_size, fp );
    const bool closed = ( fclose ( fp ) == 0 );  /* plný svazek se může ohlásit až tady */
    free ( buffer );

    return ( closed && written == data_size ) ? MZDSK_RES_OK : MZDSK_RES_DSK_ERROR;
}


en_MZDSK_RES panel_mrs_get_file_mzf_ex ( st_FSMRS_CONFIG *config,
                                          const st_PANEL_MRS_FILE *file,
                                          const char *output_path,
                                          const char *override_name,
                                          uint16_t fstrt, uint16_t fexec )
{
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_UNKNOWN_ERROR;

    uint32_t data_size = (uint32_t) file->bsize * FSMRS_SECTOR_SIZE;
    if ( data_size > MZF_MAX_BODY_SIZE || data_size == 0 ) return MZDSK_RES_INVALID_PARAM;

    uint8_t *buffer = (uint8_t *) malloc ( data_size );
    if ( !buffer ) return MZDSK_RES_UNKNOWN_ERROR;

    en_MZDSK_RES res = fsmrs_read_file ( config, item, buffer, data_size );
    if ( res != MZDSK_RES_OK ) {
        free ( buffer );
        return res;
    }

    /* Jméno pro MZF hlavičku: override, nebo z MRS directory entry
       (formát "fname.ext"). */
    char ascii_name[18];
    if ( override_name != NULL && override_name[0] != '\0' ) {
        size_t len = strlen ( override_name );
        if ( len >= sizeof ( ascii_name ) ) len = sizeof ( ascii_name ) - 1;
        memcpy ( ascii_name, override_name, len );
        ascii_name[len] = '\0';
    } else {
        /* koncové mezery (výplň) pryč, mezera uvnitř zůstane jako v CLI (bug 2026-12-14-003);
           import panel_mrs_mzf_name83() dělí na poslední tečce, takže tečka ve jménu přežije */
        int nlen = 8;
        while ( nlen > 0 && item->fname[nlen - 1] <= 0x20 ) nlen--;
        int elen = 3;
        while ( elen > 0 && item->ext[elen - 1] <= 0x20 ) elen--;
        int j = 0;
        for ( int i = 0; i < nlen; i++ ) ascii_name[j++] = (char) item->fname[i];
        ascii_name[j++] = '.';
        for ( int i = 0; i < elen; i++ ) ascii_name[j++] = (char) item->ext[i];
        ascii_name[j] = '\0';
    }

    /* MZF hlavička */
    st_MZF_HEADER mzfhdr;
    memset ( &mzfhdr, 0, sizeof ( mzfhdr ) );
    mzfhdr.ftype = MZF_FTYPE_OBJ;
    mzf_tools_set_fname ( &mzfhdr, ascii_name );
    mzfhdr.fsize = (uint16_t) data_size;
    mzfhdr.fstrt = fstrt;
    mzfhdr.fexec = fexec;

    /* zapsat MZF: hlavička + tělo */
    st_HANDLER *handler = generic_driver_open_memory ( NULL, &g_memory_driver_realloc, 1 );
    if ( !handler ) {
        free ( buffer );
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    handler->spec.memspec.swelling_enabled = 1;

    if ( EXIT_SUCCESS != mzf_write_header ( handler, &mzfhdr ) ||
         EXIT_SUCCESS != mzf_write_body ( handler, buffer, (uint16_t) data_size ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( buffer );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    free ( buffer );

    if ( EXIT_SUCCESS != generic_driver_save_memory ( handler, (char *) output_path ) ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_DSK_ERROR;
    }

    generic_driver_close ( handler );
    free ( handler );
    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_mrs_get_file_mzf ( st_FSMRS_CONFIG *config,
                                       const st_PANEL_MRS_FILE *file, const char *output_path )
{
    /* Default: jméno + adresy z MRS entry. */
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_UNKNOWN_ERROR;
    return panel_mrs_get_file_mzf_ex ( config, file, output_path, NULL,
                                         item->fstrt, item->fexec );
}


en_MZDSK_RES panel_mrs_set_addr ( st_FSMRS_CONFIG *config,
                                   const st_PANEL_MRS_FILE *file,
                                   uint16_t fstrt, uint16_t fexec )
{
    if ( !config || !file ) return MZDSK_RES_INVALID_PARAM;
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_FILE_NOT_FOUND;
    return fsmrs_set_addr ( config, item, fstrt, fexec );
}


en_MZDSK_RES panel_mrs_commit_header ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                       st_MZDSK_DETECT_RESULT *detect, int file_idx, int field,
                                       unsigned int value )
{
    if ( !data || !config || !detect ) return MZDSK_RES_INVALID_PARAM;
    if ( file_idx < 0 || file_idx >= data->file_count ) return MZDSK_RES_INVALID_PARAM;
    if ( field < 0 || field > 1 || value > 0xFFFF ) return MZDSK_RES_INVALID_PARAM;
    const st_PANEL_MRS_FILE *f = &data->files[file_idx];
    const uint16_t fstrt = ( field == 0 ) ? (uint16_t) value : f->start_addr;
    const uint16_t fexec = ( field == 1 ) ? (uint16_t) value : f->exec_addr;

    const en_MZDSK_RES res = panel_mrs_set_addr ( config, f, fstrt, fexec );
    if ( res != MZDSK_RES_OK ) return res;

    panel_mrs_load ( data, detect );
    panel_mrs_dir_update ( data );
    if ( file_idx < data->file_count && data->dir.visible[file_idx] ) {
        panel_dir_select_only ( &data->dir, data->selected, file_idx );
    }
    return MZDSK_RES_OK;
}


void panel_mrs_pad_name83 ( const char *name, const char *ext,
                            uint8_t fname[8], uint8_t ext_out[3] )
{
    memset ( fname, 0x20, 8 );
    memset ( ext_out, 0x20, 3 );
    size_t nlen = strlen ( name );
    if ( nlen > 8 ) nlen = 8;
    memcpy ( fname, name, nlen );
    if ( ext != NULL ) {
        size_t elen = strlen ( ext );
        if ( elen > 3 ) elen = 3;
        memcpy ( ext_out, ext, elen );
    }
}


en_MZDSK_RES panel_mrs_put_file ( st_FSMRS_CONFIG *config, const char *input_path,
                                    const char *name, const char *ext,
                                    uint16_t fstrt, uint16_t fexec )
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
    /* mez délky souboru MRS (bsize je 16bitový počet bloků), dřív 0xFFFF jako tělo MZF;
       místo na disku hlídá fsmrs_write_file() */
    if ( (unsigned long) file_size > 0xFFFFul * FSMRS_SECTOR_SIZE ) {
        fclose ( fp );
        return MZDSK_RES_DISK_FULL;
    }

    uint8_t *buffer = NULL;
    if ( file_size > 0 ) {
        buffer = (uint8_t *) malloc ( (size_t) file_size );
        if ( !buffer ) {
            fclose ( fp );
            return MZDSK_RES_UNKNOWN_ERROR;
        }
        size_t read_count = fread ( buffer, 1, (size_t) file_size, fp );
        if ( (long) read_count != file_size ) {
            free ( buffer );
            fclose ( fp );
            return MZDSK_RES_DSK_ERROR;
        }
    }
    fclose ( fp );

    uint8_t fname_pad[8], ext_pad[3];
    panel_mrs_pad_name83 ( name, ext, fname_pad, ext_pad );

    en_MZDSK_RES res = fsmrs_write_file ( config, fname_pad, ext_pad,
        fstrt, fexec, buffer, (uint32_t) file_size );

    if ( buffer ) free ( buffer );
    return res;
}


void panel_mrs_split_name ( const char *input, char name[9], char ext[4], bool *has_ext )
{
    memset ( name, 0, 9 );
    memset ( ext, 0, 4 );
    if ( has_ext ) *has_ext = false;
    if ( !input ) return;
    const char *dot = strrchr ( input, '.' );
    size_t nlen = dot ? (size_t) ( dot - input ) : strlen ( input );
    if ( nlen > 8 ) nlen = 8;
    memcpy ( name, input, nlen );
    if ( dot ) {
        size_t elen = strlen ( dot + 1 );
        if ( elen > 3 ) elen = 3;
        memcpy ( ext, dot + 1, elen );
        if ( has_ext ) *has_ext = true;
    }
}


/**
 * @brief Dočasná značka kódu Sharp MZ bez ASCII obdoby v panel_mrs_mzf_name83().
 *
 * Řídicí znak, který převod jména nikdy nevrátí (znaky pod 0x20 vypadnou), aby šly okraje
 * oříznout stejně jako mezery a uvnitř nahradit '_'.
 */
#define MRS_NAME_NO_ASCII '\x01'


void panel_mrs_mzf_name83 ( const st_MZF_HEADER *hdr, uint8_t fname[8], uint8_t ext[3] )
{
    memset ( fname, 0x20, 8 );
    memset ( ext, 0x20, 3 );
    if ( hdr == NULL ) return;

    char ascii_name[MZF_FILE_NAME_LENGTH + 1];
    if ( hdr->ftype == MZDSK_CPM_MZF_FTYPE ) {
        /* CP/M export (CPM-IC) má jméno v ASCII a v bitu 7 přípony atributy
           R/O, SYS a ARC; do MRS jména nepatří (stejně je maskuje CP/M import) */
        int len = mzf_tools_get_fname_length ( hdr );
        for ( int i = 0; i < len; i++ ) {
            ascii_name[i] = (char) ( hdr->fname.name[i] & 0x7F );
        }
        ascii_name[len] = '\0';
    } else {
        /* obecný MZF má jméno v Sharp MZ ASCII (i MRS export ho tak zapisuje
           přes mzf_tools_set_fname()); bez převodu by malá písmena zůstala
           v kódech Sharp MZ (bug 2026-04-22-001). Převod po bajtech jako
           mzf_tools_get_fname_ex() s MZF_NAME_ASCII_EU (znaky pod 0x20 vypadnou),
           ale skutečná mezera (0x20) se odliší od kódu bez ASCII obdoby
           (grafika, japonská sada), který převod také vrátí jako mezeru:
           skutečná mezera uvnitř zůstane (bug 2026-12-14-003), kód bez obdoby
           uvnitř je '_'. Okraje (oboje) pryč: úvodní mezera by dala BAD_NAME. */
        const int len = mzf_tools_get_fname_length ( hdr );
        int n = 0;
        for ( int i = 0; i < len; i++ ) {
            const uint8_t raw = hdr->fname.name[i];
            if ( raw == 0x20 ) {
                ascii_name[n++] = ' ';
                continue;
            }
            const uint8_t c = sharpmz_cnv_from ( raw );
            if ( c < 0x20 ) continue;
            ascii_name[n++] = ( c > 0x20 && c <= 0x7E ) ? (char) c : MRS_NAME_NO_ASCII;
        }
        int start = 0;
        while ( start < n && ( ascii_name[start] == ' ' || ascii_name[start] == MRS_NAME_NO_ASCII ) ) start++;
        while ( n > start && ( ascii_name[n - 1] == ' ' || ascii_name[n - 1] == MRS_NAME_NO_ASCII ) ) n--;
        int k = 0;
        for ( int i = start; i < n; i++ ) {
            ascii_name[k++] = ( ascii_name[i] == MRS_NAME_NO_ASCII ) ? '_' : ascii_name[i];
        }
        ascii_name[k] = '\0';
    }

    /* poslední tečka jako CLI parse_mrs_filename(): "kdos...DAT" = "kdos.." + "DAT" */
    const char *dot = strrchr ( ascii_name, '.' );
    if ( dot ) {
        int nlen = (int) ( dot - ascii_name );
        if ( nlen > 8 ) nlen = 8;
        for ( int i = 0; i < nlen; i++ ) fname[i] = (uint8_t) ascii_name[i];
        int elen = (int) strlen ( dot + 1 );
        if ( elen > 3 ) elen = 3;
        for ( int i = 0; i < elen; i++ ) ext[i] = (uint8_t) dot[1 + i];
    } else {
        int nlen = (int) strlen ( ascii_name );
        if ( nlen > 8 ) nlen = 8;
        for ( int i = 0; i < nlen; i++ ) fname[i] = (uint8_t) ascii_name[i];
    }
}


en_MZDSK_RES panel_mrs_put_file_mzf_ex ( st_FSMRS_CONFIG *config, const char *mzf_path,
                                           const char *override_name,
                                           const char *override_ext )
{
    /* načíst MZF soubor */
    st_HANDLER *handler = generic_driver_open_memory_from_file ( NULL, &g_memory_driver_realloc, mzf_path );
    if ( !handler ) return MZDSK_RES_DSK_ERROR;

    generic_driver_set_handler_readonly_status ( handler, 1 );

    st_MZF_HEADER mzfhdr;
    if ( EXIT_SUCCESS != mzf_read_header ( handler, &mzfhdr ) ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_FORMAT_ERROR;
    }

    uint8_t *data = NULL;
    if ( mzfhdr.fsize > 0 ) {
        data = (uint8_t *) malloc ( mzfhdr.fsize );
        if ( !data ) {
            generic_driver_close ( handler );
            free ( handler );
            return MZDSK_RES_UNKNOWN_ERROR;
        }
        if ( EXIT_SUCCESS != mzf_read_body ( handler, data, mzfhdr.fsize ) ) {
            free ( data );
            generic_driver_close ( handler );
            free ( handler );
            return MZDSK_RES_FORMAT_ERROR;
        }
    }

    generic_driver_close ( handler );
    free ( handler );

    /* rozparsovat NAME.EXT */
    uint8_t fname[8], ext[3];

    if ( override_name != NULL ) {
        /* Volající dodal override - použít ho bez změny. */
        panel_mrs_pad_name83 ( override_name, override_ext, fname, ext );
    } else {
        /* Odvodit z MZF hlavičky (tolerantní, zkracuje na 8.3). */
        panel_mrs_mzf_name83 ( &mzfhdr, fname, ext );
    }

    en_MZDSK_RES res = fsmrs_write_file ( config, fname, ext,
        mzfhdr.fstrt, mzfhdr.fexec, data, mzfhdr.fsize );

    if ( data ) free ( data );
    return res;
}


en_MZDSK_RES panel_mrs_put_file_mzf ( st_FSMRS_CONFIG *config, const char *mzf_path )
{
    return panel_mrs_put_file_mzf_ex ( config, mzf_path, NULL, NULL );
}


en_MZDSK_RES panel_mrs_delete_file ( st_FSMRS_CONFIG *config, const st_PANEL_MRS_FILE *file )
{
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_UNKNOWN_ERROR;
    return fsmrs_delete_file ( config, item );
}


en_MZDSK_RES panel_mrs_rename_file ( st_FSMRS_CONFIG *config, const st_PANEL_MRS_FILE *file,
                                      const char *new_name, const char *new_ext )
{
    st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( config, file->index );
    if ( !item ) return MZDSK_RES_UNKNOWN_ERROR;

    /* převést ASCII jméno na MRS formát (8 bajtů, doplnit mezerami) */
    uint8_t fname[8];
    uint8_t ext[3];
    memset ( fname, 0x20, 8 );
    memset ( ext, 0x20, 3 );

    int len = (int) strlen ( new_name );
    if ( len > 8 ) len = 8;
    for ( int i = 0; i < len; i++ ) fname[i] = (uint8_t) new_name[i];

    if ( new_ext ) {
        len = (int) strlen ( new_ext );
        if ( len > 3 ) len = 3;
        for ( int i = 0; i < len; i++ ) ext[i] = (uint8_t) new_ext[i];
        return fsmrs_rename_file ( config, item, fname, ext );
    }

    return fsmrs_rename_file ( config, item, fname, NULL );
}


void panel_mrs_dlg_release ( st_PANEL_MRS_DATA *data )
{
    if ( !data ) return;
    memset ( &data->bulk_get, 0, sizeof ( data->bulk_get ) );
    memset ( &data->dlg, 0, sizeof ( data->dlg ) );
    data->dlg.rename_index = -1;
    data->dlg.hdr.file_idx = -1;
}


void panel_mrs_dir_update ( st_PANEL_MRS_DATA *data )
{
    bool match[PANEL_MRS_MAX_FILES];
    int n = data->file_count;
    if ( n < 0 ) n = 0;
    if ( n > PANEL_MRS_MAX_FILES ) n = PANEL_MRS_MAX_FILES;

    for ( int i = 0; i < n; i++ ) {
        char name[20];
        snprintf ( name, sizeof ( name ), "%s.%s", data->files[i].name, data->files[i].ext );
        match[i] = panel_dir_name_match ( data->dir.filter, name );
    }
    panel_dir_update_visible ( &data->dir, data->selected, n, match );
}


bool panel_mrs_reveal ( st_PANEL_MRS_DATA *data, int file_id )
{
    if ( !data || file_id < 0 || file_id > 0xFF ) return false;
    int n = data->file_count;
    if ( n > PANEL_MRS_MAX_FILES ) n = PANEL_MRS_MAX_FILES;

    int row = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( data->files[i].file_id == file_id ) {
            row = i;
            break;
        }
    }
    if ( row < 0 ) return false;

    data->dir.filter[0] = '\0';
    panel_mrs_dir_update ( data );
    panel_dir_select_only ( &data->dir, data->selected, row );
    data->dir.scroll_to_selected = true;
    return true;
}


int panel_mrs_delete_selected ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config, en_MZDSK_RES *first_err,
                                char *err, int err_size )
{
    int failed = 0;
    if ( first_err ) *first_err = MZDSK_RES_OK;
    if ( err && err_size > 0 ) err[0] = '\0';

    for ( int i = data->file_count - 1; i >= 0; i-- ) {
        if ( !data->selected[i] ) continue;
        en_MZDSK_RES res = panel_mrs_delete_file ( config, &data->files[i] );
        if ( res == MZDSK_RES_OK ) {
            data->selected[i] = false;
        } else {
            if ( failed == 0 && first_err ) *first_err = res;
            /* každý soubor svůj důvod (dřív všechny řádky dostaly důvod první chyby) */
            if ( err && err_size > 0 ) {
                char who[32];
                snprintf ( who, sizeof ( who ), "%s.%s", data->files[i].name, data->files[i].ext );
                (void) mzdisk_dlg_append_file_error ( err, (size_t) err_size, who, res, true );
            }
            failed++;
        }
    }
    return failed;
}


en_MZDSK_RES panel_mrs_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                    mzdisk_bg_log_fn_t log, void *log_data )
{
    if ( !disc || !args ) return MZDSK_RES_INVALID_PARAM;
    st_PANEL_MRS_DEFRAG_ARGS a;
    memcpy ( &a, args, sizeof ( a ) );
    return fsmrs_defrag ( disc, a.fat_block, log, log_data );
}
