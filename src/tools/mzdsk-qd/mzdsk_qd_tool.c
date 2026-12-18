/**
 * @file   mzdsk_qd_tool.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  CLI nástroj pro obrazy Quick Disku (QDF a MZQ) počítačů Sharp MZ.
 *
 * Nástroj je tenká vrstva nad modelem `mzdsk_qd` (`src/libs/mzdsk_qd/`), který
 * nese všechna pravidla: rozpoznání obrazu, pravidlo čistého obrazu, ověření
 * každé úpravy a převod MZQ <-> QDF. Příkazy:
 *
 * - `info`, `dir`, `blocks [--all]`, `check` - jen čtení (`-o text|json|csv`);
 * - `get <#|NAME>`, `put <SOUBOR.mzf>`, `rename <#|NAME> <JMÉNO>`,
 *   `delete <#|NAME>...`, `format` - práce se soubory, úpravy jen nad čistým
 *   obrazem (kromě `format`, který obraz s nálezy opraví);
 * - `create --format qdf|mzq [--blank]` - nový obraz;
 * - `convert --to mzq|qdf --out SOUBOR` - převod do nového souboru;
 * - `reorder`, `replace`, `compact`, `put-mzt`, `put-raw` - další úpravy čistého
 *   obrazu (`compact --out` i z obrazu s nálezy), `get-mzt` - export do MZT;
 * - `recover` - záchrana čitelných souborů do nového obrazu;
 * - `patch`, `fix-crc`, `set-count`, `export-range` - expertní zásahy, vždy do
 *   nového souboru.
 *
 * Výstup nikdy nesmí být zdrojový obraz, ani s --overwrite (check_output(),
 * identita souboru přes mzdsk_qd_fs_same_target()).
 *
 * Syntaxe: `mzdsk-qd [volby] <obraz> <příkaz> [argumenty]`. Volby smějí stát
 * kdekoli (GNU getopt_long s permutací).
 *
 * Číslování: soubory od 1 (jako řádky výpisu), bloky od 0 (jako v `blocks`).
 * Argument `<#|NAME>` složený jen z desítkových číslic je číslo souboru,
 * jinak je to jméno; jméno se porovnává po převodu podle `--charset`
 * (mzdsk_qd_name_from_utf8()). Offsety příkazů patch a export-range jsou
 * v souboru obrazu (u QDF včetně 16 B hlavičky), číselné volby dekadicky,
 * `0x...` nebo `...h`.
 *
 * Návratové kódy: 0 = úspěch, 1 = chyba (včetně `check` s nálezy). Texty jsou
 * anglické, nástroj negettextuje.
 *
 * Kódování argumentů: cesty i zadávaná jména jsou v UTF-8. Na Windows se
 * argumenty berou z `GetCommandLineW()` a převádějí z UTF-16 do UTF-8
 * (qdt_utf8_argv()), protože `argv` je tam v kódové stránce ANSI; všechny
 * souborové operace pak jdou přes `mzdsk_qd_fs.h` (široké API). Jinde se
 * `argv` bere beze změny.
 *
 * @par Changelog:
 * - 2026-12-15: 1.0.0: první verze
 * - 2026-12-15: 1.1.0: dir varuje u obrazu s nálezy, zarovnání zprávy convert, pravidla R-K a R-L (mzdsk_qd 1.4.0)
 * - 2026-12-15: 1.2.0: argumenty v UTF-8 i na Windows (cesty a jména mimo ASCII), soubory přes
 *   mzdsk_qd_fs (mzdsk_qd 1.5.0), get přes jedinečný výhradně vytvořený dočasný soubor,
 *   hláška selhání uložení "Could not save Quick Disk image"
 * - 2026-12-16: 1.3.0: reorder, replace, compact, recover, put-mzt, get-mzt, put-raw, patch, fix-crc,
 *   set-count a export-range (mzdsk_qd 1.8.2); get a convert nepřepíšou zdroj ani přes pevný nebo
 *   symbolický odkaz; --dry-run a --out u příkazu, který je nezná, je chyba; recover uvádí, kterému
 *   souboru přeskočený blok patřil a kolik souborů zachránit nejde (mzdsk_qd 1.10.0); File offset
 *   v recover je u souboru i přeskočeného bloku začátek bloku jako v blocks (mzdsk_qd 1.11.0);
 *   souhrn recover nepopírá ztrátu, o které nejde nic určit, a vypíše i hlavičky uvnitř jiných
 *   dat (mzdsk_qd 1.12.0); souhrn přizná i soubory, po kterých na stopě řádek nezůstal, JSON a CSV
 *   mají na konci missing_blocks a unknown_bytes (mzdsk_qd 1.13.0); check uvádí i offset v souboru,
 *   format bloky za počtem s vadným CRC a patch odmítne --out stejné jako --from
 * - 2026-12-17: 1.3.1: recover počítá další exemplář hlavičky už ztraceného souboru jen jednou
 *   (mzdsk_qd 1.13.1)
 * - 2026-12-17: 1.3.2: sloupce dir a recover stojí na místě i u jmen v UTF-8; put-mzt přenese i prázdný
 *   soubor jménem CMTSPEED, který není hlavička rychlosti (mzdsk_qd 1.13.2)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * Copyright (C) 2026 Michal Hucik <hucik@ordoz.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <getopt.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "libs/qd/qd.h"
#include "libs/qd/qd_dir.h"
#include "libs/qd/qd_qdf.h"
#include "libs/qd/qd_mzq.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/output_format/output_format.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "tools/common/mzdisk_cli_save.h"
#include "tools/common/mzdisk_cli_version.h"


/** @brief Verze nástroje mzdsk-qd. */
#define MZDSK_QD_TOOL_VERSION "1.3.2"

/** @brief Nejvyšší počet souborů, které smí vzít jeden příkaz delete. */
#define QDT_MAX_DELETE QD_DIR_FILES_MAX

/** @brief Výchozí typ souboru příkazu put-raw (OBJ, jako v GUI). */
#define QDT_RAW_TYPE 0x01u

/** @brief Výchozí adresa uložení i spuštění příkazu put-raw (jako v GUI). */
#define QDT_RAW_ADDR 0x1200u

/** @brief Nejdelší tělo příkazu put-raw (délka v hlavičce má 16 bitů). */
#define QDT_RAW_MAX 65535u


/**
 * @brief Globální nastavení nástroje z voleb příkazové řádky.
 *
 * Nastavuje se jednou v main(); příkazy ho jen čtou.
 */
typedef struct st_QDT_OPTS {
    en_OUTFMT outfmt;               /**< výstupní formát (-o) */
    en_MZF_NAME_ENCODING enc;       /**< způsob výpisu jmen (--charset) */
    bool jp;                        /**< japonská varianta Sharp MZ ASCII (--charset jp, utf8-jp) */
    bool yes;                       /**< -y: bez potvrzení destruktivní operace */
    bool overwrite;                 /**< --overwrite: smí přepsat existující výstupní soubor (nikdy zdroj) */
    bool dry_run;                   /**< --dry-run: nic nezapisovat (convert, compact, recover) */
    bool accept_loss;               /**< --accept-loss: převod se ztrátou je povolen */
    bool all;                       /**< --all: blocks vypíše všechny bloky */
    bool rom_types;                 /**< --rom-types: put, replace a put-mzt převedou typy 04h a 05h jako monitor QX */
    bool auto_rename;               /**< --auto-rename: put, put-mzt a put-raw při kolizi jmen přidají ~N */
    bool blank;                     /**< --blank: create vyrobí nenaformátovaný obraz */
    bool force_protected;           /**< --force-protected: compact --out přenese i chráněné bloky */
    const char *out;                /**< --out: výstupní soubor */
    const char *name;               /**< --name: jméno souboru na disku (put, put-raw) */
    const char *format;             /**< --format: qdf nebo mzq (create, recover) */
    const char *to;                 /**< --to: cílový formát převodu (convert) */
    const char *pick;               /**< --pick: čísla nalezených souborů oddělená čárkami (recover) */
    const char *type;               /**< --type: typ souboru (put-raw) */
    const char *start;              /**< --start: adresa uložení (put-raw) */
    const char *exec;               /**< --exec: adresa spuštění (put-raw) */
    const char *offset;             /**< --offset: offset v souboru obrazu (patch, export-range) */
    const char *length;             /**< --length: délka úseku (export-range) */
    const char *hex;                /**< --hex: bajty hexadecimálně (patch) */
    const char *from;               /**< --from: soubor s bajty (patch) */
} st_QDT_OPTS;

/** @brief Nastavení nástroje (viz st_QDT_OPTS). */
static st_QDT_OPTS g_opt;


/* =========================================================================
 * Pomocné funkce
 * ========================================================================= */


/**
 * @brief Vypíše verze použitých knihoven.
 */
static void print_lib_versions ( void ) {
    printf ( "mzdsk-qd %s (%s %s)\n\n", MZDSK_QD_TOOL_VERSION, MZDISK_CLI_RELEASE_NAME, MZDISK_CLI_RELEASE_VERSION );
    printf ( "Library versions:\n" );
    printf ( "  qd             %s\n", qd_version () );
    printf ( "  mzdsk_qd       %s\n", MZDSK_QD_VERSION );
    printf ( "  mzf            %s\n", mzf_version () );
    printf ( "  output_format  %s\n", output_format_version () );
    printf ( "  generic_driver %s\n", generic_driver_version () );
    printf ( "  sharpmz_ascii  %s\n", sharpmz_ascii_version () );
}


/**
 * @brief Vytiskne nápovědu.
 *
 * @param out Výstupní proud (stdout pro --help, stderr při chybě volání).
 */
static void print_usage ( FILE *out ) {
    fprintf ( out, "mzdsk-qd %s - CLI tool for Quick Disk images (QDF, MZQ) of Sharp MZ computers\n\n", MZDSK_QD_TOOL_VERSION );
    fprintf ( out, "Usage:\n" );
    fprintf ( out, "  mzdsk-qd [options] <image> <command> [args...]\n\n" );
    fprintf ( out, "Options:\n" );
    fprintf ( out, "  --version          Show tool version\n" );
    fprintf ( out, "  --lib-versions     Show library versions\n" );
    fprintf ( out, "  -o, --output FMT   Output format: text (default), json, csv (info, dir, blocks, check,\n" );
    fprintf ( out, "                     compact --dry-run, recover --dry-run)\n" );
    fprintf ( out, "  --charset MODE     File names: eu (default), jp, utf8-eu, utf8-jp\n" );
    fprintf ( out, "  -y, --yes          Skip the confirmation of 'delete', 'replace', 'compact' and 'format'\n" );
    fprintf ( out, "  --overwrite        Allow replacing an existing output file; never the source image or --from\n" );
    fprintf ( out, "  -h, --help         Show this help\n\n" );
    fprintf ( out, "Commands:\n" );
    fprintf ( out, "  info                       Image summary (format, size, files, free space, findings)\n" );
    fprintf ( out, "  dir                        List files (numbered from 1)\n" );
    fprintf ( out, "  blocks [--all]             List blocks (numbered from 0); --all also lists blocks\n" );
    fprintf ( out, "                             after the count (protected or leftover)\n" );
    fprintf ( out, "  check                      List findings; exit status 1 if the image is not clean\n" );
    fprintf ( out, "  get <#|NAME> [--out FILE] [--overwrite]\n                             Extract a file as MZF (default <name>.mzf in the current directory)\n" );
    fprintf ( out, "  put <FILE.mzf> [--name NAME] [--rom-types] [--auto-rename]\n" );
    fprintf ( out, "                             Add an MZF file after the last file\n" );
    fprintf ( out, "  rename <#|NAME> <NAME>     Rename a file\n" );
    fprintf ( out, "  delete <#|NAME>...         Delete one or more files\n" );
    fprintf ( out, "  create --format qdf|mzq [--blank] [--overwrite]\n" );
    fprintf ( out, "                             Create a new image (formatted; --blank = unformatted)\n" );
    fprintf ( out, "  format                     Format the image: erases everything\n" );
    fprintf ( out, "  convert --to mzq|qdf --out FILE [--dry-run] [--accept-loss] [--overwrite]\n" );
    fprintf ( out, "                             Convert into a new file; the source is never changed\n" );
    fprintf ( out, "  reorder <#|NAME>...        Put the files in this order; list every file once\n" );
    fprintf ( out, "  replace <#|NAME> <FILE.mzf> [--rom-types]\n" );
    fprintf ( out, "                             Replace the content, keep the name and position\n" );
    fprintf ( out, "  compact [--out FILE] [--force-protected] [--dry-run] [--overwrite]\n" );
    fprintf ( out, "                             Remove everything between and after the files\n" );
    fprintf ( out, "  recover --out FILE [--format qdf|mzq] [--pick N,...] [--overwrite]\n" );
    fprintf ( out, "  recover --dry-run          Save (or only list) readable files of a damaged image\n" );
    fprintf ( out, "  put-mzt <FILE.mzt> [--auto-rename] [--rom-types]\n" );
    fprintf ( out, "                             Add all files of an MZT, or none of them\n" );
    fprintf ( out, "  get-mzt --out FILE [<#|NAME>...] [--overwrite]\n" );
    fprintf ( out, "                             Extract files (default all) into one MZT, in disk order\n" );
    fprintf ( out, "  put-raw <FILE> --name NAME [--type T] [--start A] [--exec A] [--auto-rename]\n" );
    fprintf ( out, "                             Add any file (default type 01h, start and exec 1200h)\n\n" );
    fprintf ( out, "Expert commands (always write a new file, the source is never changed):\n" );
    fprintf ( out, "  patch --out FILE --offset A (--hex \"A5 16\" | --from FILE) [--overwrite]\n" );
    fprintf ( out, "                             Overwrite bytes at a file offset\n" );
    fprintf ( out, "  fix-crc --out FILE <BLOCK> [--overwrite]\n" );
    fprintf ( out, "                             Recompute the CRC of a block (QDF, see 'blocks')\n" );
    fprintf ( out, "  set-count --out FILE <COUNT> [--overwrite]\n" );
    fprintf ( out, "                             Change the block count (an even number)\n" );
    fprintf ( out, "  export-range --out FILE --offset A --length N [--overwrite]\n" );
    fprintf ( out, "                             Copy bytes of the image file into a file\n\n" );
    fprintf ( out, "Notes:\n" );
    fprintf ( out, "  An argument <#|NAME> made only of decimal digits is a file number (from 1);\n" );
    fprintf ( out, "  anything else is a name, converted by --charset before the comparison.\n" );
    fprintf ( out, "  Edits (put, put-mzt, put-raw, rename, replace, reorder, delete, compact without\n" );
    fprintf ( out, "  --out) are refused unless the image is clean (see 'check').\n" );
    fprintf ( out, "  Other commands work on any image. Numbers (T, A, N, BLOCK, COUNT) are decimal,\n" );
    fprintf ( out, "  0x1F or 1Fh; A is an offset in the image file. Exit status: 0 = success, 1 = error.\n\n" );
    fprintf ( out, "Examples:\n" );
    fprintf ( out, "  mzdsk-qd disk.qdf create --format qdf\n" );
    fprintf ( out, "  mzdsk-qd disk.qdf put game.mzf\n" );
    fprintf ( out, "  mzdsk-qd disk.qdf dir\n" );
    fprintf ( out, "  mzdsk-qd disk.qdf get 1 --out game.mzf\n" );
    fprintf ( out, "  mzdsk-qd disk.qdf convert --to mzq --out disk.mzq\n" );
    fprintf ( out, "  mzdsk-qd damaged.qdf recover --out rescued.qdf\n" );
}


/**
 * @brief Převede jméno souboru QD (17 B, Sharp MZ ASCII) na text podle --charset.
 *
 * @param name Jméno, 17 bajtů zakončených 0Dh.
 * @param out  Výstupní řetězec zakončený nulou.
 * @param size Velikost výstupu (doporučeno MZF_FNAME_UTF8_BUF_SIZE).
 */
static void name_to_text ( const uint8_t name[17], char *out, size_t size ) {
    st_MZF_HEADER h;
    memset ( &h, 0, sizeof ( h ) );
    memcpy ( h.fname.name, name, MZF_FILE_NAME_LENGTH );
    h.fname.terminator = name[16];
    mzf_tools_get_fname_ex ( &h, out, size, g_opt.enc );
}


/** @brief Nejmenší šířka sloupce se jménem souboru (16 znaků jména Sharp MZ). */
#define QDT_NAME_COLS 16


/**
 * @brief Spočítá sloupce terminálu, které zabere jméno z name_to_text().
 *
 * V režimu utf8-eu a utf8-jp je znak nejvýš tříbajtový a znaky U+3000 až
 * U+9FFF (katakana a kandži, první bajt E3h až E9h) zabírají dva sloupce,
 * ostatní jeden. V režimu eu a jp je bajt jeden sloupec.
 *
 * @param name Jméno zakončené nulou.
 * @return Počet sloupců.
 */
static int name_columns ( const char *name ) {
    if ( g_opt.enc != MZF_NAME_UTF8_EU && g_opt.enc != MZF_NAME_UTF8_JP ) return (int) strlen ( name );
    int cols = 0;
    for ( ; *name != '\0'; name++ ) {
        unsigned char c = (unsigned char) *name;
        if ( ( c & 0xC0 ) == 0x80 ) continue;   /* pokračovací bajt */
        cols += ( c >= 0xE3 && c <= 0xE9 ) ? 2 : 1;
    }
    return cols;
}


/**
 * @brief Rozšíří sloupec se jménem tak, aby se do něj jméno vešlo.
 *
 * @param width Dosavadní šířka (na začátku QDT_NAME_COLS).
 * @param fname Jméno z hlavičky QD, 17 bajtů.
 * @return Větší z obou šířek.
 */
static int name_column_grow ( int width, const uint8_t fname[17] ) {
    char name[MZF_FNAME_UTF8_BUF_SIZE];
    name_to_text ( fname, name, sizeof ( name ) );
    const int cols = name_columns ( name );
    return cols > width ? cols : width;
}


/**
 * @brief Vypíše jméno a doplní ho mezerami na šířku sloupce.
 *
 * @param name Text (jméno nebo záhlaví).
 * @param width Šířka v sloupcích terminálu; delší text se nekrátí.
 */
static void print_name_column ( const char *name, int width ) {
    const int pad = width - name_columns ( name );
    printf ( "%s%*s", name, pad > 0 ? pad : 0, "" );
}


/**
 * @brief Vypíše dva řádky záhlaví tabulky souborů (dir, recover).
 *
 * @param width Šířka sloupce se jménem.
 * @param head Záhlaví sloupců za jménem.
 * @param rule Čáry pod záhlavím @p head.
 */
static void print_file_table_header ( int width, const char *head, const char *rule ) {
    printf ( "  #   " );
    print_name_column ( "Name", width );
    printf ( "  %s\n  --- ", head );
    for ( int i = 0; i < width; i++ ) putchar ( '-' );
    printf ( "  %s\n", rule );
}


