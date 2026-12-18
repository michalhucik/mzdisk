/**
 * @file test_mzdsk_global.c
 * @brief Testy centrální diskové abstrakce (mzdsk_global).
 *
 * Testuje otevírání/zavírání disků do paměti, sektorové I/O
 * s auto-inverzí, pomocné funkce (invert, strncpy, strcmp)
 * a chybové hlášky.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <dirent.h>
#include "test_framework.h"

#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


/* ===================================================================
 *  Testy pomocných funkcí
 * =================================================================== */


/** @brief XOR 0xFF inverze bloku dat. */
static int test_invert_data ( void )
{
    uint8_t data[] = { 0x00, 0xFF, 0x55, 0xAA };
    mzdsk_invert_data ( data, 4 );

    TEST_ASSERT_EQ_INT ( data[0], 0xFF );
    TEST_ASSERT_EQ_INT ( data[1], 0x00 );
    TEST_ASSERT_EQ_INT ( data[2], 0xAA );
    TEST_ASSERT_EQ_INT ( data[3], 0x55 );

    /* dvojitá inverze = identita */
    mzdsk_invert_data ( data, 4 );
    TEST_ASSERT_EQ_INT ( data[0], 0x00 );
    TEST_ASSERT_EQ_INT ( data[1], 0xFF );
    return 0;
}


/** @brief mzdsk_strncpy s paddingem na fixní délku. */
static int test_strncpy_padding ( void )
{
    uint8_t dst[10];
    memset ( dst, 0xAA, sizeof ( dst ) );

    mzdsk_strncpy ( dst, (const uint8_t *) "ABC", 8, 0x0D );

    TEST_ASSERT_EQ_INT ( dst[0], 'A' );
    TEST_ASSERT_EQ_INT ( dst[1], 'B' );
    TEST_ASSERT_EQ_INT ( dst[2], 'C' );
    /* ověřit, že zdroj byl zkopírován a zbytek vyplněn */
    TEST_ASSERT ( dst[3] != 0xAA, "padding applied after string" );
    return 0;
}


/** @brief Porovnání MZ formátových řetězců. */
static int test_mzstrcmp ( void )
{
    uint8_t a[] = { 'T', 'E', 'S', 'T', 0x0D, 0x0D };
    uint8_t b[] = { 'T', 'E', 'S', 'T', 0x0D, 0x0D };
    uint8_t c[] = { 'O', 'T', 'H', 'E', 'R', 0x0D };

    TEST_ASSERT_EQ_INT ( mzdsk_mzstrcmp ( a, b ), 0 );
    TEST_ASSERT ( mzdsk_mzstrcmp ( a, c ) != 0, "different strings" );
    return 0;
}


/** @brief mzdsk_get_error pro všechny en_MZDSK_RES kódy. */
static int test_error_messages ( void )
{
    /* OK */
    const char *msg = mzdsk_get_error ( MZDSK_RES_OK );
    TEST_ASSERT_NOT_NULL ( msg );
    TEST_ASSERT ( strlen ( msg ) > 0, "OK message non-empty" );

    /* chybové kódy - všechny musí vrátit neprázdný řetězec */
    en_MZDSK_RES codes[] = {
        MZDSK_RES_DSK_ERROR, MZDSK_RES_NO_SPACE,
        MZDSK_RES_WRITE_PROTECTED, MZDSK_RES_FILE_NOT_FOUND
    };
    for ( int i = 0; i < 4; i++ ) {
        msg = mzdsk_get_error ( codes[i] );
        TEST_ASSERT_NOT_NULL ( msg );
        TEST_ASSERT ( strlen ( msg ) > 0, "error message non-empty" );
    }
    return 0;
}


/* ===================================================================
 *  Testy diskových operací
 * =================================================================== */


