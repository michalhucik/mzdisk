/**
 * @file panel_geometry_imgui.cpp
 * @brief ImGui render panelu Geometry: lišta, tabulka stop a sloupec úprav vybrané stopy (D4).
 *
 * Rozvržení podle `devdocs/mzdisk/10-redesign/concepts/d4-geometry.spec.md`
 * (sloučené Geometry a Geometry Edit): nahoře lišta panelu (Append Tracks...,
 * Shrink Image..., vpravo souhrn), vlevo tabulka stop (TRACK, SIDE, SECTORS,
 * LAYOUT; stejné po sobě jdoucí stopy v rozbalovacím řádku skupiny "2-159 x 158",
 * K09, D5; šířka sektoru v LAYOUT podle velikosti každého sektoru, K18), vpravo
 * jeden formulář vybrané stopy (GEOMETRY, SECTOR IDS) s řádkem výsledku. Operace celého obrazu mají parametry v modálech #38 a #39,
 * operace stopy se potvrzují modály #37 a #40.
 *
 * Render disk nečte: tabulka i formulář berou data z st_PANEL_GEOMETRY_DATA
 * (naplněné při načtení disku), řádky tabulky, výběr stopy a předvyplnění
 * dělá panel_geometry.c. Barvy sektorů jsou konstanty Block Map
 * (PANEL_MAP_COL_DIR, PANEL_MAP_COL_BOOTSTRAP), ostatní barvy tokeny uikit.
 * Rozměry v logických px přes ui_px().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"

#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#include "panels/panel_geometry.h"
#include "panels/panel_map.h"
#include "libs/dsk/dsk.h"
#include "i18n.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_geometry_imgui.h"
#include "panels/panel_maint_imgui.h"
#include "panels/panel_map_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/* =====================================================================
 *  Rozměry a barvy (logické px, d4-geometry.spec.md)
 * ===================================================================== */

/** @brief Barva obdélníku sektoru (#8B9099, stejná jako adresářové bloky Block Map). */
#define GEOM_COL_SECTOR      PANEL_MAP_COL_DIR

/** @brief Barva sektoru invertované stopy FSMZ (#FFA057, stejná jako bootstrap Block Map). */
#define GEOM_COL_SECTOR_INV  PANEL_MAP_COL_BOOTSTRAP

/** @brief Barva rámečku sektoru pod ukazatelem myši (1 px). */
#define GEOM_COL_SECTOR_HOVER PANEL_MAP_COL_HOVER

/** @brief Výška obdélníku sektoru ve sloupci LAYOUT. */
#define GEOM_SECTOR_H        10.0f

/** @brief Mezera mezi obdélníky sektorů. */
#define GEOM_SECTOR_GAP      2.0f

/** @brief Nejmenší šířka obdélníku sektoru po zúžení řady (K08). */
#define GEOM_SECTOR_MIN_W    4.0f

/** @brief Největší šířka obsahu sloupce LAYOUT; delší řada se úměrně zúží. */
#define GEOM_LAYOUT_MAX_W    168.0f

/** @brief Mezera mezi tabulkou stop a sloupcem úprav. */
#define GEOM_COLUMN_GAP      16.0f

/** @brief Rozteč sloupců mřížky ID sektorů od hrany polí. */
#define GEOM_ID_PITCH        56.0f

/** @brief Počet sloupců mřížky ID v širokém sloupci úprav. */
#define GEOM_ID_COLS_WIDE    8

/** @brief Počet sloupců mřížky ID pod mezní šířkou (šířka 8 sloupců se nevejde). */
#define GEOM_ID_COLS_NARROW  4

/** @brief Mezera mezi čísly pozic a poli mřížky ID. */
#define GEOM_ID_NUM_GAP      4.0f

/** @brief Mezera mezi číslem a slovem souhrnu lišty. */
#define GEOM_SUMMARY_WORD_GAP 6.0f

/** @brief Mezera mezi dvojicemi souhrnu lišty ("160 tracks", "2 sides"). */
#define GEOM_SUMMARY_PAIR_GAP 24.0f

/** @brief Podíl výšky plochy pro tabulku, když je formulář pod ní (úzké okno); nejvýš výška všech jejích řádků. */
#define GEOM_STACK_TABLE_FRAC 0.4f

/** @brief Nejméně řádků tabulky, když je formulář pod ní. */
#define GEOM_STACK_TABLE_MIN_ROWS 6

/** @brief Šířka pole Sector map v modálu Append Tracks (logické px). */
#define GEOM_MAP_FIELD_W     240.0f

/** @brief Počet sloupců tabulky stop (TRACK, SIDE, SECTORS, LAYOUT). */
#define GEOM_TABLE_COLS      4

/** @brief Strana čtverce chevronu řádku skupiny stejných stop ve sloupci TRACK (K09). */
#define GEOM_CHEVRON         12.0f

/** @brief Mezera mezi chevronem a textem řádku skupiny. */
#define GEOM_CHEVRON_GAP     6.0f

/** @brief Mezera mezi rozsahem stop ("2-159") a počtem ("x 158") v řádku skupiny. */
#define GEOM_GROUP_COUNT_GAP 6.0f


/* =====================================================================
 *  Texty comb (přeložené v renderu)
 * ===================================================================== */

/** @brief Položky comba velikosti sektoru (index = en_DSK_SECTOR_SIZE). */
static const char *const s_ssize_msgids[4] = { N_( "128 B" ), N_( "256 B" ), N_( "512 B" ), N_( "1024 B" ) };

/** @brief Položky comba pořadí sektorů (index = ct_order_idx / at_order_idx). */
static const char *const s_order_msgids[4] = {
    N_( "Normal" ), N_( "Interleaved (LEC)" ), N_( "Interleaved (LEC HD)" ), N_( "Custom" )
};

/** @brief Položky comba presetu ID sektorů (0 = žádný, 1-3 = pořadí Normal, LEC, LEC HD). */
static const char *const s_preset_msgids[4] = {
    "---", N_( "Normal" ), N_( "Interleaved (LEC)" ), N_( "Interleaved (LEC HD)" )
};

/**
 * @brief Přeloží pole msgid comba do pole ukazatelů (gettext vrací statické řetězce).
 *
 * @param msgids Zdrojové msgid.
 * @param out    Výstup: přeložené texty.
 * @param count  Počet položek.
 */
static void translate_items ( const char *const *msgids, const char **out, int count )
{
    for ( int i = 0; i < count; i++ ) out[i] = ( msgids[i][0] == '-' ) ? msgids[i] : _ ( msgids[i] );
}


/* =====================================================================
 *  Rozměry tabulky stop
 * ===================================================================== */

/**
 * @brief Šířky sloupců tabulky stop (obsah buňky bez okrajů) a celková šířka.
 *
 * @par Invarianty:
 * - col[i] > 0; table_w = součet sloupců + okraje buněk + posuvník + okraj tabulky.
 * - layout_natural je šířka nejdelší řady sektorů bez zúžení (může být > col[3]).
 */
typedef struct st_GEOM_TABLE_DIMS {
    float col[GEOM_TABLE_COLS];  /**< Šířka obsahu sloupců TRACK, SIDE, SECTORS, LAYOUT (px). */
    float table_w;               /**< Celková šířka tabulky se všemi sloupci (px). */
    float table_w_no_layout;     /**< Celková šířka tabulky bez sloupce LAYOUT (px). */
} st_GEOM_TABLE_DIMS;


/**
 * @brief Velikost sektoru @p s stopy v bajtech pro LAYOUT a bublinu (K18).
 *
 * Bere sector_sizes[s]; nulová hodnota (model složený bez načtení disku)
 * spadne na sector_size pravidla stopy.
 *
 * @param t Stopa.
 * @param s Pozice sektoru v hlavičce (0..sectors-1).
 * @return Velikost v bajtech.
 */
static uint16_t sector_bytes ( const st_PANEL_GEOMETRY_TRACK *t, int s )
{
    return t->sector_sizes[s] ? t->sector_sizes[s] : t->sector_size;
}


/**
 * @brief Šířka řady sektorů stopy bez zúžení (šířka každého sektoru podle jeho velikosti, mezery).
 *
 * @param t Stopa.
 * @return Šířka v px.
 */
