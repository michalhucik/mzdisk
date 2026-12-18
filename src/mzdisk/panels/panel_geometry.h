/**
 * @file panel_geometry.h
 * @brief Panel Geometry: tabulka stop disku a úpravy vybrané stopy (sloučené Geometry a Geometry Edit, D4).
 *
 * Datový model geometrie (st_PANEL_GEOMETRY_DATA) se plní při načtení disku
 * z pravidel stop a hlaviček stop; render ho jen čte (disk při kreslení
 * nečte). Řádek tabulky je absolutní stopa nebo skupina stejných po sobě
 * jdoucích stop (K09, rozbalitelná), vybraná stopa se upravuje
 * ve formuláři vedle tabulky (Change Track, Write Sector IDs); operace
 * celého obrazu (Append Tracks, Shrink Image) mají parametry v modálech
 * otevřených z lišty panelu.
 *
 * Architektura panel-split:
 *   panel_geometry.h/.c          - datový model, řádky tabulky, výběr stopy, předvyplnění a operace (čisté C)
 *   panel_geometry_imgui.cpp     - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_GEOMETRY_H
#define MZDISK_PANEL_GEOMETRY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/dsk/dsk.h"
#include "libs/mzdsk_global/mzdsk_global.h"


/** @brief Maximální počet absolutních stop v geometrii. */
#define PANEL_GEOMETRY_MAX_TRACKS  DSK_MAX_TOTAL_TRACKS  /* 204 */

/** @brief Maximální počet sektorů na jedné stopě. */
#define PANEL_GEOMETRY_MAX_SECTORS DSK_MAX_SECTORS        /* 29 */


/**
 * @brief Informace o jedné absolutní stopě pro geometrický panel.
 *
 * Obsahuje počet sektorů, velikost sektoru, příznak inverze, velikosti
 * jednotlivých sektorů a pole ID sektorů s fillerem (z hlavičky stopy
 * v DSK obrazu).
 *
 * @par Invarianty:
 * - sectors <= PANEL_GEOMETRY_MAX_SECTORS.
 * - sector_size je jedna z hodnot: 128, 256, 512, 1024 (velikost z pravidla
 *   stopy, tj. z pole ssize hlavičky stopy).
 * - sector_sizes[0..sectors-1] jsou velikosti sektorů v bajtech ze Sector Info
 *   hlavičky stopy (sinfo[i].ssize přes dsk_decode_sector_size(), tedy 128 až 1024;
 *   ssize 0 = sector_size, stejně jako čte sektory knihovna dsk);
 *   nejde-li hlavičku přečíst, rovnají se sector_size. Prvky za sectors jsou 0.
 * - mixed_sizes == true právě když se sector_sizes[0..sectors-1] liší navzájem
 *   (K18, text "N sectors, mixed"). Mají-li všechny sektory stejnou velikost
 *   jinou než sector_size, stopa smíšená není (text ukazuje skutečnou velikost,
 *   panel_geometry_track_size()).
 * - sector_ids[0..sectors-1] obsahují platná ID sektorů.
 */
typedef struct st_PANEL_GEOMETRY_TRACK {
    uint8_t sectors;                                    /**< Počet sektorů na stopě. */
    uint16_t sector_size;                               /**< Velikost sektoru v bajtech z pravidla stopy (pole ssize hlavičky stopy). */
    bool is_inverted;                                   /**< Data stopy na médiu invertovaná: stopa 16x256B (FSMZ, boot), nebo celý disk FS
                                                             s invertovanými daty (panel_geometry_apply_fs_inversion()). */
    uint16_t sector_sizes[PANEL_GEOMETRY_MAX_SECTORS];  /**< Velikost každého sektoru v bajtech (Sector Info hlavičky stopy, pořadí hlavičky). */
    bool mixed_sizes;                                   /**< Sektory stopy nemají všechny stejnou velikost (smíšená stopa, K18). */
    uint8_t sector_ids[PANEL_GEOMETRY_MAX_SECTORS];     /**< ID sektorů z track headeru. */
    uint8_t filler;                                     /**< Filler byte z hlavičky stopy DSK (st_DSK_TRACK_INFO.filler). */
} st_PANEL_GEOMETRY_TRACK;


/**
 * @brief Datový model panelu geometrie.
 *
 * Obsahuje pole per-track informací naplněné z disc->tracks_rules.
 *
 * @par Invarianty:
 * - Pokud is_loaded == true, pole tracks[] je naplněné pro [0..total_tracks).
 * - max_sectors je maximum ze všech tracks[i].sectors.
 * - sides je 1 nebo 2.
 */
typedef struct st_PANEL_GEOMETRY_DATA {
    bool is_loaded;                                             /**< Data jsou naplněna. */
    uint16_t total_tracks;                                      /**< Celkový počet absolutních stop. */
    uint8_t sides;                                              /**< Počet stran (1 nebo 2). */
    st_PANEL_GEOMETRY_TRACK tracks[PANEL_GEOMETRY_MAX_TRACKS];  /**< Per-track info. */
    uint8_t max_sectors;                                        /**< Max sektorů na libovolné stopě (pro šířku gridu). */
} st_PANEL_GEOMETRY_DATA;


