/**
 * @file bg_job.c
 * @brief Implementace úlohy na pozadí session (bez SDL; vlákna dodává backend).
 *
 * Viz bg_job.h: životní cyklus stavu, pravidla zamykání a záložní
 * synchronní běh bez backendu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include "bg_job.h"
#include "i18n.h"


/**
 * @brief Registrovaný backend vláken a mutexů; NULL = bez vláken (synchronní běh).
 *
 * Nastavuje mzdisk_bg_set_backend(); čte jen UI vlákno (při startu,
 * sloučení a rušení úlohy) a pracovní vlákno přes job_lock()/job_unlock().
 */
static const st_MZDISK_BG_BACKEND *s_backend = NULL;


void mzdisk_bg_set_backend ( const st_MZDISK_BG_BACKEND *backend )
{
    s_backend = backend;
}


/**
 * @brief Zamkne mutex úlohy (bez backendu nebo mutexu nic - běží se v jednom vlákně).
 *
 * @param job Úloha; nesmí být NULL.
 */
static void job_lock ( st_MZDISK_BG_JOB *job )
{
    if ( s_backend && job->mutex ) s_backend->mutex_lock ( job->mutex );
}


/**
 * @brief Odemkne mutex úlohy (protějšek job_lock()).
 *
 * @param job Úloha; nesmí být NULL.
 */
static void job_unlock ( st_MZDISK_BG_JOB *job )
{
    if ( s_backend && job->mutex ) s_backend->mutex_unlock ( job->mutex );
}


/**
 * @brief Přečte stav úlohy pod mutexem.
 *
 * @param job Úloha; nesmí být NULL.
 * @return Hodnota en_MZDISK_BG_STATE.
 */
static int job_get_state ( st_MZDISK_BG_JOB *job )
{
    job_lock ( job );
    const int st = job->state;
    job_unlock ( job );
    return st;
}


/**
 * @brief Přečte nezáporné dekadické číslo z řetězce.
 *
 * @param p     Začátek čísla.
 * @param value Výstup hodnoty (bez kontroly přetečení nad 9 číslic).
 * @return Ukazatel za číslem; == @p p, pokud tam číslice není.
 */
static const char *parse_uint ( const char *p, int *value )
{
    int v = 0;
    int digits = 0;
    while ( *p >= '0' && *p <= '9' && digits < 9 ) {
        v = v * 10 + ( *p - '0' );
        p++;
        digits++;
    }
    if ( digits > 0 ) *value = v;
    return p;
}


/**
 * @brief Najde v textu poslední výskyt "file N/M" (hlášky defragmentace CP/M).
 *
 * @param text  Text (NUL-terminated); nesmí být NULL.
 * @param done  Výstup N; mění se jen při true.
 * @param total Výstup M; mění se jen při true.
 * @return true = aspoň jeden výskyt (výstupy z posledního); false = žádný.
 */
static bool progress_scan ( const char *text, int *done, int *total )
{
    bool found = false;
    const char *p = text;
    while ( ( p = strstr ( p, "file " ) ) != NULL ) {
        p += 5;
        int d = 0, t = 0;
        const char *q = parse_uint ( p, &d );
        if ( q == p || *q != '/' ) continue;
        const char *r = parse_uint ( q + 1, &t );
        if ( r == q + 1 ) continue;
        *done = d;
        *total = t;
        found = true;
    }
    return found;
}


/**
 * @brief Vyprázdní log úlohy a vynuluje průběh (bez zamykání).
 *
 * @param job Úloha; nesmí být NULL.
 * @pre Volající drží mutex úlohy, nebo úloha neběží.
 * @post log == "", log_len == 0, has_progress == false, progress_done == progress_total == 0.
 */
static void log_reset_unlocked ( st_MZDISK_BG_JOB *job )
{
    job->log[0] = '\0';
    job->log_len = 0;
    job->has_progress = false;
    job->progress_done = 0;
    job->progress_total = 0;
}


