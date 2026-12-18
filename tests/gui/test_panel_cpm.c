/**
 * @file test_panel_cpm.c
 * @brief Testy GUI CP/M operací přes panel vrstvu.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_cpm.h"
#include "panels/panel_dir.h"
#include "dialogs.h"
#include "panels/panel_map.h"
#include "panels/cpm_names.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "gcpm" ) != NULL ? 0 : -1;
}

static int create_cpm_disc ( st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect, const char *path )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc(1,1);
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_cpm_sd ( &h, 160, 2 ) != EXIT_SUCCESS ) {
        free(h.spec.memspec.ptr); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, (char *)path, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free(h.spec.memspec.ptr);
    if ( mzdsk_disc_open_memory ( disc, (char *)path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK )
        return EXIT_FAILURE;
    mzdsk_detect_filesystem ( disc, detect );
    return ( detect->type == MZDSK_FS_CPM ) ? EXIT_SUCCESS : EXIT_FAILURE;
}

/** @brief Vytvoří testovací binární soubor. */
static int create_raw_file ( const char *path, uint16_t size )
{
    FILE *f = fopen ( path, "wb" );
    if ( !f ) return EXIT_FAILURE;
    for ( uint16_t i = 0; i < size; i++ ) fputc ( i & 0xFF, f );
    fclose ( f );
    return EXIT_SUCCESS;
}


/** @brief Load adresáře + alloc mapy. */
static int test_gui_cpm_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512]; snprintf ( dp, sizeof(dp), "%s/c.dsk", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Put -> load -> soubor v adresáři. */
static int test_gui_cpm_put ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cp.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/TEST.COM", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 256 );

    en_MZDSK_RES res = panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "TEST", "COM", 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    mzdsk_disc_close ( &disc ); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Delete -> soubor zmizí. */
static int test_gui_cpm_delete ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cd.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/DEL.COM", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 256 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "DEL", "COM", 0 );

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    en_MZDSK_RES res = panel_cpm_delete_file ( &disc, &detect.cpm_dpb, &data.files[0] );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Rename soubor. */
static int test_gui_cpm_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cr.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/OLD.COM", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 128 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "OLD", "COM", 0 );

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );

    en_MZDSK_RES res = panel_cpm_rename_file ( &disc, &detect.cpm_dpb, &data.files[0], "NEW", "COM" );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    mzdsk_disc_close ( &disc ); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Inicializace MZF export parametrů na výchozí hodnoty. */
static int test_gui_cpm_mzf_export_init ( void )
{
    st_PANEL_CPM_MZF_EXPORT opts;
    memset ( &opts, 0xFF, sizeof ( opts ) );
    panel_cpm_mzf_export_init ( &opts );

    TEST_ASSERT_EQ_INT ( opts.ftype, 0x22 );
    TEST_ASSERT_EQ_INT ( opts.exec_addr, 0x0100 );
    TEST_ASSERT_EQ_INT ( opts.strt_addr, 0x0100 );
    TEST_ASSERT_EQ_INT ( opts.encode_attrs, 1 );
    TEST_ASSERT_EQ_INT ( opts.show_opts, 0 );
    TEST_ASSERT_EQ_INT ( opts.open_file_dlg, 0 );

    return 0;
}


/** @brief _ex s výchozími parametry dá shodný výstup jako starý _get_file_mzf. */
static int test_gui_cpm_get_mzf_ex_default ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], mzf1[512], mzf2[512];
    snprintf ( dp, sizeof(dp), "%s/mzfex.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/EX.COM", s_tmpdir );
    snprintf ( mzf1, sizeof(mzf1), "%s/old.mzf", s_tmpdir );
    snprintf ( mzf2, sizeof(mzf2), "%s/new.mzf", s_tmpdir );

    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 512 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "EX", "COM", 0 );

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    /* Starý export */
    TEST_ASSERT_EQ_INT ( panel_cpm_get_file_mzf ( &disc, &detect.cpm_dpb, &data.files[0], mzf1 ), MZDSK_RES_OK );

    /* Nový export s výchozími parametry */
    st_PANEL_CPM_MZF_EXPORT opts;
    panel_cpm_mzf_export_init ( &opts );
    TEST_ASSERT_EQ_INT ( panel_cpm_get_file_mzf_ex ( &disc, &detect.cpm_dpb, &data.files[0], mzf2, &opts ), MZDSK_RES_OK );

    /* Porovnat výstupní soubory - musí být shodné */
    FILE *f1 = fopen ( mzf1, "rb" ); TEST_ASSERT_NOT_NULL ( f1 );
    FILE *f2 = fopen ( mzf2, "rb" ); TEST_ASSERT_NOT_NULL ( f2 );
    fseek ( f1, 0, SEEK_END ); long s1 = ftell ( f1 ); rewind ( f1 );
    fseek ( f2, 0, SEEK_END ); long s2 = ftell ( f2 ); rewind ( f2 );
    TEST_ASSERT_EQ_INT ( (int) s1, (int) s2 );

    uint8_t *b1 = (uint8_t *) malloc ( (size_t) s1 );
    uint8_t *b2 = (uint8_t *) malloc ( (size_t) s2 );
    fread ( b1, 1, (size_t) s1, f1 ); fclose ( f1 );
    fread ( b2, 1, (size_t) s2, f2 ); fclose ( f2 );
    TEST_ASSERT_EQ_MEM ( b1, b2, (size_t) s1 );
    free ( b1 ); free ( b2 );

    mzdsk_disc_close ( &disc ); remove(mzf1); remove(mzf2); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief _ex s ftype=0x01 -> ftype v MZF hlavičce = 0x01, fstrt = strt_addr. */
static int test_gui_cpm_get_mzf_ex_ftype ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], mzf[512];
    snprintf ( dp, sizeof(dp), "%s/mzfft.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/FT.COM", s_tmpdir );
    snprintf ( mzf, sizeof(mzf), "%s/ft.mzf", s_tmpdir );

    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 256 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "FT", "COM", 0 );

    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );

    st_PANEL_CPM_MZF_EXPORT opts;
    panel_cpm_mzf_export_init ( &opts );
    opts.ftype = 0x01;
    opts.strt_addr = 0x1200;
    opts.exec_addr = 0x4000;
    TEST_ASSERT_EQ_INT ( panel_cpm_get_file_mzf_ex ( &disc, &detect.cpm_dpb, &data.files[0], mzf, &opts ), MZDSK_RES_OK );

    /* Přečíst hlavičku a ověřit */
    FILE *f = fopen ( mzf, "rb" ); TEST_ASSERT_NOT_NULL ( f );
    uint8_t hdr[128];
    TEST_ASSERT_EQ_INT ( (int) fread ( hdr, 1, 128, f ), 128 );
    fclose ( f );

    TEST_ASSERT_EQ_INT ( hdr[0], 0x01 ); /* ftype */
    /* fstrt (LE) na offsetu 0x14-0x15 = 0x1200 */
    TEST_ASSERT_EQ_INT ( hdr[0x14] | ( hdr[0x15] << 8 ), 0x1200 );
    /* fexec (LE) na offsetu 0x16-0x17 = 0x4000 */
    TEST_ASSERT_EQ_INT ( hdr[0x16] | ( hdr[0x17] << 8 ), 0x4000 );

    mzdsk_disc_close ( &disc ); remove(mzf); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief put_file_mzf_ex s override přepíše jméno z MZF hlavičky. */