/**
 * @brief Naplní datový model geometrie z otevřeného disku.
 *
 * Iteruje disc->tracks_rules->rule[], pro každé pravidlo naplní tracks[].
 * Počítá max_sectors, detekuje inverzi (16 sektorů + 256B) a čte
 * ID sektorů a filler z track headerů v DSK obrazu.
 *
 * @param data Výstupní datový model.
 * @param disc Otevřený diskový obraz.
 *
 * @pre data != NULL, disc je platně otevřený s naplněným tracks_rules.
 * @post data->is_loaded == true při úspěchu, false pokud tracks_rules nejsou k dispozici.
 */
extern void panel_geometry_load ( st_PANEL_GEOMETRY_DATA *data, st_MZDSK_DISC *disc );


/**
 * @brief Označí všechny stopy jako invertované, má-li FS invertovaná data všech stop.
 *
 * panel_geometry_load() pozná inverzi jen z geometrie (16x256 B). Session
 * po něm volá tuto funkci s mzdsk_detect_all_tracks_inverted() (MRS,
 * P-CP/M80 10x512), aby značka "inv" i skupiny stop odpovídaly médiu.
 * S all == false nic nemění.
 *
 * @param data Načtený datový model; NULL = bez efektu.
 * @param all  true = FS má invertovaná data všech stop.
 * @post Při all == true mají všechny načtené stopy is_inverted == true.
 */
extern void panel_geometry_apply_fs_inversion ( st_PANEL_GEOMETRY_DATA *data, bool all );


/**
 * @brief Strana absolutní stopy (sloupec SIDE tabulky stop, formulář úprav).
 *
 * Strana = track % sides; sides jiné než 2 se bere jako 1 strana. Stopy
 * stran se v obraze střídají (absolutní stopa 2n je strana 0, 2n + 1 strana 1).
 * Nečte hlavičku stopy DSK, jen počet stran modelu.
 *
 * @param g     Geometrie; NULL = 1 strana.
 * @param track Absolutní stopa (>= 0).
 * @return Strana 0 nebo 1.
 */
extern int panel_geometry_track_side ( const st_PANEL_GEOMETRY_DATA *g, int track );


/**
 * @brief Stopa na straně (cylindr) absolutní stopy.
 *
 * Stopa na straně = track / sides; sides jiné než 2 se bere jako 1 strana
 * (stejně jako panel_geometry_track_side()).
 *
 * @param g     Geometrie; NULL = 1 strana.
 * @param track Absolutní stopa (>= 0).
 * @return Stopa na straně.
 */
extern int panel_geometry_track_phys ( const st_PANEL_GEOMETRY_DATA *g, int track );


/**
 * @brief Porovná dvě stopy pro seskupení v tabulce stop (K09).
 *
 * Stopy jsou stejné, když se shodují v počtu sektorů, skutečných velikostech
 * jednotlivých sektorů (sector_sizes[]), inverzi (is_inverted) a ID sektorů
 * (sector_ids[]); pole jen v rozsahu 0..sectors-1. Velikost z hlavičky stopy
 * (sector_size) ani filler se nesrovnávají (ruling K09 a ruling controlleru
 * D5 T6: srovnávají se skutečné velikosti). Nečte disk.
 *
 * @param a První stopa.
 * @param b Druhá stopa.
 * @return true = stopy patří do jedné skupiny; false při rozdílu nebo když je některá NULL.
 */
extern bool panel_geometry_tracks_equal ( const st_PANEL_GEOMETRY_TRACK *a, const st_PANEL_GEOMETRY_TRACK *b );


/**
 * @brief Skutečná velikost sektorů stopy, která není smíšená (pro text SECTORS).
 *
 * @param t Stopa.
 * @return sector_sizes[0], je-li stopa nesmíšená, má sektory a velikost je
 *         vyplněná; jinak sector_size z hlavičky stopy (také pro smíšenou stopu
 *         a model složený bez sector_sizes). 0 pro NULL.
 */
extern uint16_t panel_geometry_track_size ( const st_PANEL_GEOMETRY_TRACK *t );


/* =====================================================================
 *  Editace geometrie (Change Track / Append Tracks / Shrink)
 * ===================================================================== */


/** @brief Maximální délka textového vstupu pro custom sektorovou mapu. */
#define PANEL_GEOM_EDIT_CUSTOM_MAP_LEN 128

/** @brief Maximální délka výsledkové zprávy. */
#define PANEL_GEOM_EDIT_MSG_LEN 512

/** @brief Nejvíc dvojic souhrnu lišty, které panel_geometry_summary_fit() zpracuje (víc se ignoruje). */
#define PANEL_GEOMETRY_SUMMARY_MAX_PAIRS 8


