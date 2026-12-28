/**
 * @file dragdrop_internal.h
 * @brief Společné pomocníky drag and drop a importu (dragdrop.c) pro další moduly přenosu.
 *
 * Interní rozhraní modulu dragdrop: klíče jmen podle cílového FS, export
 * a zápis jedné položky přes dočasný MZF, mazání a záloha disku. Panely
 * a aplikace používají jen dragdrop.h.
 *
 * Funkce předpokládají hlavní (UI) vlákno a platné ukazatele na session;
 * čekající dotazy ani evidenci dávky nemění, pokud to neuvádějí.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DRAGDROP_INTERNAL_H
#define MZDISK_DRAGDROP_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dragdrop.h"
#include "disk_session.h"
#include "libs/mzf/mzf.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Jméno souboru v cíli normalizované tak, jak shodu posuzuje cílový FS.
 *
 * - FSMZ: znaky do prvního kódu pod 20h (mzdsk_mzstrcmp()), zbytek nuly;
 * - CP/M: 8 + 3 znaky velkými písmeny s výplní mezerami a user
 *   (mzdsk_cpm_write_file() porovnává bez ohledu na velikost písmen);
 * - MRS: 8 bajtů jména bez přípony (fsmrs_write_file());
 * - Quick Disk: bajty do 0Dh, nejvýš 16 (qd_dir_find()).
 *
 * Nepoužité bajty jsou nulové, dva klíče se proto porovnávají memcmp().
 */
typedef struct st_DND_NAME_KEY {
    uint8_t user;                           /**< CP/M user, jinde 0 */
    uint8_t name[MZF_FILE_NAME_LENGTH];     /**< normalizované jméno */
} st_DND_NAME_KEY;


/** @brief Jméno souboru v adresáři cílového CP/M nebo MRS disku (8.3 bez výplně). */
typedef struct st_DND_NAME83 {
    char name[9];   /**< Jméno, nejvýš 8 znaků. */
    char ext[4];    /**< Přípona, nejvýš 3 znaky (může být prázdná). */
} st_DND_NAME83;


/**
 * @brief Záloha cílového disku pro Overwrite (bug 2026-12-14-002).
 *
 * Overwrite nejdřív smaže starý soubor a pak zapíše nový. Když se nový
 * nevejde, knihovní zápis skončí chybou a na disku může zůstat jeho zkrácená
 * část. Záloha drží kopii celého paměťového obrazu cílového disku a stavu MRS
 * v paměti, aby se cíl dal vrátit přesně do stavu před smazáním. Zda se nový
 * soubor vejde, se tak ověří samotným zápisem knihovny (pravidla alokace FSMZ,
 * CP/M a MRS se nepřepisují).
 *
 * Invarianty: `image` je NULL právě když záloha neexistuje; jinak má `size`
 * bajtů. `mrs` je platné jen pro cíl MRS (`has_mrs`).
 *
 * Vlastnictví: `image` alokuje dnd_backup_take() a uvolňuje dnd_backup_free().
 */
typedef struct st_DND_BACKUP {
    uint8_t *image;          /**< Kopie paměťového obrazu DSK (malloc), NULL = žádná záloha */
    size_t size;             /**< Velikost kopie v bajtech (= memspec.size při zálohování) */
    bool has_mrs;            /**< true = `mrs` je kopie konfigurace MRS cíle */
    st_FSMRS_CONFIG mrs;     /**< Kopie FAT, adresáře a počtů MRS v paměti */
} st_DND_BACKUP;


/**
 * @brief Najde session podle id v registrovaném manageru (dnd_init()).
 * @param id Id session.
 * @return Session, nebo NULL (zavřená, nebo bez dnd_init()).
 */
extern st_MZDISK_SESSION *dnd_session_by_id ( uint64_t id );


/**
 * @brief Vynuluje zapamatovaný důvod chyby operace Quick Disku (dnd_qd_reason()).
 */
extern void dnd_qd_reason_reset ( void );


/**
 * @brief Nepřeložený důvod první chyby operace Quick Disku od dnd_qd_reason_reset().
 * @return msgid se statickou životností, nebo NULL (bez chyby, nebo chyba diskety).
 */
