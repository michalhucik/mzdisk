/**
 * @file dnd_plan.h
 * @brief Přesun souborů s Quick Diskem (Ctrl+drop) ve dvou fázích: plán a provedení.
 *
 * Používá se pro všechny dvojice, kde je zdroj nebo cíl Quick Disk; přesun
 * mezi dvěma disketami jde iterací v dragdrop.c.
 *
 * 1. Plán nic nemění. dnd_plan_begin() přečte přenášené soubory a jména
 *    v cíli, dnd_plan_next_question() řeší kolize jmen a nakonec položí nejvýš
 *    jeden dotaz na ztracené údaje za celou dávku, odpovědi přijímá
 *    dnd_plan_answer().
 * 2. dnd_plan_execute() v jednom volání bez dialogů ověří, že obě okna mají
 *    obsah jako na začátku plánu, zazálohuje obě strany, zapíše všechny
 *    soubory, přečte je zpět a porovná se zdrojem a teprve pak smaže
 *    přenesené soubory zdroje. Jakékoli selhání vrátí obě okna do stavu před
 *    přesunem: přesune se všechno, nebo nic.
 *
 * Uložení obou oken do souborů atomické není, každé okno se ukládá zvlášť.
 *
 * Všechny funkce patří do hlavního (UI) vlákna a sessions hledají přes
 * manager z dnd_init().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DND_PLAN_H
#define MZDISK_DND_PLAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dragdrop.h"
#include "dragdrop_internal.h"
#include "disk_session.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Údaje souboru, které cíl neumí vrátit (bity masky dnd_item_loss()).
 */
typedef enum en_DND_LOSS {
    DND_LOSS_EXTRA = 1 << 0,    /**< Bajty 12h a 13h hlavičky Quick Disku. */
    DND_LOSS_COMMENT = 1 << 1,  /**< Komentář (38 B hlavičky Quick Disku). */
    DND_LOSS_TYPE = 1 << 2,     /**< Typ souboru. */
    DND_LOSS_START = 1 << 3,    /**< Adresa uložení (start). */
    DND_LOSS_EXEC = 1 << 4,     /**< Adresa spuštění (exec). */
    DND_LOSS_LOCK = 1 << 5,     /**< Zámek souboru FSMZ. */
    DND_LOSS_ATTRS = 1 << 6,    /**< Atributy CP/M (R/O, SYS, ARC). */
    DND_LOSS_USER = 1 << 7,     /**< Nenulový CP/M user. */
} en_DND_LOSS;


/** @brief Počet bitů masky en_DND_LOSS. */
#define DND_LOSS_COUNT 8

/** @brief Velikost jména souboru plánu v UTF-8 včetně nuly (16 znaků Sharp MZ po nejvýš 4 bajtech). */
#define DND_PLAN_NAME_MAX 128


/** @brief Co se s položkou plánu stane při provedení. */
typedef enum en_DND_PLAN_ACTION {
    DND_PLAN_ACT_UNRESOLVED = 0,    /**< Ještě se neřešila (dnd_plan_next_question() k ní nedošla). */
    DND_PLAN_ACT_WRITE,             /**< Zapíše se pod svým jménem. */
    DND_PLAN_ACT_RENAME,            /**< Zapíše se pod jménem s příponou ~N. */
    DND_PLAN_ACT_REPLACE,           /**< Nahradí soubor, který v cíli byl před přesunem. */
    DND_PLAN_ACT_SKIP               /**< Nepřenese se a ve zdroji zůstane. */
} en_DND_PLAN_ACTION;


/** @brief Na co plán čeká (dnd_plan_next_question()). */
typedef enum en_DND_PLAN_QUESTION {
    DND_PLAN_Q_NONE = 0,    /**< Na nic; plán je připravený k dnd_plan_execute(). */
    DND_PLAN_Q_CONFLICT,    /**< Jméno položky `next` v cíli existuje: odpověď SKIP, RENAME nebo REPLACE. */
    DND_PLAN_Q_LOSS         /**< Některé údaje se ztratí, nebo ze zdroje nejde mazat: odpověď COPY nebo MOVE. */
} en_DND_PLAN_QUESTION;


