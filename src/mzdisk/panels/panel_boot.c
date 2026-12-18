/**
 * @file panel_boot.c
 * @brief Logika boot sector panelu - čtení IPLPRO/DINFO a bootstrap management.
 *
 * Čte alokační blok 0 (IPLPRO hlavička) a na FS FSMZ blok 15 (DINFO)
 * a převádí raw data do zobrazitelné formy funkcí panel_boot_read_summary(),
 * kterou sdílí i Info (panel_info.c), takže oba panely ukazují stejný typ
 * bootstrapu (Mini/Bottom/Normal/Over FSMZ, panel_boot_classify()).
 * Konvertuje jména ze Sharp MZ ASCII.
 *
 * Bootstrap management implementuje operace Put/Get/Clear pro bottom
 * bootstrap (všechny FS) i FAREA bootstrap (jen plný FSMZ).
 *
 * Pro CP/M disky doplňuje informace o systémových stopách (reserved
 * tracks s CCP+BDOS+BIOS), které miniboot načítá do paměti.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "panel_boot.h"
#include "i18n.h"
#include "dialogs.h"
#include "panel_dir.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/dsk/dsk_tools.h"


const char *panel_boot_classify ( uint16_t block, uint16_t block_end, bool have_dinfo,
                                  uint16_t dinfo_blocks )
{
    if ( block >= 1 && block_end <= 14 ) return N_( "Mini" );
    if ( block >= 1 && block < 16 && block_end > 14 ) return N_( "Bottom" );
    if ( have_dinfo && block > dinfo_blocks ) return N_( "Over FSMZ" );
    return N_( "Normal" );
}


void panel_boot_read_summary ( st_MZDSK_DISC *disc, en_MZDSK_FS_TYPE fs_type, st_PANEL_BOOT_SUMMARY *out )
{
    if ( !out ) return;
    memset ( out, 0, sizeof ( *out ) );
    if ( !disc ) return;

    /* DINFO (blok 15) jen na FS FSMZ: na Boot only, CP/M a MRS je blok 15 boot stopy
       libovolný obsah a fsmz_read_dinfo() nic nevaliduje (final M1 D5, pravidlo Info) */
    st_FSMZ_DINFO_BLOCK dinfo;
    if ( fs_type == MZDSK_FS_FSMZ && fsmz_read_dinfo ( disc, &dinfo ) == MZDSK_RES_OK ) {
        out->has_dinfo = true;
        out->volume_number = dinfo.volume_number;
        out->farea = dinfo.farea;
        out->dinfo_used = dinfo.used;
        out->dinfo_blocks = dinfo.blocks;
    }

    st_FSMZ_IPLPRO_BLOCK iplpro;
    if ( fsmz_read_iplpro ( disc, &iplpro ) != MZDSK_RES_OK ) return;
    out->readable = true;
    out->ftype = iplpro.ftype;
    if ( fsmz_tool_test_iplpro_header ( &iplpro ) != EXIT_SUCCESS ) return;

    /* hodnoty mají smysl jen u platné hlavičky (u prázdného nebo poškozeného bloku 0 by byly nesmyslné) */
    out->valid = true;
    out->fsize = iplpro.fsize;
    out->fstrt = iplpro.fstrt;
    out->fexec = iplpro.fexec;
    out->block = iplpro.block;
    out->block_count = fsmz_blocks_from_size ( iplpro.fsize );
    out->block_end = ( out->block_count > 0 ) ? (uint16_t) ( iplpro.block + out->block_count - 1 ) : iplpro.block;

    /* jméno: ASCII záložní text a surové bajty Sharp MZ ASCII do 0x0d (nebo jiného řídicího znaku) */
    int k = 0;
    while ( k < FSMZ_IPLFNAME_LENGTH && iplpro.fname[k] != FSMZ_FNAME_TERMINATOR && iplpro.fname[k] >= 0x20 ) {
        out->name[k] = (char) sharpmz_cnv_from ( iplpro.fname[k] );
        out->mz_name[k] = iplpro.fname[k];
        k++;
    }
    out->name[k] = '\0';
    out->mz_name[k] = 0;
    out->mz_name_len = k;

    out->type_msgid = panel_boot_classify ( out->block, out->block_end, out->has_dinfo, out->dinfo_blocks );
}


/**
 * @brief Naplní informace o systémových stopách pro CP/M disky.
 *
 * CP/M disk má DPB.off rezervovaných absolutních stop. Jedna z nich
 * (abs. stopa 1) je FSMZ boot track (16x256B) s minibootem. Ostatní
 * rezervované stopy obsahují CP/M systém (CCP+BDOS+BIOS), který
 * miniboot načítá do paměti Z80.
 *
 * Funkce spočítá počet systémových stop, jejich celkovou velikost
 * a vytvoří textový popis rozsahu absolutních stop.
 *
 * Při OFF < 2 karta není. Týká se Sharp P-CP/M80 (OFF 1): jediná rezervovaná
 * stopa je abs. 0 (logická 0) a na všech čtyřech známých disketách (D18, D23,
 * D34, PCPM80 z `refdata/dsk/exotics/`, ověřeno 2026-12-14 čtením) je vyplněná
 * E5h až na jeden bajt, CCP + BDOS + BIOS na ní tedy není; systém nese
 * nejspíš soubor PCPM.SYS (hypotéza). Boot stopa P-CP/M80 (abs. 1) je
 * poslední logická stopa za DSM, ne součást OFF.
 *
 * @param data   Datový model boot panelu (výstup).
 * @param disc   Otevřený diskový obraz.
 * @param detect Výsledek auto-detekce (obsahuje cpm_dpb).
 *
 * @pre data != NULL, detect->type == MZDSK_FS_CPM
 * @post Při OFF >= 2 data->has_system_tracks == true, jinak beze změny (false).
 */