/**
 * @brief Datový model editace geometrie.
 *
 * Obsahuje výběr stopy, parametry čtyř operací (Change Track, Write Sector
 * IDs nad vybranou stopou; Append Tracks a Shrink Image nad celým obrazem)
 * a UI stav (otevřené modály, výsledek poslední operace). Je součástí
 * session (geom_edit_data), ne file-static.
 *
 * @par Invarianty:
 * - ct_sectors, at_sectors ∈ <1, DSK_MAX_SECTORS>.
 * - ct_ssize_idx, at_ssize_idx ∈ <0, 3> (128/256/512/1024).
 * - ct_order_idx, at_order_idx ∈ <0, 3> (Normal/LEC/LEC HD/Custom).
 * - sel_track ∈ <-1, total_tracks - 1>; po select_track odpovídají ct_*, si_* hlavičce vybrané stopy
 *   a ct_track == si_track == sel_track. Přenačtení (panel_geom_edit_after_reload()) -1 nemění.
 * - Při pending_at (pending_sh) drží at_* (sh_new_total) hodnoty modálu i přes přenačtení.
 * - Po panel_geom_edit_after_reload() jsou pending_ct a pending_si false (potvrzení zavřená).
 * - group_open[i] má význam jen pro i = první stopa skupiny stejných stop
 *   (panel_geometry_build_rows()); po panel_geom_edit_after_reload() je false všude kromě
 *   skupiny obsahující sel_track (ta zůstane rozbalená).
 *
 * @par Vlastnictví:
 * last_op ukazuje na statický řetězec (N_()), nikdy se neuvolňuje.
 */
typedef struct st_PANEL_GEOM_EDIT_DATA {
    /* --- Change Track parametry --- */
    int ct_track;                                   /**< Číslo absolutní stopy. */
    int sel_track;                                  /**< Vybraná absolutní stopa (-1 = žádná); zdroj předvyplnění ct_* a si_*. */
    bool scroll_to_sel;                             /**< Tabulka stop se má v příštím snímku posunout na vybraný řádek (render po šipce, po vykreslení false). */
    int ct_sectors;                                 /**< Nový počet sektorů. */
    int ct_ssize_idx;                               /**< Index velikosti sektoru (0-3). */
    int ct_order_idx;                               /**< Index pořadí sektorů (0-3). */
    int ct_filler;                                  /**< Filler byte (0-255). */
    char ct_custom_map[PANEL_GEOM_EDIT_CUSTOM_MAP_LEN]; /**< Custom mapa sektorů ("1,2,3,..."). */

    /* --- Append Tracks parametry --- */
    int at_count;                                   /**< Počet stop k přidání. */
    int at_sectors;                                 /**< Počet sektorů na stopě. */
    int at_ssize_idx;                               /**< Index velikosti sektoru (0-3). */
    int at_order_idx;                               /**< Index pořadí sektorů (0-3). */
    int at_filler;                                  /**< Filler byte (0-255). */
    char at_custom_map[PANEL_GEOM_EDIT_CUSTOM_MAP_LEN]; /**< Custom mapa sektorů ("1,2,3,..."). */

    /* --- Shrink parametry --- */
    int sh_new_total;                               /**< Nový celkový počet absolutních stop. */

    /* --- Edit Sector IDs parametry --- */
    int si_track;                                   /**< Číslo absolutní stopy. */
    uint8_t si_ids[PANEL_GEOMETRY_MAX_SECTORS];     /**< Editovatelná pole sector ID. */
    int si_count;                                   /**< Počet sektorů na vybrané stopě. */
    bool si_loaded;                                 /**< Sector IDs jsou načteny. */
    int si_preset_idx;                              /**< Index presetu (0=beze změny). */

    /* --- UI stav --- */
    bool pending_ct;                                /**< Modál #37 Change Track je otevřený (mzdisk_dlg_confirm(), po volbě false). */
    bool pending_at;                                /**< Modál #38 Append Tracks je otevřený (formulář mzdisk_dlg_form_begin(), po volbě false). */
    bool pending_sh;                                /**< Modál #39 Shrink Image je otevřený (destruktivní formulář, po volbě false). */
    bool pending_si;                                /**< Modál #40 Edit Sector IDs je otevřený (mzdisk_dlg_confirm(), po volbě false). */
    bool show_result;                               /**< Zobrazit výsledek operace (řádek výsledku pod formulářem). */
    bool is_error;                                  /**< Výsledek je chyba. */
    char result_msg[PANEL_GEOM_EDIT_MSG_LEN];       /**< Text výsledku (už přeložený). */
    bool scroll_to_result;                          /**< Formulář se má v příštím snímku posunout na řádek výsledku (nastaví render po neúspěchu, po vykreslení false). */
    const char *last_op;                            /**< Název operace (N_()) dokončené v tomto snímku pro stavový řádek; NULL = žádná. Nastavuje render, nuluje volající po ohlášení. */

    /* --- Seskupení stop v tabulce (K09) --- */
    bool group_open[PANEL_GEOMETRY_MAX_TRACKS];     /**< Skupina stejných stop je rozbalená; index = první stopa skupiny. Po přenačtení false kromě skupiny vybrané stopy. */
} st_PANEL_GEOM_EDIT_DATA;


/**
 * @brief Inicializuje datový model editace geometrie na výchozí hodnoty.
 *
 * @param data Ukazatel na datový model.
 * @param disc Otevřený disk (pro výchozí hodnoty z aktuální geometrie).
 *
 * @pre data != NULL, disc != NULL.
 * @post Parametry nastaveny na rozumné výchozí hodnoty.
 */
extern void panel_geom_edit_init ( st_PANEL_GEOM_EDIT_DATA *data,
                                    const st_MZDSK_DISC *disc );


