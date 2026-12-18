/**
 * @file test_bg_job.c
 * @brief Testy úlohy na pozadí session (bg_job.c): start, sloučení, log, průběh, režim snímků.
 *
 * Vlákna nahrazuje ruční backend (bg_job_test_backend.h) nebo žádný backend
 * (synchronní běh). Funkce úlohy v testech zapíše "a\n" a vrátí zadaný kód.
 */

#include <stdio.h>
#include <string.h>
#include "test_framework.h"

#include "bg_job.h"
#include "bg_job_test_backend.h"


/** @brief Počet volání testovací funkce úlohy. */
static int s_fn_calls = 0;
/** @brief Kód, který testovací funkce úlohy vrátí. */
static en_MZDSK_RES s_fn_result = MZDSK_RES_OK;

/**
 * @brief Testovací funkce úlohy: zapíše "a\n" do logu a vrátí s_fn_result.
 *
 * @param disc     Nepoužívá se.
 * @param args     Nepoužívá se.
 * @param log      Log callback úlohy.
 * @param log_data Data log callbacku.
 * @return s_fn_result.
 */
static en_MZDSK_RES test_job_fn ( st_MZDSK_DISC *disc, const void *args,
                                  mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    s_fn_calls++;
    log ( "a\n", log_data );
    return s_fn_result;
}

/** @brief Testovací funkce úlohy, která zapíše několik zpráv (předané v args jako řetězec). */
static en_MZDSK_RES test_job_fn_text ( st_MZDSK_DISC *disc, const void *args,
                                       mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    log ( (const char *) args, log_data );
    return MZDSK_RES_OK;
}

/** @brief Testovací funkce úlohy, která zapíše 100x řetězec 64 znaků (nad kapacitu logu). */
static en_MZDSK_RES test_job_fn_flood ( st_MZDSK_DISC *disc, const void *args,
                                        mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    char line[65];
    memset ( line, 'x', 63 );
    line[63] = '\n';
    line[64] = '\0';
    for ( int i = 0; i < 100; i++ ) log ( line, log_data );
    return MZDSK_RES_OK;
}

/**
 * @brief Testovací funkce úlohy: hlášky defragmentace CP/M pro 65 souborů (nad kapacitu logu).
 *
 * Píše "Defrag: read file N/65: ..." pro N = 1..65, řádek formátování
 * adresáře a "Defrag: wrote file N/65: ..." pro N = 1..65 (celkem přes
 * MZDISK_BG_JOB_LOG_MAX bajtů, jako knihovna CP/M u disku s 65 soubory).
 *
 * @param disc     Nepoužívá se.
 * @param args     Nepoužívá se.
 * @param log      Log callback úlohy.
 * @param log_data Data log callbacku.
 * @return MZDSK_RES_OK.
 */
static en_MZDSK_RES test_job_fn_cpm_many ( st_MZDSK_DISC *disc, const void *args,
                                           mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    char line[96];
    for ( int i = 1; i <= 65; i++ ) {
        snprintf ( line, sizeof ( line ), "Defrag: read file %d/65: FILE%02d.COM (1792 B)\n", i, i );
        log ( line, log_data );
    }
    log ( "Defrag: formatting directory\n", log_data );
    for ( int i = 1; i <= 65; i++ ) {
        snprintf ( line, sizeof ( line ), "Defrag: wrote file %d/65: FILE%02d.COM\n", i, i );
        log ( line, log_data );
    }
    return MZDSK_RES_OK;
}

/** @brief Úloha pro testy (statická, struktura má přes 4 KB). */
static st_MZDISK_BG_JOB s_job;

/** @brief Připraví úlohu a počítadla funkce. */
static void reset_job ( void )
{
    memset ( &s_job, 0, sizeof ( s_job ) );
    mzdisk_bg_job_init ( &s_job );
    s_fn_calls = 0;
    s_fn_result = MZDSK_RES_OK;
}


/** @brief Bez backendu se funkce provede synchronně; výsledek převezme poll. */
static int test_bg_job_sync_without_backend ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT_EQ_INT ( s_fn_calls, 1 );
    TEST_ASSERT ( mzdisk_bg_job_is_running ( &s_job ), "waits for poll" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll joins" );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s_job.result, MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s_job.log, "a\n" );
    TEST_ASSERT ( !mzdisk_bg_job_is_running ( &s_job ), "not running" );
    TEST_ASSERT ( !mzdisk_bg_job_poll ( &s_job ), "second poll does nothing" );
    mzdisk_bg_job_destroy ( &s_job );
    return 0;
}


