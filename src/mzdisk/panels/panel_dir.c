/**
 * @file panel_dir.c
 * @brief Sdílený model adresáře souborového panelu - výběr, filtr, rozpracované pole hlavičky.
 *
 * Implementace čisté logiky bez ImGui; viz panel_dir.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include "panel_dir.h"


/**
 * @brief Převod ASCII písmene na malé; ostatní bajty beze změny.
 *
 * @param c Bajt.
 * @return Malé písmeno pro 'A'-'Z', jinak c.
 */
static unsigned char dir_lower ( unsigned char c )
{
    return ( c >= 'A' && c <= 'Z' ) ? (unsigned char) ( c + ( 'a' - 'A' ) ) : c;
}


/**
 * @brief Omezí počet řádků na rozsah 0 až PANEL_DIR_MAX_ROWS.
 *
 * @param n Požadovaný počet.
 * @return Omezený počet.
 */
static int dir_clamp_rows ( int n )
{
    if ( n < 0 ) return 0;
    if ( n > PANEL_DIR_MAX_ROWS ) return PANEL_DIR_MAX_ROWS;
    return n;
}


/**
 * @brief Zjistí, zda je řádek platný a zobrazený.
 *
 * @param st Stav adresáře.
 * @param row Index řádku.
 * @return true pro 0 <= row < row_count a visible[row].
 */
static bool dir_row_ok ( const st_PANEL_DIR_STATE *st, int row )
{
    return row >= 0 && row < st->row_count && st->visible[row];
}


/**
 * @brief Odvybere všechny řádky i < row_count.
 *
 * @param st Stav adresáře.
 * @param selected Pole výběru.
 */
static void dir_clear ( const st_PANEL_DIR_STATE *st, bool *selected )
{
    for ( int i = 0; i < st->row_count; i++ ) selected[i] = false;
}


void panel_dir_init ( st_PANEL_DIR_STATE *st )
{
    memset ( st, 0, sizeof ( *st ) );
    st->anchor = -1;
}


bool panel_dir_name_match ( const char *needle, const char *name )
{
    if ( !needle || !needle[0] ) return true;
    if ( !name ) return false;

    for ( ; *name; name++ ) {
        const char *n = needle;
        const char *h = name;
        while ( *n && *h && dir_lower ( (unsigned char) *n ) == dir_lower ( (unsigned char) *h ) ) {
            n++;
            h++;
        }
        if ( !*n ) return true;
    }
    return false;
}


void panel_dir_update_visible ( st_PANEL_DIR_STATE *st, bool *selected, int row_count, const bool *row_match )
{
    int new_count = dir_clamp_rows ( row_count );
    int limit = ( st->row_count > new_count ) ? st->row_count : new_count;
    limit = dir_clamp_rows ( limit );

    int vis = 0;
    for ( int i = 0; i < limit; i++ ) {
        bool v = ( i < new_count ) && ( !row_match || row_match[i] );
        st->visible[i] = v;
        if ( v ) {
            vis++;
        } else {
            selected[i] = false;
        }
    }

    st->row_count = new_count;
    st->visible_count = vis;
    if ( st->anchor >= 0 && !dir_row_ok ( st, st->anchor ) ) st->anchor = -1;
}


void panel_dir_click ( st_PANEL_DIR_STATE *st, bool *selected, int row, en_PANEL_DIR_CLICK kind )
{
    if ( !dir_row_ok ( st, row ) ) return;

    if ( kind == PANEL_DIR_CLICK_SHIFT && dir_row_ok ( st, st->anchor ) ) {
        int lo = ( st->anchor < row ) ? st->anchor : row;
        int hi = ( st->anchor < row ) ? row : st->anchor;
        for ( int i = 0; i < st->row_count; i++ ) {
            selected[i] = ( i >= lo && i <= hi && st->visible[i] );
        }
        return; /* kotva zůstává */
    }

    if ( kind == PANEL_DIR_CLICK_CTRL || kind == PANEL_DIR_CLICK_CHECKBOX ) {
        selected[row] = !selected[row];
    } else {
        dir_clear ( st, selected );
        selected[row] = true;
    }
    st->anchor = row;
}


void panel_dir_context_click ( st_PANEL_DIR_STATE *st, bool *selected, int row )
{
    if ( !dir_row_ok ( st, row ) ) return;
    if ( !selected[row] ) panel_dir_click ( st, selected, row, PANEL_DIR_CLICK_PLAIN );
}


void panel_dir_select_all ( st_PANEL_DIR_STATE *st, bool *selected, bool select )
{
    for ( int i = 0; i < st->row_count; i++ ) {
        selected[i] = select && st->visible[i];
    }
}