/**
 * @brief Provede operaci Change Track - změní geometrii jedné stopy.
 *
 * Parsuje custom sektorovou mapu (pokud je zvolen custom režim),
 * vygeneruje sektorovou mapu a zavolá dsk_tools_change_track().
 *
 * @param data Datový model s parametry operace.
 * @param disc Otevřený disk.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě.
 *
 * @pre data != NULL, disc != NULL a otevřený.
 * @post Při chybě: data->is_error == true, data->result_msg naplněný.
 */
extern int panel_geom_edit_change_track ( st_PANEL_GEOM_EDIT_DATA *data,
                                           st_MZDSK_DISC *disc );


/**
 * @brief Provede operaci Append Tracks - přidá stopy na konec obrazu.
 *
 * Sestaví st_DSK_DESCRIPTION s jedním pravidlem, kde tracks je nový
 * celkový počet stop na stranu a absolute_track je první nová absolutní
 * stopa (stávající total_tracks). Zavolá dsk_tools_add_tracks().
 *
 * @param data Datový model s parametry operace.
 * @param disc Otevřený disk.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě.
 *
 * @pre data != NULL, disc != NULL a otevřený.
 * @post Při chybě: data->is_error == true, data->result_msg naplněný.
 */
extern int panel_geom_edit_append_tracks ( st_PANEL_GEOM_EDIT_DATA *data,
                                            st_MZDSK_DISC *disc );


/**
 * @brief Provede operaci Shrink - odstraní stopy z konce obrazu.
 *
 * Zavolá dsk_tools_shrink_image() s novým celkovým počtem stop.
 *
 * @param data Datový model s parametry operace.
 * @param disc Otevřený disk.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě.
 *
 * @pre data != NULL, disc != NULL a otevřený.
 * @post Při chybě: data->is_error == true, data->result_msg naplněný.
 */
extern int panel_geom_edit_shrink ( st_PANEL_GEOM_EDIT_DATA *data,
                                     st_MZDSK_DISC *disc );


/**
 * @brief Zapíše editovaná sector IDs zpět do track headeru.
 *
 * Volá dsk_tools_set_sector_ids() s data->si_ids[].
 * Nemodifikuje datovou oblast - jen hlavičku stopy.
 * Výsledek uloží do data->result_msg.
 *
 * @param data Editační datový model.
 * @param disc Otevřený disk.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě.
 *
 * @pre data != NULL, disc != NULL, data->si_loaded == true (po panel_geom_edit_select_track()).
 * @post Při chybě: data->is_error == true, data->result_msg naplněný.
 */
extern int panel_geom_edit_apply_sector_ids ( st_PANEL_GEOM_EDIT_DATA *data,
                                               st_MZDSK_DISC *disc );


/**
 * @brief Vybere absolutní stopu a předvyplní formulář Change Track z její hlavičky.
 *
 * Nastaví sel_track = clamp(track, 0, total_tracks - 1), ct_track a si_track
 * na stejnou stopu, ct_sectors, ct_ssize_idx a ct_filler z g->tracks[sel_track],
 * ct_order_idx přes panel_geom_edit_detect_order() (při Custom navíc
 * ct_custom_map ve tvaru "1,2,3,..."; jinak prázdný řetězec) a si_ids/si_count
 * z ID sektorů stopy (si_loaded = true, si_preset_idx = 0). Rozpracované hodnoty
 * formuláře stopy se zahodí. Leží-li stopa ve skupině stejných stop (K09),
 * skupinu rozbalí (group_open[první stopa skupiny] = true), aby byl vybraný
 * řádek vidět. Nečte disk.
 *
 * @param e Editační datový model.
 * @param g Datový model geometrie.
 * @param track Požadovaná absolutní stopa (mimo rozsah se ořízne).
 *
 * @pre e != NULL, g != NULL.
 * @post Je-li g nenaplněná nebo bez stop: sel_track = -1, si_loaded = false, si_count = 0,
 *       ostatní členy beze změny. Jinak je skupina vybrané stopy (má-li aspoň 2 stopy) rozbalená;
 *       ostatní skupiny beze změny.
 */
extern void panel_geom_edit_select_track ( st_PANEL_GEOM_EDIT_DATA *e,
                                            const st_PANEL_GEOMETRY_DATA *g,
                                            int track );


/**
 * @brief Detekuje pořadí sektorů podle seznamu ID.
 *
 * Porovná ids s mapami, které vytvoří dsk_tools_make_sector_map() pro
 * DSK_SEC_ORDER_NORMAL, _INTERLACED_LEC a _INTERLACED_LEC_HD (v tomto pořadí;
 * u shodných map, např. count == 1, vyhrává první).
 *
 * @param ids ID sektorů v pořadí na stopě.
 * @param count Počet ID (1..PANEL_GEOMETRY_MAX_SECTORS).
 * @return Index comba: 0 Normal, 1 Interleaved (LEC), 2 Interleaved (LEC HD), 3 Custom
 *         (také při neplatných vstupech).
 */
extern int panel_geom_edit_detect_order ( const uint8_t *ids, int count );


/**
 * @brief Zjistí, zda se formulář Change Track liší od hlavičky vybrané stopy.
 *
 * Porovnává ct_sectors, ct_ssize_idx, ct_filler a pořadí (index comba; u Custom
 * i naparsovanou mapu s ID stopy).
 *
 * @param e Editační datový model.
 * @param g Datový model geometrie.
 * @return true pokud je co aplikovat; false při shodě nebo bez platného výběru.
 */
