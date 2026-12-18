/**
 * @file shot_mode.h
 * @brief Parser voleb skrytého režimu deterministických snímků GUI.
 *
 * Režim slouží k pořizování referenčních snímků okna (PNG) z příkazové
 * řádky: aplikace otevře zadaný disk, zobrazí požadovaný panel, po několika
 * snímcích uloží back buffer do PNG a skončí. V tomto režimu se nečte ani
 * nezapisuje konfigurace (mzdisk.ini) ani rozložení oken (mzdisk-imgui.ini).
 *
 * Tento modul je čistá C logika bez závislosti na SDL3/ImGui, aby šel
 * testovat v tests/gui/.
 *
 * @par Volby:
 * - `--shot-open CESTA`  médium k otevření, DSK nebo obraz Quick Disku QDF/MZQ
 *                        (bez volby zůstane okno bez disku; u Quick Disku volby
 *                        stavu panelů DSK skončí chybou)
 * - `--shot-tab JMÉNO`   panel: info, geometry, geometry-edit (alias
 *                        geometry), boot, map, track (alias map, panel Track
 *                        Quick Disku), hexdump, dir, maint
 * - `--shot-size WxH`    velikost okna v logických pixelech (výchozí 1280x800)
 * - `--shot-out CESTA`   výstupní PNG (povinné, pokud je zadána jakákoli
 *                        volba `--shot-*`)
 * - `--shot-lang KÓD`    jazyk rozhraní (výchozí "en")
 * - `--shot-dialog JMÉNO` hned v prvním snímku otevře okno: settings, create,
 *                        about, create-lemmings (Create New Disk s presetem
 *                        Lemmings), create-map (navíc modál Custom Sector
 *                        Map pravidla stopy 16), create-rules (Lemmings
 *                        doplněný na SHOT_CREATE_RULES_COUNT pravidel,
 *                        posuvník tabulky pravidel), create-qd (médium
 *                        Quick Disk, QDF naformátovaný), create-qd-blank
 *                        (Quick Disk MZQ Blank s větou o formátu),
 *                        qd-order a qd-put-raw (modály Change order
 *                        a Put raw data adresáře načteného Quick Disku),
 *                        qd-block (Export block panelu Track nad blokem
 *                        z `--shot-map-select`, bez něj nad blokem 0),
 *                        dnd-loss (dotaz na ztracené údaje při přesunu
 *                        z Quick Disku na načtenou disketu),
 *                        file-changed (dotaz Save, když se soubor na disku
 *                        změnil; disketa i Quick Disk),
 *                        raw-get, raw-put,
 *                        raw-block (okno
 *                        Raw I/O načteného disku, raw-block v blokovém
 *                        adresování; tři raw-* vyžadují `--shot-open`),
 *                        shortcuts (modál Keyboard Shortcuts), help-menu
 *                        (rozbalená nabídka Help v menu hlavního okna)
 * - `--shot-modal JMÉNO` na konci hlavního okna kreslí vzorový modál vrstvy
 *                        dialogů s texty konceptu d2-modals-v2: confirm (A),
 *                        exists (B), error (C), rename (D), unsaved (E),
 *                        delete (F), exit (E se seznamem disků), message
 *                        (ui_message_modal), attributes (skutečný formulář
 *                        Attributes... panelu adresáře, vyžaduje `--shot-open`
 *                        a `--shot-select` se 2+ řádky); nesmí být zadána
 *                        s `--shot-dialog`
 * - `--shot-recent CESTA` položka seznamu posledních souborů (opakovatelná,
 *                        nejvýš MZDISK_CONFIG_RECENT_MAX; první = nejnovější);
 *                        přenese se jen do paměťové konfigurace
 * - `--shot-dirty`       (bez hodnoty) po načtení disku označí session jako
 *                        neuloženou (is_dirty); vyžaduje `--shot-open`
 * - `--shot-last-op STAV:TEXT` výsledek poslední operace session pro stavový
 *                        řádek: STAV je ok nebo failed (LAST_OP_OK,
 *                        LAST_OP_FAILED), TEXT se doslova zkopíruje do
 *                        last_op_msg (stavový řádek ukáže "TEXT - OK" nebo
 *                        "TEXT - FAILED", např. failed:Save -> "Save - FAILED");
 *                        ok vyžaduje `--shot-open`, failed smí i bez něj
 *                        (okno bez disku po neúspěšném otevření, např.
 *                        failed:Open)
 * - `--shot-hover nav:JMÉNO` vynucené najetí na položku navigace (jména jako
 *                        u `--shot-tab`); vyžaduje `--shot-open`
 * - `--shot-hover recent:N` vynucené najetí na N-tý řádek RECENT prázdného
 *                        stavu (od 1, nejvýš počet voleb `--shot-recent`);
 *                        nesmí být zadána s `--shot-open`
 * - `--shot-select I,J,...` po načtení disku vybere v adresáři řádky s danými
 *                        indexy (nejvýš MZDISK_SHOT_SELECT_MAX, index 0 až
 *                        MZDISK_SHOT_SELECT_INDEX_MAX); vyžaduje `--shot-open`
 * - `--shot-filter TEXT` filtr jména adresáře; vyžaduje `--shot-open`
 * - `--shot-user N`      filtr user oblasti CP/M (0 až 15); vyžaduje `--shot-open`
 * - `--shot-detail on|off` přebije viditelnost sloupce detailu adresáře bez
 *                        uložení do mzdisk.ini; vyžaduje `--shot-open`
 * - `--shot-map-select BLOK` po načtení disku vybere v Block Map soubor, kterému
 *                        patří blok mřížky BLOK (0 až MZDISK_SHOT_MAP_BLOCK_MAX,
 *                        panel_map_select_block(), dvojitý rámeček na bloku);
 *                        vyžaduje `--shot-open`; blok bez souboru je chyba
 *                        až v aplikaci (stderr, kód 1); u Quick Disku vybere
 *                        blok BLOK rozboru stopy v panelu Track (od 0, jako
 *                        sloupec # tabulky; neexistující blok je chyba)
 * - `--shot-busy`        (bez hodnoty) session načteného disku je zaneprázdněná
 *                        běžící defragmentací CP/M se vzorovým logem
 *                        (koncept d3-busy-v2, d3-maint-v2 buňka D);
 *                        vyžaduje `--shot-open`
 * - `--shot-maint JMÉNO` výsledek údržby na kartě Maintenance (koncept
 *                        d3-maint-v2): repair-ok (A, FSMZ), check-err (B,
 *                        CP/M, hypotetická data), defrag-ok (C), defrag-fail
 *                        (E, "Driver error" s logem), format-ok (F);
 *                        u Quick Disku qd-check (výsledek Check), qd-convert
 *                        (modál zprávy Convert copy), qd-format (potvrzení
 *                        Formatu se ztrátami), qd-format-ok (Format provedený
 *                        jen v paměti, výsledek v kartě), qd-compact
 *                        (potvrzení Compact, s nálezy modál Compact copy),
 *                        qd-recover (dialog Recover), qd-expert (modál Set
 *                        count, s `--shot-map-select N` Fix CRC bloku N);
 *                        vyžaduje `--shot-open`, nejde s `--shot-busy`
 * - `--shot-hex STAV`    stav panelu Hexdump po načtení disku (koncepty
 *                        d5-hexdump-v2 a d5-hexdump-states): `edit`
 *                        (editace, 3 změněné bajty 0x10 až 0x12, kurzor 0x12
 *                        na dolním nibblu), `edit-high` (totéž s kurzorem na
 *                        horním nibblu, V02), `edit-pending` (jako `edit`
 *                        a navíc odložený přepočet refresh_pending: pruh
 *                        M3 D6 pod lištou),
 *                        `block` (režim Block, předvolba CP/M Blocks na CP/M
 *                        disku, jinak Whole Disk) nebo `cursor:N` (kurzor na
 *                        bajt N, 0 až MZDISK_SHOT_HEX_CURSOR_MAX); vyžaduje
 *                        `--shot-open`; změny `edit` zůstanou jen v paměti
 *                        (neuloží se); u Quick Disku `cursor:N` (kurzor
 *                        Hexdumpu QD na offsetu souboru N a přepne na
 *                        offsety stopy jako View bytes z Track), `edit`
 *                        (editace kopie se 3 změněnými bajty za první
 *                        značkou bloku), `edit-pending` (totéž po změně
 *                        dokumentu: pruh o dřívějším stavu) a jen pro Quick
 *                        Disk `find` (řádek hledání s nálezem), `range`
 *                        (formulář Export range) a `unsaved` (editace
 *                        s dotazem před přepnutím panelu)
 * - `--shot-charset KÓD` kódování Sharp MZ znaků: raw, eu-utf8, jp-utf8,
 *                        eu-ascii, jp-ascii, eu-cg1, eu-cg2, jp-cg1, jp-cg2.
 *                        Nastaví v paměťové konfiguraci fsmz_name_charset
 *                        (en_MZDSK_NAME_CHARSET, jména FSMZ v adresáři
 *                        a Block Map) a po načtení disku kódování ASCII
 *                        sloupce Hexdumpu (en_HEXDUMP_CHARSET). Výjimka raw:
 *                        en_MZDSK_NAME_CHARSET hodnotu Raw nemá, proto raw
 *                        mění jen Hexdump (HEXDUMP_CHARSET_RAW) a jména
 *                        zůstanou výchozí (EU -> UTF-8). Kódování jména
 *                        bootstrapu (boot_name_charset) se nemění.
 *                        Vyžaduje `--shot-open`
 * - `--ui-dpi-scale X`   měřítko UI 0,5 až 4,0; platí i mimo režim snímků
 * - `--video-driver D`   ovladač videa SDL doslova (x11_support.h); nezapíná režim snímků
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_SHOT_MODE_H
#define MZDISK_SHOT_MODE_H

#include <stdbool.h>
#include <stddef.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Minimální povolené měřítko UI pro `--ui-dpi-scale`.
 *
 * Musí odpovídat UI_SCALE_MONITOR_MIN z libs/uikit/ui_scale.h. Shodu hlídá
 * static_assert v app_imgui.cpp; tato C hlavička uikit (C++) neincluduje.
 */