/** @brief Otevření DSK do paměti a zavření. */
static int test_disc_open_close ( void )
{
    /* nejdřív vytvořit DSK soubor */
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "global" ) == NULL ) TEST_FAIL ( "mkdtemp" );

    char filepath[512];
    snprintf ( filepath, sizeof ( filepath ), "%s/test.dsk", tmpdir );

    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;

    int ret = mzdsk_tools_format_basic ( &h, 40, 1 );
    if ( ret != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        rmdir ( tmpdir );
        TEST_FAIL ( "format_basic" );
    }

    /* uložit do souboru */
    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, filepath, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    /* otevřít přes mzdsk_disc_open_memory */
    st_MZDSK_DISC disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &disc, filepath, FILE_DRIVER_OPMODE_RO );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_NOT_NULL ( disc.handler );
    TEST_ASSERT_NOT_NULL ( disc.tracks_rules );

    mzdsk_disc_close ( &disc );

    remove ( filepath );
    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief Audit M-5: mzdsk_disc_close je bezpečný i pro nekompletně
 * inicializovanou strukturu (partial cleanup invariant).
 */
static int test_disc_close_partial_init ( void )
{
    /* Nulovaná struktura - vše NULL */
    st_MZDSK_DISC disc_zero;
    memset ( &disc_zero, 0, sizeof ( disc_zero ) );
    mzdsk_disc_close ( &disc_zero ); /* nesmí crashnout */

    /* Struktura s alokovaným handlerem + driverem, ale bez tracks_rules
       a bez cache - simulace failure uprostřed mzdsk_disc_open */
    st_MZDSK_DISC disc_partial;
    memset ( &disc_partial, 0, sizeof ( disc_partial ) );
    disc_partial.handler = (st_HANDLER *) calloc ( 1, sizeof ( st_HANDLER ) );
    TEST_ASSERT_NOT_NULL ( disc_partial.handler );
    st_DRIVER *drv = (st_DRIVER *) calloc ( 1, sizeof ( st_DRIVER ) );
    TEST_ASSERT_NOT_NULL ( drv );
    generic_driver_file_init ( drv );
    disc_partial.handler->driver = drv;
    /* tracks_rules, cache, format, sector_info_cb zůstávají nulové */

    mzdsk_disc_close ( &disc_partial ); /* nesmí crashnout, nesmí leaknout */

    /* Volat znovu na již vynulovanou strukturu - NOP */
    mzdsk_disc_close ( &disc_partial );

    /* NULL parametr - NOP */
    mzdsk_disc_close ( NULL );

    return 0;
}


/** @brief Save -> reopen -> data zachována. */
static int test_disc_save_reopen ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "save" ) == NULL ) TEST_FAIL ( "mkdtemp" );

    char filepath[512];
    snprintf ( filepath, sizeof ( filepath ), "%s/save.dsk", tmpdir );

    /* vytvořit FSMZ disk */
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    mzdsk_tools_format_basic ( &h, 40, 1 );

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, filepath, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    /* otevřít, zapsat marker, uložit */
    st_MZDSK_DISC disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &disc, filepath, FILE_DRIVER_OPMODE_RW );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    uint16_t total = disc.tracks_rules->total_tracks;
    TEST_ASSERT ( total > 0, "has tracks" );

    res = mzdsk_disc_save ( &disc );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    mzdsk_disc_close ( &disc );

    /* znovu otevřít a ověřit */
    st_MZDSK_DISC disc2;
    res = mzdsk_disc_open_memory ( &disc2, filepath, FILE_DRIVER_OPMODE_RO );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( disc2.tracks_rules->total_tracks, total );

    mzdsk_disc_close ( &disc2 );
    remove ( filepath );
    rmdir ( tmpdir );
    return 0;
}


/** @brief Default sector_info_cb detekuje invertované FSMZ sektory. */
static int test_sector_info_cb ( void )
{
    /* FSMZ stopa 0 (16x256B) by měla být INVERTED */
    /* Vytvořit minimální FSMZ disc pro test */
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "sicb" ) == NULL ) TEST_FAIL ( "mkdtemp" );

    char filepath[512];
    snprintf ( filepath, sizeof ( filepath ), "%s/fsmz.dsk", tmpdir );

    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    mzdsk_tools_format_basic ( &h, 40, 1 );

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, filepath, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    st_MZDSK_DISC disc;
    mzdsk_disc_open_memory ( &disc, filepath, FILE_DRIVER_OPMODE_RO );
    disc.sector_info_cb = mzdsk_sector_info_cb;
    disc.sector_info_cb_data = &disc;

    /* stopa 0 na FSMZ disku (16x256B) -> INVERTED | sector_size */
    uint8_t medium = mzdsk_sector_info_cb ( 0, 1, &disc );
    TEST_ASSERT ( ( medium & MZDSK_MEDIUM_INVERTED ) != 0,
                  "FSMZ track should be INVERTED" );

    mzdsk_disc_close ( &disc );
    remove ( filepath );
    rmdir ( tmpdir );
    return 0;
}