/** @brief Odpověď na dotaz plánu (zrušení je dnd_plan_cancel()). */
typedef enum en_DND_PLAN_ANSWER {
    DND_PLAN_ANS_SKIP = 0,  /**< Kolize: soubor přeskočit. */
    DND_PLAN_ANS_RENAME,    /**< Kolize: uložit jako ~N. */
    DND_PLAN_ANS_REPLACE,   /**< Kolize: nahradit soubor v cíli (Overwrite, u Quick Disku Replace). */
    DND_PLAN_ANS_COPY,      /**< Ztráta: jen zkopírovat, zdroj nechat. */
    DND_PLAN_ANS_MOVE       /**< Ztráta: přesunout i se ztrátou (nejde, když je nastavený `copy_only_reason`). */
} en_DND_PLAN_ANSWER;


/** @brief Otisk obsahu jedné strany při začátku plánu. */
typedef struct st_DND_PLAN_PRINT {
    bool qd;                /**< true = Quick Disk. */
    uint32_t revision;      /**< Revize dokumentu Quick Disku, u diskety 0. */
    st_MZDISK_FS_PRINT content; /**< Otisk bajtů celého obrazu. */
} st_DND_PLAN_PRINT;


/** @brief Jedna přenášená položka. */
typedef struct st_DND_PLAN_ITEM {
    int src_index;                          /**< Index souboru ve zdroji (jako st_DND_FILE_PAYLOAD::file_indices). */
    en_DND_PLAN_ACTION action;              /**< Rozhodnutí plánu. */
    st_DND_NAME_KEY key;                    /**< Cílové jméno podle pravidel cílového FS (po přejmenování nové). */
    uint8_t mz_name[MZF_FILE_NAME_LENGTH];  /**< Cílové jméno v hlavičce MZF nebo Quick Disku (cíl FSMZ a Quick Disk). */
    st_DND_NAME83 name83;                   /**< Cílové jméno 8.3 (cíl CP/M a MRS). */
    uint8_t cpm_user;                       /**< Cílový CP/M user (0-15), jinde nepoužito. */
    uint32_t loss;                          /**< Maska en_DND_LOSS údajů, které se ztratí. */
    bool locked;                            /**< Zamčený soubor FSMZ: ze zdroje nejde smazat. */
    const char *refuse;                     /**< Proč soubor do cíle zapsat nejde (msgid, statická životnost); NULL = jde. */
    char source_name[DND_PLAN_NAME_MAX];    /**< Jméno ve zdroji (UTF-8) pro dotaz ztráty a chybový modál. */
    char conflict_name[DND_PLAN_NAME_MAX];  /**< Jméno v cíli (UTF-8) pro dotaz kolize. */
} st_DND_PLAN_ITEM;


/**
 * @brief Plán jednoho přesunu s Quick Diskem.
 *
 * Invarianty: drží jen id oken a vlastní data, žádné ukazatele na session,
 * data panelů ani zálohy; okna se hledají podle id při každém použití.
 * Položky před `next` mají rozhodnutou `action`. Neaktivní plán je celý
 * vynulovaný.
 *
 * Vlastnictví: `taken` alokuje dnd_plan_begin(), uvolňuje dnd_plan_execute()
 * nebo dnd_plan_cancel().
 */
typedef struct st_DND_PLAN {
    bool active;                            /**< Plán běží (mezi begin a execute nebo cancel). */
    uint64_t src_id;                        /**< Id zdrojové session. */
    uint64_t dst_id;                        /**< Id cílové session. */
    st_DND_PLAN_PRINT src_print;            /**< Otisk zdroje. */
    st_DND_PLAN_PRINT dst_print;            /**< Otisk cíle. */
    en_MZDSK_FS_TYPE dst_type;              /**< FS cílové diskety; u Quick Disku MZDSK_FS_UNKNOWN. */
    int dup_mode;                           /**< Režim kolizí pro nerozhodnuté položky (en_MZDSK_EXPORT_DUP_MODE). */
    bool src_findings;                      /**< Zdroj je Quick Disk s nálezy, mazat z něj nejde. */
    int count;                              /**< Počet položek. */
    int next;                               /**< První nerozhodnutá položka. */
    bool loss_answered;                     /**< Dotaz ztráty už padl. */
    bool copy;                              /**< Odpověď COPY: zdroj se nemaže. */
    const char *copy_only_reason;           /**< Proč ze zdroje nejde mazat (msgid, statická životnost); NULL = jde. */
    st_DND_NAME_KEY *taken;                 /**< Jména v cíli na začátku plánu. */
    int taken_count;                        /**< Počet jmen v `taken`. */
    st_DND_PLAN_ITEM items[DND_MAX_FILES];  /**< Položky v pořadí zdroje. */
} st_DND_PLAN;


