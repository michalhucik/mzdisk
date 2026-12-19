/**
 * @file test_panel_dir.c
 * @brief Testy sdíleného modelu adresáře (výběr, filtr, rozpracovaná pole hlavičky).
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "test_framework.h"
#include "panels/panel_dir.h"


/** @brief Pomocná sada: stav a výběr, 6 řádků, vše viditelné. */
typedef struct {
    st_PANEL_DIR_STATE st;
    bool sel[PANEL_DIR_MAX_ROWS];
} t_fix;

/** @brief Připraví fixture se `rows` řádky; shoda `match` (NULL = vše). */
static void fix_init ( t_fix *f, int rows, const bool *match )
{
    memset ( f, 0, sizeof ( *f ) );
    panel_dir_init ( &f->st );
    panel_dir_update_visible ( &f->st, f->sel, rows, match );
}

/** @brief Vrátí true, když je vybraný právě výčet indexů (-1 ukončuje). */
static bool sel_is ( const t_fix *f, const int *idx )
{
    bool want[PANEL_DIR_MAX_ROWS] = { false };
    for ( ; *idx >= 0; idx++ ) want[*idx] = true;
    for ( int i = 0; i < PANEL_DIR_MAX_ROWS; i++ ) {
        if ( want[i] != f->sel[i] ) return false;
    }
    return true;
}


static int test_dir_click_plain ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    f.sel[1] = f.sel[3] = true;
    panel_dir_click ( &f.st, f.sel, 4, PANEL_DIR_CLICK_PLAIN );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 4, -1 } ), "only 4" );
    TEST_ASSERT_EQ_INT ( f.st.anchor, 4 );
    return 0;
}

static int test_dir_click_ctrl_toggles ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    panel_dir_click ( &f.st, f.sel, 1, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &f.st, f.sel, 3, PANEL_DIR_CLICK_CTRL );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, 3, -1 } ), "1,3" );
    panel_dir_click ( &f.st, f.sel, 1, PANEL_DIR_CLICK_CTRL );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 3, -1 } ), "3" );
    TEST_ASSERT_EQ_INT ( f.st.anchor, 1 );
    return 0;
}

static int test_dir_click_shift_range ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    panel_dir_click ( &f.st, f.sel, 1, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &f.st, f.sel, 4, PANEL_DIR_CLICK_SHIFT );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, 2, 3, 4, -1 } ), "1-4" );
    panel_dir_click ( &f.st, f.sel, 0, PANEL_DIR_CLICK_SHIFT );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 0, 1, -1 } ), "0-1" );
    TEST_ASSERT_EQ_INT ( f.st.anchor, 1 );
    return 0;
}

static int test_dir_shift_skips_hidden ( void )
{
    const bool m[6] = { true, true, false, true, true, true };
    t_fix f; fix_init ( &f, 6, m );
    panel_dir_click ( &f.st, f.sel, 1, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &f.st, f.sel, 4, PANEL_DIR_CLICK_SHIFT );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, 3, 4, -1 } ), "1,3,4" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &f.st, f.sel ), 3 );
    return 0;
}

static int test_dir_shift_without_anchor ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    TEST_ASSERT_EQ_INT ( f.st.anchor, -1 );
    panel_dir_click ( &f.st, f.sel, 3, PANEL_DIR_CLICK_SHIFT );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 3, -1 } ), "3" );
    TEST_ASSERT_EQ_INT ( f.st.anchor, 3 );
    return 0;
}

static int test_dir_checkbox_toggles_only_row ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    panel_dir_click ( &f.st, f.sel, 1, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &f.st, f.sel, 4, PANEL_DIR_CLICK_CHECKBOX );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, 4, -1 } ), "1,4" );
    panel_dir_click ( &f.st, f.sel, 4, PANEL_DIR_CLICK_CHECKBOX );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, -1 } ), "1" );
    return 0;
}

static int test_dir_select_all_visible_only ( void )
{
    const bool m[6] = { true, false, true, false, true, true };
    t_fix f; fix_init ( &f, 6, m );
    panel_dir_select_all ( &f.st, f.sel, true );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &f.st, f.sel ), 4 );
    TEST_ASSERT ( !f.sel[1], "1 hidden" );
    TEST_ASSERT ( !f.sel[3], "3 hidden" );
    panel_dir_select_all ( &f.st, f.sel, false );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &f.st, f.sel ), 0 );
    return 0;
}