/**
 * @brief Připraví jméno souboru pro výchozí výstupní soubor příkazu get.
 *
 * Znaky mimo `[A-Za-z0-9._~ +-]` (včetně bajtů nad 7Eh) se nahradí '_',
 * koncové mezery a tečky se odstraní; prázdný výsledek dá "file".
 *
 * @param src Jméno z name_to_text().
 * @param dst Výstup zakončený nulou.
 * @param size Velikost výstupu.
 */
static void sanitize_fs_name ( const char *src, char *dst, size_t size ) {
    size_t n = 0;
    for ( ; *src != '\0' && n + 1 < size; src++ ) {
        unsigned char c = (unsigned char) *src;
        if ( isalnum ( c ) && c < 0x80 ) {
            dst[n++] = (char) c;
        } else if ( c == '.' || c == '_' || c == '~' || c == '+' || c == '-' || c == ' ' ) {
            dst[n++] = (char) c;
        } else {
            dst[n++] = '_';
        }
    }
    while ( n > 0 && ( dst[n - 1] == ' ' || dst[n - 1] == '.' ) ) n--;
    if ( n == 0 ) {
        snprintf ( dst, size, "file" );
        return;
    }
    dst[n] = '\0';
}


/**
 * @brief Zjistí, zda cesta existuje (soubor i adresář).
 *
 * @param path Cesta (UTF-8).
 * @return true = existuje.
 */
static bool file_exists ( const char *path ) {
    return mzdsk_qd_fs_stat ( path, NULL ) == 0;
}


/**
 * @brief Zkontroluje, zda smí příkaz zapsat výstupní soubor.
 *
 * @param path Cesta výstupu.
 * @return true = smí (soubor neexistuje nebo je zadáno --overwrite); jinak
 *         vypíše chybu na stderr a vrátí false.
 */
static bool check_output_overwrite ( const char *path ) {
    if ( g_opt.overwrite || !file_exists ( path ) ) return true;
    fprintf ( stderr, "Error: Output file '%s' already exists. Use --overwrite to replace it.\n", path );
    return false;
}


/**
 * @brief Zkontroluje cíl výstupu: nikdy zdrojový obraz, existující soubor jen s --overwrite.
 *
 * Zdroj se pozná podle cesty i identity souboru (mzdsk_qd_fs_same_target()),
 * takže ho neschová `..`, pevný ani symbolický odkaz; --overwrite na tom nic
 * nemění (RB7). S --dry-run se existence cíle nekontroluje.
 *
 * @param image Cesta ke zdrojovému obrazu.
 * @param out Cesta výstupu.
 * @return true = smí se psát, jinak chyba na stderr.
 */
static bool check_output ( const char *image, const char *out ) {
    if ( mzdsk_qd_fs_same_target ( image, out ) ) {
        fprintf ( stderr, "Error: %s\n", mzdsk_qd_res_string ( MZDSK_QD_ERR_SAME_PATH ) );
        return false;
    }
    return g_opt.dry_run || check_output_overwrite ( out );
}


/**
 * @brief Zeptá se na potvrzení destruktivní operace.
 *
 * Bez --yes a při interaktivním stdin se čeká na "y"; neinteraktivní stdin
 * pokračuje bez dotazu (jako ostatní nástroje mzdisk).
 *
 * @param question Věta dotazu (anglicky).
 * @return true = pokračovat.
 */
static bool confirm ( const char *question ) {
    if ( g_opt.yes ) return true;
    if ( !isatty ( fileno ( stdin ) ) ) return true;
    fprintf ( stderr, "%s Are you sure? [y/N] ", question );
    fflush ( stderr );
    char buf[16];
    if ( fgets ( buf, sizeof ( buf ), stdin ) == NULL ) return false;
    return buf[0] == 'y' || buf[0] == 'Y';
}


/**
 * @brief Vypíše chybu modelu na stderr i s chybou knihovny qd.
 *
 * @param what Co se dělalo (např. "Put"); NULL = bez předpony.
 * @param res  Výsledek modelu.
 * @param lib_err Chyba knihovny; vypíše se jen u MZDSK_QD_ERR_LIB a ne QD_OK.
 */
static void report_res_lib ( const char *what, en_MZDSK_QD_RES res, en_QD_ERROR lib_err ) {
    fprintf ( stderr, "Error: %s%s%s", what ? what : "", what ? ": " : "", mzdsk_qd_res_string ( res ) );
    if ( res == MZDSK_QD_ERR_LIB && lib_err != QD_OK ) fprintf ( stderr, " (%s)", qd_error_string ( lib_err ) );
    fprintf ( stderr, "\n" );
}


/**
 * @brief Vypíše chybu modelu na stderr (report_res_lib() s chybou dokumentu).
 *
 * @param what Co se dělalo (např. "Put"); NULL = bez předpony.
 * @param res  Výsledek modelu.
 * @param doc  Dokument pro `lib_err` (smí být NULL).
 */
static void report_res ( const char *what, en_MZDSK_QD_RES res, const st_MZDSK_QD_DOC *doc ) {
    report_res_lib ( what, res, doc != NULL ? doc->lib_err : QD_OK );
}


/**
 * @brief Anglický název formátu obrazu.
 *
 * @param f Formát.
 * @return Statický řetězec.
 */
static const char* format_name ( en_QD_FORMAT f ) {
    switch ( f ) {
        case QD_FORMAT_QDF: return "QDF";
        case QD_FORMAT_MZQ: return "MZQ";
        default: return "unknown";
    }
}


/**
 * @brief Identifikátory druhů nálezů pro JSON a CSV (pořadí en_MZDSK_QD_FINDING).
 */
static const char *const g_finding_keys[MZDSK_QD_F_COUNT] = {
    "no_count", "count_odd", "count_invalid", "truncated", "missing_blocks", "bad_pairs",
    "bad_tails", "nonstd_markers", "protected", "extra_bad_tails", "unknown_data", "size_nonstd",
};


/**
 * @brief Spočítá druhy nálezů s nenulovým počtem.
 *
 * @param doc Dokument.
 * @return Počet druhů nálezů, plus 1, když výpis nejde otevřít.
 */
static unsigned finding_kinds ( const st_MZDSK_QD_DOC *doc ) {
    unsigned n = 0;
    for ( int f = 0; f < MZDSK_QD_F_COUNT; f++ ) {
        if ( doc->findings.n[f] > 0 ) n++;
    }
    if ( !doc->dir_ok ) n++;
    return n;
}


/**
 * @brief Vypíše nálezy dokumentu jako odrážky (textově, na zvolený proud).
 *
 * @param out Výstupní proud.
 * @param doc Dokument.
 */
