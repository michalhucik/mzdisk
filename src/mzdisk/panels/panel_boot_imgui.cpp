/**
 * @file panel_boot_imgui.cpp
 * @brief ImGui render panelu Boot Sector podle konceptu D5: lišta akcí a karty se společným sloupcem hodnot.
 *
 * Rozvržení podle `devdocs/mzdisk/10-redesign/concepts/d5-boot.spec.md`:
 * - lišta (`ui_toolbar_*`, rozhodnutí 7): Get (download), Put (upload
 *   a chevron-down, nabídka Bottom..., Normal..., Over... s důvody zákazu),
 *   oddělovač, Rename (pencil), Set (sliders-horizontal), oddělovač, Clear
 *   (eraser, text a ikona UI_COL_RED_TEXT); rozvržení panel_boot_toolbar_plan():
 *   nejdřív Set, pak Rename, pak Get a Put jen ikony s bublinou, pak
 *   Rename, Set a Clear na druhý řádek (nic se neskrývá ani neořízne);
 * - pod lištou posuvná plocha `##boot_scroll` s kartami: vlevo IPLPRO HEADER
 *   a pod ní DINFO (FS FSMZ) nebo SYSTEM TRACKS (CP/M), vpravo BOTTOM
 *   BOOTSTRAP; pod PANEL_BOOT_NARROW_W (nebo když pravý sloupec klesne
 *   pod BOOT_RIGHT_MIN_W) karty pod sebou;
 * - sloupec hodnot je jeden pro všechny karty: nejdelší přeložený popisek
 *   z panel_boot_card_labels() + BOOT_LABEL_EXTRA; v kartách pod sebou
 *   v úzké ploše (okno 640 px) se sloupec posune doleva (nejméně
 *   BOOT_LABEL_MIN_W) a delší popisky se zalomí na další řádky (rozhodnutí
 *   D6, card_label());
 * - karta BOTTOM BOOTSTRAP je zakázaná s větou důvodu, když je zakázané
 *   Put > Bottom (K20): zaškrtávátko s obrysem UI_COL_BORDER, text, hodnoty
 *   a varování UI_COL_TEXT_DISABLED;
 * - bez dat jen prázdný stav "No boot sector data available." bez lišty.
 *
 * Operace jdou přes panel_boot_run_ex() (chyby do chybového modálu session,
 * zápis i neúspěšné operace ohlásí výsledek snímku `wrote`),
 * souborové dialogy IGFD mají klíče per session ("BootGetDlg-<id>",
 * "BootPutDlg-<id>"; druh Put nese userDatas dialogu). F2 otevře Rename
 * (panel_keys_allowed()), Delete nedělá nic (K22). Barvy jsou tokeny uikit
 * UI_COL_* (ruling N6), rozměry v logických px přes ui_px().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_dialogs_imgui.h"
#include "file_places_imgui.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
#include "fs_utf8.h"
#include "panels/panel_boot.h"
#include "panels/panel_dir.h"
#include "i18n.h"
}

#include "ui_helpers.h"
#include "dialogs_imgui.h"
#include "panels/panel_boot_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_map_imgui.h"
#include "panels/mzname_display_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Výška řádku karty (logické px, `ui_info_row` zadání). */
#define BOOT_ROW_H 24.0f

/** @brief Přídavek k nejdelšímu popisku: sloupec hodnot (logické px, zadání "Společný sloupec hodnot"). */
#define BOOT_LABEL_EXTRA 24.0f

/**
 * @brief Nejužší sloupec popisků v kartách pod sebou (logické px, včetně BOOT_LABEL_EXTRA).
 *
 * V úzké ploše (okno 640 px) se sloupec hodnot posune doleva, aby se karta
 * s nejužším combem kódování vešla do šířky plochy, a delší popisky se
 * zalomí (rozhodnutí D6 "Boot Sector v okně 640 px"). Pod tuto mez sloupec
 * neklesne; teprve užší plocha se pak posouvá i vodorovně. Hodnota ověřená
 * snímky 640 x 800 v 11 jazycích (popisky nejvýš na dva řádky).
 */
#define BOOT_LABEL_MIN_W 120.0f

/** @brief Šířka levého sloupce karet (logické px, zadání: 560 px). */
#define BOOT_LEFT_W 560.0f

/** @brief Nejmenší šířka pravého sloupce; užší pravý sloupec dá karty pod sebe (logické px, zadání: 320 px). */
#define BOOT_RIGHT_MIN_W 320.0f

/** @brief Šířka comba kódování jména (logické px, zadání: 220 px); v úzké ploše se zúží až na combo_min_width() (T5 F1). */
#define BOOT_COMBO_W 220.0f

/** @brief Zaoblení rohů karty (logické px, jako karty Info: 6 px). */
#define BOOT_CARD_ROUNDING 6.0f

/** @brief Mezera pod popiskem oddílu karty a mezi popiskem a linkou (logické px). */
#define BOOT_CAPTION_GAP 8.0f

/** @brief Mezera mezi hodnotou a doplňkem ("0xB000" "45056 B") (logické px). */
#define BOOT_EXTRA_GAP 12.0f

/** @brief Průměr tečky stavu hlavičky v řádku popisku (logické px, zadání: 8 px). */
#define BOOT_LED_D 8.0f

/** @brief Velikost ikony chevron-down v tlačítku Put (logické px). */
#define BOOT_CHEVRON 12.0f

/** @brief Mezera před chevron-down v tlačítku Put (logické px). */
#define BOOT_CHEVRON_GAP 6.0f

/** @brief Mezera mezi ikonou a popiskem tlačítka lišty (logické px; stejná jako tlačítka uikit). */
#define BOOT_BUTTON_ICON_GAP 8.0f

/** @brief Velikost bufferu textu hodnot a bublin. */
#define BOOT_TEXT_MAX 256


/** @brief Popisky pro combo výběru kódování Sharp MZ ASCII jmen (technické názvy, nepřekládají se). */
static const char *s_name_charset_labels[] = {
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
 * @brief Záznam rozvržení pro testy (panel_boot_imgui_test_layout()).
 *
 * Platí pro naposledy vykreslený snímek panelu: se dvěma okny ho přepíše
 * okno vykreslené jako poslední (jen pro testy, funkčně nevadí; final M8 D5).
 */
static st_PANEL_BOOT_TEST_LAYOUT s_test = { -1, false, 0, 1, 0.0f, 0.0f, 0, { -1.0f, -1.0f, -1.0f, -1.0f }, false, 0u, false,
                                             0.0f, 0.0f, 0 };


st_PANEL_BOOT_TEST_LAYOUT panel_boot_imgui_test_layout ( void )
{
    return s_test;
}


/**
 * @brief Klíče souborových dialogů IGFD jedné session (vzor st_FSMZ_DLG_KEYS).
 *
 * IGFD je singleton; klíč s id session drží dialog v okně, které ho otevřelo
 * (dvě okna s Boot Sector si dialogy nepřeberou). Platí po dobu jednoho
 * volání panel_boot_render().
 */
typedef struct st_BOOT_DLG_KEYS {
    char get[48];       /**< Get (export), "BootGetDlg-<id>". */
    char put[48];       /**< Put (Bottom, Normal, Over; druh v userDatas), "BootPutDlg-<id>". */
} st_BOOT_DLG_KEYS;


/**
 * @brief Naplní klíče souborových dialogů pro session.
 * @param k                Výstupní klíče.
 * @param owner_session_id Id session, která panel vlastní.
 */
static void boot_dlg_keys_init ( st_BOOT_DLG_KEYS *k, uint64_t owner_session_id )
{
    const unsigned long long id = (unsigned long long) owner_session_id;
    snprintf ( k->get, sizeof ( k->get ), "BootGetDlg-%llu", id );
    snprintf ( k->put, sizeof ( k->put ), "BootPutDlg-%llu", id );
}


/* ===================================================================
 *  Pomocné kreslení
 * =================================================================== */


/**
 * @brief Svislá mezera v logických px (při svislé mezeře prvků 0).
 * @param logical Výška v logických px.
 */
static void vgap ( float logical )
{
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( logical ) ) );
}