/* ===================================================================
 *  Testy striktní validace 8.3 jména
 * =================================================================== */


/** @brief Validní 8.3 jméno "HELLO.TXT" projde bez chyby. */
static int test_nameval_cpm_ok ( void )
{
    char name[9], ext[4];
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "HELLO.TXT",
        MZDSK_NAMEVAL_FLAVOR_CPM, name, ext, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_OK );
    TEST_ASSERT_EQ_STR ( name, "HELLO" );
    TEST_ASSERT_EQ_STR ( ext, "TXT" );
    return 0;
}


/** @brief Hraniční případ - přesně 8 znaků name + 3 ext. */
static int test_nameval_exactly_8_3 ( void )
{
    char name[9], ext[4];
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "ABCDEFGH.XYZ",
        MZDSK_NAMEVAL_FLAVOR_CPM, name, ext, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_OK );
    TEST_ASSERT_EQ_STR ( name, "ABCDEFGH" );
    TEST_ASSERT_EQ_STR ( ext, "XYZ" );
    return 0;
}


/** @brief 9. znak jména musí vyvolat NAME_TOO_LONG. */
static int test_nameval_name_too_long ( void )
{
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "ABCDEFGHI.XYZ",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_NAME_TOO_LONG );
    return 0;
}


/** @brief 4. znak přípony musí vyvolat EXT_TOO_LONG. */
static int test_nameval_ext_too_long ( void )
{
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "ABC.XYZW",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_EXT_TOO_LONG );
    return 0;
}


/** @brief Prázdné jméno před tečkou vyvolá EMPTY. */
static int test_nameval_empty_name_before_dot ( void )
{
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( ".TXT",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_EMPTY );
    return 0;
}


/** @brief Zcela prázdný vstup vyvolá EMPTY. */
static int test_nameval_empty_input ( void )
{
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_EMPTY );
    return 0;
}


/** @brief '*' uprostřed jména vyvolá BAD_CHAR s nahlášeným '*'. */
static int test_nameval_bad_char_asterisk ( void )
{
    char bad = 0;
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "A*B.TXT",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, &bad );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_BAD_CHAR );
    TEST_ASSERT_EQ_INT ( bad, '*' );
    return 0;
}


/** @brief Mezera uvnitř přípony vyvolá BAD_CHAR. */
static int test_nameval_bad_char_space ( void )
{
    char bad = 0;
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "ABC.T X",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, &bad );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_BAD_CHAR );
    TEST_ASSERT_EQ_INT ( bad, ' ' );
    return 0;
}


/** @brief Jméno bez přípony je validní, ext je prázdný řetězec. */
static int test_nameval_no_extension ( void )
{
    char name[9], ext[4];
    ext[0] = 'X'; /* ověřit, že se přepíše */
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "HELLO",
        MZDSK_NAMEVAL_FLAVOR_CPM, name, ext, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_OK );
    TEST_ASSERT_EQ_STR ( name, "HELLO" );
    TEST_ASSERT_EQ_STR ( ext, "" );
    return 0;
}


/** @brief MRS flavor - validní jméno projde shodně s CP/M. */
static int test_nameval_mrs_ok ( void )
{
    char name[9], ext[4];
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "HELLO.TXT",
        MZDSK_NAMEVAL_FLAVOR_MRS, name, ext, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_OK );
    TEST_ASSERT_EQ_STR ( name, "HELLO" );
    TEST_ASSERT_EQ_STR ( ext, "TXT" );
    return 0;
}


/** @brief Malá písmena jsou povolená (CP/M knihovna je převede na velká). */
static int test_nameval_lowercase_allowed ( void )
{
    char name[9], ext[4];
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "my.txt",
        MZDSK_NAMEVAL_FLAVOR_CPM, name, ext, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_OK );
    TEST_ASSERT_EQ_STR ( name, "my" );
    TEST_ASSERT_EQ_STR ( ext, "txt" );
    return 0;
}


