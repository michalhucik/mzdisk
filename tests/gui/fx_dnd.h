/**
 * @file fx_dnd.h
 * @brief Pomocné funkce testů drag and drop: disky FSMZ, CP/M, MRS a obrazy Quick Disku v souborech.
 *
 * Sdílí je test_dragdrop.c a test_dnd_plan.c. Disky vznikají v dočasném
 * adresáři testu, otevírá je mzdisk_session_open(). Žádná externí data.
 *
 * Funkce jsou `static inline`, aby hlavičku šlo vložit do více testů
 * bez varování o nepoužitých funkcích.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_TEST_FX_DND_H
#define MZDISK_TEST_FX_DND_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "test_framework.h"
#include "disk_session.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzf/mzf.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "fx_qd.h"


/** @brief Dočasný adresář běžícího testu (setup_tmpdir()). */
static char s_tmpdir[256];


/**
 * @brief Vytvoří dočasný adresář testu a uloží jeho cestu do s_tmpdir.
 * @return 0 = OK, -1 = chyba.
 */
static inline int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "dnd" ) != NULL ? 0 : -1;
}


/**
 * @brief Vytvoří validní MZF soubor na cestě (128B hlavička + tělo).
 */
static inline int make_mzf_file ( const char *path, uint8_t ftype, const char *name,
                            const uint8_t *body, uint16_t body_len )
{
    st_MZF_HEADER hdr;
    memset ( &hdr, 0, sizeof ( hdr ) );
    hdr.ftype = ftype;
    uint8_t *fname_buf = MZF_UINT8_FNAME ( hdr.fname );
    memset ( fname_buf, 0x0d, MZF_FILE_NAME_LENGTH );
    size_t nlen = strlen ( name );
    if ( nlen > MZF_FILE_NAME_LENGTH ) nlen = MZF_FILE_NAME_LENGTH;
    memcpy ( fname_buf, name, nlen );
    hdr.fsize = body_len;
    hdr.fstrt = 0x1200;
    hdr.fexec = 0x1200;

    FILE *f = fopen ( path, "wb" );
    if ( !f ) return EXIT_FAILURE;
    if ( fwrite ( &hdr, sizeof ( hdr ), 1, f ) != 1 ) { fclose ( f ); return EXIT_FAILURE; }
    if ( body_len > 0 && fwrite ( body, 1, body_len, f ) != body_len ) {
        fclose ( f ); return EXIT_FAILURE;
    }
    fclose ( f );
    return EXIT_SUCCESS;
}


/**
 * @brief Vytvoří FSMZ DSK soubor s jedním MZF souborem uvnitř.
 *
 * Vytvoří prázdný FSMZ disk, otevře ho přes session API a vloží do něj
 * dočasný MZF soubor. Po zavření session se disk uloží.
 */
static inline int create_fsmz_with_file ( const char *dsk_path, const char *name,
                                    const uint8_t *body, uint16_t body_len )
{
    /* 1. formátovat prázdný FSMZ do souboru */
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_basic ( &h, 40, 1 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) dsk_path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    /* 2. vytvořit MZF soubor v dočasném adresáři testu */
    char mzf_path[512];
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s.mzf", dsk_path );
    if ( make_mzf_file ( mzf_path, 0x01, name, body, body_len ) != EXIT_SUCCESS ) {
        return EXIT_FAILURE;
    }

    /* 3. otevřít DSK přes session, vložit MZF, uložit */
    /* static: nesmí být na stacku - dvě mgr naráz přetečou Windows 1MB stack */
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    en_MZDSK_RES r = mzdisk_session_open ( &mgr, dsk_path );
    if ( r != MZDSK_RES_OK ) { remove ( mzf_path ); return EXIT_FAILURE; }

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    r = panel_fsmz_put_file ( &s->disc, mzf_path );
    remove ( mzf_path );
    if ( r != MZDSK_RES_OK ) {
        mzdisk_session_close_all ( &mgr );
        return EXIT_FAILURE;
    }
    r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &mgr );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Vytvoří prázdný FSMZ DSK (bez souborů).
 */
static inline int create_empty_fsmz ( const char *dsk_path )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_basic ( &h, 40, 1 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) dsk_path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );
    return EXIT_SUCCESS;
}


/**
 * @brief Vytvoří prázdný CP/M SD DSK.
 */
static inline int create_empty_cpm ( const char *dsk_path )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_cpm_sd ( &h, 160, 2 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) dsk_path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );
    return EXIT_SUCCESS;
}


/**
 * @brief Vytvoří prázdný MRS DSK (MRS nad geometrií CP/M SD jako panel_create.c).
 */
