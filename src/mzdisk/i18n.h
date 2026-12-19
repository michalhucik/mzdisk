/**
 * @file i18n.h
 * @brief Centrální header pro lokalizaci mzdisk GUI (gettext).
 *
 * Převzato a upraveno z projektu mz800new.
 * Textová doména: "mzdisk".
 *
 * Makra:
 *   _()   - okamžitý překlad (pasivní texty: Text, Tooltip, format stringy)
 *   _L()  - překlad se stabilním ImGui ID (aktivní prvky: Button, MenuItem, ...)
 *   N_()  - značkovací makro pro xgettext (nepřekládá, jen registruje)
 *   C_()  - kontextový překlad
 */

#ifndef MZDISK_I18N_H
#define MZDISK_I18N_H

#include <libintl.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

/** Hlavní překladové makro - okamžitý překlad. */
#define _(STRING) gettext(STRING)

/** Značkovací makro - string se nepřekládá okamžitě, ale registruje se do .pot. */
#define N_(STRING) STRING

/** Kontextový překlad. */
#define C_(CTX, STR) pgettext(CTX, STR)

/**
 * @brief Emulace pgettext() - kontextový překlad.
 *
 * GNU gettext nemá pgettext() jako standardní makro,
 * proto ho implementujeme pomocí oddělovače EOT (\004).
 */
#ifndef pgettext
#define pgettext(context, msgid) \
    pgettext_impl(context "\004" msgid, msgid)

static inline const char *pgettext_impl ( const char *context_msgid, const char *msgid )
{
    const char *translated = gettext ( context_msgid );
    return ( translated == context_msgid ) ? msgid : translated;
}
#endif

/**
 * @brief Lokalizace se stabilním ImGui ID.
 *
 * Aktivní ImGui prvky (Button, MenuItem, Checkbox, ...) generují interní ID
 * z textového labelu. Lokalizace mění label -> mění ID -> kolize a nestabilita.
 *
 * _L("Cancel") vrátí "Zrušit##Cancel" - zobrazí přeložený text, ale ID zůstane
 * stabilní (odvozené z anglického originálu).
 *
 * Použití:
 *   _L() - aktivní prvky: Button, MenuItem, Checkbox, Begin, BeginMenu, ...
 *   _()  - pasivní texty: Text, Tooltip, format stringy, ...
 *
 * @param text Anglický zdrojový řetězec.
 * @return Řetězec ve formátu "překlad##originál" z kruhového bufferu.
 *
 * @warning Kruhový buffer má `L_BUFFERS_COUNT` slotů (32) - nepředávat
 *          více než 32 _L() volání v jednom výrazu. UI je jednovláknové,
 *          takže to v praxi bez problémů stačí. Pokud byste narazili
 *          na limit, výstup starších volání v témže výrazu bude přepsán.
 *          Hodnota zvýšena z původních 16 (audit L-24) jako obranná
 *          hranice proti kombinaci několika překladů v printf-like stringech.
 */
#define L_BUFFERS_COUNT 32
#define L_BUFFER_SIZE   512

#ifdef __cplusplus
#include <cstdio>
static inline const char* _L ( const char* text ) {
    static char buffers [ L_BUFFERS_COUNT ][ L_BUFFER_SIZE ];
    static int idx = 0;
    char* buf = buffers [ idx & ( L_BUFFERS_COUNT - 1 ) ];
    idx++;
    std::snprintf ( buf, L_BUFFER_SIZE, "%s##%s", _ ( text ), text );
    return buf;
}
#else
#include <stdio.h>
static inline const char* _L ( const char* text ) {
    static char buffers [ L_BUFFERS_COUNT ][ L_BUFFER_SIZE ];
    static int idx = 0;
    char* buf = buffers [ idx & ( L_BUFFERS_COUNT - 1 ) ];
    idx++;
    snprintf ( buf, L_BUFFER_SIZE, "%s##%s", _ ( text ), text );
    return buf;
}
#endif