static void load_system_tracks ( st_PANEL_BOOT_DATA *data,
                                 st_MZDSK_DISC *disc,
                                 st_MZDSK_DETECT_RESULT *detect )
{
    uint16_t off = detect->cpm_dpb.off;
    if ( off < 2 ) return; /* minimálně boot track + 1 systémová stopa */

    data->has_system_tracks = true;
    data->system_tracks_off = off;
    data->system_tracks_count = off - 1; /* bez boot tracku */

    /* velikost jedné datové stopy z DPB: spt * 128B (logické sektory) */
    uint32_t data_track_bytes = (uint32_t) detect->cpm_dpb.spt * MZDSK_CPM_RECORD_SIZE;
    data->system_tracks_size = (uint32_t) data->system_tracks_count * data_track_bytes;

    /* textový popis rozsahu absolutních stop (boot track=1 vynechat) */
    /* abs stopa 0 je vždy systémová, abs stopa 1 je boot, abs stopy 2..off-1 systémové */
    if ( off == 2 ) {
        /* jen abs stopa 0 */
        snprintf ( data->system_tracks_range, sizeof ( data->system_tracks_range ), "0" );
    } else if ( off == 3 ) {
        snprintf ( data->system_tracks_range, sizeof ( data->system_tracks_range ), "0, 2" );
    } else {
        snprintf ( data->system_tracks_range, sizeof ( data->system_tracks_range ),
                   "0, 2-%d", off - 1 );
    }

    (void) disc;
}


/**
 * @brief Vypočítá maximální počet bloků pro bottom bootstrap.
 *
 * Na plném FSMZ v režimu Mini (preserve): 14 bloků (1-14, před DINFO).
 * Na plném FSMZ v režimu free (!preserve): celkový počet FSMZ bloků - 1.
 * Na ostatních discích: 15 bloků (1-15, celá boot stopa bez IPLPRO).
 *
 * @param data Datový model s informací o FS typu a ui.preserve_fsmz.
 * @param disc Otevřený disk (pro zjištění celkového počtu FSMZ bloků).
 * @post data->max_bottom_blocks přepočítané.
 */
static void calc_max_bottom_blocks ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc )
{
    if ( data->is_full_fsmz ) {
        if ( data->ui.preserve_fsmz ) {
            /* Mini režim: bloky 1-14, DINFO na 15, dir od 16 */
            data->max_bottom_blocks = FSMZ_SECTORS_ON_TRACK - 2;
        } else {
            /* Volný režim: celý disk kromě IPLPRO bloku */
            uint16_t total = 0;
            if ( disc->tracks_rules ) {
                total = disc->tracks_rules->total_tracks * FSMZ_SECTORS_ON_TRACK;
            }
            data->max_bottom_blocks = ( total > 1 ) ? ( total - 1 ) : 0;
        }
    } else {
        /* Non-FSMZ: boot track má 16 sektorů, blok 0 = IPLPRO */
        data->max_bottom_blocks = FSMZ_SECTORS_ON_TRACK - 1;
    }
}


void panel_boot_load ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    /* stav ovládání (zaškrtávátko, otevřené modály a jejich vstup) přežije přenačtení:
       přepočet pohledů po zápisu jinde nesmí zavřít modál ani zahodit vstup (concern úkolu 1, D5) */
    const st_PANEL_BOOT_UI ui = data->ui;

    memset ( data, 0, sizeof ( *data ) );
    data->ui = ui;

    /* výchozí hodnoty jen při prvním načtení: odškrtnuté zaškrtávátko se pak nepřepisuje */
    if ( !data->ui.initialized ) {
        data->ui.preserve_fsmz = true;
        data->ui.initialized = true;
    }

    /* kontrola, zda disk má boot track */
    if ( !disc->tracks_rules || disc->tracks_rules->mzboot_track != 1 ) {
        return;
    }

    data->is_loaded = true;
    data->fs_type = detect->type;
    data->is_full_fsmz = ( disc->format == DSK_TOOLS_IDENTFORMAT_MZBASIC );

    /* IPLPRO (blok 0) a DINFO (blok 15, jen FS FSMZ) stejným čtením jako Info (final M1 D5) */
    st_PANEL_BOOT_SUMMARY sum;
    panel_boot_read_summary ( disc, detect->type, &sum );

    data->has_dinfo = sum.has_dinfo;
    data->volume_number = sum.volume_number;
    data->farea = sum.farea;
    data->dinfo_used = sum.dinfo_used;
    data->dinfo_blocks = sum.dinfo_blocks;

    data->has_iplpro = sum.readable;
    data->iplpro_valid = sum.valid;
    data->ftype = sum.ftype;
    if ( sum.valid ) {
        data->fsize = sum.fsize;
        data->fstrt = sum.fstrt;
        data->fexec = sum.fexec;
        data->block = sum.block;
        data->block_count = sum.block_count;
        data->block_end = sum.block_end;
        memcpy ( data->name, sum.name, sizeof ( data->name ) );
        memcpy ( data->mz_name, sum.mz_name, sizeof ( data->mz_name ) );
        data->mz_name_len = sum.mz_name_len;
        data->boot_type_msgid = sum.type_msgid;
    }

    /* maximální počet bloků pro bottom bootstrap */
    calc_max_bottom_blocks ( data, disc );

    /* systémové stopy (CP/M) */
    if ( detect->type == MZDSK_FS_CPM ) {
        load_system_tracks ( data, disc, detect );
    }
}


