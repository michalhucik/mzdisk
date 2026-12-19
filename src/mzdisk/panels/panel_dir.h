/**
 * @file panel_dir.h
 * @brief Sdílený model adresáře souborového panelu - výběr řádků, filtr a rozpracované pole hlavičky.
 *
 * Čisté C bez závislosti na ImGui/SDL3. Model nevlastní data souborů,
 * pracuje jen s polem `bool selected[]` patřícím volajícímu panelu
 * (FSMZ a MRS mají 128 položek, CP/M 256) a s vlastním stavem filtru
 * a viditelnosti řádků.
 *
 * Invariant: vybrané řádky jsou vždy podmnožinou zobrazených (viditelných).
 * Drží ho panel_dir_update_visible(), která odvybere každý skrytý řádek,
 * a všechny ostatní funkce vybírají jen viditelné řádky. Operace nad výběrem
 * (Delete, Get, Attributes, drag and drop) proto nemusí filtr znovu řešit.
 *
 * Pravidlo rozsahu: funkce modelu sahají do pole `selected` jen pro indexy
 * menší než max(předchozí, nový počet řádků) a nikdy za `PANEL_DIR_MAX_ROWS`;
 * volající musí zajistit, že jeho pole `selected` je alespoň tak velké,
 * jako největší `row_count`, který modelu předá.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_DIR_H
#define MZDISK_PANEL_DIR_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>


#ifndef N_
/** @brief Značka msgid pro xgettext bez překladu (token po tokenu shodná definice jako v i18n.h). */
#define N_(STRING) STRING
#endif

/**
 * @brief Bublina a odmítnutí akcí nad zaneprázdněnou session (msgid přes N_(), překládá volající _()).
 *
 * Jediná definice textu v GUI (final M2a D5): rám okna (BUSY_ACTION_TIP
 * v app_imgui.cpp), lišta Geometry, Info a modely Hexdumpu
 * (panel_hexdump_action_disabled_reason()) a Boot Sectoru
 * (panel_boot_op_disabled_reason()). Patří k pruhu
 * panel_dir_imgui_busy_notice(). Je tu, ne v C++ hlavičce panel_dir_imgui.h,
 * aby ho mohly použít i modely v čistém C.
 */
#define PANEL_DIR_BUSY_ACTION_TIP N_ ( "Not available while the disk is being defragmented." )


/** @brief Horní mez počtu řádků modelu (nejméně PANEL_CPM_MAX_FILES; _Static_assert v panel_*.c). */
#define PANEL_DIR_MAX_ROWS 256

/** @brief Velikost bufferu filtru jména včetně koncové nuly (UTF-8). */
#define PANEL_DIR_FILTER_MAX 64

/** @brief Šířka sloupce detailu vpravo od tabulky (logické px). */
#define PANEL_DIR_DETAIL_W 240.0f

/** @brief Mezera mezi tabulkou a sloupcem detailu (logické px). */
#define PANEL_DIR_DETAIL_GAP 16.0f

/** @brief Nejmenší šířka sloupce Name, pod kterou se detail sám skryje (logické px, K07). */
#define PANEL_DIR_NAME_MIN_W 170.0f

/** @brief Tvrdé minimum pole filtru v liště po skrytí popisku pravé skupiny (logické px; ruling D3 úkol 3 k úzkému oknu). */
#define PANEL_DIR_FILTER_FLOOR_W 120.0f


/**
 * @brief Akce lišty a kontextového menu adresáře (pořadí tlačítek v liště).
 */
