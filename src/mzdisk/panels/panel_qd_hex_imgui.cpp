/**
 * @file panel_qd_hex_imgui.cpp
 * @brief ImGui render panelu Hexdump Quick Disku (pohled, hledání, export rozsahu, editace kopie) ve stylu Hexdumpu disket.
 *
 * Rozměry pohledu přebírá z Hexdumpu disket (PANEL_HEXDUMP_ROW_H,
 * _HEADER_H, _BYTE_PITCH, _GROUP_GAP, _CHAR_PITCH, _COL_ZERO,
 * _INSPECTOR_W, _INSPECTOR_MIN_PANEL_W z panel_hexdump.h), aby oba
 * hexdumpy vypadaly stejně; kurzor a změněné bajty v editaci kreslí stejně
 * jako on. Offsety, klávesy, hledání, editaci i pravidla uložení má
 * panel_qd_hex.c; tento soubor jen kreslí a předává vstup.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_dialogs_imgui.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
#include "panels/panel_qd_hex.h"
#include "panels/panel_qd_info.h"
#include "panels/panel_hexdump.h"
#include "app_frame.h"
#include "i18n.h"
#include "help_keys.h"
}

#include "ui_helpers.h"
#include "panels/panel_qd_hex_imgui.h"
#include "dialogs_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/hex_keys_imgui.h"
#include "panels/panel_map_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Vnitřní vodorovný okraj rámu pohledu (logické px, jako Hexdump disket). */
#define QHX_FRAME_PAD_X 8.0f

/** @brief Mezera mezi sloupcem offsetu a prvním bajtem (logické px). */
#define QHX_OFFSET_GAP 16.0f

/** @brief Mezera před a za svislou linkou ASCII (logické px). */
#define QHX_SEP_GAP 8.0f

/** @brief Šířka posuvníku řádků (logické px). */
#define QHX_SCROLLBAR_W 8.0f

/** @brief Barva sudých řádků pohledu (zebra, jako Hexdump disket). */
#define QHX_COL_ZEBRA 0x1A1A1Cu

/** @brief Vnitřní okraj inspektoru (logické px). */
#define QHX_INSP_PAD 16.0f

/** @brief Výška řádku inspektoru (logické px). */
#define QHX_INSP_ROW_H 20.0f

/** @brief X hodnoty v řádku inspektoru od levé hrany (logické px). */
#define QHX_INSP_VALUE_X 112.0f

/** @brief Velikost písma hodnot inspektoru. */
#define QHX_INSP_VALUE_FONT 14.0f

/** @brief Šířka pole Go to (logické px). */
#define QHX_GOTO_W 120.0f

/** @brief Šířka pole hledání, pokud se vejde (logické px). */
#define QHX_FIND_W 280.0f

/** @brief Průměr tečky značky "Modified" (logické px, jako Hexdump disket). */
#define QHX_MODIFIED_DOT 8.0f

/** @brief Mezera mezi lištou a pohledem (logické px). */
#define QHX_BODY_GAP 16.0f


/** @brief [test] Vodorovný posuv a kurzor pohledu naposledy nakresleného snímku (panel_qd_hex_imgui_test_view()). */
static st_PANEL_HEXDUMP_TEST_VIEW s_test_view = { -1, 0.0f, -1.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                  ImVec2 ( 0, 0 ), ImVec2 ( 0, 0 ) };


st_PANEL_HEXDUMP_TEST_VIEW panel_qd_hex_imgui_test_view ( void )
{
    return s_test_view;
}


/**
 * @brief Rozvržení pohledu v px (počátek = levý horní roh rámu).
 */
typedef struct st_QHX_LAYOUT {
    float row_h;        /**< Výška řádku. */
    float header_h;     /**< Výška záhlaví. */
    float adv;          /**< Šířka znaku neproporcionálního písma. */
    float x_off;        /**< X sloupce offsetu. */
    float x_hex;        /**< X prvního bajtu. */
    float byte_w;       /**< Rozteč bajtu. */
    float group_gap;    /**< Mezera navíc mezi skupinami po 8. */
    float x_line;       /**< X linky mezi bajty a ASCII. */
    float x_asc;        /**< X prvního znaku ASCII. */
    float char_w;       /**< Rozteč znaku ASCII. */
    float width;        /**< Šířka rámu. */
} st_QHX_LAYOUT;


/**
 * @brief Spočítá rozvržení pohledu pro počet číslic offsetu.
 * @param V      Výstup.
 * @param digits Počet číslic sloupce offsetu.
 */
static void qhx_layout ( st_QHX_LAYOUT *V, int digits )
{
    const bool mono = UiPushMono ();
    V->adv = ImGui::CalcTextSize ( "0" ).x;
    UiPopMono ( mono );
    V->row_h = ui_px ( PANEL_HEXDUMP_ROW_H );
    V->header_h = ui_px ( PANEL_HEXDUMP_HEADER_H );
    V->byte_w = ui_px ( PANEL_HEXDUMP_BYTE_PITCH );
    V->group_gap = ui_px ( PANEL_HEXDUMP_GROUP_GAP );
    V->char_w = ui_px ( PANEL_HEXDUMP_CHAR_PITCH );
    V->x_off = ui_px ( QHX_FRAME_PAD_X );
    V->x_hex = V->x_off + ceilf ( V->adv * (float) digits ) + ui_px ( QHX_OFFSET_GAP );
    V->x_line = V->x_hex + V->byte_w * PANEL_QD_HEX_COLS + V->group_gap + ui_px ( QHX_SEP_GAP );
    V->x_asc = V->x_line + ui_border_px () + ui_px ( QHX_SEP_GAP );
    V->width = ceilf ( V->x_asc + V->char_w * PANEL_QD_HEX_COLS + ui_px ( QHX_FRAME_PAD_X ) );
}


/**
 * @brief Rozměry rámu, řádků a posuvníků pohledu pro danou plochu.
 * @param d     Model.
 * @param V     Rozvržení.
 * @param max_w Největší šířka rámu (plocha bez inspektoru).
 * @param max_h Nejvyšší výška rámu.
 * @return Rozměry (panel_hexdump_view_fit()).
 */
static st_PANEL_HEXDUMP_VIEW_FIT qhx_fit ( const st_PANEL_QD_HEX_DATA *d, const st_QHX_LAYOUT *V, float max_w, float max_h )
{
    const float bw = ui_border_px ();
    const uint32_t lines = panel_qd_hex_line_count ( d );
    return panel_hexdump_view_fit ( V->width, max_w, V->row_h * (float) ( lines > 0 ? lines : 1 ),
                                    floorf ( max_h - V->header_h - bw ), V->row_h, ui_px ( QHX_SCROLLBAR_W ), bw );
}


/**
 * @brief X levé hrany bajtu ve sloupci od levé hrany rámu.
 * @param V   Rozvržení.
 * @param col Sloupec.
 * @return X v px.
 */
static float qhx_byte_x ( const st_QHX_LAYOUT *V, int col )
{
    return V->x_hex + V->byte_w * (float) col + ( col >= PANEL_QD_HEX_COLS / 2 ? V->group_gap : 0.0f );
}


/**
 * @brief Kontext snímku panelu (argumenty render funkce a jeho výsledek).
 */
