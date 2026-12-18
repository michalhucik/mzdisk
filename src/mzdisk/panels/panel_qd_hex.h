/**
 * @file panel_qd_hex.h
 * @brief Panel Hexdump pro Quick Disk: lineární pohled na bajty obrazu, hledání, export rozsahu a editace kopie (čisté C).
 *
 * Hexdump Quick Disku nepoužívá sektorový model disket (panel_hexdump.h):
 * obraz je jeden lineární soubor. Pohled vždy ukazuje celý soubor po 16 B
 * na řádek (poslední řádek může být kratší); přepínač offsetů volí, zda
 * sloupec offsetu a Go to pracují s offsetem souboru (od 0, výchozí),
 * nebo s offsetem stopy (jako mapa Track a `mzdsk-qd blocks`; na offsety
 * stopy přepne i "View bytes" z Track). U QDF je stopa
 * posunutá o 16 B hlavičky souboru (offset stopy = offset souboru - 16)
 * a hlavička QDF offset stopy nemá; u MZQ jsou oba offsety shodné.
 * Zadání: `devdocs/quick-disk/studie/03-gui.md` (oddíl Track a Hexdump),
 * úkol 10 plánu `devdocs/quick-disk/plan.md`.
 *
 * Dokument panel nikdy nemění. "Edit copy" pracuje nad snímkem bajtů
 * a ukládá ho jen do jiného souboru; akce, která by neuloženou editaci
 * ztratila, čeká na volbu (panel_qd_hex_request(), rozhodnutí RB8 plánu
 * `devdocs/quick-disk/plan-etapa-b.md`).
 *
 * Model nedrží ukazatele do dokumentu kromě klíče (porovnává se, nečte):
 * bajty bere render z panel_qd_hex_bytes() nad dokumentem, který dostane
 * spolu s modelem.
 *
 * Architektura panel-split:
 *   panel_qd_hex.h/.c          - model (testy test_gui_panel_qd_hex)
 *   panel_qd_hex_imgui.cpp/.h  - render pohledu, lišty a inspektoru přes ImGui
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_HEX_H
#define MZDISK_PANEL_QD_HEX_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "media.h"
#include "panels/panel_hexdump.h"
#include "panels/panel_qd_maint.h"


/** @brief Počet bajtů na řádek pohledu. */
#define PANEL_QD_HEX_COLS 16

/** @brief Velikost bufferu pole Go to včetně nuly. */
#define PANEL_QD_HEX_GOTO_MAX 24

/** @brief Velikost bufferu pole hledání včetně nuly (UTF-8). */
#define PANEL_QD_HEX_FIND_MAX 200

/** @brief Nejdelší hledaný vzor v bajtech. */
#define PANEL_QD_HEX_PATTERN_MAX 64

/** @brief Doplněk jména zdroje v navrženém jménu uložené editace ("jméno-edited.qdf"). */
#define PANEL_QD_HEX_COPY_SUFFIX "-edited"


/**
 * @brief Druh offsetu ve sloupci offsetu a v poli Go to.
 */
typedef enum en_PANEL_QD_HEX_OFFSETS {
    PANEL_QD_HEX_OFF_TRACK = 0,     /**< Offset stopy (u QDF bez 16 B hlavičky; hlavička offset nemá). */
    PANEL_QD_HEX_OFF_FILE           /**< Offset souboru obrazu od 0. */
} en_PANEL_QD_HEX_OFFSETS;


/**
 * @brief Výsledek posledního hledání (text pod polem, barva).
 */
typedef enum en_PANEL_QD_HEX_FIND {
    PANEL_QD_HEX_FIND_NONE = 0,     /**< Ještě se nehledalo, nebo se vzor změnil. */
    PANEL_QD_HEX_FIND_FOUND,        /**< Nález, kurzor stojí na jeho prvním bajtu. */
    PANEL_QD_HEX_FIND_WRAPPED,      /**< Nález až po přetočení přes konec nebo začátek obrazu. */
    PANEL_QD_HEX_FIND_NOT_FOUND,    /**< Vzor v obrazu není, kurzor se nepohnul. */
    PANEL_QD_HEX_FIND_INVALID       /**< Text vzoru nejde rozebrat, důvod je ve `find_error`. */
} en_PANEL_QD_HEX_FIND;


