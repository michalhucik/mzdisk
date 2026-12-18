/**
 * @file panel_qd_info.h
 * @brief Panel Info pro Quick Disk: datový model souhrnu, volného místa a nálezů (čisté C).
 *
 * Model se plní z dokumentu mzdsk_qd (st_MZDSK_QD_DOC) při načtení a po
 * každém uložení; drží jen čísla a druhy nálezů, žádné ukazatele do
 * dokumentu. Texty hodnot skládají funkce panel_qd_info_*_value() až při
 * kreslení, takže se přeloží do aktuálního jazyka (popisky i hodnoty jsou
 * msgid, `_()` uvnitř funkcí).
 *
 * Architektura panel-split:
 *   panel_qd_info.h/.c        - model a texty (čisté C, testy test_gui_panel_qd_info)
 *   panel_qd_info_imgui.cpp/.h - render karet přes ImGui
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_INFO_H
#define MZDISK_PANEL_QD_INFO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_qd/mzdsk_qd.h"


/** @brief Doporučená velikost bufferu pro text jedné hodnoty (panel_qd_info_row_value(), _space_value()). */
#define PANEL_QD_INFO_VALUE_MAX 128


/**
 * @brief Řádky karty souhrnu Quick Disku (v pořadí zobrazení).
 */
typedef enum en_PANEL_QD_INFO_ROW {
    PANEL_QD_INFO_ROW_FORMAT = 0,   /**< "Image format": QDF nebo MZQ. */
    PANEL_QD_INFO_ROW_SIZE,         /**< "File size": skutečná délka souboru v B. */
    PANEL_QD_INFO_ROW_USUAL_SIZE,   /**< "Usual size": QDF QD_QDF_FILE_SIZE, MZQ "up to" QD_MZQ_MAX_SIZE. */
    PANEL_QD_INFO_ROW_HEADER,       /**< "Header": QDF 16 B, MZQ bez hlavičky. */
    PANEL_QD_INFO_ROW_FILES,        /**< "Files": počet souborů výpisu; bez výpisu nebo s nálezem MZDSK_QD_F_NO_COUNT "Unknown". */
    PANEL_QD_INFO_ROW_BLOCKS,       /**< "Blocks found": bloky rozboru stopy (i za rozsahem počtu), bez výpisu "Unknown". */
    PANEL_QD_INFO_ROW_EDITING,      /**< "Editing": úpravy povolené jen u čistého obrazu (mzdsk_qd_doc_is_clean()). */
    PANEL_QD_INFO_ROW_COUNT         /**< Počet řádků (není řádek). */
} en_PANEL_QD_INFO_ROW;


/**
 * @brief Řádky oddílu volného místa (qd_dir_space(), studie 03-gui, bod 4 Directory).
 */
typedef enum en_PANEL_QD_SPACE_ROW {
    PANEL_QD_SPACE_ROW_FREE = 0,    /**< "Free": bajty od konce posledního souboru po mez. */
    PANEL_QD_SPACE_ROW_LARGEST,     /**< "Largest next file": nejdelší tělo dalšího souboru; "No space", když se nevejde ani prázdné. */
    PANEL_QD_SPACE_ROW_FILES_LEFT,  /**< "Files left": kolik souborů ještě dovolí počet. */
    PANEL_QD_SPACE_ROW_LIMIT,       /**< "Limit": "Limited by block #N" (chráněný blok), "End of track" (QDF), "MZQ size limit". */
    PANEL_QD_SPACE_ROW_COUNT        /**< Počet řádků (není řádek). */
} en_PANEL_QD_SPACE_ROW;


/**
 * @brief Jeden nález obrazu v seznamu panelu.
 */
typedef struct st_PANEL_QD_INFO_FINDING {
    int kind;                       /**< Druh nálezu (en_MZDSK_QD_FINDING). */
    uint32_t count;                 /**< Počet podle st_MZDSK_QD_FINDINGS::n (u neznámých dat bajty, u chybějících bloků bloky). */
} st_PANEL_QD_INFO_FINDING;


