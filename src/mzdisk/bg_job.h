/**
 * @file bg_job.h
 * @brief Úloha na pozadí session (defragmentace) a poslední výsledek údržby disku.
 *
 * Čisté C bez SDL: vlákna a mutexy dodává aplikace přes backend
 * (mzdisk_bg_set_backend(); GUI registruje SDL backend v app_imgui.cpp,
 * testy ruční backend nebo žádný). Bez backendu (nebo když vlákno nevznikne)
 * se funkce úlohy provede synchronně v UI vlákně a výsledek se ohlásí stejnou
 * cestou jako po běhu ve vlákně (mzdisk_bg_job_poll()).
 *
 * Životní cyklus stavu (en_MZDISK_BG_STATE):
 *   IDLE -> mzdisk_bg_job_start() -> RUNNING -> (vlákno skončí) FINISHED
 *   -> mzdisk_bg_job_poll() -> DONE -> mzdisk_bg_job_clear() -> IDLE.
 * Synchronní operace údržby (Repair, Format) zapíší výsledek přímo
 * mzdisk_bg_job_set_result() (stav DONE).
 *
 * Výsledek je jeden na session (poslední operace údržby) a ukazuje ho jen
 * karta Maintenance operace `op` (rozhoduje mzdisk_maint_card_result()):
 * nahradí ho další operace údržby
 * (mzdisk_bg_job_start() nebo mzdisk_bg_job_set_result()), zahodí ho
 * načtení jiného disku (mzdisk_bg_job_clear()); zápisy v adresáři
 * (Put, Delete, ...) ho nemění. Výsledek Check Extents CP/M sem nepatří
 * (`st_PANEL_CPM_DATA::check`).
 *
 * @par Vlákna a zamykání:
 * Všechny funkce kromě funkce úlohy a jejího log callbacku volá jen UI
 * vlákno. Pracovní vlákno volá jen funkci úlohy nad `disc` a připisuje do
 * logu přes log callback. `state`, `result`, `log`, `log_len` a průběh
 * (`has_progress`, `progress_done`, `progress_total`) se během běhu
 * čtou a píší pod mutexem úlohy (ne atomikem: hlavičku includují C++
 * soubory, `_Atomic` v C++17 nejde). Ostatní členy mění jen UI vlákno,
 * a to jen když úloha neběží.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_BG_JOB_H
#define MZDISK_BG_JOB_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include "libs/mzdsk_global/mzdsk_global.h"


/**
 * @brief Kapacita logu úlohy v bajtech včetně koncové nuly.
 *
 * Log drží konec průběhu: když se nová zpráva nevejde, zahodí se nejstarší
 * celé řádky (zpráva delší než kapacita se zkrátí na svůj konec).
 */
#define MZDISK_BG_JOB_LOG_MAX 4096

/** @brief Maximální velikost argumentů úlohy v bajtech (kopírují se do úlohy při startu). */
#define MZDISK_BG_JOB_ARGS_MAX 256


/**
 * @brief Operace údržby disku, ke které patří úloha nebo výsledek.
 */
typedef enum en_MZDISK_MAINT_OP {
    MZDISK_MAINT_OP_NONE = 0,   /**< Žádná operace (úloha bez výsledku). */
    MZDISK_MAINT_OP_REPAIR,     /**< Repair DINFO (FSMZ, synchronní). */
    MZDISK_MAINT_OP_DEFRAG,     /**< Defragmentace (FSMZ, CP/M, MRS; úloha na pozadí). */
    MZDISK_MAINT_OP_FORMAT      /**< Format File Area (synchronní). */
} en_MZDISK_MAINT_OP;


/**
 * @brief Stav úlohy (`st_MZDISK_BG_JOB::state`).
 */
typedef enum en_MZDISK_BG_STATE {
    MZDISK_BG_IDLE = 0,     /**< Žádná úloha ani výsledek. */
    MZDISK_BG_RUNNING,      /**< Funkce úlohy běží (nebo režim snímků s vynuceným během). */
    MZDISK_BG_FINISHED,     /**< Funkce úlohy skončila, vlákno čeká na sloučení (mzdisk_bg_job_poll()). */
    MZDISK_BG_DONE          /**< Výsledek je k dispozici (`result`), vlákno je sloučené. */
} en_MZDISK_BG_STATE;