/**
 * @brief Svislá poloha textu aktuálního písma vystředěného v řádku výšky @p h.
 * @param row_y Horní hrana řádku (px obrazovky).
 * @param h     Výška řádku (px).
 * @return y textu (zaokrouhleno dolů).
 */
static float text_y ( float row_y, float h )
{
    return floorf ( row_y + ( h - ImGui::GetFontSize () ) * 0.5f );
}


/**
 * @brief Šířka textu neproporcionálním písmem uikit (aktuální velikost).
 * @param text Text.
 * @return Šířka v px.
 */
static float mono_w ( const char *text )
{
    UiMonoFontScope mono;
    return ImGui::CalcTextSize ( text ).x;
}


/**
 * @brief Bublina posledního prvku i zakázaného (ImGuiHoveredFlags_AllowWhenDisabled).
 * @param text Přeložený text; NULL nebo prázdný = nic.
 * @pre Hned po prvku, ke kterému bublina patří.
 */
static void boot_tip ( const char *text )
{
    if ( !text || !*text ) return;
    if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ui_tooltip_show ( text );
    }
}


/* ===================================================================
 *  Lišta
 * =================================================================== */


/**
 * @brief Šířka přídavku chevron-down v tlačítku Put (mezera + ikona).
 * @return Šířka v px.
 */
static float chevron_extra ( void )
{
    return ui_px ( BOOT_CHEVRON_GAP ) + ui_px ( BOOT_CHEVRON );
}


/**
 * @brief Tlačítko lišty s vlastní barvou textu a ikony a volitelnou šipkou chevron-down (Put, Clear).
 *
 * Vzhled jako ui_toolbar_button() (plocha UI_COL_RAISED, pod myší
 * UI_COL_BORDER, stisk UI_COL_PRESSED, okraj UI_COL_BORDER_CONTROL), jen
 * barva textu a ikony je @p text_col a za popiskem může být chevron-down.
 * Zkrácené tlačítko (jen ikona) má popisek jako první větu bubliny.
 *
 * @param id        ID prvku (stabilní, nepřekládaný).
 * @param label     Přeložený popisek.
 * @param icon      Ikona (ICON_LC_*).
 * @param fallback  Text místo ikony bez písma ikon.
 * @param text_col  Barva textu a ikony (token UI_COL_*).
 * @param chevron   Za popiskem (nebo ikonou) kreslit chevron-down.
 * @param icon_only Jen ikona (krok zkracování lišty).
 * @param enabled   false = zakázané (průhlednost stylu, bublina dál).
 * @param tip       Přeložená bublina (důvod zákazu nebo co tlačítko dělá); NULL = bez.
 * @return true = stisknuto (jen povolené).
 * @pre Mezi ui_toolbar_begin() a ui_toolbar_end().
 * @post Poslední položkou ImGui je tlačítko.
 */
static bool boot_tb_button ( const char *id, const char *label, const char *icon, const char *fallback, ImU32 text_col,
                             bool chevron, bool icon_only, bool enabled, const char *tip )
{
    ui_toolbar_item ();
    const float h = ui_px ( UI_CONTROL_H );
    const float is = ui_px ( UI_ICON_SIZE );
    const float cx = chevron ? chevron_extra () : 0.0f;
    const float lw = icon_only ? 0.0f : ceilf ( ImGui::CalcTextSize ( label ).x );
    /* stejná šířka jako měření lišty (ui_button_icon_fit_width()), aby zkracování sedělo */
    const float w = icon_only ? h + cx : ceilf ( ui_button_icon_fit_width ( label, icon ) ) + cx;

    ImGui::BeginDisabled ( !enabled );
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    const bool pressed = ImGui::InvisibleButton ( id, ImVec2 ( w, h ) );
    const bool hovered = ImGui::IsItemHovered ();
    const bool held = ImGui::IsItemActive ();
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const float r = ui_px ( UI_RADIUS_CONTROL );
    const ImVec2 b ( pos.x + w, pos.y + h );
    ImU32 fill = UI_COL_RAISED;
    if ( enabled && held ) fill = UI_COL_PRESSED;
    else if ( enabled && hovered ) fill = UI_COL_BORDER;
    dl->AddRectFilled ( pos, b, ui_col ( fill ), r );
    dl->AddRect ( pos, b, ui_col ( UI_COL_BORDER_CONTROL ), r, ui_border_px () );

    const ImU32 col = ui_col ( text_col );
    float x = icon_only ? floorf ( pos.x + ( h - is ) * 0.5f ) : floorf ( pos.x + ui_px ( UI_BUTTON_PAD_X ) );
    const float iy = floorf ( pos.y + ( h - is ) * 0.5f );
    if ( !ui_draw_icon ( dl, ImVec2 ( x, iy ), is, icon, col ) && fallback ) {
        dl->AddText ( ImVec2 ( x, text_y ( pos.y, h ) ), col, fallback );
    }
    x += is;
    if ( !icon_only ) {
        x += ui_px ( BOOT_BUTTON_ICON_GAP );
        dl->AddText ( ImVec2 ( x, text_y ( pos.y, h ) ), col, label );
        x += lw;
    }
    if ( chevron ) {
        const float cs = ui_px ( BOOT_CHEVRON );
        x += ui_px ( BOOT_CHEVRON_GAP );
        (void) ui_draw_icon ( dl, ImVec2 ( floorf ( x ), floorf ( pos.y + ( h - cs ) * 0.5f ) ), cs, ICON_LC_CHEVRON_DOWN,
                              col );
    }
    ImGui::EndDisabled ();

    if ( icon_only ) {
        char t[BOOT_TEXT_MAX];
        snprintf ( t, sizeof ( t ), "%s%s%s", label, ( tip && *tip ) ? "\n" : "", tip ? tip : "" );
        boot_tip ( t );
    } else {
        boot_tip ( tip );
    }
    return pressed && enabled;
}


/**
 * @brief Běžné tlačítko lišty (Get, Rename, Set): plné ui_toolbar_button(), zkrácené ui_toolbar_icon_button().
 *
 * @param label     msgid popisku (N_()).
 * @param icon      Ikona.
 * @param fallback  Text místo ikony bez písma ikon.
 * @param icon_only Jen ikona (popisek do bubliny).
 * @param reason    Důvod zákazu (msgid) nebo NULL.
 * @param what      Přeložená bublina povoleného tlačítka (co dělá); NULL = bez.
 * @return true = stisknuto a povolené.
 */
static bool boot_tb_plain ( const char *label, const char *icon, const char *fallback, bool icon_only, const char *reason,
                            const char *what )
{
    const bool enabled = ( reason == NULL );
    const char *tip = reason ? _ ( reason ) : what;
    if ( icon_only ) {
        char t[BOOT_TEXT_MAX];
        snprintf ( t, sizeof ( t ), "%s%s%s", _ ( label ), ( tip && *tip ) ? "\n" : "", tip ? tip : "" );
        return ui_toolbar_icon_button ( label, icon, fallback, enabled, t );
    }
    return ui_toolbar_button ( _L ( label ), icon, enabled, tip );
}


/**
 * @brief Otevře souborový dialog Put daného druhu (druh nese userDatas dialogu).
 * @param keys Klíče IGFD session.
 * @param cfg  Konfigurace (výchozí adresář Put).
 * @param op   PANEL_BOOT_OP_PUT_BOTTOM, _NORMAL nebo _OVER.
 */
static void open_put_dialog ( const st_BOOT_DLG_KEYS *keys, st_MZDISK_CONFIG *cfg, en_PANEL_BOOT_OP op )
{
    const char *title = ( op == PANEL_BOOT_OP_PUT_NORMAL ) ? _ ( "Import MZF as Normal Bootstrap" )
                      : ( op == PANEL_BOOT_OP_PUT_OVER )   ? _ ( "Import MZF as Over-FAREA Bootstrap" )
                                                           : _ ( "Import MZF as Bottom Bootstrap" );
    IGFD::FileDialogConfig fdcfg;
    fdcfg.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    fdcfg.countSelectionMax = 1;
    fdcfg.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    fdcfg.userDatas = (IGFDUserDatas) (intptr_t) op;
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put, title, ".mzf", fdcfg );
}


