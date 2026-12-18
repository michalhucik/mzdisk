/**
 * @file panel_map_imgui.cpp
 * @brief ImGui render mapy bloků (Block Map) podle konceptu D4: soubory barvami palety, výběr, USAGE, FILES a SELECTED.
 *
 * Rozvržení podle `devdocs/mzdisk/10-redesign/concepts/d4-map.spec.md`
 * a `d4-map-states.spec.md`: řádek souhrnu, pruh rozvržení přes celou
 * šířku a tělo ve dvou sloupcích. Vlevo BOOT TRACK (CP/M, MRS, BOOT_ONLY)
 * a mřížka bloků s popisky řádků, vpravo USAGE, tabulka FILES a SELECTED
 * s tlačítkem "Show in Directory". Disk bez FS ukáže prázdný stav, BOOT_ONLY
 * jen boot řadu, USAGE a větu.
 *
 * Data (typy, vlastníci, barvy, počty, pruh, výběr) počítá panel_map.c;
 * tento soubor jen kreslí a mění výběr. Barvy mapy jsou konstanty
 * PANEL_MAP_COL_* a panel_map_palette (0xRRGGBB, převod panel_map_rgb() z panel_map_imgui.h),
 * ostatní barvy tokeny uikit. Rozměry v logických px přes ui_px().
 * Prvky mapy nemají klávesovou navigaci ImGui (ImGuiItemFlags_NoNav):
 * šipky, Enter a Esc obsluhuje mapa sama (map_keys()).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#include "panels/panel_map.h"
#include "panels/panel_fsmz.h"
#include "i18n.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_map_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Výška řádku souhrnu (logické px). */
#define MAP_SUMMARY_H 24.0f

/** @brief Mezera mezi dvojicemi souhrnu "351 blocks" a "2 KB per block" (logické px). */
#define MAP_SUMMARY_PAIR_GAP 24.0f

/** @brief Mezera mezi číslem a slovem souhrnu (logické px). */
#define MAP_SUMMARY_WORD_GAP 6.0f

/** @brief Výška pruhu rozvržení disku (logické px). */
#define MAP_BAR_H 20.0f

/** @brief Nejmenší šířka segmentu pruhu rozvržení (logické px). */
#define MAP_BAR_SEG_MIN 4.0f

/** @brief Vodorovné odsazení textu v segmentu pruhu; text se kreslí, jen když se vejde i s ním (logické px). */
#define MAP_BAR_TEXT_PAD 4.0f

/** @brief Šířka pravého sloupce (USAGE, FILES, SELECTED) při široké ploše (logické px). */
#define MAP_SIDE_W 300.0f

/** @brief Nejmenší šířka pravého sloupce v úzké ploše (logické px). */
#define MAP_SIDE_W_MIN 240.0f

/** @brief Šířka plochy obsahu, pod kterou se pravý sloupec zužuje (logické px). */
#define MAP_SIDE_NARROW_BELOW 760.0f

/** @brief Výška řádku seznamu USAGE (logické px). */
#define MAP_USAGE_ROW_H 20.0f

/** @brief Strana čtverečku barvy v USAGE a FILES (logické px). */
#define MAP_SWATCH 12.0f

/** @brief Mezera mezi čtverečkem a názvem v USAGE (logické px). */
#define MAP_SWATCH_GAP 8.0f

/** @brief Šířka sloupce USAGE v BOOT_ONLY (jeden sloupec, logické px). */
#define MAP_USAGE_ONE_COL_W 240.0f

/** @brief Rozestup čar šrafy (logické px). */
#define MAP_HATCH_STEP 4.0f

/** @brief Mezera mezi popiskem řádku mřížky a první buňkou (logické px). */
#define MAP_ROW_LABEL_GAP 8.0f

/** @brief Nejmenší rozestup popisků řádků mřížky; řidší mřížka dostane popisek u každého k-tého řádku (logické px). */
#define MAP_ROW_LABEL_MIN_PITCH 48.0f

/** @brief Rozestup řádků mřížky, od kterého má popisek každý řádek (logické px). */
#define MAP_ROW_LABEL_EVERY_PITCH 20.0f

/** @brief Mezera mezi ikonou a větou prázdného stavu (logické px, jako UT_EMPTY_GAP v uikit). */
#define MAP_EMPTY_GAP 8.0f

/** @brief Mezera mezi popiskem oddílu (verzálky) a jeho obsahem (logické px). */
#define MAP_CAPTION_GAP 4.0f

/**
 * @brief Celková šířka sloupce čtverečku barvy v tabulce FILES včetně vnitřních okrajů buňky (logické px, R09).
 *
 * Obsah sloupce je MAP_FILES_SWATCH_COL_W - 2 x UI_TOOL_CELL_PAD_X = 12 px
 * (přesně čtvereček MAP_SWATCH); dřív 28 px obsahu + 16 px okrajů = 44 px.
 */
#define MAP_FILES_SWATCH_COL_W 28.0f

/** @brief Nejširší počet bloků, pro který musí stačit sloupec BLOCKS (4 číslice, PANEL_MAP_MAX_BLOCKS 4096). */
#define MAP_FILES_BLOCKS_SAMPLE "9999"

/** @brief Velikost bufferu textu popisku po převodu na verzálky. */
#define MAP_UPPER_MAX 96

/** @brief Velikost bufferu zobrazovaného jména souboru (FSMZ UTF-8 až 4 bajty na znak). */
#define MAP_NAME_MAX 96


/** @brief Způsob kreslení buňky (a čtverečku USAGE). */
typedef enum en_MAP_CELL_KIND {
    MAP_CELL_FILLED = 0,    /**< Plná buňka barvou. */
    MAP_CELL_HOLLOW,        /**< Dutá buňka (volný blok): obrys PANEL_MAP_COL_FREE_OUTLINE. */
    MAP_CELL_HATCH          /**< Šrafa (Over area, Not on disk). */
} en_MAP_CELL_KIND;


/**
 * @brief Způsob kreslení typu bloku: volno dutě, Over area a Not on disk šrafou, ostatní plně.
 *
 * @param type Typ bloku.
 * @return Způsob kreslení.
 */
static en_MAP_CELL_KIND type_kind ( en_MAP_BLOCK_TYPE type )
{
    switch ( type ) {
        case MAP_BLOCK_FREE:        return MAP_CELL_HOLLOW;
        case MAP_BLOCK_OVER:
        case MAP_BLOCK_NOT_ON_DISK: return MAP_CELL_HATCH;
        default:                    return MAP_CELL_FILLED;
    }
}


/**
 * @brief Barva plného typu bloku v buňce, pruhu a USAGE (soubory souhrnně PANEL_MAP_COL_FILES).
 *
 * @param type Typ bloku.
 * @return Barva 0xRRGGBB; pro dutý a šrafovaný typ plocha PANEL_MAP_COL_BAR_FREE.
 */
