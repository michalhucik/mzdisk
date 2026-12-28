/**
 * @file test_help_keys.c
 * @brief Testy tabulky klávesových zkratek modálu Help > Keyboard Shortcuts (help_keys).
 *
 * Ověřuje tvar tabulky (neprázdné skupiny a položky, jedinečné klávesy ve
 * skupině) a přítomnost základních zkratek a zkratek Quick Disku. Shodu s kódem, který zkratky
 * obsluhuje, test ověřit nemůže; dohledání je v reportu úkolu a v Doxygen
 * komentáři tabulky (help_keys.c).
 */

#include <string.h>
#include "test_framework.h"
#include "help_keys.h"


/** @brief Tabulka má aspoň jednu skupinu, každá s titulkem a aspoň jednou položkou. */
static int test_groups_nonempty ( void )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    TEST_ASSERT ( n > 0, "at least one group" );
    TEST_ASSERT ( groups != NULL, "groups pointer set" );
    for ( int i = 0; i < n; i++ ) {
        TEST_ASSERT ( groups[i].title != NULL && groups[i].title[0] != '\0', "group title non-empty" );
        TEST_ASSERT ( groups[i].items != NULL, "group items set" );
        TEST_ASSERT ( groups[i].count > 0, "group has items" );
    }
    return 0;
}


/** @brief Každá položka má neprázdnou klávesu i akci. */
static int test_items_nonempty ( void )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    TEST_ASSERT ( n > 0, "groups" );
    for ( int i = 0; i < n; i++ ) {
        for ( int j = 0; j < groups[i].count; j++ ) {
            const st_MZDISK_HELP_KEY *k = &groups[i].items[j];
            TEST_ASSERT ( k->keys != NULL && k->keys[0] != '\0', "keys non-empty" );
            TEST_ASSERT ( k->action != NULL && k->action[0] != '\0', "action non-empty" );
        }
    }
    return 0;
}


/** @brief V jedné skupině se tatáž klávesa neopakuje. */
static int test_keys_unique_in_group ( void )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    TEST_ASSERT ( n > 0, "groups" );
    for ( int i = 0; i < n; i++ ) {
        for ( int a = 0; a < groups[i].count; a++ ) {
            for ( int b = a + 1; b < groups[i].count; b++ ) {
                TEST_ASSERT ( strcmp ( groups[i].items[a].keys, groups[i].items[b].keys ) != 0,
                              "keys unique within group" );
            }
        }
    }
    return 0;
}


/**
 * @brief Najde klávesu v kterékoli skupině tabulky.
 *
 * @param keys Hledaný text klávesy (msgid, např. "Ctrl+O").
 * @return 1 = nalezeno, 0 = nenalezeno.
 */
static int help_has_keys ( const char *keys )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    for ( int i = 0; i < n; i++ ) {
        for ( int j = 0; j < groups[i].count; j++ ) {
            if ( strcmp ( groups[i].items[j].keys, keys ) == 0 ) return 1;
        }
    }
    return 0;
}


/** @brief Tabulka obsahuje základní zkratky F1, Ctrl+O, Ctrl+S a Ctrl+1. */
static int test_contains_core ( void )
{
    TEST_ASSERT ( help_has_keys ( "F1" ), "F1" );
    TEST_ASSERT ( help_has_keys ( "Ctrl+O" ), "Ctrl+O" );
    TEST_ASSERT ( help_has_keys ( "Ctrl+S" ), "Ctrl+S" );
    TEST_ASSERT ( help_has_keys ( "Ctrl+1" ), "Ctrl+1" );
    return 0;
}


/**
 * @brief Najde skupinu podle titulku (msgid).
 *
 * @param title Hledaný titulek skupiny.
 * @return 1 = nalezeno, 0 = nenalezeno.
 */
static int help_has_group ( const char *title )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    for ( int i = 0; i < n; i++ ) {
        if ( strcmp ( groups[i].title, title ) == 0 ) return 1;
    }
    return 0;
}


/**
 * @brief Najde akci klávesy ve skupině.
 *
 * @param title Titulek skupiny (msgid).
 * @param keys  Text klávesy (msgid).
 * @return Akce (msgid), nebo "" když skupina či klávesa chybí.
 */
static const char *help_action ( const char *title, const char *keys )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    const int n = mzdisk_help_key_groups ( &groups );
    for ( int i = 0; i < n; i++ ) {
        if ( strcmp ( groups[i].title, title ) != 0 ) continue;
        for ( int j = 0; j < groups[i].count; j++ ) {
            if ( strcmp ( groups[i].items[j].keys, keys ) == 0 ) return groups[i].items[j].action;
        }
    }
    return "";
}