/**
 * @brief Nabídka Put: Bottom..., Normal..., Over... (zakázané položky s bublinou důvodu).
 * @param d    Model.
 * @param keys Klíče IGFD session.
 * @param cfg  Konfigurace.
 * @param busy Session má běžící úlohu.
 * @pre Po tlačítku Put (popup "##boot_put_menu" otevírá klik na něj).
 */
static void render_put_menu ( st_PANEL_BOOT_DATA *d, const st_BOOT_DLG_KEYS *keys, st_MZDISK_CONFIG *cfg, bool busy )
{
    if ( !ImGui::BeginPopup ( "##boot_put_menu" ) ) return;
    static const en_PANEL_BOOT_OP ops[3] = { PANEL_BOOT_OP_PUT_BOTTOM, PANEL_BOOT_OP_PUT_NORMAL, PANEL_BOOT_OP_PUT_OVER };
    static const char *const labels[3] = { N_ ( "Bottom..." ), N_ ( "Normal..." ), N_ ( "Over..." ) };
    static const char *const tips[3] = {
        N_ ( "Import MZF as Bottom Bootstrap" ), N_ ( "Import MZF as Normal Bootstrap" ),
        N_ ( "Import MZF as Over-FAREA Bootstrap" )
    };
    for ( int i = 0; i < 3; i++ ) {
        const char *reason = panel_boot_op_disabled_reason ( d, ops[i], busy );
        if ( ImGui::MenuItem ( _L ( labels[i] ), NULL, false, reason == NULL ) && !reason ) {
            open_put_dialog ( keys, cfg, ops[i] );
        }
        boot_tip ( reason ? _ ( reason ) : _ ( tips[i] ) );
    }
    ImGui::EndPopup ();
}


/**
 * @brief Zapíše do záznamu pro testy pravou hranu posledního prvku lišty.
 * @pre Hned po prvku lišty.
 */
static void tb_note_item ( void )
{
    const float x = ImGui::GetItemRectMax ().x;
    if ( x > s_test.toolbar_max_x ) s_test.toolbar_max_x = x;
    s_test.toolbar_items++;
}


/**
 * @brief Skupina Get a Put (Put s nabídkou Bottom, Normal, Over).
 * @param d     Model.
 * @param keys  Klíče IGFD session.
 * @param cfg   Konfigurace.
 * @param busy  Session má běžící úlohu.
 * @param icons Get a Put jen ikony (krok 3).
 * @pre Mezi ui_toolbar_begin() a ui_toolbar_end().
 */
static void tb_get_put ( st_PANEL_BOOT_DATA *d, const st_BOOT_DLG_KEYS *keys, st_MZDISK_CONFIG *cfg, bool busy,
                         bool icons )
{
    /* Get */
    if ( boot_tb_plain ( N_ ( "Get" ), ICON_LC_DOWNLOAD, "G", icons,
                         panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_GET, busy ),
                         _ ( "Export Bootstrap to MZF" ) ) ) {
        panel_boot_begin_get ( d );
        mzdisk_fs_safe_name ( d->ui.suggested_name, sizeof ( d->ui.suggested_name ) );
        IGFD::FileDialogConfig fdcfg;
        fdcfg.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );
        fdcfg.countSelectionMax = 1;
        fdcfg.fileName = d->ui.suggested_name;
        fdcfg.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_ConfirmOverwrite
                    | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get, _ ( "Export Bootstrap to MZF" ), ".mzf", fdcfg );
    }
    ui_test_mark ( "boot.get" );
    tb_note_item ();

    /* Put s nabídkou (povolené, když jde aspoň Bottom) */
    const char *reason = panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_PUT_BOTTOM, busy );
    if ( boot_tb_button ( "##boot_put", _ ( "Put" ), ICON_LC_UPLOAD, "P", UI_COL_TEXT, true, icons,
                          reason == NULL, reason ? _ ( reason ) : NULL ) ) {
        const ImVec2 a = ImGui::GetItemRectMin ();
        const ImVec2 b = ImGui::GetItemRectMax ();
        ImGui::SetNextWindowPos ( ImVec2 ( a.x, b.y + ui_px ( 4.0f ) ) );
        ImGui::OpenPopup ( "##boot_put_menu" );
    }
    ui_test_mark ( "boot.put" );
    tb_note_item ();
    render_put_menu ( d, keys, cfg, busy );
}


/**
 * @brief Skupina Rename, Set, oddělovač a Clear (Clear červený, nezkracuje se; jen tlačítkem a modálem #33, K22).
 * @param d           Model.
 * @param busy        Session má běžící úlohu.
 * @param icon_rename Rename jen ikona (krok 2).
 * @param icon_set    Set jen ikona (krok 1).
 * @pre Mezi ui_toolbar_begin() a ui_toolbar_end().
 */
static void tb_edit ( st_PANEL_BOOT_DATA *d, bool busy, bool icon_rename, bool icon_set )
{
    if ( boot_tb_plain ( N_ ( "Rename" ), ICON_LC_PENCIL, "R", icon_rename,
                         panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_RENAME, busy ), NULL ) ) {
        panel_boot_begin_rename ( d );
    }
    ui_test_mark ( "boot.rename" );
    tb_note_item ();
    if ( boot_tb_plain ( N_ ( "Set" ), ICON_LC_SLIDERS_HORIZONTAL, "S", icon_set,
                         panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_SET, busy ), NULL ) ) {
        panel_boot_begin_set ( d );
    }
    ui_test_mark ( "boot.set" );
    tb_note_item ();

    ui_toolbar_separator ();

    const char *reason = panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_CLEAR, busy );
    if ( boot_tb_button ( "##boot_clear", _ ( "Clear" ), ICON_LC_ERASER, "C", UI_COL_RED_TEXT, false, false,
                          reason == NULL, reason ? _ ( reason ) : NULL ) ) {
        d->ui.show_clear_confirm = true;
    }
    ui_test_mark ( "boot.clear" );
    tb_note_item ();
}


/**
 * @brief Lišta panelu: Get, Put s nabídkou, oddělovač, Rename, Set, oddělovač, Clear.
 *
 * Rozvržení dává panel_boot_toolbar_plan(): nevejde-li se lišta, zkrátí se
 * nejdřív Set, pak Rename, pak Get a Put na ikony s bublinou; nestačí-li
 * ani to, skupina Rename, Set a Clear přejde na druhý řádek (ruling úzké
 * lišty D5: žádný funkční prvek se neskrývá ani neořízne). Clear se nezkracuje.
 *
 * @param d    Model.
 * @param keys Klíče IGFD session.
 * @param cfg  Konfigurace.
 * @param busy Session má běžící úlohu.
 * @post Záznam pro testy popisuje lištu tohoto snímku (toolbar, level, rows, toolbar_max_x, content_right_x).
 */
static void render_toolbar ( st_PANEL_BOOT_DATA *d, const st_BOOT_DLG_KEYS *keys, st_MZDISK_CONFIG *cfg, bool busy )
{
    const float side = ui_px ( UI_CONTROL_H );
    const float gap = ui_px ( UI_ROW_GAP );
    const float sep = ui_border_px ();
    const float w_get = ui_button_icon_fit_width ( _L ( "Get" ), ICON_LC_DOWNLOAD );
    const float w_put = ui_button_icon_fit_width ( _L ( "Put" ), ICON_LC_UPLOAD ) + chevron_extra ();
    const float w_ren = ui_button_icon_fit_width ( _L ( "Rename" ), ICON_LC_PENCIL );
    const float w_set = ui_button_icon_fit_width ( _L ( "Set" ), ICON_LC_SLIDERS_HORIZONTAL );
    const float w_clr = ui_button_icon_fit_width ( _L ( "Clear" ), ICON_LC_ERASER );

    st_PANEL_BOOT_TB_WIDTHS w;
    w.get_put_w = w_get + gap + w_put;
    w.edit_w = w_ren + gap + w_set + gap + sep + gap + w_clr;
    w.join_w = gap + sep + gap;
    w.save_set = w_set - side;
    w.save_rename = w_ren - side;
    w.save_get_put = ( w_get - side ) + ( w_put - side - chevron_extra () );

    const float avail = ImGui::GetContentRegionAvail ().x;
    const st_PANEL_BOOT_TB_PLAN plan = panel_boot_toolbar_plan ( avail, &w );
    s_test.content_right_x = ImGui::GetCursorScreenPos ().x + avail;
    s_test.toolbar_max_x = 0.0f;
    s_test.toolbar_items = 0;

    ui_toolbar_begin ( "boot_tb" );
    tb_get_put ( d, keys, cfg, busy, plan.icons_get_put );
    if ( !plan.wrap ) {
        ui_toolbar_separator ();
        tb_edit ( d, busy, plan.icon_rename, plan.icon_set );
    }
    ui_toolbar_end ();

    /* druhý řádek: Rename, Set a Clear */
    if ( plan.wrap ) {
        vgap ( UI_ROW_GAP );
        ui_toolbar_begin ( "boot_tb_edit" );
        tb_edit ( d, busy, plan.icon_rename, plan.icon_set );
        ui_toolbar_end ();
    }

    s_test.toolbar = true;
    s_test.level = plan.level;
    s_test.rows = plan.wrap ? 2 : 1;
}