static void print_findings_text ( FILE *out, const st_MZDSK_QD_DOC *doc ) {
    if ( !doc->dir_ok ) {
        fprintf ( out, "  - Directory cannot be read (%s)\n", qd_error_string ( doc->lib_err ) );
    }
    for ( int f = 0; f < MZDSK_QD_F_COUNT; f++ ) {
        uint32_t n = doc->findings.n[f];
        if ( n == 0 ) continue;
        fprintf ( out, "  - %s: %u", mzdsk_qd_finding_msgid ( (en_MZDSK_QD_FINDING) f ), (unsigned) n );
        if ( f == MZDSK_QD_F_UNKNOWN_DATA && doc->findings.unknown_first != UINT32_MAX ) {
            const uint32_t base = ( doc->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
            fprintf ( out, " (first at track offset %u, file offset %u)", (unsigned) doc->findings.unknown_first,
                      (unsigned) ( base + doc->findings.unknown_first ) );
        }
        fprintf ( out, "\n" );
    }
}


/**
 * @brief Zjistí, zda cesta končí příponou `.qdf` (bez ohledu na velikost písmen).
 *
 * @param path Cesta.
 * @return true = ano.
 */
static bool has_qdf_extension ( const char *path ) {
    static const char ext[] = ".qdf";
    size_t len = strlen ( path ), n = sizeof ( ext ) - 1;
    if ( len < n ) return false;
    for ( size_t i = 0; i < n; i++ ) {
        if ( tolower ( (unsigned char) path[len - n + i] ) != ext[i] ) return false;
    }
    return true;
}


/**
 * @brief Otevře nerozpoznaný obraz `.mzq` nebo `.qdf` pro příkazy záchrany.
 *
 * MZQ se pozná podle bloku počtu, takže obraz s poškozeným počtem běžné
 * načtení odmítne, a přitom právě ten je potřeba zachránit; čte se jako
 * surová stopa MZQ. Soubor `.qdf` bez podpisu se jako MZQ rozebrat nesmí:
 * bloky QDF mají jiný konec, rozbor by nic nenašel a set-count by nepřepočítal
 * CRC. Proto ho dostanou jen příkazy, které na rozboru nezávisí; ostatním
 * funkce vypíše návod: skutečný obraz MZQ stačí přejmenovat na `.mzq` (oprava
 * podpisu by mu přepsala blok počtu), u QDF opravit podpis. Soubor jiného druhu
 * (MZDSK_QD_PROBE_NONE) se neotevře nikdy.
 *
 * @param doc  Vynulovaný dokument; při úspěchu formát MZQ.
 * @param path Cesta k obrazu.
 * @param raw_bytes true = příkaz pracuje jen s bajty souboru (patch, export-range).
 * @param reported Výstup: true = důvod odmítnutí je už vypsaný na stderr.
 * @return true = načteno (s poznámkou na stderr), false = odmítnuto.
 */
static bool load_unrecognised ( st_MZDSK_QD_DOC *doc, const char *path, bool raw_bytes, bool *reported ) {
    *reported = false;
    uint8_t *data = NULL;
    uint32_t size = 0;
    if ( mzdsk_qd_fs_read_file ( path, MZDSK_QD_LOAD_MAX, &data, &size ) != 0 ) return false;
    bool ok = size > 0 && mzdsk_qd_probe ( data, size, path ) == MZDSK_QD_PROBE_UNKNOWN;
    bool qdf = has_qdf_extension ( path );
    if ( ok && qdf && !raw_bytes ) {
        ok = false;
        if ( size >= QD_QDF_HEADER_SIZE ) {
            fprintf ( stderr, "Error: '%s' has no QDF signature ('-QD format-' at the start of the file)\n", path );
            fprintf ( stderr, "If it is in fact an MZQ image, just rename it to .mzq.\n"
                              "If it is a QDF, repair it in a copy first, then use the copy:\n"
                              "  mzdsk-qd \"%s\" patch --offset 0 --hex \"2D 51 44 20 66 6F 72 6D 61 74 2D\" --out FILE\n", path );
            *reported = true;
        }
    }
    if ( ok ) ok = ( mzdsk_qd_doc_from_buffer ( doc, QD_FORMAT_MZQ, data, size ) == MZDSK_QD_OK );
    free ( data );
    if ( ok ) {
        fprintf ( stderr, "Note: '%s' is not recognised as a Quick Disk image, %s\n", path,
                  qdf ? "using its raw bytes" : "reading it as a raw MZQ track" );
    }
    return ok;
}


/**
 * @brief Načte obraz ze souboru a při chybě vypíše hlášení.
 *
 * @param doc  Vynulovaný dokument.
 * @param path Cesta k obrazu.
 * @param rescue true = nerozpoznaný obraz zkusit otevřít přes load_unrecognised().
 * @param raw_bytes Viz load_unrecognised().
 * @return true = načteno.
 */
static bool load_image ( st_MZDSK_QD_DOC *doc, const char *path, bool rescue, bool raw_bytes ) {
    errno = 0;
    en_MZDSK_QD_RES res = mzdsk_qd_doc_load ( doc, path );
    if ( res == MZDSK_QD_OK ) return true;
    if ( res == MZDSK_QD_ERR_NOT_QD ) {
        bool reported = false;
        if ( rescue && load_unrecognised ( doc, path, raw_bytes, &reported ) ) return true;
        if ( reported ) return false;
        fprintf ( stderr, "Error: '%s' is not a Quick Disk image (QDF or MZQ)\n", path );
    } else if ( res == MZDSK_QD_ERR_IO ) {
        fprintf ( stderr, "Error: Could not read '%s': %s\n", path, errno ? strerror ( errno ) : mzdsk_qd_res_string ( res ) );
    } else {
        fprintf ( stderr, "Error: Could not open '%s': %s\n", path, mzdsk_qd_res_string ( res ) );
    }
    return false;
}


/**
 * @brief Ověří, že obraz je čistý; jinak vypíše nálezy a odmítne úpravu.
 *
 * @param doc Dokument.
 * @return true = čistý, úprava smí pokračovat.
 */
static bool require_clean ( const st_MZDSK_QD_DOC *doc ) {
    if ( mzdsk_qd_doc_is_clean ( doc ) ) return true;
    fprintf ( stderr, "Error: The image is not clean, edits are refused. Findings:\n" );
    print_findings_text ( stderr, doc );
    fprintf ( stderr, "Use 'recover --out FILE' to save the readable files, or 'format' to start over.\n" );
    return false;
}


/**
 * @brief Uloží upravený obraz na jeho původní místo přes obnovovací kopii.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE s hlášením (cesta obnovovací kopie).
 */
static int save_in_place ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    en_MZDSK_QD_RES res = mzdsk_qd_save_image ( &doc->img, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    int ret = EXIT_SUCCESS;
    if ( res != MZDSK_QD_OK ) {
        mzdisk_cli_report_rescue_save_error_kind ( &rescue, "Quick Disk image", mzdsk_qd_res_string ( res ) );
        ret = EXIT_FAILURE;
    }
    generic_driver_rescue_forget ( &rescue );
    return ret;
}


/**
 * @brief Uloží obraz do nového (nebo přepisovaného) souboru přes obnovovací kopii.
 *
 * @param img  Obraz.
 * @param path Cílová cesta (smí neexistovat).
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE s hlášením.
 */
static int save_new ( const st_QD_IMAGE *img, const char *path ) {
    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    en_MZDSK_QD_RES res = mzdsk_qd_save_image ( img, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    int ret = EXIT_SUCCESS;
    if ( res != MZDSK_QD_OK ) {
        mzdisk_cli_report_rescue_save_error_kind ( &rescue, "Quick Disk image", mzdsk_qd_res_string ( res ) );
        ret = EXIT_FAILURE;
    }
    generic_driver_rescue_forget ( &rescue );
    return ret;
}


/**
 * @brief Přeloží argument `<#|NAME>` na index souboru (od 0).
 *
 * Samé desítkové číslice = číslo souboru od 1; jinak jméno převedené podle
 * --charset a hledané přes qd_dir_find(). Při chybě vypíše hlášení.
 *
 * @param doc Dokument s platným výpisem.
 * @param arg Argument příkazové řádky.
 * @param idx Výstup: index od 0.
 * @return true = nalezeno.
 */
static bool resolve_file ( const st_MZDSK_QD_DOC *doc, const char *arg, uint32_t *idx ) {
    if ( !doc->dir_ok ) {
        fprintf ( stderr, "Error: The directory of this image cannot be read\n" );
        return false;
    }
    bool digits = ( arg[0] != '\0' );
    for ( const char *p = arg; *p; p++ ) {
        if ( !isdigit ( (unsigned char) *p ) ) {
            digits = false;
            break;
        }
    }
    if ( digits ) {
        char *end;
        errno = 0;
        unsigned long v = strtoul ( arg, &end, 10 );
        if ( errno != 0 || v < 1 || v > doc->dir.n_entries ) {
            fprintf ( stderr, "Error: File number %s is out of range (the image has %u file(s), numbered from 1)\n",
                      arg, (unsigned) doc->dir.n_entries );
            return false;
        }
        *idx = (uint32_t) ( v - 1 );
        return true;
    }
    uint8_t nm[MZDSK_QD_NAME_SIZE];
    en_MZDSK_QD_RES res = mzdsk_qd_name_from_utf8 ( arg, g_opt.jp, nm );
    if ( res != MZDSK_QD_OK ) {
        fprintf ( stderr, "Error: Invalid file name '%s': %s\n", arg, mzdsk_qd_res_string ( res ) );
        return false;
    }
    int found = qd_dir_find ( &doc->dir, nm );
    if ( found < 0 ) {
        fprintf ( stderr, "Error: No file named '%s' on the image\n", arg );
        return false;
    }
    *idx = (uint32_t) found;
    return true;
}


/**
 * @brief Hodnota jedné hexadecimální číslice.
 *
 * @param c Znak.
 * @return 0-15, nebo -1, když to číslice není.
 */
static int hex_digit ( char c ) {
    if ( c >= '0' && c <= '9' ) return c - '0';
    if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
    if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
    return -1;
}


/**
 * @brief Převede text na nezáporné číslo: dekadicky, `0x...` nebo `...h`.
 *
 * Znaménko, mezery, cizí znaky, prázdný text a obě označení najednou se
 * odmítnou. Nic nevypisuje.
 *
 * @param text Text.
 * @param max Nejvyšší povolená hodnota.
 * @param out Výstup: hodnota; při chybě beze změny.
 * @return true = platné číslo do @p max.
 */
static bool number_from_text ( const char *text, uint32_t max, uint32_t *out ) {
    size_t len = strlen ( text );
    unsigned base = 10;
    if ( len > 2 && text[0] == '0' && ( text[1] == 'x' || text[1] == 'X' ) ) {
        base = 16;
        text += 2;
        len -= 2;
    } else if ( len > 1 && ( text[len - 1] == 'h' || text[len - 1] == 'H' ) ) {
        base = 16;
        len--;
    }
    if ( len == 0 ) return false;
    uint64_t v = 0;
    for ( size_t i = 0; i < len; i++ ) {
        int d = hex_digit ( text[i] );
        if ( d < 0 || (unsigned) d >= base ) return false;
        v = v * base + (unsigned) d;
        if ( v > max ) return false;
    }
    *out = (uint32_t) v;
    return true;
}


/**
 * @brief Převede hodnotu volby nebo argumentu na číslo (number_from_text()) a chybu vypíše.
 *
 * @param what Název volby nebo argumentu pro hlášení.
 * @param text Text.
 * @param max Nejvyšší povolená hodnota.
 * @param out Výstup: hodnota.
 * @return true = v pořádku.
 */
static bool parse_number ( const char *what, const char *text, uint32_t max, uint32_t *out ) {
    if ( number_from_text ( text, max, out ) ) return true;
    fprintf ( stderr, "Error: Invalid %s '%s' (use a number 0-%u: decimal, 0x1F or 1Fh)\n", what, text, (unsigned) max );
    return false;
}


/**
 * @brief Jako parse_number(), ale chybějící volbu ohlásí jako povinnou.
 *
 * @param cmd Jméno příkazu.
 * @param what Název volby.
 * @param text Hodnota volby, nebo NULL.
 * @param out Výstup: hodnota.
 * @return true = v pořádku.
 */
static bool require_number ( const char *cmd, const char *what, const char *text, uint32_t *out ) {
    if ( text != NULL ) return parse_number ( what, text, UINT32_MAX, out );
    fprintf ( stderr, "Error: %s needs %s\n", cmd, what );
    return false;
}


/**
 * @brief Převede jméno formátu obrazu (qdf, mzq) z volby.
 *
 * @param what Název volby pro hlášení.
 * @param text Hodnota.
 * @param fmt Výstup; při chybě beze změny.
 * @return true = známý formát, jinak chyba na stderr.
 */
static bool parse_format ( const char *what, const char *text, en_QD_FORMAT *fmt ) {
    if ( strcmp ( text, "qdf" ) == 0 ) *fmt = QD_FORMAT_QDF;
    else if ( strcmp ( text, "mzq" ) == 0 ) *fmt = QD_FORMAT_MZQ;
    else {
        fprintf ( stderr, "Error: Unknown %s '%s' (use qdf or mzq)\n", what, text );
        return false;
    }
    return true;
}


/**
 * @brief Ověří, že příkaz dostal --out.
 *
 * @param cmd Jméno příkazu.
 * @return true = --out je zadané, jinak chyba na stderr.
 */
static bool require_out ( const char *cmd ) {
    if ( g_opt.out != NULL ) return true;
    fprintf ( stderr, "Error: %s needs --out FILE\n", cmd );
    return false;
}


/**
 * @brief Zkontroluje, že úsek leží v souboru obrazu.
 *
 * @param doc Dokument.
 * @param off Offset v souboru obrazu.
 * @param n Délka úseku.
 * @return true = celý úsek leží v obrazu, jinak chyba na stderr.
 */
static bool check_range ( const st_MZDSK_QD_DOC *doc, uint32_t off, uint32_t n ) {
    if ( off <= doc->img.size && n <= doc->img.size - off ) return true;
    fprintf ( stderr, "Error: The range of %u byte(s) at file offset %u runs past the end of the image (%u bytes)\n",
              (unsigned) n, (unsigned) off, (unsigned) doc->img.size );
    return false;
}


/**
 * @brief Načte vstupní soubor do paměti a při chybě vypíše hlášení.
 *
 * Cesta je v UTF-8 (Windows přes UTF-16).
 *
 * @param file Cesta.
 * @param max Nejvyšší povolená délka.
 * @param data Výstup: buffer (uvolní volající free()); při chybě NULL.
 * @param size Výstup: délka.
 * @return true = načteno.
 */
static bool read_input ( const char *file, uint32_t max, uint8_t **data, uint32_t *size ) {
    bool regular = false;
    *data = NULL;
    *size = 0;
    if ( mzdsk_qd_fs_stat ( file, &regular ) == 0 && !regular ) {
        fprintf ( stderr, "Error: '%s' is not a regular file\n", file );
        return false;
    }
    errno = 0;
    if ( mzdsk_qd_fs_read_file ( file, max, data, size ) == 0 ) return true;
    if ( errno == EFBIG ) {
        fprintf ( stderr, "Error: File '%s' is larger than %u bytes\n", file, (unsigned) max );
    } else {
        fprintf ( stderr, "Error: Could not open file '%s': %s\n", file, strerror ( errno ? errno : EIO ) );
    }
    return false;
}


/**
 * @brief Načte soubor MZF a při chybě vypíše hlášení.
 *
 * @param file Cesta k MZF (UTF-8).
 * @return MZF (uvolní volající mzf_free()), nebo NULL.
 */
static st_MZF* load_mzf ( const char *file ) {
    uint8_t *fdata = NULL;
    uint32_t fsize = 0;
    if ( !read_input ( file, MZDSK_QD_LOAD_MAX, &fdata, &fsize ) ) return NULL;
    en_MZF_ERROR merr = MZF_OK;
    st_MZF *mzf = NULL;
    st_DRIVER driver;
    memset ( &driver, 0, sizeof ( driver ) );
    generic_driver_memory_init ( &driver );
    st_HANDLER handler;
    memset ( &handler, 0, sizeof ( handler ) );
    if ( fsize > 0 && generic_driver_open_memory ( &handler, &driver, fsize ) != NULL ) {
        memcpy ( handler.spec.memspec.ptr, fdata, fsize );
        generic_driver_set_handler_readonly_status ( &handler, 1 );
        mzf = mzf_load ( &handler, &merr );
        generic_driver_close ( &handler );
    } else {
        /* prázdný soubor není MZF; jinak selhala alokace handleru */
        merr = ( fsize > 0 ) ? MZF_ERROR_ALLOC : MZF_ERROR_IO;
    }
    free ( fdata );
    if ( mzf == NULL ) fprintf ( stderr, "Error: '%s' is not a valid MZF file: %s\n", file, mzf_error_string ( merr ) );
    return mzf;
}


/**
 * @brief Převede jméno z --name na jméno na disku; chybu vypíše.
 *
 * @param nm Výstup: 17 bajtů jména.
 * @return true = platné jméno.
 * @pre g_opt.name není NULL.
 */
static bool name_from_option ( uint8_t nm[MZDSK_QD_NAME_SIZE] ) {
    en_MZDSK_QD_RES res = mzdsk_qd_name_from_utf8 ( g_opt.name, g_opt.jp, nm );
    if ( res == MZDSK_QD_OK ) return true;
    fprintf ( stderr, "Error: Invalid file name '%s': %s\n", g_opt.name, mzdsk_qd_res_string ( res ) );
    return false;
}


/**
 * @brief S --auto-rename nahradí kolidující jméno volným (~N).
 *
 * @param doc Dokument s platným výpisem.
 * @param nm Jméno; při kolizi se přepíše.
 * @param renamed Výstup: true = jméno se změnilo.
 * @return true = v pořádku (i bez kolize nebo bez --auto-rename), false = volné
 *         jméno není (hlášení na stderr).
 */
static bool auto_rename ( const st_MZDSK_QD_DOC *doc, uint8_t nm[MZDSK_QD_NAME_SIZE], bool *renamed ) {
    *renamed = false;
    if ( !g_opt.auto_rename || qd_dir_find ( &doc->dir, nm ) < 0 ) return true;
    uint8_t free_name[MZDSK_QD_NAME_SIZE];
    en_MZDSK_QD_RES res = mzdsk_qd_name_auto_rename ( doc, nm, free_name );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Auto rename", res, doc );
        return false;
    }
    memcpy ( nm, free_name, MZDSK_QD_NAME_SIZE );
    *renamed = true;
    return true;
}


/**
 * @brief Dokončí put a put-raw: ohlásí chybu modelu, nebo uloží obraz a vypíše výsledek.
 *
 * @param doc  Dokument po pokusu o přidání.
 * @param path Cesta k obrazu.
 * @param res  Výsledek modelu.
 * @param nm   Jméno souboru na disku.
 * @param size Délka těla.
 * @param renamed true = jméno změnil --auto-rename.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int finish_put ( const st_MZDSK_QD_DOC *doc, const char *path, en_MZDSK_QD_RES res,
                        const uint8_t nm[MZDSK_QD_NAME_SIZE], uint32_t size, bool renamed ) {
    if ( res == MZDSK_QD_ERR_EXISTS ) {
        fprintf ( stderr, "Error: A file with this name is already on the image (use --name or --auto-rename)\n" );
        return EXIT_FAILURE;
    }
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Put", res, doc );
        return EXIT_FAILURE;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    char shown[MZF_FNAME_UTF8_BUF_SIZE];
    name_to_text ( nm, shown, sizeof ( shown ) );
    printf ( "Put '%s' as file %u (%u bytes)", shown, (unsigned) doc->dir.n_entries, (unsigned) size );
    if ( renamed ) printf ( " [renamed because of a name collision]" );
    printf ( "\n" );
    return EXIT_SUCCESS;
}


/**
 * @brief Vypíše soubory dokumentu od zadaného indexu (číslo, jméno, délka).
 *
 * @param doc Dokument s platným výpisem.
 * @param from První vypsaný soubor (od 0).
 */
static void print_file_list ( const st_MZDSK_QD_DOC *doc, uint32_t from ) {
    for ( uint32_t i = from; i < doc->dir.n_entries; i++ ) {
        char name[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( doc->dir.entries[i].hdr.fname, name, sizeof ( name ) );
        printf ( "  file %u: %s (%u bytes)\n", (unsigned) ( i + 1 ), name, (unsigned) doc->dir.entries[i].body_size );
    }
}


/**
 * @brief Uloží nový obraz do --out a ohlásí, zda je rozpoznatelný a čistý.
 *
 * Výsledek expertních zásahů smí mít nálezy nebo přestat být rozpoznatelný;
 * je to varování na stderr, ne chyba.
 *
 * @param img  Obraz.
 * @param path Cílová cesta (přepsání už ověřené přes check_output()).
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE, když zápis selže.
 */
static int write_new_image ( const st_QD_IMAGE *img, const char *path ) {
    /* zpráva příkazu má předcházet případné chybě zápisu */
    fflush ( stdout );
    if ( save_new ( img, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "Wrote '%s' (%u bytes)\n", path, (unsigned) img->size );
    fflush ( stdout );

    en_MZDSK_QD_PROBE probe = mzdsk_qd_probe ( img->data, img->size, path );
    if ( probe != MZDSK_QD_PROBE_QDF && probe != MZDSK_QD_PROBE_MZQ ) {
        fprintf ( stderr, "Warning: The new file is not recognised as a Quick Disk image any more\n" );
        return EXIT_SUCCESS;
    }
    /* formát podle obsahu, ne img->format: patch mohl opravit podpis QDF čteného jako MZQ */
    en_QD_FORMAT fmt = ( probe == MZDSK_QD_PROBE_QDF ) ? QD_FORMAT_QDF : QD_FORMAT_MZQ;
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    if ( mzdsk_qd_doc_from_buffer ( &doc, fmt, img->data, img->size ) == MZDSK_QD_OK && !mzdsk_qd_doc_is_clean ( &doc ) ) {
        fprintf ( stderr, "Warning: The new image has %u finding kind(s) (see 'check')\n", finding_kinds ( &doc ) );
    }
    mzdsk_qd_doc_free ( &doc );
    return EXIT_SUCCESS;
}


/**
 * @brief Přeloží víc argumentů `<#|NAME>` na indexy souborů; opakovaný soubor je chyba.
 *
 * @param doc  Dokument.
 * @param nargs Počet argumentů.
 * @param args Argumenty.
 * @param idxs Výstup: aspoň @p nargs indexů od 0.
 * @return true = všechny nalezené a každý jen jednou, jinak chyba na stderr.
 */
static bool resolve_files ( const st_MZDSK_QD_DOC *doc, int nargs, char **args, uint32_t *idxs ) {
    for ( int i = 0; i < nargs; i++ ) {
        if ( !resolve_file ( doc, args[i], &idxs[i] ) ) return false;
        for ( int j = 0; j < i; j++ ) {
            if ( idxs[j] == idxs[i] ) {
                fprintf ( stderr, "Error: File %u is listed more than once\n", (unsigned) ( idxs[i] + 1 ) );
                return false;
            }
        }
    }
    return true;
}


/* =========================================================================
 * Příkazy pro čtení
 * ========================================================================= */


/**
 * @brief Vypíše nálezy dokumentu jako položky pole (JSON, CSV), společné pro info a check.
 *
 * Volající otevřel pole a po návratu ho zavře. Položka: kind, count, description.
 *
 * @param ctx Kontext výstupu.
 * @param doc Dokument.
 */
static void emit_findings_items ( st_OUTFMT_CTX *ctx, const st_MZDSK_QD_DOC *doc ) {
    if ( !doc->dir_ok ) {
        outfmt_item_begin ( ctx );
        outfmt_field_str ( ctx, "kind", "directory_unreadable" );
        outfmt_field_uint ( ctx, "count", 1 );
        outfmt_field_str ( ctx, "description", qd_error_string ( doc->lib_err ) );
        outfmt_item_end ( ctx );
    }
    for ( int f = 0; f < MZDSK_QD_F_COUNT; f++ ) {
        if ( doc->findings.n[f] == 0 ) continue;
        outfmt_item_begin ( ctx );
        outfmt_field_str ( ctx, "kind", g_finding_keys[f] );
        outfmt_field_uint ( ctx, "count", doc->findings.n[f] );
        outfmt_field_str ( ctx, "description", mzdsk_qd_finding_msgid ( (en_MZDSK_QD_FINDING) f ) );
        outfmt_item_end ( ctx );
    }
}


/**
 * @brief Příkaz info: souhrn obrazu.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS.
 */
static int cmd_info ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    unsigned kinds = finding_kinds ( doc );
    bool clean = mzdsk_qd_doc_is_clean ( doc );
    uint32_t files = doc->dir_ok ? doc->dir.n_entries : 0;

    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        printf ( "\nQuick Disk image: %s\n\n", path );
        printf ( "  Format:           %s\n", format_name ( doc->img.format ) );
        printf ( "  File size:        %u bytes\n", (unsigned) doc->img.size );
        printf ( "  Files:            %u\n", (unsigned) files );
        if ( doc->space_ok ) {
            printf ( "  Used (track):     %u bytes\n", (unsigned) doc->space.used );
            printf ( "  Free:             %u bytes\n", (unsigned) doc->space.free_bytes );
            printf ( "  Largest next body: %u bytes\n", (unsigned) doc->space.max_body );
            printf ( "  Files still fit:  %u\n", (unsigned) doc->space.files_left );
        }
        if ( doc->dir_ok && doc->dir.n_protected > 0 ) {
            printf ( "  Protected blocks: %u (after the count)\n", (unsigned) doc->dir.n_protected );
        }
        if ( clean ) {
            printf ( "  Status:           clean\n\n" );
        } else {
            printf ( "  Status:           %u finding kind(s), edits are refused (see 'check')\n", kinds );
            print_findings_text ( stdout, doc );
            printf ( "\n" );
        }
        return EXIT_SUCCESS;
    }

    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, g_opt.outfmt );
    outfmt_doc_begin ( &ctx );
    outfmt_kv_str ( &ctx, "format", format_name ( doc->img.format ) );
    outfmt_kv_uint ( &ctx, "file_size", doc->img.size );
    outfmt_kv_uint ( &ctx, "files", files );
    if ( doc->space_ok ) {
        outfmt_kv_uint ( &ctx, "used_bytes", doc->space.used );
        outfmt_kv_uint ( &ctx, "free_bytes", doc->space.free_bytes );
        outfmt_kv_uint ( &ctx, "max_body", doc->space.max_body );
        outfmt_kv_uint ( &ctx, "files_left", doc->space.files_left );
    }
    outfmt_kv_uint ( &ctx, "protected_blocks", doc->dir_ok ? doc->dir.n_protected : 0 );
    outfmt_kv_str ( &ctx, "status", clean ? "clean" : "findings" );
    outfmt_kv_uint ( &ctx, "finding_kinds", kinds );
    outfmt_array_begin ( &ctx, "findings" );
    emit_findings_items ( &ctx, doc );
    outfmt_array_end ( &ctx );
    outfmt_doc_end ( &ctx );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz dir: výpis souborů (číslováno od 1).
 *
 * Obraz s nálezy se vypíše také, ale s varováním (studie: varovat i při
 * úspěšném výpisu): v textovém režimu řádek za souhrnem na stdout, u JSON
 * a CSV na stderr, aby strojový výstup zůstal beze změny. Návratový kód
 * nálezy nemění (rozhoduje `check`).
 *
 * @param doc Dokument.
 * @return EXIT_SUCCESS, EXIT_FAILURE bez čitelného výpisu.
 */
static int cmd_dir ( const st_MZDSK_QD_DOC *doc ) {
    if ( !doc->dir_ok ) {
        fprintf ( stderr, "Error: The directory of this image cannot be read (%s)\n", qd_error_string ( doc->lib_err ) );
        return EXIT_FAILURE;
    }
    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, g_opt.outfmt );
    int width = QDT_NAME_COLS;
    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) width = name_column_grow ( width, doc->dir.entries[i].hdr.fname );
        printf ( "\n" );
        print_file_table_header ( width, "Type  Size   Start  Exec   Note", "----  -----  -----  -----  ----" );
    } else {
        static const char *hdr[] = { "index", "name", "type", "size", "start", "exec", "damaged" };
        outfmt_csv_header ( &ctx, hdr, 7 );
        outfmt_doc_begin ( &ctx );
        outfmt_array_begin ( &ctx, "files" );
    }
    for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) {
        const st_QD_DIR_ENTRY *e = &doc->dir.entries[i];
        char name[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( e->hdr.fname, name, sizeof ( name ) );
        if ( g_opt.outfmt == OUTFMT_TEXT ) {
            printf ( "  %-3u ", (unsigned) ( i + 1 ) );
            print_name_column ( name, width );
            printf ( "  %02X    %-5u  %04X   %04X   %s\n", e->hdr.ftype, (unsigned) e->body_size, e->hdr.fstrt, e->hdr.fexec, e->flags ? "damaged" : "" );
        } else {
            outfmt_item_begin ( &ctx );
            outfmt_field_uint ( &ctx, "index", i + 1 );
            outfmt_field_str ( &ctx, "name", name );
            outfmt_field_hex8 ( &ctx, "type", e->hdr.ftype );
            outfmt_field_uint ( &ctx, "size", e->body_size );
            outfmt_field_hex16 ( &ctx, "start", e->hdr.fstrt );
            outfmt_field_hex16 ( &ctx, "exec", e->hdr.fexec );
            outfmt_field_bool ( &ctx, "damaged", e->flags != 0 );
            outfmt_item_end ( &ctx );
        }
    }
    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        printf ( "\n  %u file(s)", (unsigned) doc->dir.n_entries );
        if ( doc->space_ok ) printf ( ", %u bytes free", (unsigned) doc->space.free_bytes );
        printf ( "\n" );
        if ( !mzdsk_qd_doc_is_clean ( doc ) ) {
            printf ( "  Warning: %u finding kind(s), edits are refused (see 'check')\n", finding_kinds ( doc ) );
        }
        printf ( "\n" );
    } else {
        outfmt_array_end ( &ctx );
        outfmt_kv_uint ( &ctx, "total_files", doc->dir.n_entries );
        outfmt_doc_end ( &ctx );
        if ( !mzdsk_qd_doc_is_clean ( doc ) ) {
            fprintf ( stderr, "Warning: %u finding kind(s), edits are refused (see 'check')\n", finding_kinds ( doc ) );
        }
    }
    return EXIT_SUCCESS;
}


/**
 * @brief Anglický popis stavu konce bloku pro výpis blocks.
 *
 * @param t Stav konce.
 * @return Statický řetězec.
 */