void panel_dir_select_only ( st_PANEL_DIR_STATE *st, bool *selected, int row )
{
    dir_clear ( st, selected );
    if ( dir_row_ok ( st, row ) ) {
        selected[row] = true;
        st->anchor = row;
    }
}


int panel_dir_count_selected ( const st_PANEL_DIR_STATE *st, const bool *selected )
{
    int n = 0;
    for ( int i = 0; i < st->row_count; i++ ) {
        if ( st->visible[i] && selected[i] ) n++;
    }
    return n;
}


int panel_dir_single_selected ( const st_PANEL_DIR_STATE *st, const bool *selected )
{
    int found = -1;
    for ( int i = 0; i < st->row_count; i++ ) {
        if ( st->visible[i] && selected[i] ) {
            if ( found >= 0 ) return -1;
            found = i;
        }
    }
    return found;
}


void panel_dir_hdr_sync ( st_PANEL_DIR_HDR_EDIT *e, int file_idx, const unsigned int *file_values, int count )
{
    if ( file_idx < 0 || !file_values ) {
        memset ( e, 0, sizeof ( *e ) );
        e->file_idx = -1;
        return;
    }
    if ( file_idx == e->file_idx && e->count > 0 ) return; /* count > 0: nulová struktura ještě nic nenačetla */

    if ( count < 0 ) count = 0;
    if ( count > 3 ) count = 3;
    memset ( e, 0, sizeof ( *e ) );
    e->file_idx = file_idx;
    e->count = count;
    for ( int i = 0; i < count; i++ ) {
        e->value[i] = file_values[i];
        e->orig[i] = file_values[i];
    }
}


bool panel_dir_hdr_take ( st_PANEL_DIR_HDR_EDIT *e, int file_idx, int field )
{
    if ( field < 0 || field >= e->count ) return false;
    if ( file_idx < 0 || file_idx != e->file_idx ) return false;
    if ( e->value[field] == e->orig[field] ) return false;
    e->orig[field] = e->value[field];
    return true;
}


void panel_dir_hdr_revert ( st_PANEL_DIR_HDR_EDIT *e, int field )
{
    if ( field < 0 || field >= e->count ) return;
    e->value[field] = e->orig[field];
}


bool panel_dir_action_enabled ( int act, int selected_count, bool busy )
{
    if ( busy ) return false;
    switch ( act ) {
        case PANEL_DIR_ACT_GET:
        case PANEL_DIR_ACT_GET_MZF:
        case PANEL_DIR_ACT_DELETE:
            return selected_count >= 1;
        case PANEL_DIR_ACT_PUT:
        case PANEL_DIR_ACT_PUT_MZF:
            return true;
        case PANEL_DIR_ACT_RENAME:
            return selected_count == 1;
        case PANEL_DIR_ACT_ATTRS:
            return selected_count >= 2;
        default:
            return false;
    }
}


uint8_t panel_dir_tri_apply ( uint8_t bits, uint8_t mask, int tri )
{
    if ( tri == PANEL_DIR_TRI_SET ) return (uint8_t) ( bits | mask );
    if ( tri == PANEL_DIR_TRI_CLEAR ) return (uint8_t) ( bits & (uint8_t) ~mask );
    return bits;
}


int panel_dir_toolbar_level ( float avail_w, float full_w, const float *saving_w, int count )
{
    if ( saving_w == NULL || count < 0 ) count = 0;
    int k = 0;
    float w = full_w;
    while ( w > avail_w && k < count ) {
        w -= saving_w[k];
        k++;
    }
    return k;
}


st_PANEL_DIR_TB_WRAP panel_dir_toolbar_wrap ( float avail_w, float full_w, const float *saving_w,
                                              const int *step_row, int count, float row1_w, float row2_w )
{
    st_PANEL_DIR_TB_WRAP p;
    memset ( &p, 0, sizeof ( p ) );
    if ( !saving_w || !step_row || count <= 0 ) return p;
    if ( count > PANEL_DIR_TB_MAX_STEPS ) count = PANEL_DIR_TB_MAX_STEPS;

    /* jeden řádek: kroky v pořadí */
    p.level = panel_dir_toolbar_level ( avail_w, full_w, saving_w, count );
    float used = full_w;
    for ( int i = 0; i < p.level; i++ ) used -= saving_w[i];
    if ( used <= avail_w ) {
        for ( int i = 0; i < p.level; i++ ) p.step_on[i] = true;
        return p;
    }

    /* zalomení: každý řádek jen své kroky, pořadí kroků zůstává (nulová úspora = krok jiného řádku) */
    p.wrap = true;
    float row1[PANEL_DIR_TB_MAX_STEPS], row2[PANEL_DIR_TB_MAX_STEPS];
    for ( int i = 0; i < count; i++ ) {
        row1[i] = ( step_row[i] == 1 ) ? saving_w[i] : 0.0f;
        row2[i] = ( step_row[i] == 2 ) ? saving_w[i] : 0.0f;
    }
    const int l1 = panel_dir_toolbar_level ( avail_w, row1_w, row1, count );
    const int l2 = panel_dir_toolbar_level ( avail_w, row2_w, row2, count );
    for ( int i = 0; i < count; i++ ) {
        p.step_on[i] = ( step_row[i] == 1 ) ? ( i < l1 ) : ( i < l2 );
    }
    return p;
}