/** @brief Ruční vlákno: funkce běží až po spuštění vstupního bodu, poll sloučí vlákno jednou. */
static int test_bg_job_manual_thread ( void )
{
    tb_install ( false );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT_EQ_INT ( s_fn_calls, 0 );
    TEST_ASSERT ( mzdisk_bg_job_is_running ( &s_job ), "running" );
    TEST_ASSERT ( !mzdisk_bg_job_poll ( &s_job ), "not finished yet" );
    tb_run_all ();
    TEST_ASSERT_EQ_INT ( s_fn_calls, 1 );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll joins" );
    TEST_ASSERT_EQ_INT ( tb_state ()->wait_calls, 1 );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    TEST_ASSERT ( s_job.thread == NULL, "thread released" );
    mzdisk_bg_job_destroy ( &s_job );
    mzdisk_bg_set_backend ( NULL );
    return 0;
}


/** @brief Když vlákno nevznikne, funkce proběhne synchronně a výsledek převezme poll. */
static int test_bg_job_thread_start_fails_runs_sync ( void )
{
    tb_install ( true );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT_EQ_INT ( tb_state ()->start_calls, 1 );
    TEST_ASSERT_EQ_INT ( s_fn_calls, 1 );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll joins" );
    TEST_ASSERT_EQ_INT ( tb_state ()->wait_calls, 0 );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    mzdisk_bg_job_destroy ( &s_job );
    mzdisk_bg_set_backend ( NULL );
    return 0;
}


/** @brief Druhý start během běhu se odmítne a nezmění stav. */
static int test_bg_job_refuses_second_start ( void )
{
    tb_install ( false );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT ( !mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_FORMAT, test_job_fn, NULL, NULL, 0 ), "second start" );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_DEFRAG );
    TEST_ASSERT_EQ_INT ( tb_state ()->start_calls, 1 );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );
    TEST_ASSERT_EQ_INT ( s_fn_calls, 1 );
    mzdisk_bg_job_destroy ( &s_job );
    mzdisk_bg_set_backend ( NULL );
    return 0;
}


/** @brief Argumenty nad MZDISK_BG_JOB_ARGS_MAX se odmítnou, úloha zůstane IDLE. */
static int test_bg_job_args_too_big ( void )
{
    static unsigned char big[MZDISK_BG_JOB_ARGS_MAX + 1];
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    TEST_ASSERT ( !mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL,
                                         big, sizeof ( big ) ), "start refused" );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_IDLE );
    TEST_ASSERT_EQ_INT ( s_fn_calls, 0 );
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL,
                                        big, MZDISK_BG_JOB_ARGS_MAX ), "exactly MAX passes" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );
    return 0;
}


/**
 * @brief Spustí synchronně úlohu, která zapíše @p text, a vrátí výsledek mzdisk_bg_job_progress().
 *
 * @param text  Text logu (vejde se do MZDISK_BG_JOB_ARGS_MAX).
 * @param done  Výstup N.
 * @param total Výstup M.
 * @return Výsledek mzdisk_bg_job_progress().
 */
static bool progress_of ( const char *text, int *done, int *total )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    (void) mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn_text, NULL, text, strlen ( text ) + 1 );
    (void) mzdisk_bg_job_poll ( &s_job );
    return mzdisk_bg_job_progress ( &s_job, done, total );
}


/** @brief Průběh z posledního výskytu "file N/M"; bez výskytu false. */
static int test_bg_job_progress_parse ( void )
{
    int done = -1, total = -1;
    TEST_ASSERT ( progress_of ( "Defrag: read file 65/65: BOOT.COM (128 B)\nDefrag: formatting directory\n"
                                "Defrag: wrote file 24/65: SETUP.COM\n", &done, &total ), "found" );
    TEST_ASSERT_EQ_INT ( done, 24 );
    TEST_ASSERT_EQ_INT ( total, 65 );

    done = -1; total = -1;
    TEST_ASSERT ( !progress_of ( "Defrag: reading directory\n", &done, &total ), "no numbers" );
    TEST_ASSERT_EQ_INT ( done, -1 );
    TEST_ASSERT ( !progress_of ( "Read: X.DAT (3 blocks)\n", &done, &total ), "MRS message" );
    TEST_ASSERT_EQ_INT ( total, -1 );
    return 0;
}


/**
 * @brief Log nad kapacitu drží konec po celých řádcích (100 řádků po 64 B -> posledních 63).
 *
 * Výstup mzdisk_bg_job_copy_log() do malého bufferu se ořízne na jeho velikost.
 */