static const char* tail_text ( en_QD_TAIL t ) {
    switch ( t ) {
        case QD_TAIL_CRC_OK: return "crc ok";
        case QD_TAIL_CRC_BAD: return "crc bad";
        case QD_TAIL_TEXT: return "text CRC";
        case QD_TAIL_TEXT_BAD: return "text bad";
        case QD_TAIL_MISSING: return "missing";
        default: return "?";
    }
}


/**
 * @brief Určí, čemu blok patří, pro výpis blocks.
 *
 * @param doc Dokument s platným výpisem, nebo NULL.
 * @param lay Rozbor stopy.
 * @param bi  Index bloku (od 0).
 * @param buf Výstupní buffer.
 * @param size Velikost bufferu.
 */
static void block_owner ( const st_MZDSK_QD_DOC *doc, const st_QD_LAYOUT *lay, uint32_t bi, char *buf, size_t size ) {
    if ( bi == 0 && lay->has_count ) {
        snprintf ( buf, size, "count" );
        return;
    }
    if ( doc->dir_ok ) {
        for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) {
            if ( doc->dir.entries[i].header_block == bi ) {
                snprintf ( buf, size, "file %u header", (unsigned) ( i + 1 ) );
                return;
            }
            if ( doc->dir.entries[i].body_block == bi ) {
                snprintf ( buf, size, "file %u body", (unsigned) ( i + 1 ) );
                return;
            }
        }
    }
    snprintf ( buf, size, lay->has_count && bi > (uint32_t) lay->count ? "after the count" : "-" );
}


/**
 * @brief Příkaz blocks: výpis bloků stopy (číslováno od 0).
 *
 * Bez --all jen bloky v rozsahu počtu (blok s počtem a bloky souborů) a řádek
 * s počtem bloků za počtem; --all vypíše všechny. Každý blok má dva offsety
 * začátku (synchronizace): `offset` ve stopě (u QDF bez 16 B hlavičky)
 * a `file_offset` v souboru obrazu, který berou patch a export-range; pole
 * `file_offset` je ve výstupu CSV poslední, aby pořadí dřívějších sloupců
 * zůstalo.
 *
 * @param doc Dokument.
 * @return EXIT_SUCCESS, EXIT_FAILURE při chybě rozboru.
 */
static int cmd_blocks ( const st_MZDSK_QD_DOC *doc ) {
    st_QD_LAYOUT local;
    memset ( &local, 0, sizeof ( local ) );
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    if ( !doc->dir_ok ) {
        en_QD_ERROR e = qd_image_scan ( &doc->img, &local );
        if ( e != QD_OK ) {
            fprintf ( stderr, "Error: Could not scan the image (%s)\n", qd_error_string ( e ) );
            return EXIT_FAILURE;
        }
        lay = &local;
    }

    uint32_t listed = lay->n_blocks;
    if ( !g_opt.all && lay->has_count ) {
        uint32_t inside = 1u + lay->count;
        if ( inside < listed ) listed = inside;
    }
    uint32_t more = lay->n_blocks - listed;
    const uint32_t file_base = ( doc->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;

    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, g_opt.outfmt );
    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        printf ( "\n  #    Kind     Offset  File offset Size   Marker Flag Tail      Owner\n" );
        printf ( "  ---- -------- ------- ----------- ------ ------ ---- --------- ---------------\n" );
    } else {
        static const char *hdr[] = { "block", "kind", "offset", "size", "marker", "flag", "tail", "owner",
                                     "file_offset" };
        outfmt_csv_header ( &ctx, hdr, 9 );
        outfmt_doc_begin ( &ctx );
        outfmt_array_begin ( &ctx, "blocks" );
    }
    for ( uint32_t i = 0; i < listed; i++ ) {
        const st_QD_BLOCK *b = &lay->blocks[i];
        char owner[32];
        block_owner ( doc, lay, i, owner, sizeof ( owner ) );
        if ( g_opt.outfmt == OUTFMT_TEXT ) {
            printf ( "  %-4u %-8s %-7u %-11u %-6u %02X     %02X   %-9s %s\n", (unsigned) i,
                     qd_block_kind_name ( b->kind ), (unsigned) b->sync_offset, (unsigned) ( file_base + b->sync_offset ),
                     (unsigned) b->payload_size, b->marker, b->flag, tail_text ( b->tail ), owner );
        } else {
            outfmt_item_begin ( &ctx );
            outfmt_field_uint ( &ctx, "block", i );
            outfmt_field_str ( &ctx, "kind", qd_block_kind_name ( b->kind ) );
            outfmt_field_uint ( &ctx, "offset", b->sync_offset );
            outfmt_field_uint ( &ctx, "size", b->payload_size );
            outfmt_field_hex8 ( &ctx, "marker", b->marker );
            outfmt_field_hex8 ( &ctx, "flag", b->flag );
            outfmt_field_str ( &ctx, "tail", tail_text ( b->tail ) );
            outfmt_field_str ( &ctx, "owner", owner );
            outfmt_field_uint ( &ctx, "file_offset", file_base + b->sync_offset );
            outfmt_item_end ( &ctx );
        }
    }
    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        printf ( "\n  %u block(s) listed", (unsigned) listed );
        if ( more > 0 ) printf ( "\n  %u more blocks after the count (use --all)", (unsigned) more );
        printf ( "\n\n" );
    } else {
        outfmt_array_end ( &ctx );
        outfmt_kv_uint ( &ctx, "total_blocks", lay->n_blocks );
        outfmt_kv_uint ( &ctx, "more_after_count", more );
        outfmt_doc_end ( &ctx );
    }
    qd_layout_free ( &local );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz check: výpis nálezů; vrací 1, když obraz není čistý (R1).
 *
 * @param doc Dokument.
 * @return EXIT_SUCCESS (čistý) nebo EXIT_FAILURE (nálezy).
 */
static int cmd_check ( const st_MZDSK_QD_DOC *doc ) {
    bool clean = mzdsk_qd_doc_is_clean ( doc );
    unsigned kinds = finding_kinds ( doc );

    if ( g_opt.outfmt == OUTFMT_TEXT ) {
        if ( clean ) {
            printf ( "Image is clean: no findings.\n" );
        } else {
            printf ( "Image is not clean, %u finding kind(s):\n", kinds );
            print_findings_text ( stdout, doc );
        }
        return clean ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, g_opt.outfmt );
    static const char *hdr[] = { "kind", "count", "description" };
    outfmt_csv_header ( &ctx, hdr, 3 );
    outfmt_doc_begin ( &ctx );
    outfmt_kv_str ( &ctx, "status", clean ? "clean" : "findings" );
    outfmt_array_begin ( &ctx, "findings" );
    emit_findings_items ( &ctx, doc );
    outfmt_array_end ( &ctx );
    outfmt_kv_uint ( &ctx, "finding_kinds", kinds );
    outfmt_doc_end ( &ctx );
    return clean ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Příkaz get: vyčte soubor jako MZF.
 *
 * Funguje i nad obrazem s nálezy (jen čtení). Bez --out se píše
 * `<jméno>.mzf` do aktuálního adresáře; existující soubor se bez --overwrite
 * nepřepíše. Zápis mzdsk_qd_get_to_file() (dočasný soubor `<cíl>.qdtmp[-N]`
 * vytvořený výhradně, pak nahrazení cíle).
 *
 * @param doc Dokument.
 * @param image Cesta k obrazu (výstup se nesmí shodovat s ní).
 * @param arg Číslo souboru od 1 nebo jméno.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_get ( const st_MZDSK_QD_DOC *doc, const char *image, const char *arg ) {
    uint32_t idx;
    if ( !resolve_file ( doc, arg, &idx ) ) return EXIT_FAILURE;

    char path[512];
    const char *out = g_opt.out;
    if ( out == NULL ) {
        char name[MZF_FNAME_UTF8_BUF_SIZE], safe[96];
        name_to_text ( doc->dir.entries[idx].hdr.fname, name, sizeof ( name ) );
        sanitize_fs_name ( name, safe, sizeof ( safe ) );
        snprintf ( path, sizeof ( path ), "%s.mzf", safe );
        out = path;
    }
    if ( !check_output ( image, out ) ) return EXIT_FAILURE;

    /* jedinečný dočasný soubor vedle cíle vytvořený výhradně a nahrazení cíle:
       existující cíl zůstane až do úspěchu beze změny, při chybě nezůstane neúplný
       soubor a cizí soubor `<cíl>.qdtmp` se nepřepíše ani nesmaže */
    errno = 0;
    en_MZDSK_QD_RES res = mzdsk_qd_get_to_file ( doc, idx, out );
    if ( res == MZDSK_QD_ERR_IO ) {
        fprintf ( stderr, "Error: Could not write file '%s': %s\n", out, strerror ( errno ? errno : EIO ) );
        return EXIT_FAILURE;
    }
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Get", res, doc );
        return EXIT_FAILURE;
    }
    printf ( "Extracted file %u -> %s (%u bytes)\n", (unsigned) ( idx + 1 ), out,
             (unsigned) doc->dir.entries[idx].hdr.fsize );
    return EXIT_SUCCESS;
}


/* =========================================================================
 * Příkazy pro zápis
 * ========================================================================= */


/**
 * @brief Příkaz put: přidá MZF za poslední soubor a uloží obraz.
 *
 * Kolizi jmen řeší --auto-rename (~N); bez něj selže a obraz se nezmění.
 *
 * @param doc  Dokument (upraví se při úspěchu).
 * @param path Cesta k obrazu.
 * @param file Cesta k MZF.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_put ( st_MZDSK_QD_DOC *doc, const char *path, const char *file ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;

    st_MZF *mzf = load_mzf ( file );
    if ( mzf == NULL ) return EXIT_FAILURE;

    /* jméno na disku: --name, nebo jméno z hlavičky MZF (po první 0Dh) */
    uint8_t nm[MZDSK_QD_NAME_SIZE];
    bool renamed = false;
    bool ok = true;
    if ( g_opt.name != NULL ) {
        ok = name_from_option ( nm );
    } else {
        memset ( nm, MZDSK_QD_NAME_TERMINATOR, sizeof ( nm ) );
        for ( unsigned i = 0; i < MZF_FILE_NAME_LENGTH && mzf->header.fname.name[i] != MZDSK_QD_NAME_TERMINATOR; i++ ) {
            nm[i] = mzf->header.fname.name[i];
        }
    }
    if ( !ok || !auto_rename ( doc, nm, &renamed ) ) {
        mzf_free ( mzf );
        return EXIT_FAILURE;
    }
    /* bez --name a bez přejmenování zůstává jméno z MZF bajt po bajtu (NULL) */
    en_MZDSK_QD_RES res = mzdsk_qd_put_mzf ( doc, mzf, g_opt.rom_types ? QD_CONV_ROM_TYPES : QD_CONV_PLAIN,
                                             ( renamed || g_opt.name != NULL ) ? nm : NULL );
    uint32_t body_size = mzf->header.fsize;
    mzf_free ( mzf );
    return finish_put ( doc, path, res, nm, body_size, renamed );
}


/**
 * @brief Příkaz rename: přejmenuje soubor a uloží obraz.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @param arg  Číslo souboru od 1 nebo jméno.
 * @param newname Nové jméno (podle --charset).
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_rename ( st_MZDSK_QD_DOC *doc, const char *path, const char *arg, const char *newname ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    uint32_t idx;
    if ( !resolve_file ( doc, arg, &idx ) ) return EXIT_FAILURE;
    uint8_t nm[MZDSK_QD_NAME_SIZE];
    en_MZDSK_QD_RES res = mzdsk_qd_name_from_utf8 ( newname, g_opt.jp, nm );
    if ( res != MZDSK_QD_OK ) {
        fprintf ( stderr, "Error: Invalid file name '%s': %s\n", newname, mzdsk_qd_res_string ( res ) );
        return EXIT_FAILURE;
    }
    res = mzdsk_qd_rename ( doc, idx, nm );
    if ( res == MZDSK_QD_ERR_EXISTS ) {
        fprintf ( stderr, "Error: Another file named '%s' is already on the image\n", newname );
        return EXIT_FAILURE;
    }
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Rename", res, doc );
        return EXIT_FAILURE;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "Renamed file %u to '%s'\n", (unsigned) ( idx + 1 ), newname );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz delete: smaže jeden nebo víc souborů a uloží obraz.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @param nargs Počet argumentů.
 * @param args Argumenty `<#|NAME>`.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_delete ( st_MZDSK_QD_DOC *doc, const char *path, int nargs, char **args ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    if ( nargs > (int) QDT_MAX_DELETE ) {
        fprintf ( stderr, "Error: Too many files to delete at once\n" );
        return EXIT_FAILURE;
    }
    uint32_t idxs[QDT_MAX_DELETE];
    if ( !resolve_files ( doc, nargs, args, idxs ) ) return EXIT_FAILURE;
    char question[96];
    snprintf ( question, sizeof ( question ), "This will delete %d file(s) from the image.", nargs );
    if ( !confirm ( question ) ) {
        fprintf ( stderr, "Aborted.\n" );
        return EXIT_FAILURE;
    }
    en_MZDSK_QD_RES res = mzdsk_qd_delete ( doc, idxs, (uint32_t) nargs );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Delete", res, doc );
        return EXIT_FAILURE;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "Deleted %d file(s), %u left\n", nargs, (unsigned) doc->dir.n_entries );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz format: naformátuje obraz (smaže vše) a uloží ho.
 *
 * Vypíše, kolik souborů a dat se ztratí (soubory, chráněné bloky a bloky
 * s vadným koncem za počtem, neznámé bajty) a když model obraz nahradí novým standardním (MZQ nad
 * QD_MZQ_MAX_SIZE, QDF s jinou délkou nebo rezervou hlavičky; pravidlo R-E),
 * řekne, že se změní délka souboru nebo hlavička.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_format ( st_MZDSK_QD_DOC *doc, const char *path ) {
    uint32_t old_size = doc->img.size;
    uint8_t old_hdr[QD_QDF_HEADER_SIZE];
    bool is_qdf = ( doc->img.format == QD_FORMAT_QDF && old_size >= QD_QDF_HEADER_SIZE );
    if ( is_qdf ) memcpy ( old_hdr, doc->img.data, QD_QDF_HEADER_SIZE );

    printf ( "Format will erase everything on the image:\n" );
    if ( doc->dir_ok ) {
        if ( doc->dir.n_entries == 0 ) printf ( "  no files\n" );
        print_file_list ( doc, 0 );
        if ( doc->dir.n_protected > 0 ) printf ( "  %u protected block(s) after the count\n", (unsigned) doc->dir.n_protected );
    } else {
        printf ( "  all data (the directory cannot be read)\n" );
    }
    if ( doc->findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS] > 0 ) {
        printf ( "  %u block(s) with a bad CRC after the count\n", (unsigned) doc->findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS] );
    }
    if ( doc->findings.n[MZDSK_QD_F_UNKNOWN_DATA] > 0 ) {
        printf ( "  %u unknown byte(s) outside blocks\n", (unsigned) doc->findings.n[MZDSK_QD_F_UNKNOWN_DATA] );
    }
    bool changes = false;
    if ( doc->img.format == QD_FORMAT_MZQ && ( old_size > QD_MZQ_MAX_SIZE || old_size < QD_MZQ_FORMATTED_SIZE ) ) changes = true;
    if ( doc->img.format == QD_FORMAT_QDF && old_size != QD_QDF_FILE_SIZE ) changes = true;
    if ( is_qdf ) {
        for ( int i = QD_QDF_SIGNATURE_SIZE; i < QD_QDF_HEADER_SIZE; i++ ) {
            if ( old_hdr[i] != QD_QDF_RESERVED_BYTE ) changes = true;
        }
    }
    if ( changes ) {
        printf ( "The image has a non-standard length or header: it will be replaced by a new standard image\n"
                 "(the file length and the header reserve bytes change; the new length is %u bytes for MZQ, %u for QDF).\n",
                 (unsigned) QD_MZQ_FORMATTED_SIZE, (unsigned) QD_QDF_FILE_SIZE );
    }

    if ( !confirm ( "This will format the image." ) ) {
        fprintf ( stderr, "Aborted.\n" );
        return EXIT_FAILURE;
    }
    en_MZDSK_QD_RES res = mzdsk_qd_format ( doc );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Format", res, doc );
        return EXIT_FAILURE;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "Formatted." );
    if ( doc->img.size != old_size ) {
        printf ( " File length changed: %u -> %u bytes.", (unsigned) old_size, (unsigned) doc->img.size );
    }
    if ( is_qdf && doc->img.size >= QD_QDF_HEADER_SIZE && memcmp ( old_hdr, doc->img.data, QD_QDF_HEADER_SIZE ) != 0 ) {
        printf ( " Header reserve bytes reset to standard." );
    }
    printf ( "\n" );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz create: vytvoří nový obraz (QDF výchozí) a uloží ho.
 *
 * @param path Cílová cesta; existující soubor jen s --overwrite.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_create ( const char *path ) {
    en_QD_FORMAT fmt = QD_FORMAT_QDF;
    if ( g_opt.format != NULL && !parse_format ( "--format", g_opt.format, &fmt ) ) return EXIT_FAILURE;
    if ( !check_output_overwrite ( path ) ) return EXIT_FAILURE;

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    en_MZDSK_QD_RES res = mzdsk_qd_create ( &doc, fmt, g_opt.blank );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Create", res, &doc );
        mzdsk_qd_doc_free ( &doc );
        return EXIT_FAILURE;
    }
    int ret = save_new ( &doc.img, path );
    if ( ret == EXIT_SUCCESS ) {
        printf ( "Created %s image '%s' (%u bytes%s)\n", format_name ( fmt ), path, (unsigned) doc.img.size,
                 g_opt.blank ? ", unformatted" : ", formatted" );
    }
    mzdsk_qd_doc_free ( &doc );
    return ret;
}


/**
 * @brief Vypíše zprávu o převodu.
 *
 * @param from Formát zdroje.
 * @param to   Cílový formát.
 * @param info Zpráva z mzdsk_qd_convert().
 * @param out_size Délka výsledku.
 */
static void print_convert_report ( en_QD_FORMAT from, en_QD_FORMAT to, const st_MZDSK_QD_CONV *info, uint32_t out_size ) {
    const st_QD_CONV_REPORT *r = &info->rep;
    printf ( "Convert %s -> %s:\n", format_name ( from ), format_name ( to ) );
    printf ( "  Blocks in:                                       %u\n", (unsigned) r->blocks_in );
    printf ( "  Blocks out:                                      %u\n", (unsigned) r->blocks_out );
    printf ( "  Result size:                                     %u bytes\n", (unsigned) out_size );
    if ( r->dropped ) printf ( "  Truncated last block dropped (inside the count): %u\n", (unsigned) r->dropped );
    if ( r->extra_dropped ) printf ( "  Truncated last block dropped (after the count):  %u\n", (unsigned) r->extra_dropped );
    if ( r->bad_tails ) printf ( "  Blocks with a bad tail (made valid):             %u\n", (unsigned) r->bad_tails );
    if ( r->extra_bad_tails ) printf ( "  Blocks after the count with a bad tail:          %u\n", (unsigned) r->extra_bad_tails );
    if ( r->raw_blocks ) printf ( "  Raw blocks (unknown marker):                     %u\n", (unsigned) r->raw_blocks );
    if ( info->unknown_dropped ) printf ( "  Unknown bytes outside blocks (dropped):          %u\n", (unsigned) info->unknown_dropped );
    if ( r->stray_bytes ) printf ( "  Non-zero bytes outside blocks (not converted):   %u\n", (unsigned) r->stray_bytes );
    if ( r->layout_differs ) printf ( "  The block layout of the result differs from the source\n" );
    printf ( "  Data loss:                                       %s\n", info->needs_accept ? "YES (needs --accept-loss)" : "no" );
    printf ( "  CRCs, gaps and block positions follow from the target format.\n" );
}


