/**
 * @file panel_create_imgui.cpp
 * @brief ImGui rendering okna "Create New Disk" (formulář dávky D2).
 *
 * Nemodální formulářové okno (uikit `ui_window_begin`, druh
 * UI_WINDOW_KIND_FORM, šířka UI_FORM_WINDOW_MAX_W, automatická výška
 * nejvýš po horní hranu stavového řádku okna volajícího; nad ní se
 * posouvá jen tělo formuláře ve vnořeném okně a patička zůstává vidět) podle
 * konceptu `d2-create-v2.png` (`d2-create.spec.md`). Po otevření je okno
 * skryté, dokud se jeho výška neustálí (panel_create_settle_update()),
 * aby první viditelný snímek měl konečnou výšku a modály se centrovaly
 * nad hotové okno. Jeden formulář bez
 * děliče: řádek Medium (Floppy disk / Quick Disk), u diskety řádky Preset,
 * Sides (segmentový přepínač), Tracks (stepper),
 * oddíl Geometry s tabulkou pravidel (From track, Sectors, Sector size,
 * Sector order + Map, Filler, koš; nad 5 pravidel s vlastním posuvníkem,
 * pokud se tělo vejde, jinak se posouvá celé tělo), "+ Add rule", souhrn disku vedlejší
 * barvou, oddíl File (Format, Filename + ".dsk", Directory s Browse...);
 * u Quick Disku místo nich řádky Image format (QDF / MZQ), Contents
 * (Formatted / Blank), File size (jen informace, panel_create_qd_file_size()),
 * u Blank věta panel_create_qd_blank_note() a oddíl File s Filename + přípona
 * formátu (panel_create_extension()) a Directory. Patička Close / Create s chybou vytvoření. Esc = Close (jen bez aktivního
 * pole a otevřené rolety), Enter = Create jen mimo textová pole.
 *
 * Každá změna pravidla i Tracks volá logiku z panel_create.c (K09: první
 * změna přepne preset na Custom; výjimkou je Sides u CP/M SD a HD). Modály vrstvy dialogů nad oknem:
 * Custom Sector Map (#42, formulář s tabulkou ID sektorů) a "File already
 * exists" (#43, destruktivní potvrzení přepisu). Výběr adresáře přes IGFD.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_dialogs_imgui.h"
#include "file_places_imgui.h"
#include "libs/uikit/IconsLucide.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_window.h"

#include <cfloat>
#include <cstdio>
#include <cstring>

#include "dialogs_imgui.h"

extern "C" {
#include "panels/panel_create.h"
#include "app_frame.h"
#include "i18n.h"
#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
}


/* ====================================================================
 *  Statické popisky a stav
 * ==================================================================== */

/** @brief Popisky velikostí sektorů (index = sector_size_idx); nepřekládají se. */
static const char *s_ssize_names[] = { "128 B", "256 B", "512 B", "1024 B" };

/** @brief Velikost sektoru v bajtech podle sector_size_idx (řádek Geometry souhrnu). */
static const int s_ssize_bytes[] = { 128, 256, 512, 1024 };

/** @brief Klíč pro IGFD directory chooser dialog. */
static const char *CREATE_DIR_DIALOG_KEY = "CreateDirDlg";

/** @brief Výška řádku tabulky pravidel v logických px (prvek 28 + 2 x 4, spec d2-create). */
#define CREATE_RULE_ROW_H 36.0f

/** @brief Šířka rozbalovacího pole presetu v logických px (spec d2-create, nejméně podle nejdelšího jména). */
#define CREATE_PRESET_W 280.0f

/** @brief Šířka segmentového přepínače Sides v logických px (spec d2-create). */
#define CREATE_SIDES_W 120.0f

/** @brief Šířka textového pole Filename v logických px (spec d2-create). */
#define CREATE_FILENAME_W 280.0f

/** @brief Indexy popisků řádků formuláře (pole labels v panel_create_render()). */
enum {
    CREATE_LBL_MEDIUM = 0,  /**< Medium (Floppy disk / Quick Disk). */
    CREATE_LBL_PRESET,      /**< Preset (disketa). */
    CREATE_LBL_SIDES,       /**< Sides (disketa). */
    CREATE_LBL_TRACKS,      /**< Tracks (disketa). */
    CREATE_LBL_FILENAME,    /**< Filename (obě média). */
    CREATE_LBL_DIRECTORY,   /**< Directory (obě média). */
    CREATE_LBL_QD_FORMAT,   /**< Image format QDF / MZQ (Quick Disk). */
    CREATE_LBL_QD_CONTENT,  /**< Contents Formatted / Blank (Quick Disk). */
    CREATE_LBL_QD_SIZE,     /**< File size, jen informace (Quick Disk). */
    CREATE_LBL_COUNT        /**< Počet popisků. */
};

/** @brief Nejvíc řádků sloupce v tabulce modálu Custom Sector Map; další sektory jdou do dalšího sloupce. */
#define CREATE_MAP_ROWS_PER_GROUP 10

/** @brief ImGui jméno okna Create (část od "###"; stačí pro FindWindowByName a pracovní plochu). */
static const char *CREATE_WINDOW_NAME = "###create_new_disk";