typedef struct st_QHX_CTX {
    st_PANEL_QD_HEX_DATA *d;            /**< Model. */
    const st_MZDSK_QD_DOC *doc;         /**< Dokument; panel ho nemění. */
    bool jp;                            /**< Japonská sada znaků. */
    st_MZDISK_SESSION_MANAGER *mgr;     /**< Manažer (kontrola cíle proti souborům oken). */
    st_MZDISK_SESSION *s;               /**< Session (cesta obrazu, id pro klíče dialogů). */
    st_MZDISK_CONFIG *cfg;              /**< Konfigurace (adresář souborového dialogu). */
    st_MZDISK_ERROR_DIALOG *err;        /**< Chybový modál session; smí být NULL. */
    std::string copy_key;               /**< Klíč dialogu Save copy. */
    std::string range_key;              /**< Klíč dialogu Export range. */
    bool save;                          /**< V tomto snímku otevřít Save copy (tlačítko, Ctrl+Enter, dotaz). */
    bool scroll;                        /**< Posunout řádky na kurzor (svisle i vodorovně). */
    bool skip_keys;                     /**< Klávesu už vyřídilo pole hledání, klávesy pohledu snímek vynechají. */
    st_PANEL_QD_HEX_FRAME fr;           /**< Výsledek snímku. */
} st_QHX_CTX;


/**
 * @brief Bublina posledního prvku, i zakázaného.
 * @param text Přeložený text.
 */
static void qhx_tip ( const char *text )
{
    if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) ui_tooltip_show ( text );
}


/**
 * @brief Zapíše výsledek operace pro stavový řádek.
 * @param c     Kontext.
 * @param msgid Jméno operace (msgid).
 * @param ok    true = povedla se.
 */
static void qhx_op ( st_QHX_CTX *c, const char *msgid, bool ok )
{
    c->fr.op_msgid = msgid;
    c->fr.ok = ok;
}


/**
 * @brief Pole textu stejně vysoké jako tlačítko vedle (UI_CONTROL_H), neproporcionálním písmem.
 * @param id   ID pole.
 * @param hint Přeložená nápověda prázdného pole.
 * @param buf  Text.
 * @param size Velikost @p buf.
 * @param w    Šířka v px.
 * @return true = Enter.
 */
static bool qhx_input ( const char *id, const char *hint, char *buf, size_t size, float w )
{
    UiMonoFontScope mono;
    ImGui::SetNextItemWidth ( w );
    const float pad_y = floorf ( ( ui_px ( UI_CONTROL_H ) - ImGui::GetFontSize () ) * 0.5f );
    ImGui::PushStyleVar ( ImGuiStyleVar_FramePadding, ImVec2 ( ImGui::GetStyle ().FramePadding.x, pad_y ) );
    const bool enter = ImGui::InputTextWithHint ( id, hint, buf, size, ImGuiInputTextFlags_EnterReturnsTrue );
    ImGui::PopStyleVar ();
    return enter;
}


/**
 * @brief Řádek malého textu pod lištou (důvod odmítnutí, výsledek hledání).
 * @param col  Barva textu.
 * @param text Přeložený text.
 */
static void qhx_note ( ImU32 col, const char *text )
{
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( 4.0f ) ) );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, col );
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::TextUnformatted ( text );
    ImGui::PopTextWrapPos ();
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Šířka značky "Modified" (tečka, mezera, text UI_FONT_SMALL).
 * @return Šířka v px.
 */
static float qhx_modified_w ( void )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float w = ImGui::CalcTextSize ( _ ( "Modified" ) ).x;
    ImGui::PopFont ();
    return ceilf ( ui_px ( QHX_MODIFIED_DOT ) + ui_px ( 6.0f ) + w );
}


/**
 * @brief Lišta: Offsets Track / File, akce Edit copy, Find a Export range, v editaci Modified a Save copy, vpravo Go to.
 *
 * Všechno leží v jednom řádku, když se vejde i s prvky editace (jejich
 * místo je rezervované i mimo ni, takže se lišta začátkem editace nepřeskládá).
 * Jinak jde Go to vpravo do prvního řádku a akce do druhého; co se nevejde ani
 * tam, dostane další řádek a tlačítka akcí zůstanou jen s ikonou a bublinou.
 * Pod lištou je důvod odmítnutí Go to a znak, který v sadě není.
 *
 * @param c Kontext.
 */