/**
 * @brief Akce, která s neuloženou editací čeká na volbu Save copy / Discard / Cancel.
 */
typedef enum en_PANEL_QD_HEX_PENDING {
    PANEL_QD_HEX_PENDING_NONE = 0,  /**< Nic nečeká, dotaz je zavřený. */
    PANEL_QD_HEX_PENDING_LEAVE,     /**< Konec editace (Esc, vypnutí Edit copy). */
    PANEL_QD_HEX_PENDING_TAB,       /**< Přepnutí na jiný panel (`pending_tab`). */
    PANEL_QD_HEX_PENDING_OPEN,      /**< Open, Open Recent nebo New Disk do téhož okna; cestu drží session (pending_hex_open_path). */
    PANEL_QD_HEX_PENDING_RELOAD,    /**< Reload obrazu ze souboru (dotaz bez Save copy). */
    PANEL_QD_HEX_PENDING_CLOSE,     /**< Zavření obrazu nebo okna. */
    PANEL_QD_HEX_PENDING_EXIT       /**< Ukončení aplikace. */
} en_PANEL_QD_HEX_PENDING;


/**
 * @brief Výsledek panel_qd_hex_handle_keys().
 */
typedef enum en_PANEL_QD_HEX_KEY {
    PANEL_QD_HEX_KEY_NONE = 0,      /**< Klávesy nic nezměnily. */
    PANEL_QD_HEX_KEY_HANDLED,       /**< Změnil se kurzor, sloupec, bajt, nebo vznikl dotaz na neuloženou editaci. */
    PANEL_QD_HEX_KEY_SAVE           /**< Ctrl+Enter v editaci se změnou: volající otevře Save copy. */
} en_PANEL_QD_HEX_KEY;


/**
 * @brief Model panelu Hexdump Quick Disku (jeden na session, člen `qd_hex`).
 *
 * Editace nikdy nemění dokument: "Edit copy" vezme snímek bajtů obrazu
 * (`edit_data`), mění jen ten a Save copy ho uloží do jiného souboru. Dokud
 * editace trvá, panel ukazuje, prohledává a exportuje snímek
 * (panel_qd_hex_bytes()) a změna dokumentu ho nenahradí (`base_revision`,
 * panel_qd_hex_edit_stale()).
 *
 * Invarianty (po panel_qd_hex_load() s dokumentem):
 * - `cursor < file_size` při `file_size > 0`, jinak 0;
 * - `header_size` je QD_QDF_HEADER_SIZE u QDF (nejvýš `file_size`), 0 u MZQ;
 * - `goto_error` a `find_error` jsou NULL nebo msgid se statickou životností;
 * - `edit_mode` právě když `edit_data` a `edit_orig` nejsou NULL (délka `file_size`);
 * - `edit_changed` = počet bajtů, ve kterých se `edit_data` liší od `edit_orig`;
 * - `pending` jiné než NONE jen s neuloženou editací; `saving` jen v editaci;
 * - `hit_len > 0` jen s platným nálezem `[hit_off, hit_off + hit_len)` uvnitř obrazu.
 *
 * Vlastnictví: `edit_data` a `edit_orig` alokuje panel_qd_hex_edit_begin(),
 * uvolní panel_qd_hex_edit_discard() nebo panel_qd_hex_reset(). `key_doc`
 * a `key_data` slouží jen k porovnání. Strukturu proto nekopírovat
 * přiřazením; vynulovaná struktura je platný prázdný model.
 */