static int test_bg_job_log_truncates ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn_flood, NULL, NULL, 0 ), "start" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );
    TEST_ASSERT_EQ_INT ( s_job.log_len, ( ( MZDISK_BG_JOB_LOG_MAX - 1 ) / 64 ) * 64 );
    TEST_ASSERT_EQ_INT ( (int) strlen ( s_job.log ), s_job.log_len );
    TEST_ASSERT ( s_job.log[0] == 'x' && s_job.log[s_job.log_len - 1] == '\n', "whole lines kept" );

    char out[16];
    TEST_ASSERT_EQ_INT ( mzdisk_bg_job_copy_log ( &s_job, out, (int) sizeof ( out ) ), 15 );
    TEST_ASSERT_EQ_INT ( (int) strlen ( out ), 15 );
    return 0;
}


/**
 * @brief Průběh a log při zprávách nad kapacitu logu (disk s 65 soubory).
 *
 * Průběh odpovídá poslední zprávě "file N/M", i když se začátek logu
 * zahodil; log drží konec (poslední zpráva v něm je) a začíná celým řádkem.
 */
static int test_bg_job_progress_after_log_overflow ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn_cpm_many, NULL, NULL, 0 ),
                  "start" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );

    int done = -1, total = -1;
    TEST_ASSERT ( mzdisk_bg_job_progress ( &s_job, &done, &total ), "progress found" );
    TEST_ASSERT_EQ_INT ( done, 65 );
    TEST_ASSERT_EQ_INT ( total, 65 );

    const char *last = "Defrag: wrote file 65/65: FILE65.COM\n";
    const size_t last_len = strlen ( last );
    TEST_ASSERT ( s_job.log_len <= MZDISK_BG_JOB_LOG_MAX - 1, "log within capacity" );
    TEST_ASSERT_EQ_INT ( (int) strlen ( s_job.log ), s_job.log_len );
    TEST_ASSERT ( (size_t) s_job.log_len >= last_len, "log holds the last message" );
    TEST_ASSERT_EQ_STR ( s_job.log + s_job.log_len - last_len, last );
    TEST_ASSERT ( strncmp ( s_job.log, "Defrag: ", 8 ) == 0, "log starts with a whole line" );
    mzdisk_bg_job_destroy ( &s_job );
    return 0;
}


/** @brief Průběh se vynuluje výsledkem synchronní operace a vyčištěním; set_log ho spočítá znovu. */
static int test_bg_job_progress_reset ( void )
{
    int done = -1, total = -1;
    TEST_ASSERT ( progress_of ( "Defrag: wrote file 3/9: A.COM\n", &done, &total ), "progress found" );
    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_bg_job_progress ( &s_job, &done, &total ), "set_result clears progress" );

    TEST_ASSERT ( progress_of ( "Defrag: wrote file 3/9: A.COM\n", &done, &total ), "progress found" );
    mzdisk_bg_job_clear ( &s_job );
    TEST_ASSERT ( !mzdisk_bg_job_progress ( &s_job, &done, &total ), "clear clears progress" );

    TEST_ASSERT ( progress_of ( "Defrag: wrote file 3/9: A.COM\n", &done, &total ), "progress found" );
    mzdisk_bg_job_set_log ( &s_job, "Defrag: reading directory\n" );
    TEST_ASSERT ( !mzdisk_bg_job_progress ( &s_job, &done, &total ), "set_log recomputes progress" );
    mzdisk_bg_job_set_log ( &s_job, "Defrag: read file 7/9: B.COM\n" );
    TEST_ASSERT ( mzdisk_bg_job_progress ( &s_job, &done, &total ), "set_log progress" );
    TEST_ASSERT_EQ_INT ( done, 7 );
    TEST_ASSERT_EQ_INT ( total, 9 );
    return 0;
}


/** @brief Výsledek synchronní operace: DONE, neohlášený, prázdný log. */
static int test_bg_job_set_result_sync ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    (void) mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 );
    (void) mzdisk_bg_job_poll ( &s_job );
    s_job.reported = true;

    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_REPAIR, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_REPAIR );
    TEST_ASSERT_EQ_INT ( s_job.result, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( !s_job.reported, "not reported" );
    TEST_ASSERT_EQ_STR ( s_job.log, "" );
    TEST_ASSERT ( !mzdisk_bg_job_poll ( &s_job ), "poll does nothing" );

    mzdisk_bg_job_clear ( &s_job );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_IDLE );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_NONE );
    return 0;
}


