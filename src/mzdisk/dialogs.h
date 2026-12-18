/**
 * @file dialogs.h
 * @brief Logika sdílené vrstvy dialogů mzdisk GUI (bez ImGui).
 *
 * Čistě C část vrstvy dialogů dávky D2: stav chybového modálu
 * session (st_MZDISK_ERROR_DIALOG), GUI tabulka důvodů chyb pro kódy
 * en_MZDSK_RES a výsledky modálů "soubor existuje" (en_MZDISK_DLG_DUP)
 * a "neuložené změny" (en_MZDISK_DLG_UNSAVED); sběr řádků chyb hromadných
 * operací s ořezem (mzdisk_dlg_append_line()). Render modálů nad tímto
 * rozhraním leží v ImGui vrstvě; tento modul se linkuje i do testů
 * v `tests/gui/`.
 *
 * Texty se ukládají jako nepřeložené msgid (značené `N_()`) a překládá
 * je až render přes `_()`, takže změna jazyka za běhu se projeví i na
 * už otevřeném modálu. Výjimkou je volný text důvodu (`reason_text`),
 * který volající skládá z formátovacího řetězce a ukládá už přeložený.
 *
 * Knihovna `mzdsk_global` a CLI nástroje zůstávají beze změny:
 * `mzdsk_get_error()` vrací dál anglický text, GUI má vlastní kopii
 * stejných textů přes `N_()` (DECISIONS D2, K12).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DIALOGS_H
#define MZDISK_DIALOGS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include "config.h"
#include "media.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"


/**
 * @brief Velikost bufferu pro volný (už přeložený) text důvodu chyby.
 *
 * Včetně koncové nuly; delší text se při uložení ořízne na
 * `MZDISK_DLG_REASON_MAX - 1` bajtů. Velikost musí pojmout text selhání
 * uložení (mzdisk_dlg_save_failure_text()): přeložený důvod, detail
 * a úplnou cestu obnovovací kopie dlouhou až `MZDISK_CONFIG_PATH_MAX - 1`
 * bajtů; proto 2048 (dřív 1024 by cestu u dlouhých adresářů uřízlo).
 */
#define MZDISK_DLG_REASON_MAX 2048


/**
 * @brief Stav chybového modálu jedné session.
 *
 * Chybový modál ukazuje titulek (název operace), volitelný řádek File,
 * důvod a volitelnou větu pod řádky. Session má nejvýš jeden chybový
 * modál: novější chyba přepíše ještě otevřenou (předchozí obsah se
 * ztratí, stavový řádek ho dál nese).
 *
 * @par Invarianty:
 * - `open == true` implikuje `title_msgid != NULL`.
 * - Platí právě jeden zdroj důvodu: je-li `reason_msgid != NULL`,
 *   render ho přeloží a `reason_text` je prázdný; jinak se zobrazí
 *   `reason_text` (může být i prázdný).
 * - `file` a `reason_text` jsou vždy ukončené nulou.
 *
 * @par Vlastnictví a životnost:
 * - `title_msgid`, `note_msgid` a `reason_msgid` jen ukazují na
 *   řetězcové literály se statickou životností (typicky `N_("...")`
 *   nebo návrat `mzdisk_dlg_res_reason()`); struktura je nevlastní
 *   a nikdy neuvolňuje.
 * - `file` a `reason_text` jsou vlastní kopie, zdrojové řetězce
 *   volajícího mohou po návratu ze setteru zaniknout.
 */
typedef struct st_MZDISK_ERROR_DIALOG {
    bool open;                                  /**< Modál se má zobrazit; render ho po zavření nuluje (mzdisk_dlg_error_clear()). */
    const char *title_msgid;                    /**< Nepřeložený titulek (`N_()`), překládá render. */
    const char *note_msgid;                     /**< Nepřeložená věta pod řádky (`N_()`); NULL = bez věty. */
    const char *reason_msgid;                   /**< Nepřeložený důvod (mzdisk_dlg_res_reason(), mzdisk_dlg_qd_res_reason() nebo msgid z mzdisk_dlg_error_set_reason()); NULL = platí `reason_text`. */
    char file[MZDISK_CONFIG_PATH_MAX];          /**< Cesta k souboru pro řádek File; "" = bez řádku File. */
    char reason_text[MZDISK_DLG_REASON_MAX];    /**< Už přeložený volný text důvodu (platí jen při `reason_msgid == NULL`). */
} st_MZDISK_ERROR_DIALOG;


