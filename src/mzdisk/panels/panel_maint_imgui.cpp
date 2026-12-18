/**
 * @file panel_maint_imgui.cpp
 * @brief Sdílený render stránky Maintenance: karta operace, řádek výsledku (i mimo kartu), log a neurčitý průběh.
 *
 * Viz panel_maint_imgui.h. Vzhled podle `d3-maint.spec.md` (dávka D3):
 * karta UI_COL_CARD s okrajem UI_COL_BORDER a odsazením 16 px, nadpis Inter
 * 16 px regular, popis vedlejší barvou, tlačítko UI_BUTTON_DEFAULT vpravo
 * nahoře, log JetBrains Mono 14 px v rámečku UI_COL_PANEL. Jen tokeny uikit
 * a ui_px(), žádné barevné literály.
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
#include "bg_job.h"
#include "dialogs.h"
#include "i18n.h"
}

#include "panels/panel_maint_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Mezera mezi nadpisem a popisem při nadpisu přes víc řádků (logické px). */
#define PANEL_MAINT_TITLE_GAP 4.0f


/**
 * @brief Zakázané tlačítko karty podle spec d3-busy: výplň beze změny, okraj UI_COL_BORDER, text UI_COL_TEXT_DISABLED.
 *
 * uikit kreslí zakázané tlačítko průhledností stylu (BeginDisabled,
 * style.DisabledAlpha), která ztlumí i výplň a okraj; spec chce plné barvy
 * tokenů. Tlačítko se proto kreslí tady (uikit se nemění): prvek se stejnou
 * velikostí a ID jako ui_button_icon() bez ikony, výplň UI_COL_RAISED
 * (jako UI_BUTTON_DEFAULT v klidu), okraj UI_COL_BORDER tloušťky
 * ui_border_px(), popisek (bez části od "##") na střed. Barvy jdou přímo
 * jako ImU32 tokeny, ne přes ui_col(), aby je alfa stylu neztlumila.
 * Prvek se přidá uvnitř BeginDisabled (nereaguje na vstup ani navigaci).
 *
 * @param label Popisek ve tvaru z _L() (část od "##" je ID).
 * @param w     Šířka tlačítka (px, už přepočtená přes ui_px()).
 * @pre Uvnitř okna karty, kurzor na levém horním rohu tlačítka.
 * @post Kurzor je za tlačítkem jako po ui_button_icon().
 */
static void maint_button_disabled ( const char *label, float w )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;

    const ImGuiID id = window->GetID ( label );
    const ImVec2 label_size = ImGui::CalcTextSize ( label, NULL, true );
    const float bw = floorf ( w );
    const float bh = ui_px ( UI_CONTROL_H );
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb ( pos, ImVec2 ( pos.x + bw, pos.y + bh ) );
    float base_y = ( bh - ImGui::GetFontSize () ) * 0.5f;
    if ( base_y < 0.0f ) base_y = 0.0f;

    ImGui::BeginDisabled ( true );
    ImGui::ItemSize ( bb.GetSize (), base_y );
    const bool visible = ImGui::ItemAdd ( bb, id );
    ImGui::EndDisabled ();
    if ( !visible ) return;

    const float rounding = ui_px ( UI_RADIUS_CONTROL );
    ImDrawList *dl = window->DrawList;
    dl->AddRectFilled ( bb.Min, bb.Max, UI_COL_RAISED, rounding );
    dl->AddRect ( bb.Min, bb.Max, UI_COL_BORDER, rounding, ui_border_px () );
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_DISABLED );
    ImGui::RenderTextClipped ( bb.Min, bb.Max, label, NULL, &label_size, ImVec2 ( 0.5f, 0.5f ), &bb );
    ImGui::PopStyleColor ();
}


/**
 * @brief Tlačítko karty: zakázané tokeny (výplň beze změny, tlumený okraj a text), ne alfou BeginDisabled.
 * @param label   Popisek ve tvaru z _L(); není NULL.
 * @param enabled false = zakázané.
 * @return true = stisknuto v tomto snímku (jen když je povolené).
 */