static float layout_natural_w ( const st_PANEL_GEOMETRY_TRACK *t )
{
    const int n = ( t->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : t->sectors;
    if ( n == 0 ) return 0.0f;
    float w = (float) ( n - 1 ) * ui_px ( GEOM_SECTOR_GAP );
    for ( int s = 0; s < n; s++ ) w += ui_px ( (float) panel_geometry_sector_width_px ( sector_bytes ( t, s ) ) );
    return w;
}


/** @brief Velikost bufferu počtu stop řádku skupiny (přeložený formát "x %d"). */
#define GEOM_GROUP_COUNT_LEN 32


/**
 * @brief Texty buňky TRACK řádku skupiny: rozsah "2-159" a počet "x 158" (K09).
 *
 * Počet jde přes přeložitelný formát _( "x %d" ) (ruling controlleru D5 T6);
 * rozsah jsou jen čísla stop.
 *
 * @param row   Řádek skupiny (count >= 2).
 * @param range Výstup rozsahu (nejméně 24 B).
 * @param count Výstup počtu (nejméně GEOM_GROUP_COUNT_LEN B).
 */
static void group_texts ( const st_PANEL_GEOMETRY_ROW *row, char *range, char *count )
{
    snprintf ( range, 24, "%d-%d", row->first_track, row->first_track + row->count - 1 );
    snprintf ( count, GEOM_GROUP_COUNT_LEN, _ ( "x %d" ), row->count );
}


/**
 * @brief Šířka obsahu buňky TRACK řádku skupiny: chevron, mezera, rozsah, mezera, počet.
 *
 * @param row Řádek skupiny.
 * @return Šířka v px.
 * @pre Aktivní písmo JetBrains Mono (UiMonoFontScope).
 */
static float group_cell_w ( const st_PANEL_GEOMETRY_ROW *row )
{
    char range[24], count[GEOM_GROUP_COUNT_LEN];
    group_texts ( row, range, count );
    return ui_px ( GEOM_CHEVRON ) + ui_px ( GEOM_CHEVRON_GAP ) + ImGui::CalcTextSize ( range ).x
           + ui_px ( GEOM_GROUP_COUNT_GAP ) + ImGui::CalcTextSize ( count ).x;
}


/**
 * @brief Šířka záhlaví sloupce (verzálky, UI_FONT_SMALL), jak ho kreslí ui_tool_table_headers().
 *
 * @param name Přeložený název sloupce.
 * @return Šířka v px.
 */
static float header_w ( const char *name )
{
    char upper[64];
    ui_text_upper ( upper, (int) sizeof ( upper ), name );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float w = ImGui::CalcTextSize ( upper ).x;
    ImGui::PopFont ();
    return w;
}


/**
 * @brief Spočítá šířky sloupců tabulky stop podle obsahu (čísla a texty JetBrains Mono).
 *
 * Sloupec TRACK pojme číslo poslední stopy i buňku nejširšího řádku skupiny
 * stejných stop (chevron, "2-159", "x 158"); šířka nezávisí na tom, které
 * skupiny jsou rozbalené.
 *
 * @param g    Geometrie.
 * @param rows Řádky tabulky (panel_geometry_build_rows()).
 * @param n    Počet řádků.
 * @param d    Výstup.
 */
static void table_dims ( const st_PANEL_GEOMETRY_DATA *g, const st_PANEL_GEOMETRY_ROW *rows, int n,
                         st_GEOM_TABLE_DIMS *d )
{
    float sectors_w = 0.0f, layout_w = 0.0f;
    {
        UiMonoFontScope mono;
        char buf[48];
        for ( int t = 0; t < (int) g->total_tracks; t++ ) {
            panel_geometry_sectors_text ( &g->tracks[t], buf, sizeof ( buf ) );
            const float w = ImGui::CalcTextSize ( buf ).x;
            if ( w > sectors_w ) sectors_w = w;
            const float lw = layout_natural_w ( &g->tracks[t] );
            if ( lw > layout_w ) layout_w = lw;
        }
        snprintf ( buf, sizeof ( buf ), "%d", (int) g->total_tracks - 1 );
        d->col[0] = ImGui::CalcTextSize ( buf ).x;
        d->col[1] = ImGui::CalcTextSize ( "0" ).x;
        for ( int r = 0; r < n; r++ ) {
            if ( rows[r].count < 2 || rows[r].is_child ) continue;
            const float gw = group_cell_w ( &rows[r] );
            if ( gw > d->col[0] ) d->col[0] = gw;
        }
    }
    d->col[2] = sectors_w;
    if ( layout_w > ui_px ( GEOM_LAYOUT_MAX_W ) ) layout_w = ui_px ( GEOM_LAYOUT_MAX_W );
    d->col[3] = layout_w;

    const char *names[GEOM_TABLE_COLS] = { _ ( "Track" ), _ ( "Side" ), _ ( "Sectors" ), _ ( "Layout" ) };
    for ( int c = 0; c < GEOM_TABLE_COLS; c++ ) {
        const float hw = header_w ( names[c] );
        if ( hw > d->col[c] ) d->col[c] = hw;
        d->col[c] = ceilf ( d->col[c] );
    }

    const float pad = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    const float extra = ImGui::GetStyle ().ScrollbarSize + 2.0f * ui_border_px () + ui_px ( 2.0f );
    d->table_w = extra;
    for ( int c = 0; c < GEOM_TABLE_COLS; c++ ) d->table_w += d->col[c] + pad;
    d->table_w = ceilf ( d->table_w );
    d->table_w_no_layout = d->table_w - d->col[3] - pad;
}


/* =====================================================================
 *  Lišta panelu
 * ===================================================================== */

/**
 * @brief Souhrn lišty "160 tracks  2 sides  80 per side" (čísla JetBrains Mono, slova vedlejší barvou).
 *
 * Když se celý souhrn do @p avail nevejde (úzké okno), kreslí jen celé dvojice
 * zleva, které se vejdou, a za nimi výpustku "..." (panel_geometry_summary_fit());
 * celý souhrn je pak v bublině nad souhrnem. Nic funkčního se tak neořízne
 * pravou hranou okna (D4 úkol 4).
 *
 * @param g     Geometrie.
 * @param avail Šířka pro souhrn v px: od konce levé skupiny lišty (s mezerou
 *              UI_TOOLBAR_GROUP_GAP) po pravý okraj obsahu.
 * @pre Mezi ui_toolbar_begin() a ui_toolbar_end(), za ui_toolbar_right().
 */
static void toolbar_summary ( const st_PANEL_GEOMETRY_DATA *g, float avail )
{
    const int total = (int) g->total_tracks;
    const int sides = ( g->sides == 2 ) ? 2 : 1;
    char n_total[16], n_sides[16], n_per[16];
    snprintf ( n_total, sizeof ( n_total ), "%d", total );
    snprintf ( n_sides, sizeof ( n_sides ), "%d", sides );
    snprintf ( n_per, sizeof ( n_per ), "%d", total / sides );
    const char *nums[3] = { n_total, n_sides, n_per };
    const char *words[3] = { ngettext ( "track", "tracks", (unsigned long) total ),
                             ngettext ( "side", "sides", (unsigned long) sides ), _ ( "per side" ) };

    /* šířky dvojic a kolik se jich vejde */
    float num_w[3], word_w[3], pair_w[3];
    for ( int i = 0; i < 3; i++ ) {
        {
            UiMonoFontScope mono;
            num_w[i] = ImGui::CalcTextSize ( nums[i] ).x;
        }
        word_w[i] = ImGui::CalcTextSize ( words[i] ).x;
        pair_w[i] = num_w[i] + ui_px ( GEOM_SUMMARY_WORD_GAP ) + word_w[i];
    }
    static const char ELLIPSIS[] = "...";
    const float ell_w = ImGui::CalcTextSize ( ELLIPSIS ).x;
    const float pair_gap = ui_px ( GEOM_SUMMARY_PAIR_GAP );
    const float ell_gap = ui_px ( GEOM_SUMMARY_WORD_GAP );
    bool ellipsis = false;
    const int shown = panel_geometry_summary_fit ( pair_w, 3, pair_gap, ell_gap, ell_w, avail, &ellipsis );

    float w = 0.0f;
    for ( int i = 0; i < shown; i++ ) w += pair_w[i] + ( ( i > 0 ) ? pair_gap : 0.0f );
    if ( ellipsis ) w += ( ( shown > 0 ) ? ell_gap : 0.0f ) + ell_w;
    if ( shown == 0 && !ellipsis ) return;

    ui_toolbar_item ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( UI_CONTROL_H );
    ImGui::Dummy ( ImVec2 ( ceilf ( w ), h ) );
    if ( ellipsis ) {
        /* zkrácený souhrn: celý text v bublině (dvojice oddělené jako na liště) */
        char full[96];
        snprintf ( full, sizeof ( full ), "%s %s  %s %s  %s %s", nums[0], words[0], nums[1], words[1], nums[2],
                   words[2] );
        ui_tooltip ( full );
    }
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const float y = floorf ( o.y + ( h - ImGui::GetFontSize () ) * 0.5f );
    float x = o.x;
    for ( int i = 0; i < shown; i++ ) {
        {
            UiMonoFontScope mono;
            dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT ), nums[i] );
        }
        x += num_w[i] + ui_px ( GEOM_SUMMARY_WORD_GAP );
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), words[i] );
        x += word_w[i] + pair_gap;
    }
    if ( ellipsis ) {
        if ( shown > 0 ) x -= pair_gap - ell_gap;
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), ELLIPSIS );
    }
}


