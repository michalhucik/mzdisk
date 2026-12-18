/**
 * @file   mzdsk_qd.h
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model obrazu Quick Disku pro CLI a GUI: rozpoznání, dokument, nálezy a pravidlo čistého obrazu.
 *
 * Vrstva nad knihovnou `qd` (kopie z emulátoru mz800new, `src/libs/qd/`).
 * Knihovna `qd` umí obraz rozebrat a upravit; tento modul k tomu přidává:
 *
 * - **rozpoznání** souboru (mzdsk_qd_probe()): QDF podle hlavičky, MZQ jen
 *   s důkazem v obsahu nebo jako samé nuly pod příponou `.mzq`, obraz DSK
 *   nikdy;
 * - **dokument** (st_MZDSK_QD_DOC): obraz v paměti s výpisem souborů,
 *   nálezy a volným místem, načtení ze souboru s cestou v UTF-8 a se stropem
 *   MZDSK_QD_LOAD_MAX;
 * - **nálezy** (st_MZDSK_QD_FINDINGS) a **pravidlo čistého obrazu**
 *   (design `devdocs/quick-disk/design.md`, oddíl Bezpečnost úprav,
 *   rozhodnutí R3, R-C, R-D, R-K a R-L v `devdocs/quick-disk/plan.md`). Upravovat se smí
 *   jen čistý obraz;
 * - **jména souborů** v Sharp MZ ASCII (mzdsk_qd_name_from_utf8(),
 *   mzdsk_qd_name_to_utf8(), mzdsk_qd_name_auto_rename());
 * - **operace se soubory s ověřením** (mzdsk_qd_put_mzf(), mzdsk_qd_put_entry(),
 *   mzdsk_qd_get_mzf(), mzdsk_qd_get_entry(), mzdsk_qd_rename(),
 *   mzdsk_qd_set_header(), mzdsk_qd_delete(), mzdsk_qd_format(),
 *   mzdsk_qd_create(); implementace v `mzdsk_qd_ops.c`). Úprava běží na kopii
 *   bajtů obrazu, výsledek se znovu rozebere a ověří a teprve pak nahradí
 *   obsah dokumentu; při jakémkoli selhání zůstanou bajty, revize, výpis
 *   i nálezy dokumentu beze změny;
 * - **přestavba disku**: změna pořadí souborů, náhrada obsahu souboru
 *   (Replace) a Compact na místě i do nového obrazu (mzdsk_qd_reorder(),
 *   mzdsk_qd_replace_mzf(), mzdsk_qd_compact(), mzdsk_qd_compact_to();
 *   implementace v `mzdsk_qd_rebuild.c`, rozhodnutí RB1 a RB3
 *   v `devdocs/quick-disk/plan-etapa-b.md`);
 * - **Recover**: vlastní záchranný rozbor poškozené stopy a nový čistý
 *   obraz z nalezených souborů (mzdsk_qd_recover_scan(),
 *   mzdsk_qd_recover_build(); implementace v `mzdsk_qd_recover.c`,
 *   rozhodnutí RB4 tamtéž);
 * - **výměna se soubory MZT a surovými daty**: import MZT jako jedna úprava
 *   (mzdsk_qd_put_mzt()), export vybraných souborů (mzdsk_qd_export_mzt())
 *   a Put surových dat (mzdsk_qd_put_raw()); implementace
 *   v `mzdsk_qd_xchg.c`, rozhodnutí RB5 a RB6 tamtéž;
 * - **expertní zásahy** do nového obrazu: přepis bajtů (mzdsk_qd_patch()),
 *   přepočet CRC bloku (mzdsk_qd_fix_crc()) a oprava počtu bloků
 *   (mzdsk_qd_set_count()); implementace v `mzdsk_qd_expert.c`, rozhodnutí
 *   RB7 tamtéž;
 * - **převod** MZQ <-> QDF do nového obrazu se zprávou o ztrátách
 *   a příznakem, zda je potřeba souhlas se ztrátou (mzdsk_qd_convert()),
 *   a **bezpečné uložení** obrazu přes obnovovací kopii
 *   (mzdsk_qd_save_image(); implementace v `mzdsk_qd_io.c`);
 * - **soubory s cestou v UTF-8** i na Windows (`mzdsk_qd_fs.h`): načtení,
 *   uložení a Get do souboru (mzdsk_qd_get_to_file()).
 *
 * Modul nemá globální stav (kromě testovacích háčků
 * mzdsk_qd_test_corrupt_after_op() a mzdsk_qd_test_save_fault(), které
 * nastavují jen testy) a nic nevypisuje. Texty (mzdsk_qd_res_string(),
 * mzdsk_qd_finding_msgid()) jsou anglické; GUI je překládá jako msgid
 * gettextu, CLI je tiskne přímo.
 *
 * Funkce nejsou vláknově bezpečné nad týmž dokumentem.
 *
 * @par Changelog:
 * - 2026-12-15: první verze (1.0.0): rozpoznání, dokument, nálezy, pravidlo čistého obrazu
 * - 2026-12-15: 1.1.0: jména souborů a operace se soubory na kopii obrazu s ověřením
 * - 2026-12-15: 1.2.0: převod MZQ <-> QDF se souhlasem se ztrátou a bezpečné uložení obrazu
 * - 2026-12-15: 1.3.0: mzdsk_qd_unknown_mask() (neznámé bajty po bajtech)
 * - 2026-12-15: 1.4.0: pravidla R-K (zbytek starého bloku počtu v QDF, osamělý bajt vzoru)
 *   a R-L (0FFh do konce MZQ za koncem vzoru), mzdsk_qd_outside_classes()
 * - 2026-12-15: 1.5.0: cesty v UTF-8 i při ukládání (R-F, finální review C1): mzdsk_qd_save_image()
 *   bez generic_driver nad mzdsk_qd_fs_* (Windows přes UTF-16), mzdsk_qd_test_save_fault();
 *   mzdsk_qd_get_to_file() přes jedinečný výhradně vytvořený dočasný soubor (review I2)
 * - 2026-12-16: 1.6.0: změna pořadí, Replace a Compact (mzdsk_qd_reorder(), mzdsk_qd_replace_entry(),
 *   mzdsk_qd_replace_mzf(), mzdsk_qd_compact(), mzdsk_qd_compact_to()), mzdsk_qd_doc_clone(),
 *   Recover se záchranným rozborem (mzdsk_qd_recover_scan(), mzdsk_qd_recover_build()),
 *   porovnání cíle i podle identity souboru (mzdsk_qd_fs_same_target() v mzdsk_qd_fs.h);
 *   mzdsk_qd_delete() projde i nad MZQ s řadou 0FFh do konce souboru (bug 2026-12-16-005)
 * - 2026-12-16: 1.7.0: import a export MZT (mzdsk_qd_mzt_parse(), mzdsk_qd_put_mzt(),
 *   mzdsk_qd_export_mzt()), Put surových dat (mzdsk_qd_put_raw()), MZDSK_QD_ERR_FORMAT
 * - 2026-12-16: 1.8.0: expertní zásahy do nového obrazu (mzdsk_qd_patch(), mzdsk_qd_fix_crc(),
 *   mzdsk_qd_set_count()), MZDSK_QD_ERR_UNSUPPORTED
 * - 2026-12-16: 1.8.1: Compact započte do zahozených bajtů i blok, který rozbor knihovny qd přeskočil
 * - 2026-12-16: 1.8.2: mzdsk_qd_set_count() a mzdsk_qd_fix_crc() nepřepíší první blok stopy, který není
 *   blokem počtu (zničený počet)
 * - 2026-12-16: 1.8.3: zahozené bajty v Compact počítá zase qd_layout_stray_bytes() (opravená v qd 0.4.1)
 * - 2026-12-16: 1.8.4: mzdsk_qd_delete() smí MZQ s bloky bez mezery prodloužit
 * - 2026-12-16: 1.9.0: mzdsk_qd_skip_string() (texty důvodů přeskočených bloků pro CLI i GUI)
 * - 2026-12-17: 1.10.0: Recover uvádí u přeskočených bloků jméno souboru (en_MZDSK_QD_LOST, `fname`)
 *   a počty ztracených souborů a těl bez jisté hlavičky (`n_lost`, `n_unowned`)
 * - 2026-12-17: 1.11.0: nalezený soubor má i začátek bloku hlavičky (`st_MZDSK_QD_CANDIDATE::sync_offset`)
 * - 2026-12-17: 1.12.0: souhrn ztrát Recover rozlišuje ztracené soubory se jménem (`n_lost`, i z hlaviček
 *   uvnitř jiných bloků, MZDSK_QD_SKIP_HIDDEN_HEADER), opakované hlavičky (MZDSK_QD_LOST_REPEATED, `same_as`)
 *   a bloky, o kterých nejde nic říct (`unsure`, `n_unsure` místo `n_unowned`)
 * - 2026-12-17: 1.13.0: Recover ukazuje i stopy po chybějících souborech (`n_missing`, `n_unknown`); `n_lost` nepočítá nejisté hlavičky
 * - 2026-12-17: 1.13.1: shodné hlavičky přeskočených bloků se počítají jako jeden ztracený soubor; testovací háček
 *   mzdsk_qd_test_corrupt_after_op() platí i pro sestavení nového obrazu
 * - 2026-12-17: 1.13.2: hlavička rychlosti CMTSPEED v MZT musí mít typ 00h, prázdný soubor téhož jména se přenese
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef MZDSK_QD_H
#define MZDSK_QD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "../qd/qd.h"
#include "../qd/qd_dir.h"
#include "../qd/qd_qdf.h"
#include "../generic_driver/generic_driver.h"


/** @brief Verze knihovny mzdsk_qd. */
#define MZDSK_QD_VERSION "1.13.2"

/**
 * @brief Strop velikosti souboru, který mzdsk_qd_doc_load() načte (4 MiB).
 *
 * Skutečné obrazy mají nejvýš desítky KB (QDF 81 936 B, MZQ do 82 958 B);
 * strop jen brání načtení velkého souboru, který obrazem Quick Disku není.
 */
#define MZDSK_QD_LOAD_MAX 4194304u

/**
 * @brief CRC-16 kompletního bloku vzoru po formátování v QDF (0C4ADh).
 *
 * Odvození: qd_crc16() (CRC-16/ARC, počítá se od značky včetně) nad značkou
 * QD_MARKER (0A5h) a QD_FORMAT_PATTERN_SIZE (0EFFFh) bajty vzoru 55h, 0AAh,
 * 55h, ... (první bajt QD_FORMAT_PATTERN_FIRST). Tak blok vzoru zapisuje
 * formátování ROM MZ-800 i qd_qdf_new_formatted(); na disku je uložené nižším
 * bajtem napřed (`AD C4`). Hodnotu ověřuje test `test_qd_pattern_crc_constant`.
 *
 * Ani jeden z bajtů `AD`, `C4` není 55h ani 0AAh, takže řada vzoru končí
 * přesně před ním; posun 0 až 2 bajty zpět, který kvůli CRC podobnému vzoru
 * dělá qd_pattern_end() v knihovně qd, tu proto nikdy nenastane.
 */
#define MZDSK_QD_PATTERN_QDF_CRC 0xC4ADu


/**
 * @brief Výsledkové kódy modelu Quick Disku.
 *
 * NO_BLOCKS vrací mzdsk_qd_convert(). LOSS a SAME_PATH model sám nevrací:
 * jsou pro volající (CLI, GUI), kteří odmítají převod bez souhlasu se ztrátou
 * (st_MZDSK_QD_CONV::needs_accept) a cíl převodu nebo Save Copy As rovný
 * zdrojové cestě, aby hlášení mělo stejný text jako ostatní chyby modelu.
 */
typedef enum en_MZDSK_QD_RES {
    MZDSK_QD_OK = 0,                /**< operace proběhla */
    MZDSK_QD_ERR_LIB,               /**< knihovna qd vrátila chybu nebo chybí argument; kód knihovny nese st_MZDSK_QD_DOC::lib_err po mzdsk_qd_doc_refresh() nad dokumentem a po neúspěšné úpravě (mzdsk_qd_put_mzf() a další), po převodu st_MZDSK_QD_CONV::lib_err; u mzdsk_qd_doc_from_buffer() a funkcí nad const dokumentem se dokument nemění */
    MZDSK_QD_ERR_IO,                /**< soubor nejde otevřít, zjistit jeho velikost, přečíst nebo uložit (u mzdsk_qd_save_image() nese fázi a errno st_GENERIC_DRIVER_RESCUE) */
    MZDSK_QD_ERR_LIMIT,             /**< soubor nebo data jsou větší než MZDSK_QD_LOAD_MAX; u mzdsk_qd_recover_build() se vybrané soubory nevejdou do obrazu, u mzdsk_qd_put_raw() je tělo delší než 65 535 B */
    MZDSK_QD_ERR_NOT_QD,            /**< data nejsou obraz Quick Disku (mzdsk_qd_probe() nedal QDF ani MZQ) */
    MZDSK_QD_ERR_NOT_CLEAN,         /**< obraz má nálezy, úprava se nesmí provést */
    MZDSK_QD_ERR_VERIFY,            /**< ověření výsledku úpravy selhalo, dokument zůstal beze změny */
    MZDSK_QD_ERR_INDEX,             /**< index souboru nebo bloku, rozsah bajtů nebo počet bloků je mimo rozsah */
    MZDSK_QD_ERR_NAME,              /**< jméno souboru nejde zapsat (znaky, délka) */
    MZDSK_QD_ERR_EXISTS,            /**< soubor se stejným jménem na disku už je */
    MZDSK_QD_ERR_ENTRY_DAMAGED,     /**< položka výpisu je poškozená (hlavička nebo tělo) */
    MZDSK_QD_ERR_NO_BLOCKS,         /**< obraz neobsahuje žádný blok */
    MZDSK_QD_ERR_LOSS,              /**< převod by ztratil data a volající ztrátu nepřijal (vrací volající, ne model) */
    MZDSK_QD_ERR_SAME_PATH,         /**< zdroj a cíl jsou tentýž soubor (vrací volající, ne model) */
    MZDSK_QD_ERR_FORMAT,            /**< data nejsou platný soubor MZT (mzdsk_qd_mzt_parse()) */
    MZDSK_QD_ERR_UNSUPPORTED,       /**< operace pro formát obrazu nemá smysl (mzdsk_qd_fix_crc() nad MZQ) */
} en_MZDSK_QD_RES;