static void qhx_toolbar ( st_QHX_CTX *c )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = ImGui::GetContentRegionAvail ().x;
    const float row_h = ui_px ( UI_CONTROL_H );
    const float rg = ui_px ( UI_ROW_GAP );
    const float gg = ui_px ( UI_GROUP_GAP );
    const float row_step = row_h + rg;

    /* šířky skupin: A offsety, B akce, C editace, G Go to */
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const char *lbl = _ ( "Offsets" );
    const ImVec2 ls = ImGui::CalcTextSize ( lbl );
    ImGui::PopFont ();
    const char *seg[2] = { _ ( "Track" ), _ ( "File" ) };
    const float wa = ceilf ( ls.x ) + rg + ceilf ( ui_segmented_fit_width ( seg, 2 ) );
    const char *l_edit = _L ( "Edit copy" );
    const char *l_find = _L ( "Find" );
    const char *l_range = _L ( "Export range..." );
    float we = ceilf ( ui_button_icon_fit_width ( l_edit, ICON_LC_PENCIL ) );
    float wf = ceilf ( ui_button_icon_fit_width ( l_find, ICON_LC_SEARCH ) );
    float wr = ceilf ( ui_button_icon_fit_width ( l_range, ICON_LC_DOWNLOAD ) );
    const bool icons = we + wf + wr + 2.0f * rg > w;
    if ( icons ) we = wf = wr = row_h;
    const float wb = we + wf + wr + 2.0f * rg;
    const char *l_save = _L ( "Save copy..." );
    const float wm = qhx_modified_w ();
    const float ws = ceilf ( ui_button_icon_fit_width ( l_save, ICON_LC_SAVE ) );
    const float wc = wm + rg + ws;
    const char *go = _L ( "Go to" );
    const float wgb = ui_button_icon_fit_width ( go, NULL );
    const float wgf = ui_px ( QHX_GOTO_W );
    const float wg = wgf + rg + wgb;
    const bool one = wa + wb + wc + wg + 3.0f * gg <= w;
    int row = 0;

    /* A */
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::GetWindowDrawList ()->AddText ( ImVec2 ( o.x, floorf ( o.y + ( row_h - ls.y ) * 0.5f ) ), ui_col ( UI_COL_TEXT_SECONDARY ), lbl );
    ImGui::PopFont ();
    ImGui::SetCursorScreenPos ( ImVec2 ( o.x + ceilf ( ls.x ) + rg, o.y ) );
    int sel = d->offsets;
    if ( ui_segmented ( "##qd_hex_offsets", seg, 2, &sel ) ) {
        d->offsets = sel;
        d->goto_error = NULL;
    }

    /* G */
    float gx = floorf ( o.x + w - wg );
    if ( !one && wa + gg + wg > w ) {
        row = 1;
        gx = o.x;
    }
    ImGui::SetCursorScreenPos ( ImVec2 ( gx, o.y + (float) row * row_step ) );
    const bool enter = qhx_input ( "##qd_hex_goto", _ ( "Offset" ), d->goto_buf, sizeof ( d->goto_buf ), wgf );
    qhx_tip ( _ ( "Decimal, or hexadecimal with 0x or h (for example 0x1F2E or 1F2Eh)." ) );
    ImGui::SameLine ( 0.0f, rg );
    const bool click = ui_button_icon ( go, NULL, UI_BUTTON_DEFAULT, wgb );
    if ( ( enter || click ) && panel_qd_hex_goto ( d ) ) c->scroll = true;

    /* B */
    float x = o.x + wa + gg;
    if ( !one ) {
        row++;
        x = o.x;
    }
    float y = o.y + (float) row * row_step;
    ImGui::SetCursorScreenPos ( ImVec2 ( x, y ) );
    bool on = d->edit_mode;
    if ( ui_toggle_button_sized ( icons ? "##qd_hex_edit" : l_edit, ICON_LC_PENCIL, &on,
                                  _ ( "Edit the bytes of a copy and save it to another file. The open image does not change." ), we, 0.0f ) ) {
        if ( !d->edit_mode ) {
            if ( !panel_qd_hex_edit_begin ( d, c->doc ) ) {
                qhx_op ( c, N_ ( "Edit copy" ), false );
                if ( c->err ) mzdisk_dlg_error_set_reason ( c->err, N_ ( "Edit copy failed" ), NULL, N_ ( "Out of memory" ), NULL );
            }
        } else if ( !panel_qd_hex_request ( d, PANEL_QD_HEX_PENDING_LEAVE, -1 ) ) {
            panel_qd_hex_edit_discard ( d );
        }
    }
    ImGui::SameLine ( 0.0f, rg );
    on = d->find_open;
    if ( ui_toggle_button_sized ( icons ? "##qd_hex_find_btn" : l_find, ICON_LC_SEARCH, &on, mzdisk_keys_text ( _ ( "Find bytes or text (Ctrl+F)" ) ), wf, 0.0f ) ) {
        if ( on ) panel_qd_hex_find_show ( d );
        else panel_qd_hex_find_hide ( d );
    }
    ImGui::SameLine ( 0.0f, rg );
    if ( icons ? ui_button_icon_sized ( "##qd_hex_range_btn", ICON_LC_DOWNLOAD, UI_BUTTON_DEFAULT, ImVec2 ( row_h, row_h ) )
               : ui_button_icon ( l_range, ICON_LC_DOWNLOAD, UI_BUTTON_DEFAULT, wr ) ) {
        panel_qd_hex_export_show ( d );
    }
    qhx_tip ( _ ( "Save a range of bytes to a file" ) );

    /* C */
    if ( d->edit_mode ) {
        x += wb + gg;
        if ( !one && x + wc > o.x + w ) {
            row++;
            x = o.x;
            y = o.y + (float) row * row_step;
        }
        const bool dirty = panel_qd_hex_edit_dirty ( d );
        if ( dirty ) {
            ImDrawList *dl = ImGui::GetWindowDrawList ();
            const float dot = ui_px ( QHX_MODIFIED_DOT );
            dl->AddCircleFilled ( ImVec2 ( x + dot * 0.5f, y + row_h * 0.5f ), dot * 0.5f, ui_col ( UI_COL_AMBER ) );
            ImGui::PushFont ( NULL, UI_FONT_SMALL );
            dl->AddText ( ImVec2 ( x + dot + ui_px ( 6.0f ), floorf ( y + ( row_h - ImGui::GetFontSize () ) * 0.5f ) ),
                          ui_col ( UI_COL_AMBER ), _ ( "Modified" ) );
            ImGui::PopFont ();
        }
        ImGui::SetCursorScreenPos ( ImVec2 ( x + wm + rg, y ) );
        ImGui::BeginDisabled ( !dirty );
        if ( ui_button_icon ( l_save, ICON_LC_SAVE, UI_BUTTON_PRIMARY, ws ) ) c->save = true;
        ImGui::EndDisabled ();
        qhx_tip ( mzdisk_keys_text ( _ ( "Save the edited copy to another file (Ctrl+Enter)" ) ) );
    }

    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( 1.0f, (float) row * row_step + row_h ) );
    if ( d->goto_error ) qhx_note ( ui_col ( UI_COL_RED_TEXT ), _ ( d->goto_error ) );
    if ( d->edit_mode && d->bad_char ) {
        char msg[192];
        snprintf ( msg, sizeof ( msg ), _ ( "Character '%c' cannot be encoded in %s" ), d->bad_char,
                   c->jp ? _ ( "Sharp MZ JP (UTF-8)" ) : _ ( "Sharp MZ EU (UTF-8)" ) );
        qhx_note ( ui_col ( UI_COL_RED_TEXT ), msg );
    }
}


/**
 * @brief Řádek hledání: pole vzoru, Previous, Next a výsledek (vedle, nebo pod polem, když se nevejde).
 *
 * Enter v poli hledá další výskyt a pole nechá aktivní, Esc řádek zavře
 * (napsaný vzor zůstane pro F3).
 *
 * @param c Kontext.
 */
static void qhx_find_row ( st_QHX_CTX *c )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    if ( !d->find_open ) return;
    ui_gap ( UI_ROW_GAP );
    const float w = ImGui::GetContentRegionAvail ().x;
    const float s = ui_px ( UI_CONTROL_H );
    const float rg = ui_px ( UI_ROW_GAP );
    const float fw = ImMin ( ui_px ( QHX_FIND_W ), w - 2.0f * ( s + rg ) );

    if ( d->find_focus ) {
        /* SetKeyboardFocusHere() prvek mimo navigaci (ImGuiItemFlags_NoNav panelu) nenajde */
        ImGui::ActivateItemByID ( ImGui::GetID ( "##qd_hex_find" ) );
        d->find_focus = false;
    }
    /* Esc v poli vrací text z doby aktivace; vzor má zavření řádku přežít */
    char keep[PANEL_QD_HEX_FIND_MAX];
    memcpy ( keep, d->find_buf, sizeof ( keep ) );
    const bool enter = qhx_input ( "##qd_hex_find", _ ( "A5 16 or \"text\"" ), d->find_buf, sizeof ( d->find_buf ), fw );
    const bool esc = ImGui::IsItemDeactivated () && ImGui::IsKeyPressed ( ImGuiKey_Escape, false );
    if ( ImGui::IsItemEdited () && !esc ) {
        d->find_state = PANEL_QD_HEX_FIND_NONE;
        d->find_error = NULL;
        d->hit_len = 0;
    }
    qhx_tip ( _ ( "Hex bytes (A5 16, 0xA5) or text in quotation marks (\"HELLO\"). Enter or F3 finds the next match, Shift+F3 the previous one." ) );
    ImGui::SameLine ( 0.0f, rg );
    const bool prev = ui_button_icon_sized ( "##qd_hex_find_prev", ICON_LC_CHEVRON_UP, UI_BUTTON_DEFAULT, ImVec2 ( s, s ) );
    qhx_tip ( _ ( "Previous match (Shift+F3)" ) );
    ImGui::SameLine ( 0.0f, rg );
    const bool next = ui_button_icon_sized ( "##qd_hex_find_next", ICON_LC_CHEVRON_DOWN, UI_BUTTON_DEFAULT, ImVec2 ( s, s ) );
    qhx_tip ( _ ( "Next match (F3)" ) );

    if ( esc ) {
        memcpy ( d->find_buf, keep, sizeof ( keep ) );
        panel_qd_hex_find_hide ( d );
        c->skip_keys = true;
        return;
    }
    if ( enter || prev || next ) {
        if ( panel_qd_hex_find_next ( d, c->doc, c->jp, prev ) ) c->scroll = true;
        if ( enter ) {
            d->find_focus = true;
            c->skip_keys = true;
        }
    }

    const char *msg = NULL;
    ImU32 col = ui_col ( UI_COL_TEXT_SECONDARY );
    if ( d->find_state == PANEL_QD_HEX_FIND_WRAPPED ) msg = _ ( "Search continued from the other end of the image" );
    if ( d->find_state == PANEL_QD_HEX_FIND_NOT_FOUND ) {
        msg = _ ( "Not found" );
        col = ui_col ( UI_COL_AMBER );
    }
    if ( d->find_state == PANEL_QD_HEX_FIND_INVALID && d->find_error ) {
        msg = _ ( d->find_error );
        col = ui_col ( UI_COL_RED_TEXT );
    }
    if ( !msg ) return;
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const ImVec2 ts = ImGui::CalcTextSize ( msg );
    ImGui::PopFont ();
    if ( fw + 2.0f * ( s + rg ) + ui_px ( UI_GROUP_GAP ) + ts.x > w ) {
        qhx_note ( col, msg );
        return;
    }
    ImGui::SameLine ( 0.0f, ui_px ( UI_GROUP_GAP ) );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::GetWindowDrawList ()->AddText ( ImVec2 ( p.x, floorf ( p.y + ( s - ts.y ) * 0.5f ) ), col, msg );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( ts.x, s ) );
}


