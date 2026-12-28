/**
 * @file dragdrop.h
 * @brief Drag&drop souborů mezi directory panely různých sessions.
 *
 * Umožňuje uživateli přetáhnout soubor z directory panelu jedné session
 * (FSMZ / CP/M / MRS) do directory panelu jiné session. Podporuje jak
 * same-FS copy (FSMZ -> FSMZ atd.), tak cross-FS copy (FSMZ -> CP/M apod.)
 * přes MZF jako interchange formát.
 *
 * Architektura (viz devdocs/plan-drag-drop-gui.md):
 *   1. ImGui BeginDragDropSource v řádku directory tabulky -> payload
 *      st_DND_FILE_PAYLOAD s {source_session_id, fs_type, file_index}.
 *   2. AcceptDragDropPayload v cílovém panelu -> drop handler.
 *   3. Drop handler volá dnd_transfer_file() - via temp MZF soubor
 *      provede Get na zdroji a Put na cíli, volitelně s Erase zdroje.
 *
 * Soubor CP/M nebo MRS delší než tělo MZF (MZF_MAX_BODY_SIZE) jde mezi CP/M
 * a MRS bez MZF: surová data se jménem, příponou, u MRS adresami a u CP/M
 * userem a atributy zdroje jako surová položka importu (st_DND_IMPORT_ITEM,
 * DND_IMPORT_RAW_NAMED), stejnými cestami kolizí jmen. Do FSMZ a na Quick
 * Disk se takový soubor nevejde (DND_TOO_LONG_REASON).
 *
 * Stejnou vrstvu řešení konfliktů jmen (dotaz Cancel / Skip / Rename /
 * Overwrite, Overwrite se zálohou cíle, Rename s ~N) používá i Put souborů
 * z počítače do adresářových panelů: dnd_import_files() (bug 2026-12-14-013).
 *
 * Quick Disk: kopie jde stejnou iterací, přesun (Ctrl+drop) se zdrojem nebo
 * cílem QD plánem z dnd_plan.h: nejdřív všechny dotazy (kolize, ztráta
 * údajů), pak jedno provedení, které při chybě vrátí obě okna. Dotazy plánu
 * používají stejné rozhraní dnd_get_ask_*() jako iterace, dotaz ztráty
 * dnd_get_loss_*(). QD na QD přenáší celou hlavičku (mzdsk_qd_get_entry() a
 * mzdsk_qd_put_entry()), QD a disketa jdou přes MZF (Get z QD přes
 * panel_qd_get_file(), Put na QD přes panel_qd_put_mzf_file()). Kolize na QD:
 * Skip, Auto rename a Overwrite jako Replace: obsah souboru se nahradí na
 * místě, jméno a pořadí zůstanou (RB2, panel_qd_replace_mzf(),
 * mzdsk_qd_replace_entry()); při víc souborech kolidujícího jména se
 * i Overwrite zeptá, bez volby Replace.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DRAGDROP_H
#define MZDISK_DRAGDROP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "disk_session.h"


/** @brief ImGui payload ID string pro DnD souborů mezi directory panely. */
#define DND_PAYLOAD_FILE "MZDISK_DND_FILE"

/** @brief Maximální počet souborů v jednom DnD drag operaci. */
#define DND_MAX_FILES 64

/** @brief Maximální počet souborů jednoho Put (dnd_import_files()). */
#define DND_IMPORT_MAX_FILES 4096

/** @brief Nejvyšší číslo přípony ~N při přejmenování konfliktu (~1 až ~99). */
#define DND_RENAME_MAX 99


/**
 * @brief Důvod odmítnutí dropu, když se zdroj mezi zahájením tahu a puštěním změnil (msgid).
 *
 * Zdroj Quick Disk má jinou revizi dokumentu, nebo okno zdroje mezitím načetlo
 * jiné médium (Quick Disk místo diskety nebo naopak). U přesunu s Quick Diskem
 * i tehdy, když se zdroj během dotazů změnil nebo zavřel (dnd_plan_execute());
 * změněný cíl má DND_TARGET_CHANGED_REASON. Ukazuje ho chybový modál cíle.
 * Makro používá N_(): soubor, který ho rozvine, musí vložit i18n.h.
 */
#define DND_SOURCE_CHANGED_REASON N_ ( "The source changed after the drag started. Drag the files again." )


/**
 * @brief Důvod odmítnutí přesunu s Quick Diskem, když se během dotazů změnil cíl (msgid).
 *
 * Obsah cíle se liší od otisku ze začátku plánu (dnd_plan_execute()). Změnily-li
 * se obě strany, má přednost DND_SOURCE_CHANGED_REASON. Ukazuje ho chybový modál
 * cíle. Makro používá N_(): soubor, který ho rozvine, musí vložit i18n.h.
 */