st_PANEL_DIR_TOOLBAR_FIT panel_dir_toolbar_fit ( float avail_w, float left_full_w, const float *saving_w,
                                                  int saving_count, int late_count, float right_fixed_w,
                                                  float filter_max_w, float filter_min_w,
                                                  float label_w, float filter_floor_w )
{
    st_PANEL_DIR_TOOLBAR_FIT fit;
    float left = left_full_w;
    fit.icon_only_count = 0;
    fit.hide_label = false;
    fit.filter_w = filter_max_w;
    if ( saving_w == NULL ) saving_count = 0;
    if ( filter_floor_w > filter_min_w ) filter_floor_w = filter_min_w;

    if ( late_count < 0 ) late_count = 0;
    if ( late_count > saving_count ) late_count = saving_count;
    const int primary_count = saving_count - late_count;

    /* krok 1: obecná úroveň zkracování nad šířkou, která zbude pro levou skupinu */
    fit.icon_only_count = panel_dir_toolbar_level ( avail_w - right_fixed_w - filter_max_w, left_full_w,
                                                    saving_w, primary_count );
    for ( int i = 0; i < fit.icon_only_count; i++ ) left -= saving_w[i];
    if ( left + right_fixed_w + filter_max_w > avail_w ) {
        /* ani všechna tlačítka K01 jako ikony nestačí: zúžit filtr, nejvýš na minimum */
        float w = avail_w - left - right_fixed_w;
        fit.filter_w = ( w > filter_min_w ) ? w : filter_min_w;
        if ( w < filter_min_w && label_w > 0.0f ) {
            /* nevejde se ani filtr na minimu: skrýt popisek pravé skupiny, pak zúžit filtr až na tvrdé minimum */
            fit.hide_label = true;
            w += label_w;
            if ( w > filter_min_w ) w = filter_min_w;
            if ( w < filter_floor_w ) w = filter_floor_w;
            fit.filter_w = w;
        }

        /* poslední stupeň (K07): lišta přetéká i s nejužším filtrem tohoto stupně
           (tvrdé minimum, bez popisku k skrytí jen minimum), zkrátit i tlačítka
           posledního stupně; filtr pak dostane zbytek, nejvýš filter_min_w */
        const float right_w = fit.hide_label ? ( right_fixed_w - label_w ) : right_fixed_w;
        const float narrowest = fit.filter_w;
        if ( left + right_w + narrowest > avail_w && fit.icon_only_count < saving_count ) {
            while ( left + right_w + narrowest > avail_w && fit.icon_only_count < saving_count ) {
                left -= saving_w[fit.icon_only_count];
                fit.icon_only_count++;
            }
            w = avail_w - left - right_w;
            if ( w > filter_min_w ) w = filter_min_w;
            if ( w < narrowest ) w = narrowest;
            fit.filter_w = w;
        }
    }
    return fit;
}


bool panel_dir_detail_narrow ( float content_w, float fixed_cols_w )
{
    return content_w < fixed_cols_w + PANEL_DIR_NAME_MIN_W + PANEL_DIR_DETAIL_W + PANEL_DIR_DETAIL_GAP;
}


bool panel_dir_detail_shown ( bool pref_on, bool narrow, bool narrow_on )
{
    return narrow ? narrow_on : pref_on;
}


unsigned panel_dir_hidden_columns ( float table_w, const float *col_w, int n_cols, float pad,
                                    const int *order, int n_order, float name_min )
{
    if ( !col_w || !order ) return 0;
    float need = name_min;
    for ( int c = 0; c < n_cols; c++ ) {
        if ( col_w[c] > 0.0f ) need += col_w[c] + pad;
    }
    unsigned hidden = 0;
    for ( int k = 0; k < n_order && need > table_w; k++ ) {
        hidden |= 1u << order[k];
        need -= col_w[order[k]] + pad;
    }
    return hidden;
}