static uint32_t type_rgb ( en_MAP_BLOCK_TYPE type )
{
    switch ( type ) {
        case MAP_BLOCK_FILE:      return PANEL_MAP_COL_FILES;
        case MAP_BLOCK_SYSTEM:    return PANEL_MAP_COL_SYSTEM;
        case MAP_BLOCK_RESERVED:  return PANEL_MAP_COL_SYSTEM;
        case MAP_BLOCK_META:      return PANEL_MAP_COL_META;
        case MAP_BLOCK_DIR:       return PANEL_MAP_COL_DIR;
        case MAP_BLOCK_BOOTSTRAP: return PANEL_MAP_COL_BOOTSTRAP;
        case MAP_BLOCK_BAD:       return PANEL_MAP_COL_BAD;
        default:                  return PANEL_MAP_COL_BAR_FREE;
    }
}


/**
 * @brief Barva bloku mřížky: soubor barvou palety svého vlastníka, sirotčí soubor PANEL_MAP_COL_FILES, jinak podle typu.
 *
 * @param d Model.
 * @param b Blok (0..block_count-1).
 * @return Barva 0xRRGGBB.
 */
static uint32_t block_rgb ( const st_PANEL_MAP_DATA *d, int b )
{
    const int owner = d->owner[b];
    if ( d->blocks[b] == MAP_BLOCK_FILE && owner >= 0 && owner < d->file_total ) {
        return panel_map_palette[d->files[owner].color % PANEL_MAP_PALETTE_COUNT];
    }
    return type_rgb ( d->blocks[b] );
}


/* panel_map_draw_hatch(): dokumentace v panel_map_imgui.h */
void panel_map_draw_hatch ( ImDrawList *dl, ImVec2 a, ImVec2 b )
{
    dl->AddRectFilled ( a, b, panel_map_rgb ( PANEL_MAP_COL_HATCH_BG ) );
    const float step = ui_px ( MAP_HATCH_STEP );
    const float h = b.y - a.y;
    const float bw = ui_border_px ();
    dl->PushClipRect ( a, b, true );
    for ( float x = a.x - h; x < b.x; x += step ) {
        dl->AddLine ( ImVec2 ( x, b.y ), ImVec2 ( x + h, a.y ), panel_map_rgb ( PANEL_MAP_COL_HATCH ), bw );
    }
    dl->PopClipRect ();
}


/**
 * @brief Nakreslí čtverec buňky nebo čtverečku podle způsobu kreslení.
 *
 * @param dl   Seznam kreslení.
 * @param p    Levý horní roh.
 * @param s    Strana v px.
 * @param kind Způsob kreslení.
 * @param rgb  Barva plného čtverce (0xRRGGBB).
 * @param alpha_pct Krytí plného čtverce v procentech (100 = bez ztlumení; ztlumení
 *                  podle typu dává panel_map_dim_alpha_pct()); dutý a šrafa beze změny.
 */
static void draw_square ( ImDrawList *dl, ImVec2 p, float s, en_MAP_CELL_KIND kind, uint32_t rgb, int alpha_pct )
{
    const ImVec2 q ( p.x + s, p.y + s );
    switch ( kind ) {
        case MAP_CELL_HOLLOW:
            dl->AddRect ( p, q, panel_map_rgb ( PANEL_MAP_COL_FREE_OUTLINE ), 0.0f, ui_border_px () );
            break;
        case MAP_CELL_HATCH:
            panel_map_draw_hatch ( dl, p, q );
            break;
        default:
            dl->AddRectFilled ( p, q, panel_map_rgb ( rgb, (float) alpha_pct / 100.0f ) );
            break;
    }
}


/* panel_map_draw_caption(): dokumentace v panel_map_imgui.h */
float panel_map_draw_caption ( ImDrawList *dl, ImVec2 pos, const char *text )
{
    char upper[MAP_UPPER_MAX];
    ui_text_upper ( upper, (int) sizeof ( upper ), text ? text : "" );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImFont *font = ImGui::GetFont ();
    const float fs = ImGui::GetFontSize ();
    const float tracking = fs * UI_FORM_SECTION_TRACKING;
    const ImU32 col = ui_col ( UI_COL_TEXT_SECONDARY );
    float x = pos.x;
    const char *c = upper;
    const char *end = upper + strlen ( upper );
    while ( c < end ) {
        unsigned int cp = 0;
        const int bytes = ImTextCharFromUtf8 ( &cp, c, end );
        if ( bytes <= 0 ) break;
        dl->AddText ( font, fs, ImVec2 ( x, pos.y ), col, c, c + bytes );
        x += font->CalcTextSizeA ( fs, FLT_MAX, 0.0f, c, c + bytes ).x + tracking;
        c += bytes;
    }
    ImGui::PopFont ();
    return ceilf ( x - pos.x );
}


/* panel_map_draw_segment_bar(): dokumentace v panel_map_imgui.h */
int panel_map_draw_segment_bar ( ImDrawList *dl, ImVec2 o, float w, float h, const st_PANEL_MAP_BAR_SEG *segs, int n,
                                 float text_min_w, bool hover_ok )
{
    int last = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( segs[i].width > 0.0f ) last = i;
    }
    const ImVec2 mouse = ImGui::GetIO ().MousePos;
    int hovered = -1;
    float x = o.x;
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    for ( int i = 0; i <= last; i++ ) {
        const st_PANEL_MAP_BAR_SEG *seg = &segs[i];
        if ( seg->width <= 0.0f ) continue;
        const ImVec2 a ( floorf ( x ), o.y );
        const ImVec2 b ( ( i == last ) ? o.x + w : floorf ( x + seg->width ), o.y + h );
        if ( seg->hatch ) {
            panel_map_draw_hatch ( dl, a, b );
        } else {
            dl->AddRectFilled ( a, b, seg->fill );
        }
        if ( seg->text && b.x - a.x >= text_min_w ) {
            const ImVec2 ts = ImGui::CalcTextSize ( seg->text );
            if ( ts.x + 2.0f * ui_px ( MAP_BAR_TEXT_PAD ) <= b.x - a.x ) {
                dl->AddText ( ImVec2 ( floorf ( a.x + ( b.x - a.x - ts.x ) * 0.5f ), floorf ( a.y + ( h - ts.y ) * 0.5f ) ),
                              seg->text_col, seg->text );
            }
        }
        if ( hover_ok && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y ) hovered = i;
        x += seg->width;
    }
    ImGui::PopFont ();
    dl->AddRect ( o, ImVec2 ( o.x + w, o.y + h ), ui_col ( UI_COL_BORDER ), 0.0f, ui_border_px () );
    return hovered;
}


/**
 * @brief Popisek oddílu: verzálky prostrkané jako ui_form_section(), UI_FONT_SMALL, vedlejší barva, pod ním mezera MAP_CAPTION_GAP.
 *
 * Text kreslí panel_map_draw_caption() (proložení písmen R06 finální
 * opravné vlny D4, sdílené s kartami Info).
 *
 * @param text Přeložený popisek.
 * @pre Uvnitř okna se svislou mezerou prvků 0 (map_begin_spacing()).
 * @post Kurzor je pod popiskem a mezerou MAP_CAPTION_GAP.
 */
