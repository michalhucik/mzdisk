/**
 * @file panel_hexdump_imgui.cpp
 * @brief ImGui render hexdump panelu podle konceptu D5: lišta, hex pohled, inspektor kurzoru, stavy a modál #41.
 *
 * Rozvržení podle `devdocs/mzdisk/10-redesign/concepts/d5-hexdump.spec.md`
 * a `d5-hexdump-states.spec.md`:
 * - Lišta (`ui_toolbar_*`): segment "Track / Sector" | "Block", steppery
 *   104 px, text pozice, Edit, Get, Put; vpravo značka "Modified", Revert,
 *   primární Write a přepínač inspektoru. Když se nevejde, zkracuje se
 *   (panel_dir_toolbar_level()) v pořadí N1 dávky D6: 1. Revert jen ikona,
 *   2. Get a Put jen ikony, 3. text pozice do bubliny stepperu, 4. popisky
 *   stepperů do bublin.
 *   Nevejde-li se ani pak (úzké okno), akční skupina přejde na druhý řádek
 *   a přepínač inspektoru zůstane vpravo na prvním; žádný funkční prvek se
 *   neskrývá (panel_hexdump_toolbar_plan(), ruling úzké lišty D5).
 * - Hex pohled vlevo v pevných roztečích (nikdy se neroztahuje; v ploše užší
 *   než rám se řádky i popisky záhlaví posouvají vodorovně): rám se
 *   záhlavím 28 px a řádky 18 px se zebrou (ImGuiListClipper), offset,
 *   16 bajtů ve dvou skupinách po 8, svislá linka a ASCII sloupec
 *   v kódování podle inspektoru. Kurzor v prohlížení výplní, v editaci
 *   obrysem a výplní aktivní číslice uvnitř obrysu s mezerou 1 px (V02);
 *   změněné bajty jantarově s podtržením, i pod kurzorem editace v hex
 *   sloupci (rozhodnutí D6 k V02): tam se podtržení kreslí po obrysu, leží
 *   na jeho spodní hraně jen v šířce číslic.
 * - Inspektor vpravo (280 px, panel_hexdump_inspector_shown()): CURSOR,
 *   VALUE (stále stejné řádky, chybí-li hodnota, "-"), DISPLAY (kódování,
 *   Invert a čip Auto) a ORIGIN (v režimu Block formulář).
 * - Pod lištou a mezerou 16 px pruh upozornění (ui_notice_bar()), když
 *   neuložená editace odkládá přepočet po změně disku jinde (M3 D6).
 * - Modál #41 Unsaved Changes: potvrzení Discard pro konec editace,
 *   navigaci, uložení disku a Reload ze souboru (M4 D6); pro Open jiného
 *   disku (M4 D6), zavření disku nebo okna a ukončení aplikace
 *   (bug 2026-12-13-002) Cancel, Discard a Write.
 *
 * Logiku (navigace, editace kláves, Write, Auto inverze, čekající akce #41,
 * důvody zakázání) má panel_hexdump.c; tento soubor jen kreslí a předává
 * vstupy. Barvy jsou tokeny uikit `UI_COL_*` a jediná nová barva
 * PANEL_HEXDUMP_COL_ZERO (pre-flight N6); zebra `#1A1A1C` podle spec.
 * Rozměry v logických px přes ui_px().
 *
 * Prvky panelu nemají klávesovou navigaci ImGui (ImGuiItemFlags_NoNav)
 * a dětská okna pohledu a inspektoru mají ImGuiWindowFlags_NoNavInputs
 * (vzor Block Map): šipky, PgUp, PgDn, Home, End a Tab obsluhuje jen
 * panel_hexdump_handle_keys() (M8 review D5), navigace ImGui je
 * nezdvojuje. V editaci s fokusem panelu je kurzor navigace ImGui skrytý, jinak by
 * Enter aktivoval naposled kliknuté pole lišty (bug 2026-12-14-009).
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
#include "panels/panel_hexdump.h"
#include "panels/panel_raw_io.h"
#include "panels/panel_dir.h"
#include "i18n.h"
#include "help_keys.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzglyphs/mzglyphs.h"
#include "libs/mz_vcode/mz_vcode.h"
}

#include "ui_helpers.h"
#include "dialogs_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/hex_keys_imgui.h"
#include "panels/panel_map_imgui.h"
#include "panels/panel_hexdump_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Šířka stepperu lišty a formuláře ORIGIN (logické px, spec: 104 px). */
#define HEX_STEPPER_W 104.0f

/** @brief Vodorovný vnitřní okraj rámu hex pohledu vlevo a vpravo (logické px). */
#define HEX_FRAME_PAD_X 8.0f

/** @brief Mezera mezi sloupcem offsetu a prvním bajtem (logické px). */
#define HEX_OFFSET_GAP 16.0f

/** @brief Mezera před svislou linkou a za ní mezi bajty a ASCII (logické px). */
#define HEX_SEP_GAP 8.0f

/** @brief Svislá mezera pod řádkem chyby převodu znaku a pod pruhem odloženého přepočtu (logické px); mezeru pod lištou dává PANEL_TOOLBAR_BODY_GAP. */
#define HEX_BODY_GAP 8.0f

/** @brief Vnitřní okraj inspektoru (logické px). */
#define HEX_INSP_PAD 16.0f

/** @brief Výška řádku inspektoru (logické px). */
#define HEX_INSP_ROW_H 20.0f

/** @brief Odsazení hodnoty řádku inspektoru od levého okraje vnitřku (logické px, jako SELECTED Block Map). */
#define HEX_INSP_VALUE_X 112.0f

/** @brief Mezera mezi hodnotou a doplňkem řádku inspektoru (logické px). */
#define HEX_INSP_EXTRA_GAP 16.0f

/** @brief Velikost neproporcionálního písma hodnot inspektoru (logické px). */
#define HEX_INSP_VALUE_FONT 14.0f

/** @brief Rozteč řádků formuláře ORIGIN (logické px: prvek 28 + mezera 4). */
#define HEX_FORM_ROW_PITCH 32.0f

/** @brief Výška čipu "Auto" (logické px). */
#define HEX_CHIP_H 24.0f

/** @brief Vodorovný vnitřní okraj čipu "Auto" (logické px). */
#define HEX_CHIP_PAD_X 8.0f

/** @brief Průměr tečky značky "Modified" (logické px). */
#define HEX_MODIFIED_DOT 8.0f

/** @brief Šířka posuvníku řádků hex pohledu (logické px); s posuvníkem se rám rozšíří o tuto šířku (V08). */
#define HEX_SCROLLBAR_W 8.0f

/** @brief Zebra lichých řádků hex pohledu (0xRRGGBB, spec; v uikit není token této barvy). */
#define HEX_COL_ZEBRA 0x1A1A1Cu


/**
 * @brief Kódování ASCII sloupce v pořadí comba (sjednocené s Info a Boot Sector: UTF-8, ASCII, CG).
 */
static const en_HEXDUMP_CHARSET CHARSET_ORDER[9] = {
    HEXDUMP_CHARSET_RAW,
    HEXDUMP_CHARSET_SHARPMZ_EU_UTF8,
    HEXDUMP_CHARSET_SHARPMZ_JP_UTF8,
    HEXDUMP_CHARSET_SHARPMZ_EU_ASCII,
    HEXDUMP_CHARSET_SHARPMZ_JP_ASCII,
    HEXDUMP_CHARSET_SHARPMZ_EU_CG1,
    HEXDUMP_CHARSET_SHARPMZ_EU_CG2,
    HEXDUMP_CHARSET_SHARPMZ_JP_CG1,
    HEXDUMP_CHARSET_SHARPMZ_JP_CG2,
};

/** @brief Popisky comba kódování ve stejném pořadí jako CHARSET_ORDER (technické názvy, nepřekládají se). */
static const char *const CHARSET_LABELS[9] = {
    "Raw",
    "SharpMZ-EU -> UTF-8",
    "SharpMZ-JP -> UTF-8",
    "SharpMZ-EU -> ASCII",
    "SharpMZ-JP -> ASCII",
    "SharpMZ-EU -> MZ-CG1",
    "SharpMZ-EU -> MZ-CG2",
    "SharpMZ-JP -> MZ-CG1",
    "SharpMZ-JP -> MZ-CG2",
};


/**
 * @brief [test] Rozvržení lišty naposledy nakresleného snímku (panel_hexdump_imgui_test_toolbar()).
 *
 * Platí pro naposledy vykreslený snímek panelu: se dvěma okny ho přepíše
 * okno vykreslené jako poslední (jen pro testy, funkčně nevadí; final M8 D5).
 */
static st_PANEL_HEXDUMP_TEST_TOOLBAR s_test_tb = { -1, 0, false, 0, 0, 0.0f, 0.0f, 0.0f, ImVec4 ( 0, 0, 0, 0 ), 0.0f,
                                                  -1.0f, -1.0f, -1.0f, false, false, false, -1.0f };


st_PANEL_HEXDUMP_TEST_TOOLBAR panel_hexdump_imgui_test_toolbar ( void )
{
    return s_test_tb;
}


/** @brief [test] Řádek "Char" inspektoru naposledy nakresleného snímku (panel_hexdump_imgui_test_char_row()). */
static st_PANEL_HEXDUMP_TEST_CHAR_ROW s_test_char = { -1, "", 0u };


st_PANEL_HEXDUMP_TEST_CHAR_ROW panel_hexdump_imgui_test_char_row ( void )
{
    return s_test_char;
}


/** @brief [test] Kurzor editace v hex sloupci naposledy nakresleného snímku (panel_hexdump_imgui_test_cursor()). */
static st_PANEL_HEXDUMP_TEST_CURSOR s_test_cursor = { -1, ImVec4 ( 0, 0, 0, 0 ), 0.0f, ImVec4 ( 0, 0, 0, 0 ),
                                                      ImVec4 ( 0, 0, 0, 0 ), ImVec4 ( 0, 0, 0, 0 ) };


st_PANEL_HEXDUMP_TEST_CURSOR panel_hexdump_imgui_test_cursor ( void )
{
    return s_test_cursor;
}


/** @brief [test] Pravá strana hex pohledu naposledy nakresleného snímku (panel_hexdump_imgui_test_view()). */
static st_PANEL_HEXDUMP_TEST_VIEW s_test_view = { -1, 0.0f, -1.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                  ImVec2 ( 0, 0 ), ImVec2 ( 0, 0 ) };


st_PANEL_HEXDUMP_TEST_VIEW panel_hexdump_imgui_test_view ( void )
{
    return s_test_view;
}


/**
 * @brief Barva 0xRRGGBB jako ImU32 s průhledností zakázaného stavu (jako ui_col()).
 * @param rgb Barva 0xRRGGBB.
 * @return Barva pro ImDrawList.
 */
static ImU32 hex_rgb ( uint32_t rgb )
{
    return panel_map_rgb ( rgb, ImGui::GetStyle ().Alpha );
}


/**
 * @brief Bublina posledního prvku i zakázaného (ImGuiHoveredFlags_AllowWhenDisabled).
 * @param text Přeložený text; NULL nebo prázdný = nic.
 * @pre Hned po prvku, ke kterému bublina patří.
 */
static void hex_tip ( const char *text )
{
    if ( !text || !*text ) return;
    if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ui_tooltip_show ( text );
    }
}


/**
 * @brief Převede bajt na zobrazitelný znak podle kódování ASCII sloupce.
 *
 * Raw a ASCII režimy dávají jeden znak, UTF-8 a MZ-CG režimy UTF-8 řetězec
 * (MZ-CG: MZ-ASCII -> video kód mz_vcode -> glyf mzglyphs).
 *
 * @param b       Zobrazená hodnota bajtu (po inverzi).
 * @param charset Kódování.
 * @param[out] buf Výstup, nejméně 8 bajtů; netisknutelný bajt dá ".".
 * @return true = bajt má tisknutelný znak (MZ-CG vždy); false = v @p buf je tečka za netisknutelný.
 */
static bool byte_to_display_char ( uint8_t b, en_HEXDUMP_CHARSET charset, char *buf )
{
    int converted = 0, printable = 0;
    buf[0] = '.';
    buf[1] = '\0';

    switch ( charset ) {
        case HEXDUMP_CHARSET_RAW:
            if ( b < 0x20 || b > 0x7E ) return false;
            buf[0] = (char) b;
            return true;

        case HEXDUMP_CHARSET_SHARPMZ_EU_ASCII: {
            const uint8_t c = sharpmz_convert_to_ASCII ( b, &converted, &printable );
            if ( !( converted && printable ) ) return false;
            buf[0] = (char) c;
            return true;
        }

        case HEXDUMP_CHARSET_SHARPMZ_JP_ASCII: {
            const uint8_t c = sharpmz_jp_convert_to_ASCII ( b, &converted, &printable );
            if ( !( converted && printable ) ) return false;
            buf[0] = (char) c;
            return true;
        }

        case HEXDUMP_CHARSET_SHARPMZ_EU_UTF8: {
            const char *utf = sharpmz_eu_convert_to_UTF8 ( b, &converted, &printable );
            if ( !( converted && printable ) || !utf ) return false;
            strncpy ( buf, utf, 7 );
            buf[7] = '\0';
            return true;
        }

        case HEXDUMP_CHARSET_SHARPMZ_JP_UTF8: {
            const char *utf = sharpmz_jp_convert_to_UTF8 ( b, &converted, &printable );
            if ( !( converted && printable ) || !utf ) return false;
            strncpy ( buf, utf, 7 );
            buf[7] = '\0';
            return true;
        }

        case HEXDUMP_CHARSET_SHARPMZ_EU_CG1:
            mzglyphs_to_utf8_buf ( mz_vcode_from_ascii_dump ( b, MZ_VCODE_EU ), MZGLYPHS_EU1, buf );
            return true;

        case HEXDUMP_CHARSET_SHARPMZ_EU_CG2:
            mzglyphs_to_utf8_buf ( mz_vcode_from_ascii_dump ( b, MZ_VCODE_EU ), MZGLYPHS_EU2, buf );
            return true;

        case HEXDUMP_CHARSET_SHARPMZ_JP_CG1:
            mzglyphs_to_utf8_buf ( mz_vcode_from_ascii_dump ( b, MZ_VCODE_JP ), MZGLYPHS_JP1, buf );
            return true;

        case HEXDUMP_CHARSET_SHARPMZ_JP_CG2:
            mzglyphs_to_utf8_buf ( mz_vcode_from_ascii_dump ( b, MZ_VCODE_JP ), MZGLYPHS_JP2, buf );
            return true;

        default:
            return false;
    }
}