/**
 * @brief Klávesy panelu: Ctrl+F, F3 a Shift+F3 (i z textového pole), pohyb a editace přes model.
 *
 * Klávesy si pohled přivlastní (panel_keys_claim()): jinak by šipka bez položky
 * navigace přenesla navigaci ImGui na tlačítko lišty, Enter by ho pak stiskl
 * a viditelný kurzor navigace by po přepnutí vzal klávesy i panelu Track
 * (bug 2026-12-16-003). V editaci patří pohledu i Tab, Enter a Esc a kurzor
 * navigace se skryje jako v Hexdumpu disket (bug 2026-12-14-009).
 *
 * @param c         Kontext.
 * @param page_rows Počet celých viditelných řádků.
 */
static void qhx_keys ( st_QHX_CTX *c, int page_rows )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    const ImGuiIO &io = ImGui::GetIO ();
    if ( !panel_keys_focus_ok ( ImGuiFocusedFlags_RootAndChildWindows ) ) return;
    if ( ImGui::IsKeyPressed ( ImGuiKey_F, false ) && mzdisk_frame_is_shortcut_chord ( io.KeyCtrl, io.KeyAlt ) ) {
        panel_qd_hex_find_show ( d );
        return;
    }
    if ( ImGui::IsKeyPressed ( ImGuiKey_F3, true ) && !io.KeyCtrl && !io.KeyAlt ) {
        if ( panel_qd_hex_find_next ( d, c->doc, c->jp, io.KeyShift ) ) c->scroll = true;
        return;
    }

    if ( c->skip_keys || !panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ) ) return;
    if ( d->edit_mode ) ImGui::SetNavCursorVisible ( false );
    static const ImGuiKey owned[] = { ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
                                      ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_Home, ImGuiKey_End,
                                      ImGuiKey_Tab, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Escape };
    const int n_edit = 4;       /* poslední klávesy pole patří pohledu jen v editaci */
    const int n = (int) ( sizeof ( owned ) / sizeof ( owned[0] ) );
    panel_keys_claim ( ImGui::GetID ( "##qd_hex_keys" ), owned, d->edit_mode ? n : n - n_edit );
    st_HEXDUMP_KEYS k;
    hex_keys_collect ( &k );
    const uint32_t before = d->cursor;
    /* kurzor na kraji, který se klávesou ani zápisem znaku nepohne, hlásí model přes scroll_to_cursor */
    if ( panel_qd_hex_handle_keys ( d, &k, page_rows, c->jp ) == PANEL_QD_HEX_KEY_SAVE ) c->save = true;
    if ( d->cursor != before ) c->scroll = true;
}


/**
 * @brief Pohled: rám, záhlaví, řádky (offset, bajty, znaky), nález, změněné bajty a kurzor; klik přesune kurzor.
 *
 * Klik určí i sloupec kurzoru: za ním jde vodorovný posuv a v editaci se
 * do něj píše. V editaci má kurzor obrys s výplní aktivní číslice a změněné
 * bajty jsou jantarové s podtržením. Obojí je jako v Hexdumpu disket
 * (`render_view()` v panel_hexdump_imgui.cpp). Stejně jako tam se v úzké
 * ploše řádky i popisky záhlaví posouvají vodorovně a posuv jde za kurzorem
 * (panel_hexdump_view_fit(), hex_view_follow_x()).
 *
 * @param d     Model.
 * @param data  Ukazované bajty (panel_qd_hex_bytes()), délka `d->file_size`.
 * @param jp    Japonská sada znaků.
 * @param V     Rozvržení.
 * @param max_w Největší šířka rámu (plocha bez inspektoru).
 * @param max_h Nejvyšší výška rámu.
 * @param scroll true = posunout řádky na kurzor (svisle i vodorovně).
 */