#define DND_TARGET_CHANGED_REASON N_ ( "The target changed after the drag started. Drag the files again." )


/**
 * @brief Důvod selhání kopie souboru delšího než 65535 B na disk, který ho neuloží (msgid).
 *
 * Zdroj CP/M nebo MRS má soubor delší než MZF_MAX_BODY_SIZE a cílem je FSMZ nebo
 * Quick Disk (délka souboru je tam 16bitová, stejně jako v MZF). Mezi CP/M a MRS
 * takový soubor projde (surový přenos v dnd_transfer_file()). Ukazuje ho chybový
 * modál cíle. Makro používá N_(): soubor, který ho rozvine, musí vložit i18n.h.
 */
#define DND_TOO_LONG_REASON N_ ( "The file is longer than 65535 bytes. Only a CP/M or MRS disk can store it." )


/**
 * @brief DnD payload - reference na soubor(y) ve zdrojové session.
 *
 * Payload přenáší jen referenci, ne obsah. Drop handler si obsah sám
 * vyčte přes panel_*_get_file_mzf voláním na zdrojové session.
 *
 * Multi-select: pokud uživatel vybral víc souborů (panel->selected[])
 * a drag startuje z vybraného řádku, payload obsahuje všechny vybrané
 * indexy. Jinak jen jeden index (count = 1).
 *
 * @par Invarianty:
 * - source_session_id != 0 (platné ID otevřené session v okamžiku drag).
 * - Disketa (`source_qd` false): fs_type je jeden z MZDSK_FS_FSMZ /
 *   MZDSK_FS_CPM / MZDSK_FS_MRS. Ostatní typy (UNKNOWN, BOOT_ONLY)
 *   nepodporují soubory a DnD se nezahájí.
 * - Quick Disk (`source_qd` true, dnd_fill_payload_qd()): fs_type je
 *   MZDSK_FS_UNKNOWN, `source_revision` je st_MZDSK_QD_DOC::revision zdroje
 *   v okamžiku zahájení tahu a indexy jsou pořadí souborů od 0 (řádky panelu
 *   Directory QD jsou položky výpisu ve stejném pořadí).
 * - count ∈ <1, DND_MAX_FILES>, file_indices[0..count-1] obsahují
 *   platné indexy v panel->files[] zdrojové session v okamžiku drag,
 *   vzestupně (pořadí zdroje).
 * - V okamžiku drop může být session uzavřena nebo indexy přerovnány -
 *   drop handler ošetří (Quick Disk podle revize, médium podle `source_qd`).
 * - Ručně skládaný payload se má nejdřív vynulovat (memset), aby `source_qd`
 *   a `source_revision` neměly náhodné hodnoty.
 */
typedef struct st_DND_FILE_PAYLOAD {
    uint64_t source_session_id;           /**< ID zdrojové session. */
    en_MZDSK_FS_TYPE fs_type;             /**< FS typ zdroje (MZDSK_FS_FSMZ/CPM/MRS; u Quick Disku MZDSK_FS_UNKNOWN). */
    bool source_qd;                       /**< true = zdroj je Quick Disk (médium MZDISK_MEDIA_QD). */
    uint32_t source_revision;             /**< Revize dokumentu QD zdroje při zahájení tahu; platí jen se `source_qd`. */
    int count;                            /**< Počet platných indexů v file_indices[]. */
    int file_indices[DND_MAX_FILES];      /**< Indexy souborů v panel->files[] zdroje. */
} st_DND_FILE_PAYLOAD;


/**
 * @brief Naplní payload podle aktuálního multi-select stavu panelu.
 *
 * Pokud clicked_index je v selected[], payload obsahuje VŠECHNY
 * vybrané (do DND_MAX_FILES). Jinak obsahuje jen clicked_index.
 * Zdroj je disketa: `source_qd` false, `source_revision` 0.
 *
 * @param[out] payload Payload k naplnění.
 * @param session_id ID zdrojové session.
 * @param fs_type FS typ zdroje.
 * @param clicked_index Index řádku, ze kterého uživatel zahájil drag.
 * @param selected Pole selected[] z panelu (smí být NULL = bez výběru).
 * @param file_count Počet platných položek v panel->files[].
 */
extern void dnd_fill_payload (
    st_DND_FILE_PAYLOAD *payload,
    uint64_t session_id,
    en_MZDSK_FS_TYPE fs_type,
    int clicked_index,
    const bool *selected,
    int file_count
);