/* ===================================================================
 * Lišta
 * =================================================================== */


/**
 * @brief Texty a šířky prvků lišty v px (plné popisky) a šířky skupin pro panel_hexdump_toolbar_plan().
 */
typedef struct st_HEX_TB_LAYOUT {
    bool block;             /**< Režim Block (jeden stepper "Block"). */
    char seg_ts[96];        /**< Přeložený popisek segmentu "Track / Sector" (jeden msgid). */
    char info[96];          /**< Text pozice za steppery ("(1/16, 256 B)", "-> Track T, Sector S (N B)", "Out of range"). */
    float info_text_w;      /**< Šířka současného textu pozice (UI_FONT_SMALL). */
    float seg_w;            /**< Šířka segmentového přepínače. */
    float label_w[2];       /**< Šířky popisků stepperů (Track a Sector; v Block jen [0] "Block"). */
    float step_w;           /**< Šířka stepperu (HEX_STEPPER_W). */
    float info_w;           /**< Rezervovaná šířka textu pozice: nejširší tvar na disku (info_reserved_w(), V01). */
    float edit_w;           /**< Šířka přepínače Edit. */
    float get_w;            /**< Šířka Get s popiskem. */
    float put_w;            /**< Šířka Put s popiskem. */
    float modified_w;       /**< Šířka značky "Modified" (rezervovaná vždy, i mimo editaci a bez změn; V01). */
    float revert_w;         /**< Šířka Revert s popiskem (rezervovaná vždy; V01). */
    float write_w;          /**< Šířka Write (rezervovaná vždy; V01). */
    st_PANEL_HEXDUMP_TB_WIDTHS widths; /**< Šířky skupin a úspory kroků N1 pro model. */
} st_HEX_TB_LAYOUT;


/**
 * @brief Šířka textu písmem dané velikosti.
 * @param text Text (ImGui konec ID "##" se nebere).
 * @param size Velikost písma v logických px; 0 = současná.
 * @return Šířka v px zaokrouhlená nahoru.
 */
static float hex_text_w ( const char *text, float size )
{
    if ( size > 0.0f ) ImGui::PushFont ( NULL, size );
    const float w = ceilf ( ImGui::CalcTextSize ( text, NULL, true ).x );
    if ( size > 0.0f ) ImGui::PopFont ();
    return w;
}


/**
 * @brief Šířka značky "Modified": tečka, mezera a text UI_FONT_SMALL.
 * @return Šířka v px.
 */
static float modified_width ( void )
{
    return ui_px ( HEX_MODIFIED_DOT ) + ui_px ( 6.0f ) + hex_text_w ( _ ( "Modified" ), UI_FONT_SMALL );
}


/**
 * @brief Nahradí v textu každou číslici nejširší číslicí písma (horní mez šířky čísla se stejným počtem cifer).
 * @param[in,out] text  Text (nulou zakončený).
 * @param widest        Nejširší číslice ('0' až '9').
 */
static void widen_digits ( char *text, char widest )
{
    for ( char *p = text; *p; p++ ) {
        if ( *p >= '0' && *p <= '9' ) *p = widest;
    }
}


/**
 * @brief Rezervovaná šířka textu pozice: nejširší tvar, který text na tomto disku a v tomto režimu může mít (V01).
 *
 * Text pozice mění šířku se sektorem (proporcionální číslice), se stopou
 * ("(1/9, 512 B)" proti "(1/16, 256 B)") i s blokem. Aby se Edit, Get a Put
 * za ním nehýbaly (posudek výsledku D5, V01), rezervuje se šířka nejširšího
 * tvaru: ve Track / Sector pro každé pravidlo geometrie "(I/N, S B)", v Block
 * "-> Track T, Sector I (S x spb B)" s nejvyšší stopou a "Out of range", kde I
 * je nejvyšší skutečné ID sektoru na disku (max_sector_id, nejméně počet
 * sektorů; N2); každá číslice se nahradí nejširší číslicí písma
 * UI_FONT_SMALL. Výsledek je aspoň šířka současného textu.
 *
 * @param hd   Datový model (režim, max_track, max_sector_id, sectors_per_block).
 * @param disc Otevřený disk (disc->tracks_rules); bez pravidel jen současný text.
 * @param L    Rozvržení s current info a info_text_w.
 * @return Šířka v px (zaokrouhlená nahoru).
 * @pre Uvnitř snímku ImGui.
 */
static float info_reserved_w ( const st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_HEX_TB_LAYOUT *L )
{
    /* nejširší číslice písma textu pozice */
    char widest = '0';
    float widest_w = -1.0f;
    for ( char c = '0'; c <= '9'; c++ ) {
        const char d[2] = { c, '\0' };
        const float w = hex_text_w ( d, UI_FONT_SMALL );
        if ( w > widest_w ) {
            widest_w = w;
            widest = c;
        }
    }

    char buf[96];
    snprintf ( buf, sizeof ( buf ), "%s", L->info );
    widen_digits ( buf, widest );
    float best = hex_text_w ( buf, UI_FONT_SMALL );
    if ( L->info_text_w > best ) best = L->info_text_w;

    const st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc ? disc->tracks_rules : NULL;
    if ( !tr ) return best;

    /* číslo sektoru v textu je ID, které může být větší než počet sektorů (N2): bere se nejvyšší
       skutečné ID na disku (max_sector_id z init), nejméně počet sektorů pravidla */
    const int max_id = (int) hd->max_sector_id;
    int max_sectors = 0, max_size = 0;
    for ( int i = 0; i < (int) tr->count_rules; i++ ) {
        const int sectors = tr->rule[i].sectors;
        const int size = 128 << (int) tr->rule[i].ssize;
        if ( sectors > max_sectors ) max_sectors = sectors;
        if ( size > max_size ) max_size = size;
        if ( !L->block ) {
            snprintf ( buf, sizeof ( buf ), "(%d/%d, %d B)", max_id > sectors ? max_id : sectors, sectors, size );
            widen_digits ( buf, widest );
            const float w = hex_text_w ( buf, UI_FONT_SMALL );
            if ( w > best ) best = w;
        }
    }
    if ( L->block ) {
        snprintf ( buf, sizeof ( buf ), _ ( "-> Track %d, Sector %d (%d B)" ), (int) hd->max_track,
                   max_id > max_sectors ? max_id : max_sectors, max_size * (int) hd->block_config.sectors_per_block );
        widen_digits ( buf, widest );
        float w = hex_text_w ( buf, UI_FONT_SMALL );
        if ( w > best ) best = w;
        w = hex_text_w ( _ ( "Out of range" ), UI_FONT_SMALL );
        if ( w > best ) best = w;
    }
    return best;
}


/**
 * @brief Změří prvky lišty a složí šířky skupin a úspory kroků zkracování pro panel_hexdump_toolbar_plan().
 *
 * Šířky nezávisí na stavu editace ani na současném textu pozice (V01
 * posudku výsledku D5): skupina akcí editace (Modified, Revert s popiskem,
 * Write) se do šířek počítá vždy v nejširším tvaru a text pozice má
 * rezervovanou šířku info_reserved_w(). Úroveň zkracování a zalomení je tak
 * v prohlížení i v editaci a na všech stopách disku stejná a Edit, Get a Put
 * stojí na stejném x.
 *
 * @param hd   Datový model.
 * @param disc Otevřený disk (velikost sektoru cílové stopy v režimu Block, pravidla geometrie).
 * @param[out] L Rozvržení.
 * @pre Uvnitř snímku ImGui (měří se písmy uikit).
 */
static void toolbar_layout ( const st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, st_HEX_TB_LAYOUT *L )
{
    memset ( L, 0, sizeof ( *L ) );
    const float gap = ui_px ( UI_ROW_GAP );
    const float side = ui_px ( UI_CONTROL_H );
    const float sep = ui_border_px ();
    L->block = ( hd->addr_mode == HEXDUMP_ADDR_BLOCK );

    snprintf ( L->seg_ts, sizeof ( L->seg_ts ), "%s", _ ( "Track / Sector" ) );
    const char *seg_labels[2] = { L->seg_ts, _ ( "Block" ) };
    L->seg_w = ceilf ( ui_segmented_fit_width ( seg_labels, 2 ) );
    L->step_w = ui_px ( HEX_STEPPER_W );

    if ( L->block ) {
        L->label_w[0] = hex_text_w ( _ ( "Block" ), 0.0f );
        uint16_t mt = 0, ms = 0;
        if ( panel_hexdump_block_to_track_sector ( hd, disc, &mt, &ms ) ) {
            uint16_t n = 0, ssize = 0;
            panel_hexdump_get_track_params ( disc, mt, &n, &ssize );
            snprintf ( L->info, sizeof ( L->info ), _ ( "-> Track %d, Sector %d (%d B)" ), mt, ms,
                       (int) ssize * (int) hd->block_config.sectors_per_block );
        } else {
            snprintf ( L->info, sizeof ( L->info ), "%s", _ ( "Out of range" ) );
        }
    } else {
        L->label_w[0] = hex_text_w ( _ ( "Track" ), 0.0f );
        L->label_w[1] = hex_text_w ( _ ( "Sector" ), 0.0f );
        /* pořadí sektoru na stopě (ne ID): na sds400 je ID 11 první z 10 */
        snprintf ( L->info, sizeof ( L->info ), "(%d/%d, %d B)", hd->sector_ord, hd->max_sector, hd->sector_size );
    }
    L->info_text_w = hex_text_w ( L->info, UI_FONT_SMALL );
    L->info_w = info_reserved_w ( hd, disc, L );
    L->edit_w = ceilf ( ui_button_icon_fit_width ( _ ( "Edit" ), ICON_LC_PENCIL ) );
    L->get_w = ceilf ( ui_button_icon_fit_width ( _ ( "Get" ), ICON_LC_DOWNLOAD ) );
    L->put_w = ceilf ( ui_button_icon_fit_width ( _ ( "Put" ), ICON_LC_UPLOAD ) );
    /* skupina editace rezervovaná vždy v nejširším tvaru (V01) */
    L->revert_w = ceilf ( ui_button_icon_fit_width ( _ ( "Revert" ), ICON_LC_ROTATE_CCW ) );
    L->write_w = ceilf ( ui_button_icon_fit_width ( _ ( "Write" ), NULL ) );
    L->modified_w = ceilf ( modified_width () );

    st_PANEL_HEXDUMP_TB_WIDTHS *w = &L->widths;
    /* navigační skupina: segment, (popisek, stepper) x 1 nebo 2, text pozice */
    const int steppers = L->block ? 1 : 2;
    w->nav_w = L->seg_w;
    for ( int i = 0; i < steppers; i++ ) w->nav_w += gap + L->label_w[i] + gap + L->step_w;
    w->nav_w += gap + L->info_w;

    /* akční skupina v pořadí druhého řádku: Edit, oddělovač, Get, Put, oddělovač, Modified, Revert, Write
       (akce editace vždy, rezervované i mimo editaci; V01). V jednom řádku stojí Modified, Revert, Write
       a oddělovač před přepínačem v pravé skupině: mezery a oddělovače vyjdou stejně. */
    w->actions_w = L->edit_w + gap + sep + gap + L->get_w + gap + L->put_w
                   + gap + sep + gap + L->modified_w + gap + L->revert_w + gap + L->write_w;

    /* jeden řádek: oddělovač mezi navigační a akční skupinou */
    w->row_join_w = gap + sep + gap;
    w->toggle_w = side;
    w->group_gap = ui_px ( UI_TOOLBAR_GROUP_GAP );

    /* úspory kroků N1 (krok 1 Revert vždy, skupina editace je rezervovaná) */
    w->save_get_put = ( L->get_w - side ) + ( L->put_w - side );
    w->save_info = gap + L->info_w;
    w->save_labels = 0.0f;
    for ( int i = 0; i < steppers; i++ ) w->save_labels += L->label_w[i] + gap;
    w->save_revert = L->revert_w - side;
}


/**
 * @brief Započte poslední prvek lišty do záznamu pro testy (pravá hrana, počet funkčních prvků).
 * @param functional true = funkční prvek (segment, stepper, tlačítko, přepínač); false = popisek, text, značka.
 */