/** @brief Okno bylo otevřené v minulém snímku (detekce otevření kvůli poloze a ustálení). */
static bool s_was_open = false;

/**
 * @brief Výška obsahu okna pod tělem formuláře (mezera za tělem a patička) z minulého snímku v px.
 *
 * Strop výšky těla se počítá z ní (panel_create_body_max_h()), aby patička
 * zůstala vidět i ve stropem omezeném okně. Měří se od dolní hrany těla
 * po dolní hranu posledního prvku patičky (bez koncové mezery prvků).
 * 0 = ještě nezměřeno (okno je pak skryté, viz st_PANEL_CREATE_SETTLE).
 */
static float s_tail_h = 0.0f;

/** @brief Výška obsahu těla formuláře bez tabulky pravidel z minulého snímku v px (panel_create_rules_capped()). */
static float s_rest_h = 0.0f;

/**
 * @brief Potřebná výška okna z minulého snímku v px; 0 = neznámá.
 *
 * Výška okna s tabulkou zkrácenou na PANEL_CREATE_RULES_VISIBLE_ROWS řádků
 * (záhlaví okna + tělo bez tabulky + zkrácená tabulka + patička + okraj);
 * podle ní se volí horní hrana (panel_create_window_top()), takže hrana
 * nezávisí na počtu pravidel presetu.
 */
static float s_need_h = 0.0f;


/**
 * @brief Rozteč řádků tabulky pravidel v px (prvek + svislý okraj buňky, stejně jako ui_table_begin_ex()).
 *
 * Záhlaví tabulky (ui_table_headers(), prvek UI_CONTROL_H) má stejnou rozteč.
 *
 * @return Rozteč v px při aktuálním měřítku UI.
 */
static float rules_row_pitch ( void )
{
    const float ctrl_h = ui_px ( UI_CONTROL_H );
    float cell_pad_y = floorf ( ( ui_px ( CREATE_RULE_ROW_H ) - ctrl_h ) * 0.5f );
    if ( cell_pad_y < 0.0f ) cell_pad_y = 0.0f;
    return ctrl_h + 2.0f * cell_pad_y;
}


/**
 * @brief Výška tabulky pravidel zkrácené na záhlaví a PANEL_CREATE_RULES_VISIBLE_ROWS řádků v px.
 *
 * Rovná se výšce tabulky s právě PANEL_CREATE_RULES_VISIBLE_ROWS pravidly
 * (posudek D2: záhlaví + 5 řádků = 6 x 36 = 216 px při 1,0).
 *
 * @return Výška v px při aktuálním měřítku UI.
 */
static float rules_capped_h ( void )
{
    return ( 1 + PANEL_CREATE_RULES_VISIBLE_ROWS ) * rules_row_pitch ();
}


/**
 * @brief Přeložené popisky pořadí sektorů (index = order_idx).
 *
 * @param names Výstup: 4 přeložené texty (platí do změny jazyka).
 */
static void order_names ( const char *names[4] )
{
    names[0] = _ ( "Custom" );
    names[1] = _ ( "Normal" );
    names[2] = _ ( "LEC" );
    names[3] = _ ( "LEC HD" );
}


/* ====================================================================
 *  Modál Custom Sector Map (#42)
 * ==================================================================== */

/**
 * @brief Modál Custom Sector Map: tabulka ID sektorů pravidla data->map_rule_idx.
 *
 * Formulářový modál vrstvy dialogů (buňka D, `mzdisk_dlg_form_begin()`):
 * tabulka po nejvýš CREATE_MAP_ROWS_PER_GROUP řádcích ve sloupci, dvojice
 * sloupců "Sector" (pořadí na stopě, od 1) a "ID" (`ui_hexdec_field()`,
 * hex a desítkově, 0 až 255). Úpravy jdou do data->map_edit; OK je
 * zapíše do pravidla (panel_create_apply_map(): pořadí Custom, preset
 * Custom), Cancel a Esc je zahodí.
 *
 * @param data Datový model Create okna; řídí ho data->map_open.
 * @pre Uvnitř okna Create New Disk (modál stojí nad ním), UI vlákno.
 */