static int test_dir_filter_deselects_hidden ( void )
{
    const bool m[6] = { true, true, false, false, true, true };
    t_fix f; fix_init ( &f, 6, NULL );
    for ( int i = 0; i < 6; i++ ) f.sel[i] = true;
    panel_dir_update_visible ( &f.st, f.sel, 6, m );
    TEST_ASSERT ( !f.sel[2], "2" );
    TEST_ASSERT ( !f.sel[3], "3" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &f.st, f.sel ), 4 );
    TEST_ASSERT_EQ_INT ( f.st.visible_count, 4 );
    return 0;
}

static int test_dir_anchor_reset_when_hidden ( void )
{
    const bool m[6] = { true, true, false, true, true, true };
    t_fix f; fix_init ( &f, 6, NULL );
    panel_dir_click ( &f.st, f.sel, 2, PANEL_DIR_CLICK_PLAIN );
    TEST_ASSERT_EQ_INT ( f.st.anchor, 2 );
    panel_dir_update_visible ( &f.st, f.sel, 6, m );
    TEST_ASSERT_EQ_INT ( f.st.anchor, -1 );
    return 0;
}

static int test_dir_rows_beyond_count_hidden ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    for ( int i = 0; i < 6; i++ ) f.sel[i] = true;
    panel_dir_update_visible ( &f.st, f.sel, 3, NULL );
    TEST_ASSERT_EQ_INT ( f.st.visible_count, 3 );
    TEST_ASSERT ( !f.sel[4], "4 out of range" );
    TEST_ASSERT ( !f.st.visible[4], "4 not visible" );
    return 0;
}

static int test_dir_does_not_touch_beyond_rows ( void )
{
    /* pravidlo rozsahu: pole za max(předchozí, nový row_count) se nemění */
    t_fix f; fix_init ( &f, 4, NULL );
    f.sel[10] = true;
    panel_dir_update_visible ( &f.st, f.sel, 3, NULL );
    TEST_ASSERT ( f.sel[10], "10 untouched" );
    return 0;
}

static int test_dir_single_selected ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &f.st, f.sel ), -1 );
    f.sel[3] = true;
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &f.st, f.sel ), 3 );
    f.sel[1] = true;
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &f.st, f.sel ), -1 );
    return 0;
}

static int test_dir_context_click ( void )
{
    t_fix f; fix_init ( &f, 6, NULL );
    f.sel[1] = f.sel[3] = true;
    panel_dir_context_click ( &f.st, f.sel, 3 );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 1, 3, -1 } ), "1,3" );
    panel_dir_context_click ( &f.st, f.sel, 4 );
    TEST_ASSERT ( sel_is ( &f, (int[]) { 4, -1 } ), "4" );
    return 0;
}

static int test_dir_name_match ( void )
{
    TEST_ASSERT ( panel_dir_name_match ( "ell", "HELLO" ), "ell/HELLO" );
    TEST_ASSERT ( panel_dir_name_match ( "", "X" ), "empty" );
    TEST_ASSERT ( panel_dir_name_match ( NULL, "X" ), "NULL" );
    TEST_ASSERT ( !panel_dir_name_match ( "XYZ", "HELLO" ), "XYZ" );
    TEST_ASSERT ( panel_dir_name_match ( "a.c", "DATA.COM" ), "a.c" );
    TEST_ASSERT ( !panel_dir_name_match ( "x", NULL ), "NULL name" );
    TEST_ASSERT ( !panel_dir_name_match ( "\xC3\xA9", "\xC3\x89" ), "e/E acute exact" );
    return 0;
}

static int test_dir_hdr_commit_same_file ( void )
{
    st_PANEL_DIR_HDR_EDIT e; memset ( &e, 0, sizeof ( e ) );
    const unsigned int v[3] = { 0x01, 0xFA00, 0x0000 };
    panel_dir_hdr_sync ( &e, 2, v, 3 );
    e.value[1] = 0x1234;
    TEST_ASSERT ( panel_dir_hdr_take ( &e, 2, 1 ), "take" );
    TEST_ASSERT_EQ_UINT ( e.value[1], 0x1234 );
    TEST_ASSERT ( !panel_dir_hdr_take ( &e, 2, 1 ), "second take" );
    return 0;
}