#define MZDISK_SHOT_DPI_SCALE_MIN 0.5f

/**
 * @brief Maximální povolené měřítko UI pro `--ui-dpi-scale`.
 *
 * Musí odpovídat UI_SCALE_MONITOR_MAX z libs/uikit/ui_scale.h (shodu hlídá static_assert
 * v app_imgui.cpp).
 */
#define MZDISK_SHOT_DPI_SCALE_MAX 4.0f

/** @brief Výchozí šířka okna ve snímkovacím režimu (logické px). */
#define MZDISK_SHOT_DEFAULT_WIDTH 1280

/** @brief Výchozí výška okna ve snímkovacím režimu (logické px). */
#define MZDISK_SHOT_DEFAULT_HEIGHT 800

/**
 * @brief Kapacita textu `--shot-last-op` v bajtech včetně ukončovací nuly.
 *
 * Musí odpovídat velikosti st_MZDISK_SESSION::last_op_msg (shodu hlídá
 * static_assert v shot_mode.c), aby se text kopíroval beze ztráty.
 */
#define MZDISK_SHOT_LAST_OP_MSG_MAX 128

/** @brief Velikost bufferu hodnoty volby `--video-driver` včetně nuly (jméno ovladače SDL nebo seznam oddělený čárkami). */
#define MZDISK_SHOT_VIDEO_DRIVER_MAX 64