/**
 * @brief Výsledek modálu "soubor existuje" (Get/Put/drag&drop).
 *
 * Render vrací `MZDISK_DLG_DUP_PENDING`, dokud uživatel nerozhodl;
 * ostatní hodnoty jsou konečná volba pro aktuální soubor. Na režim
 * duplicit en_MZDSK_EXPORT_DUP_MODE se převádí přes
 * mzdisk_dlg_dup_to_mode().
 */
typedef enum en_MZDISK_DLG_DUP {
    MZDISK_DLG_DUP_PENDING = -1,    /**< Modál je otevřený, uživatel zatím nevolil. */
    MZDISK_DLG_DUP_CANCEL = 0,      /**< Cancel (i Esc): ukončit zbytek operace, přenesené soubory zůstanou. */
    MZDISK_DLG_DUP_SKIP,            /**< Skip: soubor přeskočit a pokračovat dalším. */
    MZDISK_DLG_DUP_RENAME,          /**< Rename: uložit pod jménem s příponou ~N. */
    MZDISK_DLG_DUP_OVERWRITE        /**< Overwrite: přepsat existující soubor (destruktivní, bez Enteru). */
} en_MZDISK_DLG_DUP;


/**
 * @brief Výsledek modálu "neuložené změny" (zavření, otevření jiného
 *        disku, reload, ukončení).
 */
typedef enum en_MZDISK_DLG_UNSAVED {
    MZDISK_DLG_UNSAVED_PENDING = -1,    /**< Modál je otevřený, uživatel zatím nevolil. */
    MZDISK_DLG_UNSAVED_CANCEL = 0,      /**< Cancel (i Esc): akci nevykonat, disk zůstává otevřený. */
    MZDISK_DLG_UNSAVED_DISCARD,         /**< Don't Save: zahodit změny a pokračovat (destruktivní, bez Enteru). */
    MZDISK_DLG_UNSAVED_SAVE             /**< Save: uložit a pokračovat (jediné tlačítko s Enterem). */
} en_MZDISK_DLG_UNSAVED;


/**
 * @brief Vrátí nepřeložený text důvodu chyby pro kód en_MZDSK_RES.
 *
 * Tabulka obsahuje 14 textů ve stejném pořadí a znění jako
 * `mzdsk_get_error()` (`mzdsk_global.c`), značených `N_()`, aby je
 * xgettext zařadil do katalogu `mzdisk`. Překlad provádí volající
 * (render) přes `_()`.
 *
 * @param res Návratový kód operace.
 * @return Ukazatel na statický řetězec (msgid). Pro hodnotu mimo rozsah
 *         `MZDSK_RES_WRITE_PROTECTED` až `MZDSK_RES_UNKNOWN_ERROR` vrací
 *         "Unknown error". Nikdy nevrací NULL.
 */
extern const char *mzdisk_dlg_res_reason ( en_MZDSK_RES res );


/**
 * @brief Vrátí nepřeložený text důvodu chyby modelu Quick Disku (en_MZDSK_QD_RES).
 *
 * GUI kopie textů mzdsk_qd_res_string() (`src/libs/mzdsk_qd/mzdsk_qd.c`)
 * ve stejném znění, značená `N_()`, aby se texty dostaly do katalogu
 * `mzdisk` (knihovna gettext nepoužívá). Shodu hlídá test
 * `test_dlg_qd_res_reason_table`. Překlad provádí volající přes `_()`.
 *
 * @param res Kód modelu Quick Disku.
 * @return Statický msgid; pro hodnotu mimo rozsah "Unknown error". Nikdy nevrací NULL.
 */
extern const char *mzdisk_dlg_qd_res_reason ( en_MZDSK_QD_RES res );


/**
 * @brief Vrátí nepřeložený důvod odmítnutí cíle zápisu.
 *
 * @param target Výsledek mzdisk_session_check_target() nebo mzdisk_session_check_new_disk().
 * @return NULL pro MZDISK_TARGET_OK; "Source and target are the same file"
 *         pro vlastní soubor; pro MZDISK_TARGET_UNSAVED věta, že soubor je otevřený
 *         s neuloženými změnami a co s tím; "The file is open in another window." pro
 *         soubor jiného okna (i pro hodnotu mimo rozsah, aby se neznámý
 *         výsledek nikdy nebral jako povolení). Statický msgid.
 */
extern const char *mzdisk_dlg_target_reason ( en_MZDISK_TARGET target );


/**
 * @brief Vrátí nepřeloženou větu o souboru změněném na disku (bug 2026-12-17-002).
 *
 * Věta modálu mzdisk_dlg_file_changed() a zároveň důvod odmítnutého Save
 * (mzdisk_session_media_error()).
 *
 * @return Statický msgid "The file on disk has changed since it was loaded.".
 */