static int test_gui_cpm_put_mzf_ex_override ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], mzf[512];
    snprintf ( dp, sizeof(dp), "%s/put_ov.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/SRC.BIN", s_tmpdir );
    snprintf ( mzf, sizeof(mzf), "%s/src.mzf", s_tmpdir );

    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 128 );

    /* Nejprve put a get-mzf aby vznikl validní MZF se jménem SRC.BIN. */
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "SRC", "BIN", 0 );
    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    panel_cpm_get_file_mzf ( &disc, &detect.cpm_dpb, &data.files[0], mzf );

    /* Smažeme SRC.BIN z disku a naimportujeme MZF s override jménem. */
    panel_cpm_delete_file ( &disc, &detect.cpm_dpb, &data.files[0] );

    en_MZDSK_RES res = panel_cpm_put_file_mzf_ex ( &disc, &detect.cpm_dpb, mzf, "OTHER", "DAT", 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].filename, "OTHER" );
    TEST_ASSERT_EQ_STR ( data.files[0].extension, "DAT" );

    mzdsk_disc_close ( &disc ); remove(mzf); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief put_file_mzf_ex s NULL override chová se jako put_file_mzf. */
static int test_gui_cpm_put_mzf_ex_null_override ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], mzf[512];
    snprintf ( dp, sizeof(dp), "%s/put_null.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/KEEP.BIN", s_tmpdir );
    snprintf ( mzf, sizeof(mzf), "%s/keep.mzf", s_tmpdir );

    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 128 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "KEEP", "BIN", 0 );
    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    panel_cpm_get_file_mzf ( &disc, &detect.cpm_dpb, &data.files[0], mzf );
    panel_cpm_delete_file ( &disc, &detect.cpm_dpb, &data.files[0] );

    /* NULL override -> jméno z MZF hlavičky (KEEP.BIN). */
    en_MZDSK_RES res = panel_cpm_put_file_mzf_ex ( &disc, &detect.cpm_dpb, mzf, NULL, NULL, 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].filename, "KEEP" );
    TEST_ASSERT_EQ_STR ( data.files[0].extension, "BIN" );

    mzdsk_disc_close ( &disc ); remove(mzf); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief _ex s encode_attrs=false -> bity 7 v fname = 0. */
static int test_gui_cpm_get_mzf_ex_no_attrs ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], mzf[512];
    snprintf ( dp, sizeof(dp), "%s/mzfna.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/NA.COM", s_tmpdir );
    snprintf ( mzf, sizeof(mzf), "%s/na.mzf", s_tmpdir );

    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_raw_file ( fp, 128 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "NA", "COM", 0 );

    /* Nastavit R/O atribut */
    st_PANEL_CPM_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_cpm_load ( &data, &disc, &detect );
    panel_cpm_set_attrs ( &disc, &detect.cpm_dpb, &data.files[0], MZDSK_CPM_ATTR_READ_ONLY );
    panel_cpm_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.files[0].read_only, 1 );

    st_PANEL_CPM_MZF_EXPORT opts;
    panel_cpm_mzf_export_init ( &opts );
    opts.encode_attrs = false;
    TEST_ASSERT_EQ_INT ( panel_cpm_get_file_mzf_ex ( &disc, &detect.cpm_dpb, &data.files[0], mzf, &opts ), MZDSK_RES_OK );

    /* Přečíst hlavičku - bity 7 na offsetech 0x0A-0x0C musí být 0 */
    FILE *f = fopen ( mzf, "rb" ); TEST_ASSERT_NOT_NULL ( f );
    uint8_t hdr[128];
    fread ( hdr, 1, 128, f ); fclose ( f );

    TEST_ASSERT_EQ_INT ( hdr[0x0A] & 0x80, 0 ); /* R/O bit = 0 i přesto, že soubor je R/O */
    TEST_ASSERT_EQ_INT ( hdr[0x0B] & 0x80, 0 );
    TEST_ASSERT_EQ_INT ( hdr[0x0C] & 0x80, 0 );

    mzdsk_disc_close ( &disc ); remove(mzf); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Data panelu jako statika (struktura je velká), aby se nedávala na zásobník. */
static st_PANEL_CPM_DATA s_cpm_a, s_cpm_b;

/**
 * @brief Připraví disk se soubory TEST.COM (user 0), A.COM (user 0), B.COM (user 1) a načte panel.
 *
 * @return 0 při úspěchu, jinak 1 (po neúspěchu je nutné disk i tmp adresář uklidit volajícím).
 */
static int cpm_disc_with_three ( st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                 st_PANEL_CPM_DATA *data, const char *dp, const char *fp )
{
    if ( create_cpm_disc ( disc, detect, dp ) ) return 1;
    if ( create_raw_file ( fp, 128 ) ) return 1;
    if ( panel_cpm_put_file ( disc, &detect->cpm_dpb, fp, "TEST", "COM", 0 ) != MZDSK_RES_OK ) return 1;
    if ( panel_cpm_put_file ( disc, &detect->cpm_dpb, fp, "A", "COM", 0 ) != MZDSK_RES_OK ) return 1;
    if ( panel_cpm_put_file ( disc, &detect->cpm_dpb, fp, "B", "COM", 1 ) != MZDSK_RES_OK ) return 1;
    memset ( data, 0, sizeof ( *data ) );
    data->filter_user = -1;
    panel_cpm_load ( data, disc, detect );
    return ( data->file_count == 3 ) ? 0 : 1;
}

/** @brief Uklid společný pro testy se třemi soubory. */
static void cpm_cleanup ( st_MZDSK_DISC *disc, const char *dp, const char *fp )
{
    mzdsk_disc_close ( disc ); remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
}