/* ===================================================================
 *  Karty
 * =================================================================== */


/**
 * @brief Otevře kartu: dětské okno šířky @p w s výškou podle obsahu, plocha UI_COL_CARD, okraj UI_COL_BORDER, odsazení 16 px.
 *
 * @param id ID dítěte (jméno okna pro testy, např. "##boot_card_iplpro").
 * @param w  Šířka v px.
 * @post Volající MUSÍ zavolat card_end(); uvnitř platí svislá mezera prvků 0.
 */
static void card_begin ( const char *id, float w )
{
    const float pad = ui_px ( UI_WINDOW_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, UI_COL_CARD );
    ImGui::PushStyleColor ( ImGuiCol_Border, UI_COL_BORDER );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( BOOT_CARD_ROUNDING ) );
    (void) ImGui::BeginChild ( id, ImVec2 ( w > 1.0f ? w : 1.0f, 0.0f ),
                               ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY
                               | ImGuiChildFlags_AlwaysUseWindowPadding,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
}


/** @brief Uzavře kartu otevřenou card_begin(). */
static void card_end ( void )
{
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
}


/**
 * @brief Popisek oddílu karty: verzálky (panel_map_draw_caption()), vedlejší doplněk ("block 0"), linka a vpravo stav.
 *
 * @param title      Přeložený popisek oddílu.
 * @param suffix     Přeložený doplněk 12 px vedlejší barvou za popiskem; NULL = bez.
 * @param status     Přeložený text stavu vpravo (12 px) s tečkou ui_led_draw(); NULL = bez.
 * @param led        Stav tečky (UI_STATUS_OK zelená, UI_STATUS_ERROR červená).
 * @param status_col Barva textu stavu (token UI_COL_*).
 * @post Kurzor je pod popiskem a mezerou BOOT_CAPTION_GAP; linka končí před stavem.
 */
static void card_caption ( const char *title, const char *suffix, const char *status, en_UI_STATUS led,
                           ImU32 status_col )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float gap = ui_px ( BOOT_CAPTION_GAP );
    float x = p.x + panel_map_draw_caption ( dl, p, title );

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float lh = ImGui::GetTextLineHeight ();
    if ( suffix && *suffix ) {
        x += gap;
        dl->AddText ( ImVec2 ( x, p.y ), ui_col ( UI_COL_TEXT_SECONDARY ), suffix );
        x += ImGui::CalcTextSize ( suffix ).x;
    }
    float line_end = p.x + w;
    if ( status && *status ) {
        const float sw = ImGui::CalcTextSize ( status ).x;
        const float ld = ui_px ( BOOT_LED_D );
        const float sx = floorf ( p.x + w - sw );
        const float lx = floorf ( sx - ui_px ( UI_ROW_GAP * 0.5f ) - ld );
        ui_led_draw ( dl, ImVec2 ( lx, floorf ( p.y + ( lh - ld ) * 0.5f ) ), ld, led );
        dl->AddText ( ImVec2 ( sx, p.y ), ui_col ( status_col ), status );
        line_end = lx - gap;
    }
    ImGui::PopFont ();

    const float lx = x + gap;
    const float ly = floorf ( p.y + lh * 0.5f );
    if ( lx < line_end ) dl->AddLine ( ImVec2 ( lx, ly ), ImVec2 ( line_end, ly ), ui_col ( UI_COL_BORDER ), ui_border_px () );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, lh ) );
    vgap ( BOOT_CAPTION_GAP );
}


/**
 * @brief Popisek řádku karty vedlejší barvou, zalomený do šířky sloupce popisků (rozhodnutí D6 "Boot Sector v okně 640 px").
 *
 * První řádek popisku stojí svisle vystředěný v řádku výšky @p row_h
 * (stejně jako jednořádkový popisek), každý další řádek o výšku písma níž;
 * řádek karty se o další řádky prodlouží, takže okraj pod posledním řádkem
 * je stejný jako u jednořádkového řádku. Hodnota řádku stojí u prvního
 * řádku popisku. Zalamuje se po slovech stejným algoritmem jako
 * ImGui::CalcTextSize() s šířkou zalomení (ImDrawList::AddText() s wrap_width),
 * takže změřený počet řádků odpovídá nakreslenému. Sdílí ho card_row()
 * i řádky Name a Name encoding karty IPLPRO (pre-flight D6 H3).
 *
 * @param label  Přeložený popisek; NULL = bez (vrátí @p row_h).
 * @param o      Levý horní roh řádku (px obrazovky).
 * @param row_h  Výška jednořádkového řádku (px).
 * @param wrap_w Šířka zalomení (px); <= 0 = bez zalomení (věty card_note()).
 * @return Výška řádku: @p row_h + (počet řádků popisku - 1) * výška písma.
 * @pre Uvnitř okna karty, písmo řádku je aktuální.
 * @post s_test.label_lines_max je nejméně počet řádků tohoto popisku.
 */
static float card_label ( const char *label, ImVec2 o, float row_h, float wrap_w )
{
    if ( !label ) return row_h;
    const float fs = ImGui::GetFontSize ();
    const float ww = ( wrap_w > 0.0f ) ? wrap_w : 0.0f;
    int lines = 1;
    if ( ww > 0.0f && fs > 0.0f ) {
        lines = (int) floorf ( ImGui::CalcTextSize ( label, NULL, false, ww ).y / fs + 0.5f );
        if ( lines < 1 ) lines = 1;
    }
    ImGui::GetWindowDrawList ()->AddText ( ImGui::GetFont (), fs, ImVec2 ( o.x, text_y ( o.y, row_h ) ),
                                           ui_col ( UI_COL_TEXT_SECONDARY ), label, NULL, ww );
    if ( lines > s_test.label_lines_max ) s_test.label_lines_max = lines;
    return row_h + (float) ( lines - 1 ) * fs;
}


/**
 * @brief Šířka zalomení popisku řádku karty: sloupec hodnot bez mezery BOOT_LABEL_EXTRA.
 * @param value_x Odsazení sloupce hodnot od levé hrany obsahu karty (px).
 * @return Šířka v px; <= 0 u řádku bez sloupce hodnot (card_note(), popisek se nezalamuje).
 */
static float label_wrap_w ( float value_x )
{
    return value_x - ui_px ( BOOT_LABEL_EXTRA );
}


/**
 * @brief Řádek karty BOOT_ROW_H: popisek (Inter, vedlejší), hodnota na @p value_x a doplněk vedlejší barvou.
 *
 * Popisek delší než sloupec popisků se zalomí (card_label()) a řádek se
 * o další řádky popisku prodlouží; hodnota a doplněk stojí u prvního řádku.
 *
 * @param label     Přeložený popisek; NULL = bez.
 * @param value     Hodnota; NULL = bez.
 * @param extra     Doplněk za hodnotou (JetBrains Mono, vedlejší barva); NULL = bez.
 * @param value_x   Odsazení hodnoty od levé hrany obsahu karty (px); 0 = věta bez sloupce hodnot (nezalamuje se).
 * @param mono      true = hodnota JetBrains Mono, false = Inter ("Normal", "Master (bootable)").
 * @param value_col Barva hodnoty a doplňku (UI_COL_TEXT, v zakázané kartě UI_COL_TEXT_DISABLED); doplněk
 *                  má UI_COL_TEXT_SECONDARY, pokud je hodnota UI_COL_TEXT.
 * @post Kurzor je pod řádkem (BOOT_ROW_H a další řádky popisku).
 */