typedef enum en_PANEL_DIR_ACT {
    PANEL_DIR_ACT_GET = 0,      /**< Get: export vybraných souborů do souborů na disku počítače. */
    PANEL_DIR_ACT_PUT,          /**< Put: import souborů z počítače (nezávisí na výběru). */
    PANEL_DIR_ACT_GET_MZF,      /**< Get MZF: export vybraných souborů jako MZF. */
    PANEL_DIR_ACT_PUT_MZF,      /**< Put MZF: import MZF souborů (nezávisí na výběru). */
    PANEL_DIR_ACT_DELETE,       /**< Delete: smazání vybraných souborů (s potvrzením). */
    PANEL_DIR_ACT_RENAME,       /**< Rename: přejmenování jediného vybraného souboru. */
    PANEL_DIR_ACT_ATTRS,        /**< Attributes...: hromadná změna atributů (výběr >= 2, K08). */
    PANEL_DIR_ACT_COUNT         /**< Počet akcí (není akce). */
} en_PANEL_DIR_ACT;


/**
 * @brief Třístavová volba pole hromadného formuláře (Keep / Set / Clear).
 */
typedef enum en_PANEL_DIR_TRI {
    PANEL_DIR_TRI_KEEP = 0,     /**< Ponechat bity každého souboru beze změny. */
    PANEL_DIR_TRI_SET,          /**< Nastavit bity masky. */
    PANEL_DIR_TRI_CLEAR         /**< Vynulovat bity masky. */
} en_PANEL_DIR_TRI;


/**
 * @brief Výsledek rozvržení lišty adresáře do dostupné šířky.
 *
 * Invariant: `0 <= icon_only_count <= saving_count` předané do
 * panel_dir_toolbar_fit(); `filter_w >= filter_min_w`, když `!hide_label`,
 * jinak `filter_floor_w <= filter_w <= filter_min_w`; `hide_label` jen
 * při `icon_only_count >= saving_count - late_count` (všechna tlačítka K01
 * zkrácená); `icon_only_count > saving_count - late_count` (poslední stupeň)
 * jen když se lišta nevešla ani po kroku 3 panel_dir_toolbar_fit().
 */
typedef struct st_PANEL_DIR_TOOLBAR_FIT {
    int icon_only_count;        /**< Kolik tlačítek (v pořadí pole úspor) kreslit jen jako ikonu. */
    bool hide_label;            /**< true = nekreslit textový popisek pravé skupiny (CP/M "User", FSMZ "Encoding"); combo nese popisek v bublině. */
    float filter_w;             /**< Šířka pole filtru v jednotkách, ve kterých volající zadal vstupy panel_dir_toolbar_fit(). */
} st_PANEL_DIR_TOOLBAR_FIT;


/**
 * @brief Druh kliku na řádek adresáře.
 */
typedef enum en_PANEL_DIR_CLICK {
    PANEL_DIR_CLICK_PLAIN = 0,  /**< Prostý klik: vybere jen daný řádek a nastaví kotvu. */
    PANEL_DIR_CLICK_CTRL,       /**< Ctrl+klik: přepne řádek, ostatní nechá, nastaví kotvu. */
    PANEL_DIR_CLICK_SHIFT,      /**< Shift+klik: vybere zobrazené řádky mezi kotvou a řádkem, kotva zůstává. */
    PANEL_DIR_CLICK_CHECKBOX    /**< Klik na zaškrtávátko: přepne řádek, ostatní nechá, nastaví kotvu. */
} en_PANEL_DIR_CLICK;


/**
 * @brief Stav filtru, viditelnosti a kotvy výběru jednoho adresáře.
 *
 * Invarianty: `visible[i]` je true jen pro `i < row_count`; `visible_count`
 * je počet true v `visible[]`; `anchor` je -1 nebo index viditelného řádku.
 * Vlastnictví: struktura je součástí dat panelu, nic nealokuje.
 */