/** Textová doména pro mzdisk GUI. */
#define MZDISK_I18N_TEXTDOMAIN "mzdisk"

/**
 * @brief Na Windows přepne znakovou sadu CRT (kategorie LC_CTYPE) na UTF-8.
 *
 * GUI drží všechny cesty v UTF-8 (IGFD, INI, drag and drop) a řada míst je
 * předává úzkým funkcím CRT (fopen() v generic_driver bez baseui, panely,
 * Raw I/O). UCRT takovou cestu převádí do UTF-16 jako UTF-8 jen tehdy, když
 * má locale CRT kódovou stránku UTF-8; jinak použije kódovou stránku ANSI
 * (ACP). Po setlocale ( LC_ALL, "" ) bez proměnné LANG (běžné spuštění
 * z Průzkumníka, jazyk "auto") má locale kódovou stránku ANSI (např. 1250),
 * takže se cesta s diakritikou vyloží špatně: uložení vytvoří soubor se
 * zkomoleným jménem (místo "žabka.dsk" "Ĺľabka.dsk") a ohlásí úspěch,
 * otevření soubor nenajde (bug 2026-12-15-004). Výslovně zvolený jazyk
 * (např. "cs_CZ.UTF-8") kódovou stránku 65001 už má.
 *
 * Volání ".UTF-8" mění jen kategorii LC_CTYPE: její jazyk vezme
 * z výchozího nastavení uživatele Windows (podle dokumentace setlocale) a
 * kódovou stránku nastaví na UTF-8. Ostatní kategorie zůstávají (LC_MESSAGES,
 * a tedy výběr překladu gettextem, LC_NUMERIC pro printf); ověřeno s libintl
 * z MSYS2 UCRT64 pro "auto" ("Czech_Czechia.utf8", překlad český) i pro
 * zvolené jazyky (LC_CTYPE "Czech_Czechia.utf8", LC_MESSAGES např.
 * "de_DE.UTF-8", překlad německý). Jazyk LC_CTYPE ovlivní jen třídy znaků
 * (ctype); toupper() a podobné v GUI (CP/M jména) pracují s ASCII a bajty
 * 80h a vyšší by v kódové stránce UTF-8 neměly měnit [neověřeno].
 *
 * @post Na Windows 10 1803 a novějších platí kódová stránka CRT 65001;
 *       na starším systému setlocale() selže a locale zůstane, jak bylo
 *       (cesty mimo ASCII pak nefungují jako dřív) [neověřeno]. Jinde nedělá
 *       nic (POSIX cesty jsou bajty).
 * @note Mění globální stav CRT procesu; volat z hlavního vlákna jako ostatní
 *       setlocale() v tomto souboru.
 */
static inline void i18n_crt_utf8 ( void )
{
#ifdef _WIN32
    (void) setlocale ( LC_CTYPE, ".UTF-8" );
#endif
}


/**
 * @brief Inicializace gettext - volat jednou v main().
 *
 * Nastaví locale na uživatelské výchozí (znaková sada CRT na Windows
 * UTF-8, i18n_crt_utf8()), sváže textovou doménu
 * s adresářem @p localedir a nastaví UTF-8 kódování (ImGui vyžaduje
 * UTF-8; bez toho by gettext převáděl překlady do znakové sady locale).
 * Adresář vybírá
 * volající (mzdisk_paths_locale_dir(): locale/ vedle programu,
 * locale/ v pracovním adresáři, nebo src/locale/ ve zdrojovém stromu).
 * i18n_set_language() doménu znovu neváže, takže @p localedir platí
 * po celý běh.
 *
 * @param localedir Adresář s podadresáři <jazyk>/LC_MESSAGES/mzdisk.mo
 *                  (UTF-8); NULL nebo "" = "locale" v pracovním adresáři.
 *                  Řetězec nemusí přežít volání (libintl si cestu kopíruje
 *                  [neověřeno] v hlavičce libintl.h).
 *
 * @note Na Windows jde cesta do bindtextdomain() jako úzký řetězec; zda
 *       libintl najde katalog v cestě s ne-ASCII znaky (program v adresáři
 *       s diakritikou), je [neověřeno]. libintl.h nabízí i wbindtextdomain().
 * @pre Voláno jednou z hlavního vlákna, před prvním překladem.
 */