extern bool panel_geom_edit_ct_changed ( const st_PANEL_GEOM_EDIT_DATA *e,
                                          const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Důvod, proč vybranou stopu nejde změnit (tlačítko Change Track je zakázané).
 *
 * Kontroluje předem to, co by panel_geom_edit_change_track() odmítla až po
 * potvrzení: počet sektorů a vlastní mapu sektorů; navíc hodnoty shodné
 * s hlavičkou stopy.
 *
 * @param e Editační datový model (ct_*, sel_track).
 * @param g Datový model geometrie.
 * @return NULL = změnit jde; jinak důvod (N_(), volající překládá). Také při e == NULL nebo g == NULL.
 */
extern const char *panel_geom_edit_change_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                           const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Důvod, proč nejde zapsat ID sektorů vybrané stopy (tlačítko Write Sector IDs je zakázané).
 *
 * @param e Editační datový model (si_loaded, si_count).
 * @return NULL = zapsat jde; jinak důvod (N_(), volající překládá). Také při e == NULL.
 */
extern const char *panel_geom_edit_sector_ids_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e );


/**
 * @brief Předvyplní parametry Append Tracks z geometrie poslední stopy.
 *
 * at_count = 2 u dvou stran, jinak 1; at_sectors, at_ssize_idx, at_filler
 * a at_order_idx z poslední stopy (při Custom at_custom_map "1,2,3,...",
 * jinak prázdný řetězec). Volá se při otevření modálu #38 z lišty a po
 * načtení disku (panel_geom_edit_after_reload()). Formulář vybrané stopy
 * (sel_track, ct_*, si_*) nemění.
 *
 * @param e Editační datový model.
 * @param g Datový model geometrie.
 *
 * @pre e != NULL, g != NULL.
 * @post Při nenaplněné g nebo bez stop: e beze změny.
 */