/**
 * @brief Anglický popis výsledkového kódu (msgid pro GUI, text pro CLI).
 * @param res Kód.
 * @return Statický řetězec, nikdy NULL; neznámý kód dá "Unknown error".
 */
extern const char* mzdsk_qd_res_string ( en_MZDSK_QD_RES res );


/** @brief Výsledek rozpoznání souboru (mzdsk_qd_probe()). */
typedef enum en_MZDSK_QD_PROBE {
    MZDSK_QD_PROBE_NONE = 0,        /**< není Quick Disk ani tak nevypadá (jiný druh souboru, třeba DSK) */
    MZDSK_QD_PROBE_QDF,             /**< obraz QDF (hlavička `-QD format-`, aspoň 16 B) */
    MZDSK_QD_PROBE_MZQ,             /**< obraz MZQ (blok s počtem s koncem `CRC`, nebo samé nuly pod `.mzq`) */
    MZDSK_QD_PROBE_UNKNOWN,         /**< přípona `.mzq` / `.qdf` (nebo hlavička QDF), ale obsah obrazem není */
} en_MZDSK_QD_PROBE;


/**
 * @brief Rozpozná, zda data jsou obraz Quick Disku a v jakém formátu.
 *
 * Pořadí pravidel:
 *
 * 1. Hlavička DSK (`MV - CPC` nebo `EXTENDED CPC DSK` na začátku) = NONE,
 *    i pod příponou `.mzq` / `.qdf` (obraz DSK jde cestou DSK).
 * 2. Text `-QD format-` na začátku = QDF; kratší než hlavička QDF (16 B) = UNKNOWN.
 * 3. MZQ jen s důkazem: qd_layout_scan() ve formátu MZQ najde jako první blok
 *    blok s počtem (QD_BLOCK_COUNT) s koncem `CRC` (QD_TAIL_TEXT).
 * 4. Neprázdná data ze samých nul pod příponou `.mzq` = MZQ (nenaformátovaný disk).
 * 5. Jinak přípona `.mzq` nebo `.qdf` = UNKNOWN, jiná nebo žádná = NONE.
 *
 * Přípona se porovnává bez ohledu na velikost písmen (jen ASCII), bere se za
 * poslední tečkou posledního úseku cesty (oddělovače `/` a `\`).
 *
 * @param data Obsah souboru (smí být NULL jen při size 0).
 * @param size Délka obsahu; 0 = prázdný soubor (UNKNOWN pod `.mzq`/`.qdf`, jinak NONE).
 * @param path Cesta nebo jméno souboru v UTF-8 kvůli příponě; NULL = rozhoduje jen obsah.
 * @return Výsledek rozpoznání.
 * @note Nealokuje trvale; pro bod 3 krátce alokuje rozbor stopy. Když se
 *       rozbor nepodaří (nedostatek paměti), bod 3 se přeskočí.
 */
extern en_MZDSK_QD_PROBE mzdsk_qd_probe ( const uint8_t *data, uint32_t size, const char *path );


/**
 * @brief Druhy nálezů v obrazu.
 *
 * Každý nález, jehož počet je nenulový, dělá obraz nečistým (mzdsk_qd_findings_clean()).
 */
typedef enum en_MZDSK_QD_FINDING {
    MZDSK_QD_F_NO_COUNT = 0,        /**< stopa nezačíná blokem s počtem (prázdný nebo nenaformátovaný disk) */
    MZDSK_QD_F_COUNT_ODD,           /**< počet bloků je lichý (soubor bez těla) */
    MZDSK_QD_F_COUNT_INVALID,       /**< počet bloků je větší než QD_COUNT_MAX (0FFh chráněných disků) */
    MZDSK_QD_F_TRUNCATED,           /**< poslední blok přesahuje konec stopy */
    MZDSK_QD_F_MISSING_BLOCKS,      /**< v rozsahu počtu chybějí bloky (hodnota = kolik) */
    MZDSK_QD_F_BAD_PAIRS,           /**< bloky v rozsahu počtu netvoří dvojice hlavička + tělo */
    MZDSK_QD_F_BAD_TAILS,           /**< bloky v rozsahu počtu s vadným koncem (CRC, text `CRC`) */
    MZDSK_QD_F_NONSTD_MARKERS,      /**< bloky se značkou jinou než 0A5h */
    MZDSK_QD_F_PROTECTED,           /**< chráněné bloky za rozsahem počtu (platný konec, ne vzor) */
    MZDSK_QD_F_EXTRA_BAD_TAILS,     /**< bloky za rozsahem počtu s vadným koncem */
    MZDSK_QD_F_UNKNOWN_DATA,        /**< neznámé bajty mimo bloky podle R3, R-C, R-D, R-K a R-L (mzdsk_qd_unknown_bytes()) */
    MZDSK_QD_F_SIZE_NONSTD,         /**< neobvyklá délka: QDF jiné délky nebo s jinou rezervou hlavičky, MZQ nad QD_MZQ_MAX_SIZE */
    MZDSK_QD_F_COUNT,               /**< počet druhů nálezů (není nález) */
} en_MZDSK_QD_FINDING;


/**
 * @brief Souhrn nálezů v obrazu.
 *
 * `n[f]` je počet výskytů nálezu `f` (u příznakových nálezů 0 nebo 1, u
 * MZDSK_QD_F_MISSING_BLOCKS počet chybějících bloků, u MZDSK_QD_F_UNKNOWN_DATA
 * počet neznámých bajtů).
 *
 * Invariant: `unknown_first` je offset prvního neznámého bajtu ve stopě
 * (u QDF bez 16 B hlavičky), když `n[MZDSK_QD_F_UNKNOWN_DATA] > 0`, jinak UINT32_MAX.
 */
typedef struct st_MZDSK_QD_FINDINGS {
    uint32_t n[MZDSK_QD_F_COUNT];   /**< počty nálezů podle en_MZDSK_QD_FINDING */
    uint32_t unknown_first;         /**< offset prvního neznámého bajtu ve stopě, nebo UINT32_MAX */
} st_MZDSK_QD_FINDINGS;


/**
 * @brief Zjistí, zda souhrn nálezů odpovídá čistému obrazu (žádný nález).
 * @param f Souhrn; NULL = není čistý.
 * @return true = všechny počty jsou 0.
 */
extern bool mzdsk_qd_findings_clean ( const st_MZDSK_QD_FINDINGS *f );


/**
 * @brief Krátký anglický popis nálezu (msgid pro GUI, text pro CLI).
 * @param f Druh nálezu.
 * @return Statický řetězec, nikdy NULL; neplatný druh dá "Unknown finding".
 */
extern const char* mzdsk_qd_finding_msgid ( en_MZDSK_QD_FINDING f );


/**
 * @brief Spočítá neznámé bajty mimo bloky (pravidla R3, R-C, R-D, R-K a R-L).
 *
 * Mimo bloky jsou úseky před každým blokem (`gap_start` až `sync_offset`)
 * a zbytek stopy za posledním blokem a jeho bajty 16h (`end + post_sync`
 * až `size`), stejně jako u qd_layout_stray_bytes(). Bajt v takovém úseku
 * je známý, když:
 *
 * - je 00h nebo 16h;
 * - je 55h nebo 0AAh a sousední bajt (předchozí nebo následující, ve stejném
 *   úseku) má doplňkovou hodnotu (zbytek vzoru po formátování, R3);
 * - patří ke kanonickému konci bloku vzoru (R-C): MZQ text `CRC`, QDF
 *   MZDSK_QD_PATTERN_QDF_CRC nižším bajtem napřed; konec je známý, jen když
 *   leží hned za bajtem 55h ve stejném úseku (konec řady vzoru, délka řady
 *   aspoň 1; ten bajt 55h je pak známý i bez souseda 0AAh), nebo hned na
 *   začátku úseku za rozpoznaným blokem (řada délky 0);
 * - je koncovou částí kanonického konce (R-D: MZQ `RC` nebo `C`, QDF `C4`)
 *   na samém začátku úseku za rozpoznaným blokem: nový blok přepsal začátek
 *   konce starého bloku vzoru. Jinde je taková část neznámá;
 * - (R-K 1, jen QDF) tvoří zbytek starého bloku počtu na samém začátku úseku
 *   za blokem počtu, který má za koncem aspoň jeden bajt 16h: značka A5h,
 *   bajt počtu a CRC-16 (nižší bajt napřed) rovné qd_crc16() nad značkou
 *   a počtem, za nimi bajt 16h nebo konec úseku. Neúplný zbytek (bez značky
 *   nebo useknutý před koncem CRC) se neuznává, protože CRC nejde ověřit;
 * - (R-K 2) je osamělý 55h nebo 0AAh, jehož oba sousedé ve stejném úseku jsou
 *   00h nebo 16h (místo souseda smí být hranice úseku);
 * - (R-L, jen MZQ) patří k řadě 0FFh, která sahá až na konec stopy (souboru)
 *   a začíná hned na začátku posledního úseku za rozpoznaným blokem nebo hned
 *   za kanonickým koncem vzoru podle R-C nebo R-D. 0FFh, které konce souboru
 *   nedosáhnou, jsou neznámé.
 *
 * Ostatní bajty (včetně konce `CRC` s jiným bajtem nebo kanonického konce
 * uprostřed nul) jsou neznámé. Formát konce určuje `layout->format`.
 *
 * @param track Stopa, ze které rozbor vznikl (qd_image_track()).
 * @param size Délka stopy (úseky se oříznou na ni).
 * @param layout Rozbor (qd_layout_scan()); bez bloků je celá stopa jeden úsek.
 * @param first Výstup (smí být NULL): offset prvního neznámého bajtu, nebo UINT32_MAX, když žádný není.
 * @return Počet neznámých bajtů; 0 při NULL `track` nebo `layout`.
 */
extern uint32_t mzdsk_qd_unknown_bytes ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                         uint32_t *first );


/**
 * @brief Označí po bajtech neznámá data mimo bloky stopy (stejná pravidla jako mzdsk_qd_unknown_bytes()).
 *
 * Obě funkce volají jednu implementaci pravidel, takže maska má jedničky právě
 * na bajtech, které mzdsk_qd_unknown_bytes() počítá; součet jedniček je její
 * návratová hodnota a první jednička její `first`. Pro zobrazení stopy po
 * bajtech (panel Track v GUI).
 *
 * @param track Stopa, ze které rozbor vznikl (qd_image_track()).
 * @param size Délka stopy (úseky se oříznou na ni).
 * @param layout Rozbor (qd_layout_scan()); bez bloků je celá stopa jeden úsek.
 * @param mask Výstup (smí být NULL = jen spočítat): pole nejméně @p size bajtů
 *        vlastněné volajícím; `mask[k]` = 1 pro neznámý bajt stopy k, jinak 0
 *        (i bajty bloků).
 * @return Počet neznámých bajtů; 0 při NULL `track` nebo `layout` (maska se pak nemění).
 */
extern uint32_t mzdsk_qd_unknown_mask ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                        uint8_t *mask );


/**
 * @brief Třída bajtu stopy podle pravidla čistého obrazu (mzdsk_qd_outside_classes()).
 */
typedef enum en_MZDSK_QD_OUTSIDE {
    MZDSK_QD_OUTSIDE_NONE = 0,      /**< bajt bloku (včetně jeho 16h za koncem), nebo 00h či 16h mimo bloky */
    MZDSK_QD_OUTSIDE_UNKNOWN = 1,   /**< neznámý bajt mimo bloky (počítá ho mzdsk_qd_unknown_bytes()) */
    MZDSK_QD_OUTSIDE_PATTERN = 2,   /**< známý zbytek vzoru po formátování: 55h, 0AAh a kanonický konec (R3, R-C, R-D, R-K 2) */
    MZDSK_QD_OUTSIDE_REMNANT = 3,   /**< jiný známý zbytek zápisu: starý blok počtu QDF (R-K 1), 0FFh na konci MZQ (R-L) */
} en_MZDSK_QD_OUTSIDE;


/**
 * @brief Roztřídí bajty stopy mimo bloky podle pravidla čistého obrazu (stejná implementace jako mzdsk_qd_unknown_bytes()).
 *
 * Bajty s třídou MZDSK_QD_OUTSIDE_UNKNOWN jsou právě ty, které počítá
 * mzdsk_qd_unknown_bytes() a označí mzdsk_qd_unknown_mask(). Pro zobrazení
 * stopy po bajtech s rozlišením zbytku vzoru a jiného známého zbytku (panel
 * Track v GUI).
 *
 * @param track Stopa, ze které rozbor vznikl (qd_image_track()).
 * @param size Délka stopy (úseky se oříznou na ni).
 * @param layout Rozbor (qd_layout_scan()); bez bloků je celá stopa jeden úsek.
 * @param classes Výstup (smí být NULL = jen spočítat): pole nejméně @p size bajtů
 *        vlastněné volajícím; `classes[k]` = hodnota en_MZDSK_QD_OUTSIDE bajtu k.
 * @return Počet neznámých bajtů; 0 při NULL `track` nebo `layout` (pole se pak nemění).
 */