static int test_dir_hdr_selection_change_discards ( void )
{
    st_PANEL_DIR_HDR_EDIT e; memset ( &e, 0, sizeof ( e ) );
    const unsigned int v[3] = { 0x01, 0xFA00, 0x0000 };
    const unsigned int w[3] = { 0x02, 0, 0 };
    panel_dir_hdr_sync ( &e, 2, v, 3 );
    e.value[1] = 0x1234;
    panel_dir_hdr_sync ( &e, 5, w, 3 );
    TEST_ASSERT_EQ_UINT ( e.value[1], 0 );
    TEST_ASSERT_EQ_INT ( e.file_idx, 5 );
    TEST_ASSERT ( !panel_dir_hdr_take ( &e, 5, 1 ), "nothing to commit" );
    return 0;
}

static int test_dir_hdr_take_wrong_file ( void )
{
    st_PANEL_DIR_HDR_EDIT e; memset ( &e, 0, sizeof ( e ) );
    const unsigned int v[3] = { 0x01, 0xFA00, 0x0000 };
    panel_dir_hdr_sync ( &e, 2, v, 3 );
    e.value[1] = 0x1234;
    TEST_ASSERT ( !panel_dir_hdr_take ( &e, 5, 1 ), "other file" );
    return 0;
}

static int test_dir_hdr_revert ( void )
{
    st_PANEL_DIR_HDR_EDIT e; memset ( &e, 0, sizeof ( e ) );
    const unsigned int v[3] = { 0x01, 0xFA00, 0x0000 };
    panel_dir_hdr_sync ( &e, 2, v, 3 );
    e.value[0] = 0x05;
    panel_dir_hdr_revert ( &e, 0 );
    TEST_ASSERT_EQ_UINT ( e.value[0], 0x01 );
    panel_dir_hdr_sync ( &e, -1, NULL, 0 );
    TEST_ASSERT_EQ_INT ( e.file_idx, -1 );
    return 0;
}

static int test_dir_hdr_zero_struct_loads_file0 ( void )
{
    /* nulová struktura (file_idx 0) musí při prvním sync souboru 0 hodnoty načíst */
    st_PANEL_DIR_HDR_EDIT e; memset ( &e, 0, sizeof ( e ) );
    const unsigned int v[3] = { 0x03, 0x1000, 0x2000 };
    panel_dir_hdr_sync ( &e, 0, v, 3 );
    TEST_ASSERT_EQ_UINT ( e.value[2], 0x2000 );
    TEST_ASSERT_EQ_INT ( e.count, 3 );
    return 0;
}


/** @brief Povolení akcí lišty podle počtu vybraných a zaneprázdnění (K08). */
static int test_dir_action_enabled ( void )
{
    /* výběr 0: akce nad výběrem zakázané, Put povolený */
    TEST_ASSERT ( !panel_dir_action_enabled ( PANEL_DIR_ACT_GET, 0, false ), "get 0" );
    TEST_ASSERT ( panel_dir_action_enabled ( PANEL_DIR_ACT_PUT, 0, false ), "put 0" );
    TEST_ASSERT ( panel_dir_action_enabled ( PANEL_DIR_ACT_PUT_MZF, 0, false ), "put mzf 0" );
    TEST_ASSERT ( !panel_dir_action_enabled ( PANEL_DIR_ACT_DELETE, 0, false ), "delete 0" );
    /* výběr 1: Rename ano, Attributes ne (atributy jednoho souboru jsou v detailu) */
    TEST_ASSERT ( panel_dir_action_enabled ( PANEL_DIR_ACT_RENAME, 1, false ), "rename 1" );
    TEST_ASSERT ( !panel_dir_action_enabled ( PANEL_DIR_ACT_ATTRS, 1, false ), "attrs 1" );
    TEST_ASSERT ( panel_dir_action_enabled ( PANEL_DIR_ACT_GET_MZF, 1, false ), "get mzf 1" );
    /* výběr 2: Rename ne, Attributes ano */
    TEST_ASSERT ( !panel_dir_action_enabled ( PANEL_DIR_ACT_RENAME, 2, false ), "rename 2" );
    TEST_ASSERT ( panel_dir_action_enabled ( PANEL_DIR_ACT_ATTRS, 2, false ), "attrs 2" );
    /* zaneprázdněné okno: všech 7 akcí zakázaných */
    for ( int a = 0; a < PANEL_DIR_ACT_COUNT; a++ ) {
        TEST_ASSERT ( !panel_dir_action_enabled ( a, 2, true ), "busy all false" );
    }
    TEST_ASSERT_EQ_INT ( PANEL_DIR_ACT_COUNT, 7 );
    return 0;
}