/** @brief Nejvýš indexů ve volbě `--shot-select`. */
#define MZDISK_SHOT_SELECT_MAX 16

/** @brief Největší index řádku ve volbě `--shot-select` (PANEL_DIR_MAX_ROWS - 1); vyšší index nad menším adresářem aplikace ignoruje. */
#define MZDISK_SHOT_SELECT_INDEX_MAX 255

/** @brief Největší blok volby `--shot-map-select` (PANEL_MAP_MAX_BLOCKS - 1). */
#define MZDISK_SHOT_MAP_BLOCK_MAX 4095

/** @brief Největší pozice kurzoru `--shot-hex cursor:N` (PANEL_HEXDUMP_MAX_DATA - 1; vyšší pozici nad menším sektorem ořízne model). */
#define MZDISK_SHOT_HEX_CURSOR_MAX 8191

/** @brief Kapacita textu `--shot-hex` v bajtech včetně nuly. */
#define MZDISK_SHOT_HEX_MAX 32

/** @brief Kapacita textu `--shot-filter` v bajtech včetně nuly (shodná s PANEL_DIR_FILTER_MAX). */
#define MZDISK_SHOT_FILTER_MAX 64

/** @brief Kapacita kódu `--shot-charset` v bajtech včetně nuly (nejdelší kód "eu-ascii" má 8 znaků). */
#define MZDISK_SHOT_CHARSET_MAX 16


/**
 * @brief Okno otevřené volbou `--shot-dialog` (modál, okno nastavení nebo rozbalená nabídka Help).
 */