/**
 * @brief Log callback úlohy: připíše zprávu do logu úlohy.
 *
 * Typ je shodný s progress callbacky knihoven (mzdsk_cpm_defrag_cb_t,
 * fsmrs_defrag_cb_t, fsmz_tool_defrag_cb_t), takže ho funkce úlohy předá
 * knihovně přímo.
 *
 * @param message  Zpráva (NUL-terminated, typicky zakončená '\n').
 * @param log_data Ukazatel předaný funkci úlohy (úloha); neprůhledný.
 */
typedef void ( *mzdisk_bg_log_fn_t ) ( const char *message, void *log_data );


/**
 * @brief Funkce úlohy na pozadí.
 *
 * Běží v pracovním vlákně (nebo synchronně v UI vlákně). Smí sahat jen na
 * @p disc a na kopii argumentů @p args; průběh hlásí přes @p log.
 *
 * @param disc     Disk session; po dobu běhu ho nikdo jiný nečte ani nepíše.
 * @param args     Kopie argumentů v úloze (`st_MZDISK_BG_JOB::args`); zarovnání
 *                 není zaručené, funkce si je má zkopírovat (memcpy).
 * @param log      Log callback úlohy; nesmí být NULL.
 * @param log_data Data pro @p log.
 * @return Výsledek operace (uloží se do `st_MZDISK_BG_JOB::result`).
 */
typedef en_MZDSK_RES ( *mzdisk_bg_job_fn_t ) ( st_MZDSK_DISC *disc, const void *args,
                                              mzdisk_bg_log_fn_t log, void *log_data );


/**
 * @brief Backend vláken a mutexů (dodává aplikace, např. SDL).
 *
 * Všechny ukazatele musí být platné (žádný NULL), ukazatel na backend musí
 * žít do konce používání úloh.
 */
typedef struct st_MZDISK_BG_BACKEND {
    void *( *thread_start ) ( int ( *entry ) ( void * ), void *arg );   /**< Spustí vlákno s @p entry; NULL = vlákno nevzniklo. */
    void  ( *thread_wait ) ( void *thread );                            /**< Počká na konec vlákna a uvolní ho. */
    void *( *mutex_create ) ( void );                                   /**< Vytvoří mutex; NULL = chyba. */
    void  ( *mutex_lock ) ( void *m );                                  /**< Zamkne mutex. */
    void  ( *mutex_unlock ) ( void *m );                                /**< Odemkne mutex. */
    void  ( *mutex_destroy ) ( void *m );                               /**< Zruší mutex. */
} st_MZDISK_BG_BACKEND;


/**
 * @brief Úloha na pozadí session a poslední výsledek údržby disku.
 *
 * Člen `st_MZDISK_SESSION::job`. Drží běžící úlohu (defragmentace) a po
 * jejím skončení výsledek; synchronní operace údržby do ní zapisují výsledek
 * mzdisk_bg_job_set_result().
 *
 * @par Invarianty:
 * - `state` je hodnota en_MZDISK_BG_STATE.
 * - `thread != NULL` jen ve stavech RUNNING a FINISHED (vlákno nesloučené).
 * - `log` je vždy ukončený nulou, `0 <= log_len <= MZDISK_BG_JOB_LOG_MAX - 1`;
 *   obsahuje konec všech zpráv od startu (nejstarší řádky se při přetečení zahazují).
 * - `has_progress == true` právě když některá zpráva od posledního vynulování
 *   logu obsahovala "file N/M"; `progress_done`/`progress_total` jsou pak
 *   N a M z posledního takového výskytu (nezávisle na tom, zda se zpráva
 *   v logu ještě drží). Jinak jsou oba 0.
 * - `shot == true` jen ve stavu RUNNING vytvořeném mzdisk_bg_job_begin_shot().
 * - Nulová struktura (memset 0) je platná úloha ve stavu IDLE bez mutexu.
 *
 * @par Vlastnictví:
 * `mutex` vlastní úloha (vzniká líně při prvním startu s backendem, uvolní
 * ho mzdisk_bg_job_destroy()). `disc` je jen zapůjčený disk session.
 */
