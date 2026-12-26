/**
 * @file test_instance_link.c
 * @brief Testy spojení běžících programů (instance_link): vedoucí proces, předání zprávy, uvolnění po konci.
 *
 * Na POSIX posílá potomek z fork(), na Windows tentýž proces (SendMessageTimeoutW()
 * do okna vlastního vlákna zavolá proceduru okna přímo).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_framework.h"
#include "instance_link.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#endif


/** @brief Co příjem dostal. */
typedef struct st_RECEIVED {
    char *data;         /**< Kopie poslední zprávy (free()). */
    size_t size;        /**< Délka poslední zprávy. */
    int count;          /**< Počet zpráv. */
    bool accept;        /**< Odpověď odesílateli. */
} st_RECEIVED;


/** @brief Příjem zprávy: uloží kopii. @param data Zpráva. @param size Délka. @param user st_RECEIVED. @return accept. */
static bool receive ( const void *data, size_t size, void *user )
{
    st_RECEIVED *r = user;
    free ( r->data );
    r->data = malloc ( size );
    if ( r->data ) memcpy ( r->data, data, size );
    r->size = size;
    r->count++;
    return r->accept;
}


/**
 * @brief Pošle zprávu a zatím obsluhuje vedoucího.
 * @param dir  Adresář nastavení.
 * @param link Vedoucí (NULL = žádný neběží).
 * @param data Zpráva.
 * @param size Délka.
 * @return Výsledek mzdisk_instance_send().
 */
static bool send_to ( const char *dir, st_MZDISK_INSTANCE *link, const void *data, size_t size )
{
#ifdef _WIN32
    const bool ok = mzdisk_instance_send ( dir, data, size, 5000 );
    mzdisk_instance_poll ( link );
    return ok;
#else
    const pid_t pid = fork ();
    if ( pid == 0 ) _exit ( mzdisk_instance_send ( dir, data, size, 5000 ) ? 0 : 1 );
    if ( pid < 0 ) return false;
    int st = 0;
    while ( waitpid ( pid, &st, WNOHANG ) == 0 ) {
        mzdisk_instance_poll ( link );
        (void) poll ( NULL, 0, 5 );
    }
    return WIFEXITED ( st ) && WEXITSTATUS ( st ) == 0;
#endif
}


/** @brief Druhý proces nad stejným adresářem není vedoucí, nad jiným ano; po zavření vede další. */
static int test_instance_roles ( void )
{
    char a[TEST_TMP_PATH_MAX], b[TEST_TMP_PATH_MAX];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( a, sizeof ( a ), "inst_a" ) );
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( b, sizeof ( b ), "inst_b" ) );
    st_RECEIVED r = { 0 };
    st_MZDISK_INSTANCE *la = NULL, *lb = NULL, *other = NULL;
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &la ), MZDISK_INSTANCE_LEADER );
    TEST_ASSERT_NOT_NULL ( la );
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &other ), MZDISK_INSTANCE_OTHER );
    TEST_ASSERT_NULL ( other );
    /* tentýž adresář s oddělovačem na konci */
    char slash[TEST_TMP_PATH_MAX + 1];
    snprintf ( slash, sizeof ( slash ), "%s/", a );
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( slash, receive, &r, &other ), MZDISK_INSTANCE_OTHER );
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( b, receive, &r, &lb ), MZDISK_INSTANCE_LEADER );

    mzdisk_instance_close ( la );
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &la ), MZDISK_INSTANCE_LEADER );
    mzdisk_instance_close ( la );
    mzdisk_instance_close ( lb );
    mzdisk_instance_poll ( NULL );
    mzdisk_instance_close ( NULL );
    return 0;
}