/**
 * @brief Naplní payload tahu z panelu Directory Quick Disku.
 *
 * Výběr jako dnd_fill_payload() (indexy vzestupně = pořadí souborů na disku);
 * navíc `source_qd` true, `source_revision` = @p revision a fs_type
 * MZDSK_FS_UNKNOWN. Drop handler podle revize pozná, že se zdroj mezitím
 * změnil (DND_SOURCE_CHANGED_REASON).
 *
 * @param[out] payload Payload k naplnění; NULL = nic.
 * @param session_id ID zdrojové session.
 * @param revision st_MZDSK_QD_DOC::revision zdroje v okamžiku zahájení tahu.
 * @param clicked_index Řádek, ze kterého tah začal (= pořadí souboru od 0).
 * @param selected Výběr panelu (st_PANEL_QD_DATA::selected), smí být NULL.
 * @param file_count Počet řádků panelu.
 */
extern void dnd_fill_payload_qd (
    st_DND_FILE_PAYLOAD *payload,
    uint64_t session_id,
    uint32_t revision,
    int clicked_index,
    const bool *selected,
    int file_count
);


/**
 * @brief Vrátí true, pokud DnD čeká na uživatelskou odpověď v dotazu (kolize jmen, i ztráta údajů).
 *
 * Při dup_mode=ASK a prvním konfliktu jmen v cíli (u cíle Quick Disk i při
 * OVERWRITE, když má kolidující jméno víc souborů) se iterace přes
 * soubory zastaví a tato funkce vrátí true. Volající (GUI hlavní
 * smyčka) pak zobrazí modal, kde uživatel vybere Overwrite/Rename/Skip
 * a volá `dnd_user_chose_ask` s odpovídajícím mode.
 */
extern bool dnd_has_pending_ask ( void );


/**
 * @brief Vrátí ASCII jméno souboru, který způsobil ASK konflikt.
 *
 * Jméno je extrahované z MZF hlavičky zdrojového souboru. Pointer je
 * platný dokud je g_dnd_ask pending (tj. dokud nebyl volán
 * dnd_user_chose_ask nebo další drop).
 *
 * @return Platný null-terminated řetězec, nebo prázdný řetězec pokud
 *         není nic pending.
 */
extern const char* dnd_get_ask_conflict_name ( void );


/**
 * @brief Vrátí počet zbývajících souborů k přenosu v aktuální ASK.
 *
 * Použitelné v dialogu pro hlášku "X of Y files".
 */
extern int dnd_get_ask_remaining_count ( void );


/**
 * @brief Vrátí id cílové session čekajícího ASK dotazu.
 *
 * Render podle něj kreslí modál "soubor existuje" jen v okně cílové
 * session (modál stojí nad oknem, do kterého uživatel pustil soubory).
 *
 * Vedlejší efekt: když cílová session mezitím zanikla (zavřené okno),
 * funkce dotaz zruší přes `dnd_cancel_ask()` (smaže dočasný MZF) a vrátí
 * 0; jinak by dotaz visel, protože jeho modál nemá kdo nakreslit.
 * Volající ji proto volá každý snímek (i když není otevřená žádná
 * session s diskem).
 *
 * @return Id cílové session, dokud `dnd_has_pending_ask()` vrací true
 *         a cílová session existuje; 0 = žádný dotaz nečeká.
 * @pre Bez `dnd_init()` (NULL manager) se existence cíle neověřuje.
 */
extern uint64_t dnd_get_ask_target_session_id ( void );


/**
 * @brief Zjistí, zda dotaz smí nabídnout přepsání (u cíle Quick Disk Replace).
 *
 * @return false jen u cíle Quick Disk, kde má kolidující jméno víc souborů
 *         (RB2: volba by nebyla jednoznačná); jinak true, i bez čekajícího dotazu.
 */
extern bool dnd_get_ask_can_overwrite ( void );


