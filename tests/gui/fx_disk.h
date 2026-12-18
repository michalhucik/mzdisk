/**
 * @file fx_disk.h
 * @brief Sdílený testovací přípravek GUI testů: disk vytvořený v paměti, uložený, otevřený a detekovaný.
 *
 * Přípravek vytvoří DSK obraz formátovací funkcí knihovny mzdsk_tools
 * (případně popisem geometrie dsk_tools), uloží ho do dočasného souboru
 * a otevře paměťovým driverem (mzdsk_disc_open_memory()) jako GUI. Pak
 * spustí auto-detekci FS a ověří, že vyšel očekávaný typ. Testy na
 * refdata/ nezávisí.
 *
 * Všechny funkce jsou `static inline`, aby jednotka, která některou
 * nepoužije, nedostala varování -Wunused-function.
 *
 * Použití (7 testů): test_panel_map.c, test_panel_info.c,
 * test_panel_info_imgui.cpp, test_panel_boot.c, test_panel_boot_imgui.cpp,
 * test_panel_hexdump.c a test_panel_hexdump_imgui.cpp (hlavička musí
 * zůstat přeložitelná i jako C++).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_TESTS_FX_DISK_H
#define MZDISK_TESTS_FX_DISK_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include "test_framework.h"

#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


/** @brief Druh disku testovacího přípravku. */
typedef enum en_FX_KIND {
    FX_CPM_SD = 0,      /**< CP/M SD, 160 stop, 2 strany (detekce MZDSK_FS_CPM). */
    FX_FSMZ,            /**< FSMZ (MZ-BASIC), 80 stop na stranu, 2 strany (detekce MZDSK_FS_FSMZ). */
    FX_MRS,             /**< MRS na geometrii CP/M SD, 160 stop (detekce MZDSK_FS_MRS). */
    FX_MRS_SHORT,       /**< MRS na geometrii CP/M SD, jen 134 stop jako refdata mrs1.dsk (detekce MZDSK_FS_MRS). */
    FX_BOOT_ONLY,       /**< Geometrie CP/M SD s poškozeným adresářem (detekce MZDSK_FS_BOOT_ONLY). */
    FX_NO_FS,           /**< 80 stop x 2 strany, 9 x 512 B, normal, plnicí bajt 0xE5, bez boot stopy (detekce MZDSK_FS_UNKNOWN). */
    FX_PCPM80,          /**< Sharp P-CP/M80: 40 stop x 2 strany, abs. 1 = 16 x 256 B, ostatní 8 x 512 B, prázdný adresář
                             (detekce MZDSK_FS_CPM, formát MZDSK_CPM_FORMAT_PCPM80). */
    FX_PCPM80_10,       /**< Sharp P-CP/M80 10x512 (jako sds400): 40 stop x 2 strany, abs. 1 = 16 x 256 B, ostatní
                             10 x 512 B, strana 0 ID 11-20, strana 1 ID 1-10, výplň 0x1A = invertovaný prázdný adresář
                             (detekce MZDSK_FS_CPM, formát MZDSK_CPM_FORMAT_PCPM80_10). */
} en_FX_KIND;


/**
 * @brief Testovací přípravek: otevřený disk, výsledek detekce a dočasné cesty.
 *
 * @par Invarianty:
 * - Po úspěšném fx_open() je disk otevřený (open == true) a detect odpovídá druhu disku.
 * - path a dir jsou prázdné, dokud je fx_open() nenaplní.
 *
 * @par Ownership:
 * Disk vlastní přípravek; uvolní ho fx_close() (i po neúspěšném fx_open()).
 */
typedef struct st_FX {
    char dir[TEST_TMP_PATH_MAX];    /**< Dočasný adresář testu. */
    char path[512];                 /**< Cesta k DSK obrazu. */
    st_MZDSK_DISC disc;             /**< Otevřený disk (paměťový driver). */
    st_MZDSK_DETECT_RESULT detect;  /**< Výsledek auto-detekce FS. */
    bool open;                      /**< Disk je otevřený (uklidit). */
} st_FX;


/**
 * @brief Vytvoří obraz disku bez FS (FX_NO_FS) popisem geometrie.
 *
 * Jedno pravidlo: všech 160 absolutních stop 9 x 512 B, pořadí sektorů
 * normal, plnicí bajt 0xE5 (jako `mzdsk-create --custom 80 9 512 229`).
 * Stopa 1 není boot stopa FSMZ (16 x 256 B).
 *
 * @param h Paměťový handler (připravený, prázdný).
 * @return EXIT_SUCCESS nebo EXIT_FAILURE (chyba alokace nebo tvorby obrazu).
 */