static void map_caption ( const char *text )
{
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = panel_map_draw_caption ( ImGui::GetWindowDrawList (), p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ImGui::GetTextLineHeight () ) );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( MAP_CAPTION_GAP ) ) );
}


/**
 * @brief Výška popisku oddílu map_caption() včetně mezery pod ním (px).
 * @return Výška v px.
 */
static float map_caption_h ( void )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float h = ImGui::GetTextLineHeight ();
    ImGui::PopFont ();
    return h + ui_px ( MAP_CAPTION_GAP );
}


/**
 * @brief Svislá mezera daná v logických px (při svislé mezeře prvků 0).
 * @param logical Výška v logických px.
 */
static void map_vgap ( float logical )
{
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( logical ) ) );
}


/**
 * @brief Zobrazované jméno souboru: CP/M s userem jiným než 0 s příponou " (uN)", FSMZ v kódování adresáře (UTF-8).
 *
 * @param d          Model.
 * @param f          Index souboru.
 * @param charset    Kódování jmen FSMZ (en_MZDSK_NAME_CHARSET).
 * @param with_user  true = u CP/M doplnit " (uN)" pro user != 0.
 * @param buf        Výstup.
 * @param size       Velikost výstupu.
 */
static void file_name ( const st_PANEL_MAP_DATA *d, int f, int charset, bool with_user, char *buf, size_t size )
{
    const st_PANEL_MAP_FILE_KEY *k = &d->files[f].key;
    if ( d->fs_type == MZDSK_FS_FSMZ ) {
        panel_fsmz_mzname_utf8 ( k->name, charset, buf, (int) size );
    } else if ( d->fs_type == MZDSK_FS_CPM && with_user && k->user > 0 ) {
        snprintf ( buf, size, "%s (u%d)", k->name, k->user );
    } else {
        snprintf ( buf, size, "%s", k->name );
    }
}


/**
 * @brief Text velikosti bloku pro souhrn: "256 B", "2 KB".
 *
 * @param bytes Velikost bloku v bajtech.
 * @param buf   Výstup.
 * @param size  Velikost výstupu.
 */
static void block_size_text ( uint32_t bytes, char *buf, size_t size )
{
    if ( bytes >= 1024 && bytes % 1024 == 0 ) {
        snprintf ( buf, size, "%u KB", (unsigned) ( bytes / 1024 ) );
    } else {
        snprintf ( buf, size, "%u B", (unsigned) bytes );
    }
}


/**
 * @brief Řádek souhrnu: "N blocks" a "S per block" (čísla JetBrains Mono, slova vedlejší barvou).
 *
 * Počty used / free jsou jen v USAGE.
 *
 * @param d Model s mřížkou.
 * @post Kurzor je pod řádkem (výška MAP_SUMMARY_H).
 */
static void render_summary ( const st_PANEL_MAP_DATA *d )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( MAP_SUMMARY_H );
    const float y = floorf ( o.y + ( h - ImGui::GetFontSize () ) * 0.5f );

    char num[24], size[24];
    snprintf ( num, sizeof ( num ), "%d", d->block_count );
    block_size_text ( d->block_size, size, sizeof ( size ) );
    const char *w_blocks = ngettext ( "block", "blocks", (unsigned long) d->block_count );
    const char *w_per = _ ( "per block" );

    float x = o.x;
    {
        UiMonoFontScope mono;
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT ), num );
        x += ImGui::CalcTextSize ( num ).x;
    }
    x += ui_px ( MAP_SUMMARY_WORD_GAP );
    dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), w_blocks );
    x += ImGui::CalcTextSize ( w_blocks ).x + ui_px ( MAP_SUMMARY_PAIR_GAP );
    {
        UiMonoFontScope mono;
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT ), size );
        x += ImGui::CalcTextSize ( size ).x;
    }
    x += ui_px ( MAP_SUMMARY_WORD_GAP );
    dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), w_per );
    ImGui::Dummy ( ImVec2 ( 1.0f, h ) );
}


/**
 * @brief Pruh rozvržení disku přes celou šířku: segmenty v poměru bajtů, text jen u Files a Free, bublina.
 *
 * Šířky počítá panel_map_bar_widths() (nejméně MAP_BAR_SEG_MIN, co tím
 * přibude, ubere se z nejširšího segmentu), kreslí
 * panel_map_draw_segment_bar() (sdílené s pruhem Info). Text se kreslí
 * jen do segmentů Files (PANEL_MAP_COL_BAR_TEXT)
 * a Free (vedlejší barva), a to jen když se vejde; ostatní kategorie mají
 * název v bublině. Bublina: název, doplňující popis (detail segmentu),
 * podíl na disku v procentech a počet obsazených bloků (panel_map_used_count()).
 *
 * @param d Model s has_disk_layout.
 * @post Kurzor je pod pruhem (výška MAP_BAR_H).
 */