/** @brief Filtr user oblasti řídí viditelnost řádků. */
static int test_gui_cpm_dir_filter_user ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cu.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cu.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    s_cpm_a.filter_user = 1;
    panel_cpm_dir_update ( &s_cpm_a );
    TEST_ASSERT_EQ_INT ( s_cpm_a.dir.visible_count, 1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Filtr jména (podřetězec NAME.EXT bez ohledu na velikost písmen). */
static int test_gui_cpm_dir_name_filter ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cn.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cn.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    snprintf ( s_cpm_a.dir.filter, sizeof ( s_cpm_a.dir.filter ), "a." );
    panel_cpm_dir_update ( &s_cpm_a );
    TEST_ASSERT_EQ_INT ( s_cpm_a.dir.visible_count, 1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Smazání respektuje filtr user: skryté soubory se nesmažou (bug "skryté vybrané"). */
static int test_gui_cpm_delete_selected_respects_user_filter ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cs.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cs.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    panel_cpm_dir_update ( &s_cpm_a );
    panel_dir_select_all ( &s_cpm_a.dir, s_cpm_a.selected, true );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &s_cpm_a.dir, s_cpm_a.selected ), 3 );

    s_cpm_a.filter_user = 0;
    panel_cpm_dir_update ( &s_cpm_a );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &s_cpm_a.dir, s_cpm_a.selected ), 2 );

    en_MZDSK_RES err = MZDSK_RES_UNKNOWN_ERROR;
    TEST_ASSERT_EQ_INT ( panel_cpm_delete_selected ( &s_cpm_a, &disc, &err, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( err, MZDSK_RES_OK );

    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 1 );
    TEST_ASSERT_EQ_INT ( s_cpm_a.files[0].user, 1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/**
 * @brief delete_selected: každý selhaný soubor má v chybě svůj důvod a jméno s userem.
 *
 * A.COM má v datech panelu jméno NOPE, které na disku není (zastaralý
 * adresář, MZDSK_RES_FILE_NOT_FOUND bez zápisu); disk je jen pro čtení, takže
 * smazání TEST.COM selže až zápisem (jiný kód). Řádek má tvar
 * "JMÉNO.EXT (user N): důvod\n" jako chyba Attributes (sdílené
 * mzdisk_dlg_append_file_error(), oprava M3 review vlny 2).
 */
static int test_gui_cpm_delete_selected_reason_per_file ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cr.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cr.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    panel_cpm_dir_update ( &s_cpm_a );
    const int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    const int ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    TEST_ASSERT ( it >= 0 && ia >= 0, "files found" );
    snprintf ( s_cpm_a.files[ia].filename, sizeof ( s_cpm_a.files[ia].filename ), "NOPE" );
    s_cpm_a.selected[it] = true;
    s_cpm_a.selected[ia] = true;
    generic_driver_set_handler_readonly_status ( disc.handler, 1 );

    en_MZDSK_RES first = MZDSK_RES_OK;
    char err[512] = "x";
    TEST_ASSERT_EQ_INT ( panel_cpm_delete_selected ( &s_cpm_a, &disc, &first, err, (int) sizeof ( err ) ), 2 );

    const char *nf = mzdisk_dlg_res_reason ( MZDSK_RES_FILE_NOT_FOUND );
    char line[160];
    snprintf ( line, sizeof ( line ), "NOPE.COM (user 0): %s\n", nf );
    TEST_ASSERT ( strstr ( err, line ) != NULL, "stale file has the not-found reason" );
    const char *t = strstr ( err, "TEST.COM (user 0): " );
    TEST_ASSERT ( t != NULL, "TEST.COM has its own line" );
    TEST_ASSERT ( strncmp ( t + strlen ( "TEST.COM (user 0): " ), nf, strlen ( nf ) ) != 0,
                  "TEST.COM reason differs from the not-found reason" );
    TEST_ASSERT ( strstr ( err, "B.COM" ) == NULL, "unselected file not in the error" );
    TEST_ASSERT ( s_cpm_a.selected[it] && s_cpm_a.selected[ia], "failed rows stay selected" );

    generic_driver_set_handler_readonly_status ( disc.handler, 0 );
    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Load zachová filtr, filter_user a dialogy; vynuluje výběr, kotvu a Check. */
static int test_gui_cpm_load_keeps_filter_and_dlg ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/ck.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/ck.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    snprintf ( s_cpm_a.dir.filter, sizeof ( s_cpm_a.dir.filter ), "B" );
    s_cpm_a.filter_user = 1;
    s_cpm_a.dlg.pending_rename = true;
    s_cpm_a.dir.detail_narrow_on = true;
    s_cpm_a.check.done = true;
    s_cpm_a.selected[0] = true;
    s_cpm_a.dir.anchor = 0;
    /* rozpracovaný hromadný Get: load ho ukončí a sdílený buffer uvolní (ne jen vynuluje ukazatel) */
    s_cpm_a.bulk_get.run.active = true;
    s_cpm_a.bulk_get.shared_buf = (uint8_t *) malloc ( 16 );
    panel_cpm_load ( &s_cpm_a, &disc, &detect );

    TEST_ASSERT ( s_cpm_a.bulk_get.shared_buf == NULL, "shared_buf freed" );
    TEST_ASSERT ( !s_cpm_a.bulk_get.run.active, "bulk finished" );
    TEST_ASSERT_EQ_STR ( s_cpm_a.dir.filter, "B" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.filter_user, 1 );
    TEST_ASSERT ( s_cpm_a.dlg.pending_rename, "dlg kept" );
    TEST_ASSERT ( s_cpm_a.dir.detail_narrow_on, "temporary narrow-window detail kept" );
    TEST_ASSERT ( !s_cpm_a.check.done, "check cleared" );
    TEST_ASSERT ( !s_cpm_a.selected[0], "selection cleared" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.dir.anchor, -1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Release vynuluje dialogy a ukončí hromadný Get, filtr nechá. */
static int test_gui_cpm_dlg_release_clears ( void )
{
    st_PANEL_CPM_DATA *d = &s_cpm_a;
    memset ( d, 0, sizeof ( *d ) );
    snprintf ( d->dir.filter, sizeof ( d->dir.filter ), "X" );
    d->dlg.pending_delete = true;
    d->dlg.pending_rename = true;
    d->dlg.rename_index = 3;
    d->dlg.put_as.open = true;
    snprintf ( d->dlg.put_as.src_path, sizeof ( d->dlg.put_as.src_path ), "/x/y" );
    d->dlg.pending_defrag = true;
    d->dlg.pending_format = true;
    d->bulk_get.run.active = true;
    d->bulk_get.run.ask_pending = true;
    d->bulk_get.shared_buf = (uint8_t *) malloc ( 16 );

    panel_cpm_dlg_release ( d );

    TEST_ASSERT ( !d->dlg.pending_delete && !d->dlg.pending_rename && !d->dlg.put_as.open
                  && !d->dlg.pending_defrag && !d->dlg.pending_format, "all false" );
    TEST_ASSERT_EQ_INT ( d->dlg.rename_index, -1 );
    TEST_ASSERT_EQ_STR ( d->dlg.put_as.src_path, "" );
    TEST_ASSERT ( d->bulk_get.shared_buf == NULL, "shared_buf freed" );
    TEST_ASSERT ( !d->bulk_get.run.active && !d->bulk_get.run.ask_pending, "bulk finished" );
    TEST_ASSERT_EQ_STR ( d->dir.filter, "X" );
    return 0;
}

/** @brief Stav dialogů je per panel: release jednoho panelu se druhého nedotkne. */
static int test_gui_cpm_dlg_state_per_panel ( void )
{
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    memset ( &s_cpm_b, 0, sizeof ( s_cpm_b ) );
    s_cpm_a.dlg.pending_delete = true;
    s_cpm_b.dlg.pending_delete = true;
    panel_cpm_dlg_release ( &s_cpm_b );
    TEST_ASSERT ( s_cpm_a.dlg.pending_delete, "a unchanged" );
    TEST_ASSERT ( !s_cpm_b.dlg.pending_delete, "b cleared" );
    return 0;
}

/** @brief Formulář Attributes: SYS Set a user 3 u dvou vybraných souborů usera 0. */
static int test_gui_cpm_attr_form_set_sys_and_user ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/ca.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/ca.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    /* vybrat TEST.COM a A.COM (oba user 0) */
    panel_cpm_dir_update ( &s_cpm_a );
    int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    int ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    TEST_ASSERT ( it >= 0 && ia >= 0, "files found" );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, it, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, ia, PANEL_DIR_CLICK_CTRL );

    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = 3;
    f.ro = PANEL_DIR_TRI_KEEP;
    f.sys = PANEL_DIR_TRI_SET;
    f.arc = PANEL_DIR_TRI_KEEP;
    char err[256] = "";
    int writes = -1;
    int failed = panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( failed, 0 );
    /* 2 soubory x (atributy + user) = 4 úspěšné zápisy */
    TEST_ASSERT_EQ_INT ( writes, 4 );

    /* po load: oba soubory jsou user 3 se SYS, R/O beze změny */
    it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 3 );
    ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 3 );
    TEST_ASSERT ( it >= 0 && ia >= 0, "both user 3" );
    TEST_ASSERT ( s_cpm_a.files[it].system != 0, "TEST sys" );
    TEST_ASSERT ( s_cpm_a.files[ia].system != 0, "A sys" );
    TEST_ASSERT ( s_cpm_a.files[it].read_only == 0, "TEST ro unchanged" );
    TEST_ASSERT ( s_cpm_a.files[ia].read_only == 0, "A ro unchanged" );
    TEST_ASSERT ( panel_cpm_find ( &s_cpm_a, "B", "COM", 1 ) >= 0, "B unchanged" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Formulář Attributes se vším Keep nic nemění a nehlásí chybu. */
static int test_gui_cpm_attr_form_keep_all ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/ck2.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/ck2.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    /* TEST.COM dostane R/O, aby šlo poznat, že Keep atribut nesmaže */
    int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    TEST_ASSERT ( it >= 0, "TEST found" );
    TEST_ASSERT_EQ_INT ( panel_cpm_set_attrs ( &disc, &s_cpm_a.dpb, &s_cpm_a.files[it], MZDSK_CPM_ATTR_READ_ONLY ),
                         MZDSK_RES_OK );
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_dir_update ( &s_cpm_a );
    panel_dir_select_all ( &s_cpm_a.dir, s_cpm_a.selected, true );

    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = -1;
    f.ro = f.sys = f.arc = PANEL_DIR_TRI_KEEP;
    char err[256] = "";
    int writes = -1;
    TEST_ASSERT_EQ_INT ( panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) ), 0 );
    TEST_ASSERT_EQ_INT ( writes, 0 );
    TEST_ASSERT_EQ_STR ( err, "" );

    it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    int ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    int ib = panel_cpm_find ( &s_cpm_a, "B", "COM", 1 );
    TEST_ASSERT ( it >= 0 && ia >= 0 && ib >= 0, "files keep their user" );
    TEST_ASSERT ( s_cpm_a.files[it].read_only != 0, "TEST ro stays" );
    TEST_ASSERT ( s_cpm_a.files[ia].read_only == 0 && s_cpm_a.files[ia].system == 0
                  && s_cpm_a.files[ia].archived == 0, "A without attributes" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Kolize jmen při změně usera: A.COM user 0 a A.COM user 1 do usera 2 -> jedno selhání. */
static int test_gui_cpm_attr_form_user_collision ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cc.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cc.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    if ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "A", "COM", 1 ) != MZDSK_RES_OK ) {
        cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "put A user 1" );
    }
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_dir_update ( &s_cpm_a );

    int a0 = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    int a1 = panel_cpm_find ( &s_cpm_a, "A", "COM", 1 );
    TEST_ASSERT ( a0 >= 0 && a1 >= 0, "A.COM in both users" );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, a0, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, a1, PANEL_DIR_CLICK_CTRL );

    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = 2;
    f.ro = f.sys = f.arc = PANEL_DIR_TRI_KEEP;
    char err[256] = "";
    int writes = -1;
    TEST_ASSERT_EQ_INT ( panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) ), 1 );
    TEST_ASSERT_EQ_INT ( writes, 1 );
    TEST_ASSERT ( strstr ( err, "A.COM" ) != NULL, "error names the file" );
    TEST_ASSERT ( strstr ( err, "A.COM (user " ) != NULL && strstr ( err, "): " ) != NULL,
                  "error line NAME.EXT (user N): reason" );
    TEST_ASSERT ( panel_cpm_find ( &s_cpm_a, "A", "COM", 2 ) >= 0, "one A.COM moved" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/**
 * @brief Atributy se zapíšou, změna usera selže u všech: writes > 0 a failed == n.
 *
 * TEST.COM a A.COM (user 0) jsou vybrané, oba už existují i v useru 1;
 * formulář SYS Set a user 1. Disk je změněný (SYS), ačkoli selhaly všechny
 * soubory - příznak změny se proto řídí počtem zápisů, ne selhání.
 */
static int test_gui_cpm_attr_form_attrs_ok_user_fails_all ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cw.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cw.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    if ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "TEST", "COM", 1 ) != MZDSK_RES_OK
         || panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "A", "COM", 1 ) != MZDSK_RES_OK ) {
        cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "put user 1" );
    }
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_dir_update ( &s_cpm_a );
    int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    int ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    TEST_ASSERT ( it >= 0 && ia >= 0, "files in user 0" );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, it, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, ia, PANEL_DIR_CLICK_CTRL );

    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = 1;
    f.ro = f.arc = PANEL_DIR_TRI_KEEP;
    f.sys = PANEL_DIR_TRI_SET;
    char err[512] = "";
    int writes = -1;
    TEST_ASSERT_EQ_INT ( panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) ), 2 );
    TEST_ASSERT_EQ_INT ( writes, 2 );
    it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    ia = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    TEST_ASSERT ( it >= 0 && ia >= 0, "both stay in user 0" );
    TEST_ASSERT ( s_cpm_a.files[it].system != 0 && s_cpm_a.files[ia].system != 0, "SYS written" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/**
 * @brief Selhání knihovny před zápisem nechá disk beze změny (bajt po bajtu).
 *
 * Ověřuje kontrakt panel_cpm_apply_attr_form() pro chyby, které knihovna
 * (mzdsk_cpm_set_user(), mzdsk_cpm_set_attributes()) ohlásí dřív, než něco
 * zapíše: kolize jména v cílovém userovi (MZDSK_RES_FILE_EXISTS) a soubor,
 * který na disku není (zastaralá data panelu, MZDSK_RES_FILE_NOT_FOUND).
 * V obou případech writes == 0, failed == 1 a obraz disku v paměti se shoduje
 * s obrazem před voláním. Kontrola na konci: úspěšný zápis obraz změní
 * (srovnání obrazu tedy změnu pozná).
 */
static int test_gui_cpm_attr_form_fail_keeps_disk ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cu.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cu.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    if ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "A", "COM", 1 ) != MZDSK_RES_OK ) {
        cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "put A user 1" );
    }
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_dir_update ( &s_cpm_a );

    const uint32_t size = disc.handler->spec.memspec.size;
    uint8_t *before = (uint8_t *) malloc ( size );
    if ( !before ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "malloc" ); }
    memcpy ( before, disc.handler->spec.memspec.ptr, size );

    /* 1) kolize: A.COM user 0 -> user 1, kde A.COM už je */
    int a0 = panel_cpm_find ( &s_cpm_a, "A", "COM", 0 );
    TEST_ASSERT ( a0 >= 0, "A.COM user 0" );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, a0, PANEL_DIR_CLICK_PLAIN );
    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = 1;
    f.ro = f.sys = f.arc = PANEL_DIR_TRI_KEEP;
    char err[256] = "";
    int writes = -1;
    int failed = panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) );
    int same = ( disc.handler->spec.memspec.size == size )
               && memcmp ( before, disc.handler->spec.memspec.ptr, size ) == 0;
    if ( failed != 1 || writes != 0 || !same ) { free ( before ); cpm_cleanup ( &disc, dp, fp ); }
    TEST_ASSERT_EQ_INT ( failed, 1 );
    TEST_ASSERT_EQ_INT ( writes, 0 );
    TEST_ASSERT ( same, "collision: disk image unchanged" );

    /* 2) zastaralá data panelu: TEST.COM v datech přejmenovaný na NOPE.COM, SYS Set */
    int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    if ( it < 0 ) { free ( before ); cpm_cleanup ( &disc, dp, fp ); }
    TEST_ASSERT ( it >= 0, "TEST.COM user 0" );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, it, PANEL_DIR_CLICK_PLAIN );
    snprintf ( s_cpm_a.files[it].filename, sizeof ( s_cpm_a.files[it].filename ), "NOPE" );
    f.user = -1;
    f.sys = PANEL_DIR_TRI_SET;
    writes = -1;
    failed = panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) );
    same = ( disc.handler->spec.memspec.size == size )
           && memcmp ( before, disc.handler->spec.memspec.ptr, size ) == 0;
    if ( failed != 1 || writes != 0 || !same ) { free ( before ); cpm_cleanup ( &disc, dp, fp ); }
    TEST_ASSERT_EQ_INT ( failed, 1 );
    TEST_ASSERT_EQ_INT ( writes, 0 );
    TEST_ASSERT ( same, "missing file: disk image unchanged" );

    /* kontrola srovnání: úspěšný zápis (SYS Set u skutečného TEST.COM) obraz změní */
    it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    if ( it >= 0 ) panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, it, PANEL_DIR_CLICK_PLAIN );
    failed = panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) );
    same = memcmp ( before, disc.handler->spec.memspec.ptr, size ) == 0;
    free ( before );
    if ( it < 0 || failed != 0 || writes != 1 || same ) cpm_cleanup ( &disc, dp, fp );
    TEST_ASSERT ( it >= 0, "TEST.COM reloaded" );
    TEST_ASSERT_EQ_INT ( failed, 0 );
    TEST_ASSERT_EQ_INT ( writes, 1 );
    TEST_ASSERT ( !same, "successful write changes the image" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/** @brief Set a Clear, které nic nemění (SYS už nastavený, ARC už vynulovaný, user stejný): writes == 0, failed == 0. */
static int test_gui_cpm_attr_form_noop_no_writes ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cn.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cn.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    int it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    TEST_ASSERT ( it >= 0, "TEST found" );
    TEST_ASSERT_EQ_INT ( panel_cpm_set_attrs ( &disc, &s_cpm_a.dpb, &s_cpm_a.files[it], MZDSK_CPM_ATTR_SYSTEM ),
                         MZDSK_RES_OK );
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_dir_update ( &s_cpm_a );
    it = panel_cpm_find ( &s_cpm_a, "TEST", "COM", 0 );
    panel_dir_click ( &s_cpm_a.dir, s_cpm_a.selected, it, PANEL_DIR_CLICK_PLAIN );

    st_PANEL_CPM_ATTR_FORM f;
    memset ( &f, 0, sizeof ( f ) );
    f.user = 0;
    f.ro = PANEL_DIR_TRI_KEEP;
    f.sys = PANEL_DIR_TRI_SET;
    f.arc = PANEL_DIR_TRI_CLEAR;
    char err[256] = "";
    int writes = -1;
    TEST_ASSERT_EQ_INT ( panel_cpm_apply_attr_form ( &s_cpm_a, &disc, &f, &writes, err, (int) sizeof ( err ) ), 0 );
    TEST_ASSERT_EQ_INT ( writes, 0 );
    TEST_ASSERT_EQ_STR ( err, "" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Hledání souboru podle jména, přípony a usera. */
static int test_gui_cpm_find ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cf.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cf.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    int ib = panel_cpm_find ( &s_cpm_a, "B", "COM", 1 );
    TEST_ASSERT ( ib >= 0, "B user 1 found" );
    TEST_ASSERT_EQ_STR ( s_cpm_a.files[ib].filename, "B" );
    TEST_ASSERT_EQ_INT ( panel_cpm_find ( &s_cpm_a, "B", "COM", 0 ), -1 );
    TEST_ASSERT_EQ_INT ( panel_cpm_find ( &s_cpm_a, "B", "TXT", 1 ), -1 );
    TEST_ASSERT_EQ_INT ( panel_cpm_find ( &s_cpm_a, "NONE", "COM", 0 ), -1 );
    TEST_ASSERT_EQ_INT ( panel_cpm_find ( &s_cpm_a, NULL, "COM", 0 ), -1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Kontrola extentů: čistý disk bez chyb, souhrn na konci logu. */
static int test_gui_cpm_check_extents ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/ce.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/ce.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 128 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ONE", "COM", 0 );
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "TWO", "COM", 0 );
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 2 );

    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT ( s_cpm_a.check.done, "done" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.check.errors, 0 );
    const char *tail = "--- 2 file(s) checked, 2 OK, 0 error(s) ---\n";
    size_t tl = strlen ( tail );
    TEST_ASSERT ( (size_t) s_cpm_a.check.log_len >= tl, "log long enough" );
    TEST_ASSERT ( strcmp ( s_cpm_a.check.log + s_cpm_a.check.log_len - tl, tail ) == 0, "summary at the end" );

    /* nové načtení disku zastaralý výsledek zahodí */
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT ( !s_cpm_a.check.done, "check reset" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/** @brief Kontrola extentů najde chybějící extent i u souboru s krátkým jménem a příponou (bug 2026-12-17-020). */
static int test_gui_cpm_check_extents_missing ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cm.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cm.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 36000 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "BIG", "C", 0 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "BIGFILE1", "DAT", 0 ), MZDSK_RES_OK );

    /* prostřední extent obou souborů označit jako volný slot */
    static uint8_t block[16384];
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_read_block ( &disc, &detect.cpm_dpb, 0, block, detect.cpm_dpb.block_size ), MZDSK_RES_OK );
    int cut = 0;
    for ( int i = 0; i + 32 <= detect.cpm_dpb.block_size; i += 32 ) {
        if ( block[i] == 0 && memcmp ( block + i + 1, "BIG", 3 ) == 0 && block[i + 12] / ( detect.cpm_dpb.exm + 1 ) == 1 ) {
            block[i] = 0xE5;
            cut++;
        }
    }
    TEST_ASSERT ( cut >= 2, "middle extents found" );
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_write_block ( &disc, &detect.cpm_dpb, 0, block, detect.cpm_dpb.block_size ), MZDSK_RES_OK );

    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 2 );
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT_EQ_INT ( s_cpm_a.check.errors, 2 );
    TEST_ASSERT ( strstr ( s_cpm_a.check.log, "BIG.C (U0): 1 missing extent(s)" ) != NULL, "short name reported" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/**
 * @brief Výsledek Check jde do stavového řádku právě jednou (posudek N4 D3).
 *
 * panel_cpm_check_take_report() po panel_cpm_check_extents() vrátí true
 * jednou (errors = počet chybných souborů, D6), další volání false; zahozený
 * výsledek (panel_cpm_check_invalidate(), panel_cpm_load()) se nehlásí.
 * Jméno operace ve stavovém řádku je nadpis karty "Check Extents".
 */
static int test_gui_cpm_check_report_once ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cr.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cr.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 128 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ONE", "COM", 0 );
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_STR ( PANEL_CPM_CHECK_OP_NAME, "Check Extents" );

    int errors = -1;
    TEST_ASSERT ( !panel_cpm_check_take_report ( &s_cpm_a, &errors ), "nothing before Check" );
    TEST_ASSERT_EQ_INT ( errors, -1 );
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT ( panel_cpm_check_take_report ( &s_cpm_a, &errors ), "reported after Check" );
    TEST_ASSERT_EQ_INT ( errors, 0 );
    TEST_ASSERT ( !panel_cpm_check_take_report ( &s_cpm_a, &errors ), "reported only once" );
    TEST_ASSERT ( s_cpm_a.check.done, "result stays for the card" );

    /* výsledek s nálezy: počet chybných souborů (rám z něj dělá WARN) */
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    s_cpm_a.check.errors = 2;
    errors = -1;
    TEST_ASSERT ( panel_cpm_check_take_report ( &s_cpm_a, &errors ), "second Check reported" );
    TEST_ASSERT_EQ_INT ( errors, 2 );
    /* NULL výstup smí být */
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT ( panel_cpm_check_take_report ( &s_cpm_a, NULL ), "NULL errors allowed" );

    /* zahozený výsledek se nehlásí */
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    panel_cpm_check_invalidate ( &s_cpm_a );
    TEST_ASSERT ( !panel_cpm_check_take_report ( &s_cpm_a, &errors ), "invalidated: no report" );
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT ( !panel_cpm_check_take_report ( &s_cpm_a, &errors ), "reloaded: no report" );
    TEST_ASSERT ( !panel_cpm_check_take_report ( NULL, &errors ), "NULL data" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/**
 * @brief Check, pak Put v adresáři a znovunačtení (jako cpm_reload panelu) -> Check bez výsledku (K16).
 *
 * Znovunačtení po zápisu vedou přes panel_cpm_load(), které výsledek Check
 * nuluje; zápisy bez znovunačtení pokrývá test_gui_cpm_check_invalidate.
 */
static int test_gui_cpm_check_cleared_by_put ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/cw.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cw.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 128 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ONE", "COM", 0 );
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT ( s_cpm_a.check.done, "check done" );

    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &disc, &s_cpm_a.dpb, fp, "TWO", "COM", 0 ), MZDSK_RES_OK );
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 2 );
    TEST_ASSERT ( !s_cpm_a.check.done, "check cleared by write" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.check.log_len, 0 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/**
 * @brief panel_cpm_check_invalidate() zahodí výsledek Check a zbytek modelu nechá (K16).
 *
 * Cesta zápisů bez znovunačtení panelu (Boot Sector, Hexdump, Raw I/O,
 * neúspěšný Format): adresář zůstane načtený, výsledek Check zmizí.
 */
static int test_gui_cpm_check_invalidate ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/ci.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/ci.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 128 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ONE", "COM", 0 );
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_cpm_check_extents ( &s_cpm_a, &disc );
    TEST_ASSERT ( s_cpm_a.check.done, "check done" );
    TEST_ASSERT ( s_cpm_a.check.log_len > 0, "check has a log" );

    panel_cpm_check_invalidate ( &s_cpm_a );
    TEST_ASSERT ( !s_cpm_a.check.done, "check discarded" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.check.errors, 0 );
    TEST_ASSERT_EQ_INT ( s_cpm_a.check.log_len, 0 );
    TEST_ASSERT_EQ_STR ( s_cpm_a.check.log, "" );
    TEST_ASSERT ( s_cpm_a.is_loaded, "directory stays loaded" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 1 );

    panel_cpm_check_invalidate ( NULL );
    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/** @brief Log testovací defragmentace (sbírá zprávy funkce úlohy). */
static char s_defrag_log[4096];

/**
 * @brief Log callback testu funkce úlohy: připíše zprávu do s_defrag_log (oříznutí na kapacitu).
 *
 * @param message Zpráva. @param log_data Nepoužívá se.
 */
static void defrag_log_cb ( const char *message, void *log_data )
{
    (void) log_data;
    size_t len = strlen ( s_defrag_log );
    snprintf ( s_defrag_log + len, sizeof ( s_defrag_log ) - len, "%s", message );
}

/** @brief Funkce úlohy defragmentace: 2 soubory, první smazaný, druhý zůstane čitelný. */
static int test_gui_cpm_defrag_job ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512], out[512];
    snprintf ( dp, sizeof(dp), "%s/cdf.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/cdf.bin", s_tmpdir );
    snprintf ( out, sizeof(out), "%s/cdf.out", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_cpm_disc ( &disc, &detect, dp ) || create_raw_file ( fp, 3000 ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ONE", "COM", 0 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "TWO", "COM", 0 ), MZDSK_RES_OK );
    memset ( &s_cpm_a, 0, sizeof ( s_cpm_a ) );
    s_cpm_a.filter_user = -1;
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 2 );
    int del = ( strncmp ( s_cpm_a.files[0].filename, "ONE", 3 ) == 0 ) ? 0 : 1;
    TEST_ASSERT_EQ_INT ( panel_cpm_delete_file ( &disc, &detect.cpm_dpb, &s_cpm_a.files[del] ), MZDSK_RES_OK );

    st_PANEL_CPM_DEFRAG_ARGS args;
    memset ( &args, 0, sizeof ( args ) );
    args.dpb = detect.cpm_dpb;
    s_defrag_log[0] = '\0';
    TEST_ASSERT_EQ_INT ( panel_cpm_defrag_job ( &disc, &args, defrag_log_cb, NULL ), MZDSK_RES_OK );
    TEST_ASSERT ( strstr ( s_defrag_log, "Defrag: writing files" ) != NULL, "library log" );

    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 1 );
    TEST_ASSERT ( strncmp ( s_cpm_a.files[0].filename, "TWO", 3 ) == 0, "TWO remains" );
    TEST_ASSERT_EQ_INT ( panel_cpm_get_file ( &disc, &detect.cpm_dpb, &s_cpm_a.files[0], out ), MZDSK_RES_OK );
    FILE *f = fopen ( out, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    int same = 1;
    for ( int i = 0; i < 3000; i++ ) {
        if ( fgetc ( f ) != ( i & 0xFF ) ) { same = 0; break; }
    }
    fclose ( f );
    remove ( out );
    TEST_ASSERT ( same, "file content preserved" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}


/**
 * @brief Text velikosti: tabulka celé KB dolů (jako před D3), detail a souhrn přesné bajty.
 *
 * Detail nesmí ukázat dvojici, kde si KB a bajty odporují (posudek N1:
 * FORMAT.COM 1792 B jako "1 KB (1792 B)").
 */
static int test_gui_cpm_size_text ( void )
{
    char out[32];
    panel_cpm_size_text ( 1792, false, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "1 KB" );
    panel_cpm_size_text ( 640, false, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "640 B" );
    panel_cpm_size_text ( 18432, false, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "18 KB" );

    panel_cpm_size_text ( 1792, true, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "1792 B" );
    panel_cpm_size_text ( 19968, true, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "19968 B" );
    panel_cpm_size_text ( 5000000000ULL, true, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "5000000000 B" );

    /* malý buffer: ukončený nulou, bez zápisu za konec */
    char small[4] = { 'x', 'x', 'x', 'x' };
    panel_cpm_size_text ( 1792, true, small, 3 );
    TEST_ASSERT ( small[2] == '\0' && small[3] == 'x', "small buffer terminated" );
    panel_cpm_size_text ( 1792, true, NULL, 16 );
    return 0;
}

/**
 * @brief Reveal ("Show in Directory" z Block Map): soubor usera 3 skrytý filtrem User 0
 *        a filtrem jména se ukáže, filtr jména se vymaže, User se přepne na 3 a vybraný je jen on.
 */
static int test_gui_cpm_reveal_sets_user_and_clears_filter ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/rv.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/rv.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    if ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "ARC", "COM", 3 ) != MZDSK_RES_OK ) {
        cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "put ARC.COM" );
    }
    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 4 );

    /* ARC.COM je skrytý filtrem User 0 i filtrem jména, vybrané jsou jiné soubory */
    s_cpm_a.filter_user = 0;
    snprintf ( s_cpm_a.dir.filter, sizeof ( s_cpm_a.dir.filter ), "test" );
    panel_cpm_dir_update ( &s_cpm_a );
    panel_dir_select_all ( &s_cpm_a.dir, s_cpm_a.selected, true );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &s_cpm_a.dir, s_cpm_a.selected ), 1 );

    TEST_ASSERT ( panel_cpm_reveal ( &s_cpm_a, 3, "ARC.COM" ), "revealed" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.filter_user, 3 );
    TEST_ASSERT_EQ_STR ( s_cpm_a.dir.filter, "" );
    const int idx = panel_dir_single_selected ( &s_cpm_a.dir, s_cpm_a.selected );
    TEST_ASSERT ( idx >= 0, "single selection" );
    TEST_ASSERT_EQ_STR ( s_cpm_a.files[idx].filename, "ARC" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.files[idx].user, 3 );
    TEST_ASSERT ( s_cpm_a.dir.visible[idx], "row is displayed" );
    TEST_ASSERT ( s_cpm_a.dir.scroll_to_selected, "table scrolls to the row" );
    /* invariant D3: vybrané jsou podmnožinou zobrazených (jen user 3) */
    for ( int i = 0; i < s_cpm_a.file_count; i++ ) {
        if ( s_cpm_a.selected[i] ) TEST_ASSERT ( s_cpm_a.dir.visible[i], "selected is visible" );
    }

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/**
 * @brief cpm_names_sanitize() a cpm_names_key_name(): sanitizace mimo 0x20-0x7E a tvar "NAME.EXT".
 *
 * Neutrální modul jmen CP/M sdílený adresářem CP/M a Block Map (nález M4).
 */