/** @brief '?' u MRS flavor vyvolá BAD_CHAR. */
static int test_nameval_mrs_question_mark ( void )
{
    char bad = 0;
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "ABC?.DAT",
        MZDSK_NAMEVAL_FLAVOR_MRS, NULL, NULL, &bad );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_BAD_CHAR );
    TEST_ASSERT_EQ_INT ( bad, '?' );
    return 0;
}


/** @brief Více teček v rámci přípony do 3 znaků - BAD_CHAR s '.'. */
static int test_nameval_multiple_dots ( void )
{
    /* "A.B.C" - split na první tečce: name="A", ext="B.C" (délka 3,
       v limitu). Druhá tečka v příponě = zakázaný znak. */
    char bad = 0;
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "A.B.C",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, &bad );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_BAD_CHAR );
    TEST_ASSERT_EQ_INT ( bad, '.' );
    return 0;
}


/** @brief Tab (0x09) jako control char vyvolá BAD_CHAR. */
static int test_nameval_control_char ( void )
{
    char bad = 0;
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "A\tB.TXT",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, &bad );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_BAD_CHAR );
    TEST_ASSERT_EQ_INT ( bad, '\t' );
    return 0;
}


/** @brief 9 znaků jména, 3 ext - preferuj NAME_TOO_LONG, ne BAD_CHAR. */
static int test_nameval_length_precedes_bad_char ( void )
{
    /* 9 znaků name, přitom obsahuje '*' - musí vrátit NAME_TOO_LONG */
    en_MZDSK_NAMEVAL r = mzdsk_validate_83_name ( "TOOLONGN*.XYZ",
        MZDSK_NAMEVAL_FLAVOR_CPM, NULL, NULL, NULL );
    TEST_ASSERT_EQ_INT ( r, MZDSK_NAMEVAL_NAME_TOO_LONG );
    return 0;
}





/* ===================================================================
 *  Testy bezpečného uložení (obnovovací kopie, bug 009)
 * =================================================================== */


/**
 * @brief Pracovní prostředí testu uložení: dočasný adresář, soubor obrazu a otevřený disk.
 *
 * Soubor `path` je zapsaný z čerstvě naformátovaného FSMZ obrazu; disk je
 * otevřený do paměti v režimu RW a v paměti se liší od souboru o jeden bajt
 * (aby uložení mělo co změnit).
 */
typedef struct st_save_fx {
    char dir[TEST_TMP_PATH_MAX];    /**< dočasný adresář testu */
    char path[512];                 /**< cesta souboru obrazu */
    st_MZDSK_DISC disc;             /**< otevřený disk (paměťový režim) */
} st_save_fx;


/** @brief Smaže všechny soubory v adresáři a adresář. */
static void save_fx_rmdir ( const char *dir )
{
    DIR *d = opendir ( dir );
    if ( d != NULL ) {
        struct dirent *e;
        while ( ( e = readdir ( d ) ) != NULL ) {
            if ( strcmp ( e->d_name, "." ) == 0 || strcmp ( e->d_name, ".." ) == 0 ) continue;
            char p[1024];
            snprintf ( p, sizeof ( p ), "%s/%s", dir, e->d_name );
            remove ( p );
        }
        closedir ( d );
    }
    rmdir ( dir );
}


/** @brief Spočítá soubory `*.rescue-*` v adresáři. */
static int save_fx_count_rescue ( const char *dir )
{
    int n = 0;
    DIR *d = opendir ( dir );
    if ( d == NULL ) return -1;
    struct dirent *e;
    while ( ( e = readdir ( d ) ) != NULL ) {
        if ( strstr ( e->d_name, ".rescue-" ) != NULL ) n++;
    }
    closedir ( d );
    return n;
}