static inline void i18n_init ( const char *localedir )
{
    setlocale ( LC_ALL, "" );
    i18n_crt_utf8 ();
    if ( localedir == NULL || localedir[0] == '\0' ) localedir = "locale";
    bindtextdomain ( MZDISK_I18N_TEXTDOMAIN, localedir );
    /* ImGui vyžaduje UTF-8; gettext jinak převádí překlady do znakové sady
     * locale (na Windows bez i18n_crt_utf8() kódová stránka ANSI) */
    bind_textdomain_codeset ( MZDISK_I18N_TEXTDOMAIN, "UTF-8" );
    textdomain ( MZDISK_I18N_TEXTDOMAIN );
}


/**
 * @brief Nastaví locale podle volby jazyka z konfigurace.
 *
 * Volá se po načtení configu a při změně v Settings.
 * Hodnota "auto" ponechá systémový locale, ostatní nastaví
 * odpovídající locale.
 *
 * Na Windows setlocale() nepodporuje POSIX locale stringy (de_DE.UTF-8),
 * proto nastavujeme proměnnou LANGUAGE, kterou GNU gettext (libintl)
 * kontroluje přednostně před systémovým locale. (libintl z MSYS2 nahrazuje
 * setlocale() vlastní funkcí, která "cs_CZ.UTF-8" přijme; ověřeno 2026-12-16.)
 *
 * Na konci vždy volá i18n_crt_utf8(), takže na Windows je kódová stránka
 * CRT UTF-8 pro každou volbu včetně "auto" (bug 2026-12-15-004).
 *
 * @param lang Řetězec jazyka: "auto", "en", "cs", "de", "es",
 *             "fr", "it", "ja", "nl", "pl", "sk", "uk".
 */
static inline void i18n_set_language ( const char *lang )
{
    if ( !lang || strcmp ( lang, "auto" ) == 0 ) {
        setlocale ( LC_ALL, "" );
#ifdef _WIN32
        _putenv ( "LANGUAGE=" );
#else
        unsetenv ( "LANGUAGE" );
#endif
        i18n_crt_utf8 ();
    } else {
        /* nastavit LANGUAGE pro gettext (funguje na všech platformách).
         * Audit M-42: na MSVC `_putenv` si drží pointer na předaný
         * řetězec bez kopie, takže lokální `env_buf` by po návratu
         * byl invalidován. Na MinGW/GCC (náš build) obvykle kopíruje,
         * ale `_putenv_s` je portable a spolehlivější. */
#ifdef _WIN32
        _putenv_s ( "LANGUAGE", lang );
#else
        setenv ( "LANGUAGE", lang, 1 );
#endif
        /* mapování kódu jazyka na locale string */
        static const struct { const char *code; const char *locale; } map[] = {
            { "en", "en_US.UTF-8" },
            { "cs", "cs_CZ.UTF-8" },
            { "de", "de_DE.UTF-8" },
            { "es", "es_ES.UTF-8" },
            { "fr", "fr_FR.UTF-8" },
            { "it", "it_IT.UTF-8" },
            { "ja", "ja_JP.UTF-8" },
            { "nl", "nl_NL.UTF-8" },
            { "pl", "pl_PL.UTF-8" },
            { "sk", "sk_SK.UTF-8" },
            { "uk", "uk_UA.UTF-8" },
        };
        for ( unsigned i = 0; i < sizeof ( map ) / sizeof ( map[0] ); i++ ) {
            if ( strcmp ( lang, map[i].code ) == 0 ) {
                setlocale ( LC_ALL, map[i].locale );
                i18n_crt_utf8 ();
                return;
            }
        }
        setlocale ( LC_ALL, "" ); /* fallback na systémové */
        i18n_crt_utf8 ();
    }
}

#endif /* MZDISK_I18N_H */