static void tb_note ( bool functional )
{
    const float x = ImGui::GetItemRectMax ().x;
    if ( x > s_test_tb.items_max_x ) s_test_tb.items_max_x = x;
    if ( functional ) s_test_tb.controls++;
}


/**
 * @brief Popisek lišty základním písmem vedlejší barvou, svisle na středu prvků 28 px.
 * @param text Přeložený text.
 */
static void tb_label ( const char *text )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;
    ui_toolbar_item ();
    const float h = ui_px ( UI_CONTROL_H );
    const ImVec2 ts = ImGui::CalcTextSize ( text, NULL, true );
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb ( pos, ImVec2 ( pos.x + ceilf ( ts.x ), pos.y + h ) );
    ImGui::ItemSize ( bb.GetSize (), floorf ( ( h - ImGui::GetFontSize () ) * 0.5f ) );
    if ( ImGui::ItemAdd ( bb, 0 ) ) {
        window->DrawList->AddText ( ImVec2 ( pos.x, floorf ( pos.y + ( h - ts.y ) * 0.5f ) ),
                                    ui_col ( UI_COL_TEXT_SECONDARY ), text, ImGui::FindRenderedTextEnd ( text ) );
    }
    tb_note ( false );
}


/**
 * @brief Značka "Modified": jantarová tečka a text UI_FONT_SMALL jantarově.
 * @param tip Bublina; NULL = žádná.
 */
static void tb_modified ( const char *tip )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;
    ui_toolbar_item ();
    const float h = ui_px ( UI_CONTROL_H );
    const float dot = ui_px ( HEX_MODIFIED_DOT );
    const float w = ceilf ( modified_width () );
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb ( pos, ImVec2 ( pos.x + w, pos.y + h ) );
    ImGui::ItemSize ( bb.GetSize (), floorf ( ( h - ImGui::GetFontSize () ) * 0.5f ) );
    if ( ImGui::ItemAdd ( bb, ImGui::GetID ( "##hex_modified" ) ) ) {
        ImDrawList *dl = window->DrawList;
        const ImU32 amber = ui_col ( UI_COL_AMBER );
        dl->AddCircleFilled ( ImVec2 ( pos.x + dot * 0.5f, pos.y + h * 0.5f ), dot * 0.5f, amber );
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        const char *t = _ ( "Modified" );
        const ImVec2 ts = ImGui::CalcTextSize ( t );
        dl->AddText ( ImVec2 ( pos.x + dot + ui_px ( 6.0f ), floorf ( pos.y + ( h - ts.y ) * 0.5f ) ), amber, t );
        ImGui::PopFont ();
    }
    hex_tip ( tip );
    tb_note ( false );
}


/**
 * @brief Stepper lišty (104 px) s bublinou.
 * @param id    ID prvku.
 * @param value Hodnota (vstup i výstup).
 * @param min   Nejmenší hodnota.
 * @param max   Největší hodnota.
 * @param tip   Bublina (zkrácená lišta: popisek a text pozice); NULL = žádná.
 * @return true = hodnota se změnila (zápis se potvrdí až Enterem, Tabem nebo klikem jinam; +/- hned).
 */
static bool tb_stepper ( const char *id, int *value, int min, int max, const char *tip )
{
    ui_toolbar_item ();
    const float field_w = ui_px ( HEX_STEPPER_W ) - 2.0f * ui_px ( UI_CONTROL_H );
    const bool changed = ui_stepper_int_ex ( id, value, min, max, 1, 10, field_w, NULL );
    hex_tip ( tip );
    tb_note ( true );
    return changed;
}


/**
 * @brief Pošle modelu navigaci.
 * @param hd   Datový model.
 * @param disc Otevřený disk.
 * @param kind Druh.
 * @param a    GOTO: stopa; BLOCK: blok; MODE: režim.
 * @param b    GOTO: sektor.
 */
static void hex_nav ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, en_HEXDUMP_NAV_KIND kind, int a, int b )
{
    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = kind;
    if ( kind == HEXDUMP_NAV_GOTO ) {
        nav.track = a;
        nav.sector = b;
    } else if ( kind == HEXDUMP_NAV_BLOCK ) {
        nav.block = a;
    } else if ( kind == HEXDUMP_NAV_MODE ) {
        nav.mode = (en_HEXDUMP_ADDR_MODE) a;
    }
    (void) panel_hexdump_navigate ( hd, disc, &nav );
}


/**
 * @brief Provede Write (tlačítko nebo Ctrl+Enter) a zapíše výsledek do snímku.
 *
 * `wrote` se nastaví i u neúspěšného Write, který už začal zapisovat
 * (částečný zápis bloku); rám pak session označí jako změněnou.
 *
 * @param hd   Datový model.
 * @param disc Otevřený disk.
 * @param busy Session má běžící úlohu (Write se neprovede).
 * @param err  Chybový modál session; smí být NULL.
 * @param fr   Výsledek snímku.
 */
static void do_write ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, bool busy, st_MZDISK_ERROR_DIALOG *err,
                       st_PANEL_HEXDUMP_FRAME *fr )
{
    if ( panel_hexdump_action_disabled_reason ( hd, HEXDUMP_ACT_WRITE, busy ) ) return;
    bool written = false;
    fr->write_failed = !panel_hexdump_write ( hd, disc, err, &written );
    fr->wrote = written;
}


/**
 * @brief Navigační skupina lišty: segment režimu, popisky a steppery, text pozice.
 * @param hd   Datový model.
 * @param disc Otevřený disk.
 * @param L    Rozvržení.
 * @param plan Rozvržení modelu (kroky 3 a 4).
 */
static void tb_nav_group ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_HEX_TB_LAYOUT *L,
                           const st_PANEL_HEXDUMP_TB_PLAN *plan )
{
    ui_toolbar_item ();
    {
        const char *seg_labels[2] = { L->seg_ts, _ ( "Block" ) };
        int mode = (int) hd->addr_mode;
        ImGui::SetNextItemWidth ( L->seg_w );
        if ( ui_segmented ( "##hex_mode", seg_labels, 2, &mode ) ) {
            hex_nav ( hd, disc, HEXDUMP_NAV_MODE, mode, 0 );
        }
        tb_note ( true );
    }

    /* bublina posledního stepperu: popisek (krok 4) a text pozice (krok 3) */
    char tip[192];
    tip[0] = '\0';
    const char *last_label = L->block ? _ ( "Block" ) : _ ( "Sector" );
    if ( plan->labels_in_tip ) snprintf ( tip, sizeof ( tip ), "%s", last_label );
    if ( plan->info_in_tip ) {
        const size_t n = strlen ( tip );
        snprintf ( tip + n, sizeof ( tip ) - n, "%s%s", n ? "\n" : "", L->info );
    }

    if ( L->block ) {
        if ( !plan->labels_in_tip ) tb_label ( _ ( "Block" ) );
        int block = (int) hd->block;
        if ( tb_stepper ( "##hex_block", &block, 0, 99999, tip[0] ? tip : NULL ) ) {
            hex_nav ( hd, disc, HEXDUMP_NAV_BLOCK, block, 0 );
        }
    } else {
        if ( !plan->labels_in_tip ) tb_label ( _ ( "Track" ) );
        int track = (int) hd->track;
        if ( tb_stepper ( "##hex_track", &track, 0, (int) hd->max_track, plan->labels_in_tip ? _ ( "Track" ) : NULL ) ) {
            /* změna stopy začíná nejnižším ID (Goto ořízne 1 na rozsah ID stopy) */
            hex_nav ( hd, disc, HEXDUMP_NAV_GOTO, track, 1 );
        }
        if ( !plan->labels_in_tip ) tb_label ( _ ( "Sector" ) );
        int sector = (int) hd->sector;
        /* rozsah ID stopy, ne 1..počet (sds400: strana 0 ID 11-20, bug 2026-12-14-008) */
        const int lo = hd->sector_id_lo > 0 ? (int) hd->sector_id_lo : 1;
        const int hi = hd->sector_id_hi >= lo ? (int) hd->sector_id_hi : lo;
        if ( tb_stepper ( "##hex_sector", &sector, lo, hi, tip[0] ? tip : NULL ) ) {
            hex_nav ( hd, disc, HEXDUMP_NAV_GOTO, (int) hd->track, sector );
        }
    }
    if ( !plan->info_in_tip ) {
        ui_toolbar_text ( L->info );
        /* doplnění do rezervované šířky: prvky za textem se se změnou pozice nehýbou (V01) */
        if ( L->info_w > L->info_text_w ) {
            ImGui::SameLine ( 0.0f, 0.0f );
            ImGui::Dummy ( ImVec2 ( L->info_w - L->info_text_w, 0.0f ) );
        }
        tb_note ( false );
    }
}


/**
 * @brief Přepínač Edit (zakázaný s důvodem z modelu).
 * @param hd   Datový model.
 * @param disc Otevřený disk (konec editace).
 * @param busy Session má běžící úlohu.
 */
static void tb_edit_toggle ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, bool busy )
{
    const char *reason = panel_hexdump_action_disabled_reason ( hd, HEXDUMP_ACT_EDIT, busy );
    bool on = hd->edit_mode;
    ImGui::BeginDisabled ( reason != NULL );
    const bool pressed = ui_toolbar_toggle ( _L ( "Edit" ), ICON_LC_PENCIL, &on,
                                             reason ? _ ( reason ) : _ ( "Enter edit mode" ) );
    ImGui::EndDisabled ();
    s_test_tb.edit_x = ImGui::GetItemRectMin ().x;
    tb_note ( true );
    if ( pressed && !reason ) {
        if ( on ) panel_hexdump_enter_edit ( hd );
        else (void) panel_hexdump_leave_edit ( hd, disc );
    }
}


/**
 * @brief Tlačítka Get a Put (krok 2: jen ikony; okno Raw I/O).
 * @param hd          Datový model.
 * @param raw_io_data Raw I/O okno; NULL = zakázané.
 * @param busy        Session má běžící úlohu.
 * @param icons       Jen ikony.
 */
static void tb_get_put ( st_PANEL_HEXDUMP_DATA *hd, st_PANEL_RAW_IO_DATA *raw_io_data, bool busy, bool icons )
{
    for ( int i = 0; i < 2; i++ ) {
        const en_HEXDUMP_ACTION act = ( i == 0 ) ? HEXDUMP_ACT_GET : HEXDUMP_ACT_PUT;
        const char *label = ( i == 0 ) ? "Get" : "Put";
        const char *icon = ( i == 0 ) ? ICON_LC_DOWNLOAD : ICON_LC_UPLOAD;
        const char *what = ( i == 0 ) ? _ ( "Export sectors to file" ) : _ ( "Import sectors from file" );
        const char *reason = panel_hexdump_action_disabled_reason ( hd, act, busy );
        const bool enabled = ( reason == NULL ) && raw_io_data != NULL;
        const char *tip = reason ? _ ( reason ) : what;
        bool pressed;
        if ( icons ) {
            char t[256];
            snprintf ( t, sizeof ( t ), "%s\n%s", _ ( label ), tip );
            pressed = ui_toolbar_icon_button ( ( i == 0 ) ? "##hex_get" : "##hex_put", icon,
                                               ( i == 0 ) ? "G" : "P", enabled, t );
        } else {
            pressed = ui_toolbar_button ( _L ( label ), icon, enabled, tip );
        }
        if ( i == 0 ) s_test_tb.get_x = ImGui::GetItemRectMin ().x;
        else s_test_tb.put_x = ImGui::GetItemRectMin ().x;
        tb_note ( true );
        if ( pressed && enabled ) {
            panel_raw_io_open_from_hexdump ( raw_io_data, hd, ( i == 0 ) ? RAW_IO_ACTION_GET : RAW_IO_ACTION_PUT );
        }
    }
}


/**
 * @brief Akce editace: značka "Modified" (jen se změnami), Revert a primární Write.
 * @param hd          Datový model.
 * @param disc        Otevřený disk.
 * @param busy        Session má běžící úlohu.
 * @param err         Chybový modál session.
 * @param fr          Výsledek snímku (Write).
 * @param revert_icon Krok 1: Revert jen ikona.
 * @return Levá hrana prvního nakresleného prvku.
 * @pre hd->edit_mode.
 */