static inline int fx_create_no_fs ( st_HANDLER *h )
{
    const size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;
    memset ( desc, 0, desc_size );
    desc->tracks = 80;
    desc->sides = 2;
    desc->count_rules = 1;
    dsk_tools_assign_description ( desc, 0, 0, 9, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    const int rc = dsk_tools_create_image ( h, desc );
    free ( desc );
    return rc;
}


/**
 * @brief Vytvoří obraz s geometrií Sharp P-CP/M80 (FX_PCPM80) popisem geometrie.
 *
 * Tři pravidla: abs. stopa 0 = 8 x 512 B, abs. 1 = 16 x 256 B (boot),
 * abs. 2..79 = 8 x 512 B; řazení normal, plnicí bajt 0xE5 (prázdný adresář
 * CP/M na abs. stopě 2).
 *
 * @param h Paměťový handler (připravený, prázdný).
 * @return EXIT_SUCCESS nebo EXIT_FAILURE (chyba alokace nebo tvorby obrazu).
 */
static inline int fx_create_pcpm80 ( st_HANDLER *h )
{
    const size_t desc_size = dsk_tools_compute_description_size ( 3 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;
    memset ( desc, 0, desc_size );
    desc->tracks = 40;
    desc->sides = 2;
    desc->count_rules = 3;
    dsk_tools_assign_description ( desc, 0, 0, 8, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1, 16, DSK_SECTOR_SIZE_256, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 2, 2, 8, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    const int rc = dsk_tools_create_image ( h, desc );
    free ( desc );
    return rc;
}


/**
 * @brief Vytvoří obraz s geometrií Sharp P-CP/M80 10x512 (FX_PCPM80_10) popisem geometrie.
 *
 * Jedno pravidlo na každou z 80 abs. stop (ID sektorů podle strany): abs. 1 =
 * 16 x 256 B (boot, výplň 0xE5), ostatní 10 x 512 B, sudé (strana 0) ID 11-20,
 * liché (strana 1) ID 1-10, výplň 0x1A (po inverzi 0xE5, prázdný adresář).
 *
 * @param h Paměťový handler (připravený, prázdný).
 * @return EXIT_SUCCESS nebo EXIT_FAILURE (chyba alokace nebo tvorby obrazu).
 */
static inline int fx_create_pcpm80_10 ( st_HANDLER *h )
{
    uint8_t map_side0[10];
    uint8_t map_side1[10];
    for ( int i = 0; i < 10; i++ ) {
        map_side0[i] = (uint8_t) ( 11 + i );
        map_side1[i] = (uint8_t) ( 1 + i );
    }
    const size_t desc_size = dsk_tools_compute_description_size ( 80 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;
    memset ( desc, 0, desc_size );
    desc->tracks = 40;
    desc->sides = 2;
    desc->count_rules = 80;
    for ( int t = 0; t < 80; t++ ) {
        if ( t == 1 ) {
            dsk_tools_assign_description ( desc, 1, 1, 16, DSK_SECTOR_SIZE_256, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
        } else {
            dsk_tools_assign_description ( desc, (uint8_t) t, (uint8_t) t, 10, DSK_SECTOR_SIZE_512,
                                           DSK_SEC_ORDER_CUSTOM, ( t & 1 ) ? map_side1 : map_side0, 0x1A );
        }
    }
    const int rc = dsk_tools_create_image ( h, desc );
    free ( desc );
    return rc;
}


/**
 * @brief Vytvoří DSK obraz v paměti a uloží ho do souboru.
 *
 * @param path Cílová cesta.
 * @param kind Druh disku (určuje formátovací funkci a počet stop).
 * @return EXIT_SUCCESS nebo EXIT_FAILURE (formátování nebo zápis souboru selhal).
 * @note Vedlejší efekt: vytvoří nebo přepíše soubor @p path.
 */
static inline int fx_write_image ( const char *path, en_FX_KIND kind )
{
    /* memset místo "= {0}": hlavička se překládá i jako C++ (test_panel_info_imgui.cpp) */
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;

    int rc;
    switch ( kind ) {
        case FX_FSMZ:       rc = mzdsk_tools_format_basic ( &h, 80, 2 ); break;
        case FX_MRS_SHORT:  rc = mzdsk_tools_format_cpm_sd ( &h, 134, 2 ); break;
        case FX_NO_FS:      rc = fx_create_no_fs ( &h ); break;
        case FX_PCPM80:     rc = fx_create_pcpm80 ( &h ); break;
        case FX_PCPM80_10:  rc = fx_create_pcpm80_10 ( &h ); break;
        case FX_CPM_SD:
        case FX_MRS:
        case FX_BOOT_ONLY:
        default:            rc = mzdsk_tools_format_cpm_sd ( &h, 160, 2 ); break;
    }
    if ( rc != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );
    return EXIT_SUCCESS;
}


/**
 * @brief Připraví přípravek: obraz, otevření, u MRS vytvoření FS, u BOOT_ONLY poškození adresáře, detekce.
 *
 * @param fx   Přípravek (vynulovaný).
 * @param kind Druh disku.
 * @return 0 = OK (detekce vrátila typ odpovídající druhu); 1 = chyba
 *         (fx->open říká, co uklidit; volající vždy zavolá fx_close()).
 * @pre fx != NULL a vynulovaný; memory_driver_init() už proběhl.
 * @note Vedlejší efekt: vytvoří dočasný adresář a soubor obrazu.
 */
static inline int fx_open ( st_FX *fx, en_FX_KIND kind )
{
    if ( test_make_tmpdir ( fx->dir, sizeof ( fx->dir ), "gfx" ) == NULL ) return 1;
    snprintf ( fx->path, sizeof ( fx->path ), "%s/m.dsk", fx->dir );
    if ( fx_write_image ( fx->path, kind ) != EXIT_SUCCESS ) return 1;
    if ( mzdsk_disc_open_memory ( &fx->disc, fx->path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK ) return 1;
    fx->open = true;

    if ( kind == FX_MRS || kind == FX_MRS_SHORT ) {
        /* MRS vzniká nad CP/M SD geometrií jako v panel_create.c */
        mzdsk_sector_info_cb_t saved_cb = fx->disc.sector_info_cb;
        void *saved_data = fx->disc.sector_info_cb_data;
        fx->disc.sector_info_cb = fsmrs_sector_info_cb;
        fx->disc.sector_info_cb_data = NULL;
        if ( fsmrs_format_fs ( &fx->disc, 36 ) != MZDSK_RES_OK ) return 1;
        fx->disc.sector_info_cb = saved_cb;
        fx->disc.sector_info_cb_data = saved_data;
    }

    if ( kind == FX_BOOT_ONLY ) {
        /* první položka adresáře CP/M SD (stopa OFF = 4, sektor 1) dostane user 0
           s nesmyslnými extent a rc (> 0x1F, > 0x80): validace adresáře v detekci
           (mzdsk_detect_is_plausible_cpm_entry()) selže a z FS zbude jen boot stopa */
        uint8_t sec[512];
        if ( mzdsk_disc_read_sector_sized ( &fx->disc, 4, 1, sec, sizeof ( sec ) ) != MZDSK_RES_OK ) return 1;
        sec[0] = 0x00;
        sec[12] = 0xFF;
        sec[15] = 0xFF;
        if ( mzdsk_disc_write_sector_sized ( &fx->disc, 4, 1, sec, sizeof ( sec ) ) != MZDSK_RES_OK ) return 1;
    }

    mzdsk_detect_filesystem ( &fx->disc, &fx->detect );
    switch ( kind ) {
        case FX_FSMZ:      return ( fx->detect.type == MZDSK_FS_FSMZ ) ? 0 : 1;
        case FX_BOOT_ONLY: return ( fx->detect.type == MZDSK_FS_BOOT_ONLY ) ? 0 : 1;
        case FX_NO_FS:     return ( fx->detect.type == MZDSK_FS_UNKNOWN ) ? 0 : 1;
        case FX_MRS:
        case FX_MRS_SHORT: return ( fx->detect.type == MZDSK_FS_MRS ) ? 0 : 1;
        case FX_PCPM80:    return ( fx->detect.type == MZDSK_FS_CPM
                                    && fx->detect.cpm_format == MZDSK_CPM_FORMAT_PCPM80 ) ? 0 : 1;
        case FX_PCPM80_10: return ( fx->detect.type == MZDSK_FS_CPM
                                    && fx->detect.cpm_format == MZDSK_CPM_FORMAT_PCPM80_10 ) ? 0 : 1;
        case FX_CPM_SD:
        default:           return ( fx->detect.type == MZDSK_FS_CPM ) ? 0 : 1;
    }
}


/**
 * @brief Uklidí přípravek (zavře disk, smaže soubor a adresář).
 *
 * @param fx Přípravek (i po neúspěšném fx_open()).
 * @post fx->open == false; soubor a adresář jsou smazané (pokud vznikly).
 */
static inline void fx_close ( st_FX *fx )
{
    if ( fx->open ) mzdsk_disc_close ( &fx->disc );
    fx->open = false;
    if ( fx->path[0] ) remove ( fx->path );
    if ( fx->dir[0] ) rmdir ( fx->dir );
}


#endif /* MZDISK_TESTS_FX_DISK_H */