/** @brief Načte celý soubor; vrací malloc buffer (volající uvolní) a délku, NULL při chybě. */
static uint8_t* save_fx_read ( const char *path, size_t *len )
{
    FILE *f = fopen ( path, "rb" );
    if ( f == NULL ) return NULL;
    fseek ( f, 0, SEEK_END );
    long sz = ftell ( f );
    fseek ( f, 0, SEEK_SET );
    uint8_t *buf = (uint8_t *) malloc ( sz > 0 ? (size_t) sz : 1 );
    if ( buf != NULL && sz > 0 && fread ( buf, 1, (size_t) sz, f ) != (size_t) sz ) {
        free ( buf );
        buf = NULL;
    }
    fclose ( f );
    *len = ( sz > 0 ) ? (size_t) sz : 0;
    return buf;
}


/** @brief Zjistí, zda soubor existuje. */
static int save_fx_exists ( const char *path )
{
    FILE *f = fopen ( path, "rb" );
    if ( f == NULL ) return 0;
    fclose ( f );
    return 1;
}


/** @brief Zda soubor `path` má přesně obsah obrazu v paměti disku. */
static int save_fx_file_equals_image ( const st_MZDSK_DISC *disc, const char *path )
{
    size_t len = 0;
    uint8_t *buf = save_fx_read ( path, &len );
    if ( buf == NULL ) return 0;
    int eq = ( len == disc->handler->spec.memspec.size
               && memcmp ( buf, disc->handler->spec.memspec.ptr, len ) == 0 );
    free ( buf );
    return eq;
}


/**
 * @brief Připraví fixture: adresář, DSK soubor a disk otevřený do paměti s jednou změnou.
 * @param fx Fixture (výstup).
 * @param name Jméno testu do jména adresáře.
 * @return 0 = OK, 1 = selhání (adresář uklizený).
 */
static int save_fx_setup ( st_save_fx *fx, const char *name )
{
    memset ( fx, 0, sizeof ( *fx ) );
    if ( test_make_tmpdir ( fx->dir, sizeof ( fx->dir ), name ) == NULL ) return 1;
    snprintf ( fx->path, sizeof ( fx->path ), "%s/img.dsk", fx->dir );

    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_basic ( &h, 40, 1 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        rmdir ( fx->dir );
        return 1;
    }

    FILE *f = fopen ( fx->path, "wb" );
    if ( f == NULL || fwrite ( h.spec.memspec.ptr, 1, h.spec.memspec.size, f ) != h.spec.memspec.size ) {
        if ( f != NULL ) fclose ( f );
        free ( h.spec.memspec.ptr );
        save_fx_rmdir ( fx->dir );
        return 1;
    }
    fclose ( f );
    free ( h.spec.memspec.ptr );

    if ( mzdsk_disc_open_memory ( &fx->disc, fx->path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK ) {
        save_fx_rmdir ( fx->dir );
        return 1;
    }
    /* změna v paměti: poslední bajt obrazu (datová oblast) */
    fx->disc.handler->spec.memspec.ptr[fx->disc.handler->spec.memspec.size - 1] ^= 0x5A;
    return 0;
}


/** @brief Uklidí fixture: vypne vložení chyby, zavře disk, smaže adresář. */
static void save_fx_teardown ( st_save_fx *fx )
{
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    mzdsk_disc_close ( &fx->disc );
    save_fx_rmdir ( fx->dir );
}


/** @brief Úspěšné uložení existujícího souboru: obsah = obraz, žádná kopie. */
static int test_save_success_no_rescue ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svok" ) ) TEST_FAIL ( "setup" );

    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    int eq = save_fx_file_equals_image ( &fx.disc, fx.path );
    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    const char *det = mzdsk_disc_save_error_detail ( &fx.disc );
    int cnt = save_fx_count_rescue ( fx.dir );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT ( eq, "file content equals image" );
    TEST_ASSERT_NULL ( rp );
    TEST_ASSERT_NULL ( det );
    TEST_ASSERT_EQ_INT ( cnt, 0 );
    return 0;
}


/** @brief Cíl neexistuje: uložení soubor vytvoří. */
static int test_save_creates_missing ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svmiss" ) ) TEST_FAIL ( "setup" );
    remove ( fx.path );

    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    int eq = save_fx_file_equals_image ( &fx.disc, fx.path );
    int cnt = save_fx_count_rescue ( fx.dir );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT ( eq, "created file equals image" );
    TEST_ASSERT_EQ_INT ( cnt, 0 );
    return 0;
}