static void card_row ( const char *label, const char *value, const char *extra, float value_x, bool mono, ImU32 value_col )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float h = card_label ( label, o, ui_px ( BOOT_ROW_H ), label_wrap_w ( value_x ) );
    const float y = text_y ( o.y, ui_px ( BOOT_ROW_H ) );
    float x = floorf ( o.x + value_x );
    if ( value ) {
        if ( mono ) {
            UiMonoFontScope m;
            dl->AddText ( ImVec2 ( x, y ), ui_col ( value_col ), value );
            x += ImGui::CalcTextSize ( value ).x;
        } else {
            dl->AddText ( ImVec2 ( x, y ), ui_col ( value_col ), value );
            x += ImGui::CalcTextSize ( value ).x;
        }
    }
    if ( extra ) {
        const ImU32 ec = ( value_col == UI_COL_TEXT ) ? UI_COL_TEXT_SECONDARY : value_col;
        UiMonoFontScope m;
        dl->AddText ( ImVec2 ( floorf ( x + ui_px ( BOOT_EXTRA_GAP ) ), y ), ui_col ( ec ), extra );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, h ) );
}


/**
 * @brief Jedna věta vedlejší barvou na řádku karty (nečitelný blok, "No bootstrap").
 * @param text Přeložený text.
 */
static void card_note ( const char *text )
{
    card_row ( text, NULL, NULL, 0.0f, false, UI_COL_TEXT );
}


/**
 * @brief Záznam sloupce hodnot karty pro testy (odsazení, se kterým karta kreslí řádky hodnot).
 * @param card    Karta.
 * @param value_x Odsazení sloupce hodnot od levé hrany obsahu karty (px).
 */
static void note_value_x ( en_PANEL_BOOT_TEST_CARD card, float value_x )
{
    s_test.value_dx[card] = value_x;
}


/**
 * @brief Nejmenší šířka comba kódování jména: nejdelší položka se vejde bez zkrácení (ui_combo_fit_width()).
 * @return Šířka v px, nejvýš ui_px ( BOOT_COMBO_W ).
 * @pre Uvnitř snímku ImGui (měří se současným písmem).
 */
static float combo_min_width ( void )
{
    const float fit = ceilf ( ui_combo_fit_width ( s_name_charset_labels, (int) IM_ARRAYSIZE ( s_name_charset_labels ) ) );
    const float full = ui_px ( BOOT_COMBO_W );
    return fit < full ? fit : full;
}


/**
 * @brief Karta IPLPRO HEADER: stav hlavičky v řádku popisku, deset řádků platné hlavičky, combo kódování jména.
 *
 * Nečitelný blok 0: věta "IPLPRO header not readable."; neplatná hlavička:
 * stav "Invalid IPLPRO header" a věta "No bootstrap".
 *
 * @param d       Model.
 * @param cfg     Konfigurace (kódování jména; změna se uloží).
 * @param value_x Společný sloupec hodnot (px).
 * @param w       Šířka karty (px).
 */
static void render_iplpro_card ( const st_PANEL_BOOT_DATA *d, st_MZDISK_CONFIG *cfg, float value_x, float w )
{
    card_begin ( "##boot_card_iplpro", w );
    const bool valid = d->has_iplpro && d->iplpro_valid;
    if ( !d->has_iplpro ) {
        card_caption ( _ ( "IPLPRO header" ), _ ( "block 0" ), NULL, UI_STATUS_IDLE, UI_COL_TEXT );
        card_note ( _ ( "IPLPRO header not readable." ) );
        card_end ();
        return;
    }
    card_caption ( _ ( "IPLPRO header" ), _ ( "block 0" ),
                   valid ? _ ( "Valid IPLPRO header" ) : _ ( "Invalid IPLPRO header" ),
                   valid ? UI_STATUS_OK : UI_STATUS_ERROR, valid ? UI_COL_GREEN_TEXT : UI_COL_RED_TEXT );
    if ( !valid ) {
        card_note ( _ ( "No bootstrap" ) );
        card_end ();
        return;
    }
    note_value_x ( PANEL_BOOT_TEST_CARD_IPLPRO, value_x );

    /* Name: kódování podle cfg (CG glyfy kreslí mzname_display_text()) */
    {
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float h = ui_px ( BOOT_ROW_H );
        const float iw = floorf ( ImGui::GetContentRegionAvail ().x );
        const float row_h = card_label ( _ ( "Name" ), o, h, label_wrap_w ( value_x ) );
        ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + value_x ), text_y ( o.y, h ) ) );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT ) );
        mzname_display_text ( d->mz_name, d->mz_name_len, cfg->boot_name_charset );
        ImGui::PopStyleColor ();
        ImGui::SetCursorScreenPos ( o );
        ImGui::Dummy ( ImVec2 ( iw > 1.0f ? iw : 1.0f, row_h ) );
    }

    /* Name encoding: combo 220 px, v užší kartě do zbytku řádku, nejméně combo_min_width() (T5 F1);
       řádek UI_CONTROL_H, se zalomeným popiskem delší o další řádky popisku (combo u prvního) */
    {
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float h = ui_px ( UI_CONTROL_H );
        const float row_extra = card_label ( _ ( "Name encoding" ), o, h, label_wrap_w ( value_x ) ) - h;
        ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + value_x ), o.y ) );
        /* kurzor už stojí ve sloupci hodnot: zbytek řádku je celé GetContentRegionAvail().x */
        float combo_w = floorf ( ImGui::GetContentRegionAvail ().x );
        if ( combo_w > ui_px ( BOOT_COMBO_W ) ) combo_w = ui_px ( BOOT_COMBO_W );
        const float combo_min = combo_min_width ();
        if ( combo_w < combo_min ) combo_w = combo_min;
        s_test.combo_w = combo_w;
        s_test.combo_room = floorf ( ImGui::GetContentRegionAvail ().x );
        ImGui::SetNextItemWidth ( combo_w );
        if ( ui_combo ( "##boot_name_charset", &cfg->boot_name_charset, s_name_charset_labels,
                        (int) IM_ARRAYSIZE ( s_name_charset_labels ) ) ) {
            mzdisk_config_save ( cfg );
        }
        /* další řádky zalomeného popisku pod combem (svislá mezera prvků karty je 0) */
        if ( row_extra > 0.0f ) ImGui::Dummy ( ImVec2 ( 0.0f, row_extra ) );
    }

    char v[BOOT_TEXT_MAX], e[BOOT_TEXT_MAX];
    snprintf ( v, sizeof ( v ), "0x%02X", d->ftype );
    card_row ( _ ( "File type" ), v, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "0x%04X", d->fsize );
    snprintf ( e, sizeof ( e ), _ ( "%u B" ), (unsigned) d->fsize );
    card_row ( _ ( "Size" ), v, e, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "0x%04X", d->fstrt );
    card_row ( _ ( "Start address" ), v, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "0x%04X", d->fexec );
    card_row ( _ ( "Exec address" ), v, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->block );
    card_row ( _ ( "Start block" ), v, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->block_count );
    card_row ( _ ( "Block count" ), v, NULL, value_x, true, UI_COL_TEXT );
    if ( d->block_count > 0 ) {
        snprintf ( v, sizeof ( v ), "%u - %u", (unsigned) d->block, (unsigned) d->block_end );
        card_row ( _ ( "Block range" ), v, NULL, value_x, true, UI_COL_TEXT );
    }
    card_row ( _ ( "Bootstrap type" ), d->boot_type_msgid ? _ ( d->boot_type_msgid ) : "", NULL, value_x, false,
               UI_COL_TEXT );
    card_end ();
}