static void render_sector_map_modal ( st_PANEL_CREATE_DATA *data )
{
    /* pravidlo mezitím zaniklo (nemělo by: modál blokuje okno pod sebou) = zavřít bez výsledku */
    if ( data->map_rule_idx < 0 || data->map_rule_idx >= data->count_rules ) data->map_open = false;

    int sectors = ( data->map_rule_idx >= 0 && data->map_rule_idx < data->count_rules )
                  ? data->rules[data->map_rule_idx].sectors : 0;
    if ( sectors < 0 ) sectors = 0;
    if ( sectors > DSK_MAX_SECTORS ) sectors = DSK_MAX_SECTORS;
    const int groups = ( sectors + CREATE_MAP_ROWS_PER_GROUP - 1 ) / CREATE_MAP_ROWS_PER_GROUP;
    const int rows = ( groups > 1 ) ? CREATE_MAP_ROWS_PER_GROUP : sectors;

    /* šířka tabulky: každá skupina = sloupec pořadí + dvojice polí ID, s okraji buněk */
    const float cell_pad = ui_px ( UI_TABLE_CELL_PAD_X ) * 2.0f;
    float num_w = ImGui::CalcTextSize ( _ ( "Sector" ) ).x;
    {
        UiMonoFontScope mono;
        const float digits_w = ImGui::CalcTextSize ( "29" ).x;
        if ( digits_w > num_w ) num_w = digits_w;
    }
    float id_w = ui_hexdec_field_width ( 255 );
    const float id_hdr_w = ImGui::CalcTextSize ( _ ( "ID" ) ).x;
    if ( id_hdr_w > id_w ) id_w = id_hdr_w;
    const float table_w = ( groups > 0 ? groups : 1 ) * ( num_w + id_w + 2.0f * cell_pad ) + ui_px ( 2.0f );

    if ( !mzdisk_dlg_form_begin ( "create_sector_map", &data->map_open, _ ( "Custom Sector Map" ), NULL, 0,
                                  table_w ) ) {
        return;
    }

    ui_form_row_wide ();
    if ( groups > 0 && ui_table_begin_ex ( "##create_map_table", groups * 2, UI_TABLE_ROW_DENSE_H ) ) {
        for ( int g = 0; g < groups; g++ ) {
            ImGui::TableSetupColumn ( _ ( "Sector" ), ImGuiTableColumnFlags_WidthFixed, num_w );
            ImGui::TableSetupColumn ( _ ( "ID" ), ImGuiTableColumnFlags_WidthFixed, id_w );
        }
        ui_table_headers ();
        for ( int row = 0; row < rows; row++ ) {
            ui_table_row ();
            for ( int g = 0; g < groups; g++ ) {
                const int i = g * CREATE_MAP_ROWS_PER_GROUP + row;
                if ( i >= sectors ) break;
                char num[8];
                snprintf ( num, sizeof ( num ), "%d", i + 1 );
                ImGui::TableSetColumnIndex ( g * 2 );
                ui_table_text ( num, true, true );
                ImGui::TableSetColumnIndex ( g * 2 + 1 );
                ImGui::PushID ( i );
                unsigned int v = data->map_edit[i];
                if ( ui_hexdec_field ( "##sm_id", &v, 255 ) ) data->map_edit[i] = (uint8_t) v;
                ImGui::PopID ();
            }
        }
        ui_table_end ();
    }

    const int res = mzdisk_dlg_form_end ( NULL, NULL, true, false );
    if ( res == 1 ) panel_create_apply_map ( data );
}


/* ====================================================================
 *  Disk Summary
 * ==================================================================== */

/**
 * @brief Dva řádky souhrnu disku vedlejší barvou pod tabulkou pravidel.
 *
 * Řádek 1: jméno presetu (u Custom `_("Custom")`), stopy na stranu
 * x strany a velikost v KB zaokrouhlená mzdisk_frame_size_kb() (stejně
 * jako karta disku a panel Info, K19). Řádek 2: u jednoho pravidla
 * geometrie sektorů stopy, jinak "Mixed (N rules)".
 *
 * @param data Datový model Create okna.
 * @pre Uvnitř formuláře okna Create (řádek přes celou šířku).
 */
static void render_disk_summary ( const st_PANEL_CREATE_DATA *data )
{
    const st_PANEL_CREATE_PREDEF *presets = panel_create_get_presets ();
    const char *preset_name = ( data->preset_idx != PANEL_CREATE_PRESET_CUSTOM )
                              ? _ ( presets[data->preset_idx].name ) : _ ( "Custom" );
    const int tracks_per_side = ( data->sides > 0 ) ? data->tracks / data->sides : data->tracks;
    const unsigned total_kb = (unsigned) mzdisk_frame_size_kb ( panel_create_total_bytes ( data ) );

    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
    ui_form_row_wide ();
    ImGui::Text ( "%s: %s | %dx%d %s | %u KB",
                  _ ( "Disk Summary" ), preset_name,
                  tracks_per_side, data->sides,
                  _ ( "tracks" ), total_kb );

    if ( data->count_rules == 1 ) {
        const int sec = data->rules[0].sectors;
        const int ss_idx = data->rules[0].sector_size_idx;
        const int ssz = ( ss_idx >= 0 && ss_idx <= 3 ) ? s_ssize_bytes[ss_idx] : 0;
        ImGui::Text ( "%s: %d %s x %d B = %d B/%s",
                      _ ( "Geometry" ), sec, _ ( "sectors" ),
                      ssz, sec * ssz, _ ( "track" ) );
    } else {
        ImGui::Text ( "%s: %s (%d %s)",
                      _ ( "Geometry" ), _ ( "Mixed" ),
                      data->count_rules, _ ( "rules" ) );
    }
    ImGui::PopStyleColor ();
}


/* ====================================================================
 *  Tabulka pravidel geometrie
 * ==================================================================== */