static float tb_edit_actions ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, bool busy, st_MZDISK_ERROR_DIALOG *err,
                               st_PANEL_HEXDUMP_FRAME *fr, bool revert_icon )
{
    float first_x = -1.0f;
    if ( hd->edit_dirty ) {
        tb_modified ( hd->refresh_pending
                      ? _ ( "The disk changed elsewhere. The view updates after you write or revert the changes." )
                      : NULL );
        first_x = ImGui::GetItemRectMin ().x;
    }

    /* Revert */
    const char *rv_reason = panel_hexdump_action_disabled_reason ( hd, HEXDUMP_ACT_REVERT, busy );
    const char *rv_tip = rv_reason ? _ ( rv_reason ) : _ ( "Revert to original data" );
    bool rv_pressed;
    if ( revert_icon ) {
        char t[256];
        snprintf ( t, sizeof ( t ), "%s\n%s", _ ( "Revert" ), rv_tip );
        rv_pressed = ui_toolbar_icon_button ( "##hex_revert", ICON_LC_ROTATE_CCW, "R", rv_reason == NULL, t );
    } else {
        ui_toolbar_item ();
        ImGui::BeginDisabled ( rv_reason != NULL );
        rv_pressed = ui_button_icon ( _L ( "Revert" ), ICON_LC_ROTATE_CCW, UI_BUTTON_DEFAULT, 0.0f );
        ImGui::EndDisabled ();
        hex_tip ( rv_tip );
    }
    tb_note ( true );
    if ( first_x < 0.0f ) first_x = ImGui::GetItemRectMin ().x;
    if ( rv_pressed && !rv_reason ) panel_hexdump_revert_changes ( hd, disc );

    /* Write (primární) */
    const char *wr_reason = panel_hexdump_action_disabled_reason ( hd, HEXDUMP_ACT_WRITE, busy );
    ui_toolbar_item ();
    ImGui::BeginDisabled ( wr_reason != NULL );
    const bool wr_pressed = ui_button_icon ( _L ( "Write" ), NULL, UI_BUTTON_PRIMARY, 0.0f );
    ImGui::EndDisabled ();
    if ( wr_reason ) {
        char t[256];
        snprintf ( t, sizeof ( t ), "%s\n%s", mzdisk_keys_text ( _ ( "Write changes to disk (Ctrl+Enter)" ) ), _ ( wr_reason ) );
        hex_tip ( t );
    } else {
        hex_tip ( mzdisk_keys_text ( _ ( "Write changes to disk (Ctrl+Enter)" ) ) );
    }
    tb_note ( true );
    if ( wr_pressed && !wr_reason ) do_write ( hd, disc, busy, err, fr );
    return first_x;
}


/**
 * @brief Vykreslí lištu panelu a provede její akce.
 *
 * Rozvržení dává panel_hexdump_toolbar_plan(): v jednom řádku zleva
 * navigační skupina, Edit, Get a Put, vpravo (v editaci Modified, Revert,
 * Write a oddělovač) přepínač inspektoru. Nevejde-li se lišta ani po
 * kroku 4, akční skupina (Edit, oddělovač, Get, Put, v editaci oddělovač,
 * Modified, Revert a Write) přejde na druhý řádek a přepínač inspektoru
 * zůstane vpravo na prvním (ruling úzké lišty D5: žádný funkční prvek se
 * neskrývá). Hex pohled začíná pod oběma řádky. Šířky z toolbar_layout()
 * nezávisí na editaci ani na stopě, takže Edit, Get a Put stojí v prohlížení
 * i v editaci na stejném x (V01); akce editace jsou vpravo, resp. za Put.
 *
 * Přepínač inspektoru ukazuje skutečný stav (V03): v úzkém okně, kde se
 * inspektor nevejde, je vypnutý a zakázaný s bublinou důvodu
 * (panel_hexdump_inspector_toggle()); volba uživatele inspector_on se
 * nemění a po rozšíření okna platí.
 *
 * @param hd          Datový model.
 * @param disc        Otevřený disk.
 * @param raw_io_data Raw I/O okno (Get, Put); NULL = Get a Put zakázané.
 * @param busy        Session má běžící úlohu.
 * @param err         Chybový modál session.
 * @param fr          Výsledek snímku (Write).
 * @param insp        Stav přepínače inspektoru (panel_hexdump_inspector_toggle()).
 * @post Záznam pro testy (panel_hexdump_imgui_test_toolbar()) popisuje tento snímek.
 */
static void render_toolbar ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, st_PANEL_RAW_IO_DATA *raw_io_data,
                             bool busy, st_MZDISK_ERROR_DIALOG *err, st_PANEL_HEXDUMP_FRAME *fr,
                             const st_PANEL_HEXDUMP_INSP_TOGGLE *insp )
{
    st_HEX_TB_LAYOUT L;
    toolbar_layout ( hd, disc, &L );
    const float avail = ImGui::GetContentRegionAvail ().x;
    const st_PANEL_HEXDUMP_TB_PLAN plan = panel_hexdump_toolbar_plan ( avail, &L.widths );
    const float content_right = ImGui::GetCursorScreenPos ().x + avail;

    s_test_tb.controls = 0;
    s_test_tb.items_max_x = 0.0f;

    /* první řádek */
    ui_toolbar_begin ( "hex_tb" );
    tb_nav_group ( hd, disc, &L, &plan );
    if ( !plan.wrap ) {
        ui_toolbar_separator ();
        tb_edit_toggle ( hd, disc, busy );
        ui_toolbar_separator ();
        tb_get_put ( hd, raw_io_data, busy, plan.icons_get_put );
    }
    const float left_end = ImGui::GetItemRectMax ().x;

    ui_toolbar_right ();
    float right_start = -1.0f;
    if ( !plan.wrap && hd->edit_mode ) {
        right_start = tb_edit_actions ( hd, disc, busy, err, fr, plan.revert_icon );
        ui_toolbar_separator ();
    }

    /* přepínač inspektoru (nikdy se nezkracuje ani nepřesouvá na druhý řádek); ukazuje skutečný stav,
       v úzkém okně vypnutý a zakázaný s důvodem v bublině (V03) */
    {
        char tip[256];
        if ( insp->narrow ) {
            snprintf ( tip, sizeof ( tip ), "%s\n%s", _ ( "Inspector" ), _ ( "The window is too narrow for the inspector." ) );
        } else {
            snprintf ( tip, sizeof ( tip ), "%s", _ ( "Inspector" ) );
        }
        bool on = insp->on;
        ImGui::BeginDisabled ( !insp->enabled );
        const bool pressed = ui_toolbar_icon_toggle ( "##hex_inspector_toggle", ICON_LC_PANEL_RIGHT, "I", &on, tip );
        ImGui::EndDisabled ();
        if ( pressed && insp->enabled ) hd->inspector_on = on;
        s_test_tb.toggle_on = insp->on;
        s_test_tb.toggle_enabled = insp->enabled;
        tb_note ( true );
        if ( right_start < 0.0f ) right_start = ImGui::GetItemRectMin ().x;
        const ImVec2 a = ImGui::GetItemRectMin ();
        const ImVec2 b = ImGui::GetItemRectMax ();
        s_test_tb.toggle_rect = ImVec4 ( a.x, a.y, b.x, b.y );
    }
    ui_toolbar_end ();

    /* druhý řádek: akční skupina */
    if ( plan.wrap ) {
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
        ui_toolbar_begin ( "hex_tb_actions" );
        tb_edit_toggle ( hd, disc, busy );
        ui_toolbar_separator ();
        tb_get_put ( hd, raw_io_data, busy, plan.icons_get_put );
        /* akce editace za Put: Edit, Get a Put se zapnutím editace nehýbou (V01) */
        if ( hd->edit_mode ) {
            ui_toolbar_separator ();
            (void) tb_edit_actions ( hd, disc, busy, err, fr, plan.revert_icon );
        }
        ui_toolbar_end ();
    }

    s_test_tb.frame = ImGui::GetFrameCount ();
    s_test_tb.level = plan.level;
    s_test_tb.info_in_tip = plan.info_in_tip;
    s_test_tb.rows = plan.wrap ? 2 : 1;
    s_test_tb.left_end_x = left_end;
    s_test_tb.right_start_x = right_start;
    s_test_tb.window_right_x = content_right;
}


/* ===================================================================
 * Hex pohled
 * =================================================================== */


/**
 * @brief Rozvržení hex pohledu v px (počátek je levý horní roh rámu).
 */
typedef struct st_HEX_VIEW_LAYOUT {
    float row_h;        /**< Výška řádku. */
    float header_h;     /**< Výška záhlaví. */
    float adv;          /**< Šířka znaku neproporcionálního písma řádků. */
    float x_off;        /**< X sloupce offsetu od levé hrany rámu. */
    float x_hex;        /**< X prvního bajtu. */
    float byte_w;       /**< Rozteč bajtu. */
    float group_gap;    /**< Mezera navíc mezi skupinami po 8. */
    float x_line;       /**< X svislé linky mezi bajty a ASCII. */
    float x_asc;        /**< X prvního znaku ASCII. */
    float char_w;       /**< Rozteč znaku ASCII. */
    float width;        /**< Celková šířka rámu. */
} st_HEX_VIEW_LAYOUT;


/**
 * @brief Spočítá rozvržení hex pohledu pro aktuální měřítko.
 * @param[out] V Rozvržení.
 * @pre Uvnitř snímku; měří neproporcionálním písmem základní velikosti.
 */
static void view_layout ( st_HEX_VIEW_LAYOUT *V )
{
    const bool mono = UiPushMono ();
    V->adv = ImGui::CalcTextSize ( "0" ).x;
    UiPopMono ( mono );
    V->row_h = ui_px ( PANEL_HEXDUMP_ROW_H );
    V->header_h = ui_px ( PANEL_HEXDUMP_HEADER_H );
    V->byte_w = ui_px ( PANEL_HEXDUMP_BYTE_PITCH );
    V->group_gap = ui_px ( PANEL_HEXDUMP_GROUP_GAP );
    V->char_w = ui_px ( PANEL_HEXDUMP_CHAR_PITCH );
    V->x_off = ui_px ( HEX_FRAME_PAD_X );
    V->x_hex = V->x_off + ceilf ( V->adv * 4.0f ) + ui_px ( HEX_OFFSET_GAP );
    V->x_line = V->x_hex + V->byte_w * PANEL_HEXDUMP_COLS + V->group_gap + ui_px ( HEX_SEP_GAP );
    V->x_asc = V->x_line + ui_border_px () + ui_px ( HEX_SEP_GAP );
    V->width = ceilf ( V->x_asc + V->char_w * PANEL_HEXDUMP_COLS + ui_px ( HEX_FRAME_PAD_X ) );
}


/**
 * @brief X levé hrany buňky bajtu ve sloupci @p col od levé hrany rámu.
 * @param V   Rozvržení.
 * @param col Sloupec 0 až PANEL_HEXDUMP_COLS - 1.
 * @return X v px.
 */
static float byte_x ( const st_HEX_VIEW_LAYOUT *V, int col )
{
    return V->x_hex + V->byte_w * (float) col + ( col >= PANEL_HEXDUMP_COLS / 2 ? V->group_gap : 0.0f );
}


/**
 * @brief Najde bajt pod bodem řádků pohledu.
 * @param V        Rozvržení.
 * @param rx       X bodu od levé hrany rámu.
 * @param ry       Y bodu od horní hrany prvního řádku (se započteným posunem).
 * @param size     Počet bajtů dat.
 * @param in_ascii Výstup: bod leží v ASCII sloupci.
 * @return Index bajtu, nebo -1 mimo bajty.
 */
static int view_hit ( const st_HEX_VIEW_LAYOUT *V, float rx, float ry, int size, bool *in_ascii )
{
    if ( ry < 0.0f ) return -1;
    const int line = (int) ( ry / V->row_h );
    int col = -1;
    bool asc = false;
    for ( int c = 0; c < PANEL_HEXDUMP_COLS; c++ ) {
        const float x = byte_x ( V, c );
        if ( rx >= x && rx < x + V->byte_w ) {
            col = c;
            break;
        }
    }
    if ( col < 0 && rx >= V->x_asc && rx < V->x_asc + V->char_w * PANEL_HEXDUMP_COLS ) {
        col = (int) ( ( rx - V->x_asc ) / V->char_w );
        asc = true;
    }
    if ( col < 0 || col >= PANEL_HEXDUMP_COLS ) return -1;
    const int idx = line * PANEL_HEXDUMP_COLS + col;
    if ( idx < 0 || idx >= size ) return -1;
    *in_ascii = asc;
    return idx;
}


/**
 * @brief Nakreslí záhlaví pohledu: "OFFSET", "00" až "0F" (sloupec kurzoru primárně) a "ASCII".
 *
 * Podklad a linka drží na rámu, popisky se posouvají s řádky a ořezává je rám.
 *
 * @param dl         Seznam kreslení.
 * @param V          Rozvržení.
 * @param o          Levý horní roh rámu.
 * @param frame_w    Šířka rámu.
 * @param scroll_x   Vodorovný posuv řádků.
 * @param cursor_col Sloupec kurzoru; < 0 = bez zvýraznění.
 */
static void draw_header ( ImDrawList *dl, const st_HEX_VIEW_LAYOUT *V, ImVec2 o, float frame_w, float scroll_x, int cursor_col )
{
    const float r = ui_px ( UI_RADIUS_CONTROL );
    const float bw = ui_border_px ();
    dl->AddRectFilled ( o, ImVec2 ( o.x + frame_w, o.y + V->header_h ), ui_col ( UI_COL_RAISED ), r,
                        ImDrawFlags_RoundCornersTop );
    dl->AddRectFilled ( ImVec2 ( o.x, o.y + V->header_h - bw ), ImVec2 ( o.x + frame_w, o.y + V->header_h ),
                        ui_col ( UI_COL_BORDER ) );
    dl->PushClipRect ( ImVec2 ( o.x + bw, o.y ), ImVec2 ( o.x + frame_w - bw, o.y + V->header_h ), true );
    o.x -= scroll_x;

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float ty = floorf ( o.y + ( V->header_h - ImGui::GetFontSize () ) * 0.5f );
    dl->AddText ( ImVec2 ( o.x + V->x_off, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), _ ( "OFFSET" ) );
    dl->AddText ( ImVec2 ( o.x + V->x_asc, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), "ASCII" );
    ImGui::PopFont ();

    ImFont *mono = ui_font_mono ();
    ImGui::PushFont ( mono, UI_FONT_SMALL );
    const float my = floorf ( o.y + ( V->header_h - ImGui::GetFontSize () ) * 0.5f );
    for ( int c = 0; c < PANEL_HEXDUMP_COLS; c++ ) {
        char t[4];
        snprintf ( t, sizeof ( t ), "%02X", c );
        const float tw = ImGui::CalcTextSize ( t ).x;
        const float x = o.x + byte_x ( V, c ) + floorf ( ( V->byte_w - tw ) * 0.5f );
        dl->AddText ( ImVec2 ( x, my ), ui_col ( c == cursor_col ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY ), t );
    }
    ImGui::PopFont ();
    dl->PopClipRect ();
}