typedef enum en_MZDISK_SHOT_DIALOG {
    MZDISK_SHOT_DIALOG_NONE = 0,        /**< Žádné okno (výchozí). */
    MZDISK_SHOT_DIALOG_SETTINGS,        /**< Okno nastavení (Settings). */
    MZDISK_SHOT_DIALOG_CREATE,          /**< Okno vytvoření disku (Create New Disk), výchozí preset. */
    MZDISK_SHOT_DIALOG_ABOUT,           /**< Okno About mzdisk. */
    MZDISK_SHOT_DIALOG_RAW_GET,         /**< Okno Raw I/O Get načteného disku (vyžaduje `--shot-open`). */
    MZDISK_SHOT_DIALOG_RAW_PUT,         /**< Okno Raw I/O Put načteného disku (vyžaduje `--shot-open`). */
    MZDISK_SHOT_DIALOG_RAW_BLOCK,       /**< Okno Raw I/O Get v blokovém adresování (vyžaduje `--shot-open`). */
    MZDISK_SHOT_DIALOG_CREATE_LEMMINGS, /**< Create New Disk s presetem Lemmings (index 5, nestandardní stopa 16). */
    MZDISK_SHOT_DIALOG_CREATE_MAP,      /**< Create New Disk s presetem Lemmings a otevřeným modálem Custom Sector Map (pravidlo stopy 16). */
    MZDISK_SHOT_DIALOG_CREATE_RULES,    /**< Create New Disk s presetem Lemmings doplněným o pravidla nad 5 (preset Custom, posuvník tabulky). */
    MZDISK_SHOT_DIALOG_SHORTCUTS,       /**< Modál Keyboard Shortcuts (Help > Keyboard Shortcuts...). */
    MZDISK_SHOT_DIALOG_HELP_MENU,       /**< Rozbalená nabídka Help v menu hlavního okna (není modál; nic se nespouští). */
    MZDISK_SHOT_DIALOG_CREATE_QD,       /**< Create New Disk s médiem Quick Disk (QDF, Formatted). */
    MZDISK_SHOT_DIALOG_CREATE_QD_BLANK, /**< Create New Disk s médiem Quick Disk, MZQ, Blank (věta "Format this disk before adding files."). */
    MZDISK_SHOT_DIALOG_QD_ORDER,        /**< Change order adresáře Quick Disku s jedním posunutým souborem; vyžaduje --shot-open s obrazem QD. */
    MZDISK_SHOT_DIALOG_QD_PUT_RAW,      /**< Put raw data adresáře Quick Disku s ukázkovými hodnotami; vyžaduje --shot-open s obrazem QD. */
    MZDISK_SHOT_DIALOG_QD_BLOCK,        /**< Export block panelu Track nad blokem z --shot-map-select (bez něj blok 0); vyžaduje --shot-open s obrazem QD. */
    MZDISK_SHOT_DIALOG_DND_LOSS,        /**< Dotaz na ztracené údaje při přesunu tří souborů z Quick Disku v paměti; vyžaduje --shot-open s disketou (FSMZ, CP/M, MRS). */
    MZDISK_SHOT_DIALOG_FILE_CHANGED     /**< Dotaz Save nad souborem změněným na disku, s větou o jiném okně; vyžaduje --shot-open (disketa i Quick Disk). */
} en_MZDISK_SHOT_DIALOG;


/**
 * @brief Vzorový modál vrstvy dialogů z volby `--shot-modal`.
 *
 * Hodnoty 1 až 9 odpovídají pořadí jmen v mzdisk_shot_modal_from_name().
 * Modál kreslí app_imgui.cpp (render_shot_modal()) na konci hlavního okna
 * s texty konceptu d2-modals-v2.png a se stejnými msgid jako skutečná
 * volání. Výjimka MZDISK_SHOT_MODAL_ATTRIBUTES: neotevírá vzorový modál,
 * ale skutečný formulář Attributes... panelu adresáře nad výběrem
 * z `--shot-select` (koncept d3-states-v2, buňka E); kreslí ho panel.
 */