/** @brief Režim snímků: poll úlohu nikdy nedokončí, wait ano. */
static int test_bg_job_shot_never_finishes ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    mzdisk_bg_job_begin_shot ( &s_job, MZDISK_MAINT_OP_DEFRAG, "Defrag: wrote file 24/65: SETUP.COM\n" );
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT ( !mzdisk_bg_job_poll ( &s_job ), "poll does not finish" );
    }
    TEST_ASSERT ( mzdisk_bg_job_is_running ( &s_job ), "running" );
    int done = 0, total = 0;
    TEST_ASSERT ( mzdisk_bg_job_progress ( &s_job, &done, &total ), "progress from log" );
    TEST_ASSERT_EQ_INT ( done, 24 );
    mzdisk_bg_job_wait ( &s_job );
    TEST_ASSERT ( !mzdisk_bg_job_is_running ( &s_job ), "wait finishes" );
    return 0;
}


/** @brief Věty výsledku operací údržby (msgid pro _()): 3 operace x úspěch/selhání, NONE -> NULL. */
static int test_maint_op_msgids ( void )
{
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_REPAIR ), "DINFO repair completed successfully." );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_DEFRAG ), "Defragmentation completed successfully." );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_FORMAT ), "File area format completed successfully." );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_fail_msgid ( MZDISK_MAINT_OP_REPAIR ), "Repair failed" );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_fail_msgid ( MZDISK_MAINT_OP_DEFRAG ), "Defragmentation failed" );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_fail_msgid ( MZDISK_MAINT_OP_FORMAT ), "Format failed" );
    TEST_ASSERT ( mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_NONE ) == NULL, "NONE ok -> NULL" );
    TEST_ASSERT ( mzdisk_maint_op_fail_msgid ( MZDISK_MAINT_OP_NONE ) == NULL, "NONE fail -> NULL" );
    TEST_ASSERT ( mzdisk_maint_op_ok_msgid ( (en_MZDISK_MAINT_OP) 99 ) == NULL, "unknown -> NULL" );
    return 0;
}


/** @brief Anglické názvy operací pro last_op stavového řádku. */
static int test_maint_op_name ( void )
{
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_name ( MZDISK_MAINT_OP_REPAIR ), "Repair DINFO" );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_name ( MZDISK_MAINT_OP_DEFRAG ), "Defragmentation" );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_name ( MZDISK_MAINT_OP_FORMAT ), "Format (File Area)" );
    TEST_ASSERT_EQ_STR ( mzdisk_maint_op_name ( MZDISK_MAINT_OP_NONE ), "" );
    return 0;
}


/** @brief Format po defragmentaci nahradí zobrazený výsledek: op FORMAT, log defragmentace zmizí (M3). */
static int test_bg_job_format_replaces_defrag_result ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_DEFRAG );
    TEST_ASSERT_EQ_STR ( s_job.log, "a\n" );
    s_job.reported = true;

    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_FORMAT );
    TEST_ASSERT_EQ_INT ( s_job.result, MZDSK_RES_OK );
    TEST_ASSERT ( !s_job.reported, "new result to report" );
    TEST_ASSERT_EQ_STR ( s_job.log, "" );

    char out[16];
    TEST_ASSERT_EQ_INT ( mzdisk_bg_job_copy_log ( &s_job, out, (int) sizeof ( out ) ), 0 );

    /* další defragmentace nahradí výsledek Format */
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start 2" );
    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll 2" );
    TEST_ASSERT_EQ_INT ( s_job.op, MZDISK_MAINT_OP_DEFRAG );
    return 0;
}


/** @brief set_log nahradí log neběžící úlohy; běžící úlohu nezmění. */
static int test_bg_job_set_log ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, MZDSK_RES_DSK_ERROR );
    mzdisk_bg_job_set_log ( &s_job, "Defrag: reading directory\n" );
    TEST_ASSERT_EQ_STR ( s_job.log, "Defrag: reading directory\n" );
    TEST_ASSERT_EQ_INT ( s_job.log_len, (int) strlen ( "Defrag: reading directory\n" ) );
    TEST_ASSERT_EQ_INT ( s_job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s_job.result, MZDSK_RES_DSK_ERROR );

    mzdisk_bg_job_set_log ( &s_job, NULL );
    TEST_ASSERT_EQ_STR ( s_job.log, "" );
    TEST_ASSERT_EQ_INT ( s_job.log_len, 0 );

    mzdisk_bg_job_begin_shot ( &s_job, MZDISK_MAINT_OP_DEFRAG, "x\n" );
    mzdisk_bg_job_set_log ( &s_job, "y\n" );
    TEST_ASSERT_EQ_STR ( s_job.log, "x\n" );
    mzdisk_bg_job_wait ( &s_job );
    mzdisk_bg_job_set_log ( NULL, "z" );
    return 0;
}