extern uint32_t mzdsk_qd_outside_classes ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                           uint8_t *classes );


/**
 * @brief Dokument Quick Disku: obraz v paměti a z něj odvozený výpis, nálezy a volné místo.
 *
 * Vlastnictví: `img.data` a alokace v `dir` patří dokumentu; uvolní je
 * mzdsk_qd_doc_free(). Vynulovaná struktura je platný prázdný dokument.
 *
 * Invarianty (po úspěšném mzdsk_qd_doc_from_buffer(), mzdsk_qd_doc_load(),
 * mzdsk_qd_doc_refresh() nebo úpravě):
 * - `dir`, `findings` a `space` odpovídají aktuálním bajtům `img`;
 * - `dir_ok` = qd_dir_open() uspěl; jinak je `dir` vynulovaný a `lib_err`
 *   nese jeho chybu (dokud ho nepřepíše neúspěšná úprava s MZDSK_QD_ERR_LIB);
 * - `space_ok` = qd_dir_space() uspěl (vyžaduje neporušený rozsah počtu); jinak je `space` vynulovaný;
 * - `revision` mění jen úpravy obrazu (začíná na 0; úspěšná úprava ji zvýší
 *   o 1, mzdsk_qd_create() nad prázdným dokumentem ji nastaví na 0).
 */
typedef struct st_MZDSK_QD_DOC {
    st_QD_IMAGE img;                /**< obraz (celý soubor) */
    st_QD_DIR dir;                  /**< výpis souborů (platný jen s dir_ok) */
    bool dir_ok;                    /**< qd_dir_open() uspěl */
    en_QD_ERROR lib_err;            /**< poslední chyba knihovny qd (QD_OK = žádná): z mzdsk_qd_doc_refresh(), nebo z úpravy, která vrátila MZDSK_QD_ERR_LIB */
    st_MZDSK_QD_FINDINGS findings;  /**< nálezy */
    st_QD_DIR_SPACE space;          /**< volné místo (platné jen se space_ok) */
    bool space_ok;                  /**< qd_dir_space() uspěl */
    uint32_t revision;              /**< číslo revize obsahu (úpravy ho zvyšují) */
} st_MZDSK_QD_DOC;


/**
 * @brief Vytvoří dokument z kopie dat v paměti.
 *
 * @param doc Dokument: vynulovaný, nebo platný dokument. Při úspěchu se
 *            původní obsah uvolní a nahradí; při chybě zůstane beze změny.
 * @param format QD_FORMAT_QDF, QD_FORMAT_MZQ, nebo QD_FORMAT_UNKNOWN
 *               (určí qd_detect_format(): hlavička QDF, jinak MZQ).
 * @param data Data (smí být NULL jen při size 0).
 * @param size Délka.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_LIB (NULL `doc`, nebo qd_image_from_buffer()
 *         selhal, např. QDF bez hlavičky; chyba knihovny se nikam neuloží,
 *         protože `doc` se nemění); MZDSK_QD_ERR_LIMIT (size nad MZDSK_QD_LOAD_MAX);
 *         chyby mzdsk_qd_doc_refresh().
 * @post Při MZDSK_QD_OK platí invarianty st_MZDSK_QD_DOC a `revision` je 0.
 */
extern en_MZDSK_QD_RES mzdsk_qd_doc_from_buffer ( st_MZDSK_QD_DOC *doc, en_QD_FORMAT format,
                                                  const uint8_t *data, uint32_t size );


/**
 * @brief Načte dokument ze souboru.
 *
 * Velikost souboru se zjistí před čtením; soubor nad MZDSK_QD_LOAD_MAX se
 * odmítne bez načtení obsahu. Formát určí mzdsk_qd_probe() podle obsahu
 * a přípony cesty; obsah se nekopíruje podruhé (obraz převezme načtený buffer).
 *
 * Cesta je v UTF-8: čte se mzdsk_qd_fs_read_file(), na Windows tedy po
 * převodu do UTF-16 přes `_wfopen()` (nezáleží na kódové stránce ANSI ani
 * na locale CRT), jinde `fopen()`.
 *
 * @param doc Dokument: vynulovaný, nebo platný dokument. Při úspěchu se
 *            původní obsah uvolní a nahradí; při chybě zůstane beze změny.
 * @param path_utf8 Cesta v UTF-8.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_IO (NULL argument, otevření, velikost,
 *         alokace nebo čtení selhaly); MZDSK_QD_ERR_LIMIT; MZDSK_QD_ERR_NOT_QD
 *         (mzdsk_qd_probe() nedal QDF ani MZQ); chyby mzdsk_qd_doc_refresh().
 * @post Při MZDSK_QD_OK platí invarianty st_MZDSK_QD_DOC a `revision` je 0.
 */
extern en_MZDSK_QD_RES mzdsk_qd_doc_load ( st_MZDSK_QD_DOC *doc, const char *path_utf8 );


/**
 * @brief Vytvoří nezávislou kopii dokumentu (bajty, revize, znovu sestavený výpis a nálezy).
 *
 * Pro práci nad snímkem dokumentu, který se mezitím může změnit. Na rozdíl
 * od mzdsk_qd_doc_from_buffer() přebírá `revision` zdroje.
 *
 * @param src Zdroj s daty (nemusí být čistý).
 * @param dst Kopie: vynulovaný, nebo platný dokument. Při úspěchu se původní
 *            obsah uvolní a nahradí; při chybě zůstane beze změny. `dst`
 *            rovný `src` je bez účinku.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_LIB (NULL argument, zdroj bez dat,
 *         nedostatek paměti).
 * @post Při MZDSK_QD_OK platí invarianty st_MZDSK_QD_DOC a kopie nesdílí
 *       paměť se zdrojem; uvolní ji mzdsk_qd_doc_free(). `src` beze změny.
 */
extern en_MZDSK_QD_RES mzdsk_qd_doc_clone ( const st_MZDSK_QD_DOC *src, st_MZDSK_QD_DOC *dst );


/**
 * @brief Znovu sestaví výpis, nálezy a volné místo z aktuálních bajtů obrazu.
 *
 * Volá se po každé změně `img`. Starý výpis uvolní. Nálezy bere ze
 * st_QD_DIR (kontrola rozboru, `n_protected`), z qd_qdf_check() /
 * qd_mzq_check() (délka) a z mzdsk_qd_unknown_bytes(); když qd_dir_open()
 * selže, z qd_image_scan() a qd_layout_check() (chráněné bloky pak
 * stejným pravidlem jako qd_dir: blok za rozsahem počtu s platným koncem,
 * který není vzor). Obraz bez stopy (QDF kratší než hlavička) má nálezy
 * MZDSK_QD_F_NO_COUNT a MZDSK_QD_F_SIZE_NONSTD.
 *
 * `revision` se nemění.
 *
 * @param doc Dokument s obrazem.
 * @return MZDSK_QD_OK (i když obraz má nálezy nebo qd_dir_open() selhal);
 *         MZDSK_QD_ERR_LIB při NULL nebo obrazu bez dat, nebo když nejde
 *         rozebrat stopu pro jinou chybu než chybějící stopu (nedostatek
 *         paměti); pak je `lib_err` nastavený, `dir_ok` false a nálezy
 *         obsahují aspoň MZDSK_QD_F_NO_COUNT, takže obraz není čistý.
 */
extern en_MZDSK_QD_RES mzdsk_qd_doc_refresh ( st_MZDSK_QD_DOC *doc );


/**
 * @brief Zjistí, zda je dokument čistý obraz (smí se upravovat).
 *
 * Čistý = má data, qd_dir_open() uspěl a nemá žádný nález.
 *
 * @param doc Dokument; NULL = není čistý.
 * @return true = čistý.
 */
extern bool mzdsk_qd_doc_is_clean ( const st_MZDSK_QD_DOC *doc );


/**
 * @brief Uvolní dokument a vynuluje ho.
 *
 * Výpis se zavře (qd_dir_close()) před uvolněním obrazu (qd_image_free()).
 * Bezpečné na vynulovaném dokumentu i opakovaně; NULL je bez účinku.
 *
 * @param doc Dokument.
 */
extern void mzdsk_qd_doc_free ( st_MZDSK_QD_DOC *doc );


/* ------------------------------------------------------------------------
 * Jména souborů (mzdsk_qd_ops.c)
 * ------------------------------------------------------------------------ */


/** @brief Délka pole jména v hlavičce souboru QD: 16 znaků a 0Dh (st_QD_FILE_HEADER::fname). */
#define MZDSK_QD_NAME_SIZE 17

/** @brief Nejvíc znaků jména souboru QD (bez zakončení 0Dh). */
#define MZDSK_QD_NAME_MAX 16

/** @brief Zakončení jména souboru QD (Sharp MZ ASCII, jako v MZF). */
#define MZDSK_QD_NAME_TERMINATOR 0x0D


/**
 * @brief Převede jméno z UTF-8 do pole jména QD (Sharp MZ ASCII, 17 B).
 *
 * Každý znak UTF-8 se převede funkcí sharpmz_from_utf8() (EU, nebo JP
 * varianta při `jp`). Odmítne se jméno prázdné, delší než
 * MZDSK_QD_NAME_MAX znaků, s neplatnou sekvencí UTF-8, se znakem, který
 * v Sharp MZ ASCII není, nebo se znakem, který se převede na řídicí kód
 * pod 20h (včetně zakončení 0Dh). Za posledním znakem je 0Dh a zbytek
 * pole se vyplní 0Dh (jako jména MZF z mzdisku).
 *
 * @param utf8 Jméno v UTF-8 (zakončené nulou).
 * @param jp true = japonská varianta Sharp MZ ASCII, false = evropská.
 * @param name Výstup, MZDSK_QD_NAME_SIZE bajtů; při chybě beze změny.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NAME (i při NULL argumentu).
 */
extern en_MZDSK_QD_RES mzdsk_qd_name_from_utf8 ( const char *utf8, bool jp, uint8_t name[17] );


/**
 * @brief Převede pole jména QD (Sharp MZ ASCII) do UTF-8.
 *
 * Bere bajty do prvního 0Dh (nejvýš MZDSK_QD_NAME_SIZE) a převede je
 * sharpmz_str_to_utf8(); znak bez obdoby v Unicode se zapíše jako mezera.
 * Výstup, který se nevejde, se zkrátí po celých znacích.
 *
 * @param name Jméno, MZDSK_QD_NAME_SIZE bajtů; NULL = prázdný výstup.
 * @param jp true = japonská varianta, false = evropská.
 * @param out Výstup zakončený nulou (smí být NULL jen s out_size 0).
 * @param out_size Velikost výstupu; 0 = nic se nezapíše.
 */
extern void mzdsk_qd_name_to_utf8 ( const uint8_t name[17], bool jp, char *out, size_t out_size );


/**
 * @brief Najde volné jméno "jméno~N" pro Auto rename při kolizi jmen.
 *
 * Ke jménu (bajty do prvního 0Dh) připojí na konec `~N` pro N = 1, 2, ...
 * až QD_DIR_FILES_MAX (127) a vrátí první, které na disku není
 * (porovnání qd_dir_find()). Jméno se zkrátí tak, aby celek měl nejvýš
 * MZDSK_QD_NAME_MAX znaků. Vlnovka je v Sharp MZ ASCII evropské sady
 * (sharpmz_cnv_to ( '~' ) = 94h, jako "~N" u FSMZ v mzdisku), číslice jsou
 * ASCII. Samotné výchozí jméno se nezkouší.
 *
 * @param doc Dokument s platným výpisem (`dir_ok`).
 * @param name Výchozí jméno, MZDSK_QD_NAME_SIZE bajtů, aspoň jeden znak před 0Dh.
 * @param out Výstup, MZDSK_QD_NAME_SIZE bajtů (zbytek za 0Dh vyplněný 0Dh); při chybě beze změny.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NAME (NULL `name` nebo `out`, prázdné
 *         jméno); MZDSK_QD_ERR_LIB (NULL `doc` nebo dokument bez výpisu;
 *         `lib_err` se nemění); MZDSK_QD_ERR_EXISTS (všechna jména až do
 *         `~127` jsou obsazená).
 */
extern en_MZDSK_QD_RES mzdsk_qd_name_auto_rename ( const st_MZDSK_QD_DOC *doc, const uint8_t name[17], uint8_t out[17] );