/**
 * @brief Aplikuje uživatelovu volbu na pending ASK item a pokračuje iterace.
 *
 * @param applied_mode:
 *   - MZDSK_EXPORT_DUP_OVERWRITE: smazat existující a zapsat znovu; když se
 *     nový soubor nevejde, cíl se vrátí do původního stavu a položka selže
 *     (starý soubor zůstane, bug 2026-12-14-002). Soubor, který do cíle
 *     zapsala tatáž dávka, se nepřepíše a položka se uloží jako ~N
 *     (bug 2026-12-16-004); zvolený Overwrite pro zbytek tím nekončí.
 *     Quick Disk: soubor se nahradí na svém místě; bez nabídnutého přepsání
 *     (dnd_get_ask_can_overwrite() false) se položka uloží jako ~N.
 *   - MZDSK_EXPORT_DUP_RENAME: auto-suffix ~N a retry put.
 *   - MZDSK_EXPORT_DUP_SKIP: přeskočit soubor.
 * @param apply_all Pokud true, zvolený mode se propisuje do všech
 *                  zbývajících souborů bez dalšího dotazu (stávající
 *                  "Overwrite all" semantika). Pokud false, iteraci
 *                  pokračuje v režimu, ve kterém se zastavila: ASK se při
 *                  další kolizi znovu zeptá, OVERWRITE (jen cíl Quick
 *                  Disk) přepisuje dál.
 *
 * Pro zrušení celé drop operace použijte `dnd_cancel_ask()`.
 */
extern void dnd_user_chose_ask ( int applied_mode, bool apply_all );


/**
 * @brief Zruší pending DnD drop iteraci (Cancel v ASK popupu).
 *
 * Přesun s Quick Diskem (i v dotazu ztráty): plán se zahodí, oba disky,
 * panely i stavový řádek zůstanou beze změny. Jinak:
 *
 * Smaže temp soubor. Pokud byly předchozí iterace úspěšné (ok_count > 0),
 * reloadne cílové panely (u move i zdrojové) a zapíše do cíle last_op
 * FAILED s msgid "DnD Move cancelled" nebo "DnD Copy cancelled" (N_())
 * a počty přenesených a všech položek (mzdisk_session_set_last_op_count();
 * stavový řádek "DnD Copy cancelled (2/3) - FAILED"). Chybový modál se
 * neotevírá. Bez úspěšné iterace last_op nemění.
 */
extern void dnd_cancel_ask ( void );


/** @brief Plán přesunu s Quick Diskem (dnd_plan.h). */
struct st_DND_PLAN;


/**
 * @brief Vrátí id cílové session, jejíž přesun s Quick Diskem čeká na dotaz ztráty údajů.
 *
 * Render podle něj kreslí modál v okně cílové session. Když cílová session
 * zanikla, plán se zruší a disky se nemění; volá se proto každý snímek jako
 * dnd_get_ask_target_session_id().
 *
 * @return Id cílové session; 0 = dotaz ztráty nečeká (i když čeká dotaz kolize).
 */
extern uint64_t dnd_get_loss_target_session_id ( void );


/**
 * @brief Vrátí plán, který čeká na dotaz ztráty (položky, jejich ztráty a `copy_only_reason`).
 * @return Plán platný do odpovědi nebo zrušení; NULL = dotaz ztráty nečeká.
 */
extern const struct st_DND_PLAN *dnd_get_loss_plan ( void );


/**
 * @brief Odpoví na dotaz ztráty a přenos hned provede; zrušení je dnd_cancel_ask().
 *
 * @param move true = přesunout i se ztrátou (Move anyway), false = jen zkopírovat a zdroj nechat (Copy).
 * @post Bez čekajícího dotazu ztráty, a s @p move i tehdy, když ze zdroje
 *       nejde mazat (`copy_only_reason`), se nic nestane a dotaz dál čeká.
 */
extern void dnd_user_chose_loss ( bool move );


/**
 * @brief Jednorázová inicializace DnD modulu - zaregistruje session manager.
 *
 * Panel render funkce nemají přímý přístup k manageru, ale drop handler
 * ho potřebuje pro najití zdrojové session podle id v payloadu. Volající
 * (GUI init) proto musí zaregistrovat mgr přes dnd_init před prvním
 * DnD eventem.
 *
 * Ukončí běžící dávku (zahodí evidenci jmen zapsaných dávkou) i čekající plán
 * přesunu s Quick Diskem.
 *
 * @param mgr Session manager aplikace. Ulož NULL pro vypnutí DnD.
 */
