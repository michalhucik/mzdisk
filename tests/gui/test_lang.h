/**
 * @file test_lang.h
 * @brief Sdílený přepínač jazyka GUI pro testy (gettext nad locale/ z `make gui`).
 *
 * Testy jazykových variant (lišta Hexdumpu v de a uk, karty Boot Sector
 * v 10 jazycích) přepínají překlad za běhu procesu. Header je `static
 * inline` a přeložitelný v C i C++ (pre-flight D6 M3). Vyžaduje definici
 * MZDISK_TEST_LOCALE_DIR (adresář `locale/` s přeloženými .mo, který
 * vyrábí `make gui`); bez .mo test_use_lang() vrátí false a volající jazyk
 * přeskočí s poznámkou na výstupu.
 *
 * Přepnutí jazyka mění locale celého procesu. Aby předčasný návrat
 * z TEST_ASSERT nenechal jazyk přepnutý pro další testy binárky (pre-flight
 * D6 M6), test obnoví "en" na každém výstupu: v C++ strážcem
 * st_TEST_LANG_GUARD (RAII), v C voláním test_lang_restore() v úklidu
 * za návěštím (`goto`).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_TEST_LANG_H
#define MZDISK_TEST_LANG_H

#include <stdbool.h>
#include <string.h>
#include <locale.h>

#include "i18n.h"

#ifndef MZDISK_TEST_LOCALE_DIR
#error "MZDISK_TEST_LOCALE_DIR musí určit adresář locale/ s přeloženými .mo"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Čítač katalogů GNU gettextu (libintl i glibc); zvýšení zneplatní mezipaměť překladů po změně jazyka. */
extern int _nl_msg_cat_cntr;

#ifdef __cplusplus
}
#endif


/**
 * @brief Přepne překlad GUI na jazyk @p lang a ověří, že se opravdu použije.
 *
 * Naváže doménu na MZDISK_TEST_LOCALE_DIR (locale/ z `make gui`), nastaví
 * locale prostředí (gettext jinak v locale "C" proměnnou LANGUAGE ignoruje),
 * jazyk přes i18n_set_language() a zneplatní mezipaměť překladů gettextu
 * (_nl_msg_cat_cntr, jinak by v témže locale vracel překlad předchozího
 * jazyka). Pro "en" vrátí locale "C" (texty bez překladu).
 *
 * Překlad se pozná podle msgid "Cancel", který je přeložený ve všech
 * jazycích GUI; volající smí ověřit i vlastní slovo (např. "Track" v de
 * a uk).
 *
 * @param lang Kód jazyka ("en", "cs", "de", ... jako i18n_set_language()).
 * @return true = "en", nebo je překlad aktivní (_("Cancel") != "Cancel");
 *         false = .mo pro jazyk chybí nebo jazyk nejde nastavit.
 * @note Vedlejší efekt: mění locale procesu a proměnnou LANGUAGE i při
 *       neúspěchu; volající pak obnoví "en" (test_lang_restore()).
 */
static inline bool test_use_lang ( const char *lang )
{
    bindtextdomain ( MZDISK_I18N_TEXTDOMAIN, MZDISK_TEST_LOCALE_DIR );
    bind_textdomain_codeset ( MZDISK_I18N_TEXTDOMAIN, "UTF-8" );
    textdomain ( MZDISK_I18N_TEXTDOMAIN );
    if ( strcmp ( lang, "en" ) == 0 ) {
        i18n_set_language ( "en" );
        setlocale ( LC_ALL, "C" );
        ++_nl_msg_cat_cntr;
        return true;
    }
    setlocale ( LC_ALL, "" );
    i18n_set_language ( lang );
    ++_nl_msg_cat_cntr;
    return strcmp ( _ ( "Cancel" ), "Cancel" ) != 0;
}


/**
 * @brief Vrátí texty GUI bez překladu (jazyk "en", locale "C").
 * @post _() vrací msgid.
 */
static inline void test_lang_restore ( void )
{
    (void) test_use_lang ( "en" );
}


#ifdef __cplusplus
/**
 * @brief Strážce jazyka testu (C++): destruktor vrátí "en" na každém výstupu z bloku.
 *
 * Použití: `st_TEST_LANG_GUARD guard;` na začátku testu, který přepíná
 * jazyk; i návrat z TEST_ASSERT pak jazyk obnoví.
 */
struct st_TEST_LANG_GUARD {
    st_TEST_LANG_GUARD () {}
    ~st_TEST_LANG_GUARD () { test_lang_restore (); }
    st_TEST_LANG_GUARD ( const st_TEST_LANG_GUARD & ) = delete;
    st_TEST_LANG_GUARD &operator= ( const st_TEST_LANG_GUARD & ) = delete;
};
#endif

#endif /* MZDISK_TEST_LANG_H */