typedef struct st_PANEL_QD_HEX_DATA {
    bool is_loaded;                 /**< Model odpovídá dokumentu (klíč níže). */
    const void *key_doc;            /**< Dokument při naplnění (jen porovnání). */
    const uint8_t *key_data;        /**< Data obrazu při naplnění (jen porovnání). */
    uint32_t key_size;              /**< Délka obrazu při naplnění. */
    uint32_t revision;              /**< Revize dokumentu při naplnění. */
    int format;                     /**< en_QD_FORMAT obrazu. */
    uint32_t file_size;             /**< Délka souboru obrazu. */
    uint32_t header_size;           /**< Bajty před stopou (QDF 16, MZQ 0). */
    int offsets;                    /**< en_PANEL_QD_HEX_OFFSETS (přežije načtení). */
    uint32_t cursor;                /**< Vybraný bajt jako offset souboru. */
    bool scroll_to_cursor;          /**< Žádost renderu: posunout pohled na kurzor (render ji shodí). */
    char goto_buf[PANEL_QD_HEX_GOTO_MAX];   /**< Text pole Go to. */
    const char *goto_error;         /**< Důvod odmítnutí posledního Go to (msgid); NULL = žádný. */

    bool find_open;                 /**< Řádek hledání je vidět. */
    bool find_focus;                /**< Žádost renderu: dát fokus poli hledání (render ji shodí). */
    char find_buf[PANEL_QD_HEX_FIND_MAX];   /**< Text vzoru (přežije zavření řádku i načtení). */
    int find_state;                 /**< en_PANEL_QD_HEX_FIND. */
    const char *find_error;         /**< Důvod neplatného vzoru (msgid); NULL = žádný. */
    uint32_t hit_off;               /**< Offset souboru posledního nálezu. */
    uint32_t hit_len;               /**< Délka posledního nálezu; 0 = žádný. */

    bool edit_mode;                 /**< Editace kopie běží. */
    uint8_t *edit_data;             /**< Upravovaný snímek obrazu (vlastní model). */
    uint8_t *edit_orig;             /**< Snímek při začátku editace (vlastní model). */
    uint32_t edit_changed;          /**< Počet změněných bajtů; 0 = beze změny. */
    uint32_t base_revision;         /**< Revize dokumentu, ze které snímek vznikl. */
    bool cursor_in_ascii;           /**< Kurzor patří sloupci znaků (klik, v editaci i Tab); editace tam píše a jde za ním vodorovný posuv. */
    bool cursor_low_nibble;         /**< Další hex číslice patří dolnímu nibblu. */
    char bad_char;                  /**< Napsaný znak, který v sadě není; 0 = žádný. */
    int pending;                    /**< en_PANEL_QD_HEX_PENDING. */
    int pending_tab;                /**< Cílový panel (en_MZDISK_TAB) při PANEL_QD_HEX_PENDING_TAB. */
    bool saving;                    /**< Souborový dialog Save copy je otevřený; `pending` čeká na jeho výsledek. */

    bool export_open;               /**< Formulář Export range je otevřený. */
    char export_from[PANEL_QD_HEX_GOTO_MAX]; /**< Pole From (podle `offsets`). */
    char export_len[PANEL_QD_HEX_GOTO_MAX];  /**< Pole Length. */
    uint32_t export_off;            /**< Rozsah pro souborový dialog: offset souboru. */
    uint32_t export_count;          /**< Rozsah pro souborový dialog: délka; 0 = žádný. */
} st_PANEL_QD_HEX_DATA;


/**
 * @brief Uvolní editaci a vynuluje model (nenačtený, offsety souboru PANEL_QD_HEX_OFF_FILE).
 * @param d Model (platný nebo vynulovaný); NULL = nic.
 * @post Neuložená editace je pryč; dotaz na ni klade volající předem (panel_qd_hex_request()).
 */
extern void panel_qd_hex_reset ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Naplní model z dokumentu, pokud neodpovídá jeho obsahu (dokument, data, délka, revize).
 *
 * Volbu offsetů zachová; kurzor ořízne na novou délku (stejný dokument)
 * nebo vrátí na 0 (jiný dokument). Nález hledání zahodí, text vzoru nechá.
 * Během editace nedělá nic: panel ukazuje snímek, i když se dokument mezitím
 * změnil; model se dorovná po skončení editace.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; NULL nebo bez dat = nenačtený model s délkou 0 (i editace zanikne).
 * @return true = model se znovu naplnil.
 */
extern bool panel_qd_hex_load ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Počet řádků pohledu (16 B na řádek, poslední může být kratší).
 * @param d Model.
 * @return Počet řádků; 0 bez dat.
 */