extern void dnd_init ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Drop handler - zpracuje payload z AcceptDragDropPayload.
 *
 * Najde zdrojovou a cílovou session v registrovaném manageru (viz
 * dnd_init). Pokud některá neexistuje (např. zdroj zavřen mezi drag
 * a drop), vrátí chybu. Jinak volá dnd_transfer_file a při úspěchu
 * reloaduje panely obou sessions (cíle i zdroje při move).
 *
 * Konflikty jmen (FILE_EXISTS v cíli) se řeší podle dup_mode
 * (en_MZDSK_EXPORT_DUP_MODE z config):
 *   - RENAME: první volné jméno s ~N (viz dnd_transfer_file()).
 *   - SKIP: soubor přeskočí, vrací MZDSK_RES_OK s err_msg "skipped".
 *   - OVERWRITE: smaže kolidující soubor a zapíše nový; když se nový
 *     nevejde, cíl se vrátí do původního stavu a položka selže
 *     (viz dnd_transfer_file()). Přepsat jde jen soubor, který v cíli byl
 *     před tímto dropem; soubor zapsaný předchozí položkou téhož dropu
 *     zůstane a kolidující položka se uloží jako ~N (bug 2026-12-16-004).
 *   - ASK: iterace se pozastaví a čeká na dnd_user_chose_ask().
 *
 * Speciální případ: pokud payload->source_session_id == dst_id
 * (drop do vlastního okna), drop se ignoruje a vrátí MZDSK_RES_OK
 * bez změny disku.
 *
 * Dokud jiný přenos čeká na volbu v dotazu (dnd_has_pending_ask()), drop se
 * odmítne s MZDSK_RES_INVALID_PARAM bez chybového modálu a čekající přenos
 * zůstane beze změny.
 *
 * Quick Disk (zdroj nebo cíl s médiem MZDISK_MEDIA_QD):
 *   - Zdroj musí odpovídat payloadu: payload z Quick Disku jen session
 *     s Quick Diskem a stejnou revizí jako při zahájení tahu, payload
 *     z diskety jen session bez Quick Disku. Jinak odmítnutí před iterací
 *     s chybovým modálem cíle (důvod DND_SOURCE_CHANGED_REASON).
 *   - Cíl Quick Disk s nálezy (mzdsk_qd_doc_is_clean() false): odmítnutí
 *     před iterací s chybovým modálem cíle (důvod PANEL_QD_NOT_CLEAN_TIP,
 *     tentýž text jako bublina panelu), err_msg je tentýž anglický text.
 *   - Ctrl+drop (@p is_move) jde plánem (dnd_plan.h, RB10): před prvním
 *     zápisem se vyřeší kolize a nejvýš jeden dotaz na ztrátu údajů
 *     (dnd_get_loss_target_session_id(), dnd_user_chose_loss()), pak se
 *     přesune všechno, nebo nic; po chybě jsou obě okna beze změny. Cancel
 *     v kterémkoli dotazu nic nezapíše. Ostatní body platí pro kopii.
 *   - Cíl Quick Disk: OVERWRITE nahradí kolidující soubor na jeho místě
 *     (Replace, RB2), soubor téže dávky nepřepíše (uloží ~N) a při víc
 *     souborech toho jména se zeptá bez volby Replace; Rename = "jméno~N".
 *   - Soubory jdou v pořadí payloadu, každý s vlastní kolizí; Cancel zastaví
 *     zbylé, zapsané zůstanou ("DnD Copy cancelled (N/M)").
 *   - Důvod chyby modelu Quick Disku (např. málo místa) jde do modálu
 *     "Drag and drop failed" (panel_qd_res_reason()).
 *
 * @param payload Payload z AcceptDragDropPayload (DND_PAYLOAD_FILE).
 * @param dst_session_id Id cílové session.
 * @param is_move true pro move (smazat zdroj), false pro copy.
 * @param dup_mode Strategie řešení duplicit (en_MZDSK_EXPORT_DUP_MODE).
 * @param target_cpm_user Cílová CP/M user oblast (0-15), nebo -1 pro auto:
 *                        při src=CP/M zachová zdrojový user, jinak 0.
 *                        Aplikuje se jen když dst session je CP/M.
 * @param err_msg Buffer pro chybovou hlášku.
 * @param err_msg_size Velikost bufferu.
 *
 * Pokud po dokončení iterace selhala aspoň jedna položka, nastaví
 * last_op cíle na FAILED a otevře chybový modál cílové session
 * (`error_dialog`, titulek "Drag and drop failed", přeložený důvod
 * první chyby); dříve otevřenou chybu cíle přepíše. Totéž platí po
 * dokončení iterace pokračující z dnd_user_chose_ask(). Odmítnutí
 * dropu před iterací (neplatný počet položek, chybějící session, zdroj
 * nebo cíl zaneprázdněný běžící úlohou - mzdisk_session_is_busy()) modál
 * neotevírá (výjimkou jsou odmítnutí Quick Disku výše); neplatný index
 * souboru selže až v iteraci, takže modál otevře. U zaneprázdněného zdroje
 * nebo cíle je err_msg anglický text PANEL_DIR_BUSY_ACTION_TIP (panel_dir.h).
 *
 * @return MZDSK_RES_OK při úspěchu, jinak chyba (MZDSK_RES_INVALID_PARAM
 *         i pro zaneprázdněný zdroj nebo cíl, změněný zdroj a cíl QD
 *         s nálezy; disky se nezmění).
 *
 * @pre dnd_init byl zavolán s platným mgr.
 * @pre payload != NULL, dst_session_id != 0.
 */