/* ------------------------------------------------------------------------
 * Operace se soubory (mzdsk_qd_ops.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Přidá soubor z MZF za poslední soubor na disku (Put).
 *
 * Hlavička se převede qd_file_header_from_mzf() (bajty 12h a 13h nulové,
 * komentář = prvních 38 B komentáře MZF), tělo má `fsize` bajtů. Zapisuje
 * qd_dir_add() bez QD_DIR_OPT_FORCE a bez QD_DIR_OPT_ALLOW_DUP; MZQ se
 * smí prodloužit nejvýš na QD_MZQ_MAX_SIZE.
 *
 * Ověření výsledku: obraz je čistý, má o soubor víc, dřívější soubory mají
 * bajtově stejnou hlavičku i tělo ve stejném pořadí, nový soubor je
 * poslední a má očekávanou hlavičku i tělo, a mimo bloku s počtem a oblast
 * od konce posledního dřívějšího souboru se žádný bajt nezměnil.
 *
 * @param doc Dokument; musí být čistý (mzdsk_qd_doc_is_clean()).
 * @param mzf Soubor MZF (pole hlavičky v pořadí hostitele, jako z mzf_load());
 *            `body_size` musí být aspoň `fsize`.
 * @param conv Převod typu (QD_CONV_PLAIN = beze změny, QD_CONV_ROM_TYPES jako monitor QX).
 * @param name_override Jméno místo jména z hlavičky MZF: MZDSK_QD_NAME_SIZE
 *                      bajtů Sharp MZ ASCII se zakončením 0Dh (jako z
 *                      mzdsk_qd_name_from_utf8()); NULL = jméno z MZF.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_NAME
 *         (`name_override` bez znaku před 0Dh nebo bez 0Dh, nebo prázdné jméno
 *         z hlavičky MZF, tj. 0Dh na prvním místě); MZDSK_QD_ERR_EXISTS
 *         (jméno už na disku je); MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB
 *         s `lib_err` (QD_ERROR_ARG: NULL `mzf` nebo krátké tělo MZF;
 *         QD_ERROR_NO_SPACE: soubor se nevejde, u MZQ i když by obraz přesáhl
 *         QD_MZQ_MAX_SIZE; QD_ERROR_LIMIT: na disku je už QD_DIR_FILES_MAX
 *         souborů; QD_ERROR_ALLOC); při NULL `doc` MZDSK_QD_ERR_LIB bez `lib_err`.
 * @post Při MZDSK_QD_OK platí invarianty st_MZDSK_QD_DOC a `revision` je
 *       o 1 vyšší; při chybě jsou bajty, revize, výpis a nálezy beze změny
 *       (`lib_err` se mění jen při MZDSK_QD_ERR_LIB). Dřív získané ukazatele
 *       do `doc->img.data` a `doc->dir` jsou po úspěchu neplatné.
 */
extern en_MZDSK_QD_RES mzdsk_qd_put_mzf ( st_MZDSK_QD_DOC *doc, const st_MZF *mzf, en_QD_CONV conv,
                                          const uint8_t *name_override );


/**
 * @brief Přidá soubor s celou hlavičkou QD (přenos QD na QD).
 *
 * Na rozdíl od mzdsk_qd_put_mzf() zachová všech 64 B hlavičky včetně bajtů
 * 12h a 13h (`extra`) a celých 38 B komentáře. Pravidla a ověření jako
 * u mzdsk_qd_put_mzf().
 *
 * @param doc Dokument; musí být čistý.
 * @param hdr Hlavička; `fsize` musí být rovno `len`.
 * @param body Tělo; smí být NULL jen při `len` 0.
 * @param len Délka těla.
 * @return Jako mzdsk_qd_put_mzf() (prázdné jméno v `hdr` = MZDSK_QD_ERR_NAME;
 *         jinak se jméno přebírá beze změny); nesouhlas `fsize` a `len` = MZDSK_QD_ERR_LIB
 *         s `lib_err` QD_ERROR_ARG.
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_put_entry ( st_MZDSK_QD_DOC *doc, const st_QD_FILE_HEADER *hdr,
                                            const uint8_t *body, uint32_t len );


/**
 * @brief Přečte soubor jako MZF (Get).
 *
 * Funguje i nad obrazem s nálezy (jen čtení). Převod qd_dir_read_mzf():
 * bajty 12h a 13h hlavičky se ztratí, komentář MZF = 38 B z QD a nuly.
 *
 * @param doc Dokument s platným výpisem.
 * @param index Pořadí souboru od 0.
 * @param mzf Výstup: nová struktura, uvolní ji volající mzf_free(); při chybě beze změny.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX (index mimo výpis nebo dokument bez
 *         výpisu); MZDSK_QD_ERR_ENTRY_DAMAGED (položka má některý příznak
 *         QD_DIR_F_*); MZDSK_QD_ERR_LIB (NULL argument, chyba knihovny nebo
 *         alokace; `lib_err` se nemění, dokument je const).
 */
extern en_MZDSK_QD_RES mzdsk_qd_get_mzf ( const st_MZDSK_QD_DOC *doc, uint32_t index, st_MZF **mzf );


/**
 * @brief Přečte soubor s celou hlavičkou QD a kopií těla.
 *
 * @param doc Dokument s platným výpisem (i obraz s nálezy).
 * @param index Pořadí souboru od 0.
 * @param hdr Výstup: hlavička (všech 64 B).
 * @param body Výstup: kopie těla (malloc, aspoň 1 B i při délce 0); uvolní ji volající free().
 * @param len Výstup: délka těla.
 * @return Jako mzdsk_qd_get_mzf(). Při chybě se výstupy nemění.
 */
extern en_MZDSK_QD_RES mzdsk_qd_get_entry ( const st_MZDSK_QD_DOC *doc, uint32_t index, st_QD_FILE_HEADER *hdr,
                                            uint8_t **body, uint32_t *len );


/**
 * @brief Přečte soubor jako MZF (mzdsk_qd_get_mzf()) a zapíše ho do souboru (Get v CLI i GUI).
 *
 * MZF = hlavička 128 B (pole uint16 little-endian) a tělo délky `fsize`.
 * Zápis jde přes mzdsk_qd_fs_write_replace(): jedinečný dočasný soubor
 * vedle cíle vytvořený výhradně (`<cíl>.qdtmp`, při obsazeném jménu
 * `<cíl>.qdtmp-N`), pak nahrazení cíle. Existující cíl zůstane až do
 * úspěchu beze změny, po chybě nezůstane neúplný soubor a cizí soubor
 * jménem `<cíl>.qdtmp` se nikdy nepřepíše ani nesmaže (finální review I2).
 * Cesta je v UTF-8 (Windows přes UTF-16).
 *
 * @param doc Dokument s platným výpisem (i obraz s nálezy, jen čtení).
 * @param index Pořadí souboru od 0.
 * @param path_utf8 Cíl; existující soubor se nahradí (o přepsání rozhoduje
 *                  volající předem, stejně jako o cíli rovném obrazu).
 * @return MZDSK_QD_OK; chyby mzdsk_qd_get_mzf() (soubor se pak nezapisuje);
 *         MZDSK_QD_ERR_IO s errno (NULL nebo prázdná cesta EINVAL, chyba
 *         vytvoření, zápisu nebo nahrazení; cíl, který je adresář, EACCES
 *         nebo EISDIR podle systému).
 * @post `doc` beze změny (ani `lib_err`).
 */
extern en_MZDSK_QD_RES mzdsk_qd_get_to_file ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *path_utf8 );


/**
 * @brief Přejmenuje soubor (jen pole jména, 17 B).
 *
 * Zapisuje qd_dir_rename() bez QD_DIR_OPT_ALLOW_DUP. Ověření: obraz čistý,
 * stejný počet souborů, ostatní soubory bajtově stejné ve stejném pořadí,
 * cílová hlavička se liší jen jménem, tělo stejné, a mimo blok cílové
 * hlavičky (data a u QDF její CRC) se žádný bajt nezměnil.
 *
 * @param doc Dokument; musí být čistý.
 * @param index Pořadí souboru od 0.
 * @param name Nové jméno, MZDSK_QD_NAME_SIZE bajtů (aspoň jeden znak před 0Dh).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_INDEX;
 *         MZDSK_QD_ERR_NAME; MZDSK_QD_ERR_EXISTS (jméno má jiný soubor;
 *         vlastní jméno se smí zapsat znovu); MZDSK_QD_ERR_ENTRY_DAMAGED
 *         (položka nemá blok hlavičky nebo tělo; u čistého obrazu nenastane);
 *         MZDSK_QD_ERR_VERIFY;
 *         MZDSK_QD_ERR_LIB s `lib_err`.
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_rename ( st_MZDSK_QD_DOC *doc, uint32_t index, const uint8_t name[17] );


/**
 * @brief Přepíše celou hlavičku souboru (Properties).
 *
 * Velikost (`fsize`) se měnit nesmí: musí se rovnat dosavadní velikosti
 * v hlavičce, jinak se nic nezapíše. Když se mění jméno, platí pro něj
 * pravidla mzdsk_qd_rename(). Zapisuje qd_dir_set_header() bez
 * QD_DIR_OPT_ALLOW_DUP; ověření jako u mzdsk_qd_rename() s celou hlavičkou.
 *
 * @param doc Dokument; musí být čistý.
 * @param index Pořadí souboru od 0.
 * @param hdr Nová hlavička.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_INDEX;
 *         MZDSK_QD_ERR_VERIFY (i když se `fsize` liší od dosavadní);
 *         MZDSK_QD_ERR_NAME; MZDSK_QD_ERR_EXISTS; MZDSK_QD_ERR_ENTRY_DAMAGED
 *         (jako u mzdsk_qd_rename()); MZDSK_QD_ERR_LIB s `lib_err`
 *         (i NULL `hdr`, QD_ERROR_ARG).
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_set_header ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr );


/**
 * @brief Smaže jeden nebo víc souborů.
 *
 * Indexy smějí přijít v libovolném pořadí, ale každý jen jednou. Všechny
 * soubory se smažou na jedné kopii (qd_dir_delete() od nejvyššího indexu)
 * a výsledek se ověří jednou: obraz čistý, zbylé soubory bajtově stejné ve
 * stejném pořadí, délka obrazu stejná (MZQ smí být delší) a před prvním
 * smazaným souborem se mimo blok s počtem žádný bajt nezměnil. Řada 0FFh za
 * soubory do konce MZQ (pravidlo R-L) se přitom vynuluje. MZQ se prodlouží,
 * jen když soubory za smazaným ležely bez mezer (00h před synchronizací),
 * v kanonickém tvaru zaberou víc, než se uvolnilo, a za nimi není volné místo.
 *
 * @param doc Dokument; musí být čistý.
 * @param indexes Pořadí souborů od 0.
 * @param n Počet indexů (aspoň 1).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_INDEX (NULL,
 *         `n` 0, index mimo výpis nebo opakovaný index); MZDSK_QD_ERR_VERIFY;
 *         MZDSK_QD_ERR_LIB s `lib_err`.
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_delete ( st_MZDSK_QD_DOC *doc, const uint32_t *indexes, uint32_t n );


/**
 * @brief Naformátuje obraz (Format, jako monitor QF) nad jakýmkoli obrazem.
 *
 * Na rozdíl od ostatních úprav nevyžaduje čistý obraz (výslovný destruktivní
 * příkaz; potvrzení je na volajícím). Obvykle zapisuje qd_dir_format() na
 * kopii: MZQ = naformátovaný disk doplněný nulami na původní délku, je-li
 * delší; QDF = naformátovaná stopa délky QD_QDF_FILE_SIZE s původní 16 B
 * hlavičkou.
 *
 * Rozhodnutí R-E: když by tak výsledek čistý nebyl kvůli délce nebo hlavičce
 * (MZQ delší než QD_MZQ_MAX_SIZE; QDF, jehož bajty 11 až 15 hlavičky nejsou
 * QD_QDF_RESERVED_BYTE), použije se místo toho nový naformátovaný obraz
 * stejného formátu se standardní délkou a hlavičkou (jako mzdsk_qd_create()
 * bez `blank`): MZQ se zkrátí na QD_MZQ_FORMATTED_SIZE, QDF dostane rezervu
 * hlavičky 5 x 0FFh. **Potvrzení Formatu v CLI i GUI musí v těchto případech
 * říct, že se změní délka souboru nebo bajty rezervy hlavičky.**
 *
 * Ověření: výsledek je čistý a bez souborů.
 *
 * @param doc Dokument s daty.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`
 *         (dokument bez dat: QD_ERROR_ARG; obraz neznámého formátu:
 *         QD_ERROR_FORMAT; NULL `doc`: `lib_err` se nemění).
 * @post Při MZDSK_QD_OK je `revision` o 1 vyšší; při chybě jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_format ( st_MZDSK_QD_DOC *doc );


/**
 * @brief Nahradí obsah dokumentu novým obrazem (nový disk).
 *
 * Naformátovaný: QDF qd_qdf_new_formatted() (QD_QDF_FILE_SIZE B), MZQ
 * qd_mzq_new_formatted() (QD_MZQ_FORMATTED_SIZE B); ověření: čistý a bez
 * souborů. Nenaformátovaný (`blank`): QDF qd_qdf_new_blank() (hlavička
 * a stopa nul), MZQ qd_mzq_new_blank() s délkou QD_MZQ_FORMATTED_SIZE
 * (Format z něj pak udělá obraz shodný s naformátovaným novým MZQ);
 * ověření: stopa jsou samé nuly, bez souborů a obraz čistý **není**
 * (nález MZDSK_QD_F_NO_COUNT), jediná úprava, která na něm projde, je Format.
 *
 * @param doc Dokument: vynulovaný, nebo s obrazem (ten se při úspěchu nahradí).
 * @param format QD_FORMAT_QDF nebo QD_FORMAT_MZQ.
 * @param blank true = nenaformátovaný obraz.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`
 *         (jiný formát: QD_ERROR_ARG; QD_ERROR_ALLOC; NULL `doc`: bez `lib_err`).
 * @post Při MZDSK_QD_OK platí invarianty st_MZDSK_QD_DOC; `revision` je 0,
 *       když dokument předtím data neměl, jinak o 1 vyšší. Při chybě zůstane
 *       původní obsah (`lib_err` se mění jen při MZDSK_QD_ERR_LIB).
 */
extern en_MZDSK_QD_RES mzdsk_qd_create ( st_MZDSK_QD_DOC *doc, en_QD_FORMAT format, bool blank );