extern const char *mzdisk_dlg_file_changed_reason ( void );


/**
 * @brief Vybere nepřeloženou větu chybového modálu "Open failed" podle kódu a čitelnosti souboru.
 *
 * Soubor, který jde otevřít pro čtení, ale knihovna ho odmítla jako DSK
 * (`MZDSK_RES_DSK_ERROR`, v modálu důvod "Driver error") nebo jako formát
 * (`MZDSK_RES_FORMAT_ERROR`), má nejspíš poškozený kontejner DSK: věta
 * odkáže na CLI `mzdsk-dsk check` a `mzdsk-dsk repair`. Ve všech ostatních
 * případech (soubor nejde číst, jiný kód) zůstává obecná věta o existenci
 * a platnosti souboru. Důvod chyby (mzdisk_dlg_res_reason()) se nemění.
 *
 * @param res           Kód chyby otevření.
 * @param file_readable true = soubor jde otevřít pro čtení (zjišťuje volající).
 * @return Statický msgid značený `N_()` (překládá render přes `_()`):
 *         "The DSK container may be damaged. Check it with mzdsk-dsk check
 *         and repair it with mzdsk-dsk repair." pro (DSK_ERROR nebo
 *         FORMAT_ERROR) a čitelný soubor, jinak "Check that the file exists
 *         and is a valid DSK image.". Nikdy nevrací NULL.
 */
extern const char *mzdisk_dlg_open_failure_note ( en_MZDSK_RES res, bool file_readable );


/**
 * @brief Otevře chybový modál s důvodem odvozeným z kódu en_MZDSK_RES.
 *
 * Přepíše celý předchozí obsah `e` (i otevřenou chybu): nastaví
 * `open`, titulek, větu, `reason_msgid = mzdisk_dlg_res_reason(res)`,
 * vyprázdní `reason_text` a zkopíruje `file` (oříznutí na
 * `MZDISK_CONFIG_PATH_MAX - 1` bajtů).
 *
 * @param e           Stav modálu. NULL = bez efektu.
 * @param title_msgid Nepřeložený titulek (`N_()`) se statickou životností.
 * @param file        Cesta pro řádek File; NULL nebo "" = bez řádku.
 * @param res         Kód chyby.
 * @param note_msgid  Nepřeložená věta pod řádky (`N_()`); NULL = bez věty.
 *
 * @pre `title_msgid != NULL` (jinak by otevřený modál neměl titulek).
 * @post `e->open == true`, `e->reason_text[0] == '\0'`.
 */
extern void mzdisk_dlg_error_set_res ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                       const char *file, en_MZDSK_RES res, const char *note_msgid );


/**
 * @brief Otevře chybový modál s volným, už přeloženým textem důvodu.
 *
 * Přepíše celý předchozí obsah `e` (i otevřenou chybu): nastaví
 * `open`, titulek, větu, `reason_msgid = NULL` a zkopíruje `file`
 * a `reason_text`. Delší text se ořízne na velikost bufferu
 * (`MZDISK_DLG_REASON_MAX - 1` bajtů, resp. `MZDISK_CONFIG_PATH_MAX - 1`
 * u cesty); ořez může rozdělit vícebajtový znak UTF-8.
 *
 * @param e           Stav modálu. NULL = bez efektu.
 * @param title_msgid Nepřeložený titulek (`N_()`) se statickou životností.
 * @param file        Cesta pro řádek File; NULL nebo "" = bez řádku.
 * @param reason_text Už přeložený text důvodu; NULL = prázdný.
 * @param note_msgid  Nepřeložená věta pod řádky (`N_()`); NULL = bez věty.
 *
 * @pre `title_msgid != NULL`.
 * @post `e->open == true`, `e->reason_msgid == NULL`.
 */
extern void mzdisk_dlg_error_set_text ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                        const char *file, const char *reason_text,
                                        const char *note_msgid );


/**
 * @brief Otevře chybový modál s důvodem zadaným jako msgid.
 *
 * Jako mzdisk_dlg_error_set_res(), jen důvod není odvozený z en_MZDSK_RES:
 * uloží se ukazatel @p reason_msgid a přeloží ho render (např. důvod
 * Quick Disku z mzdisk_dlg_qd_res_reason() nebo zpráva session
 * mzdisk_session_media_error()).
 *
 * @param e            Stav modálu. NULL = bez efektu.
 * @param title_msgid  Nepřeložený titulek (`N_()`) se statickou životností.
 * @param file         Cesta pro řádek File; NULL nebo "" = bez řádku.
 * @param reason_msgid Nepřeložený důvod se statickou životností; NULL = prázdný důvod.
 * @param note_msgid   Nepřeložená věta pod řádky (`N_()`); NULL = bez věty.
 *
 * @pre `title_msgid != NULL`.
 * @post `e->open == true`, `e->reason_msgid == reason_msgid`, `e->reason_text[0] == '\0'`.
 */