extern const char *dnd_qd_reason ( void );


/**
 * @brief Zjistí, zda session drží obraz Quick Disku (cíl importu bez DSK).
 * @param s Session, nebo NULL.
 * @return true pro médium MZDISK_MEDIA_QD s dokumentem.
 */
extern bool dnd_session_is_qd ( const st_MZDISK_SESSION *s );


/**
 * @brief Zjistí, zda session má médium se soubory (načtený DSK nebo Quick Disk).
 *
 * Platí pro cíl importu i pro obě strany přetažení (dnd_transfer_file()).
 *
 * @param s Session, nebo NULL.
 * @return true = import nebo přenos s ní smí pokračovat.
 */
extern bool dnd_import_target_ok ( const st_MZDISK_SESSION *s );


/**
 * @brief Převede jméno z hlavičky Quick Disku nebo MZF na klíč evidence dávky (bajty do 0Dh).
 * @param name Jméno, aspoň MZF_FILE_NAME_LENGTH bajtů nebo ukončené 0Dh.
 * @param[out] key Klíč; user je 0, nepoužité bajty nulové.
 */
extern void dnd_qd_name_key ( const uint8_t *name, st_DND_NAME_KEY *key );


/**
 * @brief Odmítne drop před jakoukoli změnou: anglická hláška do err_msg a chybový modál cíle.
 *
 * @param dst          Cílová session (chybový modál "Drag and drop failed" s důvodem).
 * @param reason_msgid Nepřeložený důvod (msgid); err_msg dostane tentýž anglický text.
 * @param err_msg      Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return MZDSK_RES_INVALID_PARAM.
 * @post Disky se nemění; dříve otevřená chyba cíle se přepíše.
 */
extern en_MZDSK_RES dnd_refuse_drop ( st_MZDISK_SESSION *dst, const char *reason_msgid,
                                      char *err_msg, size_t err_msg_size );


/**
 * @brief Vytvoří unikátní dočasný soubor pro MZF výměnu.
 *
 * Soubor `mzdisk_dnd_XXXXXXXX.mzf` v dočasném adresáři systému vytvoří
 * mzdisk_fs_make_temp() (Windows: GetTempPathW() a _wopen(), cesta v UTF-8,
 * takže funguje i dočasný adresář s diakritikou; jinde TMPDIR nebo /tmp
 * a mkstemps()). Soubor je prázdný a zavřený, obsah zapisuje a čte panel API.
 *
 * @param[out] out_path Buffer pro výslednou cestu v UTF-8 (min. 512 bajtů).
 * @param path_size     Velikost bufferu.
 * @return true při úspěchu, false při chybě (soubor nevznikl).
 */
extern bool dnd_make_temp_mzf ( char *out_path, size_t path_size );


/**
 * @brief Uloží soubor session do MZF na @p path (panel_*_get_file_mzf podle FS typu session).
 *
 * Quick Disk (médium se testuje před `detect_result`): panel_qd_get_file()
 * (mzdsk_qd_get_mzf(): bajty 12h a 13h hlavičky se ztratí, komentář MZF =
 * 38 B z QD a nuly); chyba modelu je MZDSK_RES_DSK_ERROR s důvodem
 * v g_dnd_qd_reason (první chyba).
 *
 * @param s    Zdrojová session.
 * @param idx  Index souboru v panelu (u Quick Disku pořadí od 0).
 * @param path Cílová cesta MZF (přepíše se).
 * @return MZDSK_RES_OK; MZDSK_RES_INVALID_PARAM pro index mimo rozsah nebo FS
 *         bez souborů; jinak chyba exportu.
 */
extern en_MZDSK_RES dnd_get_to_mzf ( st_MZDISK_SESSION *s, int idx, const char *path );


/**
 * @brief Volání panel_*_put_file_mzf podle FS typu session.
 *
 * Quick Disk (médium se testuje před `detect_result`): dnd_qd_put() bez Auto
 * rename, jméno z hlavičky MZF beze změny.
 *
 * @param s        Cílová session.
 * @param path     Cesta k MZF.
 * @param cpm_user Cílová CP/M user oblast (0-15). Použije se jen pokud
 *                 je cíl CP/M; pro FSMZ/MRS/QD se ignoruje.
 * @return Výsledek zápisu, MZDSK_RES_FILE_EXISTS při konfliktu jmen.
 * @post Po úspěchu je jméno v evidenci běžící dávky (dnd_batch_note()).
 */