/**
 * @brief Lišta panelu: vlevo Append Tracks... a Shrink Image... (zakázané s bublinou důvodu), vpravo souhrn.
 *
 * Souhrn dostane šířku od konce levé skupiny po pravý okraj obsahu; v úzkém
 * okně se zkrátí výpustkou (toolbar_summary()) a nepřeteče pravou hranou.
 *
 * Tlačítko otevře modál a předvyplní jeho parametry (panel_geom_edit_prefill_append() /
 * _shrink()), takže hodnoty zadané při minulém otevření nezůstávají.
 *
 * @param g    Geometrie.
 * @param e    Editační model (pending_at, pending_sh, at_*, sh_*).
 * @param busy true = session je zaneprázdněná (obě tlačítka zakázaná s bublinou úlohy).
 */
static void render_toolbar ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e, bool busy )
{
    const char *at_reason = panel_geom_edit_append_disabled_reason ( g );
    const char *sh_reason = panel_geom_edit_shrink_disabled_reason ( g );
    const char *at_tip = busy ? _ ( PANEL_DIR_BUSY_ACTION_TIP ) : ( at_reason ? _ ( at_reason ) : NULL );
    const char *sh_tip = busy ? _ ( PANEL_DIR_BUSY_ACTION_TIP ) : ( sh_reason ? _ ( sh_reason ) : NULL );

    /* pravý okraj obsahu (stejný jako pravý okraj lišty) pro místo souhrnu */
    const float content_right = ImGui::GetCursorScreenPos ().x + ImGui::GetContentRegionAvail ().x;
    ui_toolbar_begin ( "geom_toolbar" );
    if ( ui_toolbar_button ( _L ( "Append Tracks..." ), ICON_LC_LIST_PLUS, !busy && !at_reason, at_tip ) ) {
        panel_geom_edit_prefill_append ( e, g );
        e->pending_at = true;
    }
    if ( ui_toolbar_button ( _L ( "Shrink Image..." ), ICON_LC_LIST_MINUS, !busy && !sh_reason, sh_tip ) ) {
        panel_geom_edit_prefill_shrink ( e, g );
        e->pending_sh = true;
    }
    /* místo souhrnu: od konce levé skupiny (konec posledního prvku řady, jako ui_toolbar_right())
       s mezerou skupin po pravý okraj */
    const float left_end = ImGui::GetCurrentWindow ()->DC.CursorPosPrevLine.x;
    const float avail = content_right - left_end - ui_px ( UI_TOOLBAR_GROUP_GAP );
    ui_toolbar_right ();
    toolbar_summary ( g, avail );
    ui_toolbar_end ();
}


/* =====================================================================
 *  Tabulka stop
 * ===================================================================== */

/**
 * @brief Buňka LAYOUT: obdélníky sektorů v pořadí hlavičky, šířka podle velikosti sektoru, bublina sektoru.
 *
 * Šířka obdélníku jde z velikosti každého sektoru (sector_sizes[], K18), takže
 * smíšená stopa má obdélníky různé šířky. Řada širší než buňka se úměrně
 * zúží (každý sektor stejným poměrem, nejméně GEOM_SECTOR_MIN_W). Bublina nad
 * obdélníkem: "Sector N, ID x, S B" (N = pozice od 1, S = velikost toho
 * sektoru), u řádku jedné stopy i strana a stopa na straně a liší-li se
 * velikost sektoru od velikosti v hlavičce stopy, vedlejší řádek "Track
 * header: S B" (ruling controlleru D5 T6). U řádku skupiny se vedlejší řádek
 * ukáže jen tehdy, mají-li všechny stopy skupiny stejnou velikost v hlavičce
 * (skupina ji nesrovnává), jinak se vynechá.
 *
 * @param g      Geometrie.
 * @param track  Absolutní stopa (u řádku skupiny první stopa skupiny).
 * @param count  Počet stop řádku: 1 = jedna stopa; >= 2 = řádek skupiny (bublina bez strany a stopy na straně).
 * @pre Uvnitř buňky LAYOUT otevřené tabulky nástroje.
 */