/**
 * @brief Stav pohledu bez dat: ikona a věta na středu plochy (barva podle stavu).
 * @param dl   Seznam kreslení.
 * @param a    Levý horní roh plochy.
 * @param b    Pravý dolní roh plochy.
 * @param icon Ikona (ICON_LC_*); NULL = bez ikony.
 * @param text Přeložená věta.
 * @param col  Barva ikony i věty (token uikit).
 */
static void draw_view_state ( ImDrawList *dl, ImVec2 a, ImVec2 b, const char *icon, const char *text, ImU32 col )
{
    const float is = ui_px ( UI_EMPTY_ICON );
    const float gap = ui_px ( UI_ROW_GAP );
    const ImVec2 ts = ImGui::CalcTextSize ( text );
    const float block_h = ( icon ? is + gap : 0.0f ) + ts.y;
    const float cx = floorf ( ( a.x + b.x ) * 0.5f );
    float y = floorf ( a.y + ( b.y - a.y - block_h ) * 0.5f );
    if ( y < a.y ) y = a.y;
    if ( icon ) {
        ui_draw_icon ( dl, ImVec2 ( floorf ( cx - is * 0.5f ), y ), is, icon, ui_col ( col ) );
        y += is + gap;
    }
    dl->AddText ( ImVec2 ( floorf ( cx - ts.x * 0.5f ), y ), ui_col ( col ), text );
}


/**
 * @brief Vykreslí hex pohled: rám, záhlaví, řádky (nebo stav bez dat), kurzor a změny; klik přesune kurzor.
 *
 * Když se řádky do výšky nevejdou (posuvník), je rám o HEX_SCROLLBAR_W
 * širší než V->width, takže posuvník neleží v 8px okraji za ASCII (V08).
 * Když se rám nevejde do šířky, zúží se na plochu a řádky i popisky záhlaví
 * se posouvají vodorovně; posuv jde za kurzorem (hex_view_follow_x()).
 *
 * @param hd            Datový model.
 * @param V             Rozvržení.
 * @param max_w         Největší šířka rámu (plocha bez inspektoru).
 * @param max_h         Nejvyšší výška rámu (výška těla panelu).
 * @param scroll_cursor true = posunout řádky svisle tak, aby byl kurzor vidět (kurzor se změnil klávesou).
 * @param follow_x      true = dojet ke kurzoru i vodorovně, i když se nezměnil (klávesa pohybu nebo zápisu).
 * @post Kurzor okna je pod rámem (rám je položka ImGui).
 */
static void render_view ( st_PANEL_HEXDUMP_DATA *hd, const st_HEX_VIEW_LAYOUT *V, float max_w, float max_h, bool scroll_cursor,
                          bool follow_x )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float bw = ui_border_px ();
    const bool has_data = hd->is_loaded && hd->data_size > 0;
    const int size = has_data ? (int) hd->data_size : 0;
    /* bez dat drží rám výšku sektoru (chyba čtení), aby pohled neposkočil */
    const int nominal = has_data ? size : ( hd->sector_size > 0 ? (int) hd->sector_size : 256 );
    const int lines = ( nominal + PANEL_HEXDUMP_COLS - 1 ) / PANEL_HEXDUMP_COLS;
    const float rows_max = floorf ( max_h - V->header_h - bw );
    /* řádky s posuvníkem: rám se rozšíří o jeho šířku, aby mezi 16. buňkou ASCII a posuvníkem
     * zůstal vnitřní okraj (V08); bez posuvníku končí rám 8 px za ASCII (K18) */
    const st_PANEL_HEXDUMP_VIEW_FIT fit = panel_hexdump_view_fit ( V->width, max_w, V->row_h * (float) lines, rows_max,
                                                                   V->row_h, has_data ? ui_px ( HEX_SCROLLBAR_W ) : 0.0f, bw );
    const float rows_h = fit.rows_h;
    const float frame_h = V->header_h + fit.child_h + bw;
    const ImVec2 fmax ( o.x + fit.frame_w, o.y + frame_h );

    const ImVec2 rows_o ( o.x, o.y + V->header_h );
    if ( !has_data ) {
        draw_header ( dl, V, o, fit.frame_w, 0.0f, -1 );
        const ImVec2 rb ( fmax.x, rows_o.y + rows_h );
        if ( hd->out_of_range ) {
            draw_view_state ( dl, rows_o, rb, ICON_LC_CIRCLE_SLASH, _ ( "Out of range" ), UI_COL_TEXT_SECONDARY );
        } else if ( hd->read_error ) {
            draw_view_state ( dl, rows_o, rb, ICON_LC_CIRCLE_X, _ ( "Read error!" ), UI_COL_RED_TEXT );
        } else {
            draw_view_state ( dl, rows_o, rb, NULL, _ ( "No data." ), UI_COL_TEXT_SECONDARY );
        }
        dl->AddRect ( o, fmax, ui_col ( UI_COL_BORDER ), ui_px ( UI_RADIUS_CONTROL ), bw );
        ImGui::Dummy ( ImVec2 ( fit.frame_w, frame_h ) );
        return;
    }

    /* řádky v dětském okně (posuvník uvnitř pravé hrany rámu, do vnitřního okraje) */
    ImGui::SetCursorScreenPos ( rows_o );
    ImGui::PushStyleVar ( ImGuiStyleVar_ScrollbarSize, ui_px ( HEX_SCROLLBAR_W ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( 0.0f, 0.0f ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( 0.0f, 0.0f ) );
    ImGui::BeginChild ( "##hex_rows", ImVec2 ( fit.frame_w - bw, fit.child_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoBackground
                        | ( fit.hscroll ? ImGuiWindowFlags_AlwaysHorizontalScrollbar : ImGuiWindowFlags_None ) );
    ImDrawList *rdl = ImGui::GetWindowDrawList ();
    ImGuiWindow *rw = ImGui::GetCurrentWindow ();
    const ImVec2 base = ImGui::GetCursorScreenPos ();   /* levý horní roh řádku 0 (se započteným posunem) */
    const float sx = fit.hscroll ? ImGui::GetScrollX () : 0.0f;
    const ImVec2 c0 ( o.x - sx, o.y );                  /* levý horní roh neposunutého rámu: od něj se měří sloupce */
    const ImRect inner = rw->InnerRect;                 /* řádky bez posuvníků */
    s_test_view.frame = ImGui::GetFrameCount ();
    s_test_view.ascii_x = c0.x + V->x_asc;
    s_test_view.ascii_end_x = c0.x + V->x_asc + V->char_w * (float) PANEL_HEXDUMP_COLS;
    s_test_view.scrollbar_x = rw->ScrollbarY ? ImGui::GetWindowScrollbarRect ( rw, ImGuiAxis_Y ).Min.x : -1.0f;
    s_test_view.frame_right_x = fmax.x;
    s_test_view.hscroll = rw->ScrollbarX;
    s_test_view.scroll_x = sx;
    s_test_view.view_x0 = inner.Min.x;
    s_test_view.view_x1 = inner.Max.x;
    s_test_view.view_y1 = inner.Max.y;
    s_test_view.row0_y = base.y;

    /* klik a bublina nad bajtem (posuvníky leží přes řádky, ty klik nepatří) */
    bool clicked = false;
    if ( ImGui::IsWindowHovered () && inner.Contains ( ImGui::GetMousePos () ) ) {
        const ImVec2 m = ImGui::GetMousePos ();
        bool in_ascii = false;
        const int hit = view_hit ( V, m.x - c0.x, m.y - base.y, size, &in_ascii );
        if ( hit >= 0 && ImGui::IsMouseClicked ( ImGuiMouseButton_Left ) ) {
            clicked = true;
            hd->cursor_pos = hit;
            hd->cursor_in_ascii = in_ascii;
            hd->cursor_high_nibble = true;
        }
        if ( hit >= 0 && ImGui::IsWindowHovered ( ImGuiHoveredFlags_ForTooltip ) ) {
            const uint8_t v = hd->invert ? (uint8_t) ~hd->data[hit] : hd->data[hit];
            char tip[128];
            snprintf ( tip, sizeof ( tip ), _ ( "Offset 0x%03X  %d\nValue 0x%02X  %d" ), hit, hit, v, v );
            ui_tooltip_show ( tip );
        }
    }

    /* kurzor viditelný po pohybu klávesou */
    if ( scroll_cursor ) {
        const float cy = (float) ( hd->cursor_pos / PANEL_HEXDUMP_COLS ) * V->row_h;
        const float sy = ImGui::GetScrollY ();
        if ( cy < sy ) ImGui::SetScrollY ( cy );
        else if ( cy + V->row_h > sy + rows_h ) ImGui::SetScrollY ( cy + V->row_h - rows_h );
    }
    {
        const int col = hd->cursor_pos % PANEL_HEXDUMP_COLS;
        st_HEX_VIEW_CURSOR vc;
        vc.pos = (uint32_t) hd->cursor_pos;
        vc.ascii = hd->cursor_in_ascii;
        vc.low_nibble = !hd->cursor_high_nibble;
        vc.edit = hd->edit_mode;
        vc.clicked = clicked;
        vc.cell_hex.x0 = byte_x ( V, col );
        vc.cell_hex.x1 = vc.cell_hex.x0 + V->byte_w;
        vc.cell_asc.x0 = V->x_asc + V->char_w * (float) col;
        vc.cell_asc.x1 = vc.cell_asc.x0 + V->char_w;
        hex_view_follow_x ( &vc, &fit, follow_x );
        s_test_view.cell_hex = ImVec2 ( c0.x + vc.cell_hex.x0, c0.x + vc.cell_hex.x1 );
        s_test_view.cell_asc = ImVec2 ( c0.x + vc.cell_asc.x0, c0.x + vc.cell_asc.x1 );
    }
    /* posunuté řádky nesmí kreslit přes levý okraj rámu */
    rdl->PushClipRect ( ImVec2 ( o.x + bw, inner.Min.y ), inner.Max, true );

    const bool mono = UiPushMono ();
    const float fs = ImGui::GetFontSize ();
    const float ty_off = floorf ( ( V->row_h - fs ) * 0.5f );
    const float lw = ui_px ( UI_ACCENT_LINE_W );
    const ImU32 c_text = ui_col ( UI_COL_TEXT );
    const ImU32 c_sec = ui_col ( UI_COL_TEXT_SECONDARY );
    const ImU32 c_zero = hex_rgb ( PANEL_HEXDUMP_COL_ZERO );
    const ImU32 c_amber = ui_col ( UI_COL_AMBER );
    const ImU32 c_accent = ui_col ( UI_COL_ACCENT );
    const int cur_line = hd->cursor_pos / PANEL_HEXDUMP_COLS;
    const int real_lines = ( size + PANEL_HEXDUMP_COLS - 1 ) / PANEL_HEXDUMP_COLS;

    ImGuiListClipper clipper;
    clipper.Begin ( real_lines, V->row_h );
    while ( clipper.Step () ) {
        for ( int line = clipper.DisplayStart; line < clipper.DisplayEnd; line++ ) {
            const ImVec2 rp = ImGui::GetCursorScreenPos ();
            const float y = rp.y;
            const float ty = y + ty_off;
            if ( line & 1 ) rdl->AddRectFilled ( ImVec2 ( o.x + bw, y ), ImVec2 ( fmax.x - bw, y + V->row_h ),
                                                 hex_rgb ( HEX_COL_ZEBRA ) );
            /* svislá linka mezi bajty a ASCII */
            rdl->AddRectFilled ( ImVec2 ( c0.x + V->x_line, y ), ImVec2 ( c0.x + V->x_line + bw, y + V->row_h ),
                                 ui_col ( UI_COL_BORDER ) );

            char addr[16];
            snprintf ( addr, sizeof ( addr ), "%04X", line * PANEL_HEXDUMP_COLS );
            rdl->AddText ( ImVec2 ( c0.x + V->x_off, ty ), line == cur_line ? c_text : c_sec, addr );

            for ( int col = 0; col < PANEL_HEXDUMP_COLS; col++ ) {
                const int idx = line * PANEL_HEXDUMP_COLS + col;
                if ( idx >= size ) break;
                const uint8_t v = hd->invert ? (uint8_t) ~hd->data[idx] : hd->data[idx];
                const bool changed = hd->edit_mode && hd->data[idx] != hd->undo_data[idx];
                const bool is_cursor = ( idx == hd->cursor_pos );
                const float cx = c0.x + byte_x ( V, col );
                const float ax = c0.x + V->x_asc + V->char_w * (float) col;

                ImU32 col_b = ( v == 0x00 ) ? c_zero : ( ( v >= 0x20 && v <= 0x7E ) ? c_text : c_sec );
                if ( changed ) col_b = c_amber;

                char hx[4];
                snprintf ( hx, sizeof ( hx ), "%02X", v );
                const float tw = V->adv * 2.0f;
                const float tx = cx + floorf ( ( V->byte_w - tw ) * 0.5f );

                const bool nib = is_cursor && hd->edit_mode && !hd->cursor_in_ascii;
                if ( is_cursor && !hd->edit_mode ) {
                    /* prohlížení: výplň primárního tlačítka, bílý text */
                    rdl->AddRectFilled ( ImVec2 ( cx, y ), ImVec2 ( cx + V->byte_w, y + V->row_h ), ui_col ( UI_COL_ACCENT_FILL ) );
                    col_b = ui_col ( UI_COL_ON_ACCENT );
                }
                if ( nib ) {
                    /* editace: aktivní nibble = výplň buňky číslice uvnitř obrysu s mezerou 1 px (V02),
                     * číslice bílá; druhá číslice barvou bajtu. Tah obrysu leží na středu hrany
                     * posunuté o 0,5 px dovnitř, jeho vnitřní hrana je tedy 0,5 + lw / 2 od hrany buňky. */
                    const float in = ceilf ( 0.5f + lw * 0.5f ) + ui_px ( 1.0f );
                    const float split = floorf ( tx + V->adv + 0.5f );
                    const bool high = hd->cursor_high_nibble;
                    const ImVec2 na ( high ? cx + in : split, y + in );
                    const ImVec2 nb ( high ? split : cx + V->byte_w - in, y + V->row_h - in );
                    rdl->AddRectFilled ( na, nb, ui_col ( UI_COL_ACCENT_FILL ) );
                    const char d0[2] = { hx[0], '\0' };
                    const char d1[2] = { hx[1], '\0' };
                    rdl->AddText ( ImVec2 ( tx, ty ), high ? ui_col ( UI_COL_ON_ACCENT ) : col_b, d0 );
                    rdl->AddText ( ImVec2 ( tx + V->adv, ty ), high ? col_b : ui_col ( UI_COL_ON_ACCENT ), d1 );
                    s_test_cursor.nibble = ImVec4 ( na.x, na.y, nb.x, nb.y );
                    const float dx = tx + ( high ? 0.0f : V->adv );
                    s_test_cursor.digit = ImVec4 ( dx, y, dx + V->adv, y + V->row_h );
                } else {
                    rdl->AddText ( ImVec2 ( tx, ty ), col_b, hx );
                }
                if ( changed && !nib ) {
                    /* změněný bajt mimo kurzor editace v hex sloupci: jantarové podtržení obou číslic */
                    rdl->AddRectFilled ( ImVec2 ( tx, y + V->row_h - lw ), ImVec2 ( tx + tw, y + V->row_h ), c_amber );
                }
                if ( is_cursor && hd->edit_mode ) {
                    /* editace: obrys 2 px bez výplně (aktivní nibble je výplň číslice výše) */
                    if ( !hd->cursor_in_ascii ) {
                        rdl->AddRect ( ImVec2 ( cx, y ), ImVec2 ( cx + V->byte_w, y + V->row_h ), c_accent, 0.0f, lw );
                        s_test_cursor.frame = ImGui::GetFrameCount ();
                        s_test_cursor.outline = ImVec4 ( cx, y, cx + V->byte_w, y + V->row_h );
                        s_test_cursor.line_w = lw;
                        s_test_cursor.underline = ImVec4 ( 0.0f, 0.0f, 0.0f, 0.0f );
                        if ( changed ) {
                            /* změněný bajt pod kurzorem (V02, rozhodnutí D6): jantarové podtržení číslic
                             * se kreslí až po obrysu, takže leží nahoře; obrys zůstane vidět po stranách,
                             * nahoře a v rozích mimo šířku číslic */
                            const ImVec2 ua ( tx, y + V->row_h - lw );
                            const ImVec2 ub ( tx + tw, y + V->row_h );
                            rdl->AddRectFilled ( ua, ub, c_amber );
                            s_test_cursor.underline = ImVec4 ( ua.x, ua.y, ub.x, ub.y );
                        }
                    } else {
                        rdl->AddRect ( ImVec2 ( cx, y ), ImVec2 ( cx + V->byte_w, y + V->row_h ), c_accent, 0.0f, bw );
                    }
                }

                /* ASCII */
                char cb[8];
                const bool printable = byte_to_display_char ( v, hd->charset, cb );
                ImU32 col_a = printable ? c_text : c_zero;
                if ( changed ) col_a = c_amber;
                const float gw = ImGui::CalcTextSize ( cb ).x;
                rdl->AddText ( ImVec2 ( ax + floorf ( ( V->char_w - gw ) * 0.5f ), ty ), col_a, cb );
                if ( changed ) {
                    rdl->AddRectFilled ( ImVec2 ( ax, y + V->row_h - lw ), ImVec2 ( ax + V->char_w, y + V->row_h ), c_amber );
                }
                if ( is_cursor ) {
                    const float t = ( hd->edit_mode && hd->cursor_in_ascii ) ? lw : bw;
                    rdl->AddRect ( ImVec2 ( ax, y ), ImVec2 ( ax + V->char_w, y + V->row_h ), c_accent, 0.0f, t );
                }
            }
            ImGui::Dummy ( ImVec2 ( fit.content_w, V->row_h ) );
        }
    }
    clipper.End ();
    UiPopMono ( mono );
    rdl->PopClipRect ();

    ImGui::EndChild ();
    ImGui::PopStyleVar ( 3 );

    /* záhlaví až po řádcích: posuv snímku zná jen jejich okno */
    draw_header ( dl, V, o, fit.frame_w, sx, hd->cursor_pos % PANEL_HEXDUMP_COLS );
    s_test_view.head_ascii_x = c0.x + V->x_asc;
    dl->AddRect ( o, fmax, ui_col ( UI_COL_BORDER ), ui_px ( UI_RADIUS_CONTROL ), bw );
    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( fit.frame_w, frame_h ) );
}


/* ===================================================================
 * Inspektor
 * =================================================================== */


/**
 * @brief Popisek oddílu inspektoru: prostrkané verzálky (panel_map_draw_caption()) a linka k pravé hraně.
 * @param text  Přeložený popisek.
 * @param first true = první oddíl (bez mezery nad).
 * @param inner Šířka vnitřku inspektoru.
 */
static void insp_caption ( const char *text, bool first, float inner )
{
    if ( !first ) ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_GROUP_GAP ) ) );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = panel_map_draw_caption ( dl, p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float h = ImGui::GetTextLineHeight ();
    const float fs = ImGui::GetFontSize ();
    ImGui::PopFont ();
    const float x = p.x + w + ui_px ( UI_FORM_SECTION_LINE_GAP );
    const float bw = ui_border_px ();
    if ( x < p.x + inner ) {
        const float y = floorf ( p.y + ( fs - bw ) * 0.5f );
        dl->AddRectFilled ( ImVec2 ( x, y ), ImVec2 ( p.x + inner, y + bw ), ui_col ( UI_COL_BORDER ) );
    }
    ImGui::Dummy ( ImVec2 ( inner, h ) );
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
}