extern uint32_t panel_qd_hex_line_count ( const st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Počet bajtů řádku.
 * @param d    Model.
 * @param line Řádek od 0.
 * @return PANEL_QD_HEX_COLS, u posledního řádku zbytek (1 až 16); 0 mimo pohled.
 */
extern uint32_t panel_qd_hex_line_bytes ( const st_PANEL_QD_HEX_DATA *d, uint32_t line );


/**
 * @brief Převede offset souboru na offset stopy.
 * @param d         Model.
 * @param file_off  Offset souboru.
 * @param track_off Výstup (smí být NULL).
 * @return false pro bajt hlavičky QDF nebo offset mimo soubor (offset stopy nemá).
 */
extern bool panel_qd_hex_track_offset ( const st_PANEL_QD_HEX_DATA *d, uint32_t file_off, uint32_t *track_off );


/**
 * @brief Počet šestnáctkových číslic sloupce offsetu (nejméně 4, podle délky souboru).
 * @param d Model.
 * @return 4 až 8.
 */
extern int panel_qd_hex_offset_digits ( const st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Popisek řádku ve sloupci offsetu podle volby offsetů.
 *
 * Offset prvního bajtu řádku šestnáctkově na panel_qd_hex_offset_digits()
 * číslic; v režimu stopy řádek hlavičky QDF "-".
 *
 * @param d    Model.
 * @param line Řádek.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_hex_line_label ( const st_PANEL_QD_HEX_DATA *d, uint32_t line, char *buf, size_t size );


/**
 * @brief Rozebere text pole Go to na offset souboru.
 *
 * Číslo dekadicky, nebo šestnáctkově s předponou "0x" či příponou "h"
 * (mezery kolem se ignorují). V režimu stopy jde o offset stopy
 * (soubor = stopa + hlavička).
 *
 * @param d        Model.
 * @param text     Text pole.
 * @param file_off Výstup: offset souboru.
 * @return NULL při úspěchu, jinak msgid důvodu ("Enter an offset.",
 *         "Not a valid offset.", "The offset is outside the image.").
 */
extern const char *panel_qd_hex_parse_goto ( const st_PANEL_QD_HEX_DATA *d, const char *text, uint32_t *file_off );


/**
 * @brief Provede Go to z `goto_buf`: při úspěchu přesune kurzor, jinak nastaví `goto_error`.
 * @param d Model.
 * @return true = kurzor se přesunul.
 */
extern bool panel_qd_hex_goto ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Přesune kurzor na offset souboru (oříznutý na obraz) a požádá o posun pohledu.
 * @param d        Model.
 * @param file_off Offset souboru.
 */
extern void panel_qd_hex_set_cursor ( st_PANEL_QD_HEX_DATA *d, uint32_t file_off );


/**
 * @brief Posune kurzor o @p delta bajtů (šipky, PgUp a PgDn), oříznutý na obraz.
 * @param d     Model.
 * @param delta Posun (záporný = zpět).
 */
extern void panel_qd_hex_move ( st_PANEL_QD_HEX_DATA *d, int64_t delta );


/**
 * @brief Otevře bajty od offsetu souboru: naplní model, zvolí offsety a přesune kurzor.
 *
 * Offsety volí volající podle toho, jaké sám ukazuje: View bytes z panelu Track
 * offsety stopy, Show in Hexdump z dialogu Recover offsety souboru.
 *
 * @param d        Model.
 * @param doc      Dokument.
 * @param file_off Offset souboru (nezávisle na @p offsets).
 * @param offsets  Offsety adresního sloupce po otevření.
 */
extern void panel_qd_hex_reveal ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, uint32_t file_off,
                                  en_PANEL_QD_HEX_OFFSETS offsets );


/**
 * @brief Znak sloupce Sharp MZ ASCII (převod do UTF-8 podle sady).
 * @param b   Bajt.
 * @param jp  true = japonská sada, false = evropská.
 * @param out Výstup, nejméně 8 B; netisknutelný bajt dá ".".
 * @return true = bajt má tisknutelný znak.
 */
extern bool panel_qd_hex_char ( uint8_t b, bool jp, char *out );


/**
 * @brief Bajty, které panel ukazuje: v editaci snímek, jinak data dokumentu.
 * @param d   Model.
 * @param doc Dokument.
 * @return Data délky `d->file_size`; NULL bez dat nebo když je dokument kratší než nedorovnaný model. Platí do konce editace, resp. do změny dokumentu.
 */
extern const uint8_t *panel_qd_hex_bytes ( const st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Zpracuje klávesy pohledu a editace (logika bez ImGui).
 *
 * Pohyb: šipky po bajtu a řádku, PgUp a PgDn po stránce, Home a End začátek
 * a konec řádku, s Ctrl začátek a konec obrazu. V editaci navíc Tab přepne
 * hex a sloupec znaků, hex číslice píšou nibbly (po dolním kurzor postoupí),
 * napsaný znak se převede do Sharp MZ ASCII podle @p jp (znak mimo sadu nic
 * nezapíše a nastaví `bad_char`), Esc editaci ukončí
 * (PANEL_QD_HEX_PENDING_LEAVE) a Ctrl+Enter se změnou žádá Save copy. Ctrl bez
 * Alt je zkratka aplikace a nic nepíše (panel_hexdump_key_input_mode()).
 *
 * @param d         Model; nesmí být NULL.
 * @param k         Klávesy snímku.
 * @param page_rows Počet celých viditelných řádků (nejméně 1); víc řádků by PgUp a PgDn přeskočily.
 * @param jp        Japonská sada znaků.
 * @return en_PANEL_QD_HEX_KEY. Čeká-li dotaz nebo souborový dialog, vždy NONE.
 */
extern en_PANEL_QD_HEX_KEY panel_qd_hex_handle_keys ( st_PANEL_QD_HEX_DATA *d, const st_HEXDUMP_KEYS *k, int page_rows, bool jp );


/**
 * @brief Zda se vedle řádků ukáže inspektor.
 *
 * Kromě prahu společného s disketou se musí vedle inspektoru vejít celý rám
 * řádků: offset má u Quick Disku víc číslic než u diskety a zaokrouhlení při
 * jiném měřítku rám rozšíří, řádky by tak dostaly zbytečný vodorovný posuvník.
 *
 * @param avail_w Šířka plochy panelu (px, jako ostatní parametry).
 * @param min_w   Nejmenší šířka plochy s inspektorem (PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W).
 * @param insp_w  Šířka inspektoru.
 * @param frame_w Šířka celého rámu se svislým posuvníkem a mezerou před inspektorem.
 * @return true = ukázat.
 * @note Čistá funkce.
 */
extern bool panel_qd_hex_inspector_shown ( float avail_w, float min_w, float insp_w, float frame_w );


/* ------------------------------------------------------------------------
 * Hledání
 * ------------------------------------------------------------------------ */


/**
 * @brief Rozebere vzor hledání na bajty.
 *
 * Vzor je posloupnost částí oddělených mezerou nebo čárkou: hex bajty
 * (sudý počet číslic, smí mít předponu "0x" nebo příponu "h", např. `A5 16`,
 * `0xA5`, `A516`) a text v uvozovkách (`"HELLO"`), který se převede do Sharp
 * MZ ASCII zvolené sady. Části se spojí za sebe.
 *
 * @param text Text vzoru (UTF-8).
 * @param jp   true = japonská sada, false = evropská.
 * @param out  Výstup, nejméně @p max bajtů; při chybě nedefinovaný.
 * @param n    Výstup: délka vzoru; při chybě 0.
 * @param max  Nejvyšší délka vzoru.
 * @return NULL při úspěchu, jinak msgid důvodu.
 */
extern const char *panel_qd_hex_parse_pattern ( const char *text, bool jp, uint8_t *out, uint32_t *n, uint32_t max );


/**
 * @brief Najde další (předchozí) výskyt vzoru od kurzoru a přesune na něj kurzor.
 *
 * Stojí-li kurzor na posledním nálezu stejné délky, hledá se až za ním (před
 * ním), jinak i na kurzoru. Na konci (začátku) obrazu se hledání jednou
 * přetočí. Doba je lineární v délce obrazu (Knuth-Morris-Pratt), takže ani
 * vzor ze samých nul snímek nezdrží.
 *
 * @param d        Model.
 * @param doc      Dokument (v editaci se hledá ve snímku).
 * @param pat      Vzor.
 * @param n        Délka vzoru (1 až PANEL_QD_HEX_PATTERN_MAX).
 * @param backward true = směrem k začátku.
 * @return true = nalezeno: kurzor a `hit_*` na nálezu, `find_state` FOUND nebo
 *         WRAPPED; false = kurzor beze změny, `find_state` NOT_FOUND.
 */
extern bool panel_qd_hex_find ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, const uint8_t *pat, uint32_t n, bool backward );


/**
 * @brief Otevře řádek hledání a požádá o fokus jeho pole (Ctrl+F).
 * @param d Model; NULL = nic.
 */
extern void panel_qd_hex_find_show ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Zavře řádek hledání; text vzoru i poslední nález zůstanou pro F3, zvýraznění zmizí (kreslí se jen s řádkem).
 * @param d Model; NULL = nic.
 */
extern void panel_qd_hex_find_hide ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Najde další výskyt textu z pole hledání (F3, Shift+F3, Enter, tlačítka).
 *
 * S prázdným polem jen otevře řádek hledání (panel_qd_hex_find_show()).
 * Neplatný vzor řádek otevře a nastaví `find_error`.
 *
 * @param d        Model.
 * @param doc      Dokument.
 * @param jp       Japonská sada znaků (text v uvozovkách).
 * @param backward true = směrem k začátku.
 * @return true = nalezeno.
 */
extern bool panel_qd_hex_find_next ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, bool jp, bool backward );