static void layout_cell ( const st_PANEL_GEOMETRY_DATA *g, int track, int count )
{
    const bool single = ( count < 2 );
    const st_PANEL_GEOMETRY_TRACK *t = &g->tracks[track];
    const ImVec2 cell = ImGui::GetCursorScreenPos ();
    const float avail = ImGui::GetContentRegionAvail ().x;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    ImGui::Dummy ( ImVec2 ( avail > 1.0f ? avail : 1.0f, row_h ) );
    const int n = ( t->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : t->sectors;
    if ( n <= 0 ) return;

    const float gap = floorf ( ui_px ( GEOM_SECTOR_GAP ) ) > 1.0f ? floorf ( ui_px ( GEOM_SECTOR_GAP ) ) : 1.0f;
    float w[PANEL_GEOMETRY_MAX_SECTORS];
    float sum = 0.0f;
    for ( int s = 0; s < n; s++ ) {
        w[s] = floorf ( ui_px ( (float) panel_geometry_sector_width_px ( sector_bytes ( t, s ) ) ) );
        sum += w[s];
    }
    const float gaps = (float) ( n - 1 ) * gap;
    if ( sum + gaps > avail && sum > 0.0f ) {
        /* úměrné zúžení řady do buňky, nejméně GEOM_SECTOR_MIN_W */
        const float scale = ( avail - gaps ) / sum;
        const float min_w = floorf ( ui_px ( GEOM_SECTOR_MIN_W ) );
        for ( int s = 0; s < n; s++ ) {
            w[s] = floorf ( w[s] * scale );
            if ( w[s] < min_w ) w[s] = min_w;
        }
    }
    const float h = floorf ( ui_px ( GEOM_SECTOR_H ) );
    const float y = floorf ( cell.y + ( row_h - h ) * 0.5f );
    const ImU32 col = panel_map_rgb ( t->is_inverted ? GEOM_COL_SECTOR_INV : GEOM_COL_SECTOR );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 mouse = ImGui::GetMousePos ();
    const bool win_hovered = ImGui::IsWindowHovered ();

    float x = floorf ( cell.x );
    for ( int s = 0; s < n; s++ ) {
        const ImVec2 a ( x, y );
        const ImVec2 b ( a.x + w[s], y + h );
        x += w[s] + gap;
        dl->AddRectFilled ( a, b, col );
        if ( win_hovered && mouse.x >= a.x && mouse.x < b.x + gap && mouse.y >= cell.y && mouse.y < cell.y + row_h ) {
            dl->AddRect ( ImVec2 ( a.x - 1.0f, a.y - 1.0f ), ImVec2 ( b.x + 1.0f, b.y + 1.0f ),
                          panel_map_rgb ( GEOM_COL_SECTOR_HOVER ), 0.0f, ui_border_px () );
            char line1[96], line2[96], line3[96];
            snprintf ( line1, sizeof ( line1 ), _ ( "Sector %d, ID %d, %d B" ), s + 1, (int) t->sector_ids[s],
                       (int) sector_bytes ( t, s ) );
            line2[0] = '\0';
            if ( single ) {
                const int side = panel_geometry_track_side ( g, track );
                const int phys = panel_geometry_track_phys ( g, track );
                snprintf ( line2, sizeof ( line2 ), _ ( "side %d, track %d on side" ), side, phys );
            }
            line3[0] = '\0';
            bool same_header = true;
            for ( int k = 1; k < count && track + k < (int) g->total_tracks; k++ ) {
                if ( g->tracks[track + k].sector_size != t->sector_size ) same_header = false;
            }
            if ( same_header && sector_bytes ( t, s ) != t->sector_size ) {
                /* vedlejší fakt: hlavička stopy uvádí jinou velikost než Sector Info sektoru */
                snprintf ( line3, sizeof ( line3 ), _ ( "Track header: %d B" ), (int) t->sector_size );
            }
            ui_tooltip_showf ( "%s%s%s%s%s", line1, line2[0] ? "\n" : "", line2, line3[0] ? "\n" : "", line3 );
        }
    }
}


/**
 * @brief Buňka TRACK řádku skupiny: chevron (rozbalená dolů, sbalená doprava), rozsah "2-159" a počet "x 158".
 *
 * Chevron u levé hrany buňky, rozsah (primární barva) a počet (vedlejší barva)
 * zarovnané vpravo jako čísla stop; vše JetBrains Mono.
 *
 * @param row  Řádek skupiny (count >= 2).
 * @param open Skupina je rozbalená.
 * @pre Uvnitř buňky TRACK otevřené tabulky nástroje.
 */
static void group_track_cell ( const st_PANEL_GEOMETRY_ROW *row, bool open )
{
    const ImVec2 cell = ImGui::GetCursorScreenPos ();
    const float avail = ImGui::GetContentRegionAvail ().x;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    ImGui::Dummy ( ImVec2 ( avail > 1.0f ? avail : 1.0f, row_h ) );
    ImDrawList *dl = ImGui::GetWindowDrawList ();

    const float cs = ui_px ( GEOM_CHEVRON );
    (void) ui_draw_icon ( dl, ImVec2 ( floorf ( cell.x ), floorf ( cell.y + ( row_h - cs ) * 0.5f ) ), cs,
                          open ? ICON_LC_CHEVRON_DOWN : ICON_LC_CHEVRON_RIGHT, ui_col ( UI_COL_TEXT_SECONDARY ) );

    char range[24], count[GEOM_GROUP_COUNT_LEN];
    group_texts ( row, range, count );
    UiMonoFontScope mono;
    const float rw = ImGui::CalcTextSize ( range ).x;
    const float cw = ImGui::CalcTextSize ( count ).x;
    const float ty = floorf ( cell.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    const float right = cell.x + avail;
    dl->AddText ( ImVec2 ( floorf ( right - cw ), ty ), ui_col ( UI_COL_TEXT_SECONDARY ), count );
    dl->AddText ( ImVec2 ( floorf ( right - cw - ui_px ( GEOM_GROUP_COUNT_GAP ) - rw ), ty ), ui_col ( UI_COL_TEXT ), range );
}


/**
 * @brief Buňka SIDE řádku skupiny přes obě strany: prázdná, bublina jmenuje obě strany.
 *
 * Spec hodnotu SIDE pro skupinu neurčuje (ruling controlleru D5 T6): buňka
 * zůstane prázdná a nad ní se ukáže bublina "Sides 0 and 1". Klik projde
 * na položku řádku (prvek se nepřidává do navigace, jen Dummy pro rozměr).
 *
 * @pre Uvnitř buňky SIDE otevřené tabulky nástroje.
 */
static void group_side_cell ( void )
{
    const ImVec2 a = ImGui::GetCursorScreenPos ();
    const float avail = ImGui::GetContentRegionAvail ().x;
    const ImVec2 b ( a.x + ( avail > 1.0f ? avail : 1.0f ), a.y + ui_px ( UI_TOOL_ROW_H ) );
    ImGui::Dummy ( ImVec2 ( b.x - a.x, b.y - a.y ) );
    if ( ImGui::IsWindowHovered () && ImGui::IsMouseHoveringRect ( a, b, false ) ) {
        ui_tooltip_showf ( "%s", _ ( "Sides 0 and 1" ) );
    }
}


/**
 * @brief Svislé vodítko rozbalené skupiny u levé hrany buňky TRACK řádku stopy ve skupině (is_child).
 *
 * Čára 1 px barvy UI_COL_BORDER přes celou výšku řádku pod středem chevronu
 * řádku skupiny; odliší stopy skupiny od samostatných stop.
 *
 * @pre Ukazatel kreslení na začátku buňky TRACK (před ui_tool_cell_static()).
 */
static void child_guide ( void )
{
    const ImVec2 cell = ImGui::GetCursorScreenPos ();
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    const float x = floorf ( cell.x + ui_px ( GEOM_CHEVRON ) * 0.5f );
    ImGui::GetWindowDrawList ()->AddRectFilled ( ImVec2 ( x, cell.y ), ImVec2 ( x + ui_border_px (), cell.y + row_h ),
                                                 ui_col ( UI_COL_BORDER ) );
}


/**
 * @brief Tabulka stop v dětském okně dané velikosti; klik na řádek vybere stopu nebo přepne skupinu.
 *
 * Kreslí řádky z panel_geometry_build_rows() (K09): řádek stopy, řádek skupiny
 * stejných stop (TRACK s chevronem "2-159 x 158", SECTORS a LAYOUT první stopy,
 * SIDE u jedné strany "0", u dvou stran prázdné s bublinou "Sides 0 and 1")
 * a stopy rozbalené skupiny s vodítkem. Klik
 * přes panel_geometry_row_click(). Prvky tabulky nemají klávesovou navigaci
 * ImGui (ImGuiItemFlags_NoNav): šipky obsluhuje table_keys(). Při
 * `e->scroll_to_sel` se tabulka posune tak, aby byl řádek výběru vidět,
 * a příznak shodí.
 *
 * @param g           Geometrie.
 * @param e           Editační model (výběr, group_open).
 * @param rows        Řádky tabulky.
 * @param n           Počet řádků.
 * @param d           Šířky sloupců.
 * @param show_layout false = bez sloupce LAYOUT (úzké okno).
 * @param w           Šířka v px.
 * @param h           Výška v px.
 */
static void render_track_table ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e,
                                 const st_PANEL_GEOMETRY_ROW *rows, int n,
                                 const st_GEOM_TABLE_DIMS *d, bool show_layout, float w, float h );


/**
 * @brief Šipky nahoru a dolů posouvají výběr přes viditelné řádky, když má tabulka fokus.
 *
 * Pravidla kláves D3 přes panel_keys_allowed() s ImGuiFocusedFlags_ChildWindows:
 * jen bez aktivního prvku, bez textového vstupu, bez popupu a modálu vrstvy
 * dialogů a ve fokusovaném okně tabulky (i jejím dětském okně posuvu). Cíl
 * určí panel_geometry_rows_step() (řádek sbalené skupiny = její první stopa,
 * výběr ji rozbalí). Nový výběr zahodí rozpracovaný formulář stopy
 * (panel_geom_edit_select_track()) a požádá o posun tabulky.
 *
 * Navigaci ImGui vezme šipky i bez fokusu tabulky (panel_keys_claim_nav()), aby po Ctrl+2 nepřešla na lištu.
 * Samotné šipky pak nedělají nic, dokud uživatel na tabulku neklikne: nový výběr by zahodil rozpracovaný formulář.
 *
 * @param g    Geometrie.
 * @param e    Editační model.
 * @param rows Řádky tabulky kreslené v tomto snímku.
 * @param n    Počet řádků.
 * @pre Voláno v dětském okně tabulky (##geom_tracks), po tabulce.
 */
static void table_keys ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e,
                         const st_PANEL_GEOMETRY_ROW *rows, int n )
{
    (void) panel_keys_claim_nav ( "##geom_keys", false );
    if ( !panel_keys_allowed ( ImGuiFocusedFlags_ChildWindows ) ) return;

    int step = 0;
    if ( ImGui::IsKeyPressed ( ImGuiKey_DownArrow, true ) ) step = 1;
    else if ( ImGui::IsKeyPressed ( ImGuiKey_UpArrow, true ) ) step = -1;
    if ( step == 0 ) return;
    const int next = panel_geometry_rows_step ( rows, n, e, step );
    if ( next < 0 ) return;
    panel_geom_edit_select_track ( e, g, next );
    e->scroll_to_sel = true;
}