/* =========================================================================
 * Bootstrap management - operace
 * ========================================================================= */


/**
 * @brief Načte MZF soubor do paměti a přečte hlavičku a tělo.
 *
 * @param mzf_path Cesta k MZF souboru.
 * @param[out] hdr Výstupní MZF hlavička.
 * @param[out] body Výstupní buffer pro tělo (min MZF_MAX_BODY_SIZE bajtů).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
static en_MZDSK_RES load_mzf_file ( const char *mzf_path, st_MZF_HEADER *hdr, uint8_t *body )
{
    st_HANDLER *handler = generic_driver_open_memory_from_file ( NULL, &g_memory_driver_realloc, mzf_path );
    if ( !handler ) {
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    generic_driver_set_handler_readonly_status ( handler, 1 );

    if ( EXIT_SUCCESS != mzf_read_header ( handler, hdr ) ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    if ( EXIT_SUCCESS != mzf_read_body ( handler, body, hdr->fsize ) ) {
        generic_driver_close ( handler );
        free ( handler );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    generic_driver_close ( handler );
    free ( handler );
    return MZDSK_RES_OK;
}


/**
 * @brief Vytvoří IPLPRO hlavičku z MZF hlavičky.
 *
 * Naplní standardní IPLPRO pole: ftype=0x03, klíčové slovo "IPLPRO",
 * jméno, velikost, adresy a komentář z MZF hlavičky.
 *
 * @param[out] iplpro Výstupní IPLPRO blok.
 * @param hdr Vstupní MZF hlavička.
 * @param start_block Počáteční alokační blok těla bootstrapu.
 */
static void build_iplpro_from_mzf ( st_FSMZ_IPLPRO_BLOCK *iplpro,
                                     const st_MZF_HEADER *hdr,
                                     uint16_t start_block )
{
    memset ( iplpro, 0, sizeof ( *iplpro ) );
    iplpro->ftype = 0x03;
    memcpy ( &iplpro->iplpro, "IPLPRO", 6 );
    iplpro->fsize = hdr->fsize;
    iplpro->fstrt = hdr->fstrt;
    iplpro->fexec = hdr->fexec;
    iplpro->block = start_block;

    memset ( iplpro->fname, FSMZ_FNAME_TERMINATOR, FSMZ_IPLFNAME_LENGTH );
    memcpy ( iplpro->fname, MZF_UINT8_FNAME ( hdr->fname ), FSMZ_IPLFNAME_LENGTH - 1 );

    memset ( iplpro->cmnt, 0x00, FSMZ_IPLCMNT_LENGTH );
    memcpy ( iplpro->cmnt, hdr->cmnt, MZF_CMNT_LENGTH );
}