static int test_gui_cpm_names ( void )
{
    st_MZDSK_CPM_FILE_INFO_EX f;
    memset ( &f, 0, sizeof ( f ) );
    snprintf ( f.filename, sizeof ( f.filename ), "A%cB", 0x01 );
    snprintf ( f.extension, sizeof ( f.extension ), "C%c", 0x7F );
    cpm_names_sanitize ( &f );
    TEST_ASSERT_EQ_STR ( f.filename, "A B" );
    TEST_ASSERT_EQ_STR ( f.extension, "C " );

    char buf[16];
    cpm_names_key_name ( &f, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "A B.C " );
    f.extension[0] = '\0';
    cpm_names_key_name ( &f, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "A B" );
    cpm_names_key_name ( NULL, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "" );

    /* zkrácení na velikost bufferu a hraniční vstupy bez pádu */
    snprintf ( f.filename, sizeof ( f.filename ), "LONGNAME" );
    snprintf ( f.extension, sizeof ( f.extension ), "EXT" );
    char small[5];
    cpm_names_key_name ( &f, small, sizeof ( small ) );
    TEST_ASSERT_EQ_STR ( small, "LONG" );
    cpm_names_key_name ( &f, NULL, 8 );
    cpm_names_key_name ( &f, buf, 0 );
    cpm_names_sanitize ( NULL );
    return 0;
}