/** @brief Zpráva dojde celá (i delší než buffer soketu), odmítnutí se odesílatel dozví, jiný adresář ji nedostane. */
static int test_instance_message ( void )
{
    char a[TEST_TMP_PATH_MAX], b[TEST_TMP_PATH_MAX];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( a, sizeof ( a ), "inst_msg" ) );
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( b, sizeof ( b ), "inst_none" ) );
    st_RECEIVED r = { 0 };
    r.accept = true;
    st_MZDISK_INSTANCE *l = NULL;
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &l ), MZDISK_INSTANCE_LEADER );

    TEST_ASSERT ( send_to ( a, l, "hello", 6 ), "short message" );
    TEST_ASSERT_EQ_INT ( r.count, 1 );
    TEST_ASSERT ( r.size == 6 && memcmp ( r.data, "hello", 6 ) == 0, "content" );

    const size_t big = 1500000;
    char *m = malloc ( big );
    TEST_ASSERT_NOT_NULL ( m );
    for ( size_t i = 0; i < big; i++ ) m[i] = (char) ( i * 7 + i / 251 );
    TEST_ASSERT ( send_to ( a, l, m, big ), "long message" );
    TEST_ASSERT ( r.size == big && memcmp ( r.data, m, big ) == 0, "long content" );
    free ( m );

    r.accept = false;
    TEST_ASSERT ( !send_to ( a, l, "no", 3 ), "refused message" );
    TEST_ASSERT_EQ_INT ( r.count, 3 );

    TEST_ASSERT ( !send_to ( b, l, "x", 2 ), "nobody leads the other folder" );
    TEST_ASSERT_EQ_INT ( r.count, 3 );
    mzdisk_instance_close ( l );
    TEST_ASSERT ( !send_to ( a, NULL, "x", 2 ), "the leader is gone" );
    free ( r.data );
    return 0;
}


#ifdef _WIN32
/**
 * @brief Windows: poll() nevybírá zprávy skrytého okna, to dělá smyčka zpráv programu (bug 2026-12-18-006).
 *
 * Výběr PeekMessageW() jen pro skryté okno vede k tomu, že Windows po několika sekundách nečinnosti označí i viditelná
 * okna vlákna za neodpovídající. Samotný projev ověřuje `devtools/gui-harness/win_idle.py`.
 */
static int test_instance_poll_leaves_messages ( void )
{
    char a[TEST_TMP_PATH_MAX];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( a, sizeof ( a ), "inst_poll" ) );
    st_RECEIVED r = { 0 };
    st_MZDISK_INSTANCE *l = NULL;
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &l ), MZDISK_INSTANCE_LEADER );

    /* okno tohoto procesu, ne běžícího mzdisku */
    HWND window = NULL;
    DWORD pid = 0;
    while ( ( window = FindWindowExW ( HWND_MESSAGE, window, L"mzdisk-instance", NULL ) ) != NULL ) {
        (void) GetWindowThreadProcessId ( window, &pid );
        if ( pid == GetCurrentProcessId () ) break;
    }
    TEST_ASSERT ( window != NULL, "hidden window of this process" );
    TEST_ASSERT ( PostMessageW ( window, WM_APP, 1, 2 ), "post" );
    mzdisk_instance_poll ( l );
    MSG msg;
    TEST_ASSERT ( PeekMessageW ( &msg, NULL, WM_APP, WM_APP, PM_REMOVE ), "the message is left to the message loop" );
    TEST_ASSERT ( msg.hwnd == window && msg.wParam == 1 && msg.lParam == 2, "the same message" );
    mzdisk_instance_close ( l );
    return 0;
}
#else
/** @brief POSIX: po pádu vedoucího (bez zavření) vede další proces; odesílatel bez dat příjem nezastaví. */
static int test_instance_crash_and_silent_client ( void )
{
    char a[TEST_TMP_PATH_MAX];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( a, sizeof ( a ), "inst_crash" ) );
    st_RECEIVED r = { 0 };
    r.accept = true;
    st_MZDISK_INSTANCE *l = NULL;
    const pid_t pid = fork ();
    if ( pid == 0 ) _exit ( mzdisk_instance_open ( a, receive, &r, &l ) == MZDISK_INSTANCE_LEADER ? 0 : 1 );
    int st = 0;
    TEST_ASSERT ( waitpid ( pid, &st, 0 ) == pid && WIFEXITED ( st ) && WEXITSTATUS ( st ) == 0, "child led" );
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &l ), MZDISK_INSTANCE_LEADER );

    struct sockaddr_un addr;
    memset ( &addr, 0, sizeof ( addr ) );
    addr.sun_family = AF_UNIX;
    snprintf ( addr.sun_path, sizeof ( addr.sun_path ), "%.90s/mzdisk.sock", a );
    const int fd = socket ( AF_UNIX, SOCK_STREAM, 0 );
    TEST_ASSERT ( fd >= 0 && connect ( fd, (struct sockaddr *) &addr, sizeof ( addr ) ) == 0, "silent client" );
    mzdisk_instance_poll ( l );     /* vrátí se po INSTANCE_SERVE_IDLE_MS */
    TEST_ASSERT_EQ_INT ( r.count, 0 );
    close ( fd );
    TEST_ASSERT ( send_to ( a, l, "ok", 3 ), "the next message goes through" );
    mzdisk_instance_close ( l );
    free ( r.data );
    return 0;
}