/* ------------------------------------------------------------------------
 * Změna pořadí, Replace a Compact (mzdsk_qd_rebuild.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Změní pořadí souborů na disku (RB1).
 *
 * Přepíše konec disku od prvního přesunutého souboru: soubory se smažou
 * a přidají v novém pořadí s celou původní 64 B hlavičkou a kanonickými
 * mezerami. Víc souborů stejného jména nevadí, pořadí jména nemění.
 *
 * Ověření: obraz čistý, hlavičky (64 B) i těla bajtově stejné v novém
 * pořadí, a před prvním přesunutým souborem se mimo blok s počtem žádný
 * bajt nezměnil.
 *
 * @param doc Dokument; musí být čistý.
 * @param order Permutace: `order[i]` = dosavadní pořadí souboru, který má být
 *              na pozici i. Smí být NULL jen při `n` 0.
 * @param n Počet položek; musí se rovnat počtu souborů.
 * @return MZDSK_QD_OK (u identické permutace beze změny bajtů i revize);
 *         MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_INDEX (jiné `n`, NULL, index
 *         mimo rozsah nebo opakovaný); MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB
 *         s `lib_err` (QD_ERROR_NO_SPACE: soubory se s kanonickými mezerami
 *         nevejdou, u QDF s kratšími mezerami, než jaké píše zapisovač).
 * @post Při MZDSK_QD_OK s jinou než identickou permutací je `revision` o 1
 *       vyšší; jinak jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_reorder ( st_MZDSK_QD_DOC *doc, const uint32_t *order, uint32_t n );


/**
 * @brief Nahradí obsah souboru, jméno a pozice zůstanou (Replace, RB1).
 *
 * Hlavička (64 B včetně bajtů 12h a 13h a komentáře) se vezme z `hdr`, jen
 * pole jména (17 B) zůstane z nahrazovaného souboru.
 *
 * - Stejná délka těla: data obou bloků a jejich CRC (QDF) se přepíšou na
 *   místě; žádný jiný bajt se nezmění, ani nekanonické mezery.
 * - Jiná délka: přepis konce disku od nahrazovaného souboru jako
 *   u mzdsk_qd_reorder().
 *
 * Ověření: obraz čistý, stejný počet souborů, ostatní soubory bajtově
 * stejné, nahrazený soubor má očekávanou hlavičku i tělo a mimo uvedené
 * oblasti (a blok s počtem při přepisu konce) se žádný bajt nezměnil.
 *
 * @param doc Dokument; musí být čistý.
 * @param index Pořadí souboru od 0.
 * @param hdr Nová hlavička; `fsize` musí být rovno `len`, `fname` se nepoužije.
 * @param body Nové tělo; smí být NULL jen při `len` 0. Nesmí ukazovat do dokumentu.
 * @param len Délka těla.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_INDEX;
 *         MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err` (QD_ERROR_ARG:
 *         NULL `hdr` nebo `body`, nesouhlas `fsize`; QD_ERROR_NO_SPACE:
 *         nevejde se do stopy QDF nebo do QD_MZQ_MAX_SIZE; QD_ERROR_ALLOC).
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_replace_entry ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr,
                                                const uint8_t *body, uint32_t len );


/**
 * @brief Nahradí obsah souboru souborem MZF, jméno a pozice zůstanou (Replace).
 *
 * Hlavička se převede qd_file_header_from_mzf() jako u mzdsk_qd_put_mzf()
 * (bajty 12h a 13h nulové, komentář = prvních 38 B), dál jako
 * mzdsk_qd_replace_entry(). Jméno z MZF se nepoužije.
 *
 * @param doc Dokument; musí být čistý.
 * @param index Pořadí souboru od 0.
 * @param mzf Soubor MZF; `body_size` musí být aspoň `fsize`.
 * @param conv Převod typu (QD_CONV_PLAIN, QD_CONV_ROM_TYPES).
 * @return Jako mzdsk_qd_replace_entry(); NULL `mzf` nebo krátké tělo =
 *         MZDSK_QD_ERR_LIB s `lib_err` QD_ERROR_ARG.
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_replace_mzf ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_MZF *mzf, en_QD_CONV conv );


/**
 * @brief Překážka Compact (mzdsk_qd_compact_check()).
 *
 * Pořadí rozhodování je NO_COUNT, COUNT_INVALID, TRUNCATED, BLOCKS_MISSING,
 * BAD_TAIL, PROTECTED (první platný stav), ne pořadí hodnot.
 */
typedef enum en_MZDSK_QD_COMPACT_STATE {
    MZDSK_QD_COMPACT_OK = 0,            /**< Compact jde provést */
    MZDSK_QD_COMPACT_NO_COUNT,          /**< stopa nezačíná blokem s počtem */
    MZDSK_QD_COMPACT_COUNT_INVALID,     /**< počet bloků je lichý nebo větší než QD_COUNT_MAX */
    MZDSK_QD_COMPACT_BLOCKS_MISSING,    /**< bloků je méně, než udává počet */
    MZDSK_QD_COMPACT_TRUNCATED,         /**< blok v rozsahu počtu přesahuje konec stopy */
    MZDSK_QD_COMPACT_BAD_TAIL,          /**< blok s počtem nebo blok v rozsahu počtu má vadný konec */
    MZDSK_QD_COMPACT_PROTECTED,         /**< za rozsahem počtu jsou chráněné bloky: jen mzdsk_qd_compact_to() s `keep_protected` */
} en_MZDSK_QD_COMPACT_STATE;


/**
 * @brief Zpráva o Compact.
 *
 * Invariant: `kept_protected` 0 znamená oba offsety chráněného bloku 0.
 * Při chybě je vynulovaná kromě `lib_err`.
 */
typedef struct st_MZDSK_QD_COMPACT {
    uint32_t dropped_outside;       /**< zahozené nenulové bajty mimo bloky rozboru (v mezerách a za posledním blokem), i 16h, zbytky vzoru a data, která rozbor za blok neuznal (qd_layout_stray_bytes()); 16h hned za koncem rozpoznaného bloku k nim nepatří */
    uint32_t dropped_blocks;        /**< zahozené bloky za rozsahem počtu: vzor po formátování a bloky s vadným koncem */
    uint32_t kept_protected;        /**< zachované chráněné bloky (přesunuté na konec bez mezer) */
    uint32_t old_size;              /**< délka obrazu před Compact (celý soubor) */
    uint32_t new_size;              /**< délka obrazu po Compact */
    uint32_t protected_old_offset;  /**< začátek prvního chráněného bloku (synchronizace) v původním souboru obrazu, bez něj 0 */
    uint32_t protected_new_offset;  /**< začátek téhož bloku v novém souboru obrazu, bez něj 0 */
    en_QD_ERROR lib_err;            /**< chyba knihovny qd při návratu MZDSK_QD_ERR_LIB, jinak QD_OK */
} st_MZDSK_QD_COMPACT;


/**
 * @brief Zjistí, zda jde obraz zkompaktnit, a jmenuje první překážku (RB3).
 *
 * Bloky za rozsahem počtu s vadným koncem (i useknutý poslední blok) nejsou
 * překážka, Compact je zahodí; samy ale dělají obraz nečistým, takže na
 * místě (mzdsk_qd_compact()) projde jen čistý obraz.
 *
 * @param doc Dokument; NULL nebo dokument bez výpisu = NO_COUNT.
 * @param block Výstup (smí být NULL): číslo prvního bloku v rozboru, který
 *              stav způsobil, u BAD_TAIL a PROTECTED; jinak UINT32_MAX.
 * @return Stav.
 */
extern en_MZDSK_QD_COMPACT_STATE mzdsk_qd_compact_check ( const st_MZDSK_QD_DOC *doc, uint32_t *block );


/**
 * @brief Anglický popis stavu Compact (msgid pro GUI, text pro CLI).
 * @param st Stav.
 * @return Statický řetězec, nikdy NULL; neplatný stav dá "Unknown state".
 */
extern const char* mzdsk_qd_compact_state_string ( en_MZDSK_QD_COMPACT_STATE st );


/**
 * @brief Compact čistého obrazu na místě: soubory s kanonickými mezerami hned za sebou.
 *
 * Zahodí zbytky vzoru po formátování a obsah mezer; počty jsou ve zprávě.
 * Ověření: obraz čistý a soubory bajtově stejné ve stejném pořadí.
 *
 * @param doc Dokument; musí být čistý.
 * @param rep Zpráva (smí být NULL).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_VERIFY;
 *         MZDSK_QD_ERR_LIB s `lib_err` dokumentu i zprávy (QD_ERROR_NO_SPACE:
 *         soubory se s kanonickými mezerami do QDF nevejdou); při NULL `doc`
 *         MZDSK_QD_ERR_LIB bez `lib_err`.
 * @post Jako u mzdsk_qd_put_mzf(); `revision` se zvýší i tehdy, když už
 *       obraz kompaktní byl.
 */
extern en_MZDSK_QD_RES mzdsk_qd_compact ( st_MZDSK_QD_DOC *doc, st_MZDSK_QD_COMPACT *rep );


/**
 * @brief Compact do nového obrazu, i z obrazu s nálezy (RB3).
 *
 * Zdroj nemusí být čistý, ale musí mít stav MZDSK_QD_COMPACT_OK nebo
 * MZDSK_QD_COMPACT_PROTECTED se souhlasem `keep_protected`. Bloky v rozsahu
 * počtu a chráněné bloky se přenesou bajt po bajtu (značka, příznak, délka,
 * data, konec) a výsledek se proti zdroji znovu rozebere a porovná. Neznámé
 * bajty mimo bloky a vadné bloky za počtem se zahodí a spočítají.
 *
 * @param doc Zdroj s daty; nemění se (ani `lib_err`).
 * @param keep_protected true = chráněné bloky přesunout na konec, false =
 *                       obraz s nimi odmítnout.
 * @param out Výstup: nový obraz stejného formátu, vlastní ho volající
 *            a uvolní qd_image_free(); na začátku se vynuluje (dřívější obsah
 *            se neuvolní) a při chybě zůstane vynulovaný.
 * @param rep Zpráva (smí být NULL).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_ENTRY_DAMAGED (stav BAD_TAIL);
 *         MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `rep->lib_err`:
 *         QD_ERROR_NO_COUNT, QD_ERROR_DAMAGED (COUNT_INVALID, TRUNCATED,
 *         BLOCKS_MISSING), QD_ERROR_PROTECTED (chráněné bloky bez
 *         `keep_protected`), QD_ERROR_ARG (NULL `doc` nebo `out`),
 *         QD_ERROR_NO_SPACE, QD_ERROR_ALLOC. Která překážka to je, řekne
 *         mzdsk_qd_compact_check().
 */
extern en_MZDSK_QD_RES mzdsk_qd_compact_to ( const st_MZDSK_QD_DOC *doc, bool keep_protected, st_QD_IMAGE *out,
                                             st_MZDSK_QD_COMPACT *rep );


/* ------------------------------------------------------------------------
 * Recover (mzdsk_qd_recover.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Soubor nalezený záchranným rozborem: hlavička a tělo, oba bloky celé a s platným koncem.
 *
 * Offsety jsou ve stopě (u QDF bez 16 B hlavičky obrazu): `sync_offset` je začátek
 * bloku, `header_offset` a `body_offset` jsou značky bloků.
 */
typedef struct st_MZDSK_QD_CANDIDATE {
    uint32_t sync_offset;           /**< začátek bloku hlavičky ve stopě (první bajt synchronizace 16h); jen pro výpis, sestavení ho nečte */
    uint32_t header_offset;         /**< značka bloku hlavičky ve stopě */
    uint32_t body_offset;           /**< značka bloku těla ve stopě */
    st_QD_FILE_HEADER hdr;          /**< hlavička souboru (64 B) */
    bool in_count;                  /**< oba bloky leží v rozsahu počtu běžného rozboru */
    bool resynced;                  /**< běžný rozbor soubor na těchto polohách nemá, našlo ho hledání (může ležet i v datech jiného, poškozeného souboru) */
} st_MZDSK_QD_CANDIDATE;


/**
 * @brief Proč blok běžného rozboru (nebo hlavička mimo něj) není v žádném nalezeném souboru.
 *
 * Stav konce má přednost: TRUNCATED, BAD_TAIL, pak důvody párování.
 */
typedef enum en_MZDSK_QD_SKIP {
    MZDSK_QD_SKIP_BAD_TAIL = 0,     /**< konec bloku nesouhlasí (CRC, v MZQ text `CRC`) */
    MZDSK_QD_SKIP_NO_BODY,          /**< hlavička bez použitelného těla */
    MZDSK_QD_SKIP_NO_HEADER,        /**< tělo bez použitelné hlavičky */
    MZDSK_QD_SKIP_SIZE_MISMATCH,    /**< hlavička nebo tělo dvojice, jejíž délky nesouhlasí */
    MZDSK_QD_SKIP_TRUNCATED,        /**< blok přesahuje konec stopy */
    MZDSK_QD_SKIP_HIDDEN_HEADER,    /**< čitelná hlavička souboru, která není blokem běžného rozboru (leží v datech jiného bloku nebo v mezeře) */
    MZDSK_QD_SKIP_OTHER,            /**< jiný blok (neznámý příznak, chráněný nebo surový blok) */
} en_MZDSK_QD_SKIP;


/**
 * @brief Zda se ví, kterému souboru přeskočený blok patřil (jen z bajtů, které jdou ověřit).
 */