extern en_MZDSK_RES dnd_put_mzf ( st_MZDISK_SESSION *s, const char *path,
                                  uint8_t cpm_user );


/**
 * @brief Vyřeší target CP/M user pro konkrétní přenos.
 *
 * @param target_cpm_user Požadovaná hodnota z volajícího (-1 = auto, 0-15 = explicit).
 * @param src Zdrojová session (pro auto režim při src=CPM vezme file user).
 * @param src_index Index souboru ve zdroji.
 * @return Finální 0-15 user.
 */
extern uint8_t dnd_resolve_cpm_user ( int target_cpm_user,
                                      st_MZDISK_SESSION *src, int src_index );


/**
 * @brief Volání panel_*_delete_file podle FS typu session.
 *
 * Pro Quick Disk vrací MZDSK_RES_INVALID_PARAM: soubory z něj maže plán
 * přesunu najednou (dnd_plan_execute(), mzdsk_qd_delete()).
 */
extern en_MZDSK_RES dnd_delete_file ( st_MZDISK_SESSION *s, int idx );


/**
 * @brief Přidá ke jménu v MZF hlavičce příponu "~N" (jen v paměti).
 *
 * Najde první 0Dh (terminátor) v poli jména a vloží "~N" před něj (nebo na
 * konec, když terminátor není); když se výsledek nevejde do
 * MZF_FILE_NAME_LENGTH, jméno se zkrátí od konce. Zbytek pole se vyplní 0Dh.
 * Jméno MZF je v Sharp MZ ASCII: vlnovka se zapíše jako sharpmz_cnv_to ( '~' )
 * (0x94 v sadě EU, výchozí pro jména FSMZ; ASCII 0x7E je v Sharp MZ ASCII jiný
 * znak, bug 2026-12-15-001), číslice 0x30-0x39 jsou s ASCII shodné.
 *
 * Používá se jen pro FSMZ cíl. CP/M a MRS import jméno z hlavičky
 * zkracuje na 8.3, takže tam se přejmenovává v jménu cílového FS
 * (viz put_file_renamed()).
 *
 * @param[in,out] hdr Hlavička MZF; mění se jen pole jména.
 * @param suffix_n    Číslo přípony (1 až DND_RENAME_MAX).
 * @return true při úspěchu; false, když se přípona nevejde do bufferu nebo do jména.
 */
extern bool dnd_mzf_name_suffix ( st_MZF_HEADER *hdr, int suffix_n );


/**
 * @brief Přečte hlavičku MZF souboru (128 B beze změny pořadí bajtů).
 * @param mzf_path Cesta k MZF souboru.
 * @param[out] out Hlavička; při chybě nedefinovaná.
 * @return true při úspěchu, false při chybě otevření nebo čtení.
 */
extern bool dnd_mzf_read_header ( const char *mzf_path, st_MZF_HEADER *out );


/**
 * @brief Přepíše hlavičku existujícího MZF souboru, tělo zůstane.
 * @param mzf_path Cesta k MZF souboru.
 * @param hdr      Hlavička, jak ji vrátila dnd_mzf_read_header() (případně se změněným jménem).
 * @return true při úspěchu, false při chybě otevření nebo zápisu.
 */
extern bool dnd_mzf_write_header ( const char *mzf_path, const st_MZF_HEADER *hdr );


/**
 * @brief Zjistí jméno, pod kterým import MZF zapíše soubor do CP/M nebo MRS cíle.
 *
 * Jméno se odvozuje stejně jako v importu, aby Overwrite i Rename pracovaly se
 * jménem, které import skutečně použije:
 * - CP/M: mzdsk_cpm_mzf_decode() jako panel_cpm_put_file_mzf_ex() (u ftype 0x22
 *   pevný tvar 8.3 z bajtů 0-7 a 9-11, jinak jméno v Sharp MZ ASCII rozdělené
 *   na poslední tečce),
 * - MRS: panel_mrs_mzf_name83() jako panel_mrs_put_file_mzf_ex().
 *
 * @param dst       Cílová session.
 * @param mzf_path  Cesta k dočasnému MZF.
 * @param[out] out  Jméno a přípona bez výplně.
 * @return MZDSK_RES_OK; MZDSK_RES_INVALID_PARAM pro jiný FS cíle; jinak chyba
 *         čtení MZF nebo dekódování.
 */