/**
 * @brief Popisek řádku inspektoru (UI_FONT_SMALL, vedlejší barva) zkrácený výpustkou do sloupce popisků; delší má bublinu.
 * @param dl    Seznam kreslení.
 * @param p     Levý horní roh řádku.
 * @param h     Výška řádku.
 * @param label Přeložený popisek.
 */
static void insp_label ( ImDrawList *dl, ImVec2 p, float h, const char *label )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float max_w = ui_px ( HEX_INSP_VALUE_X ) - ui_px ( UI_ROW_GAP );
    const ImVec2 ts = ImGui::CalcTextSize ( label );
    const float y = floorf ( p.y + ( h - ts.y ) * 0.5f );
    if ( ts.x <= max_w ) {
        dl->AddText ( ImVec2 ( p.x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
    } else {
        ImGui::RenderTextEllipsis ( dl, ImVec2 ( p.x, y ), ImVec2 ( p.x + max_w, y + ts.y ), p.x + max_w, label, NULL, &ts );
        const ImVec2 m = ImGui::GetMousePos ();
        if ( ImGui::IsWindowHovered () && m.x >= p.x && m.x < p.x + max_w && m.y >= p.y && m.y < p.y + h ) {
            ui_tooltip_show ( label );
        }
    }
    ImGui::PopFont ();
}


/**
 * @brief Řádek inspektoru 20 px: popisek, hodnota (mono 14 px) a doplněk (mono 14 px vedlejší barvou).
 * @param label     Přeložený popisek.
 * @param value     Hodnota; NULL = "-".
 * @param extra     Doplněk za hodnotou; NULL = nic.
 * @param secondary true = hodnota vedlejší barvou (řádky jen pro čtení ORIGIN).
 */
static void insp_row ( const char *label, const char *value, const char *extra, bool secondary )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( HEX_INSP_ROW_H );
    insp_label ( dl, p, h, label );
    ImGui::PushFont ( ui_font_mono (), HEX_INSP_VALUE_FONT );
    const char *v = value ? value : "-";
    const ImVec2 vs = ImGui::CalcTextSize ( v );
    const float vx = p.x + ui_px ( HEX_INSP_VALUE_X );
    const float y = floorf ( p.y + ( h - vs.y ) * 0.5f );
    dl->AddText ( ImVec2 ( vx, y ), ui_col ( secondary ? UI_COL_TEXT_SECONDARY : UI_COL_TEXT ), v );
    if ( extra && *extra ) {
        dl->AddText ( ImVec2 ( vx + ceilf ( vs.x ) + ui_px ( HEX_INSP_EXTRA_GAP ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), extra );
    }
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( ui_px ( 1.0f ), h ) );
}


/**
 * @brief Řádek inspektoru 20 px se slovní poznámkou místo hodnoty: popisek a poznámka písmem UI vedlejší barvou.
 *
 * Pro hodnotu, která není číslo ani znak (netisknutelný bajt v řádku
 * "Char", V09 posudku D5): poznámka se kreslí základním (proporcionálním)
 * písmem 14 px, aby se odlišila od hodnot v JetBrains Mono, a vedlejší
 * barvou; "-" zůstává jen pro chybějící hodnotu (K11). Delší překlad se
 * zkrátí výpustkou na pravé hraně obsahu okna.
 *
 * @param label Přeložený popisek.
 * @param note  Přeložená poznámka (nesmí být NULL).
 * @return Barva, kterou se poznámka nakreslila (pro testovací záznam).
 * @pre Uvnitř inspektoru (dětské okno s kurzorem na začátku řádku).
 */
static ImU32 insp_row_note ( const char *label, const char *note )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( HEX_INSP_ROW_H );
    insp_label ( dl, p, h, label );
    ImGui::PushFont ( NULL, HEX_INSP_VALUE_FONT );
    const ImVec2 ts = ImGui::CalcTextSize ( note );
    const float vx = p.x + ui_px ( HEX_INSP_VALUE_X );
    const float y = floorf ( p.y + ( h - ts.y ) * 0.5f );
    const float right = p.x + ImGui::GetContentRegionAvail ().x;
    const ImU32 col = ui_col ( UI_COL_TEXT_SECONDARY );
    if ( vx + ts.x <= right ) {
        dl->AddText ( ImVec2 ( vx, y ), col, note );
    } else {
        ImGui::PushStyleColor ( ImGuiCol_Text, col );
        ImGui::RenderTextEllipsis ( dl, ImVec2 ( vx, y ), ImVec2 ( right, y + ts.y ), right, note, NULL, &ts );
        ImGui::PopStyleColor ();
    }
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( ui_px ( 1.0f ), h ) );
    return col;
}


/**
 * @brief Čip "Auto" (UI_FONT_SMALL): zapnutý plocha výběru s akcentním okrajem, vypnutý obrys.
 * @param on  Stav čipu.
 * @param tip Bublina.
 * @return true = klik (volající stav přepne).
 */
static bool insp_chip_auto ( bool on, const char *tip )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const char *label = _ ( "Auto" );
    const ImVec2 ts = ImGui::CalcTextSize ( label );
    const ImVec2 size ( ceilf ( ts.x ) + 2.0f * ui_px ( HEX_CHIP_PAD_X ), ui_px ( HEX_CHIP_H ) );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const bool pressed = ImGui::InvisibleButton ( "##hex_auto", size );
    const bool hovered = ImGui::IsItemHovered ();
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const float r = ui_px ( UI_RADIUS_CONTROL );
    const ImVec2 b ( p.x + size.x, p.y + size.y );
    if ( on ) {
        dl->AddRectFilled ( p, b, ui_col ( UI_COL_SELECTED ), r );
        dl->AddRect ( p, b, ui_col ( UI_COL_ACCENT ), r, ui_border_px () );
    } else {
        if ( hovered ) dl->AddRectFilled ( p, b, ui_col ( UI_COL_RAISED ), r );
        dl->AddRect ( p, b, ui_col ( UI_COL_BORDER_CONTROL ), r, ui_border_px () );
    }
    dl->AddText ( ImVec2 ( floorf ( p.x + ( size.x - ts.x ) * 0.5f ), floorf ( p.y + ( size.y - ts.y ) * 0.5f ) ),
                  ui_col ( on ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY ), label );
    ImGui::PopFont ();
    hex_tip ( tip );
    return pressed;
}