/** @brief Třístavová změna bitů Keep / Set / Clear. */
static int test_dir_tri_apply ( void )
{
    TEST_ASSERT_EQ_UINT ( panel_dir_tri_apply ( 0x01, 0x02, PANEL_DIR_TRI_SET ), 0x03 );
    TEST_ASSERT_EQ_UINT ( panel_dir_tri_apply ( 0x03, 0x01, PANEL_DIR_TRI_CLEAR ), 0x02 );
    TEST_ASSERT_EQ_UINT ( panel_dir_tri_apply ( 0x05, 0x04, PANEL_DIR_TRI_KEEP ), 0x05 );
    return 0;
}

/** @brief Lišta se vejde celá: žádné zkrácení, filtr v plné šířce. */
static int test_dir_toolbar_fit_all_labels ( void )
{
    const float sav[4] = { 120.0f, 90.0f, 80.0f, 80.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 1047.0f, 713.0f, sav, 4, 0, 105.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 0 );
    TEST_ASSERT ( f.filter_w == 200.0f, "filter 200" );
    return 0;
}

/** @brief Zkracuje se v pořadí pole, dokud se lišta nevejde. */
static int test_dir_toolbar_fit_compacts_in_order ( void )
{
    const float sav[4] = { 120.0f, 90.0f, 80.0f, 80.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 1047.0f, 883.0f, sav, 4, 0, 105.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 2 );
    TEST_ASSERT ( f.filter_w == 200.0f, "filter 200" );
    return 0;
}

/** @brief Po zkrácení všech tlačítek se zúží filtr. */
static int test_dir_toolbar_fit_narrows_filter ( void )
{
    const float sav[4] = { 50.0f, 50.0f, 50.0f, 50.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 700.0f, 600.0f, sav, 4, 0, 105.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.filter_w == 195.0f, "filter 195" );
    TEST_ASSERT ( !f.hide_label, "label stays (filter >= 160)" );
    return 0;
}

/** @brief Filtr se nezúží pod nejmenší šířku. */
static int test_dir_toolbar_fit_filter_min ( void )
{
    const float sav[4] = { 50.0f, 50.0f, 50.0f, 50.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 500.0f, 600.0f, sav, 4, 0, 105.0f, 200.0f, 160.0f, 0.0f, 160.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.filter_w == 160.0f, "filter 160" );
    return 0;
}

/**
 * @brief Nevejde se ani filtr 160: stačí skrýt popisek pravé skupiny, filtr zůstane 160.
 *
 * Levá skupina 600 - 4x50 = 400, pravá bez filtru 154 (z toho popisek 30):
 * 400 + 154 + 160 = 714 > 700, bez popisku 400 + 124 + 160 = 684 <= 700.
 */
static int test_dir_toolbar_fit_hides_label ( void )
{
    const float sav[4] = { 50.0f, 50.0f, 50.0f, 50.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 700.0f, 600.0f, sav, 4, 0, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 160.0f, "filter 160" );
    return 0;
}

/** @brief Bez popisku se filtr zúží pod 160 na zbytek: 667 - 400 - 124 = 143. */
static int test_dir_toolbar_fit_filter_below_min ( void )
{
    const float sav[4] = { 50.0f, 50.0f, 50.0f, 50.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 667.0f, 600.0f, sav, 4, 0, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 143.0f, "filter 143" );
    return 0;
}

/** @brief Filtr se nezúží pod tvrdé minimum 120 (600 - 400 - 124 = 76 -> 120). */
static int test_dir_toolbar_fit_filter_floor ( void )
{
    const float sav[4] = { 50.0f, 50.0f, 50.0f, 50.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 600.0f, 600.0f, sav, 4, 0, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 120.0f, "filter 120" );
    return 0;
}

/**
 * @brief Poslední stupeň (K07): nevejde se ani filtr na tvrdém minimu, zkrátí se i tlačítka s popiskem vždy.
 *
 * Úspory 4x50 (K01) a 3x60 (poslední stupeň), levá skupina 600, pravá 154
 * (popisek 30). Po K01 a skrytí popisku 400 + 124 + 120 = 644 > 540;
 * po dvou tlačítkách posledního stupně 280 + 124 = 404, filtr 540 - 404 = 136.
 */