extern en_MZDSK_RES dnd_handle_drop (
    const st_DND_FILE_PAYLOAD *payload,
    uint64_t dst_session_id,
    bool is_move,
    int dup_mode,
    int target_cpm_user,
    char *err_msg, size_t err_msg_size
);


/**
 * @brief Provede přenos souboru ze zdroje do cíle (copy nebo move).
 *
 * Vytvoří dočasný MZF soubor, volá panel_*_get_file_mzf na zdrojovou
 * session (podle src_fs), pak panel_*_put_file_mzf na cílovou session
 * (podle dst_fs). Pokud is_move a put uspěje, volá panel_*_delete_file
 * na zdroj. Nakonec smaže temp MZF.
 *
 * FS typy src_fs a dst_fs mohou být libovolné kombinace
 * (FSMZ/CPM/MRS/QD x FSMZ/CPM/MRS/QD). Cross-FS přenos ztrácí některá
 * metadata (CP/M user area, MRS load/exec, FSMZ ftype rozdíly; z Quick
 * Disku přes MZF bajty 12h a 13h hlavičky).
 *
 * Quick Disk: zdroj se čte panel_qd_get_file(), cíl se zapisuje
 * panel_qd_put_mzf_file() (jméno z hlavičky MZF); QD na QD přenáší celou
 * hlavičku (mzdsk_qd_get_entry(), mzdsk_qd_put_entry()) a MZF slouží jen
 * jako kontrola položky. S Quick Diskem je přenos touto funkcí vždy kopie
 * (@p is_move se ignoruje, přesun jde plánem z dnd_plan.h). Cíl QD: OVERWRITE nahradí soubor na místě, při víc
 * souborech toho jména se chová jako Rename ("jméno~N"; dotaz řeší iterace
 * dnd_handle_drop()). Čistotu cíle ověřuje
 * dnd_handle_drop(); tady ji hlídá model (MZDSK_QD_ERR_NOT_CLEAN = chyba zápisu).
 *
 * Při úspěšném přenosu:
 *   - dst->is_dirty = true, dst panel data jsou reloadovaná.
 *   - src->is_dirty = true (jen pokud is_move), src panel data
 *     reloadovaná.
 *
 * Konflikt jmen (FILE_EXISTS při zápisu) řeší @p dup_mode:
 *   - MZDSK_EXPORT_DUP_SKIP: nic se nezapíše, MZDSK_RES_OK a err_msg "Skipped...".
 *   - MZDSK_EXPORT_DUP_OVERWRITE: kolidující soubor se smaže a nový zapíše;
 *     předtím se zazálohuje paměťový obraz cíle (u MRS i mrs_config).
 *     Když zápis selže (např. MZDSK_RES_DISK_FULL), cíl se vrátí ze
 *     zálohy, starý soubor zůstane, zdroj se při move nesmaže a vrátí se
 *     chyba zápisu (bug 2026-12-14-002). Když k zápisu nedošlo (FS bez
 *     podpory, soubor téže dávky, soubor nenalezen, chyba zálohy nebo mazání)
 *     nebo zápis stále hlásí FILE_EXISTS, cíl je beze změny a pokračuje se
 *     jako Rename. Soubor téže dávky se pozná jen uvnitř dnd_handle_drop()
 *     a dnd_import_files(); přímé volání této funkce dávku nemá.
 *   - jinak (Rename, ASK): první volné jméno s ~1 až ~99.
 *
 * Soubor CP/M nebo MRS delší než MZF_MAX_BODY_SIZE jde do CP/M nebo MRS bez MZF
 * (surová data, jméno a přípona ze zdroje, u MRS adresy, u CP/M user a atributy);
 * do FSMZ a na Quick Disk selže s důvodem DND_TOO_LONG_REASON v chybovém modálu.
 *
 * Při selhání get: žádná změna, err_msg obsahuje popis.
 * Při selhání put: zdroj i cíl beze změny, err_msg obsahuje popis.
 * Při selhání delete při move: cíl už má kopii (MZDSK_RES_OK ohledně
 * přenosu), ale zdroj zůstává - vráceno však MZDSK_RES z delete.
 *
 * @param src Zdrojová session (musí být is_open s načteným DSK nebo Quick Diskem).
 * @param src_index Index souboru v panel->files[] zdroje (u Quick Disku pořadí od 0).
 * @param dst Cílová session (musí být is_open s načteným DSK nebo Quick Diskem).
 * @param is_move false = copy, true = move (zdroj po put smazat).
 * @param dup_mode Řešení konfliktu jmen (en_MZDSK_EXPORT_DUP_MODE), viz výše.
 * @param target_cpm_user Cílový CP/M user (0-15), nebo -1 = auto (user
 *                        zdroje CP/M, jinak 0); jen pro cíl CP/M.
 * @param err_msg Buffer pro chybovou hlášku (anglicky, zakončeno '\0').
 * @param err_msg_size Velikost bufferu err_msg.
 *
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód z get/put/delete.
 *
 * @pre src != NULL, src->is_open, src->has_disk nebo Quick Disk, src_index >= 0.
 * @pre dst != NULL, dst->is_open, dst->has_disk nebo Quick Disk.
 * @pre err_msg != NULL, err_msg_size > 0.
 */
