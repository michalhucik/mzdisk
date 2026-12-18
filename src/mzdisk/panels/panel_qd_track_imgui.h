/**
 * @file panel_qd_track_imgui.h
 * @brief ImGui render panelu Track Quick Disku: souhrn, pruh nálezu, ovládání, mapa stopy, legenda, tabulka bloků a detail.
 *
 * Tenká zobrazovací vrstva nad modelem panel_qd_track.h podle zadání
 * `devdocs/quick-disk/concepts/track.spec.md` (v2). Panel nic nezapisuje;
 * požadavky na přepnutí panelu (Show in Info, Open Maintenance, View bytes,
 * Show in Directory) a potvrzený formulář Export block vrací
 * st_PANEL_QD_TRACK_FRAME a provede je rám okna.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_TRACK_IMGUI_H
#define MZDISK_PANEL_QD_TRACK_IMGUI_H

#include <stdbool.h>
#include <stdint.h>

#include "panels/panel_qd_track.h"
#include "panels/panel_qd_info.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Výsledek jednoho snímku panelu Track.
 *
 * Invarianty: `show_tab` je -1 nebo hodnota en_MZDISK_TAB; `hex_offset`
 * je UINT32_MAX nebo offset v souboru obrazu; `reveal_file` je -1 nebo
 * index souboru výpisu (od 0); `export_block` je -1 nebo index bloku. Požadavky nastavuje render nezávisle a v jednom
 * snímku jich může být víc (např. klik do tabulky a klávesa); rám je zpracuje
 * v pořadí show_tab, hex_offset, reveal_file a platí poslední přepnutí panelu.
 */
typedef struct st_PANEL_QD_TRACK_FRAME {
    int show_tab;           /**< Přepnout panel (Show in Info = MZDISK_TAB_INFO, Open Maintenance = MZDISK_TAB_FS_MAINT); -1 = ne. */
    uint32_t hex_offset;    /**< View bytes: otevřít Hexdump QD na tomto offsetu souboru; UINT32_MAX = ne. */
    int reveal_file;        /**< Show in Directory: přepnout na Directory QD a vybrat soubor; -1 = ne. */
    int export_block;       /**< Export block: potvrzený blok (obsah podle `export_body` modelu), rám otevře souborový dialog; -1 = ne. */
} st_PANEL_QD_TRACK_FRAME;


/**
 * @brief Vykreslí panel Track a zpracuje jeho akce.
 *
 * Model se znovu naplní, jen když neodpovídá dokumentu
 * (panel_qd_track_load(): změna revize nebo nové načtení). Shora:
 * souhrn ("Track %u B", počty bloků a souborů, čip Clean nebo nálezů),
 * u obrazu s nálezy pruh s prvním nálezem a "Show in Info", řádek
 * ovládání (zaškrtávátko výpisu úseků, Zoom to selection, Whole track;
 * při nedostatku místa se tlačítka zalomí do druhého řádku vpravo),
 * mapa stopy (závorka rozsahu počtu a značky, pás, osa), legenda
 * přítomných kategorií a tělo: tabulka bloků a detail vybraného bloku
 * vpravo (v ploše užší než PANEL_QD_TRACK_NARROW_BELOW jako sbalitelný
 * řádek pod tabulkou). V úzké a nízké ploše se tabulka zmenší až na
 * PANEL_QD_TRACK_TABLE_MIN_ROWS řádků a vynechá se legenda, případně
 * i popisek tabulky, aby řádek s akcemi zůstal celý vidět; když nestačí ani to, obsah panelu dostane
 * svislý posuvník. Klávesy (bez aktivního prvku, mimo modál): šipky
 * mění výběr, Enter = View bytes, Esc výběr zruší. Ctrl+kolečko nad pásem
 * zvětšuje kolem ukazatele, tažení pásu posouvá.
 *
 * @param d            Model; nesmí být NULL.
 * @param doc          Dokument Quick Disku session; NULL = věta "No Quick Disk data.".
 * @param info         Model Info QD (počet a text nálezů) session; smí být NULL. Musí odpovídat
 *                     revizi dokumentu (session ho obnoví při každé změně,
 *                     mzdisk_session_note_write()); zastaralý ani chybějící se
 *                     nepřepočítává, panel pak čip nálezů ani pruh s nálezem
 *                     nekreslí (zastaralé Info je chyba rámu).
 * @param name_jp      true = jména souborů v japonské sadě Sharp MZ (panel_qd_charset_jp() z kódování jmen).
 * @return Výsledek snímku.
 * @pre Uvnitř okna plochy panelu, UI vlákno.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené; dokument se nemění.
 */
st_PANEL_QD_TRACK_FRAME panel_qd_track_render ( st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc,
                                                const st_PANEL_QD_INFO_DATA *info, bool name_jp );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_TRACK_IMGUI_H */