/**
 * @brief Tabulka pravidel geometrie (oddíl Geometry) a tlačítko "+ Add rule".
 *
 * Šest sloupců `ui_table_begin_ex(..., 6, CREATE_RULE_ROW_H)` se záhlavím
 * `ui_table_headers()` (K18); každé záhlaví leží 1:1 nad svým prvkem (K01).
 * Sloupec Filler je roztažený na zbytek šířky, koš je v posledním sloupci.
 * Se stropem (@p capped, panel_create_rules_capped()) leží tabulka ve
 * vnořeném okně pevné výšky rules_capped_h() a řádky nad
 * PANEL_CREATE_RULES_VISIBLE_ROWS se posouvají vlastním posuvníkem
 * (záhlaví se posouvá s nimi: ui_table_begin_ex() nemá zamrzlé záhlaví
 * a uikit se v D2 nemění). Bez stropu leží tabulka přímo ve formuláři
 * v plné výšce (bez vnořeného okna, tedy i bez zpoždění automatické výšky
 * o snímek); když se nevejde, posouvá se celé tělo formuláře.
 * Všechna pole jsou povolená i u presetu (K09) kromě From track prvního
 * pravidla (vždy 0). Každá změna volá logiku z panel_create.c, která
 * preset přepne na Custom. Koš je zakázaný při jednom pravidle, "+ Add
 * rule" při PANEL_CREATE_MAX_RULES; odebrání se provede až po smyčce řádků.
 *
 * @param data   Datový model Create okna.
 * @param capped true = tabulka se stropem a vlastním posuvníkem; false = plná výška.
 * @return Výška bloku tabulky v px (vnořené okno, nebo tabulka bez koncové mezery prvků);
 *         0, když se tabulka nekreslila.
 * @pre Uvnitř formuláře okna Create.
 */
static float render_rules_table ( st_PANEL_CREATE_DATA *data, bool capped )
{
    const char *orders[4];
    order_names ( orders );

    /* šířky prvků v buňkách; sloupce se přizpůsobí delšímu z (záhlaví, prvek) */
    const float step_field_w = ui_stepper_field_width ( 0, DSK_MAX_TOTAL_TRACKS );
    const float ssize_w = ui_combo_fit_width ( s_ssize_names, 4 );
    const float order_w = ui_combo_fit_width ( orders, 4 );
    const float trash_w = ui_px ( UI_CONTROL_H );
    int remove_idx = -1;
    float block_h = 0.0f;

    ui_form_row_wide ();
    bool rules_child = true;
    if ( capped ) {
        rules_child = ImGui::BeginChild ( "##create_rules_scroll", ImVec2 ( 0.0f, rules_capped_h () ) );
    }
    if ( rules_child && ui_table_begin_ex ( "##create_rules", 6, CREATE_RULE_ROW_H ) ) {
        ImGui::TableSetupColumn ( _ ( "From track" ) );
        ImGui::TableSetupColumn ( _ ( "Sectors" ) );
        ImGui::TableSetupColumn ( _ ( "Sector size" ) );
        ImGui::TableSetupColumn ( _ ( "Sector order" ) );
        /* Filler vyplní zbytek šířky tabulky, koš tak leží u pravé hrany; posun kurzoru v roztaženém
         * sloupci by zvětšil jeho šířku podle obsahu a okno s automatickou velikostí by rostlo */
        ImGui::TableSetupColumn ( _ ( "Filler" ), ImGuiTableColumnFlags_WidthStretch );
        ImGui::TableSetupColumn ( "##remove" );
        ui_table_headers ();

        for ( int r = 0; r < data->count_rules; r++ ) {
            st_PANEL_CREATE_RULE *rule = &data->rules[r];
            ImGui::PushID ( r );
            ui_table_row ();

            /* From track: první pravidlo vždy 0 a zakázané */
            ImGui::TableSetColumnIndex ( 0 );
            {
                const bool first = ( r == 0 );
                if ( first ) rule->from_track = 0;
                int min_ft = first ? 0 : data->rules[r - 1].from_track + 1;
                int max_ft = first ? 0 : data->tracks - 1;
                if ( max_ft < min_ft ) max_ft = min_ft;
                if ( first ) ImGui::BeginDisabled ();
                int ft = rule->from_track;
                if ( ui_stepper_int_ex ( "##ft", &ft, min_ft, max_ft, 1, 0, step_field_w, NULL ) && !first ) {
                    rule->from_track = ft;
                    panel_create_mark_custom ( data );
                }
                if ( first ) ImGui::EndDisabled ();
            }

            /* Sectors */
            ImGui::TableSetColumnIndex ( 1 );
            {
                int sec = rule->sectors;
                if ( ui_stepper_int_ex ( "##sec", &sec, 1, DSK_MAX_SECTORS, 1, 0, step_field_w, NULL ) ) {
                    rule->sectors = sec;
                    panel_create_mark_custom ( data );
                }
            }

            /* Sector size */
            ImGui::TableSetColumnIndex ( 2 );
            {
                int ss = rule->sector_size_idx;
                ImGui::SetNextItemWidth ( ssize_w );
                if ( ui_combo ( "##ss", &ss, s_ssize_names, 4 ) ) {
                    rule->sector_size_idx = ss;
                    panel_create_mark_custom ( data );
                }
            }

            /* Sector order + Map */
            ImGui::TableSetColumnIndex ( 3 );
            {
                int ord = rule->order_idx;
                ImGui::SetNextItemWidth ( order_w );
                if ( ui_combo ( "##ord", &ord, orders, 4 ) ) {
                    panel_create_set_rule_order ( data, r, ord );
                }
                ImGui::SameLine ();
                if ( ui_button ( _L ( "Map" ), UI_BUTTON_DEFAULT ) ) {
                    panel_create_open_map ( data, r );
                }
            }

            /* Filler: dvě hex číslice bez "0x" (záhlaví říká, co pole je) */
            ImGui::TableSetColumnIndex ( 4 );
            {
                unsigned int fill = rule->filler;
                if ( ui_hex_field ( "##fill", &fill, 2 ) ) {
                    rule->filler = (uint8_t) ( fill & 0xFFu );
                    panel_create_mark_custom ( data );
                }
            }

            /* koš v posledním sloupci (u pravé hrany tabulky) */
            ImGui::TableSetColumnIndex ( 5 );
            {
                const bool can_remove = ( data->count_rules > 1 );
                if ( !can_remove ) ImGui::BeginDisabled ();
                if ( ui_button_icon ( "##remove_rule", ICON_LC_TRASH_2, UI_BUTTON_DEFAULT, trash_w ) ) {
                    remove_idx = r;
                }
                if ( !can_remove ) ImGui::EndDisabled ();
                ui_tooltip ( _ ( "Remove rule" ) );
            }

            ImGui::PopID ();
        }
        ui_table_end ();
        /* EndTable() hlásí vnější obdélník tabulky jako poslední prvek */
        if ( !capped ) block_h = ImGui::GetItemRectSize ().y;
    }
    if ( capped ) {
        ImGui::EndChild ();
        block_h = ImGui::GetItemRectSize ().y;
    }
    if ( remove_idx >= 0 ) panel_create_remove_rule ( data, remove_idx );

    ui_form_row_wide ();
    const bool can_add = ( data->count_rules < PANEL_CREATE_MAX_RULES );
    if ( !can_add ) ImGui::BeginDisabled ();
    if ( ui_button ( _L ( "+ Add rule" ), UI_BUTTON_DEFAULT ) ) panel_create_add_rule ( data );
    if ( !can_add ) ImGui::EndDisabled ();
    return block_h;
}