static inline int create_empty_mrs ( const char *dsk_path )
{
    if ( create_empty_cpm ( dsk_path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    st_MZDSK_DISC disc;
    memset ( &disc, 0, sizeof ( disc ) );
    if ( mzdsk_disc_open_memory ( &disc, (char *) dsk_path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK ) {
        return EXIT_FAILURE;
    }
    disc.sector_info_cb = fsmrs_sector_info_cb;
    disc.sector_info_cb_data = NULL;
    en_MZDSK_RES r = fsmrs_format_fs ( &disc, 36 );
    if ( r == MZDSK_RES_OK ) r = mzdsk_disc_save ( &disc );
    mzdsk_disc_close ( &disc );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Zapíše soubor na CP/M disk v DSK souboru (session API) a uloží ho.
 *
 * @param attrs Atributy en_MZDSK_CPM_ATTR (0 = žádné).
 */
static inline int cpm_add_file ( const char *dsk_path, const char *name, const char *ext,
                          uint8_t user, uint8_t attrs, const uint8_t *body, uint32_t len )
{
    static st_MZDISK_SESSION_MANAGER m;
    mzdisk_session_manager_init ( &m );
    if ( mzdisk_session_open ( &m, dsk_path ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &m );
    en_MZDSK_RES r = MZDSK_RES_FORMAT_ERROR;
    if ( s->detect_result.type == MZDSK_FS_CPM ) {
        r = mzdsk_cpm_write_file ( &s->disc, &s->cpm_data.dpb, name, ext, user, body, len );
        if ( r == MZDSK_RES_OK && attrs != 0 ) {
            r = mzdsk_cpm_set_attributes ( &s->disc, &s->cpm_data.dpb, name, ext, user, attrs );
        }
    }
    if ( r == MZDSK_RES_OK ) r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &m );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Doplní MRS jméno nebo příponu mezerami na délku pole.
 */
static inline void mrs_pad ( const char *s, uint8_t *out, size_t len )
{
    memset ( out, 0x20, len );
    size_t n = strlen ( s );
    memcpy ( out, s, ( n < len ) ? n : len );
}


/**
 * @brief Zapíše soubor na MRS disk v DSK souboru (session API) a uloží ho.
 */
static inline int mrs_add_file ( const char *dsk_path, const char *name, const char *ext,
                          const uint8_t *body, uint32_t len )
{
    static st_MZDISK_SESSION_MANAGER m;
    mzdisk_session_manager_init ( &m );
    if ( mzdisk_session_open ( &m, dsk_path ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &m );
    en_MZDSK_RES r = MZDSK_RES_FORMAT_ERROR;
    if ( s->detect_result.type == MZDSK_FS_MRS ) {
        uint8_t fname[8], fext[3];
        mrs_pad ( name, fname, 8 );
        mrs_pad ( ext, fext, 3 );
        r = fsmrs_write_file ( &s->detect_result.mrs_config, fname, fext,
                               0x1200, 0x1200, body, len );
    }
    if ( r == MZDSK_RES_OK ) r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &m );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Najde soubor na MRS disku otevřené session podle jména a přípony.
 */
static inline st_FSMRS_DIR_ITEM *mrs_find ( st_MZDISK_SESSION *s, const char *name, const char *ext )
{
    uint8_t fname[8], fext[3];
    mrs_pad ( name, fname, 8 );
    mrs_pad ( ext, fext, 3 );
    return fsmrs_search_file ( &s->detect_result.mrs_config, fname, fext );
}


/**
 * @brief Ověří, že soubor MRS existuje a začíná očekávanými bajty.
 *
 * @return 1 = soubor je a data souhlasí; 0 = chybí nebo se liší.
 */
static inline int mrs_file_starts_with ( st_MZDISK_SESSION *s, const char *name, const char *ext,
                                  const uint8_t *want, uint32_t want_len )
{
    static uint8_t buf[64 * 1024];
    st_FSMRS_DIR_ITEM *item = mrs_find ( s, name, ext );
    if ( !item ) return 0;
    const uint32_t size = (uint32_t) item->bsize * FSMRS_SECTOR_SIZE;
    if ( size < want_len || size > sizeof ( buf ) ) return 0;
    if ( fsmrs_read_file ( &s->detect_result.mrs_config, item, buf, size ) != MZDSK_RES_OK ) return 0;
    return ( memcmp ( buf, want, want_len ) == 0 ) ? 1 : 0;
}


/**
 * @brief Ověří, že soubor CP/M existuje a začíná očekávanými bajty.
 *
 * @return 1 = soubor je a data souhlasí; 0 = chybí nebo se liší.
 */
static inline int cpm_file_starts_with ( st_MZDISK_SESSION *s, const char *name, const char *ext,
                                  uint8_t user, const uint8_t *want, uint32_t want_len )
{
    static uint8_t buf[64 * 1024];
    uint32_t got = 0;
    if ( mzdsk_cpm_read_file ( &s->disc, &s->cpm_data.dpb, name, ext, user,
                               buf, sizeof ( buf ), &got ) != MZDSK_RES_OK ) {
        return 0;
    }
    return ( got >= want_len && memcmp ( buf, want, want_len ) == 0 ) ? 1 : 0;
}


/**
 * @brief Zaplní CP/M disk v DSK souboru souborem FILLER.BIN přes celé volné místo.
 *
 * @return EXIT_SUCCESS, když po zápisu nezbylo žádné volné místo.
 */
static inline int cpm_fill_disk ( const char *dsk_path )
{
    static st_MZDISK_SESSION_MANAGER m;
    mzdisk_session_manager_init ( &m );
    if ( mzdisk_session_open ( &m, dsk_path ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &m );
    en_MZDSK_RES r = MZDSK_RES_FORMAT_ERROR;
    if ( s->detect_result.type == MZDSK_FS_CPM ) {
        const uint32_t free_bytes = mzdsk_cpm_free_space ( &s->disc, &s->cpm_data.dpb );
        uint8_t *body = (uint8_t *) calloc ( 1, free_bytes ? free_bytes : 1 );
        r = body ? mzdsk_cpm_write_file ( &s->disc, &s->cpm_data.dpb, "FILLER", "BIN", 0,
                                          body, free_bytes )
                 : MZDSK_RES_UNKNOWN_ERROR;
        free ( body );
        if ( r == MZDSK_RES_OK && mzdsk_cpm_free_space ( &s->disc, &s->cpm_data.dpb ) != 0 ) {
            r = MZDSK_RES_UNKNOWN_ERROR;
        }
    }
    if ( r == MZDSK_RES_OK ) r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &m );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Zaplní MRS disk v DSK souboru souborem FILLER.BIN přes všechny volné bloky.
 *
 * @return EXIT_SUCCESS, když po zápisu nezbyl žádný volný blok.
 */
static inline int mrs_fill_disk ( const char *dsk_path )
{
    static st_MZDISK_SESSION_MANAGER m;
    mzdisk_session_manager_init ( &m );
    if ( mzdisk_session_open ( &m, dsk_path ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &m );
    en_MZDSK_RES r = MZDSK_RES_FORMAT_ERROR;
    if ( s->detect_result.type == MZDSK_FS_MRS ) {
        st_FSMRS_CONFIG *cfg = &s->detect_result.mrs_config;
        const uint32_t len = (uint32_t) cfg->free_blocks * FSMRS_SECTOR_SIZE;
        uint8_t *body = (uint8_t *) calloc ( 1, len ? len : 1 );
        uint8_t fname[8], fext[3];
        mrs_pad ( "FILLER", fname, 8 );
        mrs_pad ( "BIN", fext, 3 );
        r = body ? fsmrs_write_file ( cfg, fname, fext, 0x1200, 0x1200, body, len )
                 : MZDSK_RES_UNKNOWN_ERROR;
        free ( body );
        if ( r == MZDSK_RES_OK && cfg->free_blocks != 0 ) r = MZDSK_RES_UNKNOWN_ERROR;
    }
    if ( r == MZDSK_RES_OK ) r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &m );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Zapíše naformátovaný obraz MZQ se soubory "FILE0" až "FILE<n-1>" (tělo 100 B, fx_qd_make_doc()).
 * @param path    Cesta k obrazu.
 * @param n_files Počet souborů (0 až 9).
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE.
 */
static inline int qd_write_image ( const char *path, int n_files )
{
    st_MZDSK_QD_DOC doc;
    const bool ok = fx_qd_make_doc ( &doc, false, n_files ) && fx_qd_write ( &doc, path );
    mzdsk_qd_doc_free ( &doc );
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Tělo souboru z fx_qd_put() (bajt i = i * 7 + seed).
 * @param out  Výstup.
 * @param len  Délka.
 * @param seed Semínko.
 */
static inline void qd_fx_body ( uint8_t *out, uint32_t len, uint8_t seed )
{
    for ( uint32_t i = 0; i < len; i++ ) out[i] = (uint8_t) ( i * 7 + seed );
}


/**
 * @brief Porovná jméno QD (bajty do 0Dh) s ASCII řetězcem.
 * @param fname Pole jména QD (17 B).
 * @param want  Očekávané jméno.
 * @return 1 = shoda (včetně zakončení 0Dh), jinak 0.
 */
static inline int qd_name_is ( const uint8_t *fname, const char *want )
{
    const size_t n = strlen ( want );
    if ( n >= MZDSK_QD_NAME_SIZE ) return 0;
    return ( memcmp ( fname, want, n ) == 0 && fname[n] == MZDSK_QD_NAME_TERMINATOR ) ? 1 : 0;
}


/**
 * @brief Zjistí, zda má soubor na QD dané jméno, délku a tělo z fx_qd_put() (semínko).
 * @param s     Session s Quick Diskem.
 * @param index Pořadí od 0.
 * @param name  Jméno v bajtech Sharp MZ ASCII.
 * @param len   Délka těla.
 * @param seed  Semínko.
 * @return 1 = shoda, jinak 0.
 */
static inline int qd_entry_is ( const st_MZDISK_SESSION *s, uint32_t index, const char *name, uint32_t len, uint8_t seed )
{
    st_QD_FILE_HEADER h;
    uint8_t *body = NULL;
    uint32_t n = 0;
    if ( mzdsk_qd_get_entry ( s->qd, index, &h, &body, &n ) != MZDSK_QD_OK ) return 0;
    int ok = qd_name_is ( h.fname, name ) && n == len;
    for ( uint32_t i = 0; i < n && ok; i++ ) ok = ( body[i] == (uint8_t) ( i * 7 + seed ) );
    free ( body );
    return ok;
}

#endif /* MZDISK_TEST_FX_DND_H */