typedef struct st_PANEL_DIR_STATE {
    char filter[PANEL_DIR_FILTER_MAX];  /**< Text filtru jména (UTF-8); načtení disku ho zachová. */
    bool visible[PANEL_DIR_MAX_ROWS];   /**< Výsledek posledního panel_dir_update_visible(). */
    int row_count;                      /**< Počet řádků z posledního panel_dir_update_visible(). */
    int visible_count;                  /**< Počet viditelných řádků. */
    int anchor;                         /**< Kotva Shift rozsahu, -1 = žádná. */
    bool detail_narrow_on;              /**< Dočasné zapnutí detailu v úzkém okně; neukládá se. */
    bool scroll_to_selected;            /**< Žádost "Show in Directory" (panel_X_reveal()): tabulka v příštím snímku posune řádek kotvy do pohledu a příznak shodí; načtení disku ho zruší. */
} st_PANEL_DIR_STATE;


/**
 * @brief Rozpracovaná pole hlavičky souboru v detailu (FSMZ Type, Start, Exec; MRS Start, Exec).
 *
 * Hodnoty patří souboru `file_idx`; při změně výběru se zahodí, takže
 * okamžitý zápis nikdy nezapíše rozpracovanou hodnotu do jiného souboru.
 */
typedef struct st_PANEL_DIR_HDR_EDIT {
    int file_idx;               /**< Soubor, ke kterému hodnoty patří; -1 = žádný. */
    unsigned int value[3];      /**< Editované hodnoty polí. */
    unsigned int orig[3];       /**< Hodnoty polí tak, jak jsou na disku (poslední sync nebo take). */
    int count;                  /**< Počet platných polí (0 až 3). */
} st_PANEL_DIR_HDR_EDIT;


/**
 * @brief Inicializuje stav adresáře: prázdný filtr, kotva -1, nic viditelné.
 *
 * @param st Stav k inicializaci (nesmí být NULL).
 * @post Všechna pole nulová, `anchor == -1`.
 */
extern void panel_dir_init ( st_PANEL_DIR_STATE *st );


/**
 * @brief Test shody jména s filtrem: podřetězec, ASCII bez ohledu na velikost písmen.
 *
 * Bajty mimo ASCII (např. UTF-8 diakritika) se porovnávají přesně, takže
 * "é" nenajde "É". Prázdný nebo NULL filtr vyhovuje každému jménu.
 *
 * @param needle Hledaný text (UTF-8), může být NULL.
 * @param name Jméno řádku (UTF-8), NULL nikdy nevyhovuje neprázdnému filtru.
 * @return true při shodě; false jinak (NULL jméno s prázdným filtrem vrací true).
 */
extern bool panel_dir_name_match ( const char *needle, const char *name );


/**
 * @brief Přepočítá viditelnost řádků a odvybere skryté.
 *
 * Nastaví `visible[i] = i < row_count && row_match[i]`, každý skrytý řádek
 * odvybere, zruší kotvu, která ukazuje na skrytý řádek, a uloží `row_count`.
 * Volá se každý snímek před vykreslením tabulky. `row_count` se omezí
 * na `PANEL_DIR_MAX_ROWS`.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího; dotčeno jen pro i < max(předchozí, nový row_count).
 * @param row_count Aktuální počet řádků (záporný = 0).
 * @param row_match Shoda každého řádku s filtry (pole alespoň row_count prvků); NULL = vše vyhovuje.
 * @post Žádný skrytý řádek není vybraný; `visible_count` odpovídá `visible[]`.
 */
extern void panel_dir_update_visible ( st_PANEL_DIR_STATE *st, bool *selected, int row_count, const bool *row_match );


/**
 * @brief Zpracuje klik na řádek podle druhu kliku.
 *
 * PLAIN vybere jen řádek a nastaví kotvu; CTRL a CHECKBOX přepnou řádek
 * a nastaví kotvu; SHIFT vybere právě zobrazené řádky mezi kotvou a řádkem
 * (ostatní zruší, kotva zůstává), bez platné kotvy se chová jako PLAIN.
 * Klik na neplatný nebo skrytý řádek nedělá nic.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @param row Index řádku.
 * @param kind Druh kliku.
 */