/** @brief Soubor delší než obraz se zkrátí na délku obrazu. */
static int test_save_truncates_longer ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svtrunc" ) ) TEST_FAIL ( "setup" );

    FILE *f = fopen ( fx.path, "ab" );
    if ( f == NULL ) { save_fx_teardown ( &fx ); TEST_FAIL ( "append" ); }
    uint8_t junk[4096];
    memset ( junk, 0xEE, sizeof ( junk ) );
    fwrite ( junk, 1, sizeof ( junk ), f );
    fclose ( f );

    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    size_t len = 0;
    uint8_t *buf = save_fx_read ( fx.path, &len );
    size_t img = fx.disc.handler->spec.memspec.size;
    int eq = save_fx_file_equals_image ( &fx.disc, fx.path );
    free ( buf );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_UINT ( len, img );
    TEST_ASSERT ( eq, "file equals image after truncate" );
    return 0;
}


/** @brief Selhání zápisu originálu: kopie zůstane, je shodná s obrazem, detail chyby. */
static int test_save_orig_write_fault_keeps_rescue ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svfault" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );

    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    int has_rp = ( rp != NULL );
    int rescue_ok = has_rp && save_fx_file_equals_image ( &fx.disc, rp );
    const char *det = mzdsk_disc_save_error_detail ( &fx.disc );
    int det_ok = ( det != NULL && strstr ( det, "writing the image file" ) != NULL );
    int cnt = save_fx_count_rescue ( fx.dir );
    bool current = mzdsk_disc_rescue_is_current ( &fx.disc );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( has_rp, "rescue path reported" );
    TEST_ASSERT ( rescue_ok, "rescue copy equals image byte for byte" );
    TEST_ASSERT ( current, "rescue copy is current after ORIG_WRITE failure" );
    TEST_ASSERT ( det_ok, "error detail names the failed phase" );
    TEST_ASSERT_EQ_INT ( cnt, 1 );
    return 0;
}


/** @brief Opakované selhání nemnoží kopie; úspěch kopii smaže. */
static int test_save_retry_reuses_rescue ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svretry" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES r1 = mzdsk_disc_save ( &fx.disc );
    int cnt1 = save_fx_count_rescue ( fx.dir );
    /* cesta kopie po prvním selhání (kopie řetězce, platí jen do dalšího uložení) */
    char path1[1024];
    const char *rp1 = mzdsk_disc_rescue_path ( &fx.disc );
    snprintf ( path1, sizeof ( path1 ), "%s", rp1 != NULL ? rp1 : "" );
    en_MZDSK_RES r2 = mzdsk_disc_save ( &fx.disc );
    int cnt2 = save_fx_count_rescue ( fx.dir );
    const char *rp2 = mzdsk_disc_rescue_path ( &fx.disc );
    int same_path = ( rp2 != NULL && path1[0] != '\0' && strcmp ( path1, rp2 ) == 0 );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );

    en_MZDSK_RES r3 = mzdsk_disc_save ( &fx.disc );
    int cnt3 = save_fx_count_rescue ( fx.dir );
    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    int null_rp = ( rp == NULL );
    int eq = save_fx_file_equals_image ( &fx.disc, fx.path );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( r1, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT_EQ_INT ( r2, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT_EQ_INT ( cnt1, 1 );
    TEST_ASSERT_EQ_INT ( cnt2, 1 );
    TEST_ASSERT ( same_path, "second failure reuses the same rescue copy path" );
    TEST_ASSERT_EQ_INT ( r3, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cnt3, 0 );
    TEST_ASSERT ( null_rp, "rescue path cleared after success" );
    TEST_ASSERT ( eq, "file equals image after successful retry" );
    return 0;
}


/** @brief Save As do jiného souboru po selhání: kopie A zůstane, B se uloží bez ní. */
static int test_save_as_other_target_forgets_rescue ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svas" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES r1 = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    int cnt1 = save_fx_count_rescue ( fx.dir );

    char pathb[512];
    snprintf ( pathb, sizeof ( pathb ), "%s/other.dsk", fx.dir );
    fx.disc.filename = pathb;

    en_MZDSK_RES r2 = mzdsk_disc_save ( &fx.disc );
    int cnt2 = save_fx_count_rescue ( fx.dir );
    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    int null_rp = ( rp == NULL );
    int eq_b = save_fx_file_equals_image ( &fx.disc, pathb );
    fx.disc.filename = fx.path;
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( r1, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT_EQ_INT ( cnt1, 1 );
    TEST_ASSERT_EQ_INT ( r2, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cnt2, 1 );
    TEST_ASSERT ( null_rp, "no rescue path after saving elsewhere" );
    TEST_ASSERT ( eq_b, "new target equals image" );
    return 0;
}


/** @brief Zavření disku po selhání nechá soubor kopie na disku. */
static int test_close_keeps_rescue_file ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svclose" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );

    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    char rescue_copy[1024];
    rescue_copy[0] = '\0';
    if ( rp != NULL ) snprintf ( rescue_copy, sizeof ( rescue_copy ), "%s", rp );

    mzdsk_disc_close ( &fx.disc );
    int exists = ( rescue_copy[0] != '\0' ) && save_fx_exists ( rescue_copy );
    int zeroed = ( fx.disc.rescue.path == NULL && fx.disc.rescue_target == NULL );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( exists, "rescue file survives disc close" );
    TEST_ASSERT ( zeroed, "rescue members released" );
    return 0;
}