/**
 * @brief Příkaz convert: převede obraz do druhého formátu do nového souboru.
 *
 * Zdroj se nikdy nemění. Cíl rovný zdroji se odmítne, existující cíl jen
 * s --overwrite, převod se ztrátou jen s --accept-loss; --dry-run vypíše
 * zprávu a nic nezapíše.
 *
 * @param doc  Zdrojový dokument.
 * @param path Cesta ke zdroji.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_convert ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    if ( g_opt.to == NULL || g_opt.out == NULL ) {
        fprintf ( stderr, "Error: convert needs --to mzq|qdf and --out FILE\n" );
        return EXIT_FAILURE;
    }
    en_QD_FORMAT to;
    if ( !parse_format ( "--to", g_opt.to, &to ) ) return EXIT_FAILURE;
    if ( to == doc->img.format ) {
        fprintf ( stderr, "Error: The image is already %s; converting to the same format is not a conversion\n",
                  format_name ( to ) );
        return EXIT_FAILURE;
    }
    if ( !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    st_QD_IMAGE out;
    st_MZDSK_QD_CONV info;
    en_MZDSK_QD_RES res = mzdsk_qd_convert ( doc, to, &out, &info );
    if ( res != MZDSK_QD_OK ) {
        report_res_lib ( "Convert", res, info.lib_err );
        return EXIT_FAILURE;
    }
    print_convert_report ( doc->img.format, to, &info, out.size );

    int ret = EXIT_SUCCESS;
    if ( g_opt.dry_run ) {
        printf ( "Dry run: nothing was written." );
        if ( info.needs_accept ) printf ( " A real run would need --accept-loss." );
        printf ( "\n" );
    } else if ( info.needs_accept && !g_opt.accept_loss ) {
        fprintf ( stderr, "Error: %s. Nothing was written; use --accept-loss to convert anyway.\n",
                  mzdsk_qd_res_string ( MZDSK_QD_ERR_LOSS ) );
        ret = EXIT_FAILURE;
    } else {
        ret = save_new ( &out, g_opt.out );
        if ( ret == EXIT_SUCCESS ) printf ( "Wrote '%s' (%u bytes)\n", g_opt.out, (unsigned) out.size );
    }
    qd_image_free ( &out );
    return ret;
}


/**
 * @brief Příkaz reorder: seřadí soubory podle zadaných čísel a uloží obraz.
 *
 * Argumenty jsou dosavadní čísla (nebo jména) všech souborů v novém pořadí.
 * Stejné pořadí není chyba, soubor se pak nepřepisuje.
 *
 * @param doc  Dokument; musí být čistý.
 * @param path Cesta k obrazu.
 * @param nargs Počet argumentů, nejvýš QD_DIR_FILES_MAX.
 * @param args Argumenty `<#|NAME>`.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_reorder ( st_MZDSK_QD_DOC *doc, const char *path, int nargs, char **args ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    uint32_t order[QD_DIR_FILES_MAX];
    if ( !resolve_files ( doc, nargs, args, order ) ) return EXIT_FAILURE;
    if ( (uint32_t) nargs != doc->dir.n_entries ) {
        fprintf ( stderr, "Error: List every file exactly once (the image has %u file(s), %d given)\n",
                  (unsigned) doc->dir.n_entries, nargs );
        return EXIT_FAILURE;
    }
    uint64_t revision = doc->revision;
    en_MZDSK_QD_RES res = mzdsk_qd_reorder ( doc, order, (uint32_t) nargs );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Reorder", res, doc );
        return EXIT_FAILURE;
    }
    if ( doc->revision == revision ) {
        printf ( "The files already are in this order, nothing was changed\n" );
        return EXIT_SUCCESS;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "New order of files:\n" );
    print_file_list ( doc, 0 );
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz replace: nahradí obsah souboru obsahem MZF a uloží obraz.
 *
 * Jméno a pozice souboru zůstávají, typ, adresy a data jsou z MZF. Úprava
 * proběhne v paměti a před zápisem se jako u delete ptá confirm().
 *
 * @param doc  Dokument; musí být čistý.
 * @param path Cesta k obrazu.
 * @param arg  Číslo souboru od 1 nebo jméno.
 * @param file Cesta k MZF.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_replace ( st_MZDSK_QD_DOC *doc, const char *path, const char *arg, const char *file ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    uint32_t idx;
    if ( !resolve_file ( doc, arg, &idx ) ) return EXIT_FAILURE;
    st_MZF *mzf = load_mzf ( file );
    if ( mzf == NULL ) return EXIT_FAILURE;
    uint32_t old_size = doc->dir.entries[idx].body_size;
    en_MZDSK_QD_RES res = mzdsk_qd_replace_mzf ( doc, idx, mzf, g_opt.rom_types ? QD_CONV_ROM_TYPES : QD_CONV_PLAIN );
    mzf_free ( mzf );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Replace", res, doc );
        return EXIT_FAILURE;
    }
    char shown[MZF_FNAME_UTF8_BUF_SIZE];
    name_to_text ( doc->dir.entries[idx].hdr.fname, shown, sizeof ( shown ) );
    char what[MZF_FNAME_UTF8_BUF_SIZE + 64];
    snprintf ( what, sizeof ( what ), "file %u '%s' (%u bytes -> %u bytes)", (unsigned) ( idx + 1 ), shown,
               (unsigned) old_size, (unsigned) doc->dir.entries[idx].body_size );
    char question[sizeof ( what ) + 48];
    snprintf ( question, sizeof ( question ), "This will replace the content of %s.", what );
    if ( !confirm ( question ) ) {
        fprintf ( stderr, "Aborted.\n" );
        return EXIT_FAILURE;
    }
    if ( save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    printf ( "Replaced the content of %s\n", what );
    return EXIT_SUCCESS;
}


/**
 * @brief Vypíše zprávu o compact podle -o.
 *
 * Zpráva vždy uvádí zahozené bajty mimo bloky, bloky za počtem a změnu
 * polohy chráněných bloků (RB3). Offsety jsou v souboru obrazu. JSON a CSV
 * mají pole st_MZDSK_QD_COMPACT, CSV jako dvojice klíč, hodnota.
 *
 * @param rep Zpráva modelu.
 */
static void print_compact_report ( const st_MZDSK_QD_COMPACT *rep ) {
    if ( g_opt.outfmt != OUTFMT_TEXT ) {
        st_OUTFMT_CTX ctx;
        outfmt_init ( &ctx, g_opt.outfmt );
        outfmt_doc_begin ( &ctx );
        outfmt_kv_uint ( &ctx, "old_size", rep->old_size );
        outfmt_kv_uint ( &ctx, "new_size", rep->new_size );
        outfmt_kv_uint ( &ctx, "dropped_outside", rep->dropped_outside );
        outfmt_kv_uint ( &ctx, "dropped_blocks", rep->dropped_blocks );
        outfmt_kv_uint ( &ctx, "kept_protected", rep->kept_protected );
        outfmt_kv_uint ( &ctx, "protected_old_offset", rep->protected_old_offset );
        outfmt_kv_uint ( &ctx, "protected_new_offset", rep->protected_new_offset );
        outfmt_doc_end ( &ctx );
        return;
    }
    printf ( "Compact:\n" );
    printf ( "  Image size:                              %u -> %u bytes\n", (unsigned) rep->old_size, (unsigned) rep->new_size );
    printf ( "  Non-zero bytes outside blocks (dropped): %u\n", (unsigned) rep->dropped_outside );
    printf ( "  Blocks after the count (dropped):        %u\n", (unsigned) rep->dropped_blocks );
    printf ( "  Protected blocks kept:                   %u\n", (unsigned) rep->kept_protected );
    if ( rep->kept_protected > 0 ) {
        printf ( "  Protected blocks moved:                  file offset %u -> %u\n",
                 (unsigned) rep->protected_old_offset, (unsigned) rep->protected_new_offset );
    }
}


/**
 * @brief Příkaz compact: setřese soubory k sobě s kanonickými mezerami.
 *
 * Bez --out jen čistý obraz na místě. S --out vznikne nový obraz i ze zdroje
 * s nálezy a zdroj se nemění; chráněné bloky jen s --force-protected. Když
 * obraz setřást nejde, vypíše důvod (mzdsk_qd_compact_state_string())
 * a nabídne další cestu. --dry-run vypíše zprávu a nic nezapíše. Na místě se
 * ptá confirm(), když se něco zahodí (bajty mimo bloky nebo bloky za počtem);
 * zprávu vypíše před dotazem.
 *
 * @param doc  Dokument (bez --out a --dry-run se upraví).
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_compact ( st_MZDSK_QD_DOC *doc, const char *path ) {
    const bool to_copy = ( g_opt.out != NULL );
    if ( to_copy && !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    uint32_t block;
    en_MZDSK_QD_COMPACT_STATE st = mzdsk_qd_compact_check ( doc, &block );
    if ( st != MZDSK_QD_COMPACT_OK && !( st == MZDSK_QD_COMPACT_PROTECTED && to_copy && g_opt.force_protected ) ) {
        fprintf ( stderr, "Error: Compact: %s", mzdsk_qd_compact_state_string ( st ) );
        if ( block != UINT32_MAX ) fprintf ( stderr, " (block %u)", (unsigned) block );
        fprintf ( stderr, "\n" );
        if ( st == MZDSK_QD_COMPACT_PROTECTED ) {
            fprintf ( stderr, "Use 'compact --out FILE --force-protected' to write a copy that keeps them after the files.\n" );
        } else {
            fprintf ( stderr, "Use 'recover --out FILE' to save the readable files into a new image.\n" );
        }
        return EXIT_FAILURE;
    }
    if ( !to_copy && !mzdsk_qd_doc_is_clean ( doc ) ) {
        fprintf ( stderr, "Error: The image is not clean, it cannot be compacted in place. Findings:\n" );
        print_findings_text ( stderr, doc );
        fprintf ( stderr, "Use 'compact --out FILE' to write a compacted copy.\n" );
        return EXIT_FAILURE;
    }

    st_MZDSK_QD_COMPACT rep;
    st_QD_IMAGE out;
    memset ( &out, 0, sizeof ( out ) );
    const bool in_place = ( !to_copy && !g_opt.dry_run );
    en_MZDSK_QD_RES res = in_place ? mzdsk_qd_compact ( doc, &rep )
                                   : mzdsk_qd_compact_to ( doc, g_opt.force_protected, &out, &rep );
    if ( res != MZDSK_QD_OK ) {
        report_res_lib ( "Compact", res, rep.lib_err );
        return EXIT_FAILURE;
    }
    int ret = EXIT_SUCCESS;
    if ( g_opt.dry_run ) {
        print_compact_report ( &rep );
        if ( g_opt.outfmt == OUTFMT_TEXT ) printf ( "Dry run: nothing was written.\n" );
    } else if ( in_place ) {
        print_compact_report ( &rep );
        fflush ( stdout );
        if ( ( rep.dropped_outside || rep.dropped_blocks ) && !confirm ( "This will compact the image and drop the data listed above." ) ) {
            fprintf ( stderr, "Aborted.\n" );
            return EXIT_FAILURE;
        }
        ret = save_in_place ( doc, path );
        if ( ret == EXIT_SUCCESS ) printf ( "Image compacted.\n" );
    } else {
        print_compact_report ( &rep );
        ret = write_new_image ( &out, g_opt.out );
    }
    qd_image_free ( &out );
    return ret;
}


/* =========================================================================
 * Záchrana souborů
 * ========================================================================= */


/**
 * @brief Klíč důvodu, proč Recover blok přeskočil, pro JSON a CSV (text dává mzdsk_qd_skip_string()).
 *
 * @param reason Důvod.
 * @return Statický řetězec.
 */
static const char* skip_reason_key ( en_MZDSK_QD_SKIP reason ) {
    switch ( reason ) {
        case MZDSK_QD_SKIP_BAD_TAIL: return "bad_tail";
        case MZDSK_QD_SKIP_NO_BODY: return "no_body";
        case MZDSK_QD_SKIP_NO_HEADER: return "no_header";
        case MZDSK_QD_SKIP_SIZE_MISMATCH: return "size_mismatch";
        case MZDSK_QD_SKIP_TRUNCATED: return "truncated";
        case MZDSK_QD_SKIP_HIDDEN_HEADER: return "hidden_header";
        case MZDSK_QD_SKIP_OTHER: break;
    }
    return "other";
}


/**
 * @brief Najde dřívějšího kandidáta stejného jména (porovnává po 0Dh).
 *
 * @param rec Výsledek záchranného rozboru.
 * @param i Index kandidáta.
 * @return Číslo dřívějšího kandidáta od 1, nebo 0, když není.
 */
static uint32_t recover_same_name ( const st_MZDSK_QD_RECOVER *rec, uint32_t i ) {
    const uint8_t *a = rec->cand[i].hdr.fname;
    for ( uint32_t j = 0; j < i; j++ ) {
        const uint8_t *b = rec->cand[j].hdr.fname;
        unsigned k = 0;
        while ( k < MZF_FILE_NAME_LENGTH && a[k] == b[k] && a[k] != MZDSK_QD_NAME_TERMINATOR ) k++;
        if ( k == MZF_FILE_NAME_LENGTH || a[k] == b[k] ) return j + 1;
    }
    return 0;
}


/**
 * @brief Převede offsety kandidátů ze stopy na offsety v souboru obrazu.
 *
 * Přičte začátek stopy v souboru (u QDF 16 B hlavičky). Všechny výpisy recover
 * tak mají offsety ve stejné soustavě jako přeskočené bloky, patch
 * a export-range.
 *
 * @param doc Dokument, ze kterého `rec` vznikl.
 * @param rec Výsledek záchranného rozboru (nemění se).
 * @return Kopie kandidátů s offsety v souboru (uvolní volající free()), nebo
 *         NULL při nedostatku paměti. Jen pro výpis: mzdsk_qd_recover_build()
 *         potřebuje původní offsety ve stopě.
 */
static st_MZDSK_QD_CANDIDATE* recover_file_offsets ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_RECOVER *rec ) {
    st_MZDSK_QD_CANDIDATE *c = malloc ( ( (size_t) rec->n_cand + 1 ) * sizeof ( *c ) );
    if ( c == NULL ) return NULL;
    const uint8_t *track = qd_image_track ( &doc->img, NULL );
    uint32_t base = ( track != NULL ) ? (uint32_t) ( track - doc->img.data ) : 0;
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
        c[i] = rec->cand[i];
        c[i].sync_offset += base;
        c[i].header_offset += base;
        c[i].body_offset += base;
    }
    return c;
}


/**
 * @brief Klíč stavu `lost` přeskočeného bloku pro JSON a CSV.
 *
 * @param lost Stav.
 * @return "known", "uncertain", "repeated" nebo "unknown".
 */
static const char* lost_key ( en_MZDSK_QD_LOST lost ) {
    switch ( lost ) {
        case MZDSK_QD_LOST_KNOWN: return "known";
        case MZDSK_QD_LOST_UNCERTAIN: return "uncertain";
        case MZDSK_QD_LOST_REPEATED: return "repeated";
        case MZDSK_QD_LOST_NONE: break;
    }
    return "unknown";
}


/**
 * @brief Jméno souboru, kterému přeskočený blok patřil, v kódování --charset.
 *
 * @param s    Přeskočený blok.
 * @param out  Výstup; "", když jméno není přečtené z hlavičky.
 * @param size Velikost výstupu.
 */
static void lost_name_text ( const st_MZDSK_QD_SKIPPED *s, char *out, size_t size ) {
    out[0] = '\0';
    if ( s->lost == MZDSK_QD_LOST_KNOWN || s->lost == MZDSK_QD_LOST_REPEATED ) name_to_text ( s->fname, out, size );
}


/**
 * @brief Vypíše souhrn ztrát: kolik souborů zachránit jde, kolik prokazatelně ne a zda nějaké mohou chybět.
 *
 * Nula ztracených se uvede, jen když žádný přeskočený blok nemá neznámý
 * obsah, podle počtu žádné bloky nechybějí a mimo nalezené soubory nejsou
 * neznámé bajty; jinak je známý počet ztracených dolní mez.
 *
 * @param rec Výsledek záchranného rozboru.
 */
static void print_recover_summary ( const st_MZDSK_QD_RECOVER *rec ) {
    const bool missing = rec->n_missing > 0 || rec->n_unknown > 0;
    const char *more = "";
    if ( missing && rec->n_unsure > 0 ) more = " Other files may be missing or in skipped blocks; see Check.";
    else if ( missing ) more = " Other files may be missing; see Check.";
    else if ( rec->n_unsure > 0 ) more = " Skipped blocks may contain other files.";
    printf ( "\nFiles that can be saved: %u", (unsigned) rec->n_cand );
    if ( more[0] == '\0' ) printf ( ", files that cannot: %u", (unsigned) rec->n_lost );
    else if ( rec->n_lost > 0 ) printf ( ", files that cannot: at least %u", (unsigned) rec->n_lost );
    printf ( ".%s\n\n", more );
}


/**
 * @brief Vypíše nalezené soubory, přeskočené bloky a souhrn ztrát jako text.
 *
 * "File offset" je v obou tabulkách začátek bloku (synchronizace) jako v `blocks`.
 *
 * @param rec Výsledek s offsety v souboru obrazu (recover_file_offsets()).
 */