static bool panel_maint_button ( const char *label, bool enabled )
{
    const float w = ui_button_icon_fit_width ( label, NULL );
    if ( enabled ) return ui_button_icon ( label, NULL, UI_BUTTON_DEFAULT, w );
    /* zakázané: plné tokeny podle spec d3-busy místo ztlumení alfou */
    maint_button_disabled ( label, w );
    return false;
}


bool panel_maint_card_begin ( const char *id, const char *title, const char *desc, const char *button,
                              bool enabled )
{
    /* mezera od předchozí karty (na začátku obsahu okna ui_gap nic nedělá) */
    ui_gap ( UI_GROUP_GAP );

    const float pad = ui_px ( UI_WINDOW_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, UI_COL_CARD );
    ImGui::PushStyleColor ( ImGuiCol_Border, UI_COL_BORDER );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, 0.0f );
    (void) ImGui::BeginChild ( id, ImVec2 ( 0.0f, 0.0f ),
                               ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY
                               | ImGuiChildFlags_AlwaysUseWindowPadding,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );

    return panel_maint_card_row ( title, desc, button, enabled );
}


bool panel_maint_card_row ( const char *title, const char *desc, const char *button, bool enabled )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return false;

    const ImVec2 origin = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float ctrl_h = ui_px ( UI_CONTROL_H );
    float text_w = w;
    bool clicked = false;
    if ( button ) {
        /* tlačítko vpravo nahoře (běžné, i Format File Area - K11) */
        const float btn_w = ui_button_icon_fit_width ( button, NULL );
        ImGui::SetCursorScreenPos ( ImVec2 ( origin.x + w - btn_w, origin.y ) );
        clicked = panel_maint_button ( button, enabled );
        /* šířka textu vlevo: nejvýš k mezeře před tlačítkem */
        text_w = w - btn_w - ui_px ( UI_GROUP_GAP );
    }
    if ( text_w < 1.0f ) text_w = 1.0f;

    /* nadpis: Inter 16 px regular hlavní barvou, svisle vystředěný na řádku tlačítka */
    const float fs = ImGui::GetFontSize ();
    ImGui::SetCursorScreenPos ( ImVec2 ( origin.x, origin.y + floorf ( ( ctrl_h - fs ) * 0.5f ) ) );
    ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + text_w );
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT );
    ImGui::TextUnformatted ( title );
    ImGui::PopStyleColor ();
    ImGui::PopTextWrapPos ();
    float bottom = ImGui::GetItemRectMax ().y;

    /* popis vedlejší barvou, zalomený do PANEL_MAINT_DESC_FRAC šířky karty */
    if ( desc && *desc ) {
        float desc_w = floorf ( w * PANEL_MAINT_DESC_FRAC );
        if ( desc_w > text_w ) desc_w = text_w;
        float desc_y = origin.y + ctrl_h;
        if ( desc_y < bottom + ui_px ( PANEL_MAINT_TITLE_GAP ) ) desc_y = floorf ( bottom + ui_px ( PANEL_MAINT_TITLE_GAP ) );
        ImGui::SetCursorScreenPos ( ImVec2 ( origin.x, desc_y ) );
        ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + desc_w );
        ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
        ImGui::TextUnformatted ( desc );
        ImGui::PopStyleColor ();
        ImGui::PopTextWrapPos ();
        bottom = ImGui::GetItemRectMax ().y;
    }

    /* kurzor pod popisem, nejméně pod tlačítkem; nulový řádek je základ pro ui_gap() dalšího obsahu */
    if ( bottom < origin.y + ctrl_h ) bottom = origin.y + ctrl_h;
    ImGui::SetCursorScreenPos ( ImVec2 ( origin.x, bottom ) );
    ImGui::Dummy ( ImVec2 ( w, 0.0f ) );
    return clicked;
}


void panel_maint_card_end ( void )
{
    ImGui::EndChild ();
}