/**
 * @brief Model panelu Info pro Quick Disk.
 *
 * Invarianty (po panel_qd_info_load() s dokumentem):
 * - `is_loaded` = model odpovídá dokumentu z posledního načtení;
 * - `files` a `blocks` platí jen s `dir_ok` (knihovna výpis otevře i u stopy
 *   bez bloku s počtem, pak s 0 soubory);
 * - hodnoty volného místa platí jen se `space_ok`; `limit_block` je index
 *   bloku v rozboru stopy (0 = blok s počtem, jako sloupec # v `mzdsk-qd blocks`),
 *   jehož začátek (sync) je mezí zápisu, jinak -1;
 * - `findings[0..n_findings-1]` jsou nenulové nálezy v pořadí en_MZDSK_QD_FINDING.
 *
 * Vlastnictví: struktura nedrží ukazatele, smí se kopírovat.
 */
typedef struct st_PANEL_QD_INFO_DATA {
    bool is_loaded;                 /**< Model je naplněný z dokumentu. */
    uint32_t revision;              /**< st_MZDSK_QD_DOC::revision v okamžiku naplnění. */
    int format;                     /**< en_QD_FORMAT obrazu (QD_FORMAT_QDF, QD_FORMAT_MZQ). */
    uint32_t file_size;             /**< Délka souboru (obrazu) v B. */
    bool dir_ok;                    /**< Výpis souborů jde otevřít (st_MZDSK_QD_DOC::dir_ok). */
    uint32_t files;                 /**< Počet souborů výpisu (jen s dir_ok). */
    uint32_t blocks;                /**< Počet bloků rozboru stopy (jen s dir_ok). */
    bool clean;                     /**< Obraz je čistý, smí se upravovat. */
    bool space_ok;                  /**< Volné místo jde spočítat (st_MZDSK_QD_DOC::space_ok). */
    uint32_t free_bytes;            /**< Volné bajty (jen se space_ok). */
    uint32_t max_body;              /**< Nejdelší tělo dalšího souboru (jen se space_ok). */
    uint32_t files_left;            /**< Zbývající soubory podle počtu (jen se space_ok). */
    bool fits;                      /**< Vejde se aspoň soubor s prázdným tělem (jen se space_ok). */
    bool blocked;                   /**< Mez dává chráněný blok (jen se space_ok). */
    int limit_block;                /**< Index chráněného bloku, který je mezí, nebo -1. */
    int n_findings;                 /**< Počet položek ve findings. */
    st_PANEL_QD_INFO_FINDING findings[MZDSK_QD_F_COUNT];   /**< Nenulové nálezy. */
    uint32_t unknown_first;         /**< Offset prvního neznámého bajtu v souboru obrazu (st_MZDSK_QD_FINDINGS::unknown_first, u QDF + 16), nebo UINT32_MAX. */
} st_PANEL_QD_INFO_DATA;


/**
 * @brief Naplní model z dokumentu Quick Disku.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; NULL = model se vynuluje (is_loaded false).
 * @post Model odpovídá dokumentu (invarianty st_PANEL_QD_INFO_DATA); dokument se nemění.
 */