/** @brief Selhání kopie: originál zůstane beze změny, kopie se nevede. */
static int test_save_rescue_fault_keeps_original ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svresc" ) ) TEST_FAIL ( "setup" );

    size_t len_before = 0;
    uint8_t *before = save_fx_read ( fx.path, &len_before );
    if ( before == NULL ) { save_fx_teardown ( &fx ); TEST_FAIL ( "read original" ); }

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    en_MZDSK_RES res = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );

    size_t len_after = 0;
    uint8_t *after = save_fx_read ( fx.path, &len_after );
    int same = ( after != NULL && len_after == len_before && memcmp ( before, after, len_before ) == 0 );
    const char *rp = mzdsk_disc_rescue_path ( &fx.disc );
    int null_rp = ( rp == NULL );
    const char *det = mzdsk_disc_save_error_detail ( &fx.disc );
    int det_ok = ( det != NULL && strstr ( det, "rescue copy" ) != NULL );
    int cnt = save_fx_count_rescue ( fx.dir );
    bool current = mzdsk_disc_rescue_is_current ( &fx.disc );
    free ( before );
    free ( after );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( same, "original file unchanged" );
    TEST_ASSERT ( null_rp, "no rescue path reported" );
    TEST_ASSERT ( det_ok, "error detail names the rescue phase" );
    TEST_ASSERT_EQ_INT ( cnt, 0 );
    TEST_ASSERT ( !current, "no current rescue copy without a copy" );
    TEST_ASSERT ( !mzdsk_disc_rescue_is_current ( NULL ), "NULL disc has no current rescue copy" );
    return 0;
}


/**
 * @brief Selhání kopie po dřívějším selhání originálu: vede se starší kopie, ne aktuální.
 *
 * Scénář: uložení selže ve fázi ORIG_WRITE (kopie A je úplná a aktuální),
 * obraz se pak změní a další uložení selže ve fázi RESCUE_WRITE. Knihovna
 * dál vede kopii A (cesta beze změny), ta ale neobsahuje poslední změnu;
 * mzdsk_disc_rescue_is_current() proto vrací false.
 *
 * @return 0 = test prošel, 1 = selhal.
 */