/**
 * @brief Připíše text do logu úlohy (bez zamykání) a aktualizuje průběh.
 *
 * Průběh ("file N/M") se bere z celé zprávy ještě před případným zkrácením.
 * Log drží konec: když se zpráva nevejde, zahodí se nejstarší řádky (řez
 * za nejbližším '\n', aby log začínal celým řádkem; bez '\n' v zahazované
 * části se řeže přesně na potřebný počet bajtů). Zpráva delší než
 * kapacita nahradí celý log svým koncem.
 *
 * @param job     Úloha; nesmí být NULL.
 * @param message Text; NULL = nic.
 * @pre Volající drží mutex úlohy, nebo úloha neběží.
 * @post `log` ukončený nulou, `0 <= log_len <= MZDISK_BG_JOB_LOG_MAX - 1`,
 *       log končí koncem @p message.
 */
static void log_append_unlocked ( st_MZDISK_BG_JOB *job, const char *message )
{
    if ( !message ) return;

    int d = 0, t = 0;
    if ( progress_scan ( message, &d, &t ) ) {
        job->has_progress = true;
        job->progress_done = d;
        job->progress_total = t;
    }

    const size_t max_len = sizeof ( job->log ) - 1;
    size_t mlen = strlen ( message );
    if ( mlen == 0 ) return;
    if ( mlen >= max_len ) {
        /* zpráva sama zaplní log: zůstane její konec */
        memcpy ( job->log, message + ( mlen - max_len ), max_len );
        job->log[max_len] = '\0';
        job->log_len = (int) max_len;
        return;
    }

    size_t len = ( job->log_len > 0 ) ? (size_t) job->log_len : 0;
    if ( len + mlen > max_len ) {
        /* nejstarší řádky pryč: aspoň `need` bajtů, řez za koncem řádku */
        size_t drop = len + mlen - max_len;
        const char *nl = memchr ( job->log + drop - 1, '\n', len - ( drop - 1 ) );
        if ( nl ) drop = (size_t) ( nl - job->log ) + 1;
        memmove ( job->log, job->log + drop, len - drop );
        len -= drop;
    }
    memcpy ( job->log + len, message, mlen );
    len += mlen;
    job->log[len] = '\0';
    job->log_len = (int) len;
}


/**
 * @brief Log callback úlohy (mzdisk_bg_log_fn_t): připíše zprávu pod mutexem.
 *
 * Volá ho funkce úlohy v pracovním vlákně (nebo v UI vlákně při
 * synchronním běhu).
 *
 * @param message  Zpráva knihovny.
 * @param log_data Úloha (st_MZDISK_BG_JOB *).
 */
static void bg_job_log ( const char *message, void *log_data )
{
    st_MZDISK_BG_JOB *job = (st_MZDISK_BG_JOB *) log_data;
    if ( !job ) return;
    job_lock ( job );
    log_append_unlocked ( job, message );
    job_unlock ( job );
}


/**
 * @brief Vstupní bod pracovního vlákna: provede funkci úlohy a ohlásí konec.
 *
 * Při synchronním běhu ho volá přímo mzdisk_bg_job_start() v UI vlákně.
 *
 * @param arg Úloha (st_MZDISK_BG_JOB *).
 * @return 0.
 * @post Pod mutexem: result = výsledek funkce, state = FINISHED.
 * @note Na `fn`, `disc` a `args` sahá jen čtením; UI vlákno je během běhu nemění.
 */
static int bg_job_entry ( void *arg )
{
    st_MZDISK_BG_JOB *job = (st_MZDISK_BG_JOB *) arg;
    const en_MZDSK_RES res = job->fn ( job->disc, job->args, bg_job_log, job );
    job_lock ( job );
    job->result = res;
    job->state = MZDISK_BG_FINISHED;
    job_unlock ( job );
    return 0;
}


void mzdisk_bg_job_init ( st_MZDISK_BG_JOB *job )
{
    if ( !job ) return;
    memset ( job, 0, sizeof ( *job ) );
    job->state = MZDISK_BG_IDLE;
    job->op = MZDISK_MAINT_OP_NONE;
    job->result = MZDSK_RES_OK;
}