static void render_track_table ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e,
                                 const st_PANEL_GEOMETRY_ROW *rows, int n,
                                 const st_GEOM_TABLE_DIMS *d, bool show_layout, float w, float h )
{
    ImGui::BeginChild ( "##geom_tracks", ImVec2 ( w > 1.0f ? w : 1.0f, h > 1.0f ? h : 1.0f ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );
    const int cols = show_layout ? GEOM_TABLE_COLS : GEOM_TABLE_COLS - 1;
    if ( ui_tool_table_begin_ex ( "geom_tracks_tbl", cols, ImGuiTableFlags_NoSavedSettings, true ) ) {
        const ImGuiTableColumnFlags cf = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupColumn ( _ ( "Track" ), cf, d->col[0] );
        ImGui::TableSetupColumn ( _ ( "Side" ), cf, d->col[1] );
        ImGui::TableSetupColumn ( _ ( "Sectors" ), cf, d->col[2] );
        if ( show_layout ) ImGui::TableSetupColumn ( _ ( "Layout" ), ImGuiTableColumnFlags_WidthStretch );
        ui_tool_table_headers ();

        const float row_h = ui_px ( UI_TOOL_ROW_H );
        const int sel_idx = panel_geometry_rows_sel_index ( rows, n, e );
        char buf[48];
        for ( int r = 0; r < n; r++ ) {
            const st_PANEL_GEOMETRY_ROW *row = &rows[r];
            const int t = row->first_track;
            const bool group = ( row->count >= 2 && !row->is_child );
            const bool sel = ( r == sel_idx );
            /* stabilní ID: řádek skupiny a řádek její první stopy se liší */
            ImGui::PushID ( t * 2 + ( group ? 1 : 0 ) );
            ui_tool_table_row ( sel );
            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            if ( ImGui::Selectable ( "##row", false, PANEL_ROW_SELECTABLE_FLAGS
                                                     | ImGuiSelectableFlags_AllowOverlap, ImVec2 ( 0.0f, row_h ) ) ) {
                panel_geometry_row_click ( e, g, row );
            }
            if ( sel && e->scroll_to_sel ) {
                /* vybraný řádek mimo viditelnou část (pod zamrzlým záhlavím nebo pod spodní hranou) */
                ImGuiWindow *win = ImGui::GetCurrentWindow ();
                const float top = win->InnerClipRect.Min.y + row_h;
                const float bottom = win->InnerClipRect.Max.y;
                if ( ImGui::GetItemRectMin ().y < top || ImGui::GetItemRectMax ().y > bottom ) {
                    ImGui::SetScrollHereY ( 0.5f );
                }
            }
            ImGui::SetCursorScreenPos ( cell );
            if ( group ) {
                group_track_cell ( row, e->group_open[t] );
            } else {
                if ( row->is_child ) child_guide ();
                snprintf ( buf, sizeof ( buf ), "%d", t );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
            }

            ImGui::TableSetColumnIndex ( 1 );
            if ( !group || g->sides != 2 ) {
                snprintf ( buf, sizeof ( buf ), "%d", panel_geometry_track_side ( g, t ) );
                ui_tool_cell_static ( buf, UI_COL_TEXT_SECONDARY, true, false );
            } else {
                group_side_cell ();
            }

            ImGui::TableSetColumnIndex ( 2 );
            panel_geometry_sectors_text ( &g->tracks[t], buf, sizeof ( buf ) );
            ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );

            if ( show_layout ) {
                ImGui::TableSetColumnIndex ( 3 );
                layout_cell ( g, t, group ? row->count : 1 );
            }
            ImGui::PopID ();
        }
        e->scroll_to_sel = false;
        ui_tool_table_end ();
    }
    ImGui::PopItemFlag ();
    table_keys ( g, e, rows, n );
    ImGui::EndChild ();
}


/* =====================================================================
 *  Formulář stopy (sloupec úprav) a parametry stopy v modálu Append
 * ===================================================================== */

/** @brief Indexy popisků parametrů stopy v poli popisků formuláře. */
enum {
    GEOM_LBL_SECTORS = 0,  /**< "Sectors" */
    GEOM_LBL_SSIZE,        /**< "Sector size" */
    GEOM_LBL_ORDER,        /**< "Sector order" */
    GEOM_LBL_MAP,          /**< "Sector map" (jen při Custom) */
    GEOM_LBL_FILLER,       /**< "Filler" */
    GEOM_LBL_PARAMS        /**< Počet popisků parametrů stopy. */
};


/**
 * @brief Naplní popisky parametrů stopy (přeložené) do pole formuláře.
 *
 * @param out Výstup, nejméně GEOM_LBL_PARAMS položek.
 */
static void track_param_labels ( const char **out )
{
    out[GEOM_LBL_SECTORS] = _ ( "Sectors" );
    out[GEOM_LBL_SSIZE] = _ ( "Sector size" );
    out[GEOM_LBL_ORDER] = _ ( "Sector order" );
    out[GEOM_LBL_MAP] = _ ( "Sector map" );
    out[GEOM_LBL_FILLER] = _ ( "Filler" );
}


/**
 * @brief Řádky parametrů stopy ve formuláři: Sectors, Sector size, Sector order, (Sector map), Filler.
 *
 * Společné pro formulář vybrané stopy a modál #38 Append Tracks. Rozsah
 * počtu sektorů je v bublině stepperu (ne za polem, K06), šířka comb podle
 * nejdelší položky, Filler je hex pole s předponou "0x" bez poznámky za ním.
 *
 * @param prefix     Předpona ID prvků ("ct", "at").
 * @param labels     Popisky z track_param_labels().
 * @param sectors    Počet sektorů (1 až DSK_MAX_SECTORS).
 * @param ssize_idx  Index velikosti sektoru (0 až 3).
 * @param order_idx  Index pořadí (0 až 3).
 * @param filler     Výplňový bajt (0 až 255).
 * @param map        Buffer vlastní mapy sektorů.
 * @param map_size   Velikost bufferu.
 * @return true = uživatel v tomto snímku změnil některou hodnotu.
 * @pre Uvnitř otevřeného formuláře (ui_form_begin()).
 */
static bool track_param_rows ( const char *prefix, const char *const *labels, int *sectors, int *ssize_idx,
                               int *order_idx, int *filler, char *map, size_t map_size )
{
    char id[32];
    bool changed = false;
    const char *ssize_items[4], *order_items[4];
    translate_items ( s_ssize_msgids, ssize_items, 4 );
    translate_items ( s_order_msgids, order_items, 4 );

    ui_form_row ( labels[GEOM_LBL_SECTORS] );
    snprintf ( id, sizeof ( id ), "##%s_sectors", prefix );
    changed |= ui_stepper_int ( id, sectors, 1, DSK_MAX_SECTORS, 1, NULL );
    ui_tooltipf ( _ ( "Range: %d - %d" ), 1, DSK_MAX_SECTORS );

    ui_form_row ( labels[GEOM_LBL_SSIZE] );
    ImGui::SetNextItemWidth ( ui_combo_fit_width ( ssize_items, 4 ) );
    snprintf ( id, sizeof ( id ), "##%s_ssize", prefix );
    changed |= ui_combo ( id, ssize_idx, ssize_items, 4 );

    ui_form_row ( labels[GEOM_LBL_ORDER] );
    ImGui::SetNextItemWidth ( ui_combo_fit_width ( order_items, 4 ) );
    snprintf ( id, sizeof ( id ), "##%s_order", prefix );
    changed |= ui_combo ( id, order_idx, order_items, 4 );

    if ( *order_idx == 3 ) {
        ui_form_row ( labels[GEOM_LBL_MAP] );
        ImGui::SetNextItemWidth ( ui_form_control_width () );
        snprintf ( id, sizeof ( id ), "##%s_map", prefix );
        changed |= ImGui::InputText ( id, map, map_size );
        ui_tooltip ( _ ( "Comma-separated sector IDs" ) );
    }

    ui_form_row ( labels[GEOM_LBL_FILLER] );
    unsigned int v = (unsigned int) ( *filler & 0xFF );
    snprintf ( id, sizeof ( id ), "##%s_filler", prefix );
    if ( ui_hex_field_prefixed ( id, &v, 2 ) ) {
        *filler = (int) ( v & 0xFFu );
        changed = true;
    }
    return changed;
}


/**
 * @brief Tlačítko na pravé hraně formuláře (vlastní řádek); zakázané s bublinou důvodu.
 *
 * @param label   Popisek (tvar `_L()`).
 * @param enabled false = zakázané.
 * @param tip     Přeložený důvod zákazu (bublina i nad zakázaným tlačítkem); NULL = bez bubliny.
 * @return true = stisknuto (jen povolené).
 * @pre Uvnitř otevřeného formuláře.
 */
static bool form_button_right ( const char *label, bool enabled, const char *tip )
{
    ui_form_row_nolabel ();
    const ImVec2 c = ImGui::GetCursorScreenPos ();
    const float right = c.x + ui_form_control_width ();
    const float bw = ui_button_icon_fit_width ( label, NULL );
    ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( right - bw ), c.y ) );
    ImGui::BeginDisabled ( !enabled );
    const bool pressed = ui_button_icon ( label, NULL, UI_BUTTON_DEFAULT, 0.0f );
    ImGui::EndDisabled ();
    if ( !enabled && tip && ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) )
        ui_tooltip_show ( tip );
    return pressed && enabled;
}