/**
 * @brief Popisek řádku formuláře ORIGIN (vlevo, na středu prvku 28 px) a přesun kurzoru na sloupec prvků.
 * @param label Přeložený popisek.
 * @return Levý horní roh řádku.
 */
static ImVec2 form_row ( const char *label )
{
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    insp_label ( ImGui::GetWindowDrawList (), p, ui_px ( UI_CONTROL_H ), label );
    ImGui::SetCursorScreenPos ( ImVec2 ( p.x + ui_px ( HEX_INSP_VALUE_X ), p.y ) );
    return p;
}


/**
 * @brief Ukončí řádek formuláře ORIGIN: kurzor na začátek dalšího řádku (rozteč HEX_FORM_ROW_PITCH).
 * @param p Levý horní roh řádku z form_row().
 */
static void form_row_end ( ImVec2 p )
{
    ImGui::SetCursorScreenPos ( ImVec2 ( p.x, p.y + ui_px ( HEX_FORM_ROW_PITCH ) ) );
}


/**
 * @brief Oddíl ORIGIN: v režimu Track/Sector nápověda a řádky jen pro čtení, v režimu Block formulář a předvolby.
 * @param hd     Datový model.
 * @param disc   Otevřený disk.
 * @param detect Výsledek detekce FS (CP/M Blocks); smí být NULL.
 * @param inner  Šířka vnitřku inspektoru.
 * @param busy   Session má běžící úlohu (formulář zakázaný).
 */
static void insp_origin ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_MZDSK_DETECT_RESULT *detect,
                          float inner, bool busy )
{
    const st_HEXDUMP_BLOCK_CONFIG *bc = &hd->block_config;
    /* msgid "Phys" má komentář pro překladatele u s_sector_order_msgids (panel_raw_io_imgui.cpp);
       tady by ho xgettext přiřadil i k "ID" na témže řádku */
    const char *order = ( bc->sector_order == HEXDUMP_SECTOR_ORDER_PHYS ) ? _ ( "Phys" ) : _ ( "ID" );
    char v[32];

    if ( hd->addr_mode != HEXDUMP_ADDR_BLOCK ) {
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::TextUnformatted ( _ ( "Used in Block mode." ) );
        ImGui::PopStyleColor ();
        ImGui::PopFont ();
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( 4.0f ) ) );
        snprintf ( v, sizeof ( v ), "%u / %u", (unsigned) bc->origin_track, (unsigned) bc->origin_sector );
        insp_row ( _ ( "Origin" ), v, NULL, true );
        snprintf ( v, sizeof ( v ), "%d", (int) bc->first_block );
        insp_row ( _ ( "First block" ), v, NULL, true );
        snprintf ( v, sizeof ( v ), "%u", (unsigned) bc->sectors_per_block );
        insp_row ( _ ( "Sectors per block" ), v, NULL, true );
        insp_row ( _ ( "Sector order" ), order, NULL, true );
        return;
    }

    const char *lock = panel_hexdump_action_disabled_reason ( hd, HEXDUMP_ACT_ORIGIN, busy );
    st_HEXDUMP_BLOCK_CONFIG cfg = *bc;
    bool changed = false;
    const float field_w = ui_px ( HEX_STEPPER_W ) - 2.0f * ui_px ( UI_CONTROL_H );

    ImGui::BeginDisabled ( lock != NULL );
    ImVec2 p = form_row ( _ ( "Origin track" ) );
    int ot = (int) cfg.origin_track;
    if ( ui_stepper_int_ex ( "##hex_org_track", &ot, 0, (int) hd->max_track, 1, 10, field_w, NULL ) ) {
        cfg.origin_track = (uint16_t) ot;
        changed = true;
    }
    hex_tip ( lock ? _ ( lock ) : NULL );
    form_row_end ( p );

    p = form_row ( _ ( "Origin sector" ) );
    int os = (int) cfg.origin_sector;
    if ( ui_stepper_int_ex ( "##hex_org_sector", &os, 1, 255, 1, 1, field_w, NULL ) ) {
        cfg.origin_sector = (uint16_t) os;
        changed = true;
    }
    hex_tip ( lock ? _ ( lock ) : NULL );
    form_row_end ( p );

    p = form_row ( _ ( "First block" ) );
    int fb = (int) cfg.first_block;
    if ( ui_stepper_int_ex ( "##hex_org_first", &fb, 0, 9999, 1, 10, field_w, NULL ) ) {
        cfg.first_block = (int32_t) fb;
        changed = true;
    }
    hex_tip ( lock ? _ ( lock ) : NULL );
    form_row_end ( p );

    p = form_row ( _ ( "Sectors per block" ) );
    int spb = (int) cfg.sectors_per_block;
    if ( ui_stepper_int_ex ( "##hex_org_spb", &spb, 1, PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK, 1, 1, field_w, NULL ) ) {
        cfg.sectors_per_block = (uint16_t) spb;
        changed = true;
    }
    hex_tip ( lock ? _ ( lock ) : NULL );
    form_row_end ( p );

    p = form_row ( _ ( "Sector order" ) );
    {
        /* přeložené popisky segmentů; komentář pro překladatele "Phys" viz insp_origin() */
        const char *const orders[2] = { _ ( "ID" ), _ ( "Phys" ) };
        int so = (int) cfg.sector_order;
        ImGui::SetNextItemWidth ( inner - ui_px ( HEX_INSP_VALUE_X ) );
        if ( ui_segmented ( "##hex_org_order", orders, 2, &so ) ) {
            cfg.sector_order = (en_HEXDUMP_SECTOR_ORDER) so;
            changed = true;
        }
        hex_tip ( lock ? _ ( lock )
                       : _ ( "ID: Advances by sector ID (1, 2, 3, ...). "
                             "If the next ID is not found on the track, "
                             "moves to the next track starting from ID 1. "
                             "Sectors with non-sequential IDs are skipped.\n\n"
                             "Phys: Advances by physical position on the track "
                             "as stored in the DSK image. Includes all sectors "
                             "regardless of their ID numbering." ) );
    }
    form_row_end ( p );

    /* předvolby vedle sebe přes šířku vnitřku */
    const float gap = ui_px ( UI_ROW_GAP );
    const float bwid = floorf ( ( inner - gap ) * 0.5f );
    if ( ui_button_icon ( _L ( "Whole Disk" ), NULL, UI_BUTTON_DEFAULT, bwid ) ) {
        st_HEXDUMP_BLOCK_CONFIG saved = hd->block_config;
        panel_hexdump_preset_whole_disk ( hd );
        cfg = hd->block_config;
        hd->block_config = saved;
        changed = true;
    }
    hex_tip ( lock ? _ ( lock ) : NULL );
    ImGui::EndDisabled ();

    ImGui::SameLine ( 0.0f, gap );
    const bool is_cpm = detect && detect->type == MZDSK_FS_CPM;
    const char *cpm_reason = lock ? lock : ( is_cpm ? NULL : N_ ( "Available only on CP/M disks." ) );
    ImGui::BeginDisabled ( cpm_reason != NULL );
    if ( ui_button_icon ( _L ( "CP/M Blocks" ), NULL, UI_BUTTON_DEFAULT, bwid ) && is_cpm && !lock ) {
        st_HEXDUMP_BLOCK_CONFIG saved = hd->block_config;
        panel_hexdump_preset_cpm ( hd, &detect->cpm_dpb );
        cfg = hd->block_config;
        hd->block_config = saved;
        changed = true;
    }
    ImGui::EndDisabled ();
    hex_tip ( cpm_reason ? _ ( cpm_reason ) : NULL );

    if ( changed && !lock ) (void) panel_hexdump_set_block_config ( hd, disc, &cfg );
}


/**
 * @brief Vykreslí inspektor kurzoru: CURSOR, VALUE, DISPLAY a ORIGIN (dětské okno "##hex_inspector").
 *
 * Počet a pořadí řádků CURSOR a VALUE se mezi stavy nemění (K11); chybí-li
 * hodnota, je "-". Netisknutelný bajt má v řádku "Char" slovo
 * "non-printable" vedlejší barvou (insp_row_note(), V09), ne "-".
 *
 * @param hd     Datový model.
 * @param disc   Otevřený disk.
 * @param detect Výsledek detekce FS; smí být NULL.
 * @param w      Šířka inspektoru.
 * @param h      Výška inspektoru.
 * @param busy   Session má běžící úlohu (ORIGIN zakázaný).
 */