bool mzdisk_bg_job_start ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, mzdisk_bg_job_fn_t fn,
                           st_MZDSK_DISC *disc, const void *args, size_t args_size )
{
    if ( !job || !fn ) return false;
    if ( args_size > MZDISK_BG_JOB_ARGS_MAX ) return false;
    if ( args_size > 0 && !args ) return false;
    if ( mzdisk_bg_job_is_running ( job ) ) return false;

    /* Úloha neběží: pracovní vlákno neexistuje, členy lze psát bez zámku.
       Zápisy před thread_start jsou pro nové vlákno viditelné (start vlákna
       je synchronizační bod). */
    if ( s_backend && !job->mutex ) job->mutex = s_backend->mutex_create ();

    memset ( job->args, 0, sizeof ( job->args ) );
    if ( args_size > 0 ) memcpy ( job->args, args, args_size );
    job->op = op;
    job->fn = fn;
    job->disc = disc;
    job->result = MZDSK_RES_OK;
    job->reported = false;
    job->shot = false;
    log_reset_unlocked ( job );
    job->thread = NULL;
    job->state = MZDISK_BG_RUNNING;

    /* Bez mutexu by log a stav nešlo chránit: pak raději synchronně. */
    if ( s_backend && job->mutex ) {
        job->thread = s_backend->thread_start ( bg_job_entry, job );
    }
    if ( !job->thread ) {
        /* Záložní cesta: synchronně v UI vlákně, výsledek převezme poll jako po vlákně. */
        (void) bg_job_entry ( job );
    }
    return true;
}


bool mzdisk_bg_job_is_running ( st_MZDISK_BG_JOB *job )
{
    if ( !job ) return false;
    const int st = job_get_state ( job );
    return ( st == MZDISK_BG_RUNNING || st == MZDISK_BG_FINISHED );
}


/**
 * @brief Sloučí vlákno úlohy (je-li) a nastaví stav DONE.
 *
 * @param job Úloha ve stavu RUNNING nebo FINISHED; nesmí být NULL.
 * @pre UI vlákno; u RUNNING s vláknem blokuje do konce funkce úlohy.
 * @post thread == NULL, state == DONE, shot == false.
 */
static void job_join ( st_MZDISK_BG_JOB *job )
{
    if ( job->thread && s_backend ) {
        s_backend->thread_wait ( job->thread );
    }
    job->thread = NULL;
    job->shot = false;
    job_lock ( job );
    job->state = MZDISK_BG_DONE;
    job_unlock ( job );
}


bool mzdisk_bg_job_poll ( st_MZDISK_BG_JOB *job )
{
    if ( !job ) return false;
    if ( job_get_state ( job ) != MZDISK_BG_FINISHED ) return false;
    job_join ( job );
    return true;
}


void mzdisk_bg_job_wait ( st_MZDISK_BG_JOB *job )
{
    if ( !job ) return;
    if ( !mzdisk_bg_job_is_running ( job ) ) return;
    /* režim snímků nemá vlákno: jen ukončit; jinak počkat na vlákno
       (bez vlákna je úloha už FINISHED ze synchronního běhu) */
    job_join ( job );
}


void mzdisk_bg_job_set_result ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, en_MZDSK_RES res )
{
    if ( !job || mzdisk_bg_job_is_running ( job ) ) return;
    job->op = op;
    job->result = res;
    job->reported = false;
    job->shot = false;
    log_reset_unlocked ( job );
    job->state = MZDISK_BG_DONE;
}


void mzdisk_bg_job_clear ( st_MZDISK_BG_JOB *job )
{
    if ( !job || mzdisk_bg_job_is_running ( job ) ) return;
    job->op = MZDISK_MAINT_OP_NONE;
    job->result = MZDSK_RES_OK;
    job->reported = false;
    job->shot = false;
    log_reset_unlocked ( job );
    job->state = MZDISK_BG_IDLE;
}