void panel_maint_result ( bool ok, const char *text )
{
    if ( !text ) return;
    if ( ImGui::GetCurrentWindow ()->SkipItems ) return;
    ui_gap ( UI_ROW_GAP );
    panel_maint_result_line ( ok, text );
}


void panel_maint_result_line ( bool ok, const char *text )
{
    panel_maint_result_tone ( ok ? UI_STATUS_OK : UI_STATUS_ERROR, text );
}


void panel_maint_result_tone ( en_UI_STATUS tone, const char *text )
{
    if ( !text ) return;
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;

    /* OK zeleně, WARN (nálezy) jantarově, vše ostatní jako chyba */
    ImU32 tok = UI_COL_RED_TEXT;
    const char *icon = ICON_LC_CIRCLE_X;
    if ( tone == UI_STATUS_OK ) {
        tok = UI_COL_GREEN_TEXT;
        icon = ICON_LC_CIRCLE_CHECK;
    } else if ( tone == UI_STATUS_WARN ) {
        tok = UI_COL_AMBER;
        icon = ICON_LC_TRIANGLE_ALERT;
    }
    const float side = ui_px ( UI_ICON_SIZE );
    const float fs = ImGui::GetFontSize ();
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    const float line_h = ( fs > side ) ? fs : side;

    /* ikona podle tónu; bez písma ikon zůstane jen vyhrazené místo */
    (void) ui_draw_icon ( window->DrawList, ImVec2 ( pos.x, floorf ( pos.y + ( line_h - side ) * 0.5f ) ), side,
                          icon, ui_col ( tok ) );
    ImGui::Dummy ( ImVec2 ( side, line_h ) );
    ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );

    /* věta zalomená k pravému okraji obsahu okna (v kartě do šířky karty); další řádky začínají pod začátkem prvního */
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::PushStyleColor ( ImGuiCol_Text, tok );
    ImGui::TextUnformatted ( text );
    ImGui::PopStyleColor ();
    ImGui::PopTextWrapPos ();
}


void panel_maint_log ( const char *id, const char *text )
{
    if ( !id || !text || !*text ) return;
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;

    /* řádky bez koncového '\n' (ten nový řádek nepřidává) */
    const char *end = text + strlen ( text );
    if ( end > text && end[-1] == '\n' ) end--;
    int lines = 1;
    for ( const char *p = text; p < end; p++ ) {
        if ( *p == '\n' ) lines++;
    }
    const bool scrolls = lines > PANEL_MAINT_LOG_MAX_LINES;
    const int shown = scrolls ? PANEL_MAINT_LOG_MAX_LINES : lines;

    ui_gap ( UI_ROW_GAP );

    /* JetBrains Mono 14 px (chybí-li, platné písmo v té velikosti) */
    ImGui::PushFont ( ui_font_mono (), PANEL_MAINT_LOG_FONT );
    const float pad = ui_px ( UI_ROW_GAP );
    const float h = ceilf ( shown * ImGui::GetTextLineHeight () ) + 2.0f * pad;

    ImGui::PushStyleColor ( ImGuiCol_ChildBg, UI_COL_PANEL );
    ImGui::PushStyleColor ( ImGuiCol_Border, UI_COL_BORDER );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, 0.0f );
    const bool visible = ImGui::BeginChild ( id, ImVec2 ( 0.0f, h ),
                                             ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                                             scrolls ? ImGuiWindowFlags_None
                                                     : ( ImGuiWindowFlags_NoScrollbar
                                                         | ImGuiWindowFlags_NoScrollWithMouse ) );
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );
    if ( visible ) {
        ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
        ImGui::TextUnformatted ( text, end );
        ImGui::PopStyleColor ();

        /* nový text (běžící úloha připsala řádek): posunout na konec */
        ImGuiStorage *storage = ImGui::GetStateStorage ();
        const ImGuiID key = ImGui::GetID ( "##log_len" );
        const int len = (int) ( end - text );
        if ( storage->GetInt ( key, -1 ) != len ) {
            ImGui::SetScrollHereY ( 1.0f );
            storage->SetInt ( key, len );
        }
    }
    ImGui::EndChild ();
    ImGui::PopFont ();
}