/**
 * @brief Výsledek ukáže jen karta operace, která ho vytvořila, a jen po dokončení.
 *
 * Po Format karta defragmentace neukazuje nic (výsledek nahrazen), běžící
 * nebo nesloučená úloha nedává výsledek žádné kartě a při false se výstupy
 * nemění.
 */
static int test_maint_card_result ( void )
{
    mzdisk_bg_set_backend ( NULL );
    reset_job ();
    bool ok = true;
    const char *msgid = "sentinel";

    TEST_ASSERT ( !mzdisk_maint_card_result ( NULL, MZDISK_MAINT_OP_DEFRAG, &ok, &msgid ), "NULL job" );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, &ok, &msgid ), "idle job" );

    /* bez backendu funkce doběhne hned, ale dokud ji poll nesloučí, výsledek není */
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_job, MZDISK_MAINT_OP_DEFRAG, test_job_fn, NULL, NULL, 0 ), "start" );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, &ok, &msgid ), "not joined" );
    TEST_ASSERT ( ok, "ok unchanged" );
    TEST_ASSERT_EQ_STR ( msgid, "sentinel" );

    TEST_ASSERT ( mzdisk_bg_job_poll ( &s_job ), "poll" );
    TEST_ASSERT ( mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, &ok, &msgid ), "defrag card" );
    TEST_ASSERT ( ok, "defrag ok" );
    TEST_ASSERT ( msgid == mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_DEFRAG ), "msgid defrag ok" );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_FORMAT, &ok, &msgid ), "format card shows nothing" );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_NONE, &ok, &msgid ), "NONE shows nothing" );
    TEST_ASSERT ( mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, NULL, NULL ), "NULL outputs" );

    /* Format nahradí výsledek defragmentace: karta defragmentace pak nic */
    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_DEFRAG, &ok, &msgid ), "defrag after Format shows nothing" );
    TEST_ASSERT ( mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_FORMAT, &ok, &msgid ), "format card" );
    TEST_ASSERT ( ok, "format ok" );
    TEST_ASSERT ( msgid == mzdisk_maint_op_ok_msgid ( MZDISK_MAINT_OP_FORMAT ), "msgid format ok" );

    /* selhání dává začátek věty selhání */
    mzdisk_bg_job_set_result ( &s_job, MZDISK_MAINT_OP_REPAIR, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_FORMAT, &ok, &msgid ), "format after Repair shows nothing" );
    TEST_ASSERT ( mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_REPAIR, &ok, &msgid ), "repair card" );
    TEST_ASSERT ( !ok, "repair failed" );
    TEST_ASSERT ( msgid == mzdisk_maint_op_fail_msgid ( MZDISK_MAINT_OP_REPAIR ), "msgid repair fail" );

    /* clear (načtení jiného disku) výsledek zahodí */
    mzdisk_bg_job_clear ( &s_job );
    TEST_ASSERT ( !mzdisk_maint_card_result ( &s_job, MZDISK_MAINT_OP_REPAIR, &ok, &msgid ), "nothing after clear" );
    mzdisk_bg_job_destroy ( &s_job );
    return 0;
}

int main ( void )
{
    TEST_INIT ();

    RUN_TEST ( test_bg_job_sync_without_backend );
    RUN_TEST ( test_bg_job_manual_thread );
    RUN_TEST ( test_bg_job_thread_start_fails_runs_sync );
    RUN_TEST ( test_bg_job_refuses_second_start );
    RUN_TEST ( test_bg_job_args_too_big );
    RUN_TEST ( test_bg_job_progress_parse );
    RUN_TEST ( test_bg_job_log_truncates );
    RUN_TEST ( test_bg_job_progress_after_log_overflow );
    RUN_TEST ( test_bg_job_progress_reset );
    RUN_TEST ( test_bg_job_set_result_sync );
    RUN_TEST ( test_bg_job_shot_never_finishes );
    RUN_TEST ( test_maint_op_msgids );
    RUN_TEST ( test_maint_op_name );
    RUN_TEST ( test_bg_job_format_replaces_defrag_result );
    RUN_TEST ( test_bg_job_set_log );
    RUN_TEST ( test_maint_card_result );

    TEST_SUMMARY ();
}