static int test_dir_toolbar_fit_last_resort_icons ( void )
{
    const float sav[7] = { 50.0f, 50.0f, 50.0f, 50.0f, 60.0f, 60.0f, 60.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 540.0f, 600.0f, sav, 7, 3, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 6 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 136.0f, "filter 136" );
    TEST_ASSERT ( 600.0f - 50.0f * 4 - 60.0f * 2 + 124.0f + f.filter_w <= 540.0f, "toolbar fits" );
    return 0;
}

/** @brief Poslední stupeň se nepoužije, když se lišta vejde s filtrem nad tvrdým minimem (650 - 524 = 126). */
static int test_dir_toolbar_fit_last_resort_unused ( void )
{
    const float sav[7] = { 50.0f, 50.0f, 50.0f, 50.0f, 60.0f, 60.0f, 60.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 650.0f, 600.0f, sav, 7, 3, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 4 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 126.0f, "filter 126" );
    return 0;
}

/**
 * @brief Poslední stupeň bez popisku pravé skupiny (MRS): zkracuje, dokud se nevejde filtr na minimu.
 *
 * Levá 600 - 3x50 = 450, pravá 40: 450 + 40 + 160 = 650 > 500; po třech
 * tlačítkách posledního stupně 270 + 40 + 160 = 470 <= 500.
 */
static int test_dir_toolbar_fit_last_resort_no_label ( void )
{
    const float sav[6] = { 50.0f, 50.0f, 50.0f, 60.0f, 60.0f, 60.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 500.0f, 600.0f, sav, 6, 3, 40.0f, 200.0f, 160.0f, 0.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 6 );
    TEST_ASSERT ( !f.hide_label, "no label to hide" );
    TEST_ASSERT ( f.filter_w == 160.0f, "filter 160" );
    return 0;
}

/** @brief Velmi úzké okno: vše jako ikony, filtr na tvrdém minimu, lišta smí přetéct. */
static int test_dir_toolbar_fit_last_resort_overflow ( void )
{
    const float sav[7] = { 50.0f, 50.0f, 50.0f, 50.0f, 60.0f, 60.0f, 60.0f };
    st_PANEL_DIR_TOOLBAR_FIT f = panel_dir_toolbar_fit ( 300.0f, 600.0f, sav, 7, 3, 154.0f, 200.0f, 160.0f, 30.0f, 120.0f );
    TEST_ASSERT_EQ_INT ( f.icon_only_count, 7 );
    TEST_ASSERT ( f.hide_label, "label hidden" );
    TEST_ASSERT ( f.filter_w == 120.0f, "filter 120" );
    return 0;
}

/**
 * @brief Obecná úroveň zkracování lišty (Hexdump, Boot Sector): nejmenší počet
 *        úspor, po kterých se lišta vejde; jinak všechny.
 */
static int test_dir_toolbar_level ( void )
{
    const float sav[4] = { 60.0f, 50.0f, 80.0f, 40.0f };
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 900.0f, 900.0f, sav, 4 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 850.0f, 900.0f, sav, 4 ), 1 );
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 790.0f, 900.0f, sav, 4 ), 2 );
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 700.0f, 900.0f, sav, 4 ), 4 );
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 600.0f, 900.0f, sav, 4 ), 4 );
    /* bez pole úspor se nezkracuje nic */
    TEST_ASSERT_EQ_INT ( panel_dir_toolbar_level ( 600.0f, 900.0f, NULL, 4 ), 0 );
    return 0;
}

/** @brief Mez úzkého okna: pevné sloupce + Name 170 + detail 240 + mezera 16 (K07). */
static int test_dir_detail_narrow ( void )
{
    TEST_ASSERT ( !panel_dir_detail_narrow ( 1047.0f, 359.0f ), "1047 wide" );
    TEST_ASSERT ( !panel_dir_detail_narrow ( 785.0f, 359.0f ), "785 wide" );
    TEST_ASSERT ( panel_dir_detail_narrow ( 784.0f, 359.0f ), "784 narrow" );
    TEST_ASSERT ( panel_dir_detail_narrow ( 700.0f, 359.0f ), "700 narrow" );
    return 0;
}