/* ====================================================================
 *  Quick Disk
 * ==================================================================== */

/**
 * @brief Řádky formuláře pro médium Quick Disk (Image format, Contents, File size, věta Blank).
 *
 * Image format je segmentový přepínač QDF / MZQ (jména formátů se
 * nepřekládají), Contents Formatted / Blank; File size je jen informace
 * o délce výsledného souboru (panel_create_qd_file_size(), R-I). U Blank
 * následuje vedlejší barvou věta panel_create_qd_blank_note().
 *
 * @param data   Datový model Create okna (qd_format, qd_blank).
 * @param labels Přeložené popisky řádků (indexy CREATE_LBL_*).
 * @pre Uvnitř formuláře okna Create.
 */
static void render_qd_rows ( st_PANEL_CREATE_DATA *data, const char *const *labels )
{
    ui_form_row ( labels[CREATE_LBL_QD_FORMAT] );
    {
        static const char *fmt_items[2] = { "QDF", "MZQ" };
        int idx = ( data->qd_format == QD_FORMAT_MZQ ) ? 1 : 0;
        ImGui::SetNextItemWidth ( ui_segmented_fit_width ( fmt_items, 2 ) );
        if ( ui_segmented ( "##qd_format", fmt_items, 2, &idx ) ) {
            data->qd_format = ( idx == 1 ) ? QD_FORMAT_MZQ : QD_FORMAT_QDF;
        }
    }

    ui_form_row ( labels[CREATE_LBL_QD_CONTENT] );
    {
        const char *items[2] = { _ ( "Formatted" ), _ ( "Blank" ) };
        int idx = data->qd_blank ? 1 : 0;
        ImGui::SetNextItemWidth ( ui_segmented_fit_width ( items, 2 ) );
        if ( ui_segmented ( "##qd_content", items, 2, &idx ) ) data->qd_blank = ( idx == 1 );
    }

    ui_form_row ( labels[CREATE_LBL_QD_SIZE] );
    {
        char size[48];
        snprintf ( size, sizeof ( size ), _ ( "%u bytes" ), (unsigned) panel_create_qd_file_size ( data ) );
        ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
        ImGui::AlignTextToFramePadding ();
        ImGui::TextUnformatted ( size );
        ImGui::PopStyleColor ();
    }

    const char *note = panel_create_qd_blank_note ( data );
    if ( note ) ui_form_hint_wide ( _ ( note ) );
}


/* ====================================================================
 *  Hlavní render funkce
 * ==================================================================== */

/**
 * @brief Spustí vytvoření disku a při úspěchu zapamatuje adresář v configu.
 *
 * @param data Datový model Create okna.
 * @param cfg  Konfigurace (last_create_dir).
 * @param check Kontrola cíle proti otevřeným oknům; NULL = bez kontroly.
 * @post Při existujícím souboru je data->confirm_overwrite == true (otevře modál #43).
 */
static void do_create ( st_PANEL_CREATE_DATA *data, st_MZDISK_CONFIG *cfg, panel_create_check_target_cb check )
{
    char path[sizeof ( data->created_filepath )];
    panel_create_target_path ( data, path, sizeof ( path ) );
    panel_create_execute ( data, check ? check ( path ) : MZDISK_TARGET_OK );
    if ( data->created ) {
        strncpy ( cfg->last_create_dir, data->directory, sizeof ( cfg->last_create_dir ) - 1 );
        cfg->last_create_dir[sizeof ( cfg->last_create_dir ) - 1] = '\0';
    }
}