/** @brief Model mapy pro křížový test (velký, proto statický). */
static st_PANEL_MAP_DATA s_map;

/**
 * @brief Klíč souboru Block Map vybere soubor i v adresáři CP/M (shodné skládání a sanitizace jména).
 *
 * Disk se soubory TEST.COM, A.COM (user 0), B.COM (user 1) a X?.DAT (user 2), kde ? je
 * bajt 0x01 nahrazený sanitizací mezerou, a s atributem F1 (bit 7) ve jméně TEST.
 * Pro každý soubor modelu panel_map_load() musí panel_cpm_reveal() s jeho klíčem uspět
 * a vybrat soubor stejného usera a jména.
 */
static int test_gui_cpm_reveal_with_map_key ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/rk.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/rk.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }
    if ( panel_cpm_put_file ( &disc, &detect.cpm_dpb, fp, "XY", "DAT", 2 ) != MZDSK_RES_OK ) {
        cpm_cleanup ( &disc, dp, fp ); TEST_FAIL ( "put XY.DAT" );
    }

    /* raw úprava adresáře: Y -> 0x01 (sanitizace), F1 u TEST */
    static st_MZDSK_CPM_DIRENTRY raw[256];
    const int n = mzdsk_cpm_read_raw_directory ( &disc, &detect.cpm_dpb, raw, 256 );
    int edited = 0;
    for ( int i = 0; i < n; i++ ) {
        if ( raw[i].user == 2 && raw[i].fname[0] == 'X' && raw[i].fname[1] == 'Y' ) {
            raw[i].fname[1] = 0x01;
        } else if ( raw[i].user == 0 && memcmp ( raw[i].fname, "TEST", 4 ) == 0 ) {
            raw[i].fname[0] |= 0x80;
        } else {
            continue;
        }
        TEST_ASSERT_EQ_INT ( mzdsk_cpm_write_dir_entry ( &disc, &detect.cpm_dpb, i, &raw[i] ), MZDSK_RES_OK );
        edited++;
    }
    TEST_ASSERT_EQ_INT ( edited, 2 );

    panel_cpm_load ( &s_cpm_a, &disc, &detect );
    panel_map_load ( &s_map, &disc, &detect );
    TEST_ASSERT_EQ_INT ( s_cpm_a.file_count, 4 );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 4 );

    int sanitized = 0;
    for ( int f = 0; f < s_map.file_total; f++ ) {
        const st_PANEL_MAP_FILE_KEY *k = &s_map.files[f].key;
        if ( strchr ( k->name, ' ' ) ) sanitized++;
        TEST_ASSERT ( panel_cpm_reveal ( &s_cpm_a, k->user, k->name ), "map key found in the directory" );
        const int idx = panel_dir_single_selected ( &s_cpm_a.dir, s_cpm_a.selected );
        TEST_ASSERT ( idx >= 0, "single selection" );
        TEST_ASSERT_EQ_INT ( s_cpm_a.files[idx].user, k->user );
    }
    TEST_ASSERT_EQ_INT ( sanitized, 1 );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

