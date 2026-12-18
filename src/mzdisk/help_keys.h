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
 * Testy: tests/gui/test_help_keys.c (binárka test_gui_help_keys).
 */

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

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_HELP_KEYS_H */