/**
 * @brief Tabulka popisuje Quick Disk: Ctrl+2 a Ctrl+3 bez panelu, skupiny Track a Hexdump QD, Ctrl+kolečko, Ctrl+F, F3 a Esc.
 *
 * Obsluhu kláves (app_frame.c mzdisk_frame_tab_for_digit_media(),
 * panel_qd_track_imgui.cpp, panel_qd_hex_imgui.cpp) test neověřuje, jen
 * přítomnost položek, které na ni odkazují.
 */
static int test_contains_quick_disk ( void )
{
    TEST_ASSERT ( help_has_keys ( "Ctrl+2, Ctrl+3" ), "Ctrl+2, Ctrl+3 on a Quick Disk" );
    TEST_ASSERT ( help_has_group ( "Quick Disk Track" ), "Quick Disk Track group" );
    TEST_ASSERT ( help_has_group ( "Quick Disk Hexdump" ), "Quick Disk Hexdump group" );
    TEST_ASSERT ( help_has_keys ( "Ctrl+wheel" ), "Ctrl+wheel zoom of the track map" );
    TEST_ASSERT ( help_has_keys ( "Ctrl+F" ), "Ctrl+F find in the Quick Disk Hexdump" );
    TEST_ASSERT ( help_has_keys ( "F3, Shift+F3" ), "F3 next match" );
    /* Esc má v Hexdumpu QD dvě akce, klávesa se ale ve skupině neopakuje */
    const char *esc = help_action ( "Quick Disk Hexdump", "Esc" );
    TEST_ASSERT ( strstr ( esc, "search row" ) && strstr ( esc, "edit mode" ), "Esc closes the search row and leaves edit mode" );
    return 0;
}


/** @brief Výstupní parametr NULL je dovolený (jen počet skupin). */
static int test_null_out ( void )
{
    const st_MZDISK_HELP_KEY_GROUP *groups = NULL;
    TEST_ASSERT_EQ_INT ( mzdisk_help_key_groups ( NULL ), mzdisk_help_key_groups ( &groups ) );
    return 0;
}


/** @brief Převod na macOS: každé "Ctrl+" se změní na "⌘+", jiný text zůstane. */
static int test_keys_mac_convert ( void )
{
    char out[128];
    TEST_ASSERT_EQ_INT ( (int) mzdisk_keys_mac ( "Ctrl+O", out, sizeof ( out ) ), (int) strlen ( "\xE2\x8C\x98+O" ) );
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+O" );
    mzdisk_keys_mac ( "Ctrl+Shift+S", out, sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+Shift+S" );
    mzdisk_keys_mac ( "Ctrl+2, Ctrl+3", out, sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+2, \xE2\x8C\x98+3" );
    mzdisk_keys_mac ( "Otev\xC5\x99\xC3\xADt disk... (Ctrl+O)", out, sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Otev\xC5\x99\xC3\xADt disk... (\xE2\x8C\x98+O)" );
    mzdisk_keys_mac ( "Ctrl+\xD0\xBA\xD0\xBB\xD1\x96\xD0\xBA", out, sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+\xD0\xBA\xD0\xBB\xD1\x96\xD0\xBA" );
    /* bez "+" ani uvnitř slova se nic nemění */
    mzdisk_keys_mac ( "Alt+Up, F1, Ctrl, XCtrl+A", out, sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Alt+Up, F1, Ctrl, XCtrl+A" );
    return 0;
}


/** @brief Malý buffer: výsledek se zkrátí na celé znaky, návratová hodnota je potřebná délka. */
static int test_keys_mac_small_buffer ( void )
{
    char out[5];
    const size_t need = mzdisk_keys_mac ( "Ctrl+Ctrl+O", out, sizeof ( out ) );
    TEST_ASSERT_EQ_INT ( (int) need, 9 );
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+" );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_keys_mac ( "Ctrl+O", NULL, 0 ), 5 );
    char one[1] = { 'x' };
    mzdisk_keys_mac ( "Ctrl+O", one, sizeof ( one ) );
    TEST_ASSERT_EQ_INT ( one[0], '\0' );
    return 0;
}


/** @brief Text zkratek pro tuto platformu: na macOS převedený, jinde tentýž ukazatel. */
static int test_keys_text_platform ( void )
{
    const char *in = "Ctrl+O";
    const char *out = mzdisk_keys_text ( in );
#ifdef __APPLE__
    TEST_ASSERT_EQ_STR ( out, "\xE2\x8C\x98+O" );
#else
    TEST_ASSERT ( out == in, "unchanged pointer outside macOS" );
#endif
    TEST_ASSERT_NULL ( mzdisk_keys_text ( NULL ) );
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_groups_nonempty );
    RUN_TEST ( test_items_nonempty );
    RUN_TEST ( test_keys_unique_in_group );
    RUN_TEST ( test_contains_core );
    RUN_TEST ( test_contains_quick_disk );
    RUN_TEST ( test_null_out );
    RUN_TEST ( test_keys_mac_convert );
    RUN_TEST ( test_keys_mac_small_buffer );
    RUN_TEST ( test_keys_text_platform );
    TEST_SUMMARY();
}