/** @brief Reveal souboru, který v datech panelu není (jiný user, jiné jméno), user mimo 0-15 nebo NULL jméno: false a filtr ani výběr se nemění. */
static int test_gui_cpm_reveal_missing_returns_false ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/rm.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/rm.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( cpm_disc_with_three ( &disc, &detect, &s_cpm_a, dp, fp ) ) { cpm_cleanup ( &disc, dp, fp ); TEST_FAIL("disc"); }

    s_cpm_a.filter_user = 0;
    snprintf ( s_cpm_a.dir.filter, sizeof ( s_cpm_a.dir.filter ), "a" );
    panel_cpm_dir_update ( &s_cpm_a );
    panel_dir_select_all ( &s_cpm_a.dir, s_cpm_a.selected, true );
    const int before = panel_dir_count_selected ( &s_cpm_a.dir, s_cpm_a.selected );

    TEST_ASSERT ( !panel_cpm_reveal ( &s_cpm_a, 1, "TEST.COM" ), "TEST.COM is user 0" );
    TEST_ASSERT ( !panel_cpm_reveal ( &s_cpm_a, 0, "NONE.COM" ), "no such file" );
    TEST_ASSERT ( !panel_cpm_reveal ( &s_cpm_a, 0, NULL ), "NULL name" );
    TEST_ASSERT ( !panel_cpm_reveal ( &s_cpm_a, 16, "TEST.COM" ), "user 16" );
    TEST_ASSERT ( !panel_cpm_reveal ( &s_cpm_a, -1, "TEST.COM" ), "user -1" );
    TEST_ASSERT_EQ_INT ( s_cpm_a.filter_user, 0 );
    TEST_ASSERT_EQ_STR ( s_cpm_a.dir.filter, "a" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &s_cpm_a.dir, s_cpm_a.selected ), before );
    TEST_ASSERT ( !s_cpm_a.dir.scroll_to_selected, "no scroll request" );

    cpm_cleanup ( &disc, dp, fp );
    return 0;
}