extern en_MZDSK_RES dnd_transfer_file (
    st_MZDISK_SESSION *src, int src_index,
    st_MZDISK_SESSION *dst,
    bool is_move,
    int dup_mode,
    int target_cpm_user,
    char *err_msg, size_t err_msg_size
);


/**
 * @brief Sestaví jméno 8.3 s příponou ~N pro přejmenování konfliktu (CP/M, MRS).
 *
 * Připojí "~N" k jménu (bez přípony souboru) a jméno zkrátí tak, aby výsledek měl
 * nejvýš 8 znaků; koncové mezery zkrácené části se vynechají. Přípona souboru se
 * nemění, volající ji předá zvlášť: "HELLO" -> "HELLO~1", "LONGNAME" -> "LONGNA~1",
 * "LONGNAME" s N = 12 -> "LONGN~12".
 *
 * @param name      Jméno bez přípony a bez výplně (nejvýš 8 znaků, delší se zkrátí).
 * @param suffix_n  Číslo přípony, 1 až DND_RENAME_MAX.
 * @param[out] out  Výsledné jméno zakončené '\0'.
 * @param out_size  Velikost @p out, nejméně 9.
 * @return true při úspěchu; false při NULL, malém bufferu nebo @p suffix_n mimo rozsah.
 */
extern bool dnd_name83_suffix ( const char *name, int suffix_n, char *out, size_t out_size );


/**
 * @brief Druh souboru z počítače, který importuje dnd_import_files().
 */
typedef enum en_DND_IMPORT_KIND {
    DND_IMPORT_MZF = 0,         /**< MZF, jméno na disku z hlavičky MZF (stejně jako drag and drop);
                                     FSMZ, CP/M (do `cpm_user`) i MRS. */
    DND_IMPORT_MZF_NAMED,       /**< MZF pod zadaným jménem 8.3 (`name`, `ext`); jen CP/M a MRS
                                     (dialog Put file as). */
    DND_IMPORT_RAW_NAMED,       /**< Surový soubor pod zadaným jménem 8.3; jen CP/M (do `cpm_user`)
                                     a MRS (s adresami `fstrt`, `fexec`). */
} en_DND_IMPORT_KIND;


/**
 * @brief Jeden soubor z počítače pro dnd_import_files().
 *
 * Invarianty: `path` je neprázdná cesta v UTF-8; u druhů `*_NAMED` je `name`
 * neprázdné jméno bez výplně (nejvýš 8 znaků) a `ext` přípona bez výplně
 * (nejvýš 3 znaky, může být prázdná), už zvalidované volajícím. Soubor na
 * `path` import nemění (MZF se kopíruje do dočasného souboru).
 */
typedef struct st_DND_IMPORT_ITEM {
    en_DND_IMPORT_KIND kind;        /**< Druh souboru a odkud se bere jméno na disku. */
    char path[MZDISK_MAX_PATH];     /**< Cesta k souboru v počítači (UTF-8). */
    char name[9];                   /**< Jméno bez výplně pro `*_NAMED`, jinak nepoužito. */
    char ext[4];                    /**< Přípona bez výplně pro `*_NAMED`, jinak nepoužito. */
    uint8_t cpm_user;               /**< Cílový CP/M user (0-15); pro FSMZ a MRS se nepoužije. */
    uint16_t fstrt;                 /**< MRS surový import: start (load) adresa. */
    uint16_t fexec;                 /**< MRS surový import: exec adresa. */
    uint8_t cpm_attrs;              /**< CP/M surový import: atributy en_MZDSK_CPM_ATTR po zápisu (0 = žádné). */
} st_DND_IMPORT_ITEM;