/**
 * @brief Karta DINFO (FS FSMZ): uložená pole bloku 15 (Volume, File area start, Used blocks, Last block; K21).
 *
 * @param d       Model.
 * @param value_x Společný sloupec hodnot (px).
 * @param w       Šířka karty (px).
 */
static void render_dinfo_card ( const st_PANEL_BOOT_DATA *d, float value_x, float w )
{
    card_begin ( "##boot_card_dinfo", w );
    card_caption ( "DINFO", _ ( "block 15" ), NULL, UI_STATUS_IDLE, UI_COL_TEXT );
    if ( !d->has_dinfo ) {
        card_note ( _ ( "DINFO block not readable." ) );
        card_end ();
        return;
    }
    note_value_x ( PANEL_BOOT_TEST_CARD_DINFO, value_x );
    char v[BOOT_TEXT_MAX], e[BOOT_TEXT_MAX];
    snprintf ( e, sizeof ( e ), "(%u)", (unsigned) d->volume_number );
    card_row ( _ ( "Volume" ), d->volume_number == 0 ? _ ( "Master (bootable)" ) : _ ( "Slave" ), e, value_x, false,
               UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), _ ( "block %u" ), (unsigned) d->farea );
    snprintf ( e, sizeof ( e ), "(0x%02X)", (unsigned) d->farea );
    card_row ( _ ( "File area start" ), v, e, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->dinfo_used );
    card_row ( _ ( "Used blocks" ), v, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->dinfo_blocks );
    card_row ( _ ( "Last block" ), v, NULL, value_x, true, UI_COL_TEXT );
    card_end ();
}


/**
 * @brief Karta SYSTEM TRACKS (CP/M): rezervované stopy s CCP + BDOS + BIOS.
 *
 * @param d       Model (has_system_tracks).
 * @param value_x Společný sloupec hodnot (px).
 * @param w       Šířka karty (px).
 */
static void render_systracks_card ( const st_PANEL_BOOT_DATA *d, float value_x, float w )
{
    card_begin ( "##boot_card_systracks", w );
    card_caption ( _ ( "System tracks" ), NULL, NULL, UI_STATUS_IDLE, UI_COL_TEXT );
    note_value_x ( PANEL_BOOT_TEST_CARD_SYSTRACKS, value_x );
    char v[BOOT_TEXT_MAX], e[BOOT_TEXT_MAX];
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->system_tracks_off );
    card_row ( _ ( "Reserved tracks" ), v, "(OFF)", value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->system_tracks_count );
    card_row ( _ ( "System tracks" ), v, NULL, value_x, true, UI_COL_TEXT );
    card_row ( _ ( "Abs. track range" ), d->system_tracks_range, NULL, value_x, true, UI_COL_TEXT );
    snprintf ( v, sizeof ( v ), _ ( "%u B" ), (unsigned) d->system_tracks_size );
    snprintf ( e, sizeof ( e ), _ ( "(%.1f KB)" ), (double) d->system_tracks_size / 1024.0 );
    card_row ( _ ( "Total size" ), v, e, value_x, true, UI_COL_TEXT );
    card_row ( _ ( "Content" ), "CCP + BDOS + BIOS", NULL, value_x, true, UI_COL_TEXT );
    card_end ();
}


/**
 * @brief Zakázané zaškrtávátko v tokenech K20: obrys UI_COL_BORDER, značka a popisek UI_COL_TEXT_DISABLED.
 *
 * Rozměry jako ui_checkbox() (řádek UI_CONTROL_H, čtverec UI_CHECKBOX_SIZE,
 * mezera UI_ROW_GAP), ale bez interakce a bez průhlednosti BeginDisabled;
 * uikit se nemění (ui_checkbox() kreslí zaškrtnutý stav pevně barvou akcentu).
 *
 * @param label   Přeložený popisek.
 * @param checked Stav zaškrtnutí.
 * @post Poslední položkou ImGui je plocha zaškrtávátka (pro bublinu); záznam pro testy má barvu popisku.
 */
static void disabled_checkbox ( const char *label, bool checked )
{
    const float h = ui_px ( UI_CONTROL_H );
    const float box = ui_px ( UI_CHECKBOX_SIZE );
    const float gap = ui_px ( UI_ROW_GAP );
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    const float lw = ceilf ( ImGui::CalcTextSize ( label ).x );
    ImGui::Dummy ( ImVec2 ( box + gap + lw, h ) );

    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 bmin ( pos.x, floorf ( pos.y + ( h - box ) * 0.5f ) );
    const ImVec2 bmax ( bmin.x + box, bmin.y + box );
    const float r = ui_px ( UI_CHECKBOX_RADIUS );
    dl->AddRectFilled ( bmin, bmax, UI_COL_RAISED, r );
    dl->AddRect ( bmin, bmax, UI_COL_BORDER, r, ui_border_px () );
    if ( checked ) {
        const float icon = floorf ( box * 0.8f );
        const float off = floorf ( ( box - icon ) * 0.5f );
        if ( !ui_draw_icon ( dl, ImVec2 ( bmin.x + off, bmin.y + off ), icon, ICON_LC_CHECK, UI_COL_TEXT_DISABLED ) ) {
            const float m = floorf ( box * 0.2f );
            ImGui::RenderCheckMark ( dl, ImVec2 ( bmin.x + m, bmin.y + m ), UI_COL_TEXT_DISABLED, box - 2.0f * m );
        }
    }
    dl->AddText ( ImVec2 ( bmax.x + gap, text_y ( pos.y, h ) ), UI_COL_TEXT_DISABLED, label );
    s_test.bottom_label_col = UI_COL_TEXT_DISABLED;
}


/**
 * @brief Karta BOTTOM BOOTSTRAP: Mini mode (plný FSMZ), varování, Max bottom blocks a nápověda.
 *
 * Když je Put > Bottom zakázané (např. platná IPLPRO), je zakázaná celá
 * karta: zaškrtávátko disabled_checkbox() (obrys UI_COL_BORDER, text
 * UI_COL_TEXT_DISABLED), hodnoty a varování UI_COL_TEXT_DISABLED a místo
 * nápovědy věta důvodu ("Clear the current bootstrap first.", K20).
 *
 * @param d       Model.
 * @param disc    Otevřený disk (přepočet Max bottom blocks).
 * @param value_x Společný sloupec hodnot (px).
 * @param w       Šířka karty (px).
 * @param busy    Session má běžící úlohu.
 */
static void render_bottom_card ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, float value_x, float w, bool busy )
{
    const char *reason = panel_boot_op_disabled_reason ( d, PANEL_BOOT_OP_PUT_BOTTOM, busy );
    const bool disabled = ( reason != NULL );
    s_test.bottom_disabled = disabled;

    card_begin ( "##boot_card_bottom", w );
    card_caption ( _ ( "Bottom bootstrap" ), NULL, NULL, UI_STATUS_IDLE, UI_COL_TEXT );

    if ( d->is_full_fsmz ) {
        if ( disabled ) {
            /* K20: tokeny zakázaného stavu místo průhlednosti BeginDisabled (ui_checkbox je kreslí pevně) */
            disabled_checkbox ( _ ( "Preserve FSMZ compatibility (Mini mode)" ), d->ui.preserve_fsmz );
            boot_tip ( _ ( reason ) );
        } else {
            bool preserve = d->ui.preserve_fsmz;
            if ( ui_checkbox ( _L ( "Preserve FSMZ compatibility (Mini mode)" ), &preserve ) ) {
                panel_boot_set_preserve ( d, disc, preserve );
            }
            s_test.bottom_label_col = UI_COL_TEXT;
        }
        if ( !d->ui.preserve_fsmz ) {
            /* varování 12 px jantarově s ikonou triangle-alert (v zakázané kartě barvou zakázaného textu) */
            ImDrawList *dl = ImGui::GetWindowDrawList ();
            const ImVec2 o = ImGui::GetCursorScreenPos ();
            ImGui::PushFont ( NULL, UI_FONT_SMALL );
            const float lh = ImGui::GetTextLineHeight ();
            const float is = ui_px ( UI_FONT_SMALL );
            const ImU32 col = ui_col ( disabled ? UI_COL_TEXT_DISABLED : UI_COL_AMBER );
            (void) ui_draw_icon ( dl, ImVec2 ( o.x, o.y ), is, ICON_LC_TRIANGLE_ALERT, col );
            dl->AddText ( ImVec2 ( o.x + is + ui_px ( UI_ROW_GAP * 0.5f ), o.y ), col,
                          _ ( "Disk will no longer be FSMZ compatible!" ) );
            ImGui::PopFont ();
            ImGui::Dummy ( ImVec2 ( 1.0f, lh ) );
        }
        vgap ( UI_ROW_GAP );
    }

    note_value_x ( PANEL_BOOT_TEST_CARD_BOTTOM, value_x );
    char v[BOOT_TEXT_MAX], e[BOOT_TEXT_MAX];
    snprintf ( v, sizeof ( v ), "%u", (unsigned) d->max_bottom_blocks );
    snprintf ( e, sizeof ( e ), _ ( "%u B" ), (unsigned) d->max_bottom_blocks * FSMZ_SECTOR_SIZE );
    card_row ( _ ( "Max bottom blocks" ), v, e, value_x, true, disabled ? UI_COL_TEXT_DISABLED : UI_COL_TEXT );

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::TextUnformatted ( disabled ? _ ( reason ) : _ ( "Applies to Put > Bottom." ) );
    ImGui::PopTextWrapPos ();
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
    card_end ();
}