en_MZDSK_RES panel_boot_get_bootstrap ( st_MZDSK_DISC *disc, const char *mzf_path )
{
    st_FSMZ_IPLPRO_BLOCK iplpro;
    en_MZDSK_RES err;

    err = fsmz_read_iplpro ( disc, &iplpro );
    if ( err ) return err;

    if ( EXIT_SUCCESS != fsmz_tool_test_iplpro_header ( &iplpro ) ) {
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* vytvořit MZF hlavičku z IPLPRO */
    st_MZF_HEADER *mzfhdr = mzf_tools_create_mzfhdr (
        iplpro.ftype, iplpro.fsize, iplpro.fstrt, iplpro.fexec,
        (uint8_t *) &iplpro.fname, FSMZ_IPLFNAME_LENGTH - 1,
        (uint8_t *) &iplpro.cmnt
    );
    if ( !mzfhdr ) return MZDSK_RES_UNKNOWN_ERROR;

    /* vytvořit MZF v paměti. Startovací velikost 1 + swelling_enabled,
       aby realloc driver mohl buffer zvětšovat při zápisu hlavičky a těla
       - analogie s panel_fsmz.c a CLI (src/tools/mzdsk-fsmz). Bez toho
       selhává i samotné mzf_write_header, což ústí v chybu exportu
       i tam, kde je zdroj (IPLPRO) platný, např. CP/M boot sektor
       s validní IPLPRO-like hlavičkou. */
    st_HANDLER *handler = generic_driver_open_memory ( NULL, &g_memory_driver_realloc, 1 );
    if ( !handler ) {
        free ( mzfhdr );
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    handler->spec.memspec.swelling_enabled = 1;

    if ( EXIT_SUCCESS != mzf_write_header ( handler, mzfhdr ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* Načíst tělo z bloků. Alokace 64 KB na heap místo stacku
     * (audit H-24: na MSYS2/Windows 1 MB default stack). */
    uint8_t *body = malloc ( MZF_MAX_BODY_SIZE );
    if ( !body ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    err = fsmz_read_blocks ( disc, iplpro.block, iplpro.fsize, body );
    if ( err ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        free ( body );
        return err;
    }

    if ( EXIT_SUCCESS != mzf_write_body ( handler, body, iplpro.fsize ) ) {
        generic_driver_close ( handler );
        free ( handler );
        free ( mzfhdr );
        free ( body );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* uložit do souboru */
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


/**
 * @brief Jádro Put Bottom: ověří prázdnou hlavičku, načte MZF, zkontroluje velikost a zapíše tělo a IPLPRO.
 *
 * Chyby validace (existující hlavička, nečitelný MZF, příliš velký
 * bootstrap) zapíše jako přeložený text do @p why; chyby knihovny při
 * čtení a zápisu disku nechá @p why prázdné (volající použije důvod
 * z návratového kódu).
 *
 * @param data     Model (ui.preserve_fsmz; max_bottom_blocks se přepočítá).
 * @param disc     Otevřený disk.
 * @param mzf_path Zdrojový MZF.
 * @param why      Výstup textu důvodu; NULL = nezapisovat.
 * @param why_size Velikost @p why.
 * @param touched  Výstup: nastaví true těsně před prvním zápisem na disk (zápis
 *                 mohl proběhnout i při pozdější chybě); jinak ho nemění. NULL = nehlásit.
 * @return MZDSK_RES_OK; MZDSK_RES_FORMAT_ERROR (existující hlavička),
 *         MZDSK_RES_NO_SPACE (příliš velký), MZDSK_RES_UNKNOWN_ERROR
 *         (MZF nečitelný nebo chyba alokace), jinak kód knihovny.
 * @post Při chybě validace se disk nezměnil; při úspěchu je why prázdné.
 */
static en_MZDSK_RES put_bottom_core ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc, const char *mzf_path,
                                      char *why, size_t why_size, bool *touched )
{
    if ( why && why_size > 0 ) why[0] = '\0';

    st_MZF_HEADER mzfhdr;
    /* Heap místo stacku: 64 KB na stacku bylo na MSYS2/Windows na hraně
     * limit 1 MB default stacku, zejména v GUI threadech. Audit H-24. */
    uint8_t *body = malloc ( MZF_MAX_BODY_SIZE );
    if ( !body ) return MZDSK_RES_UNKNOWN_ERROR;
    en_MZDSK_RES err;

    /* ověřit, že IPLPRO je prázdný */
    st_FSMZ_IPLPRO_BLOCK iplpro_check;
    err = fsmz_read_iplpro ( disc, &iplpro_check );
    if ( err ) { free ( body ); return err; }

    if ( EXIT_SUCCESS == fsmz_tool_test_iplpro_header ( &iplpro_check ) ) {
        if ( why ) snprintf ( why, why_size, "%s", _ ( "Existing IPLPRO header found. Clear bootstrap first." ) );
        free ( body );
        return MZDSK_RES_FORMAT_ERROR;
    }

    /* načíst MZF */
    err = load_mzf_file ( mzf_path, &mzfhdr, body );
    if ( err ) {
        if ( why ) snprintf ( why, why_size, "%s", _ ( "Cannot read MZF file." ) );
        free ( body );
        return err;
    }

    /* zkontrolovat velikost */
    uint16_t count_blocks = fsmz_blocks_from_size ( mzfhdr.fsize );
    calc_max_bottom_blocks ( data, disc );

    if ( count_blocks > data->max_bottom_blocks ) {
        if ( why ) {
            snprintf ( why, why_size, _ ( "Bootstrap too large: needs %d blocks, max %d available." ),
                       count_blocks, data->max_bottom_blocks );
        }
        free ( body );
        return MZDSK_RES_NO_SPACE;
    }

    /* zapsat tělo od bloku 1 */
    if ( touched ) *touched = true;
    err = fsmz_write_blocks ( disc, 1, mzfhdr.fsize, body );
    if ( err ) { free ( body ); return err; }

    /* zapsat IPLPRO hlavičku */
    st_FSMZ_IPLPRO_BLOCK iplpro;
    build_iplpro_from_mzf ( &iplpro, &mzfhdr, 1 );

    err = fs_mz_write_iplpro ( disc, &iplpro );
    free ( body );
    return err ? err : MZDSK_RES_OK;
}


en_MZDSK_RES panel_boot_put_bottom ( st_PANEL_BOOT_DATA *data,
                                      st_MZDSK_DISC *disc,
                                      const char *mzf_path )
{
    return put_bottom_core ( data, disc, mzf_path, NULL, 0, NULL );
}


/**
 * @brief Společná příprava Put Normal a Put Over: plný FSMZ, prázdná hlavička, načtení MZF.
 *
 * @param disc     Otevřený disk.
 * @param mzf_path Zdrojový MZF.
 * @param hdr      Výstup hlavičky MZF.
 * @param body     Výstup těla (MZF_MAX_BODY_SIZE bajtů).
 * @param why      Výstup přeloženého textu důvodu chyby validace; NULL = nezapisovat.
 * @param why_size Velikost @p why.
 * @return MZDSK_RES_OK; MZDSK_RES_UNKNOWN_ERROR (disk není plný FSMZ nebo MZF
 *         nečitelný), MZDSK_RES_FORMAT_ERROR (existující hlavička), jinak kód čtení disku.
 * @post Disk se nemění.
 */
static en_MZDSK_RES put_fsmz_prepare ( st_MZDSK_DISC *disc, const char *mzf_path, st_MZF_HEADER *hdr, uint8_t *body,
                                       char *why, size_t why_size )
{
    if ( disc->format != DSK_TOOLS_IDENTFORMAT_MZBASIC ) {
        if ( why ) snprintf ( why, why_size, "%s", _ ( "Needs a full FSMZ disk." ) );
        return MZDSK_RES_UNKNOWN_ERROR;
    }

    /* ověřit, že IPLPRO je prázdný */
    st_FSMZ_IPLPRO_BLOCK iplpro_check;
    en_MZDSK_RES err = fsmz_read_iplpro ( disc, &iplpro_check );
    if ( err ) return err;

    if ( EXIT_SUCCESS == fsmz_tool_test_iplpro_header ( &iplpro_check ) ) {
        if ( why ) snprintf ( why, why_size, "%s", _ ( "Existing IPLPRO header found. Clear bootstrap first." ) );
        return MZDSK_RES_FORMAT_ERROR;
    }

    /* načíst MZF */
    err = load_mzf_file ( mzf_path, hdr, body );
    if ( err && why ) snprintf ( why, why_size, "%s", _ ( "Cannot read MZF file." ) );
    return err;
}


/**
 * @brief Jádro Put Normal: bootstrap do volného místa FAREA, bitmapa DINFO a volume master.
 *
 * @param disc     Otevřený disk.
 * @param mzf_path Zdrojový MZF.
 * @param why      Výstup textu důvodu chyby validace (put_fsmz_prepare()); NULL = nezapisovat.
 * @param why_size Velikost @p why.
 * @param touched  Výstup: true těsně před prvním zápisem na disk; jinak beze změny. NULL = nehlásit.
 * @return MZDSK_RES_OK, nebo kód chyby (nedostatek místa z fsmz_check_free_blocks()).
 */
static en_MZDSK_RES put_normal_core ( st_MZDSK_DISC *disc, const char *mzf_path, char *why, size_t why_size,
                                      bool *touched )
{
    if ( why && why_size > 0 ) why[0] = '\0';

    st_MZF_HEADER mzfhdr;
    /* Heap místo stacku - viz komentář v put_bottom_core. Audit H-24. */
    uint8_t *body = malloc ( MZF_MAX_BODY_SIZE );
    if ( !body ) return MZDSK_RES_UNKNOWN_ERROR;

    en_MZDSK_RES err = put_fsmz_prepare ( disc, mzf_path, &mzfhdr, body, why, why_size );
    if ( err ) { free ( body ); return err; }

    /* najít volné místo v FAREA */
    uint16_t count_blocks = fsmz_blocks_from_size ( mzfhdr.fsize );
    uint16_t start_block;

    err = fsmz_check_free_blocks ( disc, count_blocks, &start_block );
    if ( err ) { free ( body ); return err; }

    /* zapsat tělo */
    if ( touched ) *touched = true;
    err = fsmz_write_blocks ( disc, start_block, mzfhdr.fsize, body );
    free ( body );
    if ( err ) return err;

    /* zapsat IPLPRO hlavičku */
    st_FSMZ_IPLPRO_BLOCK iplpro;
    build_iplpro_from_mzf ( &iplpro, &mzfhdr, start_block );

    err = fs_mz_write_iplpro ( disc, &iplpro );
    if ( err ) return err;

    /* aktualizovat DINFO bitmapu a volume */
    err = fsmz_update_dinfo_farea_bitmap ( disc, FSMZ_DINFO_BITMAP_SET, start_block, count_blocks );
    if ( err ) return err;

    err = fsmz_update_dinfo_volume_number ( disc, FSMZ_DINFO_MASTER );
    if ( err ) return err;

    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_boot_put_normal ( st_MZDSK_DISC *disc, const char *mzf_path )
{
    return put_normal_core ( disc, mzf_path, NULL, 0, NULL );
}


/**
 * @brief Jádro Put Over: bootstrap za oblast pokrytou bitmapou DINFO (blok 8 * velikost bitmapy + farea).
 *
 * @param disc     Otevřený disk.
 * @param mzf_path Zdrojový MZF.
 * @param why      Výstup textu důvodu chyby validace (put_fsmz_prepare()); NULL = nezapisovat.
 * @param why_size Velikost @p why.
 * @param touched  Výstup: true těsně před prvním zápisem na disk; jinak beze změny. NULL = nehlásit.
 * @return MZDSK_RES_OK, nebo kód chyby.
 */
static en_MZDSK_RES put_over_core ( st_MZDSK_DISC *disc, const char *mzf_path, char *why, size_t why_size,
                                    bool *touched )
{
    if ( why && why_size > 0 ) why[0] = '\0';

    st_MZF_HEADER mzfhdr;
    /* Heap místo stacku - viz komentář v put_bottom_core. Audit H-24. */
    uint8_t *body = malloc ( MZF_MAX_BODY_SIZE );
    if ( !body ) return MZDSK_RES_UNKNOWN_ERROR;

    en_MZDSK_RES err = put_fsmz_prepare ( disc, mzf_path, &mzfhdr, body, why, why_size );
    if ( err ) { free ( body ); return err; }

    /* pozice: za oblastí pokrytou DINFO bitmapou */
    st_FSMZ_DINFO_BLOCK dinfo;
    err = fsmz_read_dinfo ( disc, &dinfo );
    if ( err ) { free ( body ); return err; }

    uint16_t start_block = ( FSMZ_FAREA_BITMAP_SIZE * 8 ) + dinfo.farea;

    /* zapsat tělo */
    if ( touched ) *touched = true;
    err = fsmz_write_blocks ( disc, start_block, mzfhdr.fsize, body );
    free ( body );
    if ( err ) return err;

    /* zapsat IPLPRO hlavičku */
    st_FSMZ_IPLPRO_BLOCK iplpro;
    build_iplpro_from_mzf ( &iplpro, &mzfhdr, start_block );

    err = fs_mz_write_iplpro ( disc, &iplpro );
    if ( err ) return err;

    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_boot_put_over ( st_MZDSK_DISC *disc, const char *mzf_path )
{
    return put_over_core ( disc, mzf_path, NULL, 0, NULL );
}



/**
 * @brief Jádro Clear: na plném FSMZ uvolní bloky bootstrapu v bitmapě a nastaví slave, pak vyčistí IPLPRO.
 *
 * @param disc    Otevřený disk.
 * @param touched Výstup: true těsně před prvním zápisem na disk; jinak beze změny. NULL = nehlásit.
 * @return MZDSK_RES_OK, nebo kód chyby zápisu (předchozí zápisy se nevracejí).
 */
static en_MZDSK_RES clear_core ( st_MZDSK_DISC *disc, bool *touched )
{
    en_MZDSK_RES err;

    /* na plném FSMZ: uvolnit bloky v DINFO bitmapě */
    if ( disc->format == DSK_TOOLS_IDENTFORMAT_MZBASIC ) {
        st_FSMZ_IPLPRO_BLOCK iplpro;
        err = fsmz_read_iplpro ( disc, &iplpro );
        if ( err == MZDSK_RES_OK && EXIT_SUCCESS == fsmz_tool_test_iplpro_header ( &iplpro ) ) {
            uint16_t count_blocks = fsmz_blocks_from_size ( iplpro.fsize );

            /* uvolnit v bitmapě jen pokud bootstrap je v FAREA oblasti */
            if ( iplpro.block >= FSMZ_DEFAULT_FAREA_BLOCK ) {
                if ( touched ) *touched = true;
                err = fsmz_update_dinfo_farea_bitmap ( disc, FSMZ_DINFO_BITMAP_RESET, iplpro.block, count_blocks );
                if ( err ) return err;
            }

            /* nastavit disk jako slave (nebootovatelný) */
            if ( touched ) *touched = true;
            err = fsmz_update_dinfo_volume_number ( disc, FSMZ_DINFO_SLAVE );
            if ( err ) return err;
        }
    }

    /* vyčistit IPLPRO blok */
    st_FSMZ_IPLPRO_BLOCK empty;
    memset ( &empty, 0x00, sizeof ( empty ) );
    if ( touched ) *touched = true;
    return fs_mz_write_iplpro ( disc, &empty );
}


en_MZDSK_RES panel_boot_clear ( st_MZDSK_DISC *disc )
{
    return clear_core ( disc, NULL );
}


en_MZDSK_RES panel_boot_rename ( st_MZDSK_DISC *disc, const char *new_ascii_name )
{
    if ( disc == NULL || new_ascii_name == NULL ) return MZDSK_RES_INVALID_PARAM;

    uint8_t mz_fname[FSMZ_IPLFNAME_LENGTH];
    /* is_iplpro_fname=1 -> kratší délka (13 B) s terminátorem 0x0d */
    fsmz_tool_convert_ascii_to_mzfname ( mz_fname, (char *) new_ascii_name, 1 );

    return fsmz_set_iplpro_header ( disc, mz_fname, NULL, NULL, NULL );
}


en_MZDSK_RES panel_boot_set_header ( st_MZDSK_DISC *disc, uint16_t fstrt, uint16_t fexec )
{
    if ( disc == NULL ) return MZDSK_RES_INVALID_PARAM;

    return fsmz_set_iplpro_header ( disc, NULL, &fstrt, &fexec, NULL );
}


/* =========================================================================
 * Operace panelu, důvody zákazu, stav ovládání a popisky karet (dávka D5)
 * ========================================================================= */


void panel_boot_set_preserve ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, bool preserve )
{
    if ( !d || !disc ) return;
    d->ui.preserve_fsmz = preserve;
    calc_max_bottom_blocks ( d, disc );
}


const char *panel_boot_op_disabled_reason ( const st_PANEL_BOOT_DATA *d, en_PANEL_BOOT_OP op, bool busy )
{
    if ( busy ) return PANEL_DIR_BUSY_ACTION_TIP;
    if ( !d || !d->is_loaded ) return N_ ( "No boot sector data available." );

    const bool valid = d->has_iplpro && d->iplpro_valid;

    switch ( op ) {
        case PANEL_BOOT_OP_PUT_NORMAL:
        case PANEL_BOOT_OP_PUT_OVER:
            /* trvalý důvod má přednost: ani po Clear by Normal a Over nešly */
            if ( !d->is_full_fsmz ) return N_ ( "Needs a full FSMZ disk." );
            /* fall through */
        case PANEL_BOOT_OP_PUT_BOTTOM:
            if ( !d->has_iplpro ) return N_ ( "IPLPRO header not readable." );
            if ( valid ) return N_ ( "Clear the current bootstrap first." );
            return NULL;

        case PANEL_BOOT_OP_GET:
        case PANEL_BOOT_OP_CLEAR:
        case PANEL_BOOT_OP_RENAME:
        case PANEL_BOOT_OP_SET:
            return valid ? NULL : N_ ( "No valid bootstrap." );

        default:
            return N_ ( "No valid bootstrap." );
    }
}


/**
 * @brief Titulek chybového modálu operace (nepřeložený msgid se statickou životností).
 * @param op Operace.
 * @return msgid N_(); nikdy NULL.
 */
static const char *op_error_title ( en_PANEL_BOOT_OP op )
{
    switch ( op ) {
        case PANEL_BOOT_OP_GET:        return N_ ( "Get bootstrap failed" );
        case PANEL_BOOT_OP_PUT_BOTTOM:
        case PANEL_BOOT_OP_PUT_NORMAL:
        case PANEL_BOOT_OP_PUT_OVER:   return N_ ( "Put bootstrap failed" );
        case PANEL_BOOT_OP_CLEAR:      return N_ ( "Clear bootstrap failed" );
        case PANEL_BOOT_OP_RENAME:     return N_ ( "Rename bootstrap failed" );
        case PANEL_BOOT_OP_SET:
        default:                       return N_ ( "Set header failed" );
    }
}


/**
 * @brief Rename a Set: ověří čitelnost bloku 0 (bez zápisu), pak přepíše hlavičku.
 *
 * fsmz_set_iplpro_header() blok 0 přečte a zapíše; předčtení odliší chybu
 * čtení (disk nezměněný) od chyby po začátku zápisu.
 *
 * @param d       Model (ui.rename_buf nebo ui.set_*).
 * @param disc    Otevřený disk.
 * @param op      PANEL_BOOT_OP_RENAME nebo PANEL_BOOT_OP_SET.
 * @param touched Výstup: true těsně před zápisem; jinak beze změny.
 * @return MZDSK_RES_OK; jinak kód chyby čtení nebo zápisu.
 */
static en_MZDSK_RES header_core ( const st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, en_PANEL_BOOT_OP op,
                                  bool *touched )
{
    st_FSMZ_IPLPRO_BLOCK chk;
    const en_MZDSK_RES rd = fsmz_read_iplpro ( disc, &chk );
    if ( rd != MZDSK_RES_OK ) return rd;

    *touched = true;
    if ( op == PANEL_BOOT_OP_RENAME ) return panel_boot_rename ( disc, d->ui.rename_buf );
    return panel_boot_set_header ( disc, d->ui.set_fstrt, d->ui.set_fexec );
}


en_MZDSK_RES panel_boot_run ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                              en_PANEL_BOOT_OP op, const char *path, st_MZDISK_ERROR_DIALOG *err )
{
    return panel_boot_run_ex ( d, disc, detect, op, path, err, NULL );
}


en_MZDSK_RES panel_boot_run_ex ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                 en_PANEL_BOOT_OP op, const char *path, st_MZDISK_ERROR_DIALOG *err,
                                 bool *disk_written )
{
    if ( disk_written ) *disk_written = false;
    const char *title = op_error_title ( op );
    const bool uses_path = ( op == PANEL_BOOT_OP_GET || op == PANEL_BOOT_OP_PUT_BOTTOM
                             || op == PANEL_BOOT_OP_PUT_NORMAL || op == PANEL_BOOT_OP_PUT_OVER );
    const char *file = uses_path ? path : NULL;

    if ( !d || !disc || !detect || ( uses_path && ( !path || !*path ) ) ) {
        mzdisk_dlg_error_set_res ( err, title, file, MZDSK_RES_INVALID_PARAM, NULL );
        return MZDSK_RES_INVALID_PARAM;
    }

    /* zakázaná operace (stav modelu se mohl změnit mezi kliknutím a potvrzením) */
    const char *reason = panel_boot_op_disabled_reason ( d, op, false );
    if ( reason ) {
        mzdisk_dlg_error_set_text ( err, title, file, _ ( reason ), NULL );
        return MZDSK_RES_INVALID_PARAM;
    }

    char why[256] = "";
    bool touched = false;
    en_MZDSK_RES res;
    switch ( op ) {
        case PANEL_BOOT_OP_GET:
            res = panel_boot_get_bootstrap ( disc, path );
            break;
        case PANEL_BOOT_OP_PUT_BOTTOM:
            res = put_bottom_core ( d, disc, path, why, sizeof ( why ), &touched );
            break;
        case PANEL_BOOT_OP_PUT_NORMAL:
            res = put_normal_core ( disc, path, why, sizeof ( why ), &touched );
            break;
        case PANEL_BOOT_OP_PUT_OVER:
            res = put_over_core ( disc, path, why, sizeof ( why ), &touched );
            break;
        case PANEL_BOOT_OP_CLEAR:
            res = clear_core ( disc, &touched );
            break;
        case PANEL_BOOT_OP_RENAME:
        case PANEL_BOOT_OP_SET:
            res = header_core ( d, disc, op, &touched );
            break;
        default:
            res = MZDSK_RES_INVALID_PARAM;
            break;
    }

    if ( disk_written ) *disk_written = touched;

    if ( res != MZDSK_RES_OK ) {
        if ( why[0] ) {
            mzdisk_dlg_error_set_text ( err, title, file, why, NULL );
        } else {
            mzdisk_dlg_error_set_res ( err, title, file, res, NULL );
        }
    }

    /* po zápisu (i neúspěšném: částečný zápis při chybě I/O) karty ukážou stav disku */
    if ( touched ) panel_boot_load ( d, disc, detect );
    return res;
}


en_MZDSK_RES panel_boot_get_checked ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                      en_MZDISK_TARGET target, const char *path, st_MZDISK_ERROR_DIALOG *err )
{
    if ( target != MZDISK_TARGET_OK ) {
        mzdisk_dlg_error_set_reason ( err, op_error_title ( PANEL_BOOT_OP_GET ), path,
                                      mzdisk_dlg_target_reason ( target ), N_ ( "Choose another file name." ) );
        return MZDSK_RES_INVALID_PARAM;
    }
    return panel_boot_run ( d, disc, detect, PANEL_BOOT_OP_GET, path, err );
}


void panel_boot_begin_rename ( st_PANEL_BOOT_DATA *d )
{
    if ( !d ) return;
    snprintf ( d->ui.rename_buf, sizeof ( d->ui.rename_buf ), "%s", d->name );
    d->ui.show_rename = true;
}


void panel_boot_begin_set ( st_PANEL_BOOT_DATA *d )
{
    if ( !d ) return;
    d->ui.set_fstrt = d->fstrt;
    d->ui.set_fexec = d->fexec;
    d->ui.show_set = true;
}


void panel_boot_begin_get ( st_PANEL_BOOT_DATA *d )
{
    if ( !d ) return;
    snprintf ( d->ui.suggested_name, sizeof ( d->ui.suggested_name ), "%s.mzf",
               d->name[0] ? d->name : "bootstrap" );
}


int panel_boot_card_labels ( const st_PANEL_BOOT_DATA *d, const char **out, int max )
{
    if ( !d || !d->is_loaded || !out || max <= 0 ) return 0;

    static const char *const iplpro[] = {
        N_ ( "Name" ), N_ ( "Name encoding" ), N_ ( "File type" ), N_ ( "Size" ), N_ ( "Start address" ),
        N_ ( "Exec address" ), N_ ( "Start block" ), N_ ( "Block count" ), N_ ( "Block range" ),
        N_ ( "Bootstrap type" )
    };
    static const char *const dinfo[] = {
        N_ ( "Volume" ), N_ ( "File area start" ), N_ ( "Used blocks" ), N_ ( "Last block" )
    };
    static const char *const systracks[] = {
        N_ ( "Reserved tracks" ), N_ ( "System tracks" ), N_ ( "Abs. track range" ), N_ ( "Total size" ),
        N_ ( "Content" )
    };

    int n = 0;
    for ( size_t i = 0; i < sizeof ( iplpro ) / sizeof ( iplpro[0] ) && n < max; i++ ) out[n++] = iplpro[i];
    if ( d->fs_type == MZDSK_FS_FSMZ ) {
        for ( size_t i = 0; i < sizeof ( dinfo ) / sizeof ( dinfo[0] ) && n < max; i++ ) out[n++] = dinfo[i];
    }
    if ( d->has_system_tracks ) {
        for ( size_t i = 0; i < sizeof ( systracks ) / sizeof ( systracks[0] ) && n < max; i++ ) {
            out[n++] = systracks[i];
        }
    }
    if ( n < max ) out[n++] = N_ ( "Max bottom blocks" );
    return n;
}


st_PANEL_BOOT_TB_PLAN panel_boot_toolbar_plan ( float avail_w, const st_PANEL_BOOT_TB_WIDTHS *w )
{
    st_PANEL_BOOT_TB_PLAN p;
    memset ( &p, 0, sizeof ( p ) );
    if ( !w ) return p;

    /* kroky v pořadí zadání: Set, Rename, Get a Put; při zalomení Get a Put první řádek, zbytek druhý */
    const float saving[3] = { w->save_set, w->save_rename, w->save_get_put };
    static const int rows[3] = { 2, 2, 1 };
    const st_PANEL_DIR_TB_WRAP t = panel_dir_toolbar_wrap ( avail_w, w->get_put_w + w->join_w + w->edit_w, saving,
                                                            rows, 3, w->get_put_w, w->edit_w );
    p.level = t.level;
    p.wrap = t.wrap;
    p.icon_set = t.step_on[0];
    p.icon_rename = t.step_on[1];
    p.icons_get_put = t.step_on[2];
    return p;
}