/**
 * @brief Fáze neurčitého pruhu v režimu snímků (úloha z mzdisk_bg_job_begin_shot()).
 *
 * Hodnota -0,5 dá v ImGui::ProgressBar úsek od 40 do 60 % šířky (jako
 * koncept d3-maint-v2 buňka D); snímek tak nezávisí na době běhu aplikace.
 */
#define PANEL_MAINT_SHOT_PHASE 0.5f


/**
 * @brief Nakreslí neurčitý pruh průběhu v dané fázi (jádro panel_maint_progress()).
 *
 * @param phase Fáze animace >= 0 (typicky čas v sekundách); ProgressBar dostane -phase.
 * @pre Uvnitř karty.
 */
static void maint_progress_at ( float phase )
{
    ui_gap ( UI_ROW_GAP );
    ImGui::PushStyleColor ( ImGuiCol_FrameBg, UI_COL_RAISED );
    ImGui::PushStyleColor ( ImGuiCol_PlotHistogram, UI_COL_ACCENT );
    ImGui::PushStyleVar ( ImGuiStyleVar_FrameRounding, 0.0f );
    ImGui::PushStyleVar ( ImGuiStyleVar_FrameBorderSize, 0.0f );
    /* záporná hodnota = neurčitý pruh s pohybujícím se úsekem (bez procent, K05) */
    ImGui::ProgressBar ( -1.0f * phase, ImVec2 ( -FLT_MIN, ui_px ( PANEL_MAINT_PROGRESS_H ) ), "" );
    ImGui::PopStyleVar ( 2 );
    ImGui::PopStyleColor ( 2 );
}


void panel_maint_progress ( void )
{
    maint_progress_at ( (float) ImGui::GetTime () );
}


void panel_maint_job_view ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, bool busy, const char *log_id )
{
    if ( !job || op == MZDISK_MAINT_OP_NONE || job->op != op ) return;

    /* kopie logu (4 KiB) mimo zásobník; render běží jen v UI vlákně */
    static char log[MZDISK_BG_JOB_LOG_MAX];

    if ( busy ) {
        /* běh (K05): věta, neurčitý pruh a log; počet "i / n" jen ve stavovém řádku (K15) */
        ui_gap ( UI_ROW_GAP );
        ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT );
        ImGui::TextUnformatted ( _ ( "Defragmentation in progress..." ) );
        ImGui::PopStyleColor ();
        /* režim snímků: pevná fáze pruhu (`shot` mění jen UI vlákno) */
        if ( job->shot ) {
            maint_progress_at ( PANEL_MAINT_SHOT_PHASE );
        } else {
            panel_maint_progress ();
        }
        (void) mzdisk_bg_job_copy_log ( job, log, (int) sizeof ( log ) );
        panel_maint_log ( log_id, log );
        return;
    }

    /* úloha neběží: který výsledek karta ukáže, rozhoduje čistá logika (bg_job.c) */
    bool ok = false;
    const char *msgid = NULL;
    if ( !mzdisk_maint_card_result ( job, op, &ok, &msgid ) ) return;

    char text[768];
    if ( ok ) {
        snprintf ( text, sizeof ( text ), "%s", _ ( msgid ) );
    } else {
        /* selhání mohlo obraz přepsat napůl; session ho označí jako neuložený (poll_job) */
        snprintf ( text, sizeof ( text ), "%s: %s\n%s", _ ( msgid ), _ ( mzdisk_dlg_res_reason ( job->result ) ),
                   _ ( "The disk image may have been partially modified. The toolbar button \"Reload DSK image\" "
                       "restores the last saved state." ) );
    }
    panel_maint_result ( ok, text );

    (void) mzdisk_bg_job_copy_log ( job, log, (int) sizeof ( log ) );
    panel_maint_log ( log_id, log );
}
