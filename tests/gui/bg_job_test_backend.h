/**
 * @file bg_job_test_backend.h
 * @brief Ruční backend úloh na pozadí pro testy (bez skutečných vláken).
 *
 * `thread_start` jen uloží vstupní bod a argument do volného slotu a vrátí
 * ukazatel na slot (ne-NULL); funkci úlohy spustí až test (tb_run_slot(),
 * tb_run_all()) nebo `thread_wait` (sloučení), pokud ještě neběžela.
 * `thread_wait` počítá volání. Mutex je no-op (vše běží v jednom vlákně).
 * Při `fail_start` vrací `thread_start` NULL (vlákno nevzniklo).
 *
 * Funkce jsou `static inline`, aby je šlo includovat do více testů bez
 * varování o nepoužitých funkcích.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_BG_JOB_TEST_BACKEND_H
#define MZDISK_BG_JOB_TEST_BACKEND_H

#include <stdbool.h>
#include <string.h>
#include "bg_job.h"

/** @brief Počet slotů ručního backendu (souběžně čekajících "vláken"). */
#define TB_SLOTS 8

/**
 * @brief Jedno "vlákno" ručního backendu.
 *
 * @par Invarianty: `used` = slot přidělený thread_start; `ran` = vstupní bod už proběhl.
 */
typedef struct st_TB_SLOT {
    bool used;                      /**< Slot je přidělený. */
    bool ran;                       /**< Vstupní bod už proběhl. */
    int ( *entry ) ( void * );      /**< Vstupní bod vlákna. */
    void *arg;                      /**< Argument vstupního bodu. */
} st_TB_SLOT;

/**
 * @brief Stav ručního backendu.
 */
typedef struct st_TB_STATE {
    st_TB_SLOT slots[TB_SLOTS];     /**< Sloty "vláken". */
    bool fail_start;                /**< true = thread_start vrací NULL. */
    int start_calls;                /**< Počet volání thread_start. */
    int wait_calls;                 /**< Počet volání thread_wait. */
} st_TB_STATE;

/** @brief Ukazatel na jediný stav ručního backendu (statická proměnná funkce). */
static inline st_TB_STATE *tb_state ( void )
{
    static st_TB_STATE s;
    return &s;
}

/** @brief Spustí vstupní bod slotu, pokud ještě neproběhl. @param slot Slot; NULL = nic. */
static inline void tb_run_slot_ptr ( st_TB_SLOT *slot )
{
    if ( !slot || !slot->used || slot->ran || !slot->entry ) return;
    slot->ran = true;
    slot->entry ( slot->arg );
}

/** @brief Spustí vstupní bod slotu @p i (0..TB_SLOTS-1), pokud ještě neproběhl. */
static inline void tb_run_slot ( int i )
{
    if ( i < 0 || i >= TB_SLOTS ) return;
    tb_run_slot_ptr ( &tb_state ()->slots[i] );
}

/** @brief Spustí všechny dosud neproběhlé vstupní body. */
static inline void tb_run_all ( void )
{
    for ( int i = 0; i < TB_SLOTS; i++ ) tb_run_slot ( i );
}

/** @brief thread_start: uloží vstupní bod do volného slotu; NULL při fail_start nebo bez slotu. */
static inline void *tb_thread_start ( int ( *entry ) ( void * ), void *arg )
{
    st_TB_STATE *s = tb_state ();
    s->start_calls++;
    if ( s->fail_start ) return NULL;
    for ( int i = 0; i < TB_SLOTS; i++ ) {
        if ( !s->slots[i].used ) {
            s->slots[i].used = true;
            s->slots[i].ran = false;
            s->slots[i].entry = entry;
            s->slots[i].arg = arg;
            return &s->slots[i];
        }
    }
    return NULL;
}

/** @brief thread_wait: spustí vstupní bod, pokud neproběhl, uvolní slot a počítá volání. */
static inline void tb_thread_wait ( void *thread )
{
    st_TB_STATE *s = tb_state ();
    s->wait_calls++;
    st_TB_SLOT *slot = (st_TB_SLOT *) thread;
    tb_run_slot_ptr ( slot );
    if ( slot ) memset ( slot, 0, sizeof ( *slot ) );
}

/** @brief mutex_create: vrátí nenulový zástupný ukazatel. */
static inline void *tb_mutex_create ( void )
{
    static int dummy;
    return &dummy;
}

/** @brief mutex_lock / unlock / destroy: no-op. @param m Mutex (nepoužívá se). */
static inline void tb_mutex_noop ( void *m )
{
    (void) m;
}

/** @brief Ruční backend (statická struktura funkce). */
static inline const st_MZDISK_BG_BACKEND *tb_backend ( void )
{
    static const st_MZDISK_BG_BACKEND b = {
        tb_thread_start, tb_thread_wait, tb_mutex_create,
        tb_mutex_noop, tb_mutex_noop, tb_mutex_noop
    };
    return &b;
}

/**
 * @brief Vynuluje stav ručního backendu a zaregistruje ho (mzdisk_bg_set_backend()).
 *
 * @param fail_start true = thread_start bude vracet NULL.
 */
static inline void tb_install ( bool fail_start )
{
    memset ( tb_state (), 0, sizeof ( st_TB_STATE ) );
    tb_state ()->fail_start = fail_start;
    mzdisk_bg_set_backend ( tb_backend () );
}

#endif /* MZDISK_BG_JOB_TEST_BACKEND_H */