extern void panel_dir_click ( st_PANEL_DIR_STATE *st, bool *selected, int row, en_PANEL_DIR_CLICK kind );


/**
 * @brief Pravý klik: na nevybraném řádku se chová jako PLAIN, na vybraném nedělá nic.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @param row Index řádku.
 */
extern void panel_dir_context_click ( st_PANEL_DIR_STATE *st, bool *selected, int row );


/**
 * @brief Vybere nebo odvybere všechny zobrazené řádky (skryté zůstanou nevybrané).
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @param select true = vybrat zobrazené, false = zrušit celý výběr.
 */
extern void panel_dir_select_all ( st_PANEL_DIR_STATE *st, bool *selected, bool select );


/**
 * @brief Vybere jen daný zobrazený řádek, ostatní odvybere; nastaví kotvu.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @param row Index řádku; neplatný nebo skrytý řádek = jen zrušení výběru.
 */
extern void panel_dir_select_only ( st_PANEL_DIR_STATE *st, bool *selected, int row );


/**
 * @brief Spočítá vybrané zobrazené řádky.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @return Počet řádků i < row_count s `visible[i] && selected[i]`.
 */
extern int panel_dir_count_selected ( const st_PANEL_DIR_STATE *st, const bool *selected );


/**
 * @brief Vrátí index jediného vybraného řádku.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru volajícího.
 * @return Index, je-li vybraný právě jeden zobrazený řádek; jinak -1.
 */
extern int panel_dir_single_selected ( const st_PANEL_DIR_STATE *st, const bool *selected );


/**
 * @brief Synchronizuje rozpracovaná pole hlavičky s vybraným souborem.
 *
 * Při jiném `file_idx` než dosud načte hodnoty souboru do `value` i `orig`
 * (rozpracovaná hodnota se zahodí); se stejným `file_idx` nic nemění;
 * `file_idx` -1 vyprázdní stav.
 *
 * @param e Rozpracovaná pole.
 * @param file_idx Index souboru, nebo -1.
 * @param file_values Hodnoty polí souboru (count prvků); u -1 může být NULL.
 * @param count Počet polí (omezí se na 0 až 3).
 */
extern void panel_dir_hdr_sync ( st_PANEL_DIR_HDR_EDIT *e, int file_idx, const unsigned int *file_values, int count );


/**
 * @brief Převezme změněnou hodnotu pole k zápisu na disk.
 *
 * @param e Rozpracovaná pole.
 * @param file_idx Soubor, do kterého volající zamýšlí zapsat.
 * @param field Index pole.
 * @return true jen pro `file_idx == e->file_idx` a `value[field] != orig[field]`;
 *         pak se `orig[field]` nastaví na `value[field]` (volající hodnotu zapíše).
 */
extern bool panel_dir_hdr_take ( st_PANEL_DIR_HDR_EDIT *e, int file_idx, int field );


/**
 * @brief Vrátí rozpracovanou hodnotu pole na hodnotu z disku (`orig`).
 *
 * @param e Rozpracovaná pole.
 * @param field Index pole.
 */
extern void panel_dir_hdr_revert ( st_PANEL_DIR_HDR_EDIT *e, int field );

/**
 * @brief Je akce lišty povolená při daném počtu vybraných souborů?
 *
 * Pravidla (K08): při `busy` je každá akce zakázaná; Get, Get MZF a Delete
 * vyžadují aspoň 1 vybraný soubor, Rename právě 1, Attributes... aspoň 2
 * (atributy jednoho souboru se mění v detailu); Put a Put MZF jsou povolené
 * vždy.
 *
 * @param act            Akce (en_PANEL_DIR_ACT); neznámá hodnota = false.
 * @param selected_count Počet vybraných souborů.
 * @param busy           true = disk okna je zaneprázdněný (defragmentace).
 * @return true, pokud je akce povolená.
 */
extern bool panel_dir_action_enabled ( int act, int selected_count, bool busy );