/**
 * @brief Modál "File already exists" (#43): destruktivní potvrzení přepisu existujícího souboru (DSK, QDF, MZQ).
 *
 * Buňka A vrstvy dialogů: řádek File s plnou cestou (neproporcionálně),
 * červené Overwrite bez Enteru, Cancel s výchozím fokusem. Overwrite
 * zavolá panel_create_execute() znovu s potvrzeným přepisem.
 *
 * @param data Datový model; řídí ho data->confirm_overwrite.
 * @param cfg  Konfigurace (last_create_dir po úspěchu).
 * @param check Kontrola cíle; po potvrzení se ověřuje znovu, těsně před zápisem.
 * @pre Uvnitř okna Create New Disk, UI vlákno.
 */
static void render_overwrite_modal ( st_PANEL_CREATE_DATA *data, st_MZDISK_CONFIG *cfg,
                                     panel_create_check_target_cb check )
{
    const st_MZDISK_DLG_ROW rows[1] = { { _ ( "File" ), data->created_filepath, true } };
    st_MZDISK_DLG_CONFIRM c = {};
    c.title = _ ( "File already exists" );
    c.rows = rows;
    c.row_count = 1;
    c.confirm_label = _L ( "Overwrite" );
    c.destructive = true;
    if ( mzdisk_dlg_confirm ( "create_overwrite", &data->confirm_overwrite, &c ) == 1 ) {
        /* execute bez dotazu: přepis je potvrzený */
        data->confirm_overwrite = true;
        do_create ( data, cfg, check );
    }
}