static void print_recover_text ( const st_MZDSK_QD_RECOVER *rec ) {
    printf ( "\nFiles found: %u\n", (unsigned) rec->n_cand );
    int width = QDT_NAME_COLS;
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) width = name_column_grow ( width, rec->cand[i].hdr.fname );
    if ( rec->n_cand > 0 ) {
        print_file_table_header ( width, "Type  Size   Start  Exec   File offset  Note",
                                  "----  -----  -----  -----  -----------  ----" );
    }
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
        const st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
        char name[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( c->hdr.fname, name, sizeof ( name ) );
        printf ( "  %-3u ", (unsigned) ( i + 1 ) );
        print_name_column ( name, width );
        printf ( "  %02X    %-5u  %04X   %04X   %-11u  ", c->hdr.ftype, (unsigned) c->hdr.fsize, c->hdr.fstrt, c->hdr.fexec, (unsigned) c->sync_offset );
        const char *sep = "";
        if ( c->resynced ) {
            printf ( "found by search" );
            sep = ", ";
        } else if ( !c->in_count ) {
            printf ( "after the count" );
            sep = ", ";
        }
        uint32_t same = recover_same_name ( rec, i );
        if ( same ) printf ( "%ssame name as %u", sep, (unsigned) same );
        printf ( "\n" );
    }
    if ( rec->n_skip > 0 ) {
        uint32_t hidden = 0;
        for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
            if ( rec->skip[i].block == MZDSK_QD_BLOCK_NONE ) hidden++;
        }
        printf ( "\nSkipped blocks: %u", (unsigned) ( rec->n_skip - hidden ) );
        if ( hidden > 0 ) printf ( ", file headers inside other data: %u", (unsigned) hidden );
        printf ( " (their content is not recovered; see 'export-range')\n" );
        printf ( "  Block  File offset  Size   Tail      %-44s  File\n", "Reason" );
        printf ( "  -----  -----------  -----  --------  --------------------------------------------  ----\n" );
        for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
            const st_MZDSK_QD_SKIPPED *s = &rec->skip[i];
            char name[MZF_FNAME_UTF8_BUF_SIZE], block[16] = "-";
            lost_name_text ( s, name, sizeof ( name ) );
            if ( s->block != MZDSK_QD_BLOCK_NONE ) snprintf ( block, sizeof ( block ), "%u", (unsigned) s->block );
            printf ( "  %-5s  %-11u  %-5u  %-8s  %-44s  %s", block, (unsigned) s->offset, (unsigned) s->size,
                     tail_text ( s->tail ), mzdsk_qd_skip_string ( s->reason ),
                     s->lost == MZDSK_QD_LOST_NONE ? "-" : s->lost == MZDSK_QD_LOST_UNCERTAIN ? "not certain" : name );
            if ( s->same_as ) printf ( " (same header as file %u)", (unsigned) s->same_as );
            else if ( s->lost == MZDSK_QD_LOST_REPEATED ) printf ( " (same header as another skipped block)" );
            printf ( "\n" );
        }
    }
    print_recover_summary ( rec );
}


/**
 * @brief Vypíše nalezené soubory a přeskočené bloky jako JSON.
 *
 * Pole odpovídají st_MZDSK_QD_CANDIDATE a st_MZDSK_QD_SKIPPED, všechny offsety
 * jsou ale v souboru obrazu: `header_offset` a `body_offset` ukazují na
 * značku bloku, `offset` souboru i přeskočeného bloku na začátek
 * synchronizace (u souboru bloku hlavičky).
 * `same_name_as` je číslo dřívějšího souboru, nebo 0. `file` přeskočeného
 * bloku je jméno jeho souboru, prázdné, když `file_state` není "known" ani
 * "repeated". `same_header_as` je u "repeated" číslo souboru se stejnou
 * hlavičkou, jinak 0 (i "repeated" s hlavičkou jiného ztraceného souboru);
 * `may_hold_file` = s blokem se mohl ztratit soubor,
 * o kterém nejde nic říct. `block` hlavičky uvnitř jiných dat je -1.
 * `missing_blocks` a `unknown_bytes` na konci jsou `n_missing` a `n_unknown`
 * celého obrazu: nenulové = další soubory mohly zmizet beze stopy v `skipped`.
 *
 * @param rec Výsledek s offsety v souboru obrazu (recover_file_offsets()).
 */
static void print_recover_json ( const st_MZDSK_QD_RECOVER *rec ) {
    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, OUTFMT_JSON );
    outfmt_doc_begin ( &ctx );
    outfmt_array_begin ( &ctx, "files" );
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
        const st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
        char name[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( c->hdr.fname, name, sizeof ( name ) );
        outfmt_item_begin ( &ctx );
        outfmt_field_uint ( &ctx, "index", i + 1 );
        outfmt_field_str ( &ctx, "name", name );
        outfmt_field_hex8 ( &ctx, "type", c->hdr.ftype );
        outfmt_field_uint ( &ctx, "size", c->hdr.fsize );
        outfmt_field_hex16 ( &ctx, "start", c->hdr.fstrt );
        outfmt_field_hex16 ( &ctx, "exec", c->hdr.fexec );
        outfmt_field_uint ( &ctx, "header_offset", c->header_offset );
        outfmt_field_uint ( &ctx, "body_offset", c->body_offset );
        outfmt_field_bool ( &ctx, "in_count", c->in_count );
        outfmt_field_bool ( &ctx, "resynced", c->resynced );
        outfmt_field_uint ( &ctx, "same_name_as", recover_same_name ( rec, i ) );
        outfmt_field_uint ( &ctx, "offset", c->sync_offset );
        outfmt_item_end ( &ctx );
    }
    outfmt_array_end ( &ctx );
    outfmt_array_begin ( &ctx, "skipped" );
    for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
        const st_MZDSK_QD_SKIPPED *s = &rec->skip[i];
        outfmt_item_begin ( &ctx );
        outfmt_field_int ( &ctx, "block", s->block == MZDSK_QD_BLOCK_NONE ? -1 : (long) s->block );
        outfmt_field_uint ( &ctx, "offset", s->offset );
        outfmt_field_uint ( &ctx, "size", s->size );
        outfmt_field_str ( &ctx, "tail", tail_text ( s->tail ) );
        outfmt_field_str ( &ctx, "reason", skip_reason_key ( s->reason ) );
        char lost[MZF_FNAME_UTF8_BUF_SIZE];
        lost_name_text ( s, lost, sizeof ( lost ) );
        outfmt_field_str ( &ctx, "file", lost );
        outfmt_field_str ( &ctx, "file_state", lost_key ( s->lost ) );
        outfmt_field_uint ( &ctx, "same_header_as", s->same_as );
        outfmt_field_bool ( &ctx, "may_hold_file", s->unsure );
        outfmt_item_end ( &ctx );
    }
    outfmt_array_end ( &ctx );
    outfmt_kv_uint ( &ctx, "missing_blocks", rec->n_missing );
    outfmt_kv_uint ( &ctx, "unknown_bytes", rec->n_unknown );
    outfmt_doc_end ( &ctx );
}


/**
 * @brief Vypíše nalezené soubory a přeskočené bloky jako jednu tabulku CSV.
 *
 * První sloupec `kind` je `file` nebo `skipped`; sloupce, které pro druh
 * řádku neplatí, jsou prázdné. Offsety jsou v souboru obrazu: `offset` je
 * začátek bloku (synchronizace, u souboru bloku hlavičky), `header_offset`
 * a `body_offset` značky bloků souboru. Sloupce `file`, `file_state`,
 * `same_header_as` a `may_hold_file` platí jen pro přeskočený blok (jako
 * v JSON); `number` hlavičky uvnitř jiných dat je prázdné. Za nimi je jen při
 * nenulovém počtu řádek druhu `missing_blocks` a `unknown_bytes` s počtem
 * v `number` a ostatními sloupci prázdnými.
 *
 * @param rec Výsledek s offsety v souboru obrazu (recover_file_offsets()).
 */
static void print_recover_csv ( const st_MZDSK_QD_RECOVER *rec ) {
    static const char *hdr[] = { "kind", "number", "offset", "size", "body_offset", "name", "type", "start", "exec",
                                 "in_count", "resynced", "same_name_as", "tail", "reason", "file", "file_state", "header_offset",
                                 "same_header_as", "may_hold_file" };
    st_OUTFMT_CTX ctx;
    outfmt_init ( &ctx, OUTFMT_CSV );
    outfmt_csv_header ( &ctx, hdr, (int) ( sizeof ( hdr ) / sizeof ( hdr[0] ) ) );
    outfmt_doc_begin ( &ctx );
    outfmt_array_begin ( &ctx, "rows" );
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
        const st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
        char name[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( c->hdr.fname, name, sizeof ( name ) );
        outfmt_item_begin ( &ctx );
        outfmt_field_str ( &ctx, "kind", "file" );
        outfmt_field_uint ( &ctx, "number", i + 1 );
        outfmt_field_uint ( &ctx, "offset", c->sync_offset );
        outfmt_field_uint ( &ctx, "size", c->hdr.fsize );
        outfmt_field_uint ( &ctx, "body_offset", c->body_offset );
        outfmt_field_str ( &ctx, "name", name );
        outfmt_field_hex8 ( &ctx, "type", c->hdr.ftype );
        outfmt_field_hex16 ( &ctx, "start", c->hdr.fstrt );
        outfmt_field_hex16 ( &ctx, "exec", c->hdr.fexec );
        outfmt_field_bool ( &ctx, "in_count", c->in_count );
        outfmt_field_bool ( &ctx, "resynced", c->resynced );
        outfmt_field_uint ( &ctx, "same_name_as", recover_same_name ( rec, i ) );
        outfmt_field_str ( &ctx, "tail", "" );
        outfmt_field_str ( &ctx, "reason", "" );
        outfmt_field_str ( &ctx, "file", "" );
        outfmt_field_str ( &ctx, "file_state", "" );
        outfmt_field_uint ( &ctx, "header_offset", c->header_offset );
        outfmt_field_str ( &ctx, "same_header_as", "" );
        outfmt_field_str ( &ctx, "may_hold_file", "" );
        outfmt_item_end ( &ctx );
    }
    for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
        const st_MZDSK_QD_SKIPPED *s = &rec->skip[i];
        outfmt_item_begin ( &ctx );
        outfmt_field_str ( &ctx, "kind", "skipped" );
        if ( s->block == MZDSK_QD_BLOCK_NONE ) outfmt_field_str ( &ctx, "number", "" );
        else outfmt_field_uint ( &ctx, "number", s->block );
        outfmt_field_uint ( &ctx, "offset", s->offset );
        outfmt_field_uint ( &ctx, "size", s->size );
        /* body_offset až same_name_as platí jen pro soubor */
        for ( int k = 4; k < 12; k++ ) outfmt_field_str ( &ctx, hdr[k], "" );
        outfmt_field_str ( &ctx, "tail", tail_text ( s->tail ) );
        outfmt_field_str ( &ctx, "reason", skip_reason_key ( s->reason ) );
        char lost[MZF_FNAME_UTF8_BUF_SIZE];
        lost_name_text ( s, lost, sizeof ( lost ) );
        outfmt_field_str ( &ctx, "file", lost );
        outfmt_field_str ( &ctx, "file_state", lost_key ( s->lost ) );
        outfmt_field_str ( &ctx, "header_offset", "" );
        outfmt_field_uint ( &ctx, "same_header_as", s->same_as );
        outfmt_field_bool ( &ctx, "may_hold_file", s->unsure );
        outfmt_item_end ( &ctx );
    }
    const struct { const char *kind; uint32_t n; } traces[] = { { "missing_blocks", rec->n_missing }, { "unknown_bytes", rec->n_unknown } };
    for ( int i = 0; i < 2; i++ ) {
        if ( traces[i].n == 0 ) continue;
        outfmt_item_begin ( &ctx );
        outfmt_field_str ( &ctx, "kind", traces[i].kind );
        outfmt_field_uint ( &ctx, "number", traces[i].n );
        for ( size_t k = 2; k < sizeof ( hdr ) / sizeof ( hdr[0] ); k++ ) outfmt_field_str ( &ctx, hdr[k], "" );
        outfmt_item_end ( &ctx );
    }
    outfmt_array_end ( &ctx );
    outfmt_doc_end ( &ctx );
}


/**
 * @brief Rozebere --pick na vybrané kandidáty v zadaném pořadí.
 *
 * Bez --pick se vyberou všichni. Čísla od 1 oddělená čárkami, každé jen
 * jednou, prázdná položka je chyba.
 *
 * @param rec Výsledek záchranného rozboru s aspoň jedním kandidátem.
 * @param n   Výstup: počet vybraných.
 * @return Pole kopií kandidátů (uvolní volající free()), nebo NULL s hlášením.
 */
static st_MZDSK_QD_CANDIDATE* recover_pick ( const st_MZDSK_QD_RECOVER *rec, uint32_t *n ) {
    *n = 0;
    st_MZDSK_QD_CANDIDATE *pick = malloc ( (size_t) rec->n_cand * sizeof ( *pick ) );
    bool *used = calloc ( rec->n_cand, sizeof ( *used ) );
    bool ok = ( pick != NULL && used != NULL );
    if ( !ok ) {
        fprintf ( stderr, "Error: Out of memory\n" );
    } else if ( g_opt.pick == NULL ) {
        memcpy ( pick, rec->cand, (size_t) rec->n_cand * sizeof ( *pick ) );
        *n = rec->n_cand;
    } else {
        const char *p = g_opt.pick;
        while ( ok ) {
            char item[16];
            size_t len = strcspn ( p, "," );
            uint32_t v = 0;
            ok = ( len < sizeof ( item ) );
            if ( ok ) {
                memcpy ( item, p, len );
                item[len] = '\0';
                ok = number_from_text ( item, rec->n_cand, &v ) && v >= 1;
            }
            if ( !ok ) {
                fprintf ( stderr, "Error: Invalid --pick '%s' (use numbers of found files 1-%u separated by commas)\n",
                          g_opt.pick, (unsigned) rec->n_cand );
            } else if ( used[v - 1] ) {
                fprintf ( stderr, "Error: File %u is listed more than once in --pick\n", (unsigned) v );
                ok = false;
            } else {
                used[v - 1] = true;
                pick[( *n )++] = rec->cand[v - 1];
            }
            if ( p[len] == '\0' ) break;
            p += len + 1;
        }
    }
    free ( used );
    if ( !ok ) {
        free ( pick );
        return NULL;
    }
    return pick;
}


/**
 * @brief Sestaví obraz z vybraných kandidátů a zapíše ho (nebo jen ověří při --dry-run).
 *
 * @param doc Zdrojový dokument.
 * @param rec Výsledek záchranného rozboru.
 * @param fmt Formát výsledku.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int recover_write ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_RECOVER *rec, en_QD_FORMAT fmt ) {
    uint32_t n = 0;
    st_MZDSK_QD_CANDIDATE *pick = recover_pick ( rec, &n );
    if ( pick == NULL ) return EXIT_FAILURE;

    st_QD_IMAGE out;
    en_MZDSK_QD_RES res = mzdsk_qd_recover_build ( doc, pick, n, fmt, &out );
    free ( pick );
    int ret = EXIT_SUCCESS;
    if ( res == MZDSK_QD_ERR_LIMIT ) {
        /* výpis kandidátů má smysl i tak, výběr zúží --pick */
        fprintf ( stderr, "%s: The selected files do not fit on one Quick Disk (use --pick to select fewer files)\n",
                  g_opt.dry_run ? "Warning" : "Error" );
        ret = g_opt.dry_run ? EXIT_SUCCESS : EXIT_FAILURE;
    } else if ( res != MZDSK_QD_OK ) {
        report_res ( "Recover", res, NULL );
        ret = EXIT_FAILURE;
    } else if ( !g_opt.dry_run ) {
        ret = write_new_image ( &out, g_opt.out );
        if ( ret == EXIT_SUCCESS ) printf ( "Recovered %u of %u file(s)\n", (unsigned) n, (unsigned) rec->n_cand );
    }
    qd_image_free ( &out );
    return ret;
}


/**
 * @brief Příkaz recover: zachrání čitelné soubory do nového obrazu (RB4).
 *
 * Najde soubory i při porušeném počtu nebo délkách bloků. --dry-run jen
 * vypíše kandidáty a přeskočené bloky (`-o text|json|csv`), jinak je potřeba
 * --out. Zdroj se nikdy nemění.
 *
 * @param doc  Dokument (nemusí být čistý).
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS / EXIT_FAILURE (i když se žádný soubor nenašel
 *         a nejde o --dry-run).
 */
static int cmd_recover ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    en_QD_FORMAT fmt = doc->img.format;
    if ( g_opt.format != NULL && !parse_format ( "--format", g_opt.format, &fmt ) ) return EXIT_FAILURE;
    if ( !g_opt.dry_run && !require_out ( "recover" ) ) return EXIT_FAILURE;
    if ( g_opt.out != NULL && !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    st_MZDSK_QD_RECOVER rec;
    en_MZDSK_QD_RES res = mzdsk_qd_recover_scan ( doc, &rec );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Recover", res, NULL );
        return EXIT_FAILURE;
    }
    st_MZDSK_QD_RECOVER shown = rec;
    shown.cand = recover_file_offsets ( doc, &rec );
    if ( shown.cand == NULL ) {
        fprintf ( stderr, "Error: Out of memory\n" );
        mzdsk_qd_recover_free ( &rec );
        return EXIT_FAILURE;
    }
    if ( g_opt.outfmt == OUTFMT_JSON ) print_recover_json ( &shown );
    else if ( g_opt.outfmt == OUTFMT_CSV ) print_recover_csv ( &shown );
    else print_recover_text ( &shown );
    fflush ( stdout );
    free ( shown.cand );

    int ret = EXIT_SUCCESS;
    if ( rec.n_cand > 0 ) {
        ret = recover_write ( doc, &rec, fmt );
    } else if ( !g_opt.dry_run ) {
        fprintf ( stderr, "Error: No files to recover were found\n" );
        ret = EXIT_FAILURE;
    }
    if ( g_opt.dry_run && ret == EXIT_SUCCESS && g_opt.outfmt == OUTFMT_TEXT ) printf ( "Dry run: nothing was written.\n" );
    mzdsk_qd_recover_free ( &rec );
    return ret;
}


/* =========================================================================
 * MZT a surová data
 * ========================================================================= */


/**
 * @brief Vypíše chybu importu MZT; u chyby jednoho záznamu jeho číslo od 1 a jméno.
 *
 * Předpona je "Put file N of the MZT ('JMÉNO')". Doplní, že se obraz nezměnil.
 *
 * @param doc Dokument (kvůli lib_err).
 * @param data Obsah souboru MZT.
 * @param mzt Záznamy z mzdsk_qd_mzt_parse().
 * @param rep Zpráva importu.
 * @param res Výsledek importu.
 */
static void report_mzt_error ( const st_MZDSK_QD_DOC *doc, const uint8_t *data, const st_MZDSK_QD_MZT *mzt,
                               const st_MZDSK_QD_MZT_REPORT *rep, en_MZDSK_QD_RES res ) {
    char what[MZF_FNAME_UTF8_BUF_SIZE + 64] = "Put MZT";
    if ( rep->failed_record < mzt->n ) {
        /* bajt 00h hlavičky MZF je typ, od 01h je 17 B jména */
        char shown[MZF_FNAME_UTF8_BUF_SIZE];
        name_to_text ( data + mzt->offset[rep->failed_record] + 1, shown, sizeof ( shown ) );
        snprintf ( what, sizeof ( what ), "Put file %u of the MZT ('%s')", (unsigned) ( rep->failed_record + 1 ), shown );
    }
    report_res ( what, res, doc );
    if ( res == MZDSK_QD_ERR_EXISTS ) fprintf ( stderr, "Use --auto-rename to add it under another name. " );
    fprintf ( stderr, "No file was added.\n" );
}