static void qhx_view ( st_PANEL_QD_HEX_DATA *d, const uint8_t *data, bool jp, const st_QHX_LAYOUT *V, float max_w, float max_h,
                       bool scroll )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float bw = ui_border_px ();
    const uint32_t lines = panel_qd_hex_line_count ( d );
    const st_PANEL_HEXDUMP_VIEW_FIT fit = qhx_fit ( d, V, max_w, max_h );
    const float rows_h = fit.rows_h;
    const float frame_h = V->header_h + fit.child_h + bw;
    const ImVec2 fmax ( o.x + fit.frame_w, o.y + frame_h );

    const ImVec2 rows_o ( o.x, o.y + V->header_h );
    ImGui::SetCursorScreenPos ( rows_o );
    ImGui::PushStyleVar ( ImGuiStyleVar_ScrollbarSize, ui_px ( QHX_SCROLLBAR_W ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( 0.0f, 0.0f ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( 0.0f, 0.0f ) );
    ImGui::BeginChild ( "##qd_hex_rows", ImVec2 ( fit.frame_w - bw, fit.child_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoBackground
                        | ( fit.hscroll ? ImGuiWindowFlags_AlwaysHorizontalScrollbar : ImGuiWindowFlags_None ) );
    ImDrawList *rdl = ImGui::GetWindowDrawList ();
    ImGuiWindow *rw = ImGui::GetCurrentWindow ();
    const ImVec2 base = ImGui::GetCursorScreenPos ();
    const float sx = fit.hscroll ? ImGui::GetScrollX () : 0.0f;
    const ImVec2 c0 ( o.x - sx, o.y );              /* levý horní roh neposunutého rámu: od něj se měří sloupce */
    const ImRect inner = rw->InnerRect;             /* řádky bez posuvníků */
    s_test_view.frame = ImGui::GetFrameCount ();
    s_test_view.ascii_x = c0.x + V->x_asc;
    s_test_view.ascii_end_x = c0.x + V->x_asc + V->char_w * (float) PANEL_QD_HEX_COLS;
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
        const float ry = m.y - base.y;
        int col = -1;
        bool in_ascii = false;
        for ( int c = 0; c < PANEL_QD_HEX_COLS; c++ ) {
            const float x = c0.x + qhx_byte_x ( V, c );
            if ( m.x >= x && m.x < x + V->byte_w ) col = c;
        }
        if ( col < 0 && m.x >= c0.x + V->x_asc && m.x < c0.x + V->x_asc + V->char_w * PANEL_QD_HEX_COLS ) {
            col = (int) ( ( m.x - c0.x - V->x_asc ) / V->char_w );
            in_ascii = true;
        }
        if ( col >= 0 && ry >= 0.0f ) {
            const uint64_t idx = (uint64_t) ( ry / V->row_h ) * PANEL_QD_HEX_COLS + (uint64_t) col;
            if ( idx < d->file_size ) {
                if ( ImGui::IsMouseClicked ( ImGuiMouseButton_Left ) ) {
                    d->cursor = (uint32_t) idx;
                    d->cursor_low_nibble = false;
                    d->cursor_in_ascii = in_ascii;
                    clicked = true;
                }
                if ( ImGui::IsWindowHovered ( ImGuiHoveredFlags_ForTooltip ) ) {
                    char tip[160], foff_text[PANEL_QD_OFFSET_MAX], toff_text[PANEL_QD_OFFSET_MAX];
                    uint32_t toff = 0;
                    panel_qd_offset_text ( (uint32_t) idx, foff_text, sizeof ( foff_text ) );
                    if ( panel_qd_hex_track_offset ( d, (uint32_t) idx, &toff ) ) {
                        snprintf ( tip, sizeof ( tip ), _ ( "File offset %s\nTrack offset %s\nValue %02Xh  %u" ), foff_text,
                                   panel_qd_offset_text ( toff, toff_text, sizeof ( toff_text ) ), data[idx], data[idx] );
                    } else {
                        snprintf ( tip, sizeof ( tip ), _ ( "File offset %s\nQDF header\nValue %02Xh  %u" ), foff_text,
                                   data[idx], data[idx] );
                    }
                    ui_tooltip_show ( tip );
                }
            }
        }
    }
    if ( scroll && lines > 0 ) {
        const float cy = (float) ( d->cursor / PANEL_QD_HEX_COLS ) * V->row_h;
        const float sy = ImGui::GetScrollY ();
        if ( cy < sy ) ImGui::SetScrollY ( cy );
        else if ( cy + V->row_h > sy + rows_h ) ImGui::SetScrollY ( cy + V->row_h - rows_h * 0.5f );
    }
    {
        const int col = (int) ( d->cursor % PANEL_QD_HEX_COLS );
        st_HEX_VIEW_CURSOR vc;
        vc.pos = d->cursor;
        vc.ascii = d->cursor_in_ascii;
        vc.low_nibble = d->cursor_low_nibble;
        vc.edit = d->edit_mode;
        vc.clicked = clicked;
        vc.cell_hex.x0 = qhx_byte_x ( V, col );
        vc.cell_hex.x1 = vc.cell_hex.x0 + V->byte_w;
        vc.cell_asc.x0 = V->x_asc + V->char_w * (float) col;
        vc.cell_asc.x1 = vc.cell_asc.x0 + V->char_w;
        hex_view_follow_x ( &vc, &fit, scroll );
        s_test_view.cell_hex = ImVec2 ( c0.x + vc.cell_hex.x0, c0.x + vc.cell_hex.x1 );
        s_test_view.cell_asc = ImVec2 ( c0.x + vc.cell_asc.x0, c0.x + vc.cell_asc.x1 );
    }
    /* posunuté řádky nesmí kreslit přes levý okraj rámu */
    rdl->PushClipRect ( ImVec2 ( o.x + bw, inner.Min.y ), inner.Max, true );

    const bool mono = UiPushMono ();
    const float fs = ImGui::GetFontSize ();
    const float ty_off = floorf ( ( V->row_h - fs ) * 0.5f );
    const ImU32 c_text = ui_col ( UI_COL_TEXT );
    const ImU32 c_sec = ui_col ( UI_COL_TEXT_SECONDARY );
    const ImU32 c_zero = panel_map_rgb ( PANEL_HEXDUMP_COL_ZERO );
    const ImU32 c_accent = ui_col ( UI_COL_ACCENT );
    const ImU32 c_amber = ui_col ( UI_COL_AMBER );
    const float lw = ui_px ( UI_ACCENT_LINE_W );
    const uint32_t cur_line = d->cursor / PANEL_QD_HEX_COLS;
    ImGuiListClipper clipper;
    clipper.Begin ( (int) lines, V->row_h );
    while ( clipper.Step () ) {
        for ( int line = clipper.DisplayStart; line < clipper.DisplayEnd; line++ ) {
            const float y = ImGui::GetCursorScreenPos ().y;
            const float tyl = y + ty_off;
            if ( line & 1 ) {
                rdl->AddRectFilled ( ImVec2 ( o.x + bw, y ), ImVec2 ( fmax.x - bw, y + V->row_h ), panel_map_rgb ( QHX_COL_ZEBRA ) );
            }
            rdl->AddRectFilled ( ImVec2 ( c0.x + V->x_line, y ), ImVec2 ( c0.x + V->x_line + bw, y + V->row_h ), ui_col ( UI_COL_BORDER ) );
            char addr[16];
            panel_qd_hex_line_label ( d, (uint32_t) line, addr, sizeof ( addr ) );
            rdl->AddText ( ImVec2 ( c0.x + V->x_off, tyl ), (uint32_t) line == cur_line ? c_text : c_sec, addr );
            const uint32_t n = panel_qd_hex_line_bytes ( d, (uint32_t) line );
            for ( uint32_t col = 0; col < n; col++ ) {
                const uint32_t idx = (uint32_t) line * PANEL_QD_HEX_COLS + col;
                const uint8_t v = data[idx];
                const bool is_cursor = ( idx == d->cursor );
                const float cx = c0.x + qhx_byte_x ( V, (int) col );
                const float ax = c0.x + V->x_asc + V->char_w * (float) col;
                const bool changed = d->edit_mode && v != d->edit_orig[idx];
                const bool hit = d->find_open && d->hit_len > 0 && idx >= d->hit_off && idx - d->hit_off < d->hit_len;
                const bool nib = is_cursor && d->edit_mode && !d->cursor_in_ascii;
                const ImVec2 ba ( cx, y ), bb ( cx + V->byte_w, y + V->row_h );     /* buňka bajtu */
                const ImVec2 aa ( ax, y ), ab ( ax + V->char_w, y + V->row_h );     /* buňka znaku */
                const float tw = V->adv * 2.0f;
                const float tx = cx + floorf ( ( V->byte_w - tw ) * 0.5f );
                if ( hit ) {
                    rdl->AddRectFilled ( ba, bb, ui_col ( UI_COL_SELECTED ) );
                    rdl->AddRectFilled ( aa, ab, ui_col ( UI_COL_SELECTED ) );
                }
                ImU32 col_b = changed ? c_amber : ( v == 0x00 ) ? c_zero : ( ( v >= 0x20 && v <= 0x7E ) ? c_text : c_sec );
                if ( is_cursor && !d->edit_mode ) {
                    rdl->AddRectFilled ( ba, bb, ui_col ( UI_COL_ACCENT_FILL ) );
                    col_b = ui_col ( UI_COL_ON_ACCENT );
                }
                char hx[4];
                snprintf ( hx, sizeof ( hx ), "%02X", v );
                if ( nib ) {
                    /* aktivní číslice = výplň uvnitř obrysu s mezerou 1 px (obrys leží na středu hrany) */
                    const float in = ceilf ( 0.5f + lw * 0.5f ) + ui_px ( 1.0f );
                    const float split = floorf ( tx + V->adv + 0.5f );
                    const bool low = d->cursor_low_nibble;
                    rdl->AddRectFilled ( ImVec2 ( low ? split : ba.x + in, ba.y + in ), ImVec2 ( low ? bb.x - in : split, bb.y - in ),
                                         ui_col ( UI_COL_ACCENT_FILL ) );
                    const char d0[2] = { hx[0], '\0' }, d1[2] = { hx[1], '\0' };
                    rdl->AddText ( ImVec2 ( tx, tyl ), low ? col_b : ui_col ( UI_COL_ON_ACCENT ), d0 );
                    rdl->AddText ( ImVec2 ( tx + V->adv, tyl ), low ? ui_col ( UI_COL_ON_ACCENT ) : col_b, d1 );
                } else {
                    rdl->AddText ( ImVec2 ( tx, tyl ), col_b, hx );
                }
                if ( is_cursor && d->edit_mode ) rdl->AddRect ( ba, bb, c_accent, 0.0f, nib ? lw : bw );
                if ( changed ) rdl->AddRectFilled ( ImVec2 ( tx, bb.y - lw ), ImVec2 ( tx + tw, bb.y ), c_amber );
                char cb[8];
                const bool printable = panel_qd_hex_char ( v, jp, cb );
                const float gw = ImGui::CalcTextSize ( cb ).x;
                rdl->AddText ( ImVec2 ( ax + floorf ( ( V->char_w - gw ) * 0.5f ), tyl ), changed ? c_amber : printable ? c_text : c_zero, cb );
                if ( changed ) rdl->AddRectFilled ( ImVec2 ( ax, ab.y - lw ), ab, c_amber );
                if ( is_cursor ) rdl->AddRect ( aa, ab, c_accent, 0.0f, d->edit_mode && d->cursor_in_ascii ? lw : bw );
            }
            ImGui::Dummy ( ImVec2 ( fit.content_w, V->row_h ) );
        }
    }
    clipper.End ();
    UiPopMono ( mono );
    rdl->PopClipRect ();
    ImGui::EndChild ();
    ImGui::PopStyleVar ( 3 );

    /* záhlaví až po řádcích: posuv snímku zná jen jejich okno; podklad drží na rámu, popisky se posouvají */
    const int cur_col = (int) ( d->cursor % PANEL_QD_HEX_COLS );
    const float r = ui_px ( UI_RADIUS_CONTROL );
    dl->AddRectFilled ( o, ImVec2 ( fmax.x, o.y + V->header_h ), ui_col ( UI_COL_RAISED ), r, ImDrawFlags_RoundCornersTop );
    dl->AddRectFilled ( ImVec2 ( o.x, o.y + V->header_h - bw ), ImVec2 ( fmax.x, o.y + V->header_h ), ui_col ( UI_COL_BORDER ) );
    dl->PushClipRect ( ImVec2 ( o.x + bw, o.y ), ImVec2 ( fmax.x - bw, o.y + V->header_h ), true );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float ty = floorf ( o.y + ( V->header_h - ImGui::GetFontSize () ) * 0.5f );
    dl->AddText ( ImVec2 ( c0.x + V->x_off, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), _ ( "OFFSET" ) );
    dl->AddText ( ImVec2 ( c0.x + V->x_asc, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), "ASCII" );
    ImGui::PopFont ();
    ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
    ty = floorf ( o.y + ( V->header_h - ImGui::GetFontSize () ) * 0.5f );
    for ( int c = 0; c < PANEL_QD_HEX_COLS; c++ ) {
        char t[4];
        snprintf ( t, sizeof ( t ), "%02X", c );
        const float tw = ImGui::CalcTextSize ( t ).x;
        dl->AddText ( ImVec2 ( c0.x + qhx_byte_x ( V, c ) + floorf ( ( V->byte_w - tw ) * 0.5f ), ty ),
                      ui_col ( c == cur_col ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY ), t );
    }
    ImGui::PopFont ();
    dl->PopClipRect ();
    s_test_view.head_ascii_x = c0.x + V->x_asc;

    dl->AddRect ( o, fmax, ui_col ( UI_COL_BORDER ), r, 0, bw );
    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( fit.frame_w, frame_h ) );
}