typedef enum en_MZDSK_QD_LOST {
    MZDSK_QD_LOST_NONE = 0,         /**< nejde říct: blok není hlavička ani tělo, hlavička má vadný konec, nebo tělo čitelnou přeskočenou hlavičku před sebou nemá */
    MZDSK_QD_LOST_KNOWN,            /**< `fname` je jméno souboru: hlavička s platným koncem, nebo tělo hned za ní s délkou podle ní */
    MZDSK_QD_LOST_UNCERTAIN,        /**< tělo hned za přeskočenou čitelnou hlavičkou, ale s jinou délkou: patřit jí nemusí */
    MZDSK_QD_LOST_REPEATED,         /**< hlavička je bajtově shodná s hlavičkou nalezeného souboru `same_as`, nebo (`same_as` 0) s dřívější hlavičkou ztraceného souboru, anebo jde o tělo hned za takovou hlavičkou s délkou podle ní: další ztracený soubor to být nemusí; `fname` platí */
} en_MZDSK_QD_LOST;


/** @brief Číslo bloku řádku MZDSK_QD_SKIP_HIDDEN_HEADER, který blokem běžného rozboru není. */
#define MZDSK_QD_BLOCK_NONE UINT32_MAX


/**
 * @brief Přeskočený blok: kde leží, proč ho Recover neobnoví a kterému souboru patřil.
 *
 * `offset` a `size` vymezují celý blok v souboru obrazu od synchronizace po
 * jeho konec (bez 16h za ním), u useknutého bloku po konec stopy. U bloku
 * s vadnou délkou smí rozsah překrývat nalezené soubory i jiné řádky.
 *
 * `unsure` rozhoduje o souhrnu: true = nejde říct, zda se s blokem ztratil
 * soubor, který v `n_lost` není. False mají řádky ztracených souborů
 * (KNOWN) a blok počtu s vadným koncem, za kterým je až k další
 * synchronizaci prázdno. Hlavička KNOWN, která leží v datech patřících délkou
 * jiné vypsané hlavičce, má true: je to nejspíš obsah toho souboru.
 *
 * Invarianty: `fname` platí jen s `lost` KNOWN a REPEATED, jinak jsou v něm
 * nuly; `same_as` je nenulové jen s REPEATED; `block` je
 * MZDSK_QD_BLOCK_NONE právě s důvodem HIDDEN_HEADER.
 */
typedef struct st_MZDSK_QD_SKIPPED {
    uint32_t block;                 /**< číslo bloku v běžném rozboru (od 0), nebo MZDSK_QD_BLOCK_NONE */
    uint32_t offset;                /**< začátek bloku v souboru obrazu */
    uint32_t size;                  /**< délka bloku v bajtech */
    en_QD_TAIL tail;                /**< stav konce bloku */
    en_MZDSK_QD_SKIP reason;        /**< důvod */
    en_MZDSK_QD_LOST lost;          /**< zda se ví, kterému souboru blok patřil */
    uint8_t fname[MZDSK_QD_NAME_SIZE];  /**< jméno toho souboru v Sharp MZ ASCII (do 0Dh) */
    uint32_t same_as;               /**< pořadí (od 1) prvního nalezeného souboru se stejnou hlavičkou, 0 = žádný ji nemá */
    bool unsure;                    /**< s blokem se mohl ztratit soubor, o kterém nejde nic říct */
} st_MZDSK_QD_SKIPPED;


/**
 * @brief Výsledek záchranného rozboru.
 *
 * Vlastnictví: obě pole alokuje mzdsk_qd_recover_scan(), uvolní
 * mzdsk_qd_recover_free(). Invariant: prázdný seznam má ukazatel NULL; oba
 * seznamy jsou seřazené podle polohy ve stopě.
 *
 * Ztráty jsou čtyři údaje. `n_lost` jsou soubory, které prokazatelně zachránit
 * nejdou: čitelné hlavičky, ke kterým se tělo nenašlo, i když leží uvnitř
 * jiného bloku (hlavička a tělo téhož souboru jsou dva řádky, ale jeden
 * soubor). `n_unsure` jsou řádky, o kterých nejde říct, zda se s nimi další
 * soubor ztratil. Soubor, po kterém žádný řádek nezůstal, prozradí `n_missing`
 * (nález MZDSK_QD_F_MISSING_BLOCKS, jen když má blok počtu platný konec
 * a počet je nejvýš QD_COUNT_MAX) nebo `n_unknown` (neznámé bajty podle
 * mzdsk_qd_unknown_mask() mimo nalezené soubory a hlavičky v `skip`).
 *
 * Je-li kterýkoli ze tří posledních nenulový, je `n_lost` jen dolní mez; že
 * se neztratil žádný soubor, se smí tvrdit, jen když jsou nulové všechny
 * čtyři. Ani pak to není záruka: po ztrátě nemusí na stopě zůstat nic
 * (vynulovaný soubor a zároveň snížený nebo poškozený počet).
 */
typedef struct st_MZDSK_QD_RECOVER {
    st_MZDSK_QD_CANDIDATE *cand;    /**< nalezené soubory */
    uint32_t n_cand;                /**< jejich počet */
    st_MZDSK_QD_SKIPPED *skip;      /**< přeskočené bloky */
    uint32_t n_skip;                /**< jejich počet */
    uint32_t n_lost;                /**< soubory, které zachránit nejdou: řádky čitelných hlaviček se stavem KNOWN bez `unsure` */
    uint32_t n_unsure;              /**< řádky s `unsure` */
    uint32_t n_missing;             /**< bloky, které podle platného počtu na stopě chybějí (0 = žádný, nebo počet neplatí) */
    uint32_t n_unknown;             /**< neznámé bajty mimo bloky, nalezené soubory i vypsané hlavičky */
} st_MZDSK_QD_RECOVER;


/**
 * @brief Najde v obrazu soubory i při porušeném počtu nebo délkách bloků (RB4).
 *
 * Za každou synchronizací (aspoň dva bajty 16h) zkusí hlavičku souboru:
 * příznak 00h, délka 64 a platný konec. Další synchronizace s blokem musí
 * uvést tělo: příznak 05h, délka podle hlavičky a platný konec. Pak pokračuje
 * za tělem, jinak hned za zkoušenou značkou, takže vadná délka neschová
 * soubory za ní. Hodnota značky nerozhoduje a blok s počtem se nehledá.
 *
 * Šum, který hned za výplní 16h za koncem hlavičky začíná bajtem 0A5h, se od
 * poškozeného bloku odlišit nedá: hledání těla na něm skončí, soubor mezi
 * kandidáty chybí, i když ho běžný rozbor má celý, a jeho hlavička je
 * v `skip` (MZDSK_QD_SKIP_NO_BODY).
 *
 * Nic se nezahazuje tiše: každý blok běžného rozboru (qd_image_scan()),
 * jehož značka neleží v žádném nalezeném souboru, je v `skip`, kromě bloku
 * s počtem s platným koncem a vzoru po formátování. Je tam i každá jiná
 * čitelná hlavička mimo nalezené soubory; jejich těla se neprohledávají. Soubory stejného jména
 * jsou v seznamu všechny.
 *
 * @param doc Dokument s daty (nemusí být čistý ani mít výpis); nemění se.
 * @param rec Výstup; na začátku se vynuluje (dřívější obsah se neuvolní).
 * @return MZDSK_QD_OK, i když se nic nenašlo (`n_cand` 0) nebo obraz nemá
 *         stopu; MZDSK_QD_ERR_LIB (NULL argument, dokument bez dat,
 *         nedostatek paměti; `rec` je pak prázdný).
 */
extern en_MZDSK_QD_RES mzdsk_qd_recover_scan ( const st_MZDSK_QD_DOC *doc, st_MZDSK_QD_RECOVER *rec );


/**
 * @brief Uvolní výsledek záchranného rozboru a vynuluje ho.
 * @param rec Výsledek; vynulovaný nebo NULL je bez účinku.
 */
extern void mzdsk_qd_recover_free ( st_MZDSK_QD_RECOVER *rec );


/**
 * @brief Anglický popis důvodu, proč Recover blok přeskočil (msgid pro GUI, text pro CLI).
 * @param reason Důvod.
 * @return Statický řetězec, nikdy NULL; neplatný důvod dá text MZDSK_QD_SKIP_OTHER.
 */
extern const char* mzdsk_qd_skip_string ( en_MZDSK_QD_SKIP reason );


/**
 * @brief Sestaví z vybraných nalezených souborů nový čistý obraz.
 *
 * Nový naformátovaný obraz a soubory v pořadí `pick` s celou 64 B hlavičkou;
 * stejná jména se zachovají. Výsledek se znovu rozebere: musí být čistý
 * a mít právě vybrané soubory bajtově stejné jako zdroj.
 *
 * @param doc Dokument, ze kterého `pick` vznikl; nemění se.
 * @param pick Vybrané soubory v požadovaném pořadí (kopie položek `cand`).
 * @param n Počet.
 * @param format Formát výsledku: QD_FORMAT_MZQ nebo QD_FORMAT_QDF.
 * @param out Výstup: nový obraz, vlastní ho volající a uvolní qd_image_free();
 *            na začátku se vynuluje (dřívější obsah se neuvolní) a při chybě
 *            zůstane vynulovaný.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NO_BLOCKS (nic vybraného);
 *         MZDSK_QD_ERR_INDEX (položka `pick` obrazu dokumentu neodpovídá);
 *         MZDSK_QD_ERR_LIMIT (soubory se do formátu s kanonickými mezerami
 *         nevejdou, nebo jich je víc než QD_DIR_FILES_MAX); MZDSK_QD_ERR_VERIFY;
 *         MZDSK_QD_ERR_LIB (NULL `doc` nebo `out`, dokument bez dat, jiný
 *         formát, nedostatek paměti).
 */
extern en_MZDSK_QD_RES mzdsk_qd_recover_build ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_CANDIDATE *pick, uint32_t n,
                                                en_QD_FORMAT format, st_QD_IMAGE *out );


/* ------------------------------------------------------------------------
 * MZT a Put surových dat (mzdsk_qd_xchg.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Záznamy souboru MZT, které se přenášejí (mzdsk_qd_mzt_parse()).
 *
 * Vlastnictví: `offset` alokuje mzdsk_qd_mzt_parse(), uvolní
 * mzdsk_qd_mzt_free(). Invariant: po úspěchu je `n` aspoň 1 a na každém
 * offsetu leží v datech celá hlavička MZF (128 B) i celé tělo.
 */
typedef struct st_MZDSK_QD_MZT {
    uint32_t n;                     /**< počet přenášených záznamů MZF */
    uint32_t *offset;               /**< jejich offsety v datech, vzestupně */
    uint32_t skipped_speed;         /**< přeskočené hlavičky rychlosti CMTSPEED */
} st_MZDSK_QD_MZT;


/**
 * @brief Rozdělí data souboru MZT na záznamy MZF (RB5).
 *
 * MZT = záznamy MZF za sebou (128 B hlavičky a `fsize` bajtů těla). Platný je
 * jen tehdy, když jde celý rozdělit beze zbytku; výplň za posledním záznamem
 * (soubory přenášené přes CP/M bývají doplněné na násobek 128 B) ho
 * zneplatní, i když je dlouhá násobek 128 B: záznam, jehož celá hlavička jsou
 * nuly, není soubor a odmítne se celé MZT. Záznam rychlosti UniCMT (typ 00h,
 * jméno `CMTSPEED` a 0Dh, `fsize` 0) se přeskočí a spočítá, jiný záznam
 * s `fsize` 0 se přenáší. Jiná pole hlavičky se nekontrolují.
 *
 * @param data Data (smí být NULL jen při `size` 0).
 * @param size Délka.
 * @param mzt Výstup; na začátku se vynuluje (dřívější obsah se neuvolní),
 *            při chybě zůstane vynulovaný.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_FORMAT (zbytek nebo useknutý záznam,
 *         hlavička ze samých nul, prázdná data, žádný přenášený záznam);
 *         MZDSK_QD_ERR_LIB (NULL argument, nedostatek paměti).
 */
extern en_MZDSK_QD_RES mzdsk_qd_mzt_parse ( const uint8_t *data, uint32_t size, st_MZDSK_QD_MZT *mzt );


/**
 * @brief Uvolní záznamy MZT a strukturu vynuluje.
 * @param mzt Záznamy; vynulované nebo NULL je bez účinku.
 */
extern void mzdsk_qd_mzt_free ( st_MZDSK_QD_MZT *mzt );


/** @brief Co udělat se záznamem MZT při importu (mzdsk_qd_put_mzt()). Bez kolize jména přidají první tři soubor stejně. */
typedef enum en_MZDSK_QD_ITEM {
    MZDSK_QD_ITEM_PUT = 0,          /**< přidat; kolize jména = MZDSK_QD_ERR_EXISTS */
    MZDSK_QD_ITEM_RENAME,           /**< při kolizi přidat pod jménem z mzdsk_qd_name_auto_rename() */
    MZDSK_QD_ITEM_REPLACE,          /**< při kolizi nahradit obsah souboru stejného jména na jeho místě */
    MZDSK_QD_ITEM_SKIP,             /**< vynechat, i když jméno nekoliduje */
} en_MZDSK_QD_ITEM;


/**
 * @brief Zpráva o importu MZT.
 *
 * Invariant: při chybě jsou všechny počty 0 (nic se neprovedlo).
 */
typedef struct st_MZDSK_QD_MZT_REPORT {
    uint32_t added;                 /**< přidané soubory, i přejmenované */
    uint32_t replaced;              /**< nahrazené soubory */
    uint32_t skipped;               /**< záznamy vynechané akcí MZDSK_QD_ITEM_SKIP (hlavičky CMTSPEED sem nepatří) */
    uint32_t lost_comment;          /**< přidané a nahrazené soubory, které přišly o nenulový komentář MZF za 38. bajtem */
    uint32_t failed_record;         /**< záznam, na kterém import skončil (od 0, pořadí jako v st_MZDSK_QD_MZT), jinak UINT32_MAX */
} st_MZDSK_QD_MZT_REPORT;