typedef enum en_MZDISK_SHOT_MODAL {
    MZDISK_SHOT_MODAL_NONE = 0,  /**< Žádný modál (výchozí). */
    MZDISK_SHOT_MODAL_CONFIRM,   /**< A: destruktivní potvrzení Format File Area s varováním. */
    MZDISK_SHOT_MODAL_EXISTS,    /**< B: volba při existujícím souboru KEYB.COM. */
    MZDISK_SHOT_MODAL_ERROR,     /**< C: chybový modál Save failed s řádky File a Reason. */
    MZDISK_SHOT_MODAL_RENAME,    /**< D: Rename s polem nového jména. */
    MZDISK_SHOT_MODAL_UNSAVED,   /**< E: neuložené změny jednoho disku. */
    MZDISK_SHOT_MODAL_DELETE,    /**< F: Delete se seznamem 12 souborů. */
    MZDISK_SHOT_MODAL_EXIT,      /**< E se seznamem tří disků, jeden s chybou uložení. */
    MZDISK_SHOT_MODAL_MESSAGE,   /**< Zpráva ui_message_modal (titulek Error). */
    MZDISK_SHOT_MODAL_ATTRIBUTES /**< Skutečný formulář Attributes... panelu adresáře (vyžaduje `--shot-open` a `--shot-select` se 2+ řádky). */
} en_MZDISK_SHOT_MODAL;


/**
 * @brief Výsledek údržby z volby `--shot-maint` (buňky konceptu d3-maint-v2).
 *
 * Hodnoty 1 až 12 odpovídají pořadí jmen v mzdisk_shot_maint_from_name().
 * Stav nastaví app_imgui.cpp po načtení disku: výsledek úlohy session přes
 * mzdisk_bg_job_set_result() (a log přes mzdisk_bg_job_set_log()), výsledek
 * Check do dat panelu CP/M; hodnoty QD_* (jen obraz Quick Disku) do modelu
 * panelu Maintenance Quick Disku (panel_qd_maint.h).
 */
typedef enum en_MZDISK_SHOT_MAINT {
    MZDISK_SHOT_MAINT_NONE = 0,     /**< Bez výsledku (výchozí). */
    MZDISK_SHOT_MAINT_REPAIR_OK,    /**< A: Repair DINFO úspěšně (jen FSMZ). */
    MZDISK_SHOT_MAINT_CHECK_ERR,    /**< B: Check Extents našel 2 chybné soubory (jen CP/M, hypotetický log). */
    MZDISK_SHOT_MAINT_DEFRAG_OK,    /**< C: defragmentace úspěšně (bez logu, jako buňka C). */
    MZDISK_SHOT_MAINT_DEFRAG_FAIL,  /**< E: defragmentace selhala (MZDSK_RES_DSK_ERROR, log 3 řádky). */
    MZDISK_SHOT_MAINT_FORMAT_OK,    /**< F: Format File Area úspěšně. */
    MZDISK_SHOT_MAINT_QD_CHECK,     /**< Quick Disk: provedený Check (výsledek a nálezy v kartě). */
    MZDISK_SHOT_MAINT_QD_CONVERT,   /**< Quick Disk: otevřený modál zprávy Convert copy (připravený převod). */
    MZDISK_SHOT_MAINT_QD_FORMAT,    /**< Quick Disk: otevřené potvrzení Formatu se seznamem ztrát. */
    MZDISK_SHOT_MAINT_QD_FORMAT_OK, /**< Quick Disk: Format provedený v paměti (soubor se nemění), výsledek v kartě. */
    MZDISK_SHOT_MAINT_QD_COMPACT,    /**< Quick Disk: potvrzení Compact, u obrazu s nálezy modál Compact copy. */
    MZDISK_SHOT_MAINT_QD_RECOVER,    /**< Quick Disk: dialog Recover. */
    MZDISK_SHOT_MAINT_QD_EXPERT      /**< Quick Disk: modál Set count, s `--shot-map-select` Fix CRC. */
} en_MZDISK_SHOT_MAINT;


/**
 * @brief Druh vynuceného najetí z volby `--shot-hover`.
 *
 * Vynucené najetí kreslí položku stejně jako skutečné najetí myší (plocha
 * UI_COL_RAISED), jen bez bubliny; platí jen v režimu snímků.
 */
typedef enum en_MZDISK_SHOT_HOVER {
    MZDISK_SHOT_HOVER_NONE = 0,   /**< Bez vynuceného najetí (výchozí). */
    MZDISK_SHOT_HOVER_NAV,        /**< Položka navigace; hover_index je en_MZDISK_TAB. */
    MZDISK_SHOT_HOVER_RECENT      /**< Řádek RECENT prázdného stavu; hover_index je index od 0. */
} en_MZDISK_SHOT_HOVER;