int main ( void )
{
    memory_driver_init();
    TEST_INIT();
    RUN_TEST ( test_gui_cpm_load );
    RUN_TEST ( test_gui_cpm_put );
    RUN_TEST ( test_gui_cpm_delete );
    RUN_TEST ( test_gui_cpm_rename );

    /* MZF export */
    RUN_TEST ( test_gui_cpm_mzf_export_init );
    RUN_TEST ( test_gui_cpm_get_mzf_ex_default );
    RUN_TEST ( test_gui_cpm_get_mzf_ex_ftype );
    RUN_TEST ( test_gui_cpm_get_mzf_ex_no_attrs );

    /* Put MZF ex */
    RUN_TEST ( test_gui_cpm_put_mzf_ex_override );
    RUN_TEST ( test_gui_cpm_put_mzf_ex_null_override );

    /* model adresáře, dialogy, Check */
    RUN_TEST ( test_gui_cpm_dir_filter_user );
    RUN_TEST ( test_gui_cpm_dir_name_filter );
    RUN_TEST ( test_gui_cpm_delete_selected_respects_user_filter );
    RUN_TEST ( test_gui_cpm_delete_selected_reason_per_file );
    RUN_TEST ( test_gui_cpm_load_keeps_filter_and_dlg );
    RUN_TEST ( test_gui_cpm_dlg_release_clears );
    RUN_TEST ( test_gui_cpm_dlg_state_per_panel );
    RUN_TEST ( test_gui_cpm_attr_form_set_sys_and_user );
    RUN_TEST ( test_gui_cpm_attr_form_keep_all );
    RUN_TEST ( test_gui_cpm_attr_form_user_collision );
    RUN_TEST ( test_gui_cpm_attr_form_attrs_ok_user_fails_all );
    RUN_TEST ( test_gui_cpm_attr_form_noop_no_writes );
    RUN_TEST ( test_gui_cpm_attr_form_fail_keeps_disk );
    RUN_TEST ( test_gui_cpm_find );
    RUN_TEST ( test_gui_cpm_check_extents );
    RUN_TEST ( test_gui_cpm_check_extents_missing );
    RUN_TEST ( test_gui_cpm_check_report_once );
    RUN_TEST ( test_gui_cpm_check_cleared_by_put );
    RUN_TEST ( test_gui_cpm_check_invalidate );
    RUN_TEST ( test_gui_cpm_defrag_job );
    RUN_TEST ( test_gui_cpm_size_text );
    RUN_TEST ( test_gui_cpm_reveal_sets_user_and_clears_filter );
    RUN_TEST ( test_gui_cpm_reveal_missing_returns_false );
    RUN_TEST ( test_gui_cpm_names );
    RUN_TEST ( test_gui_cpm_reveal_with_map_key );

    TEST_SUMMARY();
}