/**
 * @brief Šířka sloupce popisků: nejdelší přeložený popisek všech karet (panel_boot_card_labels()) + BOOT_LABEL_EXTRA.
 * @param d Model.
 * @return Odsazení sloupce hodnot od levé hrany obsahu karty (px).
 */
static float label_column ( const st_PANEL_BOOT_DATA *d )
{
    const char *labels[PANEL_BOOT_MAX_CARD_LABELS];
    const int n = panel_boot_card_labels ( d, labels, PANEL_BOOT_MAX_CARD_LABELS );
    float w = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        const float lw = ImGui::CalcTextSize ( _ ( labels[i] ) ).x;
        if ( lw > w ) w = lw;
    }
    return ceilf ( w + ui_px ( BOOT_LABEL_EXTRA ) );
}


/**
 * @brief Karty: vlevo IPLPRO a DINFO nebo SYSTEM TRACKS, vpravo BOTTOM BOOTSTRAP; v úzké ploše pod sebou.
 *
 * Levý sloupec má BOOT_LEFT_W, nebo víc, když se do něj nevejde sloupec
 * popisků a combo kódování; pravý sloupec dostane zbytek. Je-li plocha užší
 * než PANEL_BOOT_NARROW_W nebo pravý sloupec užší než BOOT_RIGHT_MIN_W,
 * jsou karty pod sebou přes celou šířku; combo kódování se v nich zúží
 * (nejméně na combo_min_width()). Nevejde-li se ani pak sloupec popisků
 * s nejužším combem, posune se sloupec hodnot doleva na `avail - 2 *
 * UI_WINDOW_PAD - combo_min_width()`, nejvýš na label_column() a nejméně
 * na BOOT_LABEL_MIN_W, a delší popisky se zalomí (card_label(); rozhodnutí
 * D6 "Boot Sector v okně 640 px": zalomit místo rozšiřování sloupce, ve
 * všech jazycích). Karty jsou tak nejméně na šířku BOOT_LABEL_MIN_W
 * s nejužším combem; teprve užší plocha se posouvá i vodorovně (T5 F1).
 * Ve dvou sloupcích je sloupec hodnot vždy label_column() a nic se nezalamuje.
 *
 * @param d    Model.
 * @param disc Otevřený disk.
 * @param cfg  Konfigurace.
 * @param busy Session má běžící úlohu.
 * @post Kurzor je pod nejnižší kartou.
 */
static void render_cards ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDISK_CONFIG *cfg, bool busy )
{
    const float avail = floorf ( ImGui::GetContentRegionAvail ().x );
    const float gap = ui_px ( UI_GROUP_GAP );
    float value_x = label_column ( d );
    const bool dinfo = ( d->fs_type == MZDSK_FS_FSMZ );
    const bool systracks = d->has_system_tracks;

    /* levý sloupec: nejméně 560 px, víc, když se nevejde sloupec popisků s combem */
    float left_w = ui_px ( BOOT_LEFT_W );
    const float left_need = ceilf ( 2.0f * ui_px ( UI_WINDOW_PAD ) + value_x + ui_px ( BOOT_COMBO_W ) );
    if ( left_need > left_w ) left_w = left_need;
    const float right_w = avail - left_w - gap;
    const bool stacked = ( avail < ui_px ( (float) PANEL_BOOT_NARROW_W ) ) || ( right_w < ui_px ( BOOT_RIGHT_MIN_W ) );
    s_test.stacked = stacked;

    if ( stacked ) {
        /* karty přes šířku plochy, combo se zúží (T5 F1: dřív karta držela combo 220 px a plocha dostala
           zbytečný vodorovný posuvník přes BOTTOM BOOTSTRAP); karta nikdy užší než sloupec popisků
           s nejužším combem: v ještě užší ploše se posouvá i vodorovně (nic neořízne).
           D6: sloupec hodnot se posune doleva (nejméně BOOT_LABEL_MIN_W), popisky se zalomí */
        float fit_x = floorf ( avail - 2.0f * ui_px ( UI_WINDOW_PAD ) - combo_min_width () );
        if ( fit_x < ui_px ( BOOT_LABEL_MIN_W ) ) fit_x = ceilf ( ui_px ( BOOT_LABEL_MIN_W ) );
        if ( fit_x < value_x ) value_x = fit_x;
        const float stacked_need = ceilf ( 2.0f * ui_px ( UI_WINDOW_PAD ) + value_x + combo_min_width () );
        const float cw = ( avail < stacked_need ) ? stacked_need : avail;
        render_iplpro_card ( d, cfg, value_x, cw );
        if ( dinfo ) {
            vgap ( UI_GROUP_GAP );
            render_dinfo_card ( d, value_x, cw );
        }
        if ( systracks ) {
            vgap ( UI_GROUP_GAP );
            render_systracks_card ( d, value_x, cw );
        }
        vgap ( UI_GROUP_GAP );
        render_bottom_card ( d, disc, value_x, cw, busy );
        return;
    }

    const ImVec2 o = ImGui::GetCursorScreenPos ();
    render_iplpro_card ( d, cfg, value_x, left_w );
    if ( dinfo ) {
        vgap ( UI_GROUP_GAP );
        render_dinfo_card ( d, value_x, left_w );
    }
    if ( systracks ) {
        vgap ( UI_GROUP_GAP );
        render_systracks_card ( d, value_x, left_w );
    }
    float bottom = ImGui::GetCursorScreenPos ().y;
    ImGui::SetCursorScreenPos ( ImVec2 ( o.x + left_w + gap, o.y ) );
    render_bottom_card ( d, disc, value_x, right_w, busy );
    const float rb = ImGui::GetCursorScreenPos ().y;
    if ( rb > bottom ) bottom = rb;
    ImGui::SetCursorScreenPos ( ImVec2 ( o.x, bottom ) );
    ImGui::Dummy ( ImVec2 ( 1.0f, 1.0f ) );
}


/* ===================================================================
 *  Modály a souborové dialogy
 * =================================================================== */


/**
 * @brief Provede operaci přes panel_boot_run_ex() a zapíše její výsledek do výsledku snímku.
 *
 * `wrote` se nastaví i u neúspěšné operace, která už začala zapisovat
 * (možný částečný zápis); rám pak session označí jako změněnou.
 *
 * @param fr     Výsledek snímku.
 * @param d      Model.
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce.
 * @param op     Operace.
 * @param path   Cesta k MZF (Get, Put), jinak NULL.
 * @param err    Chybový modál session.
 */
static void run_op ( st_PANEL_BOOT_FRAME *fr, st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc,
                     st_MZDSK_DETECT_RESULT *detect, en_PANEL_BOOT_OP op, const char *path,
                     st_MZDISK_ERROR_DIALOG *err )
{
    bool written = false;
    const en_MZDSK_RES res = panel_boot_run_ex ( d, disc, detect, op, path, err, &written );
    fr->op_done = true;
    fr->ok = ( res == MZDSK_RES_OK );
    if ( written ) fr->wrote = true;
}