/**
 * @brief Řádek inspektoru: popisek vedlejší barvou, hodnota (mono 14 px), volitelný doplněk vedlejší barvou.
 * @param label     Přeložený popisek.
 * @param value     Hodnota.
 * @param extra     Doplněk; NULL = nic.
 * @param mono      true = hodnota neproporcionálním písmem, jinak písmem UI vedlejší barvou (slovní poznámka).
 */
static void qhx_insp_row ( const char *label, const char *value, const char *extra, bool mono )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( QHX_INSP_ROW_H );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const ImVec2 ls = ImGui::CalcTextSize ( label );
    dl->AddText ( ImVec2 ( p.x, floorf ( p.y + ( h - ls.y ) * 0.5f ) ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
    ImGui::PopFont ();
    ImGui::PushFont ( mono ? ui_font_mono () : NULL, QHX_INSP_VALUE_FONT );
    const ImVec2 vs = ImGui::CalcTextSize ( value );
    const float vx = p.x + ui_px ( QHX_INSP_VALUE_X );
    const float y = floorf ( p.y + ( h - vs.y ) * 0.5f );
    dl->AddText ( ImVec2 ( vx, y ), ui_col ( mono ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY ), value );
    if ( extra && *extra ) {
        dl->AddText ( ImVec2 ( vx + ceilf ( vs.x ) + ui_px ( UI_GROUP_GAP ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), extra );
    }
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( ui_px ( 1.0f ), h ) );
}


/**
 * @brief Popisek oddílu inspektoru (verzálky jako Block Map) s mezerou.
 * @param text  Přeložený popisek.
 * @param first true = první oddíl.
 */
static void qhx_insp_caption ( const char *text, bool first )
{
    if ( !first ) ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_GROUP_GAP ) ) );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = panel_map_draw_caption ( ImGui::GetWindowDrawList (), p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ImGui::GetTextLineHeight () ) );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
}


/**
 * @brief Inspektor kurzoru: offset souboru, offset stopy (nebo hlavička QDF), hodnota a znak.
 * @param d    Model.
 * @param data Ukazované bajty (panel_qd_hex_bytes()).
 * @param jp   Japonská sada znaků.
 * @param w    Šířka.
 * @param h    Výška.
 */