/**
 * @brief Příkaz put-mzt: přidá všechny soubory z MZT a uloží obraz (vše, nebo nic; RB5).
 *
 * Ohlásí přeskočené hlavičky rychlosti CMTSPEED a soubory, které přišly
 * o konec komentáře MZF.
 *
 * @param doc  Dokument; musí být čistý.
 * @param path Cesta k obrazu.
 * @param file Cesta k MZT.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_put_mzt ( st_MZDSK_QD_DOC *doc, const char *path, const char *file ) {
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    uint8_t *data = NULL;
    uint32_t size = 0;
    if ( !read_input ( file, MZDSK_QD_LOAD_MAX, &data, &size ) ) return EXIT_FAILURE;

    st_MZDSK_QD_MZT mzt;
    en_MZDSK_QD_ITEM *act = NULL;
    en_MZDSK_QD_RES res = mzdsk_qd_mzt_parse ( data, size, &mzt );
    if ( res == MZDSK_QD_ERR_FORMAT ) {
        fprintf ( stderr, "Error: '%s' is not a valid MZT file (it must be MZF files one after another with nothing after the last one)\n", file );
    } else if ( res == MZDSK_QD_OK && g_opt.auto_rename ) {
        act = malloc ( (size_t) mzt.n * sizeof ( *act ) );
        if ( act == NULL ) res = MZDSK_QD_ERR_LIB;
        for ( uint32_t i = 0; act != NULL && i < mzt.n; i++ ) act[i] = MZDSK_QD_ITEM_RENAME;
    }
    if ( res != MZDSK_QD_OK ) {
        if ( res != MZDSK_QD_ERR_FORMAT ) report_res ( "Put MZT", res, NULL );
        mzdsk_qd_mzt_free ( &mzt );
        free ( data );
        return EXIT_FAILURE;
    }

    uint32_t before = doc->dir.n_entries;
    st_MZDSK_QD_MZT_REPORT rep;
    res = mzdsk_qd_put_mzt ( doc, data, size, g_opt.rom_types ? QD_CONV_ROM_TYPES : QD_CONV_PLAIN, act, &rep );
    if ( res != MZDSK_QD_OK ) report_mzt_error ( doc, data, &mzt, &rep, res );
    uint32_t speed = mzt.skipped_speed;
    free ( act );
    mzdsk_qd_mzt_free ( &mzt );
    free ( data );
    if ( res != MZDSK_QD_OK || save_in_place ( doc, path ) != EXIT_SUCCESS ) return EXIT_FAILURE;

    printf ( "Added %u file(s) from '%s':\n", (unsigned) rep.added, file );
    print_file_list ( doc, before );
    if ( speed ) printf ( "Skipped %u tape speed header(s) CMTSPEED\n", (unsigned) speed );
    if ( rep.lost_comment ) {
        printf ( "Note: %u file(s) lost the end of the MZF comment, a Quick Disk header keeps only its first 38 bytes\n",
                 (unsigned) rep.lost_comment );
    }
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz get-mzt: zapíše vybrané (nebo všechny) soubory do jednoho MZT.
 *
 * Soubory jdou v pořadí disku bez ohledu na pořadí argumentů. Funguje i nad
 * obrazem s nálezy, poškozený soubor ve výběru je chyba.
 *
 * @param doc  Dokument.
 * @param path Cesta k obrazu.
 * @param nargs Počet argumentů; 0 = všechny soubory.
 * @param args Argumenty `<#|NAME>`.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_get_mzt ( const st_MZDSK_QD_DOC *doc, const char *path, int nargs, char **args ) {
    if ( !require_out ( "get-mzt" ) ) return EXIT_FAILURE;
    /* výpis obrazu s neplatným počtem může mít o položku víc než QD_DIR_FILES_MAX */
    uint32_t idxs[QD_DIR_FILES_MAX + 1];
    if ( !resolve_files ( doc, nargs, args, idxs ) ) return EXIT_FAILURE;
    uint32_t n = (uint32_t) nargs;
    if ( n == 0 ) {
        if ( !doc->dir_ok || doc->dir.n_entries == 0 ) {
            fprintf ( stderr, "Error: There are no files to extract on the image\n" );
            return EXIT_FAILURE;
        }
        for ( ; n < doc->dir.n_entries && n <= QD_DIR_FILES_MAX; n++ ) idxs[n] = n;
    }
    if ( !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    uint32_t lost_extra = 0;
    errno = 0;
    en_MZDSK_QD_RES res = mzdsk_qd_export_mzt ( doc, idxs, n, g_opt.out, &lost_extra );
    if ( res == MZDSK_QD_ERR_IO ) {
        fprintf ( stderr, "Error: Could not write file '%s': %s\n", g_opt.out, strerror ( errno ? errno : EIO ) );
        return EXIT_FAILURE;
    }
    if ( res == MZDSK_QD_ERR_ENTRY_DAMAGED ) {
        for ( uint32_t i = 0; i < n; i++ ) {
            if ( doc->dir.entries[idxs[i]].flags ) {
                fprintf ( stderr, "Error: File %u is damaged and cannot be extracted\n", (unsigned) ( idxs[i] + 1 ) );
            }
        }
        fprintf ( stderr, "Nothing was written; list only undamaged files.\n" );
        return EXIT_FAILURE;
    }
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Get MZT", res, doc );
        return EXIT_FAILURE;
    }
    printf ( "Extracted %u file(s) in disk order -> %s\n", (unsigned) n, g_opt.out );
    if ( lost_extra ) {
        printf ( "Note: %u file(s) have non-zero header bytes 12h or 13h, which MZF cannot store\n", (unsigned) lost_extra );
    }
    return EXIT_SUCCESS;
}


/**
 * @brief Příkaz put-raw: přidá obsah běžného souboru s hlavičkou podle voleb (RB6).
 *
 * --name je povinné, výchozí typ je 01h a obě adresy 1200h (jako v GUI).
 *
 * @param doc  Dokument; musí být čistý.
 * @param path Cesta k obrazu.
 * @param file Cesta k datům, nejvýš 65 535 B.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_put_raw ( st_MZDSK_QD_DOC *doc, const char *path, const char *file ) {
    uint32_t type = QDT_RAW_TYPE, start = QDT_RAW_ADDR, exec = QDT_RAW_ADDR;
    if ( g_opt.name == NULL ) {
        fprintf ( stderr, "Error: put-raw needs --name NAME\n" );
        return EXIT_FAILURE;
    }
    if ( g_opt.type != NULL && !parse_number ( "--type", g_opt.type, 0xff, &type ) ) return EXIT_FAILURE;
    if ( g_opt.start != NULL && !parse_number ( "--start", g_opt.start, 0xffff, &start ) ) return EXIT_FAILURE;
    if ( g_opt.exec != NULL && !parse_number ( "--exec", g_opt.exec, 0xffff, &exec ) ) return EXIT_FAILURE;
    if ( !require_clean ( doc ) ) return EXIT_FAILURE;
    uint8_t nm[MZDSK_QD_NAME_SIZE];
    bool renamed = false;
    if ( !name_from_option ( nm ) || !auto_rename ( doc, nm, &renamed ) ) return EXIT_FAILURE;

    uint8_t *data = NULL;
    uint32_t size = 0;
    if ( !read_input ( file, QDT_RAW_MAX, &data, &size ) ) return EXIT_FAILURE;
    en_MZDSK_QD_RES res = mzdsk_qd_put_raw ( doc, nm, (uint8_t) type, (uint16_t) start, (uint16_t) exec, data, size );
    free ( data );
    return finish_put ( doc, path, res, nm, size, renamed );
}


/* =========================================================================
 * Expertní příkazy (vždy do nového souboru, RB7)
 * ========================================================================= */


/**
 * @brief Rozebere řetězec hexadecimálních bajtů ("A5 16", "A516").
 *
 * Skupiny číslic smí dělit mezery a tabulátory, každá skupina má sudý počet
 * číslic. Při chybě vypíše hlášení.
 *
 * @param text Text.
 * @param n Výstup: počet bajtů (aspoň 1).
 * @return Buffer (uvolní volající free()), nebo NULL.
 */
static uint8_t* parse_hex_bytes ( const char *text, uint32_t *n ) {
    *n = 0;
    uint8_t *buf = malloc ( strlen ( text ) / 2 + 1 );
    if ( buf == NULL ) {
        fprintf ( stderr, "Error: Out of memory\n" );
        return NULL;
    }
    for ( const char *p = text; ; ) {
        p += strspn ( p, " \t" );
        if ( *p == '\0' ) break;
        int hi = hex_digit ( p[0] );
        int lo = ( hi >= 0 ) ? hex_digit ( p[1] ) : -1;
        if ( lo < 0 ) {
            *n = 0;
            break;
        }
        buf[( *n )++] = (uint8_t) ( hi * 16 + lo );
        p += 2;
    }
    if ( *n == 0 ) {
        fprintf ( stderr, "Error: Invalid --hex '%s' (use pairs of hexadecimal digits, e.g. \"A5 16\")\n", text );
        free ( buf );
        return NULL;
    }
    return buf;
}


/**
 * @brief Příkaz patch: přepíše v kopii obrazu zadané bajty.
 *
 * Offset je v souboru obrazu. CRC bloků se nepřepočítávají (viz fix-crc).
 * Výstup nesmí být ani soubor z --from (stejná kontrola identity jako u zdroje).
 *
 * @param doc  Dokument (nemusí být čistý), nemění se.
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_patch ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    uint32_t off;
    if ( !require_out ( "patch" ) || !require_number ( "patch", "--offset", g_opt.offset, &off ) ) return EXIT_FAILURE;
    if ( ( g_opt.hex == NULL ) == ( g_opt.from == NULL ) ) {
        fprintf ( stderr, "Error: patch needs either --hex \"BYTES\" or --from FILE\n" );
        return EXIT_FAILURE;
    }
    if ( g_opt.from != NULL && mzdsk_qd_fs_same_target ( g_opt.from, g_opt.out ) ) {
        fprintf ( stderr, "Error: --out and --from are the same file. Choose another output file.\n" );
        return EXIT_FAILURE;
    }
    if ( !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    uint8_t *bytes = NULL;
    uint32_t n = 0;
    if ( g_opt.hex != NULL ) {
        bytes = parse_hex_bytes ( g_opt.hex, &n );
        if ( bytes == NULL ) return EXIT_FAILURE;
    } else {
        if ( !read_input ( g_opt.from, MZDSK_QD_LOAD_MAX, &bytes, &n ) ) return EXIT_FAILURE;
        if ( n == 0 ) {
            fprintf ( stderr, "Error: '%s' is empty\n", g_opt.from );
            free ( bytes );
            return EXIT_FAILURE;
        }
    }
    if ( !check_range ( doc, off, n ) ) {
        free ( bytes );
        return EXIT_FAILURE;
    }
    st_QD_IMAGE out;
    en_MZDSK_QD_RES res = mzdsk_qd_patch ( doc, off, bytes, n, &out );
    free ( bytes );
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Patch", res, NULL );
        return EXIT_FAILURE;
    }
    printf ( "Patched %u byte(s) at file offset %u (%Xh); block CRCs were not updated\n", (unsigned) n, (unsigned) off,
             (unsigned) off );
    int ret = write_new_image ( &out, g_opt.out );
    qd_image_free ( &out );
    return ret;
}


/**
 * @brief Příkaz fix-crc: přepočítá v kopii obrazu QDF CRC jednoho bloku.
 *
 * @param doc  Dokument (nemusí být čistý), nemění se.
 * @param path Cesta k obrazu.
 * @param arg  Číslo bloku od 0 (jako v `blocks`).
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_fix_crc ( const st_MZDSK_QD_DOC *doc, const char *path, const char *arg ) {
    uint32_t block;
    if ( !require_out ( "fix-crc" ) || !parse_number ( "BLOCK", arg, UINT32_MAX, &block ) ) return EXIT_FAILURE;
    if ( !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    st_QD_IMAGE out;
    uint16_t stored, computed;
    en_MZDSK_QD_RES res = mzdsk_qd_fix_crc ( doc, block, &out, &stored, &computed );
    if ( res == MZDSK_QD_ERR_UNSUPPORTED ) {
        fprintf ( stderr, "Error: MZQ images store no CRC (blocks end with the text 'CRC'), there is nothing to fix\n" );
    } else if ( res == MZDSK_QD_ERR_INDEX && block >= doc->dir.layout.n_blocks ) {
        fprintf ( stderr, "Error: Block %u is out of range (the track has %u block(s), numbered from 0)\n",
                  (unsigned) block, (unsigned) doc->dir.layout.n_blocks );
    } else if ( res == MZDSK_QD_ERR_INDEX && block == 0 ) {
        fprintf ( stderr, "Error: Block 0 is not a block count, its CRC cannot be fixed. Use 'recover --out FILE' to save the files.\n" );
    } else if ( res == MZDSK_QD_ERR_INDEX ) {
        fprintf ( stderr, "Error: Block %u runs past the end of the track, its CRC cannot be fixed\n", (unsigned) block );
    } else if ( res != MZDSK_QD_OK ) {
        report_res ( "Fix CRC", res, NULL );
    }
    if ( res != MZDSK_QD_OK ) return EXIT_FAILURE;

    printf ( "Block %u: stored CRC %04Xh, computed CRC %04Xh%s\n", (unsigned) block, stored, computed,
             stored == computed ? " (already correct)" : "" );
    int ret = write_new_image ( &out, g_opt.out );
    qd_image_free ( &out );
    return ret;
}


/**
 * @brief Příkaz set-count: změní v kopii obrazu počet bloků v bloku počtu.
 *
 * Nepovolená hodnota se ohlásí s nejvyšší povolenou; bez bloku počtu odkáže
 * na recover.
 *
 * @param doc  Dokument (nemusí být čistý), nemění se.
 * @param path Cesta k obrazu.
 * @param arg  Nový počet bloků.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_set_count ( const st_MZDSK_QD_DOC *doc, const char *path, const char *arg ) {
    uint32_t count;
    if ( !require_out ( "set-count" ) || !parse_number ( "COUNT", arg, UINT32_MAX, &count ) ) return EXIT_FAILURE;
    if ( !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;

    st_QD_IMAGE out;
    st_MZDSK_QD_COUNT_FIX rep;
    /* hodnotu nad bajt zastoupí 0FFh: je taky nepovolená a model nejdřív ověří blok počtu */
    en_MZDSK_QD_RES res = mzdsk_qd_set_count ( doc, count > 0xff ? 0xff : (uint8_t) count, &out, &rep );
    if ( res == MZDSK_QD_ERR_NO_BLOCKS ) {
        fprintf ( stderr, "Error: The track has no block count to change. Use 'recover --out FILE' to save the files.\n" );
        return EXIT_FAILURE;
    }
    if ( res == MZDSK_QD_ERR_INDEX ) {
        /* blok počtu existuje, rozbor má tedy aspoň jeden blok */
        uint32_t after = doc->dir.layout.n_blocks - 1;
        uint32_t max = ( after < QD_COUNT_MAX ? after : QD_COUNT_MAX ) & ~1u;
        fprintf ( stderr, "Error: The block count must be even and at most %u (the track has %u block(s) after the count block)\n",
                  (unsigned) max, (unsigned) after );
        return EXIT_FAILURE;
    }
    if ( res != MZDSK_QD_OK ) {
        report_res ( "Set count", res, NULL );
        return EXIT_FAILURE;
    }
    printf ( "Block count: %u -> %u\n", rep.old_count, rep.new_count );
    if ( rep.added_to ) printf ( "  Blocks %u-%u are now counted\n", (unsigned) rep.added_from, (unsigned) rep.added_to );
    if ( rep.removed_to ) printf ( "  Blocks %u-%u are no longer counted\n", (unsigned) rep.removed_from, (unsigned) rep.removed_to );
    int ret = write_new_image ( &out, g_opt.out );
    qd_image_free ( &out );
    return ret;
}


/**
 * @brief Příkaz export-range: zapíše úsek souboru obrazu do souboru (RB9).
 *
 * @param doc  Dokument (nemusí být čistý).
 * @param path Cesta k obrazu.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int cmd_export_range ( const st_MZDSK_QD_DOC *doc, const char *path ) {
    uint32_t off, len;
    if ( !require_out ( "export-range" ) || !require_number ( "export-range", "--offset", g_opt.offset, &off ) ||
         !require_number ( "export-range", "--length", g_opt.length, &len ) ) return EXIT_FAILURE;
    if ( len == 0 ) {
        fprintf ( stderr, "Error: --length must be at least 1\n" );
        return EXIT_FAILURE;
    }
    if ( !check_range ( doc, off, len ) || !check_output ( path, g_opt.out ) ) return EXIT_FAILURE;
    errno = 0;
    if ( mzdsk_qd_fs_write_replace ( g_opt.out, doc->img.data + off, len, NULL, 0 ) != 0 ) {
        fprintf ( stderr, "Error: Could not write file '%s': %s\n", g_opt.out, strerror ( errno ? errno : EIO ) );
        return EXIT_FAILURE;
    }
    printf ( "Exported %u byte(s) from file offset %u (%Xh) -> %s\n", (unsigned) len, (unsigned) off, (unsigned) off, g_opt.out );
    return EXIT_SUCCESS;
}


/* =========================================================================
 * main
 * ========================================================================= */


/** @brief Identifikátory příkazů (tabulka g_cmds). */
typedef enum en_QDT_CMD {
    QDT_CMD_INFO = 0,               /**< info */
    QDT_CMD_DIR,                    /**< dir */
    QDT_CMD_BLOCKS,                 /**< blocks */
    QDT_CMD_CHECK,                  /**< check */
    QDT_CMD_GET,                    /**< get */
    QDT_CMD_PUT,                    /**< put */
    QDT_CMD_RENAME,                 /**< rename */
    QDT_CMD_DELETE,                 /**< delete */
    QDT_CMD_CREATE,                 /**< create (obraz nenačítá) */
    QDT_CMD_FORMAT,                 /**< format */
    QDT_CMD_CONVERT,                /**< convert */
    QDT_CMD_REORDER,                /**< reorder */
    QDT_CMD_REPLACE,                /**< replace */
    QDT_CMD_COMPACT,                /**< compact */
    QDT_CMD_RECOVER,                /**< recover */
    QDT_CMD_PUT_MZT,                /**< put-mzt */
    QDT_CMD_GET_MZT,                /**< get-mzt */
    QDT_CMD_PUT_RAW,                /**< put-raw */
    QDT_CMD_PATCH,                  /**< patch */
    QDT_CMD_FIX_CRC,                /**< fix-crc */
    QDT_CMD_SET_COUNT,              /**< set-count */
    QDT_CMD_EXPORT_RANGE,           /**< export-range */
} en_QDT_CMD;