/**
 * @brief Volby režimu deterministických snímků.
 *
 * @par Invarianty:
 * Po úspěšném mzdisk_shot_parse() platí: width a height jsou kladné,
 * video_driver je vždy ukončený nulou (prázdný = nezadáno, auto),
 * dpi_scale je 0 nebo v rozsahu MIN..MAX, tab je -1 nebo platná hodnota
 * en_MZDISK_TAB, dialog je platná hodnota en_MZDISK_SHOT_DIALOG, modal je
 * platná hodnota en_MZDISK_SHOT_MODAL, nejvýš jedno z dialog a modal je
 * nenulové a dialog RAW_GET, RAW_PUT a RAW_BLOCK vyžaduje neprázdné
 * dsk_path, recent_count
 * je v rozsahu 0..MZDISK_CONFIG_RECENT_MAX, a pokud je enabled, out_path je
 * neprázdná. last_op_status je hodnota en_LAST_OP_STATUS: LAST_OP_NONE bez
 * volby `--shot-last-op`, jinak LAST_OP_OK nebo LAST_OP_FAILED s neprázdným
 * last_op_msg. dirty, last_op_status == LAST_OP_OK a hover ==
 * MZDISK_SHOT_HOVER_NAV vyžadují neprázdné dsk_path (LAST_OP_FAILED smí být
 * i bez něj); hover == MZDISK_SHOT_HOVER_RECENT vyžaduje prázdné dsk_path
 * a hover_index < recent_count; při MZDISK_SHOT_HOVER_NONE je hover_index
 * -1. select_count je 0..MZDISK_SHOT_SELECT_MAX, cpm_user -2 nebo 0..15,
 * detail -1, 0 nebo 1; select_count > 0, neprázdný filter, cpm_user != -2
 * a detail != -1 vyžadují neprázdné dsk_path; modal ==
 * MZDISK_SHOT_MODAL_ATTRIBUTES vyžaduje neprázdné dsk_path a select_count
 * >= 2. busy a maint != MZDISK_SHOT_MAINT_NONE vyžadují neprázdné dsk_path
 * a nejsou zároveň (obojí je stav jediné úlohy session). map_select je -1
 * nebo 0..MZDISK_SHOT_MAP_BLOCK_MAX a nezáporný vyžaduje neprázdné dsk_path. hex je prázdné nebo
 * "edit", "edit-high", "edit-pending", "block", "find", "range", "unsaved" či "cursor:N" s N 0..MZDISK_SHOT_HEX_CURSOR_MAX a neprázdné vyžaduje neprázdné
 * dsk_path. charset je prázdné nebo kód přijatý mzdisk_shot_charset_lookup()
 * a neprázdné vyžaduje neprázdné dsk_path. Řetězce jsou vždy ukončené nulou (kopie, struktura nic nevlastní).
 * Pole recent má stejnou délku položky jako recent_files v st_MZDISK_CONFIG
 * (MZDISK_CONFIG_PATH_MAX = 1024), aby šlo položky kopírovat beze ztráty.
 */
