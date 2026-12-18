/**
 * @file dir_memory.h
 * @brief Čistá C logika paměti adresářů souborového dialogu (Recent, záložky, sledování dialogu).
 *
 * Modul neobsahuje závislost na SDL ani ImGui. Pracuje nad poli
 * st_MZDISK_CONFIG (recent_dirs, bookmarks) a nabízí normalizaci cest,
 * porovnání cest, správu seznamu posledních adresářů, ověření a uložení
 * záložek a malý stavový automat, který určuje, kdy se má vyzvednout
 * výsledek souborového dialogu. Tenká C++ vrstva nad ním synchronizuje
 * konfiguraci se skupinami Places v dialogu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DIR_MEMORY_H
#define MZDISK_DIR_MEMORY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include "config.h"


/**
 * @brief Normalizuje cestu adresáře: ořízne koncové oddělovače.
 *
 * Odstraní koncové '/' a '\\' kromě kořene: "/" a "X:\" (případně "X:/",
 * kde X je písmeno) zůstanou. Jiné úpravy (velikost písmen, převod
 * oddělovačů, relativní segmenty) se neprovádějí.
 *
 * @param[in]  in       Vstupní cesta v UTF-8.
 * @param[out] out      Výstupní buffer.
 * @param[in]  out_size Velikost @p out v bajtech.
 * @return true při úspěchu; false pro NULL, prázdný řetězec, ".", neplatné
 *         argumenty nebo když výsledek (včetně '\0') nevejde do @p out
 *         (pak je @p out prázdný řetězec, je-li out_size > 0).
 * @pre @p out nepřekrývá @p in.
 */
extern bool mzdisk_dirs_normalize ( const char *in, char *out, size_t out_size );


/**
 * @brief Porovná dvě (normalizované) cesty.
 *
 * Na Windows (_WIN32) bez rozlišení velikosti písmen (jen ASCII), jinde
 * přesné porovnání (strcmp).
 *
 * @param a První cesta.
 * @param b Druhá cesta.
 * @return true při shodě; false při neshodě nebo je-li některý argument NULL.
 */
extern bool mzdisk_dirs_path_equal ( const char *a, const char *b );


/**
 * @brief Zařadí adresář na začátek seznamu posledních adresářů.
 *
 * Cestu normalizuje (mzdisk_dirs_normalize()); existující shodná položka
 * (mzdisk_dirs_path_equal()) se přesune na začátek, nová se vloží na začátek
 * a nejstarší nad MZDISK_CONFIG_RECENT_DIRS_MAX se zahodí.
 *
 * @param cfg     Konfigurace (mění recent_dirs a recent_dir_count).
 * @param dirpath Cesta adresáře v UTF-8.
 * @return true, když se seznam změnil; false při neplatné cestě
 *         (normalizace selhala) nebo když už je cesta na prvním místě.
 */
extern bool mzdisk_dirs_recent_push ( st_MZDISK_CONFIG *cfg, const char *dirpath );


/**
 * @brief Ověří a naplní záložku.
 *
 * TAB ve jménu se nahradí mezerou; prázdné nebo NULL jméno se nahradí
 * mzdisk_dirs_display_name() cesty; jméno delší než
 * MZDISK_CONFIG_BOOKMARK_NAME_MAX - 1 bajtů se ořízne na hranici znaku
 * UTF-8. Cesta se ukládá beze změny.
 *
 * @param[out] bm   Záložka; při neúspěchu beze změny.
 * @param[in]  name Jméno (smí být NULL nebo prázdné).
 * @param[in]  path Cesta.
 * @return true při uložení; false, je-li cesta NULL, prázdná nebo delší než
 *         MZDISK_CONFIG_PATH_MAX - 1 bajtů.
 */
extern bool mzdisk_dirs_bookmark_set ( st_MZDISK_BOOKMARK *bm, const char *name, const char *path );


/**
 * @brief Nahradí seznam záložek v konfiguraci zadaným seznamem.
 *
 * Každá položka projde mzdisk_dirs_bookmark_set(); přijaté se uloží
 * v pořadí, nejvýše MZDISK_CONFIG_BOOKMARKS_MAX, ostatní se započítají
 * do @p rejected. Položka s NULL jménem je platná (jméno se odvodí z cesty).
 *
 * @param cfg      Konfigurace (mění bookmarks a bookmark_count).
 * @param names    Pole jmen (délka @p count).
 * @param paths    Pole cest (délka @p count).
 * @param count    Počet položek.
 * @param rejected Výstup: počet odmítnutých položek; smí být NULL.
 * @return true, když se seznam záložek v @p cfg změnil; false při shodě.
 *         Při neplatných argumentech (NULL cfg, count > 0 bez polí) false
 *         a beze změny.
 */
extern bool mzdisk_dirs_bookmarks_assign ( st_MZDISK_CONFIG *cfg, const char *const *names,
                                           const char *const *paths, int count, int *rejected );


/**
 * @brief Vrátí zobrazované jméno adresáře.
 *
 * @param path Cesta v UTF-8 (NULL se chová jako prázdný řetězec).
 * @return Ukazatel do @p path za posledním oddělovačem '/' nebo '\\'; je-li
 *         tato část prázdná (kořen), celé @p path. Pro NULL vrací "".
 *         Neprodukuje novou paměť, platí do konce životnosti @p path.
 */
extern const char *mzdisk_dirs_display_name ( const char *path );


/**
 * @brief Stav sledování souborového dialogu (IGFD) pro vyzvednutí výsledku.
 */
typedef enum en_MZDISK_DLG_TRACK {
    MZDISK_DLG_TRACK_IDLE = 0,   /**< Dialog není sledován (nebyl otevřen nebo už byl vyzvednut). */
    MZDISK_DLG_TRACK_REQUESTED,  /**< OpenDialog byl zavolán, dialog se ještě neobjevil jako otevřený. */
    MZDISK_DLG_TRACK_OPEN        /**< Dialog byl pozorován jako otevřený. */
} en_MZDISK_DLG_TRACK;


/**
 * @brief Volá se těsně před OpenDialog.
 *
 * Je-li dialog už otevřený (@p dialog_opened), OpenDialog nic neotevře, stav
 * se nemění a vrací false. Jinak vrací true, byl-li stav OPEN (dialog se
 * v tomto snímku zavřel a hned se otevírá další, výsledek předchozího je
 * třeba vyzvednout ihned), a nastaví REQUESTED.
 *
 * @param t             Stav sledování (nesmí být NULL).
 * @param dialog_opened Zda je dialog právě otevřený.
 * @return true = vyzvednout výsledek předchozího dialogu hned.
 */
extern bool mzdisk_dlg_track_before_open ( en_MZDISK_DLG_TRACK *t, bool dialog_opened );


/**
 * @brief Volá se jednou za snímek po zpracování dialogu.
 *
 * REQUESTED + otevřený dialog = přechod do OPEN (false); OPEN + zavřený
 * dialog = přechod do IDLE a vrací true; jinak false.
 *
 * @param t             Stav sledování (nesmí být NULL).
 * @param dialog_opened Zda je dialog právě otevřený.
 * @return true = dialog se právě zavřel, vyzvednout výsledek.
 */
extern bool mzdisk_dlg_track_frame ( en_MZDISK_DLG_TRACK *t, bool dialog_opened );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DIR_MEMORY_H */