/** @brief Příkaz umí -o json a csv vždy. */
#define QDT_F_OUTFMT        0x01u
/** @brief Příkaz umí -o json a csv s --dry-run. */
#define QDT_F_DRY_OUTFMT    0x02u
/** @brief Příkaz umí --dry-run. */
#define QDT_F_DRY           0x04u
/** @brief Příkaz umí --out. */
#define QDT_F_OUT           0x08u
/** @brief Příkaz otevře i nerozpoznaný obraz `.mzq` (load_unrecognised()). */
#define QDT_F_RESCUE        0x10u
/** @brief S QDT_F_RESCUE: příkaz nezávisí na rozboru stopy, otevře i `.qdf` bez podpisu. */
#define QDT_F_RAW_BYTES     0x20u
/** @brief Příkaz umí --force-protected. */
#define QDT_F_FORCE         0x100u
/** @brief Příkaz umí --pick. */
#define QDT_F_PICK          0x200u
/** @brief Příkaz umí --type, --start a --exec. */
#define QDT_F_HEADER        0x400u
/** @brief Příkaz umí --offset. */
#define QDT_F_OFFSET        0x800u
/** @brief Příkaz umí --length. */
#define QDT_F_LENGTH        0x1000u
/** @brief Příkaz umí --hex a --from. */
#define QDT_F_BYTES         0x2000u


/** @brief Popis příkazu: jméno, povolený počet argumentů a podporované volby. */
typedef struct st_QDT_CMD {
    const char *name;               /**< jméno na příkazové řádce */
    en_QDT_CMD id;                  /**< identifikátor */
    int nmin;                       /**< nejmenší počet argumentů za příkazem */
    int nmax;                       /**< největší počet argumentů za příkazem */
    unsigned flags;                 /**< kombinace QDT_F_* */
} st_QDT_CMD;


/** @brief Tabulka příkazů. */
static const st_QDT_CMD g_cmds[] = {
    { "info",         QDT_CMD_INFO,         0, 0, QDT_F_OUTFMT },
    { "dir",          QDT_CMD_DIR,          0, 0, QDT_F_OUTFMT },
    { "blocks",       QDT_CMD_BLOCKS,       0, 0, QDT_F_OUTFMT },
    { "check",        QDT_CMD_CHECK,        0, 0, QDT_F_OUTFMT },
    { "get",          QDT_CMD_GET,          1, 1, QDT_F_OUT },
    { "put",          QDT_CMD_PUT,          1, 1, 0 },
    { "rename",       QDT_CMD_RENAME,       2, 2, 0 },
    { "delete",       QDT_CMD_DELETE,       1, (int) QDT_MAX_DELETE, 0 },
    { "create",       QDT_CMD_CREATE,       0, 0, 0 },
    { "format",       QDT_CMD_FORMAT,       0, 0, 0 },
    { "convert",      QDT_CMD_CONVERT,      0, 0, QDT_F_OUT | QDT_F_DRY },
    { "reorder",      QDT_CMD_REORDER,      1, (int) QD_DIR_FILES_MAX, 0 },
    { "replace",      QDT_CMD_REPLACE,      2, 2, 0 },
    { "compact",      QDT_CMD_COMPACT,      0, 0, QDT_F_OUT | QDT_F_DRY | QDT_F_DRY_OUTFMT | QDT_F_RESCUE | QDT_F_FORCE },
    { "recover",      QDT_CMD_RECOVER,      0, 0, QDT_F_OUT | QDT_F_DRY | QDT_F_DRY_OUTFMT | QDT_F_RESCUE | QDT_F_PICK },
    { "put-mzt",      QDT_CMD_PUT_MZT,      1, 1, 0 },
    { "get-mzt",      QDT_CMD_GET_MZT,      0, (int) QD_DIR_FILES_MAX, QDT_F_OUT },
    { "put-raw",      QDT_CMD_PUT_RAW,      1, 1, QDT_F_HEADER },
    { "patch",        QDT_CMD_PATCH,        0, 0, QDT_F_OUT | QDT_F_RESCUE | QDT_F_RAW_BYTES | QDT_F_OFFSET | QDT_F_BYTES },
    { "fix-crc",      QDT_CMD_FIX_CRC,      1, 1, QDT_F_OUT | QDT_F_RESCUE },
    { "set-count",    QDT_CMD_SET_COUNT,    1, 1, QDT_F_OUT | QDT_F_RESCUE },
    { "export-range", QDT_CMD_EXPORT_RANGE, 0, 0, QDT_F_OUT | QDT_F_RESCUE | QDT_F_RAW_BYTES | QDT_F_OFFSET | QDT_F_LENGTH },
};


/**
 * @brief Odmítne -o json/csv, --dry-run, --out a volby zavedené ve verzi 1.3.0 u příkazu, který je nezná.
 *
 * Tiše přehlédnuté --dry-run nebo --out by znamenalo zápis do zdrojového
 * obrazu, se kterým volající nepočítá; přehlédnuté --start nebo --type zápis
 * jiné hlavičky, než jakou zadal. Starší volby (např. --name) se
 * z důvodu kompatibility nekontrolují.
 *
 * @param cmd Příkaz.
 * @return true = v pořádku, jinak chyba na stderr.
 */
static bool check_options ( const st_QDT_CMD *cmd ) {
    if ( g_opt.dry_run && !( cmd->flags & QDT_F_DRY ) ) {
        fprintf ( stderr, "Error: --dry-run is supported only by convert, compact and recover (not '%s')\n", cmd->name );
        return false;
    }
    const struct { const char *name; bool given; unsigned flag; } opts[] = {
        { "--out", g_opt.out != NULL, QDT_F_OUT },
        { "--force-protected", g_opt.force_protected, QDT_F_FORCE },
        { "--pick", g_opt.pick != NULL, QDT_F_PICK },
        { "--type", g_opt.type != NULL, QDT_F_HEADER },
        { "--start", g_opt.start != NULL, QDT_F_HEADER },
        { "--exec", g_opt.exec != NULL, QDT_F_HEADER },
        { "--offset", g_opt.offset != NULL, QDT_F_OFFSET },
        { "--length", g_opt.length != NULL, QDT_F_LENGTH },
        { "--hex", g_opt.hex != NULL, QDT_F_BYTES },
        { "--from", g_opt.from != NULL, QDT_F_BYTES },
    };
    for ( size_t i = 0; i < sizeof ( opts ) / sizeof ( opts[0] ); i++ ) {
        if ( opts[i].given && !( cmd->flags & opts[i].flag ) ) {
            fprintf ( stderr, "Error: '%s' does not support %s\n", cmd->name, opts[i].name );
            return false;
        }
    }
    if ( g_opt.outfmt == OUTFMT_TEXT || ( cmd->flags & QDT_F_OUTFMT ) ) return true;
    if ( g_opt.dry_run && ( cmd->flags & QDT_F_DRY_OUTFMT ) ) return true;
    fprintf ( stderr, "Error: --output json/csv is supported only by info, dir, blocks, check, compact --dry-run "
                      "and recover --dry-run (not '%s')\n", cmd->name );
    return false;
}


/**
 * @brief Zkontroluje počet argumentů příkazu.
 *
 * @param cmd Jméno příkazu.
 * @param got Skutečný počet argumentů za příkazem.
 * @param min Nejmenší povolený počet.
 * @param max Největší povolený počet.
 * @return true = v pořádku, jinak chyba na stderr.
 */
static bool check_nargs ( const char *cmd, int got, int min, int max ) {
    if ( got >= min && got <= max ) return true;
    fprintf ( stderr, "Error: Wrong number of arguments for '%s' (see --help)\n", cmd );
    return false;
}


#ifdef _WIN32
/**
 * @brief Na Windows vrátí argumenty příkazové řádky v UTF-8 (z GetCommandLineW()).
 *
 * `argv` z CRT je na Windows v kódové stránce ANSI, takže cesta nebo jméno
 * se znakem mimo ni přijde jako '?' a ani znaky z ní nejsou UTF-8, které čeká
 * model (mzdsk_qd_doc_load(), mzdsk_qd_name_from_utf8()). Funkce proto
 * rozloží `GetCommandLineW()` přes `CommandLineToArgvW()` a každý argument
 * převede `WideCharToMultiByte ( CP_UTF8, ... )`.
 *
 * Když rozklad selže nebo dá jiný počet argumentů než CRT (jiná pravidla
 * uvozovek, rozbalení masek), vrátí původní `argv` beze změny: nástroj pak
 * funguje jako dřív pro cesty v ASCII.
 *
 * @param argc Počet argumentů z main().
 * @param argv Argumenty z main().
 * @return Pole `argc` řetězců v UTF-8 zakončené NULL. Paměť patří procesu do
 *         konce běhu (záměrně se neuvolňuje, getopt_long() v poli přehazuje
 *         pořadí); při chybě `argv`.
 */
static char** qdt_utf8_argv ( int argc, char **argv ) {
    int wargc = 0;
    LPWSTR *wargv = CommandLineToArgvW ( GetCommandLineW (), &wargc );
    if ( wargv == NULL ) return argv;
    if ( wargc != argc ) {
        LocalFree ( wargv );
        return argv;
    }
    char **out = calloc ( (size_t) argc + 1, sizeof ( char * ) );
    if ( out == NULL ) {
        LocalFree ( wargv );
        return argv;
    }
    for ( int i = 0; i < argc; i++ ) {
        int n = WideCharToMultiByte ( CP_UTF8, 0, wargv[i], -1, NULL, 0, NULL, NULL );
        out[i] = ( n > 0 ) ? malloc ( (size_t) n ) : NULL;
        if ( out[i] == NULL || WideCharToMultiByte ( CP_UTF8, 0, wargv[i], -1, out[i], n, NULL, NULL ) <= 0 ) {
            for ( int j = 0; j <= i; j++ ) free ( out[j] );
            free ( out );
            LocalFree ( wargv );
            return argv;
        }
    }
    LocalFree ( wargv );
    return out;
}
#endif


/**
 * @brief Vstupní bod nástroje.
 *
 * Na Windows nejdřív nahradí `argv` argumenty v UTF-8 (qdt_utf8_argv()),
 * jinde `argv` beze změny.
 *
 * @param argc Počet argumentů.
 * @param argv Argumenty.
 * @return EXIT_SUCCESS nebo EXIT_FAILURE.
 */
int main ( int argc, char *argv[] ) {
    memset ( &g_opt, 0, sizeof ( g_opt ) );
    g_opt.outfmt = OUTFMT_TEXT;
    g_opt.enc = MZF_NAME_ASCII_EU;
#ifdef _WIN32
    argv = qdt_utf8_argv ( argc, argv );
#endif

    if ( argc < 2 ) {
        print_usage ( stderr );
        return EXIT_FAILURE;
    }

    static struct option long_options[] = {
        { "output",       required_argument, NULL, 'o' },
        { "charset",      required_argument, NULL, 'C' },
        { "yes",          no_argument,       NULL, 'y' },
        { "overwrite",    no_argument,       NULL, 'O' },
        { "out",          required_argument, NULL, 'u' },
        { "dry-run",      no_argument,       NULL, 'd' },
        { "accept-loss",  no_argument,       NULL, 'a' },
        { "all",          no_argument,       NULL, 'A' },
        { "name",         required_argument, NULL, 'n' },
        { "rom-types",    no_argument,       NULL, 'r' },
        { "auto-rename",  no_argument,       NULL, 'R' },
        { "format",       required_argument, NULL, 'f' },
        { "blank",        no_argument,       NULL, 'b' },
        { "to",           required_argument, NULL, 't' },
        { "force-protected", no_argument,    NULL, 'F' },
        { "pick",         required_argument, NULL, 'p' },
        { "type",         required_argument, NULL, 'T' },
        { "start",        required_argument, NULL, 's' },
        { "exec",         required_argument, NULL, 'x' },
        { "offset",       required_argument, NULL, 'S' },
        { "length",       required_argument, NULL, 'l' },
        { "hex",          required_argument, NULL, 'H' },
        { "from",         required_argument, NULL, 'I' },
        { "version",      no_argument,       NULL, 'V' },
        { "lib-versions", no_argument,       NULL, 'L' },
        { "help",         no_argument,       NULL, 'h' },
        { NULL,           0,                 NULL,  0  }
    };

    optind = 1;
    int opt;
    while ( ( opt = getopt_long ( argc, argv, "o:yh", long_options, NULL ) ) != -1 ) {
        switch ( opt ) {
            case 'o':
                if ( outfmt_parse ( optarg, &g_opt.outfmt ) != 0 ) {
                    fprintf ( stderr, "Error: Unknown output format '%s' (use text, json or csv)\n", optarg );
                    return EXIT_FAILURE;
                }
                break;
            case 'C':
                if ( strcmp ( optarg, "eu" ) == 0 ) { g_opt.enc = MZF_NAME_ASCII_EU; g_opt.jp = false; }
                else if ( strcmp ( optarg, "jp" ) == 0 ) { g_opt.enc = MZF_NAME_ASCII_JP; g_opt.jp = true; }
                else if ( strcmp ( optarg, "utf8-eu" ) == 0 ) { g_opt.enc = MZF_NAME_UTF8_EU; g_opt.jp = false; }
                else if ( strcmp ( optarg, "utf8-jp" ) == 0 ) { g_opt.enc = MZF_NAME_UTF8_JP; g_opt.jp = true; }
                else {
                    fprintf ( stderr, "Error: Unknown --charset '%s' (use eu, jp, utf8-eu or utf8-jp)\n", optarg );
                    return EXIT_FAILURE;
                }
                break;
            case 'y': g_opt.yes = true; break;
            case 'O': g_opt.overwrite = true; break;
            case 'u': g_opt.out = optarg; break;
            case 'd': g_opt.dry_run = true; break;
            case 'a': g_opt.accept_loss = true; break;
            case 'A': g_opt.all = true; break;
            case 'n': g_opt.name = optarg; break;
            case 'r': g_opt.rom_types = true; break;
            case 'R': g_opt.auto_rename = true; break;
            case 'f': g_opt.format = optarg; break;
            case 'b': g_opt.blank = true; break;
            case 't': g_opt.to = optarg; break;
            case 'F': g_opt.force_protected = true; break;
            case 'p': g_opt.pick = optarg; break;
            case 'T': g_opt.type = optarg; break;
            case 's': g_opt.start = optarg; break;
            case 'x': g_opt.exec = optarg; break;
            case 'S': g_opt.offset = optarg; break;
            case 'l': g_opt.length = optarg; break;
            case 'H': g_opt.hex = optarg; break;
            case 'I': g_opt.from = optarg; break;
            case 'V':
                printf ( "mzdsk-qd %s (%s %s)\n", MZDSK_QD_TOOL_VERSION, MZDISK_CLI_RELEASE_NAME, MZDISK_CLI_RELEASE_VERSION );
                return EXIT_SUCCESS;
            case 'L':
                print_lib_versions ();
                return EXIT_SUCCESS;
            case 'h':
                print_usage ( stdout );
                return EXIT_SUCCESS;
            default:
                print_usage ( stderr );
                return EXIT_FAILURE;
        }
    }

    if ( argc - optind < 2 ) {
        fprintf ( stderr, "Error: image file and command required\n\n" );
        print_usage ( stderr );
        return EXIT_FAILURE;
    }
    const char *image = argv[optind];
    const char *name = argv[optind + 1];
    int nargs = argc - optind - 2;
    char **args = &argv[optind + 2];

    const st_QDT_CMD *cmd = NULL;
    for ( size_t i = 0; i < sizeof ( g_cmds ) / sizeof ( g_cmds[0] ); i++ ) {
        if ( strcmp ( name, g_cmds[i].name ) == 0 ) cmd = &g_cmds[i];
    }
    if ( cmd == NULL ) {
        fprintf ( stderr, "Error: Unknown command '%s'\n\n", name );
        print_usage ( stderr );
        return EXIT_FAILURE;
    }
    if ( !check_options ( cmd ) || !check_nargs ( name, nargs, cmd->nmin, cmd->nmax ) ) return EXIT_FAILURE;
    if ( cmd->id == QDT_CMD_CREATE ) return cmd_create ( image );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    if ( !load_image ( &doc, image, ( cmd->flags & QDT_F_RESCUE ) != 0, ( cmd->flags & QDT_F_RAW_BYTES ) != 0 ) ) return EXIT_FAILURE;

    int ret = EXIT_FAILURE;
    switch ( cmd->id ) {
        case QDT_CMD_INFO: ret = cmd_info ( &doc, image ); break;
        case QDT_CMD_DIR: ret = cmd_dir ( &doc ); break;
        case QDT_CMD_BLOCKS: ret = cmd_blocks ( &doc ); break;
        case QDT_CMD_CHECK: ret = cmd_check ( &doc ); break;
        case QDT_CMD_GET: ret = cmd_get ( &doc, image, args[0] ); break;
        case QDT_CMD_PUT: ret = cmd_put ( &doc, image, args[0] ); break;
        case QDT_CMD_RENAME: ret = cmd_rename ( &doc, image, args[0], args[1] ); break;
        case QDT_CMD_DELETE: ret = cmd_delete ( &doc, image, nargs, args ); break;
        case QDT_CMD_FORMAT: ret = cmd_format ( &doc, image ); break;
        case QDT_CMD_CONVERT: ret = cmd_convert ( &doc, image ); break;
        case QDT_CMD_REORDER: ret = cmd_reorder ( &doc, image, nargs, args ); break;
        case QDT_CMD_REPLACE: ret = cmd_replace ( &doc, image, args[0], args[1] ); break;
        case QDT_CMD_COMPACT: ret = cmd_compact ( &doc, image ); break;
        case QDT_CMD_RECOVER: ret = cmd_recover ( &doc, image ); break;
        case QDT_CMD_PUT_MZT: ret = cmd_put_mzt ( &doc, image, args[0] ); break;
        case QDT_CMD_GET_MZT: ret = cmd_get_mzt ( &doc, image, nargs, args ); break;
        case QDT_CMD_PUT_RAW: ret = cmd_put_raw ( &doc, image, args[0] ); break;
        case QDT_CMD_PATCH: ret = cmd_patch ( &doc, image ); break;
        case QDT_CMD_FIX_CRC: ret = cmd_fix_crc ( &doc, image, args[0] ); break;
        case QDT_CMD_SET_COUNT: ret = cmd_set_count ( &doc, image, args[0] ); break;
        case QDT_CMD_EXPORT_RANGE: ret = cmd_export_range ( &doc, image ); break;
        case QDT_CMD_CREATE: break;
    }

    mzdsk_qd_doc_free ( &doc );
    return ret;
}