/** @brief Rozvržení formuláře posledního snímku pro testy (panel_geometry_imgui_test_form()). */
static st_PANEL_GEOMETRY_TEST_FORM s_test_form = { -1, {}, {}, {}, {}, {}, {} };


st_PANEL_GEOMETRY_TEST_FORM panel_geometry_imgui_test_form ( void )
{
    return s_test_form;
}


/** @brief Svislý rozsah naposledy nakresleného prvku (horní, spodní hrana v px obrazovky). */
static ImVec2 item_y ( void )
{
    return ImVec2 ( ImGui::GetItemRectMin ().y, ImGui::GetItemRectMax ().y );
}


/**
 * @brief Důvod zákazu akce hned pod jejím tlačítkem (nápověda na hraně polí) s vyhrazenou výškou.
 *
 * Výška je v každém snímku výška nejvyššího z možných důvodů zalomeného na
 * šířku polí, takže se oddíly pod tlačítkem při psaní do polí neposouvají.
 *
 * @param reason  Přeložený důvod; NULL = jen vyhrazené místo.
 * @param msgids  Všechny důvody, které se tu mohou objevit (nepřeložené).
 * @param count   Počet položek @p msgids.
 * @return Svislý rozsah nakresleného důvodu; (0, 0) bez důvodu.
 * @pre Uvnitř otevřeného formuláře, hned po form_button_right().
 */
static ImVec2 form_reason_reserved ( const char *reason, const char *const *msgids, int count )
{
    const float wrap = ui_form_control_width ();
    float need = 0.0f, used = 0.0f;
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    for ( int i = 0; i < count; i++ ) {
        const float h = ImGui::CalcTextSize ( _ ( msgids[i] ), NULL, false, wrap ).y;
        if ( h > need ) need = h;
    }
    if ( reason ) used = ImGui::CalcTextSize ( reason, NULL, false, wrap ).y;
    ImGui::PopFont ();
    ImVec2 drawn ( 0.0f, 0.0f );
    if ( reason ) {
        ui_form_hint ( reason );
        drawn = item_y ();
    } else {
        ui_gap ( UI_FORM_HINT_GAP );
    }
    if ( need <= used ) return drawn;
    if ( reason ) ui_gap ( 0.0f );
    ImGui::Dummy ( ImVec2 ( 0.0f, need - used ) );
    return drawn;
}


/**
 * @brief Popisky formuláře vybrané stopy (přeložené) pro ui_form_begin().
 *
 * @param out Výstup, nejméně GEOM_LBL_PARAMS + 1 položek (poslední je "Preset").
 * @return Počet popisků.
 */
static int edit_form_labels ( const char **out )
{
    track_param_labels ( out );
    out[GEOM_LBL_PARAMS] = _ ( "Preset" );
    return GEOM_LBL_PARAMS + 1;
}


/**
 * @brief Šířka, kterou sloupec úprav potřebuje (sloupec popisků, prvky, mřížka 4 sloupců, posuvník).
 *
 * Podle ní render rozhoduje, zda se vedle tabulky vejde formulář, nebo
 * zmizí sloupec LAYOUT či se formulář přesune pod tabulku.
 *
 * @return Šířka v px.
 */
static float edit_form_need_w ( void )
{
    const char *labels[GEOM_LBL_PARAMS + 1];
    const int n = edit_form_labels ( labels );
    float label_w = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        const float w = ImGui::CalcTextSize ( labels[i] ).x;
        if ( w > label_w ) label_w = w;
    }
    const char *order_items[4];
    translate_items ( s_order_msgids, order_items, 4 );
    float control = ui_px ( UI_FORM_CONTROL_MIN_W );
    const float combo = ui_combo_fit_width ( order_items, 4 );
    if ( combo > control ) control = combo;
    const float grid = ui_px ( GEOM_ID_COLS_NARROW * GEOM_ID_PITCH );
    if ( grid > control ) control = grid;
    return ceilf ( label_w + ui_px ( UI_FORM_LABEL_GAP ) + control + ImGui::GetStyle ().ScrollbarSize );
}


/**
 * @brief Mřížka polí ID sektorů: pevné sloupce po GEOM_ID_PITCH od hrany polí, nad každou řadou čísla pozic.
 *
 * Čísla pozic od 1 (JetBrains Mono UI_FONT_SMALL, vedlejší barva). Sloupců je
 * GEOM_ID_COLS_WIDE, když se vejdou do šířky prvků, jinak GEOM_ID_COLS_NARROW.
 *
 * @param e Editační model (si_ids, si_count).
 * @pre Uvnitř otevřeného formuláře, si_loaded a si_count > 0.
 */
static void sector_id_grid ( st_PANEL_GEOM_EDIT_DATA *e )
{
    const float pitch = ui_px ( GEOM_ID_PITCH );
    const int cols = ( ui_form_control_width () >= pitch * (float) GEOM_ID_COLS_WIDE ) ? GEOM_ID_COLS_WIDE
                                                                                     : GEOM_ID_COLS_NARROW;
    const int rows = ( e->si_count + cols - 1 ) / cols;
    char num[12], id[24];    /* num: libovolný int včetně znaménka a NUL */
    for ( int r = 0; r < rows; r++ ) {
        ui_form_row_nolabel ();
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        float num_h = 0.0f;
        {
            ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
            num_h = ImGui::GetFontSize ();
            ImDrawList *dl = ImGui::GetWindowDrawList ();
            for ( int c = 0; c < cols; c++ ) {
                const int i = r * cols + c;
                if ( i >= e->si_count ) break;
                snprintf ( num, sizeof ( num ), "%d", i + 1 );
                dl->AddText ( ImVec2 ( floorf ( o.x + (float) c * pitch ), o.y ), ui_col ( UI_COL_TEXT_SECONDARY ), num );
            }
            ImGui::PopFont ();
        }
        const float fy = floorf ( o.y + num_h + ui_px ( GEOM_ID_NUM_GAP ) );
        for ( int c = 0; c < cols; c++ ) {
            const int i = r * cols + c;
            if ( i >= e->si_count ) break;
            ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + (float) c * pitch ), fy ) );
            unsigned int v = e->si_ids[i];
            snprintf ( id, sizeof ( id ), "##si_id_%d", i );
            if ( ui_dec_field ( id, &v, 255 ) ) e->si_ids[i] = (uint8_t) ( v & 0xFFu );
            ImGui::SameLine ();
        }
        ImGui::NewLine ();
    }
}


/**
 * @brief Sloupec úprav vybrané stopy: nadpis, oddíly GEOMETRY a SECTOR IDS, řádek výsledku.
 *
 * Polohy tlačítek, důvodů a výsledku zapíše do s_test_form.
 *
 * Jeden formulář ui_form_* (dvě levé hrany: nadpisy s popisky a pole;
 * nápovědy, mřížka ID a řádek výsledku na hraně polí). Tlačítka akcí na
 * pravé hraně formuláře otevírají modály #37 a #40.
 *
 * @param g Geometrie.
 * @param e Editační model.
 * @pre Uvnitř dětského okna sloupce úprav; e->sel_track je platná stopa.
 */