extern void panel_geom_edit_prefill_append ( st_PANEL_GEOM_EDIT_DATA *e,
                                              const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Předvyplní parametr Shrink Image: největší platný počet stop menší než dnešní.
 *
 * sh_new_total = největší platný počet menší než total_tracks: u dvou stran
 * největší sudé číslo menší než total_tracks (sudý počet o 2 méně, lichý o 1
 * méně, např. 3 -> 2), u jedné strany total_tracks - 1; nejméně 1 (při
 * panel_geom_edit_shrink_disabled_reason() != NULL je hodnota jen zástupná,
 * tlačítko lišty je zakázané). Jinak hodnota vždy projde
 * panel_geom_edit_shrink_invalid_reason(). Volá se při otevření modálu #39
 * z lišty a po načtení disku se zavřeným modálem. Formulář vybrané stopy nemění.
 *
 * @param e Editační datový model.
 * @param g Datový model geometrie.
 *
 * @pre e != NULL, g != NULL.
 * @post Při nenaplněné g nebo bez stop: e beze změny.
 */
extern void panel_geom_edit_prefill_shrink ( st_PANEL_GEOM_EDIT_DATA *e,
                                              const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Srovná editační model s geometrií po (znovu)načtení disku.
 *
 * Platný výběr (sel_track >= 0) ořízne na total_tracks - 1 a znovu předvyplní
 * Change Track; bez výběru (sel_track -1) zůstane bez výběru a ct_*, si_* nemění
 * (první stopu vybere až render, D4 úkol 3). Předvyplní Append
 * (panel_geom_edit_prefill_append()) jen při zavřeném modálu #38 (pending_at
 * false) a Shrink (panel_geom_edit_prefill_shrink()) jen při zavřeném modálu
 * #39 (pending_sh false): otevřený modál a jeho rozepsané hodnoty přenačtení
 * přežijí (vzor Boot Sector, D5 úkol 5), tlačítko OK hlídá validace proti nové
 * geometrii. Skupiny stejných stop sbalí kromě skupiny vybrané stopy, která
 * zůstane rozbalená (ruling K09 upřesněný controllerem D5 T6), takže výběr nese
 * vždy viditelný řádek stopy a šipky z něj vedou na platné řádky. Otevřená
 * potvrzení Change Track (#37) a Write Sector IDs (#40) zavře (pending_ct,
 * pending_si = false, jako Cancel): ukazují a zapisují ct_* / si_*, které
 * přenačtení přepíše z hlavičky stopy, takže by uživatel potvrdil jiná data,
 * než viděl. Volá ji mzdisk_session_reload_panels() (jediná cesta, která
 * Geometry přenačítá; obnova pohledů mzdisk_session_views_frame() Geometry
 * nepřepočítává) a načtení disku. Výsledkové zprávy, pending_at a pending_sh
 * nemění.
 *
 * @param e Editační datový model.
 * @param g Datový model geometrie.
 *
 * @pre e != NULL, g != NULL.
 * @post pending_ct == false, pending_si == false.
 * @post group_open[] je false kromě skupiny obsahující sel_track (má-li aspoň 2 stopy).
 *       sel_track je -1 (byl-li -1) nebo platná stopa. Při otevřeném modálu Append jsou
 *       at_*, při otevřeném Shrink sh_new_total beze změny.
 *       Při nenaplněné g: group_open[] celé false, sel_track = -1 a Append/Shrink beze změny.
 */
extern void panel_geom_edit_after_reload ( st_PANEL_GEOM_EDIT_DATA *e,
                                            const st_PANEL_GEOMETRY_DATA *g );


/* =====================================================================
 *  Řádky tabulky stop se skupinami stejných stop (K09)
 * ===================================================================== */


/**
 * @brief Jeden řádek tabulky stop: samostatná stopa, skupina stejných stop nebo stopa v rozbalené skupině.
 *
 * @par Invarianty:
 * - 0 <= first_track, first_track + count <= total_tracks.
 * - count == 1 pro samostatnou stopu i pro stopu v rozbalené skupině (is_child).
 * - count >= 2 jen u řádku skupiny (is_child == false): stopy first_track ..
 *   first_track + count - 1 jsou po sobě jdoucí a panel_geometry_tracks_equal()
 *   platí pro každou z nich a first_track; sousední stopy mimo skupinu stejné nejsou.
 * - Za řádkem rozbalené skupiny následuje právě count řádků is_child
 *   (first_track, first_track + 1, ...).
 */
typedef struct st_PANEL_GEOMETRY_ROW {
    int first_track;     /**< Absolutní stopa řádku (u skupiny první stopa). */
    int count;           /**< 1 = stopa; >= 2 = skupina stejných po sobě jdoucích stop. */
    bool is_child;       /**< Stopa uvnitř rozbalené skupiny. */
} st_PANEL_GEOMETRY_ROW;


/** @brief Nejvíc řádků tabulky stop: každá stopa jako dítě plus řádek skupiny. */
#define PANEL_GEOMETRY_MAX_ROWS ( 2 * PANEL_GEOMETRY_MAX_TRACKS )


/**
 * @brief Sestaví řádky tabulky stop se skupinami stejných stop (K09).
 *
 * Dvě a více po sobě jdoucích stop stejných podle panel_geometry_tracks_equal()
 * tvoří jeden řádek skupiny; je-li skupina rozbalená (e->group_open[první
 * stopa]), následují za ním řádky jejích stop s is_child. Ostatní stopy mají
 * vlastní řádek. Nečte disk.
 *
 * @param g    Geometrie.
 * @param e    Editační model (group_open); NULL = všechny skupiny sbalené.
 * @param rows Výstupní pole řádků.
 * @param max  Kapacita @p rows (PANEL_GEOMETRY_MAX_ROWS stačí vždy).
 * @return Počet zapsaných řádků; 0 při nenaplněné g, NULL rows nebo max <= 0.
 *         Při nedostatečné kapacitě se výpis zastaví na max řádcích.
 */
extern int panel_geometry_build_rows ( const st_PANEL_GEOMETRY_DATA *g, const st_PANEL_GEOM_EDIT_DATA *e,
                                       st_PANEL_GEOMETRY_ROW *rows, int max );


/**
 * @brief Rozbalí nebo sbalí skupinu stejných stop, ve které leží @p track.
 *
 * Výběr stopy nemění. Stopa mimo skupinu (samostatná) nebo mimo rozsah =
 * bez změny.
 *
 * @param e     Editační model (group_open).
 * @param g     Geometrie.
 * @param track Libovolná absolutní stopa skupiny.
 * @pre e smí být NULL a g smí být NULL (pak bez změny).
 */
extern void panel_geometry_toggle_group ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g, int track );


/**
 * @brief Index řádku, který v tabulce nese výběr (sel_track).
 *
 * Řádek rozbalené skupiny výběr nenese (nesou ho její řádky is_child);
 * u sbalené skupiny ho nese řádek skupiny, když vybraná stopa leží v ní.
 *
 * @param rows Řádky z panel_geometry_build_rows() pro tentýž stav @p e.
 * @param n    Počet řádků.
 * @param e    Editační model (sel_track, group_open).
 * @return Index řádku, nebo -1 bez výběru či při NULL vstupu.
 */
extern int panel_geometry_rows_sel_index ( const st_PANEL_GEOMETRY_ROW *rows, int n,
                                           const st_PANEL_GEOM_EDIT_DATA *e );


/**
 * @brief Cílová stopa šipky nahoru nebo dolů přes viditelné řádky tabulky.
 *
 * Vyjde z řádku panel_geometry_rows_sel_index() a posune se o jeden řádek
 * nesoucí výběr (řádek rozbalené skupiny se přeskočí). Cílem je first_track
 * nového řádku; u sbalené skupiny je cílem dolů její první a nahoru její
 * poslední stopa (sousední řádek po rozbalení), takže šipky nahoru procházejí
 * stopy přesně obráceně než šipky dolů. Výběr cíle přes
 * panel_geom_edit_select_track() sbalenou skupinu rozbalí.
 *
 * @param rows Řádky z panel_geometry_build_rows().
 * @param n    Počet řádků.
 * @param e    Editační model.
 * @param step +1 dolů, -1 nahoru (jiné kladné/záporné hodnoty se berou jako +1/-1).
 * @return Absolutní stopa, nebo -1, když posun nejde (okraj tabulky, bez výběru, step 0).
 */