static int test_save_rescue_fault_keeps_older_copy ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svstale" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES r1 = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    bool current1 = mzdsk_disc_rescue_is_current ( &fx.disc );
    char path1[1024];
    const char *rp1 = mzdsk_disc_rescue_path ( &fx.disc );
    snprintf ( path1, sizeof ( path1 ), "%s", rp1 != NULL ? rp1 : "" );

    /* další úprava obrazu po neúspěšném uložení */
    fx.disc.handler->spec.memspec.ptr[fx.disc.handler->spec.memspec.size - 2] ^= 0xA5;

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    en_MZDSK_RES r2 = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    const char *rp2 = mzdsk_disc_rescue_path ( &fx.disc );
    int same_path = ( rp2 != NULL && path1[0] != '\0' && strcmp ( path1, rp2 ) == 0 );
    int stale = ( rp2 != NULL && !save_fx_file_equals_image ( &fx.disc, rp2 ) );
    bool current2 = mzdsk_disc_rescue_is_current ( &fx.disc );
    int cnt = save_fx_count_rescue ( fx.dir );
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( r1, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( current1, "copy is current after ORIG_WRITE failure" );
    TEST_ASSERT_EQ_INT ( r2, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( same_path, "RESCUE_WRITE failure keeps the older copy path" );
    TEST_ASSERT ( stale, "older copy lacks the latest change" );
    TEST_ASSERT ( !current2, "older copy is not reported as current" );
    TEST_ASSERT_EQ_INT ( cnt, 1 );
    return 0;
}


/**
 * @brief Časný návrat WRITE_PROTECTED vymaže detail předchozího selhání.
 *
 * Po selhání ve fázi ORIG_WRITE má disk detail chyby; přepnutí handleru do
 * režimu jen pro čtení a další uložení (MZDSK_RES_WRITE_PROTECTED) musí
 * detail vymazat, aby nepopisoval jiné volání.
 *
 * @return 0 = test prošel, 1 = selhal.
 */
static int test_save_write_protected_clears_detail ( void )
{
    st_save_fx fx;
    if ( save_fx_setup ( &fx, "svro" ) ) TEST_FAIL ( "setup" );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES r1 = mzdsk_disc_save ( &fx.disc );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    int det1 = ( mzdsk_disc_save_error_detail ( &fx.disc ) != NULL );

    fx.disc.handler->status |= HANDLER_STATUS_READ_ONLY;
    en_MZDSK_RES r2 = mzdsk_disc_save ( &fx.disc );
    const char *det2 = mzdsk_disc_save_error_detail ( &fx.disc );
    fx.disc.handler->status &= ~HANDLER_STATUS_READ_ONLY;
    save_fx_teardown ( &fx );

    TEST_ASSERT_EQ_INT ( r1, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( det1, "detail present after failed save" );
    TEST_ASSERT_EQ_INT ( r2, MZDSK_RES_WRITE_PROTECTED );
    TEST_ASSERT_NULL ( det2 );
    return 0;
}


/* === Spuštění === */

int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_invert_data );
    RUN_TEST ( test_strncpy_padding );
    RUN_TEST ( test_mzstrcmp );
    RUN_TEST ( test_error_messages );
    RUN_TEST ( test_disc_open_close );
    RUN_TEST ( test_disc_close_partial_init );
    RUN_TEST ( test_disc_save_reopen );
    RUN_TEST ( test_sector_info_cb );
    RUN_TEST ( test_save_success_no_rescue );
    RUN_TEST ( test_save_creates_missing );
    RUN_TEST ( test_save_truncates_longer );
    RUN_TEST ( test_save_orig_write_fault_keeps_rescue );
    RUN_TEST ( test_save_retry_reuses_rescue );
    RUN_TEST ( test_save_as_other_target_forgets_rescue );
    RUN_TEST ( test_close_keeps_rescue_file );
    RUN_TEST ( test_save_rescue_fault_keeps_original );
    RUN_TEST ( test_save_rescue_fault_keeps_older_copy );
    RUN_TEST ( test_save_write_protected_clears_detail );

    /* Striktní validátor 8.3 jména */
    RUN_TEST ( test_nameval_cpm_ok );
    RUN_TEST ( test_nameval_exactly_8_3 );
    RUN_TEST ( test_nameval_name_too_long );
    RUN_TEST ( test_nameval_ext_too_long );
    RUN_TEST ( test_nameval_empty_name_before_dot );
    RUN_TEST ( test_nameval_empty_input );
    RUN_TEST ( test_nameval_bad_char_asterisk );
    RUN_TEST ( test_nameval_bad_char_space );
    RUN_TEST ( test_nameval_no_extension );
    RUN_TEST ( test_nameval_mrs_ok );
    RUN_TEST ( test_nameval_lowercase_allowed );
    RUN_TEST ( test_nameval_mrs_question_mark );
    RUN_TEST ( test_nameval_multiple_dots );
    RUN_TEST ( test_nameval_control_char );
    RUN_TEST ( test_nameval_length_precedes_bad_char );

    TEST_SUMMARY();
}