extern void panel_qd_info_load ( st_PANEL_QD_INFO_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Popisek řádku souhrnu jako msgid (N_()).
 * @param row Řádek (en_PANEL_QD_INFO_ROW).
 * @return Statický msgid; "" pro řádek mimo rozsah.
 */
extern const char *panel_qd_info_row_label ( int row );


/**
 * @brief Text hodnoty řádku souhrnu, přeložený při volání.
 *
 * @param d    Model; NULL nebo nenačtený = prázdný text.
 * @param row  Řádek (en_PANEL_QD_INFO_ROW); mimo rozsah = prázdný text.
 * @param buf  Výstup (UTF-8); nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_info_row_value ( const st_PANEL_QD_INFO_DATA *d, int row, char *buf, size_t size );


/**
 * @brief Popisek řádku volného místa jako msgid (N_()).
 * @param row Řádek (en_PANEL_QD_SPACE_ROW).
 * @return Statický msgid; "" pro řádek mimo rozsah.
 */
extern const char *panel_qd_info_space_label ( int row );


/**
 * @brief Text hodnoty řádku volného místa, přeložený při volání.
 *
 * Bez platného místa (`space_ok` false) je hodnotou "Unknown" a důvod dává
 * panel_qd_info_space_reason().
 *
 * @param d    Model; NULL nebo nenačtený = prázdný text.
 * @param row  Řádek (en_PANEL_QD_SPACE_ROW); mimo rozsah = prázdný text.
 * @param buf  Výstup (UTF-8); nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_info_space_value ( const st_PANEL_QD_INFO_DATA *d, int row, char *buf, size_t size );


/**
 * @brief Důvod, proč volné místo nejde spočítat (msgid).
 * @param d Model.
 * @return NULL při platném místě nebo nenačteném modelu; jinak msgid
 *         ("The file listing cannot be read." bez výpisu, "The track has no
 *         block count." s nálezem MZDSK_QD_F_NO_COUNT, jinak
 *         "The block count range is damaged.").
 */
extern const char *panel_qd_info_space_reason ( const st_PANEL_QD_INFO_DATA *d );


/**
 * @brief GUI kopie popisku nálezu (msgid, shodný s mzdsk_qd_finding_msgid()).
 *
 * Texty knihovny jsou značené N_() zde, aby se dostaly do katalogu `mzdisk`
 * (knihovna gettext nepoužívá). Shodu hlídá test `test_panel_qd_info_finding_table`.
 *
 * @param kind Druh nálezu (en_MZDSK_QD_FINDING); neplatný = "Unknown finding".
 * @return Statický msgid.
 */
extern const char *panel_qd_info_finding_label ( int kind );


/** @brief Velikost bufferu textu offsetu (panel_qd_offset_text()). */
#define PANEL_QD_OFFSET_MAX 16


/**
 * @brief Zapíše offset v obrazu jediným tvarem panelů Quick Disku: 0x a nejméně 5 šestnáctkových číslic ("0x02603").
 *
 * Tvar přijme Go to Hexdumpu (panel_qd_hex_parse_goto()). Zda jde o offset
 * v souboru, nebo ve stopě, musí říct popisek u čísla: u QDF se liší o 16 B hlavičky.
 *
 * @param offset Offset.
 * @param buf    Výstup; nesmí být NULL.
 * @param size   Velikost @p buf (stačí PANEL_QD_OFFSET_MAX).
 * @return @p buf.
 */
extern const char *panel_qd_offset_text ( uint32_t offset, char *buf, size_t size );


/**
 * @brief Text položky seznamu nálezů, přeložený při volání.
 *
 * Popisek z panel_qd_info_finding_label(); neznámá data mimo bloky navíc
 * "(N B, first at file offset 0x02603)", ostatní nálezy s počtem větším než 1 "(N)".
 *
 * @param d     Model.
 * @param index Index nálezu (0 .. n_findings - 1); mimo rozsah = prázdný text.
 * @param buf   Výstup (UTF-8); nesmí být NULL.
 * @param size  Velikost @p buf (> 0).
 */
extern void panel_qd_info_finding_text ( const st_PANEL_QD_INFO_DATA *d, int index, char *buf, size_t size );


/**
 * @brief Jako panel_qd_info_finding_text(), ale s offsetem stopy ("first at track offset 0x025F3").
 *
 * Pro pruh nálezu panelu Track, jehož osa, tabulka i detail uvádějí offsety stopy.
 *
 * @param d     Model.
 * @param index Index nálezu (0 .. n_findings - 1); mimo rozsah = prázdný text.
 * @param buf   Výstup (UTF-8); nesmí být NULL.
 * @param size  Velikost @p buf (> 0).
 */
extern void panel_qd_info_finding_track_text ( const st_PANEL_QD_INFO_DATA *d, int index, char *buf, size_t size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_INFO_H */