/**
 * @brief POSIX: odesílatel, který posílá pomalu, ale průběžně, se dočte celý (bug 2026-12-26-001).
 *
 * Zpráva jde po čtyřech částech s pauzou 150 ms. Každá pauza je kratší než čekání na další data (250 ms),
 * celé odeslání trvá déle. Dřív vedoucí po 250 ms od začátku přestal číst a zprávu odmítl.
 */
static int test_instance_slow_sender ( void )
{
    char a[TEST_TMP_PATH_MAX];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( a, sizeof ( a ), "inst_slow" ) );
    st_RECEIVED r = { 0 };
    r.accept = true;
    st_MZDISK_INSTANCE *l = NULL;
    TEST_ASSERT_EQ_INT ( mzdisk_instance_open ( a, receive, &r, &l ), MZDISK_INSTANCE_LEADER );

    static const char msg[] = "part1part2part3part4";
    const pid_t pid = fork ();
    if ( pid == 0 ) {
        struct sockaddr_un addr;
        memset ( &addr, 0, sizeof ( addr ) );
        addr.sun_family = AF_UNIX;
        snprintf ( addr.sun_path, sizeof ( addr.sun_path ), "%.90s/mzdisk.sock", a );
        const int fd = socket ( AF_UNIX, SOCK_STREAM, 0 );
        if ( fd < 0 || connect ( fd, (struct sockaddr *) &addr, sizeof ( addr ) ) != 0 ) _exit ( 2 );
        for ( int i = 0; i < 4; i++ ) {
            if ( i > 0 ) (void) poll ( NULL, 0, 150 );
            if ( send ( fd, msg + i * 5, 5, 0 ) != 5 ) _exit ( 3 );
        }
        char reply = 0;
        if ( shutdown ( fd, SHUT_WR ) != 0 || recv ( fd, &reply, 1, 0 ) != 1 ) _exit ( 4 );
        _exit ( reply == 'K' ? 0 : 5 );
    }
    TEST_ASSERT ( pid > 0, "fork" );
    int st = 0;
    while ( waitpid ( pid, &st, WNOHANG ) == 0 ) {
        mzdisk_instance_poll ( l );
        (void) poll ( NULL, 0, 5 );
    }
    TEST_ASSERT ( WIFEXITED ( st ) && WEXITSTATUS ( st ) == 0, "slow sender accepted" );
    TEST_ASSERT_EQ_INT ( r.count, 1 );
    TEST_ASSERT ( r.size == 20 && memcmp ( r.data, msg, 20 ) == 0, "whole message" );
    mzdisk_instance_close ( l );
    free ( r.data );
    return 0;
}
#endif


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_instance_roles );
    RUN_TEST ( test_instance_message );
#ifdef _WIN32
    RUN_TEST ( test_instance_poll_leaves_messages );
#else
    RUN_TEST ( test_instance_crash_and_silent_client );
    RUN_TEST ( test_instance_slow_sender );
#endif
    TEST_SUMMARY ();
}