/**
 * @brief Zjistí, které údaje souboru by se zápisem do cíle ztratily.
 *
 * Ztráta je údaj zdroje, který by zpětné čtení z cíle vrátilo jiný:
 * - cíl Quick Disk: zámek FSMZ a nenulový CP/M user (atributy CP/M přežijí
 *   v hlavičce souboru typu 22h); Quick Disk na Quick Disk nic;
 * - cíl FSMZ: bajty 12h a 13h a komentář;
 * - cíl CP/M: bajty 12h a 13h, komentář, typ jiný než 22h a adresy jiné než 0100h;
 * - cíl MRS: bajty 12h a 13h, komentář, typ jiný než 01h a atributy v hlavičce typu 22h.
 *
 * Zkrácení jména na 8.3 ani zaokrouhlení délky na záznamy nebo bloky cíle se
 * nepočítá.
 *
 * @param src       Zdrojová session.
 * @param src_index Index souboru ve zdroji.
 * @param dst       Cílová session.
 * @return Maska en_DND_LOSS; 0 i když soubor nejde přečíst.
 * @post Sessions se nemění (soubor projde dočasným MZF).
 */
extern uint32_t dnd_item_loss ( st_MZDISK_SESSION *src, int src_index, st_MZDISK_SESSION *dst );


/**
 * @brief Vypíše přeložené názvy ztracených údajů oddělené čárkou ("comment, type").
 * @param loss     Maska en_DND_LOSS; 0 = prázdný řetězec.
 * @param[out] buf Výstup v UTF-8, vždy ukončený nulou (při @p size > 0).
 * @param size     Velikost @p buf.
 */
extern void dnd_loss_text ( uint32_t loss, char *buf, size_t size );


/**
 * @brief Spočítá soubory plánu, u kterých se něco ztratí, a všechny přenášené.
 * @param plan       Plán; NULL = nuly.
 * @param[out] total Počet přenášených (nepřeskočených) souborů; nesmí být NULL.
 * @return Počet přenášených souborů s nenulovou maskou `loss`.
 */
extern int dnd_plan_loss_count ( const st_DND_PLAN *plan, int *total );


/**
 * @brief Zahájí plán přesunu: přečte zdrojové soubory, jejich ztráty a jména v cíli.
 *
 * Nic nemění. Když některý soubor nejde přečíst, plán nevznikne a chybový
 * modál cíle řekne jméno souboru a důvod (přesune se všechno, nebo nic).
 *
 * @param[out] plan       Plán; musí být neaktivní.
 * @param payload         Payload tahu, už zkontrolovaný (dnd_handle_drop()).
 * @param dst_session_id  Id cílové session.
 * @param dup_mode        Režim kolizí (en_MZDSK_EXPORT_DUP_MODE).
 * @param target_cpm_user Cílový CP/M user (0-15), nebo -1 = auto.
 * @param err_msg         Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size    Velikost @p err_msg.
 * @return MZDSK_RES_OK = plán je aktivní; jinak chyba a plán neaktivní.
 * @pre Zdroj nebo cíl je Quick Disk, obě sessions existují, nejsou
 *      zaneprázdněné a liší se.
 */
extern en_MZDSK_RES dnd_plan_begin ( st_DND_PLAN *plan, const st_DND_FILE_PAYLOAD *payload, uint64_t dst_session_id,
                                     int dup_mode, int target_cpm_user, char *err_msg, size_t err_msg_size );


/**
 * @brief Pokračuje v plánu a vrátí další dotaz pro uživatele.
 *
 * Rozhodne všechny položky, které dotaz nepotřebují: bez kolize se zapíší pod
 * svým jménem, s kolizí podle `dup_mode`. Kolize se posuzuje proti jménům
 * v cíli i proti dřívějším položkám plánu; soubor téže dávky se nikdy
 * nenahradí, položka dostane ~N. Režim Overwrite se zeptá jen u Quick Disku
 * s víc soubory kolidujícího jména. Dotaz na ztrátu přijde nejvýš jednou,
 * až po všech kolizích, a jen když se u některé nepřeskočené položky něco
 * ztratí nebo ji ze zdroje nejde smazat. Musí-li se zapsat soubor, který cíl
 * nezvládne (st_DND_PLAN_ITEM::refuse), plán se dál neptá a dnd_plan_execute()
 * ho odmítne; soubor s kolizí jména smí uživatel předtím přeskočit.
 *
 * @param plan Aktivní plán.
 * @return Druh dotazu; opakované volání bez odpovědi vrátí totéž. Neaktivní plán DND_PLAN_Q_NONE.
 * @post Sessions se nečtou ani nemění.
 */
extern en_DND_PLAN_QUESTION dnd_plan_next_question ( st_DND_PLAN *plan );