/**
 * @brief Souborové dialogy Get a Put (IGFD, klíče session): Get přes panel_boot_get_checked(), Put přes run_op().
 *
 * @param d      Model.
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce.
 * @param cfg    Konfigurace (poslední adresáře Get a Put se uloží).
 * @param keys   Klíče IGFD session.
 * @param err    Chybový modál session.
 * @param fr     Výsledek snímku.
 * @param owner_session_id Id session panelu (kontrola cíle Get).
 * @param check  Kontrola cíle Get; NULL = bez kontroly.
 */
static void process_file_dialogs ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                   st_MZDISK_CONFIG *cfg, const st_BOOT_DLG_KEYS *keys, st_MZDISK_ERROR_DIALOG *err,
                                   st_PANEL_BOOT_FRAME *fr, uint64_t owner_session_id, mzdisk_target_check_cb check )
{
    if ( mzdisk_file_dialog_display ( keys->get, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            const std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
            const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            const en_MZDISK_TARGET target = check ? check ( owner_session_id, path.c_str () ) : MZDISK_TARGET_OK;
            fr->op_done = true;
            fr->ok = ( panel_boot_get_checked ( d, disc, detect, target, path.c_str (), err ) == MZDSK_RES_OK );
            snprintf ( cfg->last_get_dir, sizeof ( cfg->last_get_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    if ( mzdisk_file_dialog_display ( keys->put, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            const std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
            const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            const intptr_t ud = (intptr_t) ImGuiFileDialog::Instance ()->GetUserDatas ();
            en_PANEL_BOOT_OP op = PANEL_BOOT_OP_PUT_BOTTOM;
            if ( ud == (intptr_t) PANEL_BOOT_OP_PUT_NORMAL ) op = PANEL_BOOT_OP_PUT_NORMAL;
            else if ( ud == (intptr_t) PANEL_BOOT_OP_PUT_OVER ) op = PANEL_BOOT_OP_PUT_OVER;
            run_op ( fr, d, disc, detect, op, path.c_str (), err );
            snprintf ( cfg->last_put_dir, sizeof ( cfg->last_put_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }
}


/**
 * @brief Modály panelu: Clear (#33), Rename (#34), Set (#35); potvrzení provede operaci přes run_op() (panel_boot_run_ex()).
 *
 * @param d      Model (stav modálů v d->ui).
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce.
 * @param cfg    Konfigurace (kódování jména v modálech).
 * @param err    Chybový modál session.
 * @param fr     Výsledek snímku.
 */
static void render_modals ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                            st_MZDISK_CONFIG *cfg, st_MZDISK_ERROR_DIALOG *err, st_PANEL_BOOT_FRAME *fr )
{
    /* #33 Clear */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Clear bootstrap from disk?" );
        /* dealokace FAREA a přepnutí na Slave se týká jen plného FSMZ disku */
        c.text = d->is_full_fsmz ? _ ( "FAREA blocks will be deallocated, disk set to Slave." ) : NULL;
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Clear" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "boot_clear_confirm", &d->ui.show_clear_confirm, &c ) == 1 ) {
            run_op ( fr, d, disc, detect, PANEL_BOOT_OP_CLEAR, NULL, err );
        }
    }

    /* #34 Rename; aktuální jméno podle zvoleného kódování jako v kartě */
    {
        char cur_name[64] = "";
        if ( d->ui.show_rename ) {
            mzname_display_convert ( d->mz_name, d->mz_name_len, cur_name, (int) sizeof ( cur_name ),
                                     cfg->boot_name_charset );
        }
        if ( mzdisk_dlg_rename ( "boot_rename", &d->ui.show_rename, cur_name, _ ( "New name" ), d->ui.rename_buf,
                                 (int) sizeof ( d->ui.rename_buf ), NULL ) == 1 ) {
            run_op ( fr, d, disc, detect, PANEL_BOOT_OP_RENAME, NULL, err );
        }
    }

    /* #35 Set (STRT, EXEC; ui_hex_field) */
    {
        const char *labels[3] = { _ ( "Bootstrap" ), _ ( "Start" ), _ ( "Exec" ) };
        char cur_name[64] = "";
        float name_w = 0.0f;
        if ( d->ui.show_set ) {
            mzname_display_convert ( d->mz_name, d->mz_name_len, cur_name, (int) sizeof ( cur_name ),
                                     cfg->boot_name_charset );
            name_w = mono_w ( cur_name );
        }
        if ( mzdisk_dlg_form_begin ( "boot_set", &d->ui.show_set, _ ( "Set" ), labels, 3, name_w ) ) {
            ui_form_row ( labels[0] );
            ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
            {
                /* glyfy CG-ROM jsou v neproporcionálním písmu, stačí prostý text */
                UiMonoFontScope mono;
                ImGui::TextUnformatted ( cur_name );
            }
            ImGui::PopStyleColor ();

            unsigned int v = d->ui.set_fstrt;
            ui_form_row ( labels[1] );
            if ( ui_hex_field ( "##boot_set_strt", &v, 4 ) ) d->ui.set_fstrt = (uint16_t) ( v & 0xFFFFu );
            v = d->ui.set_fexec;
            ui_form_row ( labels[2] );
            if ( ui_hex_field ( "##boot_set_exec", &v, 4 ) ) d->ui.set_fexec = (uint16_t) ( v & 0xFFFFu );
            if ( mzdisk_dlg_form_end ( NULL, _L ( "OK##boot_set_ok" ), true, false ) == 1 ) {
                run_op ( fr, d, disc, detect, PANEL_BOOT_OP_SET, NULL, err );
            }
        }
    }
}


/* ===================================================================
 *  Vstupní bod
 * =================================================================== */


extern "C" st_PANEL_BOOT_FRAME panel_boot_render ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc,
                                                   st_MZDSK_DETECT_RESULT *detect, st_MZDISK_CONFIG *cfg,
                                                   uint64_t owner_session_id, bool busy,
                                                   st_MZDISK_ERROR_DIALOG *err, mzdisk_target_check_cb check )
{
    st_PANEL_BOOT_FRAME fr = { false, false, false };
    s_test.frame = ImGui::GetFrameCount ();
    s_test.toolbar = false;
    for ( int k = 0; k < PANEL_BOOT_TEST_CARD_COUNT; k++ ) s_test.value_dx[k] = -1.0f;
    s_test.bottom_disabled = false;
    s_test.bottom_label_col = 0u;
    s_test.combo_w = 0.0f;
    s_test.combo_room = 0.0f;
    s_test.label_lines_max = 0;
    s_test.rows = 1;
    s_test.stacked = false;

    if ( !data || !data->is_loaded || !cfg ) {
        /* disk bez boot stopy FSMZ: bez lišty, prázdný stav uprostřed plochy; věta 16 px vedlejší
         * barvou podle zadání d5-boot.spec.md stejně jako Block Map (V07) */
        panel_map_empty_state ( ICON_LC_CIRCLE_PLAY, _ ( "No boot sector data available." ) );
        return fr;
    }

    st_BOOT_DLG_KEYS keys;
    boot_dlg_keys_init ( &keys, owner_session_id );

    render_toolbar ( data, &keys, cfg, busy );
    ui_gap ( PANEL_TOOLBAR_BODY_GAP );

    /* F2 = Rename jen ve fokusovaném panelu bez aktivního prvku a modálu; Delete nic (K22) */
    if ( panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ) && ImGui::IsKeyPressed ( ImGuiKey_F2, false )
         && !panel_boot_op_disabled_reason ( data, PANEL_BOOT_OP_RENAME, busy ) ) {
        panel_boot_begin_rename ( data );
    }

    ImGui::BeginChild ( "##boot_scroll", ImVec2 ( 0.0f, 0.0f ), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    render_cards ( data, disc, cfg, busy );
    ImGui::PopStyleVar ();
    ImGui::EndChild ();

    process_file_dialogs ( data, disc, detect, cfg, &keys, err, &fr, owner_session_id, check );
    render_modals ( data, disc, detect, cfg, err, &fr );
    return fr;
}