/**
 * @brief Použije třístavovou volbu na bity.
 *
 * @param bits Stávající bity.
 * @param mask Bity, kterých se volba týká.
 * @param tri  en_PANEL_DIR_TRI; neznámá hodnota se chová jako KEEP.
 * @return KEEP: `bits`; SET: `bits | mask`; CLEAR: `bits & ~mask`.
 */
extern uint8_t panel_dir_tri_apply ( uint8_t bits, uint8_t mask, int tri );

/**
 * @brief Rozvrhne lištu adresáře: kolik tlačítek levé skupiny zkrátit na ikonu, zda skrýt popisek pravé skupiny a jak široký filtr.
 *
 * Postup (K01, ruling controlleru k úzkému oknu z D3 úkolu 3 a K07):
 * 1. Zkracuje tlačítka v pořadí prvních `saving_count - late_count` prvků
 *    `saving_w` (render předává pořadí K01), dokud
 *    `left + right_fixed_w + filter_max_w <= avail_w`, kde `left` je šířka
 *    levé skupiny po odečtení úspor zkrácených tlačítek. Krok je
 *    panel_dir_toolbar_level() nad šířkou `avail_w - right_fixed_w -
 *    filter_max_w` (pre-flight D5, N11).
 * 2. Když nestačí zkrátit ani všechna, filtr se zúží na
 *    `avail_w - left - right_fixed_w`, nejméně na `filter_min_w`.
 * 3. Když se lišta nevejde ani s filtrem `filter_min_w` a `label_w > 0`,
 *    skryje popisek pravé skupiny (`hide_label`; CP/M "User", FSMZ
 *    "Encoding") a filtr dostane `avail_w - left - (right_fixed_w - label_w)`,
 *    nejvýš `filter_min_w` a nejméně `filter_floor_w`.
 * 4. Poslední stupeň (K07: přepínač detailu se nesmí ořezat): když lišta
 *    přetéká i s filtrem z kroku 3 (`filter_floor_w`, resp. `filter_min_w`
 *    bez popisku k skrytí), zkracuje i posledních `late_count` tlačítek
 *    (ta, která mají jinak popisek vždy), dokud se lišta nevejde; filtr pak
 *    dostane zbytek, nejvýš `filter_min_w` a nejméně šířku z kroku 3.
 * Popisky se nikdy nezalamují ani neořezávají. Ani v kroku 4 se lišta
 * nemusí vejít (velmi úzké okno, všechna tlačítka jako ikony): filtr pak
 * má šířku z kroku 3 a lišta přetéká. Všechny šířky (vstupy i `filter_w`)
 * jsou včetně mezer mezi prvky a v jednotkách, které zvolí volající - jen
 * musí být u všech parametrů stejné (CP/M předává fyzické px po ui_px(),
 * tedy i minima jako `ui_px(UI_FILTER_MIN_W)`; funkce sama s měřítkem
 * nepočítá).
 *
 * @param avail_w        Dostupná šířka lišty.
 * @param left_full_w    Šířka levé skupiny se všemi popisky.
 * @param saving_w       Úspory zkrácených tlačítek (plná šířka - UI_CONTROL_H) v pořadí zkracování; smí být NULL při `saving_count == 0`.
 * @param saving_count   Počet prvků `saving_w`.
 * @param late_count     Kolik posledních prvků `saving_w` patří poslednímu stupni (krok 4); 0 = žádný. Ořízne se do <0, saving_count>.
 * @param right_fixed_w  Šířka pravé skupiny bez filtru (popisek, combo, přepínač, mezery).
 * @param filter_max_w   Šířka filtru, když je místa dost.
 * @param filter_min_w   Nejmenší šířka filtru při zobrazeném popisku.
 * @param label_w        Úspora skrytím popisku pravé skupiny (popisek a mezera za ním, část `right_fixed_w`); 0 = popisek nejde skrýt.
 * @param filter_floor_w Tvrdé minimum filtru po skrytí popisku (<= `filter_min_w`).
 * @return Počet zkrácených tlačítek, příznak skrytí popisku a šířka filtru.
 */
