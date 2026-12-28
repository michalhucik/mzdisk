/**
 * @file help_keys.h
 * @brief Tabulka klávesových zkratek pro modál Help > Keyboard Shortcuts (čistá logika bez ImGui).
 *
 * Tabulka je statická a přeložitelná: všechny řetězce (titulky skupin,
 * klávesy i akce) jsou msgid značené N_() a překládají se až při kreslení
 * (render volá _()). Obsah je sestavený z kódu, který zkratky obsluhuje
 * (odkazy u jednotlivých skupin v help_keys.c), ne z paměti. Při změně
 * obsluhy kláves je proto nutné upravit i tabulku.
 *
 * Na macOS ImGui (io.ConfigMacOSXBehaviors) hlásí klávesu Cmd jako Ctrl, takže
 * zkratky "Ctrl+..." se tam mačkají s Cmd. Texty zkratek proto rám kreslí přes
 * mzdisk_keys_text(), která na macOS "Ctrl+" nahradí "⌘+" (nabídky, modál
 * zkratek, tipy). Msgid a překlady zůstávají s "Ctrl".
 *
 * Testy: tests/gui/test_help_keys.c (binárka test_gui_help_keys).
 */

#include <stddef.h>

#ifndef MZDISK_HELP_KEYS_H
#define MZDISK_HELP_KEYS_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Jedna řádka tabulky zkratek: klávesa a akce.
 *
 * Invarianty: oba řetězce jsou neprázdné msgid (anglicky); @c keys se
 * v rámci jedné skupiny neopakuje.
 * Vlastnictví: řetězce jsou statické literály modulu, platí po celou
 * dobu běhu programu, volající je neuvolňuje.
 */
typedef struct st_MZDISK_HELP_KEY {
    const char *keys;   /**< Klávesa nebo akord ("Ctrl+O", "Shift+click"); msgid. */
    const char *action; /**< Popis akce (krátká věta bez tečky); msgid. */
} st_MZDISK_HELP_KEY;

/**
 * @brief Skupina zkratek (jeden oddíl modálu).
 *
 * Invarianty: @c title je neprázdný msgid, @c items ukazuje na pole
 * s @c count > 0 položkami.
 * Vlastnictví: statická data modulu, platí po celou dobu běhu programu.
 */
typedef struct st_MZDISK_HELP_KEY_GROUP {
    const char *title;               /**< Titulek oddílu ("File and Windows", ...); msgid. */
    const st_MZDISK_HELP_KEY *items; /**< Pole položek skupiny. */
    int count;                       /**< Počet položek v @c items (> 0). */
} st_MZDISK_HELP_KEY_GROUP;

/**
 * @brief Vrátí tabulku skupin klávesových zkratek.
 *
 * @param[out] out Ukazatel na první skupinu statického pole; smí být NULL
 *                 (pak se vrátí jen počet).
 * @return Počet skupin (> 0).
 *
 * @post *out (není-li @p out NULL) ukazuje na pole s vráceným počtem
 *       skupin; data platí po celou dobu běhu programu a nemění se.
 * @note Bez vedlejších efektů, bezpečné z libovolného vlákna.
 */
extern int mzdisk_help_key_groups ( const st_MZDISK_HELP_KEY_GROUP **out );

/**
 * @brief Převede text zkratky na tvar pro macOS: každé "Ctrl+" na "⌘+" (U+2318).
 *
 * Nahrazuje se jen "Ctrl+" na začátku textu nebo za znakem, který není písmeno ASCII
 * (tedy ne "XCtrl+"); samotné "Ctrl" bez "+" zůstane. Převod nezávisí na platformě,
 * takže jde testovat všude; volí ho mzdisk_keys_text().
 *
 * @param in       Vstup v UTF-8 (přeložený text); NULL = prázdný text.
 * @param[out] out Výstup zakončený '\0'; smí být NULL, když @p out_size je 0.
 * @param out_size Velikost @p out v bajtech.
 * @return Délka celého výsledku v bajtech bez '\0' (jako snprintf()). Je-li
 *         větší nebo rovna @p out_size, výstup je zkrácený na celé znaky UTF-8.
 * @note Bez vedlejších efektů, bezpečné z libovolného vlákna.
 */
extern size_t mzdisk_keys_mac ( const char *in, char *out, size_t out_size );

/**
 * @brief Text zkratky pro platformu, na které program běží.
 *
 * Na macOS vrátí výsledek mzdisk_keys_mac() v jednom z 8 statických bufferů po 256 B,
 * které se střídají (8 textů platí současně, delší text se zkrátí); jinde vrátí @p text
 * beze změny.
 *
 * @param text Přeložený text (výsledek _()), nebo NULL.
 * @return Text k zobrazení; NULL pro NULL. Na macOS platí do 8. dalšího volání.
 * @pre Jen z vlákna GUI (statické buffery bez zámku).
 */
extern const char *mzdisk_keys_text ( const char *text );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_HELP_KEYS_H */