extern void mzdisk_dlg_error_set_reason ( st_MZDISK_ERROR_DIALOG *e, const char *title_msgid,
                                          const char *file, const char *reason_msgid,
                                          const char *note_msgid );


/**
 * @brief Zavře chybový modál a vynuluje jeho obsah.
 *
 * Volá ho render po potvrzení modálu (OK, Esc) a session při vzniku.
 *
 * @param e Stav modálu. NULL = bez efektu.
 *
 * @post `e->open == false`, všechny ukazatele NULL, `file`
 *       a `reason_text` prázdné.
 */
extern void mzdisk_dlg_error_clear ( st_MZDISK_ERROR_DIALOG *e );


/**
 * @brief Převede volbu modálu "soubor existuje" na režim duplicit.
 *
 * @param choice Hodnota en_MZDISK_DLG_DUP.
 * @return `MZDSK_EXPORT_DUP_SKIP`, `MZDSK_EXPORT_DUP_RENAME` nebo
 *         `MZDSK_EXPORT_DUP_OVERWRITE` (en_MZDSK_EXPORT_DUP_MODE) pro
 *         odpovídající volbu; -1 pro `MZDISK_DLG_DUP_CANCEL`,
 *         `MZDISK_DLG_DUP_PENDING` a neznámou hodnotu (volající pak
 *         operaci ukončí, resp. čeká dál).
 */
extern int mzdisk_dlg_dup_to_mode ( int choice );


/**
 * @brief Sestaví přeloženou větu modálu "soubor existuje", jak Rename pojmenuje nový soubor.
 *
 * Z cesty kandidáta (typicky z mzdisk_config_export_rename_candidate())
 * vezme jméno bez adresáře (za posledním `/` nebo `\`) a vloží ho do
 * `_("Rename keeps both files: the new one is saved as %s.")`. Bez
 * kandidáta (NULL nebo prázdný řetězec, např. když výpočet selhal) dá
 * obecnou větu `_("Rename keeps both files: the new one gets a ~N suffix.")`
 * (stejná jako u dotazu drag&drop).
 *
 * @param candidate_path Cesta kandidáta; NULL nebo "" = obecná věta.
 * @param out            Výstupní buffer; NULL = bez efektu.
 * @param out_size       Velikost `out` v bajtech; <= 0 = bez efektu.
 *
 * @post Při platném `out` a `out_size > 0` je v `out` ukončený řetězec
 *       (při malém bufferu oříznutý).
 */
extern void mzdisk_dlg_rename_note ( const char *candidate_path, char *out, int out_size );


/**
 * @brief Složí přeložený text selhání uložení disku: důvod, detail a cesta obnovovací kopie.
 *
 * Výstup: `_(důvod)`; je-li @p detail, pak ` (detail)`; je-li @p rescue_path,
 * pak prázdný řádek a věta s cestou (stejné znění jako CLI): pro aktuální
 * kopii (@p rescue_current) `_("A complete copy of the modified image was saved to:\n%s")`,
 * pro starší kopii z dřívějšího neúspěšného uložení
 * `_("A complete copy from an earlier failed save (without the latest changes) is at:\n%s")`.
 * Důvod se bere z mzdisk_dlg_res_reason().
 * Detail je technický anglický text knihovny a zobrazuje se tak, jak je
 * (nepřekládá se). Delší výsledek se ořízne po celých znacích UTF-8
 * (mzdisk_dlg_append_line()).
 *
 * @param buf          Výstupní buffer; NULL = bez efektu.
 * @param size         Velikost @p buf v bajtech; 0 = bez efektu.
 * @param res          Kód chyby uložení.
 * @param detail       Detail z mzdsk_disc_save_error_detail(); NULL nebo "" = bez detailu.
 *                     Smysl má jen pro `MZDSK_RES_DSK_ERROR`.
 * @param rescue_path  Cesta z mzdsk_disc_rescue_path(); NULL nebo "" = bez věty o kopii.
 * @param rescue_current Výsledek mzdsk_disc_rescue_is_current(): true = kopie
 *                     obsahuje obraz z tohoto uložení, false = starší kopie
 *                     bez posledních změn. Bez @p rescue_path se ignoruje.
 *
 * @post Při platném @p buf a `size > 0` je v @p buf ukončený řetězec.
 */