static void render_inspector ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_MZDSK_DETECT_RESULT *detect,
                               float w, float h, bool busy )
{
    const float pad = ui_px ( HEX_INSP_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, ui_col ( UI_COL_CARD ) );
    ImGui::PushStyleColor ( ImGuiCol_Border, ui_col ( UI_COL_BORDER ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( UI_RADIUS_CONTROL ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::BeginChild ( "##hex_inspector", ImVec2 ( w, h ), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoNavInputs );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    const float inner = floorf ( w - 2.0f * pad );

    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    const bool valid = panel_hexdump_cursor_info ( hd, &ci );
    char a[48], b[48];

    insp_caption ( _ ( "Cursor" ), true, inner );
    snprintf ( a, sizeof ( a ), "%u / %u", (unsigned) ci.track, (unsigned) ci.sector );
    insp_row ( _ ( "Track / sector" ), a, NULL, false );
    if ( valid ) {
        snprintf ( a, sizeof ( a ), "0x%03X", (unsigned) ci.offset );
        snprintf ( b, sizeof ( b ), "%u", (unsigned) ci.offset );
        insp_row ( _ ( "Offset" ), a, b, false );
    } else {
        insp_row ( _ ( "Offset" ), NULL, NULL, false );
    }
    if ( valid && ci.has_file_offset ) {
        snprintf ( a, sizeof ( a ), "0x%05X", (unsigned) ci.file_offset );
        insp_row ( _ ( "File offset" ), a, NULL, false );
    } else {
        insp_row ( _ ( "File offset" ), NULL, NULL, false );
    }

    insp_caption ( _ ( "Value" ), false, inner );
    if ( valid ) {
        snprintf ( a, sizeof ( a ), "0x%02X", ci.value );
        insp_row ( _ ( "Hex" ), a, NULL, false );
        snprintf ( a, sizeof ( a ), "%u", (unsigned) ci.value );
        insp_row ( _ ( "Dec" ), a, NULL, false );
        insp_row ( _ ( "Bin" ), ci.bin, NULL, false );
        /* netisknutelný bajt slovem vedlejší barvou, ne "-" (= chybějící hodnota, K11; V09) */
        char cb[8];
        const bool printable = byte_to_display_char ( ci.value, hd->charset, cb );
        const char *note = _ ( "non-printable" );
        s_test_char.frame = ImGui::GetFrameCount ();
        if ( printable ) {
            insp_row ( _ ( "Char" ), cb, NULL, false );
            snprintf ( s_test_char.text, sizeof ( s_test_char.text ), "%s", cb );
            s_test_char.col = ui_col ( UI_COL_TEXT );
        } else {
            s_test_char.col = insp_row_note ( _ ( "Char" ), note );
            snprintf ( s_test_char.text, sizeof ( s_test_char.text ), "%s", note );
        }
        if ( ci.has_word ) {
            snprintf ( a, sizeof ( a ), "0x%04X", (unsigned) ci.word_le );
            snprintf ( b, sizeof ( b ), "%u", (unsigned) ci.word_le );
            insp_row ( _ ( "Word LE" ), a, b, false );
        } else {
            insp_row ( _ ( "Word LE" ), NULL, NULL, false );
        }
        snprintf ( a, sizeof ( a ), "0x%02X", ci.disk_byte );
        insp_row ( _ ( "Disk byte" ), a, NULL, false );
    } else {
        insp_row ( _ ( "Hex" ), NULL, NULL, false );
        insp_row ( _ ( "Dec" ), NULL, NULL, false );
        insp_row ( _ ( "Bin" ), NULL, NULL, false );
        insp_row ( _ ( "Char" ), NULL, NULL, false );
        insp_row ( _ ( "Word LE" ), NULL, NULL, false );
        insp_row ( _ ( "Disk byte" ), NULL, NULL, false );
    }

    insp_caption ( _ ( "Display" ), false, inner );
    {
        int idx = 0;
        for ( int i = 0; i < 9; i++ ) {
            if ( CHARSET_ORDER[i] == hd->charset ) idx = i;
        }
        ImGui::SetNextItemWidth ( inner );
        if ( ui_combo ( "##hex_charset", &idx, CHARSET_LABELS, 9 ) && idx >= 0 && idx < 9 ) {
            hd->charset = CHARSET_ORDER[idx];
        }
    }
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    {
        const ImVec2 row = ImGui::GetCursorScreenPos ();
        bool inv = hd->invert;
        if ( ui_checkbox ( _L ( "Invert (XOR 0xFF)" ), &inv ) ) panel_hexdump_set_invert ( hd, inv );
        const float row_bottom = ImGui::GetItemRectMax ().y;
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        const float chip_w = ceilf ( ImGui::CalcTextSize ( _ ( "Auto" ) ).x ) + 2.0f * ui_px ( HEX_CHIP_PAD_X );
        ImGui::PopFont ();
        const float chip_h = ui_px ( HEX_CHIP_H );
        ImGui::SetCursorScreenPos ( ImVec2 ( row.x + inner - chip_w, floorf ( row.y + ( row_bottom - row.y - chip_h ) * 0.5f ) ) );
        const char *tip = hd->invert_auto
                          ? _ ( "Set automatically for inverted tracks. Click Invert to set it by hand." )
                          : _ ( "Set by hand. Click to set it automatically for inverted tracks." );
        if ( insp_chip_auto ( hd->invert_auto, tip ) ) {
            if ( hd->invert_auto ) panel_hexdump_set_invert ( hd, hd->invert );   /* Auto vypnout, hodnota zůstane (M4) */
            else panel_hexdump_set_invert_auto ( hd, disc );
        }
        ImGui::SetCursorScreenPos ( ImVec2 ( row.x, row_bottom ) );
        ImGui::Dummy ( ImVec2 ( 0.0f, 0.0f ) );
    }

    insp_caption ( _ ( "Origin" ), false, inner );
    insp_origin ( hd, disc, detect, inner, busy );

    ImGui::PopStyleVar ();
    ImGui::EndChild ();
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );
}


/* ===================================================================
 * Modál #41 a vstupní bod
 * =================================================================== */


/**
 * @brief Vykreslí modál #41 pro čekající Open jiného disku (M4 D6), zavření nebo ukončení
 *        (bug 2026-12-13-002): Cancel, Discard, Write.
 *
 * Text otázky se liší podle druhu (otevření jiného disku, zavření disku,
 * ukončení aplikace), tlačítka a ID modálu jsou společné.
 * Vrstva dialogů mzdisk_dlg_unsaved() (Write je primární s Enterem,
 * Discard destruktivní, Esc = Cancel). Discard zavolá
 * panel_hexdump_pending_discard(), Write panel_hexdump_pending_write()
 * (zápis hlásí do `fr`: wrote, write_failed; chybu ukáže chybový modál
 * session), Cancel panel_hexdump_pending_cancel(). Modál zůstává otevřený,
 * dokud `hd->pending` je OPEN, CLOSE nebo EXIT; Write i jeho chyba pending shodí a modál
 * se zavře ve stejném snímku. RELOAD sem nepatří: Write by Reload ze
 * souboru stejně zahodil, kreslí ho render_discard_popup() bez Write.
 *
 * @param hd   Datový model; pending je HEXDUMP_PENDING_OPEN, _CLOSE nebo _EXIT.
 * @param disc Otevřený disk.
 * @param err  Chybový modál session (chyba zápisu); smí být NULL.
 * @param fr   Výsledek snímku (wrote, write_failed).
 * @return Druh akce uvolněné úspěšným Write nebo Discard (provede ji rám); jinak HEXDUMP_PENDING_NONE.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static en_HEXDUMP_PENDING render_replace_popup ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                 st_MZDISK_ERROR_DIALOG *err, st_PANEL_HEXDUMP_FRAME *fr )
{
    bool open = true;
    const char *title = _ ( "Unsaved Changes" );
    const char *text = _ ( "The Hexdump has unsaved changes. Write them to the disk before opening another disk?" );
    if ( hd->pending == HEXDUMP_PENDING_CLOSE ) {
        text = _ ( "The Hexdump has unsaved changes. Write them to the disk before closing it?" );
    } else if ( hd->pending == HEXDUMP_PENDING_EXIT ) {
        text = _ ( "The Hexdump has unsaved changes. Write them to the disk before exiting?" );
    }
    /* L1 preflightu D6: msgid "Discard" a "Write" už existují, ID nese okno modálu */
    const char *l_discard = _L ( "Discard" );
    const char *l_write = _L ( "Write" );
    const int r = mzdisk_dlg_unsaved ( "hexdump_replace", &open, title, text, NULL, NULL, 0, l_discard, l_write, NULL );
    if ( r == MZDISK_DLG_UNSAVED_DISCARD ) return panel_hexdump_pending_discard ( hd, disc );
    if ( r == MZDISK_DLG_UNSAVED_CANCEL ) {
        panel_hexdump_pending_cancel ( hd );
        return HEXDUMP_PENDING_NONE;
    }
    if ( r != MZDISK_DLG_UNSAVED_SAVE ) return HEXDUMP_PENDING_NONE;

    bool written = false;
    const en_HEXDUMP_PENDING done = panel_hexdump_pending_write ( hd, disc, err, &written );
    /* M4 preflightu D6: rám ohlásí zápis (note_write, stavový řádek) dřív, než provede akci */
    if ( written ) fr->wrote = true;
    if ( done == HEXDUMP_PENDING_NONE ) fr->write_failed = true;
    /* Write modál nechává otevřený (vzor modálu #2 session): pending už je NONE, zavřít ho teď,
       jinak by ho další snímek nekreslil a zůstal by v zásobníku popupů */
    open = false;
    (void) mzdisk_dlg_unsaved ( "hexdump_replace", &open, title, text, NULL, NULL, 0, l_discard, l_write, NULL );
    return done;
}


/**
 * @brief Vykreslí modál #41 Unsaved Changes pro čekající akci modelu.
 *
 * Modál je otevřený, dokud `hd->pending != HEXDUMP_PENDING_NONE`.
 * Pro OPEN, CLOSE a EXIT kreslí render_replace_popup() (Cancel, Discard, Write).
 * Ostatní druhy včetně RELOAD (ruling D6: Reload ze souboru zahodí všechny
 * změny v paměti, Write by nic nezachránil) mají destruktivní potvrzení
 * vrstvy dialogů jen s Cancel a Discard: Discard zavolá
 * panel_hexdump_pending_discard() (zahodí editaci a provede navigaci,
 * konec editace, resp. uvolní uložení nebo Reload), Cancel i Esc
 * panel_hexdump_pending_cancel().
 *
 * @param hd   Datový model.
 * @param disc Otevřený disk (navigace po Discard, Write u OPEN, CLOSE a EXIT).
 * @param err  Chybový modál session (chyba Write u OPEN, CLOSE, EXIT); smí být NULL.
 * @param fr   Výsledek snímku (Write u OPEN, CLOSE, EXIT).
 * @return Druh akce, která po Discard (u OPEN, CLOSE a EXIT i po úspěšném Write)
 *         proběhla nebo se uvolnila (SAVE, SAVE_AS, SAVE_COPY, OPEN, RELOAD, CLOSE
 *         a EXIT provede volající); jinak HEXDUMP_PENDING_NONE.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static en_HEXDUMP_PENDING render_discard_popup ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                 st_MZDISK_ERROR_DIALOG *err, st_PANEL_HEXDUMP_FRAME *fr )
{
    bool open = ( hd->pending != HEXDUMP_PENDING_NONE );
    if ( !open ) return HEXDUMP_PENDING_NONE;
    if ( hd->pending == HEXDUMP_PENDING_OPEN || hd->pending == HEXDUMP_PENDING_CLOSE
         || hd->pending == HEXDUMP_PENDING_EXIT ) {
        return render_replace_popup ( hd, disc, err, fr );
    }

    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = _ ( "Unsaved Changes" );
    c.text = _ ( "Discard unsaved changes?" );
    c.confirm_label = _L ( "Discard" );
    c.destructive = true;
    const int r = mzdisk_dlg_confirm ( "hexdump_discard", &open, &c );
    if ( r == 1 ) return panel_hexdump_pending_discard ( hd, disc );
    if ( r == 0 ) panel_hexdump_pending_cancel ( hd );
    return HEXDUMP_PENDING_NONE;
}


extern "C" st_PANEL_HEXDUMP_FRAME panel_hexdump_render ( st_PANEL_HEXDUMP_DATA *hd,
                                                         st_MZDSK_DISC *disc,
                                                         const st_MZDSK_DETECT_RESULT *detect,
                                                         st_PANEL_RAW_IO_DATA *raw_io_data,
                                                         bool busy,
                                                         st_MZDISK_ERROR_DIALOG *err )
{
    st_PANEL_HEXDUMP_FRAME fr;
    memset ( &fr, 0, sizeof ( fr ) );

    if ( !hd || !disc ) {
        (void) ui_empty_state_ex ( NULL, _ ( "No disk data available." ), NULL, NULL, NULL );
        return fr;
    }

    const float avail_w = ImGui::GetContentRegionAvail ().x;
    const st_PANEL_HEXDUMP_INSP_TOGGLE insp = panel_hexdump_inspector_toggle ( hd, avail_w / ui_scale_get () );
    const bool shown = insp.on;

    /* prvky panelu bez klávesové navigace ImGui (M8): klávesy obsluhuje jen model */
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );

    render_toolbar ( hd, disc, raw_io_data, busy, err, &fr, &insp );
    {
        /* spodní hrana lišty = hrana, od které měří mezeru ui_gap() (bez rozestupu stylu) */
        const ImGuiWindow *w = ImGui::GetCurrentWindow ();
        s_test_tb.bottom_y = w->DC.CursorPosPrevLine.y + w->DC.PrevLineSize.y;
    }
    ui_gap ( PANEL_TOOLBAR_BODY_GAP );

    /* M3 D6: neuložená editace odkládá přepočet po změně disku jinde; text stejný jako bublina Modified */
    const bool refresh_notice = hd->edit_mode && hd->edit_dirty && hd->refresh_pending;
    s_test_tb.refresh_notice = refresh_notice;
    if ( refresh_notice ) {
        (void) ui_notice_bar ( "hex_refresh_pending",
                               _ ( "The disk changed elsewhere. The view updates after you write or revert the changes." ),
                               NULL, NULL );
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( HEX_BODY_GAP ) ) );
    }

    /* chyba převodu znaku řádkem 12 px pod lištou (N17: text z msgid a parametrů modelu) */
    if ( hd->edit_mode && hd->edit_convert_error && hd->edit_convert_error_msgid ) {
        char msg[256];
        snprintf ( msg, sizeof ( msg ), _ ( hd->edit_convert_error_msgid ), hd->edit_convert_error_char,
                   hd->edit_convert_error_charset_msgid ? _ ( hd->edit_convert_error_charset_msgid ) : "" );
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_RED_TEXT ) );
        ImGui::TextUnformatted ( msg );
        ImGui::PopStyleColor ();
        ImGui::PopFont ();
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( HEX_BODY_GAP ) ) );
    }

    /* klávesy (fokus okna nebo jeho dětí, bez aktivního prvku a modálu) */
    bool scroll_cursor = false, follow_x = false;
    if ( panel_keys_claim_nav ( "##hex_keys", hd->edit_mode ) ) {
        /* v editaci kurzor navigace ImGui skrýt: klik do pole lišty (Track, Sector, Block) nastaví
           NavId i přes NoNav, navigační klávesa (End, šipka) pak kurzor zviditelní a Enter v NavUpdate
           aktivuje pole místo Ctrl+Enter = Write (bug 2026-12-14-009); klávesy editace obsluhuje jen
           model. Mimo editaci si panel bere jen šipky a stránkování, Tab a Enter dál patří navigaci okna. */
        if ( hd->edit_mode ) ImGui::SetNavCursorVisible ( false );
        st_HEXDUMP_KEYS keys;
        hex_keys_collect ( &keys );
        const int before = hd->cursor_pos;
        const en_HEXDUMP_KEY_RESULT res = panel_hexdump_handle_keys ( hd, disc, &keys );
        if ( res == HEXDUMP_KEY_WRITE ) do_write ( hd, disc, busy, err, &fr );
        if ( hd->cursor_pos != before ) scroll_cursor = true;
        /* kurzor na kraji se klávesou ani zápisem znaku nepohne, vidět být musí; PgUp a PgDn mění jen data */
        follow_x = scroll_cursor || keys.left || keys.right || keys.up || keys.down || keys.home || keys.end
                   || ( res == HEXDUMP_KEY_HANDLED && !keys.page_up && !keys.page_down );
        /* znaky ASCII sloupce jen ze znakové fronty: rám zapne textový vstup SDL */
        fr.wants_text_input = panel_hexdump_wants_text_input ( hd );
    }

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const float body_h = floorf ( ImGui::GetContentRegionAvail ().y );
    st_HEX_VIEW_LAYOUT V;
    view_layout ( &V );
    const float iw = ui_px ( PANEL_HEXDUMP_INSPECTOR_W );
    render_view ( hd, &V, shown ? avail_w - iw : avail_w, body_h, scroll_cursor, follow_x );

    if ( shown ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( body.x + avail_w - iw ), body.y ) );
        render_inspector ( hd, disc, detect, iw, body_h, busy );
    }
    hex_keys_tab_ends_field ();

    ImGui::PopStyleVar ();
    ImGui::PopItemFlag ();

    /* modál #41 pro čekající akci (navigace, konec editace, uložení disku, Open a Reload jiného disku,
       zavření disku nebo okna, ukončení aplikace) */
    const en_HEXDUMP_PENDING done = render_discard_popup ( hd, disc, err, &fr );
    if ( done == HEXDUMP_PENDING_SAVE ) fr.save_request = 1;
    else if ( done == HEXDUMP_PENDING_SAVE_AS ) fr.save_request = 2;
    else if ( done == HEXDUMP_PENDING_SAVE_COPY ) fr.save_request = 3;
    else if ( done == HEXDUMP_PENDING_OPEN ) fr.replace_request = 1;
    else if ( done == HEXDUMP_PENDING_RELOAD ) fr.replace_request = 2;
    else if ( done == HEXDUMP_PENDING_CLOSE ) fr.replace_request = 3;
    else if ( done == HEXDUMP_PENDING_EXIT ) fr.replace_request = 4;

    return fr;
}