extern en_MZDSK_RES dnd_target_name83 ( const st_MZDISK_SESSION *dst, const char *mzf_path,
                                        st_DND_NAME83 *out );


/**
 * @brief Sestaví klíč evidence dávky ze jména 8.3 v CP/M nebo MRS cíli.
 *
 * @param type     MZDSK_FS_CPM nebo MZDSK_FS_MRS (MRS příponu a user nepoužije).
 * @param name     Jméno bez výplně.
 * @param ext      Přípona bez výplně (může být prázdná).
 * @param cpm_user Cílový CP/M user (0-15).
 * @param[out] key Klíč.
 */
extern void dnd_name83_key ( en_MZDSK_FS_TYPE type, const char *name, const char *ext, uint8_t cpm_user,
                             st_DND_NAME_KEY *key );


/**
 * @brief Sestaví klíč evidence dávky pro jméno, pod kterým se položka zapisuje do cíle.
 *
 * Jméno odvozuje stejně jako zápis a dnd_delete_conflict(): FSMZ a Quick
 * Disk z hlavičky MZF, CP/M item_name83(), MRS item_mrs_fname().
 *
 * @param dst      Cílová session (FSMZ, CP/M, MRS nebo Quick Disk).
 * @param imp      Položka importu, nebo NULL (drag and drop).
 * @param mzf_path Dočasný MZF (u položky se zadaným jménem se nepoužije).
 * @param cpm_user Cílový CP/M user (0-15).
 * @param[out] key Klíč.
 * @return false, když jméno nejde zjistit (čtení MZF, jiný FS).
 */
extern bool dnd_item_name_key ( const st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp, const char *mzf_path,
                                uint8_t cpm_user, st_DND_NAME_KEY *key );


/**
 * @brief Zapíše položku do CP/M nebo MRS cíle pod zadaným jménem 8.3.
 *
 * Surová položka (DND_IMPORT_RAW_NAMED) jde přes panel_cpm_put_file() nebo
 * panel_mrs_put_file() ze souboru v počítači, ostatní (MZF, i drag and drop
 * s @p imp NULL) přes panel_cpm_put_file_mzf_ex() nebo panel_mrs_put_file_mzf_ex()
 * z dočasného MZF. Surová položka s nenulovým `cpm_attrs` dostane v cíli CP/M
 * po zápisu tyto atributy (mzdsk_cpm_set_attributes()).
 *
 * @param dst      Cílová session.
 * @param imp      Položka importu (i surová položka drag and drop, dnd_raw_prepare()),
 *                 nebo NULL (drag and drop přes MZF).
 * @param mzf_path Dočasný MZF (u surové položky se nepoužije).
 * @param cpm_user Cílový CP/M user (0-15).
 * @param name     Jméno bez výplně.
 * @param ext      Přípona bez výplně (může být prázdná).
 * @return Výsledek zápisu, u surové položky CP/M s atributy výsledek jejich nastavení
 *         (soubor pak v cíli je); MZDSK_RES_INVALID_PARAM pro FSMZ a jiné FS.
 * @post Po úspěchu je @p name v evidenci běžící dávky (dnd_batch_note()).
 */
extern en_MZDSK_RES dnd_put_item_as ( st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp, const char *mzf_path,
                                      uint8_t cpm_user, const char *name, const char *ext );