/**
 * @brief Přidá soubory z MZT jako jednu úpravu: vše, nebo nic (RB5).
 *
 * Nejdřív se rozdělí celý vstup (mzdsk_qd_mzt_parse()), pak se záznamy
 * v pořadí provedou nad kopií dokumentu (mzdsk_qd_put_mzf(),
 * mzdsk_qd_replace_mzf(), každý krok se ověří) a kopie nahradí dokument až po
 * úspěchu všech. Kolize jména se posuzuje proti stavu po předchozích
 * záznamech. Bajt 11h hlavičky (konec jména) se zapíše jako 0Dh, stejně jako
 * u MZF načteného mzf_load().
 *
 * @param doc Dokument; musí být čistý.
 * @param data Obsah souboru MZT; nemění se a nesmí ukazovat do dokumentu.
 * @param size Délka.
 * @param conv Převod typu (QD_CONV_PLAIN, QD_CONV_ROM_TYPES).
 * @param act Akce pro každý přenášený záznam, tolik položek, kolik dá
 *            mzdsk_qd_mzt_parse() nad týmiž daty; NULL = samé MZDSK_QD_ITEM_PUT.
 * @param rep Zpráva (smí být NULL).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_FORMAT;
 *         MZDSK_QD_ERR_EXISTS (kolize s akcí PUT; akce REPLACE, když soubor
 *         zapsal nebo nahradil tento import nebo když má kolidující jméno víc
 *         souborů; RENAME bez volného jména); MZDSK_QD_ERR_NAME (prázdné
 *         jméno); MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`
 *         (QD_ERROR_NO_SPACE, QD_ERROR_LIMIT, QD_ERROR_ALLOC, QD_ERROR_ARG:
 *         NULL `data` nebo neplatná akce); při NULL `doc` bez `lib_err`.
 * @post Při MZDSK_QD_OK je `revision` o 1 vyšší bez ohledu na počet záznamů;
 *       když se vynechaly všechny, dokument se nemění ani revizí. Při chybě
 *       jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_put_mzt ( st_MZDSK_QD_DOC *doc, const uint8_t *data, uint32_t size, en_QD_CONV conv,
                                          const en_MZDSK_QD_ITEM *act, st_MZDSK_QD_MZT_REPORT *rep );


/**
 * @brief Zapíše vybrané soubory do jednoho souboru MZT (RB5).
 *
 * Soubory jdou za sebou v pořadí disku (na pořadí `indexes` nezáleží), každý
 * jako MZF z mzdsk_qd_get_mzf(). Zápis jde přes mzdsk_qd_fs_write_replace()
 * jako u mzdsk_qd_get_to_file(): existující cíl zůstane až do úspěchu beze
 * změny.
 *
 * Soubor typu 00h jménem `CMTSPEED` s délkou 0 je v MZT k nerozeznání od
 * hlavičky rychlosti UniCMT: zapíše se, ale import (mzdsk_qd_mzt_parse()) ho
 * přeskočí.
 *
 * @param doc Dokument s platným výpisem (i obraz s nálezy, jen čtení).
 * @param indexes Pořadí souborů od 0, každý jen jednou.
 * @param n Počet (aspoň 1).
 * @param path_utf8 Cíl v UTF-8; existující soubor se nahradí (o přepsání
 *                  rozhoduje volající předem, stejně jako o cíli rovném obrazu).
 * @param lost_extra Výstup (smí být NULL): počet zapsaných souborů
 *                   s nenulovým bajtem 12h nebo 13h hlavičky, který MZF
 *                   nepřenese; při chybě 0.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX (NULL `indexes`, `n` 0, index mimo
 *         výpis nebo opakovaný); MZDSK_QD_ERR_ENTRY_DAMAGED (vybraný soubor
 *         je poškozený); MZDSK_QD_ERR_IO s errno (NULL nebo prázdná cesta
 *         EINVAL); MZDSK_QD_ERR_LIB (NULL `doc`, nedostatek paměti).
 * @post Při chybě se cíl nezmění ani nevznikne. `doc` beze změny (ani `lib_err`).
 */
extern en_MZDSK_QD_RES mzdsk_qd_export_mzt ( const st_MZDSK_QD_DOC *doc, const uint32_t *indexes, uint32_t n,
                                             const char *path_utf8, uint32_t *lost_extra );


/**
 * @brief Přidá soubor ze surových dat s hlavičkou podle zadání (RB6).
 *
 * Bajty 12h a 13h a komentář hlavičky budou nulové, `fsize` = `len`. Dál jako
 * mzdsk_qd_put_entry().
 *
 * @param doc Dokument; musí být čistý.
 * @param name Jméno, MZDSK_QD_NAME_SIZE bajtů (aspoň jeden znak před 0Dh).
 * @param type Typ souboru (jakákoli hodnota).
 * @param start Adresa uložení.
 * @param exec Adresa spuštění.
 * @param data Tělo; smí být NULL jen při `len` 0.
 * @param len Délka těla, nejvýš 65 535 B.
 * @return Jako mzdsk_qd_put_entry(), navíc MZDSK_QD_ERR_LIMIT (delší tělo)
 *         a MZDSK_QD_ERR_NAME i pro NULL `name` a jméno bez 0Dh.
 * @post Jako u mzdsk_qd_put_mzf().
 */
extern en_MZDSK_QD_RES mzdsk_qd_put_raw ( st_MZDSK_QD_DOC *doc, const uint8_t name[17], uint8_t type, uint16_t start,
                                          uint16_t exec, const uint8_t *data, uint32_t len );


/* ------------------------------------------------------------------------
 * Expertní zásahy do nového obrazu (mzdsk_qd_expert.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Přepíše v kopii obrazu zadané bajty (RB7).
 *
 * Zdroj nemusí být čistý a výsledek také ne: obsah se nekontroluje, jen že
 * má délku zdroje a liší se od něj nejvýš v zadaném úseku. Přepsat jde
 * i 16 B hlavička QDF; `out->format` zůstává podle zdroje, i když by se
 * soubor s porušenou hlavičkou znovu jako QDF nenačetl.
 *
 * @param doc Zdroj s daty; nemění se (ani `lib_err`).
 * @param file_off Offset v souboru obrazu (u QDF včetně 16 B hlavičky).
 * @param bytes Nové bajty.
 * @param n Jejich počet (aspoň 1); celý úsek musí ležet v obrazu.
 * @param out Výstup: nový obraz stejného formátu a délky, vlastní ho volající
 *            a uvolní qd_image_free(); na začátku se vynuluje (dřívější obsah
 *            se neuvolní) a při chybě zůstane vynulovaný.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX (`n` 0 nebo úsek přesahuje obraz);
 *         MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB (NULL argument, nedostatek
 *         paměti).
 */
extern en_MZDSK_QD_RES mzdsk_qd_patch ( const st_MZDSK_QD_DOC *doc, uint32_t file_off, const uint8_t *bytes,
                                        uint32_t n, st_QD_IMAGE *out );


/**
 * @brief Přepočítá v kopii obrazu QDF CRC jednoho bloku (RB7).
 *
 * CRC je qd_crc16() od značky bloku včetně po poslední bajt dat, tedy
 * u bloku počtu ze značky a hodnoty, u ostatních i z příznaku a délky; leží
 * hned za daty, nižší bajt napřed (stejně ho zapisuje qd_qdf_put_block()).
 * Změní se nejvýš tyto 2 B. Blok, jehož CRC sedí, dá shodnou kopii
 * a `stored` == `computed`.
 *
 * Meze bloku jsou z rozboru dokumentu. Má-li blok vadnou délku, spočítá se
 * CRC přes tuto vadnou délku a přepíše bajty za ní.
 *
 * @param doc Zdroj; nemění se (ani `lib_err`) a nemusí být čistý.
 * @param block Číslo bloku v rozboru (od 0, 0 = blok počtu); konec bloku musí
 *              celý ležet ve stopě (QD_TAIL_CRC_OK nebo QD_TAIL_CRC_BAD).
 * @param out Výstup, jako u mzdsk_qd_patch().
 * @param stored Výstup (smí být NULL): CRC uložené ve zdroji; při chybě 0.
 * @param computed Výstup (smí být NULL): spočítané CRC zapsané do `out`; při chybě 0.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_UNSUPPORTED (MZQ, místo CRC má text
 *         `CRC`); MZDSK_QD_ERR_INDEX (blok není v rozboru, jeho konec leží za
 *         stopou, nebo je to blok 0 a není to blok počtu, viz
 *         mzdsk_qd_set_count()); MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB (NULL `doc`
 *         nebo `out`, nedostatek paměti).
 */
extern en_MZDSK_QD_RES mzdsk_qd_fix_crc ( const st_MZDSK_QD_DOC *doc, uint32_t block, st_QD_IMAGE *out,
                                          uint16_t *stored, uint16_t *computed );


/**
 * @brief Co změna počtu bloků udělala s rozsahem počtu (mzdsk_qd_set_count()).
 *
 * Rozsahy jsou čísla bloků v rozboru zdroje (od 0, blok počtu je 0, první
 * blok souboru 1), obě meze včetně. Invarianty: prázdný rozsah má obě meze
 * 0; neprázdný je nejvýš jeden; uvedené bloky na stopě vždy jsou. Byl-li
 * starý počet větší než počet bloků na stopě, chybějící bloky se do
 * `removed_*` nepočítají.
 */
typedef struct st_MZDSK_QD_COUNT_FIX {
    uint8_t old_count;              /**< hodnota počtu ve zdroji (i neplatná) */
    uint8_t new_count;              /**< nová hodnota */
    uint32_t added_from;            /**< první blok, který do rozsahu počtu přibyl */
    uint32_t added_to;              /**< poslední blok, který do rozsahu počtu přibyl */
    uint32_t removed_from;          /**< první blok, který z rozsahu počtu vypadl */
    uint32_t removed_to;            /**< poslední blok, který z rozsahu počtu vypadl */
} st_MZDSK_QD_COUNT_FIX;


/**
 * @brief Změní v kopii obrazu hodnotu bloku počtu (RB7).
 *
 * Mění se hodnota a u QDF i CRC bloku počtu, takže jeho konec ve výsledku
 * sedí, i když ve zdroji neseděl. U MZQ se mění jen hodnota: vadný text
 * `CRC` zůstane vadný. Starý počet smí být neplatný (lichý, 0FFh, větší než
 * počet bloků). Druhy bloků se nekontrolují, výsledek nemusí být čistý:
 * bloky za menším počtem jsou v něm nález.
 *
 * Rozbor bere za blok počtu vždy první blok stopy. Je-li počet zničený, je to
 * hlavička nebo tělo souboru či vzor po formátování; první blok s vadným koncem
 * se proto přečte i jako běžný blok a když jím je, funkce ho nepřepíše
 * a vrátí MZDSK_QD_ERR_NO_BLOCKS. Odmítnout se tak smí i skutečný blok počtu
 * s vadným koncem, když má hodnotu 05h a za sebou cizí bajty, nebo když jeho
 * poškozené bajty jako délka náhodou ukážou na konec jiného bloku (u MZQ text
 * `CRC`). Naopak projít a nechat se přepsat smí tělo souboru s vadným koncem,
 * když jeho data na začátku obsahují 16h 16h (u MZQ kdekoli od druhého bajtu dat).
 *
 * @param doc Zdroj; nemění se (ani `lib_err`) a nemusí být čistý.
 * @param count Nový počet: sudý, nejvýš QD_COUNT_MAX a nejvýš tolik, kolik
 *              bloků rozbor za blokem počtu našel (včetně vzoru po
 *              formátování, vadných a useknutého posledního).
 * @param out Výstup, jako u mzdsk_qd_patch().
 * @param rep Zpráva (smí být NULL); při chybě samé nuly.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NO_BLOCKS (stopa nemá blok počtu, i když
 *         na ní soubory jsou, nebo končí dřív než on); MZDSK_QD_ERR_INDEX (nepovolený počet);
 *         MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB (NULL `doc` nebo `out`,
 *         nedostatek paměti).
 */
extern en_MZDSK_QD_RES mzdsk_qd_set_count ( const st_MZDSK_QD_DOC *doc, uint8_t count, st_QD_IMAGE *out,
                                            st_MZDSK_QD_COUNT_FIX *rep );


/* ------------------------------------------------------------------------
 * Převod a uložení (mzdsk_qd_io.c)
 * ------------------------------------------------------------------------ */


/**
 * @brief Délka, na kterou mzdsk_qd_convert() doplní nulami výsledek převodu QDF -> MZQ (82 958 B).
 *
 * Knihovna qd doporučenou hodnotu `pad_to` nemá (qd_qdf_to_mzq(): 0 = bez
 * doplnění). Zvolená je hodnota, kterou při stejném převodu (Save Copy As
 * do MZQ ze stopy QDF) používá emulátor mz800new, ze kterého knihovna qd
 * pochází: commit `7451f6222`, `qdisk.c:865`, qdisk_save_image_as() volá
 * `qd_qdf_to_mzq ( &src, QDISK_FORMAT_SIZE, ... )`, `QDISK_FORMAT_SIZE`
 * = 82 958 B (`qdisk.h:81`; ověřeno finálním review větve `quick-disk`).
 * Je to délka obrazu MZQ, který se k autorovi dostal jako "lehce
 * nafouklý"; stejnou délku mají nové obrazy MZQ v emulátoru (qd_mzq.h).
 * Je to zároveň QD_MZQ_MAX_SIZE, takže doplnění nikdy nezpůsobí nález
 * MZDSK_QD_F_SIZE_NONSTD a zbytek obrazu je nulový prostor pro další soubory. Delší výsledek převod odmítne už v knihovně
 * (QD_ERROR_NO_SPACE).
 */