static void qhx_inspector ( const st_PANEL_QD_HEX_DATA *d, const uint8_t *data, bool jp, float w, float h )
{
    const float pad = ui_px ( QHX_INSP_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, ui_col ( UI_COL_CARD ) );
    ImGui::PushStyleColor ( ImGuiCol_Border, ui_col ( UI_COL_BORDER ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( UI_RADIUS_CONTROL ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::BeginChild ( "##qd_hex_inspector", ImVec2 ( w, h ), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoNavInputs );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    char a[48], b[48];
    qhx_insp_caption ( _ ( "Cursor" ), true );
    panel_qd_offset_text ( d->cursor, a, sizeof ( a ) );
    snprintf ( b, sizeof ( b ), "%u", (unsigned) d->cursor );
    qhx_insp_row ( _ ( "File offset" ), a, b, true );
    uint32_t t = 0;
    if ( panel_qd_hex_track_offset ( d, d->cursor, &t ) ) {
        panel_qd_offset_text ( t, a, sizeof ( a ) );
        snprintf ( b, sizeof ( b ), "%u", (unsigned) t );
        qhx_insp_row ( _ ( "Track offset" ), a, b, true );
    } else {
        qhx_insp_row ( _ ( "Track offset" ), _ ( "QDF header" ), NULL, false );
    }
    qhx_insp_caption ( _ ( "Value" ), false );
    if ( d->cursor < d->file_size ) {
        const uint8_t v = data[d->cursor];
        snprintf ( a, sizeof ( a ), "0x%02X", v );
        qhx_insp_row ( _ ( "Hex" ), a, NULL, true );
        snprintf ( a, sizeof ( a ), "%u", (unsigned) v );
        qhx_insp_row ( _ ( "Dec" ), a, NULL, true );
        char cb[8];
        if ( panel_qd_hex_char ( v, jp, cb ) ) qhx_insp_row ( _ ( "Char" ), cb, NULL, true );
        else qhx_insp_row ( _ ( "Char" ), _ ( "non-printable" ), NULL, false );
    }
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );
}


/**
 * @brief Převezme uvolněnou akci do výsledku snímku (provede ji rám).
 * @param c    Kontext.
 * @param kind Akce; NONE a LEAVE rám nezajímají (konec editace už proběhl).
 * @param tab  Cílový panel při PANEL_QD_HEX_PENDING_TAB.
 */
static void qhx_release ( st_QHX_CTX *c, en_PANEL_QD_HEX_PENDING kind, int tab )
{
    if ( kind == PANEL_QD_HEX_PENDING_NONE || kind == PANEL_QD_HEX_PENDING_LEAVE ) return;
    c->fr.released = kind;
    c->fr.released_tab = tab;
}


/**
 * @brief Dotaz na neuloženou editaci pro čekající akci modelu.
 *
 * Save copy otevře souborový dialog a akce čeká dál na jeho výsledek. Reload
 * má jen Discard a Cancel (uživatel chce obsah souboru, RB8 plánu etapy B).
 *
 * @param c Kontext.
 */
static void qhx_pending_modal ( st_QHX_CTX *c )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    if ( d->pending == PANEL_QD_HEX_PENDING_NONE || d->saving ) return;
    const char *title = _ ( "Unsaved Changes" );
    bool open = true;
    int tab = -1;
    if ( d->pending == PANEL_QD_HEX_PENDING_RELOAD ) {
        st_MZDISK_DLG_CONFIRM q;
        memset ( &q, 0, sizeof ( q ) );
        q.title = title;
        q.text = _ ( "The edited copy has unsaved changes. Discard them and reload the image?" );
        q.confirm_label = _L ( "Discard" );
        q.destructive = true;
        const int r = mzdisk_dlg_confirm ( "qd_hex_discard", &open, &q );
        if ( r == 1 ) {
            const en_PANEL_QD_HEX_PENDING kind = panel_qd_hex_pending_discard ( d, &tab );
            qhx_release ( c, kind, tab );
        }
        if ( r == 0 ) panel_qd_hex_pending_cancel ( d );
        return;
    }
    const char *text = _ ( "The edited copy has unsaved changes. Save it to another file before continuing?" );
    const char *l_discard = _L ( "Discard" );
    const char *l_save = _L ( "Save copy..." );
    const int r = mzdisk_dlg_unsaved ( "qd_hex_unsaved", &open, title, text, NULL, NULL, 0, l_discard, l_save, NULL );
    if ( r == MZDISK_DLG_UNSAVED_DISCARD ) {
        const en_PANEL_QD_HEX_PENDING kind = panel_qd_hex_pending_discard ( d, &tab );
        qhx_release ( c, kind, tab );
    } else if ( r == MZDISK_DLG_UNSAVED_CANCEL ) {
        panel_qd_hex_pending_cancel ( d );
    } else if ( r == MZDISK_DLG_UNSAVED_SAVE ) {
        /* modál po Save zůstává otevřený: zavřít ho hned, další snímek ho už nekreslí */
        open = false;
        (void) mzdisk_dlg_unsaved ( "qd_hex_unsaved", &open, title, text, NULL, NULL, 0, l_discard, l_save, NULL );
        c->save = true;
    }
}


/**
 * @brief Save copy: otevření souborového dialogu a uložení po potvrzení cíle.
 *
 * Dialog má vlastní titulek, aby se nepletl s File > Save Copy As, které ukládá
 * obraz bez rozpracované editace. Cíl se kontroluje těsně před zápisem (mezitím
 * se mohlo otevřít další okno). Zrušený nebo neotevřený dialog zruší i čekající akci; editace zůstane.
 *
 * @param c Kontext.
 */
static void qhx_save_copy ( st_QHX_CTX *c )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    if ( c->save && panel_qd_hex_edit_dirty ( d ) && !d->saving ) {
        const char *ext = panel_qd_maint_format_ext ( d->format );
        char name[PANEL_QD_MAINT_PATH_MAX];
        panel_qd_maint_copy_file_name ( c->s->filepath, PANEL_QD_HEX_COPY_SUFFIX, ext, name, sizeof ( name ) );
        mzdisk_file_dialog_open_save ( c->copy_key, _ ( "Save edited copy as" ), ext, name, c->cfg );
        d->saving = true;
    }
    if ( !d->saving ) return;
    std::string path;
    const int r = mzdisk_file_dialog_poll_save ( c->copy_key, c->cfg, &path );
    if ( r < 0 && ImGuiFileDialog::Instance ()->IsOpened ( c->copy_key ) ) return;
    if ( r != 1 ) {
        panel_qd_hex_pending_cancel ( d );
        return;
    }
    static st_PANEL_QD_MAINT_SAVED saved;       /* velká struktura s cestami, platí jen pro tento pokus */
    en_PANEL_QD_HEX_PENDING released = PANEL_QD_HEX_PENDING_NONE;
    int tab = -1;
    const en_MZDSK_QD_RES res = panel_qd_hex_save_copy ( d, mzdisk_session_check_target ( c->mgr, c->s, path.c_str () ),
                                                         path.c_str (), c->s->filepath, &saved, &released, &tab );
    qhx_op ( c, N_ ( "Save copy" ), res == MZDSK_QD_OK );
    if ( res != MZDSK_QD_OK && c->err ) {
        char txt[PANEL_QD_MAINT_PATH_MAX * 2 + 256];
        panel_qd_maint_saved_failure_text ( &saved, txt, sizeof ( txt ) );
        mzdisk_dlg_error_set_text ( c->err, N_ ( "Save copy failed" ), path.c_str (), txt,
                                    res == MZDSK_QD_ERR_SAME_PATH ? N_ ( "Choose another file name." ) : NULL );
    }
    qhx_release ( c, released, tab );
}