void mzdisk_bg_job_destroy ( st_MZDISK_BG_JOB *job )
{
    if ( !job ) return;
    /* porušená precondition: mutex se nesmí rušit pod běžícím vláknem */
    mzdisk_bg_job_wait ( job );
    if ( job->mutex && s_backend ) s_backend->mutex_destroy ( job->mutex );
    job->mutex = NULL;
    job->thread = NULL;
}


int mzdisk_bg_job_copy_log ( st_MZDISK_BG_JOB *job, char *out, int out_size )
{
    if ( !out || out_size <= 0 ) return 0;
    out[0] = '\0';
    if ( !job ) return 0;
    job_lock ( job );
    int n = job->log_len;
    if ( n < 0 ) n = 0;
    if ( n > out_size - 1 ) n = out_size - 1;
    memcpy ( out, job->log, (size_t) n );
    out[n] = '\0';
    job_unlock ( job );
    return n;
}


bool mzdisk_bg_job_progress ( st_MZDISK_BG_JOB *job, int *done, int *total )
{
    if ( !job ) return false;
    job_lock ( job );
    const bool found = job->has_progress;
    const int last_done = job->progress_done;
    const int last_total = job->progress_total;
    job_unlock ( job );
    if ( !found ) return false;
    if ( done ) *done = last_done;
    if ( total ) *total = last_total;
    return true;
}


void mzdisk_bg_job_begin_shot ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, const char *log )
{
    if ( !job || mzdisk_bg_job_is_running ( job ) ) return;
    job->op = op;
    job->fn = NULL;
    job->disc = NULL;
    job->thread = NULL;
    job->result = MZDSK_RES_OK;
    job->reported = false;
    job->shot = true;
    log_reset_unlocked ( job );
    log_append_unlocked ( job, log );
    job->state = MZDISK_BG_RUNNING;
}


void mzdisk_bg_job_set_log ( st_MZDISK_BG_JOB *job, const char *log )
{
    if ( !job || mzdisk_bg_job_is_running ( job ) ) return;
    log_reset_unlocked ( job );
    log_append_unlocked ( job, log );
}


const char *mzdisk_maint_op_ok_msgid ( en_MZDISK_MAINT_OP op )
{
    switch ( op ) {
        case MZDISK_MAINT_OP_REPAIR: return N_ ( "DINFO repair completed successfully." );
        case MZDISK_MAINT_OP_DEFRAG: return N_ ( "Defragmentation completed successfully." );
        case MZDISK_MAINT_OP_FORMAT: return N_ ( "File area format completed successfully." );
        case MZDISK_MAINT_OP_NONE:
        default:                     return NULL;
    }
}


const char *mzdisk_maint_op_fail_msgid ( en_MZDISK_MAINT_OP op )
{
    switch ( op ) {
        case MZDISK_MAINT_OP_REPAIR: return N_ ( "Repair failed" );
        case MZDISK_MAINT_OP_DEFRAG: return N_ ( "Defragmentation failed" );
        case MZDISK_MAINT_OP_FORMAT: return N_ ( "Format failed" );
        case MZDISK_MAINT_OP_NONE:
        default:                     return NULL;
    }
}


bool mzdisk_maint_card_result ( const st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op,
                                bool *ok, const char **msgid )
{
    if ( !job || op == MZDISK_MAINT_OP_NONE || job->op != op ) return false;
    if ( job->state != MZDISK_BG_DONE ) return false;
    const bool success = ( job->result == MZDSK_RES_OK );
    const char *m = success ? mzdisk_maint_op_ok_msgid ( op ) : mzdisk_maint_op_fail_msgid ( op );
    if ( !m ) return false;
    if ( ok ) *ok = success;
    if ( msgid ) *msgid = m;
    return true;
}


const char *mzdisk_maint_op_name ( en_MZDISK_MAINT_OP op )
{
    switch ( op ) {
        case MZDISK_MAINT_OP_REPAIR: return N_ ( "Repair DINFO" );
        case MZDISK_MAINT_OP_DEFRAG: return N_ ( "Defragmentation" );
        case MZDISK_MAINT_OP_FORMAT: return N_ ( "Format (File Area)" );
        case MZDISK_MAINT_OP_NONE:
        default:                     return "";
    }
}