typedef struct st_MZDISK_BG_JOB {
    en_MZDISK_MAINT_OP op;                      /**< Operace úlohy nebo výsledku; NONE = žádná. */
    int state;                                  /**< en_MZDISK_BG_STATE; při běhu pod mutexem. */
    en_MZDSK_RES result;                        /**< Výsledek operace (platný ve stavu DONE); při běhu pod mutexem. */
    bool reported;                              /**< Výsledek už ohlásila session (last_op, mzdisk_session_poll_job()). */
    bool shot;                                  /**< Režim snímků: vynucený běh bez vlákna (mzdisk_bg_job_begin_shot()). */
    char log[MZDISK_BG_JOB_LOG_MAX];            /**< Log průběhu (anglicky, zprávy knihovny); při běhu pod mutexem. */
    int log_len;                                /**< Délka textu v `log`; při běhu pod mutexem. */
    bool has_progress;                          /**< Některá zpráva nesla "file N/M"; při běhu pod mutexem. */
    int progress_done;                          /**< N z posledního "file N/M"; při běhu pod mutexem. */
    int progress_total;                         /**< M z posledního "file N/M"; při běhu pod mutexem. */
    mzdisk_bg_job_fn_t fn;                      /**< Funkce úlohy. */
    st_MZDSK_DISC *disc;                        /**< Disk, nad kterým úloha běží (zapůjčený). */
    unsigned char args[MZDISK_BG_JOB_ARGS_MAX]; /**< Kopie argumentů funkce úlohy. */
    void *thread;                               /**< Vlákno backendu; NULL = žádné (synchronní běh nebo sloučeno). */
    void *mutex;                                /**< Mutex backendu; NULL = bez backendu (není co zamykat). */
} st_MZDISK_BG_JOB;


/**
 * @brief Nastaví backend vláken a mutexů pro všechny úlohy procesu.
 *
 * @param backend Backend; NULL = bez vláken (úlohy běží synchronně v UI
 *                vlákně). Ukazatel se ukládá, struktura musí žít dál.
 * @pre UI vlákno; žádná úloha neběží a žádná nemá mutex jiného backendu
 *      (mutex se ruší funkcí backendu platného při mzdisk_bg_job_destroy()).
 * @post Další mzdisk_bg_job_start() použije @p backend.
 */
extern void mzdisk_bg_set_backend ( const st_MZDISK_BG_BACKEND *backend );


/**
 * @brief Inicializuje úlohu do stavu IDLE bez mutexu.
 *
 * @param job Úloha; NULL = nic.
 * @pre Úloha neběží a nemá mutex (jinak by unikl - použij mzdisk_bg_job_destroy()).
 * @post state == IDLE, op == NONE, log == "", thread == NULL, mutex == NULL.
 */
extern void mzdisk_bg_job_init ( st_MZDISK_BG_JOB *job );


/**
 * @brief Spustí úlohu: zkopíruje argumenty a spustí funkci ve vlákně backendu.
 *
 * Vynuluje log a průběh, nastaví `state = RUNNING`, `result = MZDSK_RES_OK`,
 * `reported = false`. S backendem vytvoří (při prvním startu) mutex a spustí
 * vlákno; bez backendu, bez mutexu nebo když `thread_start` vrátí NULL,
 * provede funkci synchronně v UI vlákně (stav po návratu FINISHED). Výsledek
 * se v obou případech převezme mzdisk_bg_job_poll().
 *
 * @param job       Úloha.
 * @param op        Operace (pro výsledek a last_op).
 * @param fn        Funkce úlohy; nesmí být NULL.
 * @param disc      Disk, nad kterým funkce poběží (předá se funkci).
 * @param args      Argumenty funkce; smí být NULL jen při @p args_size == 0.
 * @param args_size Velikost argumentů v bajtech; nejvýš MZDISK_BG_JOB_ARGS_MAX.
 * @return true = úloha spuštěna (nebo synchronně provedena);
 *         false = neplatné argumenty, příliš velké @p args nebo úloha už běží
 *         (stav úlohy beze změny).
 * @pre UI vlákno; @p disc platný do sloučení úlohy (mzdisk_bg_job_poll()
 *      nebo mzdisk_bg_job_wait()).
 * @post Při true: mzdisk_bg_job_is_running() == true.
 */
extern bool mzdisk_bg_job_start ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, mzdisk_bg_job_fn_t fn,
                                  st_MZDSK_DISC *disc, const void *args, size_t args_size );


/**
 * @brief Zjistí, zda úloha běží (RUNNING) nebo čeká na sloučení (FINISHED).
 *
 * @param job Úloha; NULL = false.
 * @return true ve stavech RUNNING a FINISHED.
 * @note Čte stav pod mutexem. Vrátí-li false, pracovní vlákno už úlohu
 *       nemění, takže UI vlákno smí číst `state`, `result`, `op` přímo.
 */
extern bool mzdisk_bg_job_is_running ( st_MZDISK_BG_JOB *job );


/**
 * @brief Převezme skončenou úlohu: sloučí vlákno a nastaví stav DONE.
 *
 * Volá se každý snímek. Úlohu v režimu snímků (`shot`) nikdy nedokončí.
 *
 * @param job Úloha; NULL = false.
 * @return true = úloha byla ve stavu FINISHED a právě se sloučila (stav DONE);
 *         false = jinak (běží, nic neběží, už sloučeno).
 * @pre UI vlákno.
 * @post Při true: `thread == NULL`, `state == DONE`, `result` je výsledek funkce.
 */
