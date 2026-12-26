/**
 * @file main.c
 * @brief Vstupní bod mzdisk GUI aplikace.
 *
 * Inicializuje lokalizaci a spouští hlavní aplikační smyčku.
 * Veškerá SDL3/OpenGL/ImGui logika je zapouzdřena v app_imgui.cpp,
 * tento soubor zůstává čistým C. Z SDL používá jen SDL_GetBasePath()
 * pro nalezení adresáře překladů vedle programu.
 *
 * Na Windows je aplikace linkovaná jako GUI (-mwindows), takže se
 * při spuštění nezobrazí konzolové okno. Parametr --console alokuje
 * konzoli pro diagnostický výstup (stdout/stderr).
 *
 * `mzdisk --version` jako jediný parametr vypíše verzi na stdout a skončí
 * bez SDL a bez okna (print_version()).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "app.h"
#include "launch.h"
#include "i18n.h"
#include "config.h"
#include "config_paths.h"

#ifdef _WIN32
#include <windows.h>
#include <stdio.h>


/**
 * @brief Alokuje konzoli a přesměruje stdout/stderr.
 *
 * Na Windows (-mwindows) není konzole k dispozici. Tato funkce
 * vytvoří nové konzolové okno a přesměruje standardní streamy,
 * aby printf/fprintf(stderr, ...) fungovaly jako obvykle.
 *
 * @post stdout a stderr zapisují do nově alokované konzole.
 * @note Konzole se automaticky zavře při ukončení procesu.
 */
static void attach_console ( void )
{
    if ( !AllocConsole () )
        return;

    /* Přesměrování stdout a stderr do nové konzole. Pokud freopen
     * selže, stream zůstane původní (neplatný) - setvbuf nad ním by
     * byl UB. Proto explicitně kontrolujeme návratovou hodnotu (audit L-23). */
    FILE *new_stdout = freopen ( "CONOUT$", "w", stdout );
    FILE *new_stderr = freopen ( "CONOUT$", "w", stderr );

    /* vypnout bufferování pro okamžitý výstup - jen nad úspěšně
     * přesměrovanými streamy */
    if ( new_stdout != NULL ) {
        setvbuf ( stdout, NULL, _IONBF, 0 );
    }
    if ( new_stderr != NULL ) {
        setvbuf ( stderr, NULL, _IONBF, 0 );
    }
}
#endif /* _WIN32 */


/**
 * @brief Vypíše verzi programu na stdout ve tvaru "mzdisk X.Y.Z".
 *
 * Na Windows je program linkovaný jako GUI (-mwindows): spuštěný z roury
 * nebo s přesměrováním (Git Bash, skript) zdědí platný stdout, spuštěný
 * z konzole (cmd, PowerShell) ne. Tehdy se připojí ke konzoli rodiče
 * (AttachConsole) a stdout přesměruje na ni; když rodič konzoli nemá,
 * výpis se ztratí, jiný následek to nemá.
 *
 * @post Na stdout je jeden řádek s verzí, stdout je vyprázdněný.
 */
static void print_version ( void )
{
#ifdef _WIN32
    const HANDLE out = GetStdHandle ( STD_OUTPUT_HANDLE );
    if ( out == NULL || out == INVALID_HANDLE_VALUE ) {
        if ( AttachConsole ( ATTACH_PARENT_PROCESS ) ) {
            (void) freopen ( "CONOUT$", "w", stdout );
        }
    }
#endif
    printf ( "mzdisk %s\n", MZDISK_VERSION );
    fflush ( stdout );
}


/**
 * @brief Vstupní bod programu.
 *
 * Na Windows převezme parametry v UTF-8 (mzdisk_launch_utf8_args()). Samotné
 * `--version` jen vypíše verzi (print_version()) a skončí. Jinak zpracuje
 * parametr --console (alokuje konzolové okno),
 * inicializuje lokalizaci a spustí hlavní aplikační smyčku.
 *
 * Adresář překladů vybere mzdisk_paths_locale_dir(): "locale" vedle programu
 * (SDL_GetBasePath()), jinak "locale" v pracovním adresáři, jinak
 * "src/locale". SDL_GetBasePath() se volá před SDL_Init() (ta je až
 * v mzdisk_app_run()); hlavička SDL_filesystem.h o potřebě SDL_Init()
 * mlčí, takže je to [neověřeno] dokumentací. Při NULL (chyba SDL) se
 * adresář programu jen vynechá. Vrácený řetězec vlastní SDL, neuvolňuje se.
 *
 * @param argc Počet argumentů příkazové řádky.
 * @param argv Pole argumentů příkazové řádky.
 * @return EXIT_SUCCESS při normálním ukončení, EXIT_FAILURE při chybě.
 */
int main ( int argc, char *argv[] )
{
    mzdisk_launch_utf8_args ( &argc, &argv );
    if ( mzdisk_launch_wants_version ( argc, argv ) ) {
        print_version ();
        return EXIT_SUCCESS;
    }
#ifdef _WIN32
    for ( int i = 1; i < argc; i++ ) {
        if ( strcmp ( argv[i], "--console" ) == 0 ) {
            attach_console ();
            break;
        }
    }
#endif

    char localedir[MZDISK_CONFIG_PATH_MAX];
    mzdisk_paths_locale_dir ( SDL_GetBasePath (), localedir, sizeof ( localedir ) );
    i18n_init ( localedir );
    return mzdisk_app_run ( argc, argv );
}