/**
 * @brief Importuje soubory z počítače do disku session s řešením konfliktů jmen (Put).
 *
 * Postupně zapíše položky do souborového systému cílové session (podle
 * `detect_result.type`). Soubor MZF se nejdřív zkopíruje do dočasného
 * souboru, takže Rename (FSMZ mění jméno v hlavičce) ani chyba soubor
 * v počítači nezmění. Konflikt jmen (MZDSK_RES_FILE_EXISTS) řeší @p dup_mode
 * stejně jako drag and drop:
 *   - MZDSK_EXPORT_DUP_ASK: iterace se u konfliktu zastaví a čeká na volbu
 *     v dotazu session (dnd_get_ask_target_session_id(), dnd_user_chose_ask(),
 *     dnd_cancel_ask()); jméno v dotazu je jméno na disku.
 *   - MZDSK_EXPORT_DUP_SKIP: soubor se přeskočí (počítá se jako úspěch).
 *   - MZDSK_EXPORT_DUP_OVERWRITE: kolidující soubor se smaže a nový zapíše se
 *     zálohou paměťového obrazu cíle (při neúspěchu zůstane starý soubor);
 *     když Overwrite pro cíl nejde nebo kolidující soubor zapsal tentýž Put
 *     (k zápisu nedošlo, MZDSK_RES_FILE_EXISTS), zapíše se jako Rename.
 *   - MZDSK_EXPORT_DUP_RENAME: první volné jméno s ~1 až ~99.
 *
 * Cíl Quick Disk (session s médiem MZDISK_MEDIA_QD, úkol 7 etapy A): jen
 * položky DND_IMPORT_MZF, zápis panel_qd_put_mzf_file() (QD_CONV_PLAIN, jméno
 * z hlavičky MZF). Obraz s nálezy se odmítne předem (chybový modál s důvodem
 * MZDSK_QD_ERR_NOT_CLEAN). Overwrite nahradí soubor na jeho místě (Replace,
 * RB2); při víc souborech toho jména se zeptá bez volby Replace;
 * Rename = první volné "jméno~N" (mzdsk_qd_name_auto_rename(), vlnovka 94h).
 * Důvod chyby v modálu "Put failed" je z operace modelu (panel_qd_res_reason()).
 *
 * Po dokončení (i po dotazu) se panely cílové session přenačtou, je-li aspoň
 * jedna položka zapsaná nebo přeskočená, nastaví se `is_dirty` (po zápisu)
 * a výsledek ve stavovém řádku (msgid "Put", u více položek s počty).
 * Při chybě se otevře chybový modál session ("Put failed"; u jedné položky
 * jméno souboru v počítači a důvod, u více "%d of %d files failed: <důvod
 * první chyby>"), i když uživatel dotaz zrušil.
 *
 * @param dst_session_id Id cílové session (s načteným diskem nebo Quick Diskem).
 * @param items          Položky; funkce si je zkopíruje, pole patří volajícímu.
 * @param count          Počet položek, 1 až DND_IMPORT_MAX_FILES.
 * @param dup_mode       en_MZDSK_EXPORT_DUP_MODE, Put z panelů používá MZDSK_EXPORT_DUP_ASK.
 * @param err_msg        Buffer pro anglickou hlášku (stderr, testy); smí být NULL.
 * @param err_msg_size   Velikost @p err_msg.
 * @return MZDSK_RES_OK, když všechny dosud zpracované položky prošly (i při
 *         čekajícím dotazu); kód první chyby; MZDSK_RES_INVALID_PARAM při
 *         neinicializovaném modulu, neplatné session, nepodporovaném FS,
 *         zaneprázdněné session, počtu mimo rozsah, čekajícím jiném dotazu
 *         nebo chybě alokace: pak se nic nezapíše a existuje-li cílová session
 *         s načteným diskem, otevře se její chybový modál ("Put failed"),
 *         volající chybu nehlásí.
 *
 * @pre dnd_init() proběhl; UI vlákno.
 * @post Bez čekajícího dotazu je kopie položek uvolněná a dočasné soubory smazané.
 */
extern en_MZDSK_RES dnd_import_files ( uint64_t dst_session_id, const st_DND_IMPORT_ITEM *items, int count,
                                       int dup_mode, char *err_msg, size_t err_msg_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DRAGDROP_H */