extern bool mzdisk_bg_job_poll ( st_MZDISK_BG_JOB *job );


/**
 * @brief Blokující sloučení běžící úlohy (ukončení aplikace, zavření všech session).
 *
 * Ve stavu RUNNING nebo FINISHED počká na konec vlákna a nastaví DONE;
 * úlohu v režimu snímků jen ukončí (DONE, bez vlákna). Jinak nic.
 *
 * @param job Úloha; NULL = nic.
 * @pre UI vlákno.
 * @post mzdisk_bg_job_is_running() == false.
 * @note Blokuje UI vlákno po dobu doběhu funkce úlohy.
 */
extern void mzdisk_bg_job_wait ( st_MZDISK_BG_JOB *job );


/**
 * @brief Zapíše výsledek synchronní operace údržby (Repair, Format) bez běhu úlohy.
 *
 * @param job Úloha; NULL nebo běžící úloha = nic.
 * @param op  Operace výsledku.
 * @param res Výsledek operace.
 * @pre UI vlákno.
 * @post Pokud úloha neběžela: state == DONE, op == @p op, result == @p res,
 *       reported == false, log == "", bez průběhu.
 */
extern void mzdisk_bg_job_set_result ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, en_MZDSK_RES res );


/**
 * @brief Zahodí výsledek neběžící úlohy (nový disk v session).
 *
 * @param job Úloha; NULL nebo běžící úloha = nic.
 * @pre UI vlákno.
 * @post Pokud úloha neběžela: state == IDLE, op == NONE, log == "" bez průběhu,
 *       reported == false; mutex zůstává.
 */
extern void mzdisk_bg_job_clear ( st_MZDISK_BG_JOB *job );


/**
 * @brief Uvolní prostředky úlohy (mutex) před zrušením session.
 *
 * Běží-li úloha přesto (porušená precondition), nejdřív ji sloučí
 * mzdisk_bg_job_wait(), aby se mutex nerušil pod pracovním vláknem.
 *
 * @param job Úloha; NULL = nic.
 * @pre UI vlákno; úloha neběží.
 * @post mutex == NULL, thread == NULL; úloha jde znovu použít (mutex vznikne při startu).
 */
extern void mzdisk_bg_job_destroy ( st_MZDISK_BG_JOB *job );


/**
 * @brief Zkopíruje log úlohy (pod mutexem) do bufferu volajícího.
 *
 * @param job      Úloha; NULL = prázdný výstup.
 * @param out      Výstupní buffer; NULL = 0.
 * @param out_size Velikost bufferu včetně koncové nuly; <= 0 = 0.
 * @return Počet zkopírovaných znaků (bez nuly); výstup je vždy ukončený
 *         nulou (pokud out_size > 0). Delší log se ořízne (zůstane jeho začátek).
 * @pre UI vlákno (log smí současně psát pracovní vlákno).
 */
extern int mzdisk_bg_job_copy_log ( st_MZDISK_BG_JOB *job, char *out, int out_size );


/**
 * @brief Zjistí průběh: poslední výskyt "file N/M" ve zprávách úlohy (hlášky knihovny CP/M).
 *
 * Knihovna CP/M hlásí "Defrag: read file N/M: ..." a "Defrag: wrote file N/M: ..."
 * (mzdsk_cpm.c, mzdsk_cpm_defrag()); FSMZ a MRS takové hlášky nemají.
 * Průběh se počítá už při připsání zprávy do logu (pod mutexem), takže
 * platí i poté, co se zpráva z plného logu zahodila.
 *
 * @param job   Úloha; NULL = false.
 * @param done  Výstup N; smí být NULL.
 * @param total Výstup M; smí být NULL.
 * @return true = od posledního vynulování logu (start, set_result, clear,
 *         begin_shot, set_log) přišla aspoň jedna zpráva s "file N/M"
 *         (výstupy z poslední); false = žádná (výstupy beze změny).
 * @pre UI vlákno (průběh smí současně psát pracovní vlákno; čte se pod mutexem).
 */
extern bool mzdisk_bg_job_progress ( st_MZDISK_BG_JOB *job, int *done, int *total );