extern int panel_geometry_rows_step ( const st_PANEL_GEOMETRY_ROW *rows, int n,
                                      const st_PANEL_GEOM_EDIT_DATA *e, int step );


/**
 * @brief Klik na řádek tabulky stop.
 *
 * Řádek skupiny (count >= 2): skupinu přepne (sbalí nebo rozbalí) a vybere
 * její první stopu. Řádek stopy: vybere stopu. Je-li cílová stopa už
 * vybraná, výběr se neopakuje (rozpracovaný formulář zůstane).
 *
 * @param e   Editační model.
 * @param g   Geometrie.
 * @param row Kliknutý řádek.
 * @pre e, g, row smí být NULL (pak bez změny).
 * @post Po kliku na řádek skupiny je group_open[first_track] opačné než před klikem.
 */
extern void panel_geometry_row_click ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g,
                                       const st_PANEL_GEOMETRY_ROW *row );


/**
 * @brief Kolik dvojic souhrnu lišty ("160 tracks", "2 sides", "80 per side") se vejde do šířky.
 *
 * Souhrn se v úzkém okně nezkracuje uprostřed slova: zleva zůstanou celé
 * dvojice, za poslední z nich výpustka (celý souhrn ukáže render v bublině).
 * Vejde-li se celý souhrn, výpustka není. Nevejde-li se ani samotná
 * výpustka, nekreslí se nic. Šířky jsou ve stejných jednotkách (render dává
 * fyzické px po ui_px()).
 *
 * @param pair_w      Šířky dvojic zleva doprava (číslo, mezera, slovo); NULL = 0.
 * @param count       Počet dvojic; <= 0 = 0.
 * @param pair_gap    Mezera mezi dvojicemi.
 * @param ellipsis_gap Mezera před výpustkou (za poslední kreslenou dvojicí).
 * @param ellipsis_w  Šířka výpustky.
 * @param avail       Dostupná šířka (od konce levé skupiny lišty po pravý okraj); záporná = 0.
 * @param ellipsis    Výstup: true = za dvojicemi se kreslí výpustka; smí být NULL.
 * @return Počet celých dvojic ke kreslení (0 až count). Šířka kresby je součet
 *         vrácených dvojic s mezerami a při výpustce `ellipsis_gap` (jen za dvojicí)
 *         a `ellipsis_w`; nikdy nepřesáhne @p avail, kromě případu, kdy se vejde celý souhrn.
 */
extern int panel_geometry_summary_fit ( const float *pair_w, int count, float pair_gap, float ellipsis_gap,
                                        float ellipsis_w, float avail, bool *ellipsis );


/**
 * @brief Šířka buňky sektoru v mapě stop v logických px (před ui_px()).
 *
 * @param sector_size Velikost sektoru v bajtech.
 * @return 128 -> 6, 256 -> 8, 512 -> 10, 1024 -> 14; jiná hodnota -> 8.
 */
extern int panel_geometry_sector_width_px ( uint16_t sector_size );


/**
 * @brief Sestaví text sloupce SECTORS: "N x velikost B" (u invertované stopy s příponou " inv").
 *
 * Oba tvary jsou celé formátovací msgid ("%u x %u B" a "%u x %u B inv"),
 * přeložené při volání (aktuální jazyk gettextu).
 *
 * Velikost je skutečná velikost sektorů (panel_geometry_track_size()), ne
 * velikost z hlavičky stopy. Stopa se smíšenými velikostmi sektorů
 * (mixed_sizes, K18) dostane přeložený text ngettext ( "%u sector, mixed",
 * "%u sectors, mixed", N ) bez velikosti a bez přípony " inv".
 *
 * @param t Stopa; NULL = prázdný text.
 * @param buf Výstupní buffer (vždy ukončený NUL, při size > 0).
 * @param size Velikost bufferu.
 *
 * Příklady: "9 x 512 B", "16 x 256 B inv", "9 sectors, mixed".
 */
extern void panel_geometry_sectors_text ( const st_PANEL_GEOMETRY_TRACK *t,
                                           char *buf, size_t size );


/**
 * @brief Důvod, proč je zakázáno Append Tracks.
 *
 * @param g Datový model geometrie.
 * @return NULL pokud je povoleno; jinak řetězec označený N_() (překládá se
 *         v renderu přes _()): "Maximum tracks reached" (total_tracks + počet
 *         stran by překročil PANEL_GEOMETRY_MAX_TRACKS).
 */