/**
 * @brief Smaže v cíli existující soubor, který by import MZF přepsal (Overwrite).
 *
 * Jméno hledá stejně jako import do cílového FS:
 * - FSMZ: jméno z MZF hlavičky, fsmz_unlink_file() s force (i zamčený soubor),
 * - CP/M: jméno z dnd_target_name83() v user @p cpm_user, do kterého import zapisuje,
 * - MRS: soubor se stejným jménem z panel_mrs_mzf_name83() bez ohledu na
 *   příponu (stejné pravidlo jedinečnosti jako fsmrs_write_file()).
 *
 * U položky importu se zadaným jménem (CP/M, MRS) se hledá toto jméno.
 *
 * @param dst      Cílová session.
 * @param mzf_path Cesta k dočasnému MZF.
 * @param cpm_user Cílový CP/M user (0-15); pro FSMZ a MRS se nepoužije.
 * @param imp      Položka importu z počítače, nebo NULL (drag and drop).
 * @return MZDSK_RES_OK po smazání; MZDSK_RES_FILE_EXISTS pro FS bez podpory
 *         (volající přejde na Rename); jinak chyba hledání, čtení nebo mazání.
 */
extern en_MZDSK_RES dnd_delete_conflict ( st_MZDISK_SESSION *dst, const char *mzf_path,
                                          uint8_t cpm_user, const st_DND_IMPORT_ITEM *imp );


/**
 * @brief Zazálohuje paměťový obraz cílového disku (a stav MRS) před Overwrite.
 *
 * @param dst Cílová session s načteným diskem.
 * @param[out] b Záloha; při neúspěchu má `image == NULL`.
 * @return MZDSK_RES_OK; MZDSK_RES_INVALID_PARAM, když disk není v paměti
 *         (paměťový handler); MZDSK_RES_UNKNOWN_ERROR při selhání alokace.
 *
 * @post Při úspěchu musí volající zálohu uvolnit dnd_backup_free().
 */
extern en_MZDSK_RES dnd_backup_take ( const st_MZDISK_SESSION *dst, st_DND_BACKUP *b );


/**
 * @brief Vrátí cílový disk do stavu ze zálohy (obraz i stav MRS v paměti).
 *
 * Smazání a zápis souboru velikost obrazu nemění; kdyby se přesto změnila,
 * obraz se vrátí jen při stejné velikosti a funkce vrátí false.
 *
 * @param dst Cílová session, ze které záloha vznikla.
 * @param b Platná záloha z dnd_backup_take().
 * @return true = obraz (a u MRS mrs_config) vrácen; false = obraz má jinou
 *         velikost nebo disk není v paměti, nevrátí se nic (ani mrs_config).
 *
 * @pre Záloha vznikla z téže session a nebyla uvolněna.
 */
extern bool dnd_backup_restore ( st_MZDISK_SESSION *dst, const st_DND_BACKUP *b );


/**
 * @brief Uvolní zálohu z dnd_backup_take() (NULL obraz je no-op).
 *
 * @param b Záloha; po návratu má `image == NULL` a `size == 0`, opakované
 *          volání je bezpečné.
 */
extern void dnd_backup_free ( st_DND_BACKUP *b );


/**
 * @brief Jméno konfliktního souboru pro dotaz, jak ho vidí cílový FS.
 *
 * U CP/M a MRS cíle "JMÉNO.EXT" z dnd_target_name83() (u CP/M exportu by jméno
 * z MZF hlavičky mělo výplň "HELLO   .TXT", u FSMZ zdroje může být delší než
 * jméno, které v cíli koliduje); netisknutelné bajty MRS jména jako '?'.
 * MRS hlídá jedinečnost jen podle jména, proto se u MRS ukáže přípona souboru,
 * který v cíli skutečně koliduje (HELLO.TXT narazí na HELLO.BIN).
 * U FSMZ cíle a při chybě jméno z MZF hlavičky (extract_mzf_ascii_name()).
 * U Quick Disku (médium QD se testuje dřív než `detect_result`, aby jméno
 * nikdy neodvodila pravidla DSK) jméno podle dnd_qd_conflict_name().
 *
 * U položky importu se zadaným jménem se ukáže toto jméno.
 *
 * @param dst       Cílová session.
 * @param mzf_path  Cesta k dočasnému MZF.
 * @param imp       Položka importu z počítače, nebo NULL (drag and drop).
 * @param[out] out  Výstup v UTF-8.
 * @param out_size  Velikost @p out.
 */
extern void dnd_conflict_name ( st_MZDISK_SESSION *dst, const char *mzf_path, const st_DND_IMPORT_ITEM *imp,
                                char *out, size_t out_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DRAGDROP_INTERNAL_H */