/* ------------------------------------------------------------------------
 * Editace kopie
 * ------------------------------------------------------------------------ */


/**
 * @brief Začne editaci: vezme snímek bajtů dokumentu.
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument s daty; nemění se.
 * @return true = editace běží (i když už běžela); false = bez dat nebo bez paměti, model beze změny.
 */
extern bool panel_qd_hex_edit_begin ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Zapíše bajt do snímku; dokument se nemění.
 * @param d        Model.
 * @param file_off Offset souboru.
 * @param value    Hodnota.
 * @return false = editace neběží nebo offset mimo obraz.
 * @post Změní-li se bajt posledního nálezu hledání, nález zaniká (`hit_len` 0, `find_state` NONE).
 */
extern bool panel_qd_hex_edit_set_byte ( st_PANEL_QD_HEX_DATA *d, uint32_t file_off, uint8_t value );


/**
 * @brief Ukončí editaci a zahodí snímek i čekající akci.
 * @param d Model; NULL nebo bez editace = nic.
 * @post `edit_mode` false, alokace uvolněné, `pending` NONE, `saving` false;
 *       panel znovu ukazuje dokument.
 */
extern void panel_qd_hex_edit_discard ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Zda má editace neuložené změny.
 * @param d Model.
 * @return true = editace běží a aspoň jeden bajt se liší od výchozího snímku.
 */