extern void mzdisk_dlg_save_failure_text ( char *buf, size_t size, en_MZDSK_RES res,
                                           const char *detail, const char *rescue_path,
                                           bool rescue_current );


/**
 * @brief Zkrátí délku textu tak, aby nekončil neúplným znakem UTF-8.
 *
 * Projde poslední vícebajtovou sekvenci v `s[0 .. len)`: je-li úvodní
 * bajt sekvence (0xC0-0xFF) blíž ke konci, než kolik bajtů sekvence
 * potřebuje, vrátí pozici úvodního bajtu. Neplatná data (osamělé
 * pokračovací bajty bez úvodního) nechá beze změny.
 *
 * @param s   Text (nemusí být ukončený nulou v rozsahu `len`); NULL = 0.
 * @param len Počet platných bajtů textu.
 * @return Délka <= @p len končící celým znakem UTF-8.
 */
extern size_t mzdisk_dlg_utf8_cut_len ( const char *s, size_t len );


/**
 * @brief Připojí formátovaný řádek (typicky "jméno: důvod\n") k bufferu chyb s ořezem.
 *
 * Sdílený pomocník pro sběr chyb hromadných operací (Get, Put, Delete
 * ve FSMZ, CP/M a MRS). Na rozdíl od holého `snprintf ( buf + len, size - len, ... )`
 * nikdy nezapíše za konec bufferu: při zaplnění zkrátí text na
 * nejvýš `size - 1` bajtů (po celých znacích UTF-8, mzdisk_dlg_utf8_cut_len()).
 * Když ořez UTF-8 skončí pod `size - 1`, další volání může ještě připojit
 * začátek dalšího řádku do zbylých 1 až 3 bajtů (vždy v mezích bufferu).
 *
 * @param buf  Buffer chyb (ukončený nulou na pozici `*len`); NULL = bez efektu.
 * @param size Velikost @p buf v bajtech; 0 = bez efektu.
 * @param len  Vstup/výstup: aktuální délka textu v @p buf; NULL = bez efektu.
 *             Záporná hodnota se bere jako 0.
 * @param fmt  Formát printf (přeložené části předává volající jako argumenty).
 * @return true = celý řádek se vešel; false = ořez, plný buffer nebo neplatné argumenty.
 *
 * @pre `*len <= strlen ( buf )` a `buf[*len] == '\0'` (pokud `*len < size`).
 * @post Při platných argumentech `0 <= *len <= size - 1`, `buf[*len] == '\0'`.
 */
extern bool mzdisk_dlg_append_line ( char *buf, size_t size, int *len, const char *fmt, ... )
#if defined ( __GNUC__ )
    __attribute__ ( ( format ( printf, 4, 5 ) ) )
#endif
    ;



/**
 * @brief Připojí řádek chyby souboru "kdo: důvod" k bufferu chyb hromadné operace.
 *
 * Jediné místo, kde se skládá text chyby po souborech (Delete ve FSMZ, CP/M
 * a MRS, Attributes ve FSMZ a CP/M). Důvod je `_ ( mzdisk_dlg_res_reason ( res ) )`
 * podle vlastního kódu chyby souboru. Jméno souboru (@p who) skládá volající
 * podle FS: FSMZ jméno, MRS "JMÉNO.EXT", CP/M "JMÉNO.EXT (user N)"
 * (přeložený msgid "%s (user %d)"). Délku textu v bufferu si funkce zjistí
 * sama (strlen); ořez po celých znacích UTF-8 zajistí mzdisk_dlg_append_line().
 *
 * @param buf      Buffer chyb ukončený nulou; NULL = bez efektu.
 * @param size     Velikost @p buf v bajtech; 0 = bez efektu.
 * @param who      Jméno souboru pro řádek; NULL = bez efektu.
 * @param res      Kód chyby knihovní operace souboru.
 * @param trailing true = řádek končí '\n' (tvar chyby Delete, každý řádek);
 *                 false = '\n' se vloží jen před řádek, který není první
 *                 (tvar chyby Attributes, bez koncového '\n').
 * @return true = celý řádek se vešel; false = ořez, plný buffer nebo neplatné argumenty.
 *
 * @pre @p buf je ukončený nulou v rozsahu @p size.
 * @post @p buf zůstane ukončený nulou a nepřeteče.
 */
extern bool mzdisk_dlg_append_file_error ( char *buf, size_t size, const char *who, en_MZDSK_RES res,
                                           bool trailing );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DIALOGS_H */