/**
 * @brief Zjistí, zda dotaz kolize smí nabídnout nahrazení souboru v cíli.
 * @param plan Aktivní plán čekající na odpověď DND_PLAN_Q_CONFLICT.
 * @return false jen u Quick Disku s víc soubory kolidujícího jména (RB2).
 */
extern bool dnd_plan_can_replace ( const st_DND_PLAN *plan );


/**
 * @brief Přijme odpověď na dotaz z dnd_plan_next_question().
 *
 * @param plan      Aktivní plán.
 * @param answer    Odpověď; u kolize SKIP, RENAME nebo REPLACE, u ztráty COPY nebo MOVE.
 * @param apply_all Jen kolize: odpověď platí i pro další kolize.
 * @return true = přijato; false = odpověď k dotazu nepatří (i MOVE, když ze
 *         zdroje nejde mazat), plán se nezmění.
 */
extern bool dnd_plan_answer ( st_DND_PLAN *plan, en_DND_PLAN_ANSWER answer, bool apply_all );


/**
 * @brief Provede plán v jednom volání bez dialogů a plán ukončí.
 *
 * Postup: kontrola, že obě okna existují, nejsou zaneprázdněná a mají obsah
 * jako na začátku plánu (jinak odmítnutí s důvodem DND_SOURCE_CHANGED_REASON,
 * u změněného cíle DND_TARGET_CHANGED_REASON; obsah oken se nemění); odmítnutí
 * souboru, který cíl nezvládne (st_DND_PLAN_ITEM::refuse), s jeho jménem; záloha
 * obou stran; zápis všech položek; zpětné čtení každé zapsané položky z obrazu
 * disku (u MRS i adresáře a FAT) a porovnání těla i údajů, které cíl podle
 * dnd_item_loss() drží; smazání přenesených položek zdroje (bez odpovědi COPY)
 * a kontrola, že ze zdroje zmizely právě ony.
 *
 * Úspěch udělá u změněných oken totéž co ostatní zápisy:
 * mzdisk_session_note_write(), přenačtení panelů a stavový řádek ("DnD Move",
 * u kopie "DnD Copy" jen v cíli). Přeskočené položky se počítají jako úspěch.
 * Jakékoli selhání vrátí bajty obou obrazů, struktury FS, revizi i dirty,
 * panely se nepřenačtou a cíl dostane chybový modál "Drag and drop failed"
 * a stavový řádek FAILED.
 *
 * @param plan         Aktivní plán bez nezodpovězeného dotazu.
 * @param err_msg      Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return MZDSK_RES_OK = všechno přeneseno; MZDSK_RES_INVALID_PARAM = odmítnuto
 *         před první změnou (i neaktivní nebo nedokončený plán); jinak chyba
 *         kroku, obě okna jsou beze změny.
 * @post Plán je neaktivní a uvolněný; zálohy jsou uvolněné.
 */
extern en_MZDSK_RES dnd_plan_execute ( st_DND_PLAN *plan, char *err_msg, size_t err_msg_size );


/**
 * @brief Zruší plán bez jakékoli změny oken a uvolní ho.
 * @param plan Plán; neaktivní = no-op, NULL = no-op.
 */
extern void dnd_plan_cancel ( st_DND_PLAN *plan );


/** @brief Místo v dnd_plan_execute(), kde se volá testovací háček. */
typedef enum en_DND_PLAN_TEST_POINT {
    DND_PLAN_TEST_WRITTEN = 0,  /**< Všechny položky jsou zapsané, zpětné čtení ještě neproběhlo (item = 0). */
    DND_PLAN_TEST_DELETE        /**< Před smazáním item-té položky diskety (od 0 v pořadí mazání). */
} en_DND_PLAN_TEST_POINT;


/**
 * @brief Testovací háček provedení plánu.
 * @param point Místo.
 * @param item  Viz en_DND_PLAN_TEST_POINT.
 * @param src   Zdrojová session.
 * @param dst   Cílová session.
 * @return false = krok předstírá selhání zápisu na disk (MZDSK_RES_DSK_ERROR).
 */
typedef bool (*dnd_plan_test_cb_t) ( en_DND_PLAN_TEST_POINT point, int item, st_MZDISK_SESSION *src,
                                     st_MZDISK_SESSION *dst );


/**
 * @brief Nastaví testovací háček (jen testy).
 * @param cb Háček, NULL = žádný.
 */
extern void dnd_plan_test_hook ( dnd_plan_test_cb_t cb );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DND_PLAN_H */