static void render_layout_bar ( const st_PANEL_MAP_DATA *d )
{
    const float w = ImGui::GetContentRegionAvail ().x;
    const float h = ui_px ( MAP_BAR_H );
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    ImGui::Dummy ( ImVec2 ( w, h ) );
    if ( !d->has_disk_layout || d->layout_total_bytes == 0 || d->layout_segment_count <= 0 ) return;

    const int n = d->layout_segment_count;
    uint64_t sizes[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    float seg_w[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    for ( int i = 0; i < n; i++ ) sizes[i] = d->layout_segments[i].size_bytes;
    panel_map_bar_widths ( sizes, n, w, ui_px ( MAP_BAR_SEG_MIN ), seg_w );

    st_PANEL_MAP_BAR_SEG segs[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    for ( int i = 0; i < n; i++ ) {
        const st_PANEL_MAP_LAYOUT_SEGMENT *seg = &d->layout_segments[i];
        const bool files = ( seg->type == MAP_BLOCK_FILE );
        segs[i].width = seg_w[i];
        segs[i].hatch = ( type_kind ( seg->type ) == MAP_CELL_HATCH );
        segs[i].fill = panel_map_rgb ( type_rgb ( seg->type ) );
        /* text jen u Files a Free, ostatní kategorie mají název v bublině */
        segs[i].text = ( files || seg->type == MAP_BLOCK_FREE ) ? _ ( seg->label ) : NULL;
        segs[i].text_col = files ? panel_map_rgb ( PANEL_MAP_COL_BAR_TEXT ) : ui_col ( UI_COL_TEXT_SECONDARY );
    }
    const int hovered = panel_map_draw_segment_bar ( ImGui::GetWindowDrawList (), o, w, h, segs, n, 0.0f,
                                                     ImGui::IsWindowHovered ( ImGuiHoveredFlags_ChildWindows ) );

    if ( hovered >= 0 ) {
        const st_PANEL_MAP_LAYOUT_SEGMENT *seg = &d->layout_segments[hovered];
        const double pct = 100.0 * (double) seg->size_bytes / (double) d->layout_total_bytes;
        char tip[512];
        int len = snprintf ( tip, sizeof ( tip ), _ ( "%s: %.1f %% of the disk" ), _ ( seg->label ), pct );
        if ( seg->detail && len > 0 && len < (int) sizeof ( tip ) ) {
            len += snprintf ( tip + len, sizeof ( tip ) - (size_t) len, "\n%s", _ ( seg->detail ) );
        }
        if ( len > 0 && len < (int) sizeof ( tip ) ) {
            const int used = panel_map_used_count ( d );
            snprintf ( tip + len, sizeof ( tip ) - (size_t) len,
                       ngettext ( "\nUsed: %d of %d block", "\nUsed: %d of %d blocks", (unsigned long) d->block_count ),
                       used, d->block_count );
        }
        ui_tooltip_show ( tip );
    }
}


/**
 * @brief Jedna řada buněk BOOT TRACK (16 bloků boot stopy) od levého okraje.
 *
 * Při výběru souboru jsou plné buňky ztlumené (krytí panel_map_dim_alpha_pct(),
 * struktury PANEL_MAP_DIM_STRUCT_ALPHA_PCT). Nad buňkou bublina s číslem
 * bloku boot stopy a typem.
 *
 * @param d    Model s has_boot_map.
 * @param cell Strana buňky v px.
 * @param gap  Mezera mezi buňkami v px.
 * @post Kurzor je pod řadou.
 */
static void render_boot_row ( const st_PANEL_MAP_DATA *d, float cell, float gap )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const int n = d->boot_block_count;
    const ImVec2 mouse = ImGui::GetIO ().MousePos;
    const bool win_hovered = ImGui::IsWindowHovered ();
    for ( int i = 0; i < n; i++ ) {
        const ImVec2 p ( floorf ( o.x + (float) i * ( cell + gap ) ), o.y );
        const en_MAP_BLOCK_TYPE t = d->boot_blocks[i];
        draw_square ( dl, p, cell, type_kind ( t ), type_rgb ( t ), d->has_selection ? panel_map_dim_alpha_pct ( t ) : 100 );
        if ( win_hovered && mouse.x >= p.x && mouse.x < p.x + cell && mouse.y >= p.y && mouse.y < p.y + cell ) {
            dl->AddRect ( p, ImVec2 ( p.x + cell, p.y + cell ), panel_map_rgb ( PANEL_MAP_COL_HOVER ), 0.0f,
                          ui_border_px () );
            ui_tooltip_showf ( _ ( "Boot track block %d\n%s" ), i, _ ( panel_map_type_label ( t, d->fs_type ) ) );
        }
    }
    ImGui::Dummy ( ImVec2 ( n > 0 ? (float) n * ( cell + gap ) - gap : 1.0f, cell ) );
}


/**
 * @brief Bublina buňky mřížky: blok, stopa a sektory, vlastník (jméno souboru) nebo typ bloku.
 *
 * @param d       Model.
 * @param disc    Disk pro panel_map_block_location() (smí být NULL).
 * @param charset Kódování jmen FSMZ.
 * @param b       Blok pod ukazatelem.
 */
static void grid_tooltip ( const st_PANEL_MAP_DATA *d, st_MZDSK_DISC *disc, int charset, int b )
{
    char loc[48];
    if ( !panel_map_block_location ( d, disc, b, loc, sizeof ( loc ) ) ) snprintf ( loc, sizeof ( loc ), "-" );
    char owner[MAP_NAME_MAX];
    const int f = d->owner[b];
    if ( d->blocks[b] == MAP_BLOCK_FILE && f >= 0 && f < d->file_total ) {
        file_name ( d, f, charset, true, owner, sizeof ( owner ) );
    } else {
        snprintf ( owner, sizeof ( owner ), "%s", _ ( panel_map_type_label ( d->blocks[b], d->fs_type ) ) );
    }
    ui_tooltip_showf ( _ ( "Block %d\nTrack / sector: %s\n%s" ), b, loc, owner );
}


/**
 * @brief Mřížka bloků s popisky řádků: kreslení, bublina a klik (výběr souboru nebo jeho zrušení).
 *
 * Plocha je jedna neviditelná položka; blok pod ukazatelem se počítá
 * z polohy myši (mezery mezi buňkami žádný blok nemají). Klik do buňky
 * souboru vybere soubor (panel_map_select_block()) a požádá FILES o posun
 * na jeho řádek; klik do jiné buňky výběr zruší. Popisek řádku (číslo
 * prvního bloku, JetBrains Mono UI_FONT_SMALL, vedlejší barva) má každý
 * řádek při rozestupu aspoň MAP_ROW_LABEL_EVERY_PITCH, jinak každý k-tý
 * (k mocnina 2, k * rozestup >= MAP_ROW_LABEL_MIN_PITCH).
 *
 * @param d       Model s mřížkou.
 * @param disc    Disk pro bublinu (smí být NULL).
 * @param charset Kódování jmen FSMZ.
 * @param cell    Strana buňky v px.
 * @param gap     Mezera mezi buňkami v px.
 * @param cols    Počet sloupců (>= 1).
 * @param label_w Šířka sloupce popisků včetně mezery MAP_ROW_LABEL_GAP v px.
 */
static void render_grid ( st_PANEL_MAP_DATA *d, st_MZDSK_DISC *disc, int charset,
                          float cell, float gap, int cols, float label_w )
{
    const int n = d->block_count;
    const int rows = ( n + cols - 1 ) / cols;
    const float pitch = cell + gap;
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const ImVec2 g0 ( o.x + label_w, o.y );
    const float gw = (float) cols * pitch - gap;
    const float gh = (float) rows * pitch - gap;

    ImGui::InvisibleButton ( "##map_grid", ImVec2 ( label_w + gw, gh > 1.0f ? gh : 1.0f ) );
    const bool hovered = ImGui::IsItemHovered ();
    const bool clicked = ImGui::IsItemClicked ( ImGuiMouseButton_Left );

    int hb = -1;
    if ( hovered ) {
        const ImVec2 m = ImGui::GetIO ().MousePos;
        const float rx = m.x - g0.x;
        const float ry = m.y - g0.y;
        if ( rx >= 0.0f && ry >= 0.0f ) {
            const int c = (int) ( rx / pitch );
            const int r = (int) ( ry / pitch );
            const bool in_cell = ( rx - (float) c * pitch ) < cell && ( ry - (float) r * pitch ) < cell;
            const int b = r * cols + c;
            if ( in_cell && c < cols && b < n ) hb = b;
        }
    }
    if ( clicked && hb >= 0 ) {
        if ( panel_map_select_block ( d, hb ) ) d->scroll_files = true;
    }

    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 clip_min = dl->GetClipRectMin ();
    const ImVec2 clip_max = dl->GetClipRectMax ();

    /* popisky řádků */
    int every = 1;
    if ( pitch < ui_px ( MAP_ROW_LABEL_EVERY_PITCH ) ) {
        while ( (float) every * pitch < ui_px ( MAP_ROW_LABEL_MIN_PITCH ) ) every *= 2;
    }
    {
        ImFont *mono = ui_font_mono ();
        ImGui::PushFont ( mono, UI_FONT_SMALL );
        const float fs = ImGui::GetFontSize ();
        for ( int r = 0; r < rows; r += every ) {
            const float y = g0.y + (float) r * pitch;
            if ( y + cell < clip_min.y || y > clip_max.y ) continue;
            char lab[16];
            snprintf ( lab, sizeof ( lab ), "%d", r * cols );
            const float tw = ImGui::CalcTextSize ( lab ).x;
            dl->AddText ( ImVec2 ( floorf ( g0.x - ui_px ( MAP_ROW_LABEL_GAP ) - tw ),
                                   floorf ( y + ( cell - fs ) * 0.5f ) ),
                          ui_col ( UI_COL_TEXT_SECONDARY ), lab );
        }
        ImGui::PopFont ();
    }

    /* buňky */
    for ( int b = 0; b < n; b++ ) {
        const int r = b / cols;
        const int c = b % cols;
        const ImVec2 p ( floorf ( g0.x + (float) c * pitch ), floorf ( g0.y + (float) r * pitch ) );
        if ( p.y + cell < clip_min.y || p.y > clip_max.y ) continue;
        const en_MAP_BLOCK_TYPE t = d->blocks[b];
        const en_MAP_CELL_KIND kind = type_kind ( t );
        const bool own = d->has_selection && d->owner[b] == d->sel_file;
        draw_square ( dl, p, cell, kind, block_rgb ( d, b ), ( d->has_selection && !own ) ? panel_map_dim_alpha_pct ( t ) : 100 );
    }

    /* rámeček pod ukazatelem a vybraný blok nad buňkami */
    const float bw = ui_border_px ();
    if ( hb >= 0 ) {
        const ImVec2 p ( floorf ( g0.x + (float) ( hb % cols ) * pitch ), floorf ( g0.y + (float) ( hb / cols ) * pitch ) );
        dl->AddRect ( p, ImVec2 ( p.x + cell, p.y + cell ), panel_map_rgb ( PANEL_MAP_COL_HOVER ), 0.0f, bw );
        grid_tooltip ( d, disc, charset, hb );
    }
    if ( d->has_selection && d->sel_block >= 0 && d->sel_block < n ) {
        const int sb = d->sel_block;
        const ImVec2 p ( floorf ( g0.x + (float) ( sb % cols ) * pitch ), floorf ( g0.y + (float) ( sb / cols ) * pitch ) );
        const ImVec2 q ( p.x + cell, p.y + cell );
        const float ob = 2.0f * bw;
        dl->AddRect ( ImVec2 ( p.x - ob, p.y - ob ), ImVec2 ( q.x + ob, q.y + ob ), panel_map_rgb ( PANEL_MAP_COL_SEL_OUTER ),
                      0.0f, ob );
        dl->AddRect ( p, q, panel_map_rgb ( PANEL_MAP_COL_SEL_INNER ), 0.0f, bw );
    }
}


/**
 * @brief Rozměry levého sloupce mapy (BOOT TRACK a mřížka) spočítané před jeho dětským oknem.
 *
 * @par Invarianty:
 * - cell >= 1, gap >= 1, cols >= 1.
 * - content_w = max(label_w + cols * (cell + gap) - gap, šířka boot řady).
 */
typedef struct st_MAP_LEFT_LAYOUT {
    float cell;         /**< Strana buňky v px. */
    float gap;          /**< Mezera mezi buňkami v px. */
    float label_w;      /**< Šířka sloupce popisků řádků včetně MAP_ROW_LABEL_GAP v px. */
    int cols;           /**< Počet sloupců mřížky. */
    float content_w;    /**< Šířka obsahu (popisky + mřížka, případně širší boot řada) v px. */
    bool scroll;        /**< Obsah je vyšší než plocha: dětské okno bude mít svislý posuvník. */
} st_MAP_LEFT_LAYOUT;


/**
 * @brief Spočítá velikost buňky, sloupce a šířku obsahu levého sloupce z plochy.
 *
 * Velikost buňky a sloupce dává panel_map_grid_cell_px() z plochy pod
 * popisky (bez sloupce popisků řádků); boot řada se počítá s buňkou
 * PANEL_MAP_CELL_MAX, aby se mřížka vešla i při největší buňce. Sloupce se
 * zaokrouhlí na stopu (FSMZ 16, MRS 9 bloků). Když obsah přeteče výšku
 * (nejmenší buňka, např. basic.dsk), spočítá se znovu pro šířku bez
 * posuvníku (style.ScrollbarSize) a scroll == true.
 *
 * @param d Model s mřížkou.
 * @param w Šířka plochy levého sloupce v px.
 * @param h Výška plochy levého sloupce v px.
 * @return Rozměry pro render_left() a šířku dětského okna (R10).
 */
static st_MAP_LEFT_LAYOUT left_layout ( const st_PANEL_MAP_DATA *d, float w, float h )
{
    st_MAP_LEFT_LAYOUT l;
    const float scale = ui_scale_get () > 0.0f ? ui_scale_get () : 1.0f;
    const float cap_h = map_caption_h ();

    /* sloupec popisků řádků: nejširší číslo (první blok posledního řádku je nejvýš block_count-1) */
    char widest[16];
    snprintf ( widest, sizeof ( widest ), "%d", d->block_count > 0 ? d->block_count - 1 : 0 );
    ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
    l.label_w = ceilf ( ImGui::CalcTextSize ( widest ).x ) + ui_px ( MAP_ROW_LABEL_GAP );
    ImGui::PopFont ();

    float grid_h = h - cap_h;
    if ( d->has_boot_map ) grid_h -= cap_h + ui_px ( PANEL_MAP_CELL_MAX ) + ui_px ( UI_GROUP_GAP );
    const int bpt = ( d->fs_type == MZDSK_FS_FSMZ ) ? 16 : ( d->fs_type == MZDSK_FS_MRS ) ? 9 : 0;
    const float gap_px = floorf ( ui_px ( PANEL_MAP_CELL_GAP ) );
    l.gap = gap_px > 1.0f ? gap_px : 1.0f;
    l.scroll = false;

    float grid_w = w;
    for ( int pass = 0; pass < 2; pass++ ) {
        l.cols = 1;
        const int s = panel_map_grid_cell_px ( ( grid_w - l.label_w ) / scale, grid_h / scale, d->block_count, bpt, &l.cols );
        l.cell = floorf ( ui_px ( (float) s ) );
        const int rows = ( d->block_count + l.cols - 1 ) / l.cols;
        float content_h = cap_h + (float) rows * ( l.cell + l.gap ) - l.gap;
        if ( d->has_boot_map ) content_h += cap_h + l.cell + ui_px ( UI_GROUP_GAP );
        l.scroll = content_h > h;
        if ( !l.scroll || pass == 1 ) break;
        grid_w = w - ImGui::GetStyle ().ScrollbarSize;
    }

    l.content_w = l.label_w + (float) l.cols * ( l.cell + l.gap ) - l.gap;
    if ( d->has_boot_map && d->boot_block_count > 0 ) {
        const float boot_w = (float) d->boot_block_count * ( l.cell + l.gap ) - l.gap;
        if ( boot_w > l.content_w ) l.content_w = boot_w;
    }
    return l;
}


/**
 * @brief Levý sloupec: BOOT TRACK (je-li), popisek "BLOCKS 0-N" a mřížka podle předem spočítaných rozměrů.
 *
 * @param d       Model s mřížkou.
 * @param disc    Disk pro bublinu (smí být NULL).
 * @param charset Kódování jmen FSMZ.
 * @param l       Rozměry z left_layout().
 * @pre Uvnitř dětského okna levého sloupce se svislou mezerou prvků 0.
 */
static void render_left ( st_PANEL_MAP_DATA *d, st_MZDSK_DISC *disc, int charset, const st_MAP_LEFT_LAYOUT *l )
{
    if ( d->has_boot_map ) {
        map_caption ( _ ( "Boot track" ) );
        render_boot_row ( d, l->cell, l->gap );
        map_vgap ( UI_GROUP_GAP );
    }
    char cap[64];
    snprintf ( cap, sizeof ( cap ), _ ( "Blocks %d-%d" ), 0, d->block_count - 1 );
    map_caption ( cap );
    render_grid ( d, disc, charset, l->cell, l->gap, l->cols, l->label_w );
}


/**
 * @brief Seznam USAGE: čtvereček 12 px, název vedlejší barvou, počet vpravo (JetBrains Mono), řádek 20 px.
 *
 * Řádky a jejich pořadí dává model (panel_map_usage_rows()); render jen
 * přidá text "N tracks" u rezervovaných stop CP/M. Dva sloupce plní se po
 * sloupcích (vlevo prvních ceil(n/2) řádků).
 *
 * @param d        Model.
 * @param w        Šířka seznamu v px.
 * @param two_cols true = dva sloupce s mezerou UI_GROUP_GAP, false = jeden.
 * @post Kurzor je pod seznamem.
 */
static void render_usage ( const st_PANEL_MAP_DATA *d, float w, bool two_cols )
{
    st_PANEL_MAP_USAGE_ROW rows[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    const int n = panel_map_usage_rows ( d, rows, PANEL_MAP_MAX_LAYOUT_SEGMENTS );
    const int per_col = two_cols ? ( n + 1 ) / 2 : n;
    const float col_gap = ui_px ( UI_GROUP_GAP );
    const float col_w = two_cols ? floorf ( ( w - col_gap ) * 0.5f ) : w;
    const float row_h = ui_px ( MAP_USAGE_ROW_H );
    const float sw = ui_px ( MAP_SWATCH );
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    ImDrawList *dl = ImGui::GetWindowDrawList ();

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float fs = ImGui::GetFontSize ();
    for ( int i = 0; i < n; i++ ) {
        const int c = ( per_col > 0 ) ? i / per_col : 0;
        const int r = ( per_col > 0 ) ? i % per_col : i;
        const float x = o.x + (float) c * ( col_w + col_gap );
        const float y = o.y + (float) r * row_h;
        const en_MAP_BLOCK_TYPE t = rows[i].type;
        draw_square ( dl, ImVec2 ( x, floorf ( y + ( row_h - sw ) * 0.5f ) ), sw, type_kind ( t ), type_rgb ( t ), 100 );
        const float ty = floorf ( y + ( row_h - fs ) * 0.5f );
        dl->AddText ( ImVec2 ( x + sw + ui_px ( MAP_SWATCH_GAP ), ty ), ui_col ( UI_COL_TEXT_SECONDARY ),
                      _ ( panel_map_type_label ( t, d->fs_type ) ) );
        char value[32];
        if ( rows[i].is_tracks ) {
            snprintf ( value, sizeof ( value ), ngettext ( "%d track", "%d tracks", (unsigned long) rows[i].value ),
                       rows[i].value );
        } else {
            snprintf ( value, sizeof ( value ), "%d", rows[i].value );
        }
        ImGui::PushFont ( ui_font_mono (), 0.0f );
        const float vw = ImGui::CalcTextSize ( value ).x;
        dl->AddText ( ImVec2 ( floorf ( x + col_w - vw ), ty ), ui_col ( UI_COL_TEXT ), value );
        ImGui::PopFont ();
    }
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( w, (float) ( per_col > 0 ? per_col : 0 ) * row_h ) );
}


/**
 * @brief Počet řádků SELECTED podle FS: File, Blocks, Fragments, Block, Track / sector a u CP/M User, u MRS ID.
 * @param d Model.
 * @return Počet řádků (5 nebo 6).
 */
static int selected_row_count ( const st_PANEL_MAP_DATA *d )
{
    return ( d->fs_type == MZDSK_FS_CPM || d->fs_type == MZDSK_FS_MRS ) ? 6 : 5;
}


/**
 * @brief Výška oddílu SELECTED (popisek, řádky ui_info_row(), mezera a tlačítko) v px.
 *
 * Výška je pevná podle FS (ne podle výběru), aby FILES při výběru neměnila výšku.
 *
 * @param d Model.
 * @return Výška v px.
 */
static float selected_h ( const st_PANEL_MAP_DATA *d )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float row = ceilf ( ImGui::GetFontSize () ) + ui_px ( UI_INFO_ROW_GAP );
    ImGui::PopFont ();
    return map_caption_h () + (float) selected_row_count ( d ) * row + ui_px ( UI_ROW_GAP ) + ui_px ( UI_CONTROL_H );
}


/**
 * @brief Šířka obsahu sloupce BLOCKS: šířka záhlaví (verzálky UI_FONT_SMALL), nejméně čtyři číslice JetBrains Mono (R09).
 *
 * @param title Přeložený název sloupce ("Blocks").
 * @return Šířka obsahu sloupce v px (bez vnitřních okrajů buňky).
 */
static float files_blocks_col_w ( const char *title )
{
    char upper[MAP_UPPER_MAX];
    ui_text_upper ( upper, (int) sizeof ( upper ), title );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float w = ImGui::CalcTextSize ( upper ).x;
    ImGui::PopFont ();
    ImGui::PushFont ( ui_font_mono (), 0.0f );
    const float digits = ImGui::CalcTextSize ( MAP_FILES_BLOCKS_SAMPLE ).x;
    ImGui::PopFont ();
    if ( digits > w ) w = digits;
    return ceilf ( w );
}


/**
 * @brief Tabulka FILES (sloupec barvy, NAME, BLOCKS) v dětském okně dané výšky; klik na řádek vybere soubor.
 *
 * Řádek vybraného souboru má vzhled ui_tool_table_row(true); při
 * `d->scroll_files` se na něj tabulka posune a příznak shodí. Bez souborů
 * věta "No files" vedlejší barvou.
 *
 * @param d       Model.
 * @param charset Kódování jmen FSMZ (buňka panel_fsmz_name_cell_raw()).
 * @param w       Šířka v px.
 * @param h       Výška v px.
 */
static void render_files ( st_PANEL_MAP_DATA *d, int charset, float w, float h )
{
    ImGui::BeginChild ( "##map_files_area", ImVec2 ( w, h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    if ( d->file_total <= 0 ) {
        d->scroll_files = false;
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::TextUnformatted ( _ ( "No files" ) );
        ImGui::PopStyleColor ();
    } else if ( ui_tool_table_begin_ex ( "map_files", 3, ImGuiTableFlags_NoSavedSettings, true ) ) {
        ImGui::TableSetupColumn ( "##color", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                  ui_px ( MAP_FILES_SWATCH_COL_W - 2.0f * UI_TOOL_CELL_PAD_X ) );
        ImGui::TableSetupColumn ( _ ( "Name" ), ImGuiTableColumnFlags_WidthStretch );
        ImGui::TableSetupColumn ( _ ( "Blocks" ), ImGuiTableColumnFlags_WidthFixed, files_blocks_col_w ( _ ( "Blocks" ) ) );
        ui_tool_table_headers ();

        const float row_h = ui_px ( UI_TOOL_ROW_H );
        const float sw = ui_px ( MAP_SWATCH );
        for ( int i = 0; i < d->file_total; i++ ) {
            const st_PANEL_MAP_FILE *f = &d->files[i];
            const bool sel = d->has_selection && d->sel_file == i;
            ImGui::PushID ( i );
            ui_tool_table_row ( sel );
            if ( sel && d->scroll_files ) {
                ImGui::SetScrollHereY ( 0.5f );
                d->scroll_files = false;
            }
            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            const float col_w = ImGui::GetContentRegionAvail ().x;
            if ( ImGui::Selectable ( "##row", false, PANEL_ROW_SELECTABLE_FLAGS
                                                     | ImGuiSelectableFlags_AllowOverlap, ImVec2 ( 0.0f, row_h ) ) ) {
                (void) panel_map_select_file ( d, i );
            }
            draw_square ( ImGui::GetWindowDrawList (),
                          ImVec2 ( floorf ( cell.x + ( col_w - sw ) * 0.5f ), floorf ( cell.y + ( row_h - sw ) * 0.5f ) ),
                          sw, MAP_CELL_FILLED, panel_map_palette[f->color % PANEL_MAP_PALETTE_COUNT], 100 );

            ImGui::TableSetColumnIndex ( 1 );
            if ( d->fs_type == MZDSK_FS_FSMZ ) {
                panel_fsmz_name_cell_raw ( f->key.name, charset );
            } else {
                char name[MAP_NAME_MAX];
                file_name ( d, i, charset, true, name, sizeof ( name ) );
                ui_tool_cell_static ( name, UI_COL_TEXT, true, false );
            }
            ImGui::TableSetColumnIndex ( 2 );
            char num[16];
            snprintf ( num, sizeof ( num ), "%d", f->blocks );
            ui_tool_cell_static ( num, UI_COL_TEXT, true, true );
            ImGui::PopID ();
        }
        ui_tool_table_end ();
    }
    ImGui::EndChild ();
}


/**
 * @brief Oddíl SELECTED: údaje vybraného souboru a tlačítko "Show in Directory", bez výběru věta.
 *
 * @param d       Model.
 * @param disc    Disk pro Track / sector (smí být NULL).
 * @param charset Kódování jmen FSMZ (hodnota File v UTF-8).
 * @return true = uživatel stiskl "Show in Directory".
 */
static bool render_selected ( const st_PANEL_MAP_DATA *d, st_MZDSK_DISC *disc, int charset )
{
    map_caption ( _ ( "Selected" ) );
    if ( !d->has_selection || d->sel_file < 0 || d->sel_file >= d->file_total ) {
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::TextUnformatted ( _ ( "Click a block or a file." ) );
        ImGui::PopStyleColor ();
        return false;
    }
    const st_PANEL_MAP_FILE *f = &d->files[d->sel_file];
    char buf[MAP_NAME_MAX];
    file_name ( d, d->sel_file, charset, false, buf, sizeof ( buf ) );
    ui_info_row ( _ ( "File" ), buf, true );
    if ( d->fs_type == MZDSK_FS_CPM ) {
        snprintf ( buf, sizeof ( buf ), "%d", f->key.user );
        ui_info_row ( _ ( "User" ), buf, true );
    } else if ( d->fs_type == MZDSK_FS_MRS ) {
        snprintf ( buf, sizeof ( buf ), "%d", f->key.id );
        ui_info_row ( _ ( "ID" ), buf, true );
    }
    snprintf ( buf, sizeof ( buf ), "%d", f->blocks );
    ui_info_row ( _ ( "Blocks" ), buf, true );
    snprintf ( buf, sizeof ( buf ), "%d", f->fragments );
    ui_info_row ( _ ( "Fragments" ), buf, true );
    if ( d->sel_block >= 0 ) {
        snprintf ( buf, sizeof ( buf ), "%d", d->sel_block );
    } else {
        snprintf ( buf, sizeof ( buf ), "-" );
    }
    ui_info_row ( _ ( "Block" ), buf, true );
    if ( d->sel_block < 0 || !panel_map_block_location ( d, disc, d->sel_block, buf, sizeof ( buf ) ) ) {
        snprintf ( buf, sizeof ( buf ), "-" );
    }
    ui_info_row ( _ ( "Track / sector" ), buf, true );
    map_vgap ( UI_ROW_GAP );
    return ui_button_icon ( _L ( "Show in Directory" ), ICON_LC_ARROW_RIGHT, UI_BUTTON_DEFAULT, 0.0f );
}


/**
 * @brief Pravý sloupec: USAGE (dva sloupce), FILES přes zbylou výšku a SELECTED dole.
 *
 * @param d       Model.
 * @param disc    Disk (smí být NULL).
 * @param charset Kódování jmen FSMZ.
 * @param w       Šířka sloupce v px.
 * @param h       Výška sloupce v px.
 * @return true = uživatel stiskl "Show in Directory".
 */
static bool render_side ( st_PANEL_MAP_DATA *d, st_MZDSK_DISC *disc, int charset, float w, float h )
{
    bool show = false;
    ImGui::BeginChild ( "##map_side", ImVec2 ( w, h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    map_caption ( _ ( "Usage" ) );
    render_usage ( d, w, true );
    map_vgap ( UI_GROUP_GAP );
    map_caption ( _ ( "Files" ) );
    const float files_h = ImGui::GetContentRegionAvail ().y - ui_px ( UI_GROUP_GAP ) - selected_h ( d );
    render_files ( d, charset, w, files_h > ui_px ( UI_TOOL_ROW_H ) * 2.0f ? files_h : ui_px ( UI_TOOL_ROW_H ) * 2.0f );
    map_vgap ( UI_GROUP_GAP );
    show = render_selected ( d, disc, charset );
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
    return show;
}


/* panel_map_empty_state(): dokumentace v panel_map_imgui.h */
void panel_map_empty_state ( const char *icon, const char *text )
{
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    /* lichá velikost písma ikony jako v ui_empty_state_ex() (assert rasterizéru při sudé) */
    float icon_side = ui_px ( UI_EMPTY_ICON );
    if ( ( (int) floorf ( icon_side * UI_ICON_FONT_SCALE ) ) % 2 == 0 ) icon_side -= 1.0f;
    const float gap = ui_px ( MAP_EMPTY_GAP );
    ImGui::PushFont ( NULL, UI_FONT_BASE );
    const ImVec2 ts = ImGui::CalcTextSize ( text );
    const float block_h = ( icon ? icon_side + gap : 0.0f ) + ts.y;
    const float cx = floorf ( o.x + avail.x * 0.5f );
    float y = floorf ( o.y + ( avail.y - block_h ) * 0.5f );
    if ( y < o.y ) y = o.y;
    if ( icon ) {
        (void) ui_draw_icon ( dl, ImVec2 ( floorf ( cx - icon_side * 0.5f ), y ), icon_side, icon, ui_col ( UI_COL_TEXT_SECONDARY ) );
        y += icon_side + gap;
    }
    dl->AddText ( ImVec2 ( floorf ( cx - ts.x * 0.5f ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), text );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( avail.x > 1.0f ? avail.x : 1.0f, avail.y > 1.0f ? avail.y : 1.0f ) );
}


/**
 * @brief Stav BOOT_ONLY: BOOT TRACK (buňky 24 px), USAGE v jednom sloupci a věta uprostřed zbylé plochy.
 *
 * @param d Model s has_boot_map a block_count == 0.
 */
static void render_boot_only ( const st_PANEL_MAP_DATA *d )
{
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    map_caption ( _ ( "Boot track" ) );
    const float gap = floorf ( ui_px ( PANEL_MAP_CELL_GAP ) ) > 1.0f ? floorf ( ui_px ( PANEL_MAP_CELL_GAP ) ) : 1.0f;
    render_boot_row ( d, floorf ( ui_px ( 24.0f ) ), gap );
    map_vgap ( UI_GROUP_GAP );
    map_caption ( _ ( "Usage" ) );
    render_usage ( d, ui_px ( MAP_USAGE_ONE_COL_W ), false );
    ImGui::PopStyleVar ();
    panel_map_empty_state ( NULL, _ ( "No filesystem recognized outside the boot track." ) );
}


/**
 * @brief Klávesy mapy: šipky nahoru a dolů mění výběr, Enter žádá Show in Directory, Esc výběr zruší.
 *
 * Jen když to dovolí panel_keys_allowed() s ImGuiFocusedFlags_RootAndChildWindows
 * (fokusované okno nebo jeho dětské okno, bez aktivního prvku, textového
 * vstupu, popupu a modálu vrstvy dialogů; stejná brána jako
 * panel_dir_imgui_key()). Navigace ImGui šipky nedostane (panel_keys_claim_nav()). Šipka s výběrem požádá FILES o posun na nový řádek.
 *
 * @param d Model s mřížkou.
 * @return PANEL_MAP_ACTION_SHOW_IN_DIR po Enteru s vybraným souborem, jinak NONE.
 * @pre Volá se v okně, ve kterém panel kreslí (ne v jeho dětském okně), jednou za snímek.
 */
static en_PANEL_MAP_ACTION map_keys ( st_PANEL_MAP_DATA *d )
{
    if ( !panel_keys_claim_nav ( "##map_keys", false ) ) return PANEL_MAP_ACTION_NONE;

    if ( ImGui::IsKeyPressed ( ImGuiKey_DownArrow, true ) ) {
        if ( panel_map_select_step ( d, 1 ) ) d->scroll_files = true;
    } else if ( ImGui::IsKeyPressed ( ImGuiKey_UpArrow, true ) ) {
        if ( panel_map_select_step ( d, -1 ) ) d->scroll_files = true;
    }
    if ( ImGui::IsKeyPressed ( ImGuiKey_Escape, false ) ) {
        panel_map_clear_selection ( d );
        return PANEL_MAP_ACTION_NONE;
    }
    if ( ( ImGui::IsKeyPressed ( ImGuiKey_Enter, false ) || ImGui::IsKeyPressed ( ImGuiKey_KeypadEnter, false ) )
         && d->has_selection ) {
        return PANEL_MAP_ACTION_SHOW_IN_DIR;
    }
    return PANEL_MAP_ACTION_NONE;
}


extern "C" en_PANEL_MAP_ACTION panel_map_render ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, int fsmz_charset )
{
    if ( !data ) return PANEL_MAP_ACTION_NONE;
    en_PANEL_MAP_ACTION action = PANEL_MAP_ACTION_NONE;

    /* prvky mapy bez klávesové navigace ImGui: šipky a Enter obsluhuje map_keys() */
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );

    if ( !data->is_loaded || ( data->block_count <= 0 && !data->has_boot_map ) ) {
        const char *msg = ( data->fs_type == MZDSK_FS_UNKNOWN )
                          ? _ ( "No filesystem recognized - no block map to show." )
                          : _ ( "No block map available for this disk." );
        panel_map_empty_state ( ICON_LC_GRID_3X3, msg );
        ImGui::PopItemFlag ();
        return PANEL_MAP_ACTION_NONE;
    }
    if ( data->block_count <= 0 ) {
        render_boot_only ( data );
        ImGui::PopItemFlag ();
        return PANEL_MAP_ACTION_NONE;
    }

    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    render_summary ( data );
    map_vgap ( UI_ROW_GAP );
    render_layout_bar ( data );
    map_vgap ( UI_GROUP_GAP );

    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float gap = ui_px ( UI_GROUP_GAP );
    float side_w = ui_px ( MAP_SIDE_W );
    if ( avail.x < ui_px ( MAP_SIDE_NARROW_BELOW ) ) {
        side_w -= ui_px ( MAP_SIDE_NARROW_BELOW ) - avail.x;
        if ( side_w < ui_px ( MAP_SIDE_W_MIN ) ) side_w = ui_px ( MAP_SIDE_W_MIN );
    }
    side_w = floorf ( side_w );
    const float left_w = floorf ( avail.x - side_w - gap );
    const float body_h = floorf ( avail.y );

    /* R10: dětské okno mřížky je jen tak široké jako obsah (+ posuvník), aby posuvník stál u mřížky;
       pravý sloupec zůstává na pevném místě vpravo */
    const st_MAP_LEFT_LAYOUT lay = left_layout ( data, left_w, body_h );
    float child_w = ceilf ( lay.content_w + ( lay.scroll ? ImGui::GetStyle ().ScrollbarSize : 0.0f ) );
    if ( child_w > left_w ) child_w = left_w;
    const ImVec2 body0 = ImGui::GetCursorScreenPos ();
    ImGui::BeginChild ( "##map_left", ImVec2 ( child_w > 1.0f ? child_w : 1.0f, body_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_None );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    render_left ( data, disc, fsmz_charset, &lay );
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
    ImGui::SameLine ( 0.0f, 0.0f );
    ImGui::SetCursorScreenPos ( ImVec2 ( body0.x + ( left_w > 1.0f ? left_w : 1.0f ) + gap, body0.y ) );
    if ( render_side ( data, disc, fsmz_charset, side_w, body_h ) && data->has_selection ) {
        action = PANEL_MAP_ACTION_SHOW_IN_DIR;
    }
    ImGui::PopStyleVar ();
    ImGui::PopItemFlag ();

    if ( map_keys ( data ) == PANEL_MAP_ACTION_SHOW_IN_DIR ) action = PANEL_MAP_ACTION_SHOW_IN_DIR;
    return action;
}