extern st_PANEL_DIR_TOOLBAR_FIT panel_dir_toolbar_fit ( float avail_w, float left_full_w, const float *saving_w,
                                                         int saving_count, int late_count, float right_fixed_w,
                                                         float filter_max_w, float filter_min_w,
                                                         float label_w, float filter_floor_w );

/**
 * @brief Obecná úroveň zkracování lišty: kolik prvních úspor je třeba uplatnit, aby se lišta vešla.
 *
 * Odečítá úspory `saving_w` v jejich pořadí od plné šířky `full_w`
 * a vrátí nejmenší `k`, pro které `full_w - (saving_w[0] + ... +
 * saving_w[k-1]) <= avail_w`. Když nestačí ani všechny úspory, vrátí
 * `count` (lišta pak přetéká; co s tím, rozhoduje volající). Pořadí
 * úspor je pořadí kroků zkracování panelu (Hexdump N1 dávky D6: Revert
 * jen ikona, Get a Put jen ikony, text "(1/16, 256 B)" do bubliny, popisky
 * stepperů do bublin; Boot Sector obdobně). Krok 1 panel_dir_toolbar_fit()
 * je postavený na této funkci. Jednotky volí volající, u všech parametrů
 * stejné (logické nebo fyzické px).
 *
 * @param avail_w  Dostupná šířka lišty.
 * @param full_w   Šířka lišty bez jakéhokoli zkrácení (všechny popisky).
 * @param saving_w Úspory jednotlivých kroků v pořadí zkracování; NULL = žádné (vrátí 0).
 * @param count    Počet prvků `saving_w`; záporný se bere jako 0.
 * @return Počet uplatněných kroků v rozsahu <0, count> (0 = vše s popisky).
 * @post Návratová hodnota je 0 i při NULL `saving_w`; jinak `k == count`
 *       nebo `full_w - sum(saving_w[0..k-1]) <= avail_w`.
 */
extern int panel_dir_toolbar_level ( float avail_w, float full_w, const float *saving_w, int count );

/** @brief Nejvyšší počet kroků zkracování, který umí panel_dir_toolbar_wrap(). */
#define PANEL_DIR_TB_MAX_STEPS 8

/**
 * @brief Rozvržení lišty se zalomením: které kroky zkracování platí a zda je lišta ve dvou řádcích.
 *
 * @par Invarianty:
 * - wrap == false: `step_on[i] == (i < level)` a lišta se po `level` krocích vejde.
 * - wrap == true: `level == count`; `step_on[i]` platí pro řádek kroku
 *   (step_row[i]) a uplatní se jen tolik kroků řádku, kolik řádek potřebuje.
 * - Prvky za `count` v `step_on` jsou false.
 */
typedef struct st_PANEL_DIR_TB_WRAP {
    int level;                              /**< Kroky zkracování jednořádkové lišty (panel_dir_toolbar_level()); při zalomení count. */
    bool wrap;                              /**< Lišta je ve dvou řádcích (druhá skupina prvků na druhém řádku). */
    bool step_on[PANEL_DIR_TB_MAX_STEPS];   /**< Krok i je uplatněný (prvek zkrácený). */
} st_PANEL_DIR_TB_WRAP;