static void render_edit_form ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e )
{
    const char *labels[GEOM_LBL_PARAMS + 1];
    const int n = edit_form_labels ( labels );
    if ( !ui_form_begin ( "geom_form", labels, n ) ) return;
    const ImRect &view = ImGui::GetCurrentWindow ()->InnerRect;
    s_test_form = st_PANEL_GEOMETRY_TEST_FORM ();
    s_test_form.frame = ImGui::GetFrameCount ();
    s_test_form.view = ImVec2 ( view.Min.y, view.Max.y );

    /* nadpis: absolutní stopa, vedlejší barvou strana a stopa na straně */
    const int side = panel_geometry_track_side ( g, e->sel_track );
    const int phys = panel_geometry_track_phys ( g, e->sel_track );
    ui_form_row_wide ();
    ImGui::Text ( _ ( "Track %d" ), e->sel_track );
    ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::Text ( _ ( "side %d, track %d on side" ), side, phys );
    ImGui::PopStyleColor ();

    /* --- GEOMETRY --- */
    ui_form_section ( _ ( "Geometry" ) );
    (void) track_param_rows ( "ct", labels, &e->ct_sectors, &e->ct_ssize_idx, &e->ct_order_idx, &e->ct_filler,
                              e->ct_custom_map, sizeof ( e->ct_custom_map ) );
    ui_form_hint ( _ ( "Existing data on the track is lost." ) );
    /* zakázané tlačítko říká proč: řádek hned pod ním je vidět i v nízkém okně, bublina zůstává */
    static const char *const s_ct_reasons[3] = { N_( "The values match the track header." ),
                                                 N_( "Sector count is out of range" ),
                                                 N_( "The sector map must list one ID for each sector" ) };
    const char *ct_msgid = panel_geom_edit_change_invalid_reason ( e, g );
    const char *ct_reason = ct_msgid ? _ ( ct_msgid ) : NULL;
    if ( form_button_right ( _L ( "Change Track" ), ct_reason == NULL, ct_reason ) ) e->pending_ct = true;
    s_test_form.ct_button = item_y ();
    s_test_form.ct_reason = form_reason_reserved ( ct_reason, s_ct_reasons, 3 );

    /* --- SECTOR IDS --- */
    ui_form_section ( _ ( "Sector IDs" ) );
    const char *preset_items[4];
    translate_items ( s_preset_msgids, preset_items, 4 );
    ui_form_row ( labels[GEOM_LBL_PARAMS] );
    ImGui::SetNextItemWidth ( ui_combo_fit_width ( preset_items, 4 ) );
    (void) ui_combo ( "##si_preset", &e->si_preset_idx, preset_items, 4 );
    ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
    const bool can_fill = e->si_loaded && e->si_count > 0 && e->si_preset_idx > 0 && e->si_preset_idx < 4;
    ImGui::BeginDisabled ( !can_fill );
    if ( ui_button ( _L ( "Fill" ), UI_BUTTON_DEFAULT ) && can_fill ) (void) panel_geom_edit_fill_preset ( e );
    ImGui::EndDisabled ();

    const char *ids_msgid = panel_geom_edit_sector_ids_invalid_reason ( e );
    const char *ids_reason = ids_msgid ? _ ( ids_msgid ) : NULL;
    if ( !ids_reason ) {
        ui_form_hint ( _ ( "Position" ) );
        sector_id_grid ( e );
        ui_form_hint ( _ ( "Only the track header changes, sector data stay." ) );
    }
    if ( form_button_right ( _L ( "Write Sector IDs" ), ids_reason == NULL, ids_reason ) ) e->pending_si = true;
    s_test_form.ids_button = item_y ();
    if ( ids_reason ) {
        ui_form_hint ( ids_reason );
        s_test_form.ids_reason = item_y ();
    }

    /* řádek výsledku na hraně polí; zůstává do další operace. Leží na konci formuláře, proto se po neúspěchu
       formulář jednou posune tak, aby důvod nezůstal pod spodní hranou panelu. */
    if ( e->show_result && e->result_msg[0] ) {
        ui_gap ( UI_ROW_GAP );
        ui_form_row_nolabel ();
        panel_maint_result_line ( !e->is_error, e->result_msg );
        s_test_form.result = item_y ();
        if ( e->scroll_to_result ) ImGui::ScrollToItem ( ImGuiScrollFlags_KeepVisibleEdgeY );
    }
    e->scroll_to_result = false;
    ui_form_end ();
}


/* =====================================================================
 *  Modály #37 až #40
 * ===================================================================== */

/**
 * @brief Zapíše výsledek dokončené operace: dirty, žádost o reload a název operace pro stavový řádek.
 *
 * Po neúspěchu požádá o posun formuláře na řádek výsledku (e->scroll_to_result).
 *
 * @param e            Editační model.
 * @param op           Název operace (N_()).
 * @param res          Návratová hodnota operace (EXIT_SUCCESS = úspěch).
 * @param is_dirty     Příznak neuložených změn.
 * @param needs_reload Výstup žádosti o reload.
 */
static void op_done ( st_PANEL_GEOM_EDIT_DATA *e, const char *op, int res, bool *is_dirty, bool *needs_reload )
{
    e->last_op = op;
    if ( res == EXIT_SUCCESS ) {
        if ( is_dirty ) *is_dirty = true;
        if ( needs_reload ) *needs_reload = true;
    } else {
        e->scroll_to_result = true;
    }
}


/**
 * @brief Modál #38 Append Tracks: formulář parametrů předvyplněný poslední stopou, odvozený počet stop.
 *
 * @param g            Geometrie.
 * @param e            Editační model (at_*, pending_at).
 * @param disc         Otevřený disk.
 * @param is_dirty     Příznak neuložených změn.
 * @param needs_reload Výstup žádosti o reload.
 */
static void modal_append ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e, st_MZDSK_DISC *disc,
                           bool *is_dirty, bool *needs_reload )
{
    const char *labels[GEOM_LBL_PARAMS + 2];
    track_param_labels ( labels );
    labels[GEOM_LBL_PARAMS] = _ ( "Count" );
    labels[GEOM_LBL_PARAMS + 1] = _ ( "Total tracks" );
    const char *order_items[4];
    translate_items ( s_order_msgids, order_items, 4 );
    float need = ui_combo_fit_width ( order_items, 4 );
    if ( need < ui_px ( GEOM_MAP_FIELD_W ) ) need = ui_px ( GEOM_MAP_FIELD_W );

    if ( !mzdisk_dlg_form_begin ( "gedit_at_form", &e->pending_at, _ ( "Append Tracks" ), labels,
                                  GEOM_LBL_PARAMS + 2, need ) )
        return;

    const int total = (int) g->total_tracks;
    const int step = ( g->sides == 2 ) ? 2 : 1;
    int max_add = DSK_MAX_TOTAL_TRACKS - total;
    max_add -= max_add % step;
    if ( max_add < step ) max_add = step;

    ui_form_row ( labels[GEOM_LBL_PARAMS] );
    (void) ui_stepper_int ( "##at_count", &e->at_count, step, max_add, step, NULL );
    ui_tooltipf ( _ ( "Range: %d - %d" ), step, max_add );
    (void) track_param_rows ( "at", labels, &e->at_sectors, &e->at_ssize_idx, &e->at_order_idx, &e->at_filler,
                              e->at_custom_map, sizeof ( e->at_custom_map ) );

    char v_total[32];
    snprintf ( v_total, sizeof ( v_total ), "%d -> %d", total, total + e->at_count );
    ui_form_row ( labels[GEOM_LBL_PARAMS + 1] );
    {
        UiMonoFontScope mono;
        ImGui::AlignTextToFramePadding ();
        ImGui::TextUnformatted ( v_total );
    }

    /* stejná pravidla jako operace: neplatné parametry zakážou Append a důvod je v patičce */
    const char *invalid = panel_geom_edit_append_invalid_reason ( e, g );
    if ( mzdisk_dlg_form_end ( invalid ? _ ( invalid ) : NULL, _L ( "Append" ), invalid == NULL, false ) == 1 ) {
        op_done ( e, N_( "Append Tracks" ), panel_geom_edit_append_tracks ( e, disc ), is_dirty, needs_reload );
    }
}


/**
 * @brief Modál #39 Shrink Image: nový počet stop, odvozený počet odebraných stop, červené Shrink (Enter = Cancel).
 *
 * @param g            Geometrie.
 * @param e            Editační model (sh_new_total, pending_sh).
 * @param disc         Otevřený disk.
 * @param is_dirty     Příznak neuložených změn.
 * @param needs_reload Výstup žádosti o reload.
 */