void panel_create_render ( st_PANEL_CREATE_DATA *data, st_MZDISK_CONFIG *cfg, panel_create_check_target_cb check )
{
    if ( !data || !data->is_open ) {
        s_was_open = false;
        return;
    }
    if ( !s_was_open ) {
        /* právě otevřené: okno je skryté a poloha vnucená, dokud se automatická velikost neustálí */
        s_was_open = true;
        panel_create_settle_reset ( &data->settle );
        s_tail_h = 0.0f;
        s_rest_h = 0.0f;
        s_need_h = 0.0f;
    }
    /* okno se v tomto snímku kreslí viditelně (ustálení se rozhodlo na konci minulého snímku) */
    const bool shown = data->settle.settled;

    const st_PANEL_CREATE_PREDEF *presets = panel_create_get_presets ();
    const char *labels[CREATE_LBL_COUNT] = { _ ( "Medium" ),   _ ( "Preset" ),       _ ( "Sides" ),
                                             _ ( "Tracks" ),   _ ( "Filename" ),     _ ( "Directory" ),
                                             _ ( "Image format" ), _ ( "Contents" ), _ ( "File size" ) };
    const bool qd = ( data->medium == PANEL_CREATE_MEDIUM_QD );

    st_UI_WINDOW_SPEC spec = {};
    spec.title = _ ( "Create New Disk" );
    spec.id = "create_new_disk";
    spec.flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse;
    spec.place = UI_WINDOW_PLACE_NONE;
    spec.kind = UI_WINDOW_KIND_FORM;
    spec.self_sized = true;

    /* poloha a strop výšky v okně session (nebo ##MainWindow), ze kterého se okno kreslí: dolní mez je
     * horní hrana stavového řádku, horní hrana na 12 % výšky, výš (nejvýš pod lištu), když se okno
     * s tabulkou o PANEL_CREATE_RULES_VISIBLE_ROWS řádcích (s_need_h) pod 12 % nevejde; strop výšky
     * je zbytek do dolní meze, nejvýš pracovní plocha monitoru; větší obsah posouvá tělo formuláře,
     * patička zůstává vidět */
    float max_h = 0.0f;
    {
        const ImGuiWindow *host = ImGui::GetCurrentWindow ()->RootWindow;
        const float bottom = host->Size.y - ui_statusline_height ();
        const float min_top = host->DecoOuterSizeY1 + ui_px ( MZDISK_FRAME_TOOLBAR_H );
        const float top = panel_create_window_top ( host->Size.y, PANEL_CREATE_TOP_FRAC, min_top, bottom, s_need_h );
        /* vnucená poloha jen do prvního viditelného snímku; pak okno smí uživatel přesunout */
        if ( !shown || data->settle.visible_frames == 0 ) {
            ImGui::SetNextWindowPos ( ImVec2 ( host->Pos.x + host->Size.x * 0.5f, host->Pos.y + top ), ImGuiCond_Always,
                                      ImVec2 ( 0.5f, 0.0f ) );
        }

        const ImVec2 work = ui_window_work_area ( CREATE_WINDOW_NAME );
        max_h = bottom - top;
        if ( work.y > 0.0f && max_h > work.y ) max_h = work.y;
        float min_w = ui_px ( UI_FORM_WINDOW_MAX_W );
        if ( work.x > 0.0f && min_w > work.x ) min_w = work.x;
        if ( max_h < ui_px ( UI_CONTROL_H ) * 8.0f ) max_h = ui_px ( UI_CONTROL_H ) * 8.0f;
        ImGui::SetNextWindowSizeConstraints ( ImVec2 ( min_w, 0.0f ),
                                              ImVec2 ( work.x > 0.0f ? work.x : FLT_MAX, max_h ) );
    }

    /* jako Raw I/O: nad samostatným oknem disku musí mít vlastní okno systému */
    mzdisk_dlg_window_class ();
    bool open = data->is_open;
    bool browse = false;
    if ( ui_window_begin ( &spec, &open ) ) {
        ImGuiWindow *win = ImGui::GetCurrentWindow ();
        /* do ustálení okno v tomto snímku nevykreslit, ale rozvržení spočítat (ImGui::Render() kreslí
         * jen okna Active && !Hidden, vnořená okna jen přes kořen; stejně skrývá ImGui okno v
         * SetWindowHiddenAndSkipItemsForCurrentFrame(), tady bez vynechání prvků). Skryté okno
         * nedostane najetí myší (FindHoveredWindow přeskakuje Hidden z minulého snímku).
         * HiddenFramesCannotSkipItems před Begin() by neskryl první snímek ještě neexistujícího okna.
         * Interní stav ImGui: při upgradu ImGui obojí znovu ověřit. */
        if ( !shown ) win->Hidden = true;

        /* Esc se posuzuje před prvky (aktivní pole a otevřená roleta ho vyřizují samy); skryté okno
         * klávesy nebere */
        if ( shown && ui_window_escape_pressed () ) open = false;

        /* sloupec prvků: rozbalovací pole presetu podle nejdelšího jména */
        const char *preset_names[PANEL_CREATE_PRESET_COUNT];
        for ( int i = 0; i < PANEL_CREATE_PRESET_COUNT; i++ ) preset_names[i] = _ ( presets[i].name );
        float preset_w = ui_combo_fit_width ( preset_names, PANEL_CREATE_PRESET_COUNT );
        if ( preset_w < ui_px ( CREATE_PRESET_W ) ) preset_w = ui_px ( CREATE_PRESET_W );

        /* tělo formuláře ve vnořeném okně s automatickou výškou; strop = strop okna bez záhlaví,
         * dolního okraje a obsahu pod tělem (z minulého snímku), takže se při nedostatku místa posouvá
         * jen tělo; tabulka pravidel má vlastní strop jen tehdy, když se tělo se zkrácenou tabulkou vejde */
        const float body_top = ImGui::GetCursorScreenPos ().y;
        const float head_h = body_top - win->Pos.y;
        const float body_max_h = panel_create_body_max_h ( max_h, head_h, s_tail_h, win->WindowPadding.y,
                                                            ui_px ( UI_CONTROL_H ) * 2.0f );
        const bool capped = !qd && panel_create_rules_capped ( data->count_rules, s_rest_h, rules_capped_h (), body_max_h );
        float body_content_h = 0.0f;
        float rules_h = 0.0f;
        ImGui::SetNextWindowSizeConstraints ( ImVec2 ( 0.0f, 0.0f ), ImVec2 ( FLT_MAX, body_max_h ) );
        const bool body = ImGui::BeginChild ( "##create_body", ImVec2 ( 0.0f, 0.0f ), ImGuiChildFlags_AutoResizeY );
        if ( body && ui_form_begin ( "create_form", labels, CREATE_LBL_COUNT ) ) {
            /* Medium: disketa (DSK) nebo Quick Disk (QDF, MZQ) */
            ui_form_row ( labels[CREATE_LBL_MEDIUM] );
            {
                const char *medium_items[2] = { _ ( "Floppy disk" ), _ ( "Quick Disk" ) };
                int medium = data->medium;
                ImGui::SetNextItemWidth ( ui_segmented_fit_width ( medium_items, 2 ) );
                if ( ui_segmented ( "##medium", medium_items, 2, &medium ) ) panel_create_set_medium ( data, medium );
            }

            if ( qd ) {
                render_qd_rows ( data, labels );
                ui_form_section ( _ ( "File" ) );
            } else {
                /* Preset */
                ui_form_row ( labels[CREATE_LBL_PRESET] );
                ImGui::SetNextItemWidth ( preset_w );
                int preset = data->preset_idx;
                if ( ui_combo ( "##preset", &preset, preset_names, PANEL_CREATE_PRESET_COUNT ) ) {
                    panel_create_load_preset ( data, preset );
                }

                /* Sides: CP/M SD a HD preset drží, jinak Custom (panel_create_set_sides) */
                ui_form_row ( labels[CREATE_LBL_SIDES] );
                {
                    static const char *sides_items[2] = { "1", "2" };
                    int sides_idx = data->sides - 1;
                    ImGui::SetNextItemWidth ( ui_px ( CREATE_SIDES_W ) );
                    if ( ui_segmented ( "##sides", sides_items, 2, &sides_idx ) ) {
                        panel_create_set_sides ( data, sides_idx + 1 );
                    }
                }

                /* Tracks: krok 2 při dvou stranách, rychlý krok (Ctrl) 10; preset zůstane (panel_create_set_tracks) */
                ui_form_row ( labels[CREATE_LBL_TRACKS] );
                {
                    int tracks = data->tracks;
                    if ( ui_stepper_int_ex ( "##tracks", &tracks, 1, DSK_MAX_TOTAL_TRACKS, ( data->sides == 2 ) ? 2 : 1,
                                             10, ui_stepper_field_width ( 0, 9999999 ), NULL ) ) {
                        panel_create_set_tracks ( data, tracks );
                    }
                }

                ui_form_section ( _ ( "Geometry" ) );
                rules_h = render_rules_table ( data, capped );
                render_disk_summary ( data );

                ui_form_section ( _ ( "File" ) );

                /* Format: jen u formátovatelného presetu */
                ui_form_row_nolabel ();
                {
                    const bool formattable = presets[data->preset_idx].formattable;
                    if ( !formattable ) data->format_filesystem = false;
                    if ( !formattable ) ImGui::BeginDisabled ();
                    ui_checkbox ( _L ( "Format filesystem (initialize directory structures)" ), &data->format_filesystem );
                    if ( !formattable ) ImGui::EndDisabled ();
                }
            }

            /* Filename + přípona podle média a formátu (".dsk", ".qdf", ".mzq") */
            ui_form_row ( labels[CREATE_LBL_FILENAME] );
            ImGui::SetNextItemWidth ( ui_px ( CREATE_FILENAME_W ) );
            {
                UiMonoFontScope mono;
                ImGui::InputText ( "##fname", data->filename, sizeof ( data->filename ) );
            }
            ImGui::SameLine ();
            {
                UiMonoFontScope mono;
                ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
                ImGui::AlignTextToFramePadding ();
                ImGui::TextUnformatted ( panel_create_extension ( data ) );
                ImGui::PopStyleColor ();
            }

            /* Directory + Browse... */
            ui_form_row ( labels[CREATE_LBL_DIRECTORY] );
            ui_path_field ( "##dir", data->directory, (int) sizeof ( data->directory ), NULL, &browse );

            ui_form_end ();
        }
        if ( body ) {
            /* přirozená výška obsahu těla v tomto snímku (bez stropu, bez zpoždění automatické výšky) */
            const ImGuiWindow *bw = ImGui::GetCurrentWindow ();
            body_content_h = bw->DC.CursorMaxPos.y - bw->DC.CursorStartPos.y;
        }
        ImGui::EndChild ();
        const float body_h = ImGui::GetItemRectSize ().y;

        const char *footer[2] = { _L ( "Close" ), _L ( "Create" ) };
        ui_dialog_footer_begin_error ( data->error_msg, footer, 2 );
        if ( ui_dialog_footer_button ( footer[0], UI_BUTTON_DEFAULT ) ) open = false;
        const bool can_create = ( data->filename[0] != '\0' ) && ( qd || ( ( data->tracks > 0 ) && ( data->count_rules > 0 ) ) );
        if ( !can_create ) ImGui::BeginDisabled ();
        /* Enter potvrdí Create jen mimo textová pole (Enter v poli jen dokončí zápis) a jen ve viditelném okně */
        const bool enter_ok = shown && !ImGui::GetIO ().WantTextInput;
        if ( ui_dialog_footer_button_ex ( footer[1], UI_BUTTON_PRIMARY, enter_ok ) ) do_create ( data, cfg, check );
        if ( !can_create ) ImGui::EndDisabled ();
        ui_dialog_footer_end ();

        /* míry pro strop těla, strop tabulky a umístění v příštím snímku; CursorMaxPos je dolní hrana
         * patičky bez koncové mezery prvků, stejně jako ji bere automatická výška okna */
        s_tail_h = win->DC.CursorMaxPos.y - ( body_top + body_h );
        s_rest_h = body_content_h - rules_h;
        s_need_h = ceilf ( head_h + s_rest_h + rules_capped_h () + s_tail_h + win->WindowPadding.y );
        panel_create_settle_update ( &data->settle, win->Size.y, body_h, s_need_h );

        /* modály vrstvy dialogů nad oknem Create; až nad viditelným (ustáleným) oknem, aby se
         * centrovaly nad jeho konečnou polohu a výšku (W1) */
        if ( shown ) {
            render_overwrite_modal ( data, cfg, check );
            render_sector_map_modal ( data );
        }
    } else {
        /* okno bez obsahu (ImGui ho vynechalo): nic k měření, ustálení jen nesmí uváznout */
        panel_create_settle_update ( &data->settle, 0.0f, 0.0f, s_need_h );
    }
    if ( browse ) {
        IGFD::FileDialogConfig igfd_cfg;
        igfd_cfg.path = data->directory;
        igfd_cfg.countSelectionMax = 1;
        igfd_cfg.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( CREATE_DIR_DIALOG_KEY, _ ( "Select Directory" ), nullptr, igfd_cfg );
    }

    /* výběr adresáře: kreslí se uvnitř okna New Disk, aby byl nad ním a patřil jeho oknu systému (bug 2026-12-17-016) */
    if ( mzdisk_file_dialog_display ( CREATE_DIR_DIALOG_KEY, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( data->directory, sizeof ( data->directory ), "%s", dir.c_str () );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }
    ui_window_end ();

    if ( !open ) data->is_open = false;
    if ( !data->is_open ) {
        s_was_open = false;
        /* modály okna zanikají s ním (Esc, Close, křížek) */
        data->map_open = false;
        data->confirm_overwrite = false;
    }
}