extern const char *panel_geom_edit_append_disabled_reason ( const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Důvod, proč je zakázáno Shrink.
 *
 * @param g Datový model geometrie.
 * @return NULL pokud existuje platný menší počet stop (pak panel_geom_edit_prefill_shrink()
 *         předvyplní platnou hodnotu, i u lichého počtu stop dvoustranného disku);
 *         jinak (N_()) "Disk has only 1 track" (jedna strana) nebo "Disk has only 1 cylinder"
 *         (dvě strany), pokud total_tracks <= sides. Předvyplněný sh_new_total je pak jen zástupných 1.
 */
extern const char *panel_geom_edit_shrink_disabled_reason ( const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Důvod, proč parametry modálu #38 Append Tracks neprojdou (stejná pravidla jako operace).
 *
 * Kontroluje totéž co panel_geom_edit_append_tracks() před zápisem: Count
 * aspoň 1, sudý u dvou stran, součet nejvýš DSK_MAX_TOTAL_TRACKS, počet
 * sektorů 1 až DSK_MAX_SECTORS, indexy velikosti a pořadí, u Custom mapa
 * s počtem ID rovným počtu sektorů. Render důvod ukáže v patičce modálu
 * a zakáže Append.
 *
 * @param e Editační model (at_*).
 * @param g Datový model geometrie (total_tracks, sides).
 * @return NULL = Append projde validací; jinak důvod (N_(), volající překládá _()).
 *         Bez načtené geometrie "No geometry data available.".
 */
extern const char *panel_geom_edit_append_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                           const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Důvod, proč parametr modálu #39 Shrink Image neprojde (stejná pravidla jako operace).
 *
 * Kontroluje totéž co panel_geom_edit_shrink() před zápisem: sh_new_total
 * aspoň 1, menší než total_tracks a sudý u dvou stran.
 *
 * @param e Editační model (sh_new_total).
 * @param g Datový model geometrie (total_tracks, sides).
 * @return NULL = Shrink projde validací; jinak důvod (N_(), volající překládá _()).
 *         Bez načtené geometrie "No geometry data available.".
 */
extern const char *panel_geom_edit_shrink_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                           const st_PANEL_GEOMETRY_DATA *g );


/**
 * @brief Tlačítko Fill oddílu SECTOR IDS: vyplní si_ids podle presetu si_preset_idx.
 *
 * Preset 1 = Normal, 2 = Interleaved (LEC), 3 = Interleaved (LEC HD)
 * (mapy dsk_tools_make_sector_map() pro si_count sektorů). Disk nečte
 * ani nezapisuje; zápis je až Write Sector IDs.
 *
 * @param e Editační model.
 * @return true = pole vyplněná; false = bez změny (si_loaded false, si_count mimo
 *         1..PANEL_GEOMETRY_MAX_SECTORS nebo preset 0 či mimo rozsah).
 * @pre e smí být NULL (pak false).
 */
extern bool panel_geom_edit_fill_preset ( st_PANEL_GEOM_EDIT_DATA *e );


/**
 * @brief Vykreslí panel Geometry: lišta, tabulka stop a sloupec úprav vybrané stopy (ImGui).
 *
 * Implementováno v panel_geometry_imgui.cpp podle `d4-geometry.spec.md`:
 * - lišta (ui_toolbar_*): vlevo "Append Tracks..." a "Shrink Image..." (zakázané
 *   s bublinou důvodu, za běhu úlohy s BUSY_ACTION_TIP), vpravo souhrn stop a stran;
 * - vlevo tabulka stop (TRACK, SIDE, SECTORS, LAYOUT) z řádků
 *   panel_geometry_build_rows(): stejné po sobě jdoucí stopy v řádku skupiny
 *   s chevronem (K09); klik vybere stopu nebo přepne skupinu a vybere její první
 *   stopu (panel_geometry_row_click()), šipky nahoru a dolů posouvají výběr přes
 *   viditelné řádky (panel_geometry_rows_step()), když má tabulka fokus (bez
 *   aktivního prvku, mimo modál); LAYOUT kreslí šířku každého sektoru podle jeho
 *   velikosti (K18);
 * - vpravo formulář vybrané stopy (GEOMETRY, SECTOR IDS) a řádek výsledku;
 *   během úlohy session (@p busy) místo něj pruh upozornění D3 a pending_* se
 *   shodí (modály se nekreslí, otevřený by zůstal viset);
 * - modály #37 až #40; výsledek operace jde do result_msg (řádek výsledku)
 *   a název operace do edit->last_op (stavový řádek ohlásí volající).
 * V úzkém okně zmizí sloupec LAYOUT, pak se formulář přesune pod tabulku.
 * Při kreslení disk nečte: tabulka i formulář berou data z @p geom.
 *
 * @param geom         Datový model geometrie (z načtení disku).
 * @param edit         Editační model (výběr, formulář, modály, výsledek).
 * @param disc         Otevřený disk (jen pro operace po potvrzení modálu); smí být NULL,
 *                     potvrzená operace pak selže (EXIT_FAILURE) bez zápisu.
 * @param busy         true = session je zaneprázdněná (běží úloha): operace zakázané, formulář nahradí pruh.
 * @param is_dirty     Příznak neuložených změn (úspěšná operace ho nastaví na true).
 * @param needs_reload Výstup: true = operace změnila disk a volající má znovu načíst panely
 *                     (mzdisk_session_reload_panels()); jinak false.
 *
 * @pre Uvnitř okna plochy panelu, UI vlákno. geom a edit smí být NULL (pak se kreslí
 *      jen věta "No geometry data available."), disc smí být NULL (viz výše),
 *      is_dirty a needs_reload smí být NULL (výstup se pak nezapíše).
 * @post Při dokončené operaci (potvrzený modál) je edit->last_op nastavené.
 */
extern void panel_geometry_render ( st_PANEL_GEOMETRY_DATA *geom, st_PANEL_GEOM_EDIT_DATA *edit,
                                    st_MZDSK_DISC *disc, bool busy, bool *is_dirty, bool *needs_reload );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_GEOMETRY_H */