typedef struct st_MZDISK_SHOT_OPTS {
    bool enabled;            /**< Zadána aspoň jedna volba `--shot-*`. */
    char dsk_path[1024];     /**< `--shot-open`; prázdné = okno bez disku. */
    int tab;                 /**< en_MZDISK_TAB z `--shot-tab`, -1 = výchozí. */
    int width, height;       /**< `--shot-size` v logických px, výchozí 1280x800. */
    float dpi_scale;         /**< `--ui-dpi-scale`; 0 = z monitoru. */
    char video_driver[MZDISK_SHOT_VIDEO_DRIVER_MAX]; /**< `--video-driver` doslova; prázdné = nezadáno (jako "auto"). */
    char out_path[1024];     /**< `--shot-out`; povinné při enabled. */
    char lang[16];           /**< `--shot-lang`; prázdné = "en". */
    int dialog;              /**< en_MZDISK_SHOT_DIALOG z `--shot-dialog`, výchozí NONE. */
    int modal;               /**< en_MZDISK_SHOT_MODAL z `--shot-modal`, výchozí NONE. */
    char recent[MZDISK_CONFIG_RECENT_MAX][MZDISK_CONFIG_PATH_MAX]; /**< `--shot-recent` v pořadí zadání (index 0 = nejnovější). */
    int recent_count;        /**< Počet platných položek v recent (0..MZDISK_CONFIG_RECENT_MAX). */
    bool dirty;              /**< `--shot-dirty`: po načtení disku nastavit is_dirty session. */
    int last_op_status;      /**< en_LAST_OP_STATUS z `--shot-last-op`, výchozí LAST_OP_NONE. */
    char last_op_msg[MZDISK_SHOT_LAST_OP_MSG_MAX]; /**< TEXT z `--shot-last-op` (doslova). */
    int hover;               /**< en_MZDISK_SHOT_HOVER z `--shot-hover`, výchozí NONE. */
    int hover_index;         /**< Cíl najetí: en_MZDISK_TAB (NAV), index řádku od 0 (RECENT), jinak -1. */
    int select[MZDISK_SHOT_SELECT_MAX]; /**< `--shot-select`: indexy řádků adresáře k výběru (v pořadí zadání). */
    int select_count;        /**< Počet platných položek v select (0 = bez výběru). */
    char filter[MZDISK_SHOT_FILTER_MAX]; /**< `--shot-filter`: text filtru jména adresáře; prázdné = bez filtru. */
    int cpm_user;            /**< `--shot-user`: filtr user oblasti CP/M 0-15; -2 = nezadáno. */
    int detail;              /**< `--shot-detail`: 1 = on, 0 = off, -1 = nezadáno (platí mzdisk.ini). */
    bool busy;               /**< `--shot-busy`: session načteného disku s běžící defragmentací (režim snímků úlohy). */
    int maint;               /**< en_MZDISK_SHOT_MAINT z `--shot-maint`, výchozí NONE. */
    int map_select;          /**< `--shot-map-select`: blok mřížky Block Map k výběru; -1 = nezadáno. */
    char hex[MZDISK_SHOT_HEX_MAX]; /**< `--shot-hex`: "edit", "edit-high", "edit-pending", "block", "find", "range", "unsaved" nebo "cursor:N"; prázdné = nezadáno. */
    char charset[MZDISK_SHOT_CHARSET_MAX]; /**< `--shot-charset`: kód kódování (viz mzdisk_shot_charset_lookup()); prázdné = nezadáno. */
} st_MZDISK_SHOT_OPTS;


/**
 * @brief Převede kód `--shot-charset` na kódování jmen a Hexdumpu.
 *
 * Kódy: raw, eu-utf8, jp-utf8, eu-ascii, jp-ascii, eu-cg1, eu-cg2, jp-cg1,
 * jp-cg2 (stejné varianty jako combo kódování v Hexdumpu). Kód raw nemá
 * protějšek v en_MZDSK_NAME_CHARSET, proto vrací name_charset -1 (jména
 * zůstanou beze změny).
 *
 * @param[in]  code         Kód volby; NULL = false.
 * @param[out] name_charset Hodnota en_MZDSK_NAME_CHARSET, nebo -1 u raw (jen při true); smí být NULL.
 * @param[out] hex_charset  Hodnota en_HEXDUMP_CHARSET (jen při true); smí být NULL.
 * @return true = známý kód; false = neznámý kód nebo NULL (výstupy nezměněné).
 */
bool mzdisk_shot_charset_lookup ( const char *code, int *name_charset, int *hex_charset );


/**
 * @brief Rozloží hodnotu `--shot-hex` "cursor:N".
 *
 * @param[in]  hex Hodnota volby (st_MZDISK_SHOT_OPTS::hex); NULL = false.
 * @param[out] pos Pozice kurzoru N (jen při true); smí být NULL.
 * @return true = hodnota je "cursor:N" s N 0..MZDISK_SHOT_HEX_CURSOR_MAX (jen číslice).
 */
bool mzdisk_shot_hex_cursor ( const char *hex, int *pos );