/**
 * @brief Export range: formulář From a Length, souborový dialog a zápis.
 * @param c Kontext.
 */
static void qhx_export ( st_QHX_CTX *c )
{
    st_PANEL_QD_HEX_DATA *d = c->d;
    if ( d->export_open ) {
        const char *labels[2] = { _ ( "From" ), _ ( "Length" ) };
        const char *hint = d->offsets == PANEL_QD_HEX_OFF_TRACK ? _ ( "Track offset. Decimal, or hexadecimal with 0x or h." )
                                                                : _ ( "File offset. Decimal, or hexadecimal with 0x or h." );
        const float fw = ui_px ( 280.0f );
        if ( mzdisk_dlg_form_begin ( "qd_hex_range", &d->export_open, _ ( "Export range" ), labels, 2, fw ) ) {
            ui_form_row ( labels[0] );
            bool submit = qhx_input ( "##qd_range_from", "", d->export_from, sizeof ( d->export_from ), fw );
            ui_form_hint ( hint );
            ui_form_row ( labels[1] );
            submit |= qhx_input ( "##qd_range_len", "", d->export_len, sizeof ( d->export_len ), fw );
            uint32_t from = 0, len = 0;
            const char *why = panel_qd_hex_export_check ( d, &from, &len );
            if ( mzdisk_dlg_form_end ( why ? _ ( why ) : NULL, _L ( "Export..." ), !why, submit ) == 1 && !why ) {
                d->export_off = from;
                d->export_count = len;
                char suffix[24], name[PANEL_QD_MAINT_PATH_MAX];
                uint32_t shown = from;
                if ( d->offsets == PANEL_QD_HEX_OFF_TRACK ) (void) panel_qd_hex_track_offset ( d, from, &shown );
                snprintf ( suffix, sizeof ( suffix ), "-%05Xh", (unsigned) shown );
                panel_qd_maint_copy_file_name ( c->s->filepath, suffix, ".bin", name, sizeof ( name ) );
                mzdisk_file_dialog_open_save ( c->range_key, _ ( "Export range" ), ".bin,((.*))", name, c->cfg );
            }
        }
    }
    std::string path;
    if ( mzdisk_file_dialog_poll_save ( c->range_key, c->cfg, &path ) != 1 ) return;
    const en_MZDISK_TARGET target = mzdisk_session_check_target ( c->mgr, c->s, path.c_str () );
    const en_MZDSK_QD_RES res = panel_qd_hex_export_bytes ( panel_qd_hex_bytes ( d, c->doc ), d->file_size, d->export_off,
                                                            d->export_count, target, path.c_str () );
    qhx_op ( c, N_ ( "Export range" ), res == MZDSK_QD_OK );
    if ( res != MZDSK_QD_OK && c->err ) {
        const char *why = target != MZDISK_TARGET_OK ? mzdisk_dlg_target_reason ( target ) : mzdisk_dlg_qd_res_reason ( res );
        mzdisk_dlg_error_set_reason ( c->err, N_ ( "Export range failed" ), path.c_str (), why,
                                      target != MZDISK_TARGET_OK ? N_ ( "Choose another file name." ) : NULL );
    }
}


extern "C" st_PANEL_QD_HEX_FRAME panel_qd_hex_render ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, bool name_jp,
                                                       st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                       st_MZDISK_CONFIG *cfg, st_MZDISK_ERROR_DIALOG *err )
{
    st_QHX_CTX c;
    c.d = d;
    c.doc = doc;
    c.jp = name_jp;
    c.mgr = mgr;
    c.s = s;
    c.cfg = cfg;
    c.err = err;
    c.save = false;
    c.scroll = false;
    c.skip_keys = false;
    memset ( &c.fr, 0, sizeof ( c.fr ) );
    c.fr.released = PANEL_QD_HEX_PENDING_NONE;
    c.fr.released_tab = -1;
    if ( !d || !s || !cfg ) return c.fr;
    const std::string id = std::to_string ( (unsigned long long) s->id );
    c.copy_key = "QdHexCopyDlg-" + id;
    c.range_key = "QdHexRangeDlg-" + id;

    (void) panel_qd_hex_load ( d, doc );
    if ( !doc || !d->is_loaded || d->file_size == 0 ) {
        ImGui::TextDisabled ( "%s", _ ( "No Quick Disk data." ) );
        return c.fr;
    }
    const float avail_w = ImGui::GetContentRegionAvail ().x;
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );

    qhx_toolbar ( &c );
    qhx_find_row ( &c );
    if ( panel_qd_hex_edit_stale ( d, doc ) ) {
        ui_gap ( UI_ROW_GAP );
        (void) ui_notice_bar ( "qd_hex_stale", _ ( "The copy has the earlier state of the image. The image changed after editing started." ),
                               NULL, NULL );
    }
    ui_gap ( QHX_BODY_GAP );

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const float body_h = floorf ( ImGui::GetContentRegionAvail ().y );
    st_QHX_LAYOUT V;
    qhx_layout ( &V, panel_qd_hex_offset_digits ( d ) );
    const float iw = ui_px ( PANEL_HEXDUMP_INSPECTOR_W );
    const bool insp = panel_qd_hex_inspector_shown ( avail_w, ui_px ( PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W ), iw,
                                                     V.width + ui_px ( QHX_SCROLLBAR_W ) + ui_px ( UI_ROW_GAP ) );
    const float view_w = insp ? avail_w - iw : avail_w;
    /* stránka = celé viditelné řádky, jinak by PgUp řádek přeskočil */
    qhx_keys ( &c, (int) ( qhx_fit ( d, &V, view_w, body_h ).rows_h / ( V.row_h > 0.0f ? V.row_h : 1.0f ) ) );
    /* konec editace v liště nebo klávesou: dorovnat model na dokument dřív, než se z něj čte */
    (void) panel_qd_hex_load ( d, doc );
    if ( d->scroll_to_cursor ) {
        c.scroll = true;
        d->scroll_to_cursor = false;
    }
    const uint8_t *data = panel_qd_hex_bytes ( d, doc );
    if ( data && d->file_size > 0 ) {
        qhx_view ( d, data, name_jp, &V, view_w, body_h, c.scroll );
        if ( insp ) {
            ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( body.x + avail_w - iw ), body.y ) );
            qhx_inspector ( d, data, name_jp, iw, body_h );
        }
    }
    ImGui::PopStyleVar ();
    hex_keys_tab_ends_field ();
    ImGui::PopItemFlag ();

    qhx_export ( &c );
    qhx_pending_modal ( &c );
    qhx_save_copy ( &c );
    c.fr.wants_text_input = panel_qd_hex_wants_text_input ( d );
    return c.fr;
}