extern bool panel_qd_hex_edit_dirty ( const st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Zda se dokument od začátku editace změnil (kopie vychází z dřívějšího stavu).
 * @param d   Model.
 * @param doc Dokument.
 * @return true = editace běží a revize dokumentu je jiná než `base_revision`.
 */
extern bool panel_qd_hex_edit_stale ( const st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Zda panel bere znaky z textového vstupu (editace ve sloupci znaků, vzor panel_hexdump_wants_text_input()).
 * @param d Model.
 * @return true = rám má zapnout textový vstup SDL.
 */
extern bool panel_qd_hex_wants_text_input ( const st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Ohlásí akci, která by editaci ztratila.
 *
 * Bez editace nic. Editaci beze změn tiše ukončí a akce smí pokračovat.
 * S neuloženou editací zapíše akci do `pending` (render otevře dotaz)
 * a volající ji nesmí provést; provede ji až po uvolnění
 * (panel_qd_hex_pending_discard(), panel_qd_hex_save_copy()). Novější akce
 * nahradí starší, jen CLOSE a EXIT čekající akci nepřepíšou a za otevřeného
 * souborového dialogu Save copy se nepřepíše nic.
 *
 * @param d    Model; NULL = false.
 * @param kind Druh akce (ne NONE).
 * @param tab  Cílový panel při PANEL_QD_HEX_PENDING_TAB, jinak se ignoruje.
 * @return true = akce musí čekat na volbu uživatele.
 */
extern bool panel_qd_hex_request ( st_PANEL_QD_HEX_DATA *d, en_PANEL_QD_HEX_PENDING kind, int tab );


/**
 * @brief Discard v dotazu: zahodí editaci a uvolní čekající akci.
 * @param d   Model; NULL = NONE.
 * @param tab Výstup: cílový panel při TAB (smí být NULL).
 * @return Uvolněná akce, provede ji volající; NONE = nic nečekalo (model beze změny).
 */
extern en_PANEL_QD_HEX_PENDING panel_qd_hex_pending_discard ( st_PANEL_QD_HEX_DATA *d, int *tab );


/**
 * @brief Cancel v dotazu, zrušený dialog nebo neúspěšné uložení: čekající akce zanikne, editace zůstane.
 * @param d Model; NULL = nic.
 * @post `pending` NONE, `saving` false.
 */
extern void panel_qd_hex_pending_cancel ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Uloží upravený snímek do jiného souboru (Save copy) a uvolní čekající akci.
 *
 * Pravidla cíle jako ostatní kopie Quick Disku (panel_qd_maint_write_copy()):
 * soubor otevřený v některém okně, vlastní soubor okna i přes odkaz a přípona
 * jiného formátu se odmítnou. Obraz se ukládá přesně po bajtech, bez kontroly
 * obsahu (jde o ruční zásah).
 *
 * @param d        Model v editaci.
 * @param target   Výsledek mzdisk_session_check_target() zjištěný těsně před voláním.
 * @param path     Cíl (UTF-8), přepis už potvrdil souborový dialog.
 * @param doc_path Soubor dokumentu; NULL nebo "" = dokument soubor nemá.
 * @param saved    Výstup: popis pokusu (panel_qd_maint_saved_failure_text()); nesmí být NULL.
 * @param released Výstup: čekající akce k provedení, NONE = žádná; nesmí být NULL.
 * @param tab      Výstup: cílový panel při TAB (smí být NULL).
 * @return MZDSK_QD_OK = uloženo a editace skončila; jinak kód chyby, editace
 *         i její změny zůstanou a čekající akce zanikne (`*released` NONE).
 */
extern en_MZDSK_QD_RES panel_qd_hex_save_copy ( st_PANEL_QD_HEX_DATA *d, en_MZDISK_TARGET target, const char *path,
                                                const char *doc_path, st_PANEL_QD_MAINT_SAVED *saved,
                                                en_PANEL_QD_HEX_PENDING *released, int *tab );


/* ------------------------------------------------------------------------
 * Export rozsahu
 * ------------------------------------------------------------------------ */


/**
 * @brief Zapíše rozsah bajtů obrazu do souboru tak, jak leží v obrazu, s kontrolou cíle (Hexdump i Export block panelu Track).
 * @param data   Bajty obrazu (panel_qd_hex_bytes() nebo data dokumentu).
 * @param size   Jejich délka.
 * @param from   Offset prvního bajtu v souboru obrazu.
 * @param len    Délka (> 0).
 * @param target Výsledek mzdisk_session_check_target() zjištěný těsně před voláním.
 * @param path   Cíl (UTF-8); existující soubor se nahradí (přepis potvrdil volající).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX pro prázdný rozsah, rozsah mimo obraz
 *         a @p data NULL; MZDSK_QD_ERR_SAME_PATH při @p target jiném než
 *         MZDISK_TARGET_OK (důvod mzdisk_dlg_target_reason()); MZDSK_QD_ERR_IO při
 *         chybě zápisu (errno). Při chybě zůstane existující cíl beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_hex_export_bytes ( const uint8_t *data, uint32_t size, uint32_t from, uint32_t len,
                                                   en_MZDISK_TARGET target, const char *path );


/**
 * @brief Otevře formulář Export range s rozsahem od kurzoru (u nálezu hledání jeho délka, jinak 256 B nebo do konce obrazu).
 * @param d Model s daty.
 */
extern void panel_qd_hex_export_show ( st_PANEL_QD_HEX_DATA *d );


/**
 * @brief Ověří pole formuláře Export range a vrátí rozsah.
 * @param d    Model.
 * @param from Výstup: offset souboru (smí být NULL).
 * @param len  Výstup: délka (smí být NULL).
 * @return NULL = rozsah platí, jinak msgid důvodu.
 */
extern const char *panel_qd_hex_export_check ( const st_PANEL_QD_HEX_DATA *d, uint32_t *from, uint32_t *len );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_HEX_H */