/** @brief Úzká tabulka skrývá sloupce podle důležitosti, jméno (šířka 0) má zaručené místo. */
static int test_dir_hidden_columns ( void )
{
    const float w[5] = { 10.0f, 20.0f, 0.0f, 30.0f, 40.0f };    /* s odsazením 5: 15 + 25 + 35 + 45 = 120 */
    const int order[2] = { 4, 3 };
    TEST_ASSERT_EQ_INT ( (int) panel_dir_hidden_columns ( 220.0f, w, 5, 5.0f, order, 2, 100.0f ), 0 );
    TEST_ASSERT_EQ_INT ( (int) panel_dir_hidden_columns ( 219.0f, w, 5, 5.0f, order, 2, 100.0f ), 1 << 4 );
    TEST_ASSERT_EQ_INT ( (int) panel_dir_hidden_columns ( 174.0f, w, 5, 5.0f, order, 2, 100.0f ), ( 1 << 4 ) | ( 1 << 3 ) );
    /* víc skrýt nejde */
    TEST_ASSERT_EQ_INT ( (int) panel_dir_hidden_columns ( 1.0f, w, 5, 5.0f, order, 2, 100.0f ), ( 1 << 4 ) | ( 1 << 3 ) );
    TEST_ASSERT_EQ_INT ( (int) panel_dir_hidden_columns ( 1.0f, NULL, 5, 5.0f, order, 2, 100.0f ), 0 );
    return 0;
}

/** @brief Viditelnost detailu: v úzkém okně rozhoduje dočasné zapnutí, jinak volba uživatele. */
static int test_dir_detail_shown ( void )
{
    TEST_ASSERT ( panel_dir_detail_shown ( true, false, false ), "wide, pref on" );
    TEST_ASSERT ( !panel_dir_detail_shown ( false, false, true ), "wide, pref off" );
    TEST_ASSERT ( !panel_dir_detail_shown ( true, true, false ), "narrow, temp off" );
    TEST_ASSERT ( panel_dir_detail_shown ( false, true, true ), "narrow, temp on" );
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_dir_action_enabled );
    RUN_TEST ( test_dir_tri_apply );
    RUN_TEST ( test_dir_toolbar_fit_all_labels );
    RUN_TEST ( test_dir_toolbar_fit_compacts_in_order );
    RUN_TEST ( test_dir_toolbar_fit_narrows_filter );
    RUN_TEST ( test_dir_toolbar_fit_filter_min );
    RUN_TEST ( test_dir_toolbar_fit_hides_label );
    RUN_TEST ( test_dir_toolbar_fit_filter_below_min );
    RUN_TEST ( test_dir_toolbar_fit_filter_floor );
    RUN_TEST ( test_dir_toolbar_fit_last_resort_icons );
    RUN_TEST ( test_dir_toolbar_fit_last_resort_unused );
    RUN_TEST ( test_dir_toolbar_fit_last_resort_no_label );
    RUN_TEST ( test_dir_toolbar_fit_last_resort_overflow );
    RUN_TEST ( test_dir_toolbar_level );
    RUN_TEST ( test_dir_detail_narrow );
    RUN_TEST ( test_dir_detail_shown );
    RUN_TEST ( test_dir_hidden_columns );
    RUN_TEST ( test_dir_click_plain );
    RUN_TEST ( test_dir_click_ctrl_toggles );
    RUN_TEST ( test_dir_click_shift_range );
    RUN_TEST ( test_dir_shift_skips_hidden );
    RUN_TEST ( test_dir_shift_without_anchor );
    RUN_TEST ( test_dir_checkbox_toggles_only_row );
    RUN_TEST ( test_dir_select_all_visible_only );
    RUN_TEST ( test_dir_filter_deselects_hidden );
    RUN_TEST ( test_dir_anchor_reset_when_hidden );
    RUN_TEST ( test_dir_rows_beyond_count_hidden );
    RUN_TEST ( test_dir_does_not_touch_beyond_rows );
    RUN_TEST ( test_dir_single_selected );
    RUN_TEST ( test_dir_context_click );
    RUN_TEST ( test_dir_name_match );
    RUN_TEST ( test_dir_hdr_commit_same_file );
    RUN_TEST ( test_dir_hdr_selection_change_discards );
    RUN_TEST ( test_dir_hdr_take_wrong_file );
    RUN_TEST ( test_dir_hdr_revert );
    RUN_TEST ( test_dir_hdr_zero_struct_loads_file0 );
    TEST_SUMMARY();
}