static void modal_shrink ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e, st_MZDSK_DISC *disc,
                           bool *is_dirty, bool *needs_reload )
{
    const char *labels[2] = { _ ( "New total tracks" ), _ ( "Tracks to remove" ) };
    if ( !mzdisk_dlg_form_begin ( "gedit_sh_form", &e->pending_sh, _ ( "Shrink Image" ), labels, 2, 0.0f ) ) return;

    const int total = (int) g->total_tracks;
    const int step = ( g->sides == 2 ) ? 2 : 1;
    /* rozsah zarovnaný na krok (u dvou stran sudé počty), aby tlačítka stepperu nedala neplatnou hodnotu */
    int max_new = ( ( total - 1 ) / step ) * step;
    if ( max_new < step ) max_new = step;
    ui_form_row ( labels[0] );
    (void) ui_stepper_int ( "##sh_total", &e->sh_new_total, step, max_new, step, NULL );
    ui_tooltipf ( _ ( "Range: %d - %d" ), step, max_new );

    const int remove = total - e->sh_new_total;
    char v_remove[48];
    snprintf ( v_remove, sizeof ( v_remove ), ngettext ( "%d track", "%d tracks", (unsigned long) ( remove > 0 ? remove : 0 ) ),
               remove );
    ui_form_row ( labels[1] );
    ImGui::AlignTextToFramePadding ();
    ImGui::TextUnformatted ( v_remove );

    /* stejná pravidla jako operace (ručně zapsaný lichý počet u dvou stran): Shrink zakázané, důvod v patičce */
    const char *invalid = panel_geom_edit_shrink_invalid_reason ( e, g );
    if ( mzdisk_dlg_form_end_danger ( invalid ? _ ( invalid ) : NULL,
                                      _ ( "WARNING: Data on removed tracks will be permanently lost!" ), _L ( "Shrink" ),
                                      invalid == NULL ) == 1 ) {
        op_done ( e, N_( "Shrink Image" ), panel_geom_edit_shrink ( e, disc ), is_dirty, needs_reload );
    }
}


/**
 * @brief Modály panelu: #37 Change Track, #38 Append Tracks, #39 Shrink Image, #40 Edit Sector IDs.
 *
 * #37 a #40 mají obsah z dávky D2 beze změny (mzdisk_dlg_confirm()); #38 a #39
 * jsou formuláře (K16). Po potvrzení proběhne operace, výsledek jde do
 * result_msg a název operace do e->last_op.
 *
 * @param g            Geometrie.
 * @param e            Editační model.
 * @param disc         Otevřený disk.
 * @param is_dirty     Příznak neuložených změn.
 * @param needs_reload Výstup žádosti o reload.
 */
static void render_modals ( const st_PANEL_GEOMETRY_DATA *g, st_PANEL_GEOM_EDIT_DATA *e, st_MZDSK_DISC *disc,
                            bool *is_dirty, bool *needs_reload )
{
    /* #37 Change Track (buňka A s řádky) */
    {
        char v_track[16], v_geom[48];
        snprintf ( v_track, sizeof ( v_track ), "%d", e->ct_track );
        snprintf ( v_geom, sizeof ( v_geom ), "%d x %d B", e->ct_sectors, 128 << e->ct_ssize_idx );
        const st_MZDISK_DLG_ROW rows[2] = {
            { _ ( "Track" ), v_track, false },
            { _ ( "New geometry" ), v_geom, false },
        };
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Change Track" );
        c.rows = rows;
        c.row_count = 2;
        c.warning = _ ( "WARNING: Existing data on this track will be lost!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Change" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "gedit_ct_confirm", &e->pending_ct, &c ) == 1 ) {
            op_done ( e, N_( "Change Track" ), panel_geom_edit_change_track ( e, disc ), is_dirty, needs_reload );
        }
    }

    modal_append ( g, e, disc, is_dirty, needs_reload );
    modal_shrink ( g, e, disc, is_dirty, needs_reload );

    /* #40 Edit Sector IDs (nedestruktivní potvrzení s řádky; poznámka jako text nad řádky) */
    {
        char v_track[16], v_count[16], ids_str[256];
        snprintf ( v_track, sizeof ( v_track ), "%d", e->si_track );
        snprintf ( v_count, sizeof ( v_count ), "%d", e->si_count );
        ids_str[0] = '\0';
        int pos = 0;
        for ( int i = 0; i < e->si_count && pos < (int) sizeof ( ids_str ) - 8; i++ ) {
            if ( i > 0 ) pos += snprintf ( ids_str + pos, sizeof ( ids_str ) - (size_t) pos, ", " );
            pos += snprintf ( ids_str + pos, sizeof ( ids_str ) - (size_t) pos, "%d", e->si_ids[i] );
        }
        const st_MZDISK_DLG_ROW rows[3] = {
            { _ ( "Track" ), v_track, false },
            { _ ( "Sectors" ), v_count, false },
            { _ ( "New" ), ids_str, true },
        };
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Edit Sector IDs" );
        c.text = _ ( "Only sector IDs in the track header will be modified. Sector data remains unchanged." );
        c.rows = rows;
        c.row_count = 3;
        c.confirm_label = _L ( "Apply" );
        c.destructive = false;
        if ( mzdisk_dlg_confirm ( "gedit_si_confirm", &e->pending_si, &c ) == 1 ) {
            op_done ( e, N_( "Write Sector IDs" ), panel_geom_edit_apply_sector_ids ( e, disc ), is_dirty,
                      needs_reload );
        }
    }
}


/* =====================================================================
 *  Vstupní bod
 * ===================================================================== */

extern "C" void panel_geometry_render ( st_PANEL_GEOMETRY_DATA *geom, st_PANEL_GEOM_EDIT_DATA *edit,
                                        st_MZDSK_DISC *disc, bool busy, bool *is_dirty, bool *needs_reload )
{
    if ( needs_reload ) *needs_reload = false;
    if ( !geom || !edit || !geom->is_loaded || geom->total_tracks == 0 ) {
        ImGui::TextDisabled ( "%s", _ ( "No geometry data available." ) );
        return;
    }
    const int total = (int) geom->total_tracks;
    if ( edit->sel_track < 0 || edit->sel_track >= total ) {
        panel_geom_edit_select_track ( edit, geom, ( edit->sel_track < 0 ) ? 0 : total - 1 );
    }

    render_toolbar ( geom, edit, busy );
    ui_gap ( PANEL_TOOLBAR_BODY_GAP );

    /* rozvržení: tabulka vlevo a formulář vpravo; v úzkém okně nejdřív zmizí LAYOUT, pak formulář pod tabulku */
    /* řádky tabulky se skupinami stejných stop (K09), z modelu v každém snímku */
    st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int nrows = panel_geometry_build_rows ( geom, edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    st_GEOM_TABLE_DIMS d;
    table_dims ( geom, rows, nrows, &d );
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float gap = ui_px ( GEOM_COLUMN_GAP );
    const float form_need = busy ? 0.0f : edit_form_need_w ();
    bool show_layout = true;
    bool stacked = false;
    if ( avail.x - d.table_w - gap < form_need ) {
        if ( avail.x - d.table_w_no_layout - gap >= form_need ) show_layout = false;
        else stacked = true;
    }

    if ( !stacked ) {
        const float table_w = show_layout ? d.table_w : d.table_w_no_layout;
        render_track_table ( geom, edit, rows, nrows, &d, show_layout, table_w, avail.y );
        ImGui::SameLine ( 0.0f, gap );
        ImGui::BeginChild ( "##geom_edit", ImVec2 ( avail.x - table_w - gap, avail.y ) );
        if ( busy ) panel_dir_imgui_busy_notice ( "geom_busy" );
        else render_edit_form ( geom, edit );
        ImGui::EndChild ();
    } else {
        show_layout = ( d.table_w <= avail.x );
        const float table_w = show_layout ? d.table_w : ( d.table_w_no_layout < avail.x ? d.table_w_no_layout : avail.x );
        const float row_h = ui_px ( UI_TOOL_ROW_H );
        float table_h = floorf ( avail.y * GEOM_STACK_TABLE_FRAC );
        const float min_h = row_h * (float) ( GEOM_STACK_TABLE_MIN_ROWS + 1 );
        if ( table_h < min_h ) table_h = min_h;
        /* prázdné místo pod posledním řádkem připadne formuláři (tlačítko Change Track s důvodem zákazu) */
        const float content_h = row_h * (float) ( nrows + 1 ) + 2.0f * ui_border_px ();
        if ( table_h > content_h ) table_h = content_h;
        if ( table_h > avail.y ) table_h = avail.y;
        render_track_table ( geom, edit, rows, nrows, &d, show_layout, table_w, table_h );
        ui_gap ( UI_GROUP_GAP );
        const ImVec2 rest = ImGui::GetContentRegionAvail ();
        ImGui::BeginChild ( "##geom_edit", ImVec2 ( rest.x, rest.y > row_h ? rest.y : row_h ) );
        if ( busy ) panel_dir_imgui_busy_notice ( "geom_busy" );
        else render_edit_form ( geom, edit );
        ImGui::EndChild ();
    }

    if ( busy ) {
        /* modály se během úlohy nekreslí: otevřený by zůstal viset a po úloze by se objevil sám */
        edit->pending_ct = false;
        edit->pending_at = false;
        edit->pending_sh = false;
        edit->pending_si = false;
    } else {
        render_modals ( geom, edit, disc, is_dirty, needs_reload );
    }
}