/**
 * @brief Zpracuje volby `--shot-*`, `--ui-dpi-scale` a `--video-driver` z příkazové řádky.
 *
 * Ostatní volby (např. `--console`) tiše ignoruje. Volba `--ui-dpi-scale`
 * nastavuje jen dpi_scale, `--video-driver` jen video_driver (hodnotu
 * nekontroluje, rozhodne SDL), `enabled` zapíná výhradně `--shot-*`.
 * Volba `--shot-recent` se smí opakovat; cesty se ukládají do recent
 * v pořadí zadání. `--shot-dirty` a `--shot-busy` jsou jediné volby bez
 * hodnoty. Vzájemné závislosti voleb (`--shot-dirty`, `--shot-busy`,
 * `--shot-maint` (ta navíc ne s `--shot-busy`), `--shot-last-op ok:TEXT`,
 * `--shot-hover nav:` a `--shot-dialog raw-*` vyžadují `--shot-open`,
 * `--shot-select`, `--shot-filter`, `--shot-user`, `--shot-detail`,
 * `--shot-map-select`, `--shot-hex`, `--shot-charset`,
 * `--shot-modal attributes` (ten navíc výběr aspoň 2 řádků) vyžadují
 * `--shot-open`, `--shot-hover recent:N` naopak okno bez disku a aspoň N voleb
 * `--shot-recent`, `--shot-modal` se nesmí kombinovat s `--shot-dialog`)
 * se kontrolují až po zpracování všech
 * argumentů, na pořadí voleb tedy nezáleží. Opakovaná `--shot-last-op`
 * nebo `--shot-hover` přepíše dřívější hodnotu.
 *
 * @param[in]  argc     Počet argumentů.
 * @param[in]  argv     Argumenty (argv[0] se přeskakuje).
 * @param[out] opts     Naplněná struktura (vždy inicializovaná na výchozí hodnoty).
 * @param[out] err      Buffer pro anglickou chybovou hlášku (může být NULL).
 * @param[in]  err_size Velikost bufferu err.
 * @return true při úspěchu; false při chybě (chybějící/neplatná hodnota,
 *         neznámý panel, neznámé jméno okna u `--shot-dialog` nebo modálu
 *         u `--shot-modal`, více než
 *         MZDISK_CONFIG_RECENT_MAX voleb `--shot-recent`, neplatný STAV nebo
 *         prázdný či příliš dlouhý TEXT u `--shot-last-op`, neplatný cíl
 *         `--shot-hover`, neplatný seznam `--shot-select`, user mimo 0..15,
 *         `--shot-detail` jiné než on|off, neznámé jméno u `--shot-maint`,
 *         blok `--shot-map-select` mimo 0..MZDISK_SHOT_MAP_BLOCK_MAX,
 *         `--shot-hex` jiné než edit, edit-high, edit-pending, block, find, range, unsaved nebo cursor:N (N 0..MZDISK_SHOT_HEX_CURSOR_MAX),
 *         neznámý kód `--shot-charset` ("Invalid --shot-charset ..."),
 *         porušená závislost voleb,
 *         chybějící `--shot-out`)
 *         - err je pak neprázdný.
 *
 * @pre opts != NULL.
 */
extern bool mzdisk_shot_parse ( int argc, char **argv, st_MZDISK_SHOT_OPTS *opts,
                                char *err, size_t err_size );

/**
 * @brief Převede jméno okna na hodnotu en_MZDISK_SHOT_DIALOG.
 *
 * @param[in] name Jméno: settings, create, about, raw-get, raw-put,
 *                 raw-block, create-lemmings, create-map, create-rules,
 *                 shortcuts, help-menu, create-qd, create-qd-blank,
 *                 qd-order, qd-put-raw, qd-block, dnd-loss, file-changed.
 * @return Hodnota en_MZDISK_SHOT_DIALOG, nebo -1 pro neznámé jméno či NULL.
 */
extern int mzdisk_shot_dialog_from_name ( const char *name );

/**
 * @brief Převede jméno vzorového modálu na hodnotu en_MZDISK_SHOT_MODAL.
 *
 * @param[in] name Jméno: confirm, exists, error, rename, unsaved, delete,
 *                 exit, message, attributes.
 * @return Hodnota en_MZDISK_SHOT_MODAL (1 až 9), nebo -1 pro neznámé jméno
 *         či NULL.
 */
extern int mzdisk_shot_modal_from_name ( const char *name );

/**
 * @brief Převede jméno výsledku údržby na hodnotu en_MZDISK_SHOT_MAINT.
 *
 * @param[in] name Jméno: repair-ok, check-err, defrag-ok, defrag-fail, format-ok,
 *                 qd-check, qd-convert, qd-format, qd-format-ok, qd-compact,
 *                 qd-recover, qd-expert.
 * @return Hodnota en_MZDISK_SHOT_MAINT (1 až 12), nebo -1 pro neznámé jméno
 *         či NULL.
 */
extern int mzdisk_shot_maint_from_name ( const char *name );

/**
 * @brief Převede jméno panelu na hodnotu en_MZDISK_TAB.
 *
 * @param[in] name Jméno: info, geometry, geometry-edit (alias geometry, sloučený panel D4),
 *                 boot, map, track (alias map: panel Track Quick Disku ve slotu Block Map),
 *                 hexdump, dir, maint.
 * @return Hodnota en_MZDISK_TAB, nebo -1 pro neznámé jméno či NULL.
 */
extern int mzdisk_shot_tab_from_name ( const char *name );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_SHOT_MODE_H */