/**
 * @brief Režim snímků: nastaví úlohu jako běžící bez vlákna s daným logem.
 *
 * mzdisk_bg_job_poll() takovou úlohu nikdy nedokončí; ukončí ji jen
 * mzdisk_bg_job_wait().
 *
 * @param job Úloha; NULL nebo běžící úloha = nic.
 * @param op  Operace (typicky MZDISK_MAINT_OP_DEFRAG).
 * @param log Text logu; NULL = prázdný (delší než kapacita logu zůstane
 *            jen svým koncem).
 * @pre UI vlákno.
 * @post state == RUNNING, shot == true, thread == NULL, reported == false;
 *       průběh (mzdisk_bg_job_progress()) je z posledního "file N/M" v @p log.
 */
extern void mzdisk_bg_job_begin_shot ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, const char *log );


/**
 * @brief Nahradí log neběžící úlohy daným textem (režim snímků: log k výsledku z mzdisk_bg_job_set_result()).
 *
 * @param job Úloha; NULL nebo běžící úloha = nic.
 * @param log Nový text logu; NULL = prázdný (delší než MZDISK_BG_JOB_LOG_MAX - 1
 *            zůstane jen svým koncem).
 * @pre UI vlákno.
 * @post Pokud úloha neběžela: `log` je kopie @p log, `log_len` jeho délka,
 *       průběh je z posledního "file N/M" v @p log (jinak žádný);
 *       stav, operace a výsledek beze změny.
 */
extern void mzdisk_bg_job_set_log ( st_MZDISK_BG_JOB *job, const char *log );


/**
 * @brief Věta úspěchu operace údržby pro kartu Maintenance (msgid, překládá volající přes _()).
 *
 * @param op Operace.
 * @return "DINFO repair completed successfully." (REPAIR),
 *         "Defragmentation completed successfully." (DEFRAG),
 *         "File area format completed successfully." (FORMAT);
 *         NULL pro NONE a neznámou hodnotu. Statický řetězec označený N_().
 */
extern const char *mzdisk_maint_op_ok_msgid ( en_MZDISK_MAINT_OP op );


/**
 * @brief Začátek věty selhání operace údržby (msgid, překládá volající přes _()).
 *
 * Karta za ni připojí ": " a přeložený důvod mzdisk_dlg_res_reason().
 *
 * @param op Operace.
 * @return "Repair failed", "Defragmentation failed", "Format failed";
 *         NULL pro NONE a neznámou hodnotu. Statický řetězec označený N_().
 */
extern const char *mzdisk_maint_op_fail_msgid ( en_MZDISK_MAINT_OP op );


/**
 * @brief Rozhodne, zda a jaký výsledek úlohy má ukázat karta operace údržby.
 *
 * Pravidlo (M3): výsledek patří jen kartě operace, která ho vytvořila
 * (`job->op == op`), a ukazuje se jen po dokončení (`MZDISK_BG_DONE`).
 * Běžící, čekající na sloučení nebo nečinná úloha nedává výsledek žádné
 * kartě; každou novou operaci údržby výsledek předchozí nahradí, takže po
 * Format karta defragmentace neukazuje nic.
 *
 * Čistá funkce: úlohu jen čte, zámek nebere. Volat jen z UI vlákna, když
 * úloha neběží (stav DONE zapisuje jen UI vlákno).
 *
 * @param job Úloha session; smí být NULL (pak false).
 * @param op Operace karty; MZDISK_MAINT_OP_NONE dává false.
 * @param[out] ok Při true návratu: true = operace uspěla. Smí být NULL.
 * @param[out] msgid Při true návratu: msgid věty (mzdisk_maint_op_ok_msgid()
 *             při úspěchu, jinak mzdisk_maint_op_fail_msgid(), za kterou
 *             karta připojí důvod). Smí být NULL.
 * @return true = karta má ukázat výsledek; false = nic (výstupy se nemění).
 */
extern bool mzdisk_maint_card_result ( const st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op,
                                       bool *ok, const char **msgid );


/**
 * @brief Název operace údržby pro last_op stavového řádku jako nepřeložený msgid.
 *
 * Název se rovná nadpisu karty operace na kartě Maintenance (posudek N4 D3),
 * ne textu tlačítka (msgid značí N_()). Session ho ukládá nepřeložený do
 * last_op_msg a překládá ho až mzdisk_session_last_op_text() při kreslení
 * stavového řádku (D6).
 *
 * @param op Operace.
 * @return msgid "Repair DINFO", "Defragmentation", "Format (File Area)"; ""
 *         pro NONE a neznámou hodnotu. Statický řetězec.
 */
extern const char *mzdisk_maint_op_name ( en_MZDISK_MAINT_OP op );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_BG_JOB_H */