/**
 * @brief Rozvrhne lištu do šířky: nejdřív zkracování v jednom řádku, pak zalomení na dva řádky.
 *
 * Ruling úzké lišty dávky D5 (úkol 4): na poslední úrovni zkracování se
 * lišta zalomí do druhé řady, žádný funkční prvek se neskrývá ani neořízne.
 * 1. Jeden řádek: kroky `saving_w` v pořadí přes panel_dir_toolbar_level();
 *    vejde-li se `full_w` po `level` krocích, zůstává lišta v jednom řádku.
 * 2. Jinak zalomení: každý krok patří řádku `step_row[i]` (1 nebo 2);
 *    řádek 1 (`row1_w`) a řádek 2 (`row2_w`) zkracují jen své kroky (pořadí
 *    kroků zůstává) a jen tolik, kolik každý řádek potřebuje.
 * Je-li plocha užší než zkrácený řádek, řádek přetéká (víc už udělat nejde).
 * Sdílí ho Hexdump (panel_hexdump_toolbar_plan()) a Boot Sector
 * (panel_boot_toolbar_plan()). Jednotky volí volající, u všech šířek stejné.
 *
 * @param avail_w  Dostupná šířka lišty.
 * @param full_w   Šířka jednořádkové lišty bez zkrácení.
 * @param saving_w Úspory kroků v pořadí zkracování.
 * @param step_row Řádek kroku při zalomení (1 nebo 2).
 * @param count    Počet kroků (0 až PANEL_DIR_TB_MAX_STEPS; víc se ořízne).
 * @param row1_w   Šířka prvního řádku po zalomení bez zkrácení.
 * @param row2_w   Šířka druhého řádku po zalomení bez zkrácení.
 * @return Rozvržení; při NULL `saving_w` nebo `step_row` jednořádková lišta bez zkrácení.
 * @note Čistá funkce.
 */
extern st_PANEL_DIR_TB_WRAP panel_dir_toolbar_wrap ( float avail_w, float full_w, const float *saving_w,
                                                     const int *step_row, int count, float row1_w, float row2_w );

/**
 * @brief Je okno příliš úzké pro sloupec detailu?
 *
 * @param content_w    Šířka obsahu panelu (logické px).
 * @param fixed_cols_w Součet šířek pevných sloupců tabulky (bez Name).
 * @return true, pokud `content_w < fixed_cols_w + PANEL_DIR_NAME_MIN_W + PANEL_DIR_DETAIL_W + PANEL_DIR_DETAIL_GAP`.
 */
extern bool panel_dir_detail_narrow ( float content_w, float fixed_cols_w );

/**
 * @brief Má se sloupec detailu zobrazit?
 *
 * @param pref_on   Uložená volba uživatele (config dir_detail_visible).
 * @param narrow    Výsledek panel_dir_detail_narrow().
 * @param narrow_on Dočasné zapnutí v úzkém okně (st_PANEL_DIR_STATE::detail_narrow_on).
 * @return `narrow ? narrow_on : pref_on`.
 */
extern bool panel_dir_detail_shown ( bool pref_on, bool narrow, bool narrow_on );

/**
 * @brief Které sloupce adresáře skrýt v úzké tabulce, aby zůstalo vidět jméno (bug 2026-12-19-003).
 *
 * Skrývá podle @p order od nejméně důležitého, dokud se pevné sloupce a sloupec jména (nejméně @p name_min) nevejdou do
 * @p table_w. Ostatní sloupce zůstanou, i kdyby se tabulka nevešla.
 *
 * @param table_w  Šířka tabulky (stejné jednotky jako ostatní šířky).
 * @param col_w    Šířky sloupců bez odsazení buněk; sloupec s hodnotou 0 (jméno) se nepočítá.
 * @param n_cols   Počet sloupců (nejvýš 32).
 * @param pad      Vodorovné odsazení jedné buňky (obě strany dohromady).
 * @param order    Indexy sloupců, které se smějí skrýt, od nejméně důležitého.
 * @param n_order  Počet prvků @p order.
 * @param name_min Nejmenší šířka sloupce jména.
 * @return Bitová maska skrytých sloupců (bit = 1 << index); 0 při NULL nebo když se vše vejde.
 */
extern unsigned panel_dir_hidden_columns ( float table_w, const float *col_w, int n_cols, float pad,
                                           const int *order, int n_order, float name_min );



#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_DIR_H */