#define MZDSK_QD_CONVERT_MZQ_PAD QD_MZQ_MAX_SIZE


/**
 * @brief Výsledek převodu MZQ <-> QDF (mzdsk_qd_convert()): zpráva knihovny, ztráty a potřeba souhlasu.
 *
 * Invarianty (po návratu mzdsk_qd_convert()):
 * - `needs_accept` = qd_conv_report_lossy ( &rep ) == 1, nebo je nenulové
 *   některé z `rep.dropped`, `rep.extra_dropped`, `rep.extra_bad_tails`,
 *   `rep.raw_blocks`, `unknown_dropped` (design, oddíl Výchozí volby,
 *   Convert). Rozdíl CRC, mezer a poloh bloků, který plyne z formátu,
 *   souhlas nevyžaduje; `needs_accept` false proto neznamená bajtově věrnou
 *   kopii.
 * - `unknown_dropped` počítá jen neznámé bajty zdroje mimo bloky podle R3,
 *   R-C, R-D, R-K a R-L (mzdsk_qd_unknown_bytes()); zbytky vzoru a zápisu,
 *   nuly a 16h jsou známé a ztrátou nejsou. `rep.stray_bytes` (všechny nenulové bajty mimo
 *   bloky) se proto do `needs_accept` nepočítá.
 * - `lib_err` je QD_OK, kromě návratu MZDSK_QD_ERR_LIB.
 */
typedef struct st_MZDSK_QD_CONV {
    st_QD_CONV_REPORT rep;          /**< zpráva knihovny qd (qd_qdf_to_mzq(), qd_qdf_from_mzq()); po chybě převodu neúplná */
    uint32_t unknown_dropped;       /**< neznámé bajty zdroje mimo bloky (R3, R-C, R-D, R-K, R-L), které se do výsledku nepřevedou */
    bool needs_accept;              /**< převod ztrácí data a volající ho smí provést jen se souhlasem uživatele */
    en_QD_ERROR lib_err;            /**< chyba knihovny qd při návratu MZDSK_QD_ERR_LIB, jinak QD_OK */
} st_MZDSK_QD_CONV;


/**
 * @brief Převede obraz dokumentu do druhého formátu (Convert) jako nový obraz.
 *
 * Zdroj se nikdy nemění a nemusí být čistý (Convert jde vždy, design
 * `devdocs/quick-disk/design.md`, Globální omezení plánu). Postup:
 *
 * 1. rozbor stopy zdroje (qd_image_scan()) a spočítání neznámých bajtů
 *    mimo bloky (mzdsk_qd_unknown_bytes());
 * 2. zdroj bez jediného bloku se odmítne (MZDSK_QD_ERR_NO_BLOCKS) a výstup
 *    se nesestaví (převod nesmí "úspěšně" skončit prázdným obrazem);
 * 3. QDF -> MZQ: qd_qdf_to_mzq() s doplněním na MZDSK_QD_CONVERT_MZQ_PAD;
 *    MZQ -> QDF: qd_qdf_from_mzq() (kanonické mezery, skutečné CRC-16,
 *    standardní hlavička, QD_QDF_FILE_SIZE B).
 *
 * Funkce ztrátu neodmítá: vrátí MZDSK_QD_OK s `info->needs_accept` a volající
 * (CLI bez `--accept-loss`, GUI bez souhlasu) výsledek zahodí a ohlásí
 * MZDSK_QD_ERR_LOSS. Stejně tak cíl rovný zdrojové cestě odmítá volající
 * (MZDSK_QD_ERR_SAME_PATH); funkce o cestách neví.
 *
 * Výsledek z čistého zdroje je čistý obraz (knihovna převádí všechny
 * bloky beze změny značky i těla; MZQ doplněný na QD_MZQ_MAX_SIZE nemá nález
 * délky) a nese stejné soubory ve stejném pořadí.
 *
 * @param src Zdrojový dokument s daty (formát QDF nebo MZQ).
 * @param to Cílový formát: QD_FORMAT_MZQ nebo QD_FORMAT_QDF, jiný než formát zdroje.
 * @param out Výstup: nový obraz, který vlastní volající a uvolní qd_image_free();
 *            na začátku se vynuluje (dřívější obsah se neuvolní) a při
 *            jakékoli chybě zůstane vynulovaný.
 * @param info Zpráva (smí být NULL); na začátku se vynuluje a vyplní se,
 *             nakolik je známá: `unknown_dropped` a `rep.blocks_in`,
 *             `rep.stray_bytes` po rozboru zdroje (i při NO_BLOCKS),
 *             `rep` po převodu (po chybě převodu neúplná podle knihovny),
 *             `needs_accept` vždy z toho, co je známé.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NO_BLOCKS (zdroj nemá žádný blok);
 *         MZDSK_QD_ERR_LIB s `info->lib_err`: QD_ERROR_ARG (NULL `src` nebo
 *         `out`, zdroj bez dat, `to` není MZQ ani QDF, nebo **`to` je
 *         stejný formát jako zdroj** - převod do téhož formátu není převod;
 *         CLI ho odmítne dřív), QD_ERROR_FORMAT (zdroj neznámého formátu
 *         nebo QDF bez stopy), QD_ERROR_NO_SPACE (výsledek se nevejde: MZQ nad
 *         QD_MZQ_MAX_SIZE, bloky MZQ do stopy QDF), QD_ERROR_ALLOC.
 * @post `src` beze změny (včetně `lib_err` a `revision`). Při MZDSK_QD_OK má
 *       `out->format` hodnotu `to`.
 */
extern en_MZDSK_QD_RES mzdsk_qd_convert ( const st_MZDSK_QD_DOC *src, en_QD_FORMAT to, st_QD_IMAGE *out,
                                          st_MZDSK_QD_CONV *info );


/**
 * @brief Bezpečně uloží obraz do souboru přes obnovovací kopii (Save, Save As, Save Copy As, výstup Convert).
 *
 * Postup i hlášení jsou stejné jako u generic_driver_save_memory_safe()
 * (kterou ukládá DSK, mzdsk_disc_save()): nejdřív úplná obnovovací kopie
 * vedle cíle (`<jméno>.rescue-YYYYMMDD-HHMMSS[-N].<přípona>`, vytvořená
 * výhradně, zapsaná, synchronizovaná, s ověřenou délkou; shodná dřívější
 * kopie v @p rescue se použije znovu), pak přepis cíle bez zkrácení při
 * otevření ("r+b"), synchronizace a zkrácení na délku obrazu; po úspěchu
 * se kopie smaže. Náhradní adresář kopie se nepoužívá (jako u DSK,
 * `fallback_phase` zůstává NONE).
 *
 * Cesta v UTF-8: implementace je vlastní (mzdsk_qd_io.c nad mzdsk_qd_fs_*),
 * na Windows otevírá a maže soubory širokým API (`_wfopen()`, `_wopen()`,
 * `_wremove()`), takže na kódové stránce ANSI ani na locale CRT nezáleží
 * a cesta mimo ASCII skončí správným souborem (otevřený bod R-F, finální
 * review C1). generic_driver, sdílený s emulátorem, by bez GLib otevřel
 * úzkou cestou soubor s jiným jménem a ohlásil úspěch; ten se tu proto
 * nepoužívá (z jeho hlavičky jen typy st_GENERIC_DRIVER_RESCUE a fáze).
 *
 * Testovací vložení chyby: mzdsk_qd_test_save_fault() (ne
 * generic_driver_test_save_fault(), ta tuto implementaci neovlivní).
 *
 * @param img Obraz s daty (`size` aspoň 1).
 * @param path_utf8 Cílový soubor.
 * @param flags en_GENERIC_DRIVER_SAVE_FLAGS: GENERIC_DRIVER_SAVE_CREATE_MISSING
 *              pro nový soubor (Save As, Save Copy As, Convert, New Disk);
 *              chybějící cíl se pak vytvoří výhradně (soubor, který mezitím
 *              vznikl, se nepřepíše: ORIG_OPEN, EEXIST). Bez příznaku (Save
 *              otevřeného dokumentu) musí cíl existovat, jinak ORIG_OPEN
 *              s ENOENT a úplnou kopií v `rescue->path`.
 * @param rescue Obnovovací kopie a výsledek uložení. Patří volajícímu (jako
 *               u generic_driver_save_memory_safe()): při opakovaném ukládání
 *               téhož souboru předává stejnou strukturu (shodná dřívější kopie
 *               se použije znovu), při změně cíle nebo zavření dokumentu volá
 *               generic_driver_rescue_forget(); řetězec `path` (malloc())
 *               alokuje a mění jen tato funkce, uvolňuje ji nebo
 *               generic_driver_rescue_forget() (free()). Nesmí být NULL.
 * @return MZDSK_QD_OK = obraz je celý v cíli (`rescue->path` NULL, fáze NONE);
 *         MZDSK_QD_ERR_IO = uložení selhalo: `rescue->fail_phase`
 *         a `rescue->fail_errno` (generic_driver_save_phase_name()); po
 *         selhání ve fázi ORIG_* je v `rescue->path` úplná kopie obrazu
 *         a cíl může být neúplný, po fázi RESCUE_* je cíl beze změny.
 *         Neplatný argument (NULL `img`, `path_utf8`, obraz bez dat, prázdná
 *         cesta) dá také MZDSK_QD_ERR_IO s fází NONE a errno EINVAL
 *         (`rescue->path` beze změny); při NULL `rescue` jen MZDSK_QD_ERR_IO
 *         (errno EINVAL). Neplatná sekvence UTF-8 v cestě na Windows = fáze
 *         RESCUE_OPEN s EILSEQ, cíl beze změny.
 * @pre Volající ověřil, že do cíle smí zapsat (např. cíl Convert a Save Copy
 *      As není zdrojová cesta, existující soubor jen s potvrzením přepsání).
 * @post `img` beze změny. Dirty a cestu dokumentu mění volající až po
 *       MZDSK_QD_OK.
 */
extern en_MZDSK_QD_RES mzdsk_qd_save_image ( const st_QD_IMAGE *img, const char *path_utf8, unsigned flags,
                                             st_GENERIC_DRIVER_RESCUE *rescue );


/**
 * @brief Testovací vložení chyby do mzdsk_qd_save_image(). Jen pro testy.
 *
 * Stejné fáze a stejné chování jako generic_driver_test_save_fault():
 * při dosažení fáze @p phase operace selže, jako by selhalo volání systému
 * (zápis zapíše polovinu dat a skončí ENOSPC, flush ENOSPC, otevření EACCES,
 * ostatní EIO; u fází CLOSE se soubor přesto zavře; ORIG_TRUNCATE se uplatní
 * jen při zkracování). Počet se počítá přes všechna volání fáze. Proměnnou
 * prostředí `MZ800EMU_TEST_SAVE_FAULT` funkce nečte.
 *
 * @param phase Fáze (NONE = vypnout).
 * @param count Kolikrát selhat (> 0), záporné = pokaždé, 0 = vypnout.
 * @note Jen pro testy; bez zámku (globální stav modulu, nastavuje se ve
 *       vlákně testu před uložením). Produkční kód ho nevolá.
 */
extern void mzdsk_qd_test_save_fault ( en_GENERIC_DRIVER_SAVE_PHASE phase, int count );


/**
 * @brief Testovací háček: poruší jeden bajt pracovní kopie po volání knihovny qd. Jen pro testy.
 *
 * Nastaví jednorázové poškození pro příští úpravu (mzdsk_qd_put_mzf(),
 * mzdsk_qd_put_entry(), mzdsk_qd_rename(), mzdsk_qd_set_header(),
 * mzdsk_qd_delete(), mzdsk_qd_format(), mzdsk_qd_create(),
 * mzdsk_qd_reorder(), mzdsk_qd_replace_entry(), mzdsk_qd_replace_mzf(),
 * mzdsk_qd_compact(), mzdsk_qd_put_raw(), mzdsk_qd_put_mzt(), tam při zápisu
 * prvního nevynechaného záznamu) nebo sestavení nového obrazu
 * (mzdsk_qd_compact_to(), mzdsk_qd_recover_build(), mzdsk_qd_patch() i přes
 * mzdsk_qd_fix_crc() a mzdsk_qd_set_count()). Operace háček
 * převezme a vypne hned na svém začátku, ať skončí jakkoli; když dojde až
 * k ověření (volání knihovny qd uspělo), invertuje (XOR 0FFh) bajt stopy
 * pracovní kopie na offsetu `track_offset` (u QDF bez 16 B hlavičky) těsně
 * před rozborem a ověřením výsledku. Tím se zkouší, že ověření změnu mimo
 * očekávanou oblast odhalí. Úprava, která skončí dřív (NOT_CLEAN, chybný
 * argument, chyba knihovny), háček zahodí bez účinku, takže nastavený háček
 * nikdy nepřežije příští úpravu a nezasáhne pozdější test (na rozdíl od
 * počítadla generic_driver_test_save_fault() nemá háček počet). Offset za
 * koncem stopy kopii nezmění. Testy háček pro jistotu vypínají i na svém
 * začátku.
 *
 * Bez nastavení (výchozí stav, nebo po UINT32_MAX) se úpravy chovají přesně
 * jako bez háčku; produkční kód ho nevolá.
 *
 * @param track_offset Offset bajtu ve stopě kopie; UINT32_MAX = vypnout.
 * @note Jen pro testy; bez zámku (globální stav modulu, nastavuje se ve
 *       vlákně testu před úpravou).
 */
extern void mzdsk_qd_test_corrupt_after_op ( uint32_t track_offset );


#ifdef __cplusplus
}
#endif

#endif /* MZDSK_QD_H */
