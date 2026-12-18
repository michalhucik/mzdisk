/**
 * @file panel_qd_maint_imgui.cpp
 * @brief ImGui render panelu Maintenance Quick Disku (viz panel_qd_maint_imgui.h).
 *
 * Karty Check, Convert copy, Compact, Recover, Expert a Format nad
 * sdílenými kartami údržby (panel_maint_imgui.h), modály zpráv přes
 * formulářový modál vrstvy dialogů (mzdisk_dlg_form_begin()), potvrzení
 * Compact a Formatu přes mzdisk_dlg_confirm() a mzdisk_dlg_confirm_list()
 * a souborové dialogy cíle přes IGFD (převod a společný pro kopie).
 * Logika a texty jsou v modelu panel_qd_maint.c.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_places_imgui.h"
#include "file_dialogs_imgui.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
#include "panels/panel_qd_maint.h"
#include "panels/panel_qd.h"
#include "panels/panel_fsmz.h"
#include "config.h"
#include "dialogs.h"
#include "i18n.h"
}

#include "panels/panel_qd_maint_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_maint_imgui.h"
#include "panels/mzname_display_imgui.h"
#include "ui_helpers.h"
#include "dialogs_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/**
 * @brief Kontext jednoho snímku panelu (předává se pomocným funkcím).
 */
typedef struct st_QDM_CTX {
    st_PANEL_QD_MAINT_DATA *d;          /**< Model panelu. */
    st_MZDSK_QD_DOC *doc;               /**< Dokument session. */
    const st_MZDISK_SESSION_MANAGER *mgr; /**< Správce session (kontrola cíle převodu). */
    const st_MZDISK_SESSION *s;         /**< Session panelu (cesta dokumentu). */
    st_MZDISK_CONFIG *cfg;              /**< Konfigurace. */
    bool busy;                          /**< Session je zaneprázdněná. */
    st_MZDISK_ERROR_DIALOG *err;        /**< Chybový modál session. */
    char conv_key[48];                  /**< Klíč souborového dialogu převodu "QdConvDlg-<id>". */
    char copy_key[48];                  /**< Klíč souborového dialogu karet Compact, Recover a Expert "QdMaintDlg-<id>". */
    st_PANEL_QD_MAINT_FRAME frame;      /**< Výsledek snímku. */
} st_QDM_CTX;


/**
 * @brief Zapíše dokončenou operaci do výsledku snímku.
 * @param c     Kontext.
 * @param msgid Operace (msgid se statickou životností).
 * @param tone  en_PANEL_QD_MAINT_TONE.
 */
static void qdm_op ( st_QDM_CTX *c, const char *msgid, int tone )
{
    c->frame.op_msgid = msgid;
    c->frame.tone = tone;
    c->frame.count = 0;
}


/**
 * @brief Karta Check: počty a nálezy dokumentu, odkaz Show on track.
 * @param c Kontext.
 */
static void qdm_card_check ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    if ( panel_maint_card_begin ( "qd_maint_check", _ ( "Check" ),
                                  _ ( "Counts the blocks and files and lists the findings. The image is not changed." ),
                                  _L ( "Check" ), !c->busy ) ) {
        /* stavový řádek: čistý obraz OK, nálezy WARN s počtem nálezů, chyba spuštění FAILED */
        (void) panel_qd_maint_check ( d, c->doc );
        int count = 0;
        const int tone = panel_qd_maint_check_tone ( d, &count );
        qdm_op ( c, N_ ( "Check" ), tone );
        c->frame.count = count;
    }

    if ( panel_qd_maint_check_current ( d, c->doc ) ) {
        char sum[256];
        panel_qd_maint_check_summary ( d, sum, sizeof ( sum ) );
        const en_UI_STATUS tone = ( d->check_state == PANEL_QD_MAINT_CHECK_CLEAN ) ? UI_STATUS_OK
                                  : ( d->check_state == PANEL_QD_MAINT_CHECK_FINDINGS ) ? UI_STATUS_WARN
                                                                                        : UI_STATUS_ERROR;
        ui_gap ( UI_ROW_GAP );
        panel_maint_result_tone ( tone, sum );
        if ( d->check_state == PANEL_QD_MAINT_CHECK_FINDINGS ) {
            ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
            for ( int i = 0; i < d->check.n_findings; i++ ) {
                char line[PANEL_QD_INFO_VALUE_MAX];
                panel_qd_info_finding_text ( &d->check, i, line, sizeof ( line ) );
                ImGui::Bullet ();
                ImGui::SameLine ();
                ImGui::TextWrapped ( "%s", line );
            }
            ImGui::PopStyleColor ();
            ui_gap ( UI_ROW_GAP );
            if ( ui_link ( _L ( "Show on track" ) ) ) c->frame.show_tab = MZDISK_TAB_BLOCK_MAP;
        }
    } else if ( d->check_state != PANEL_QD_MAINT_CHECK_NONE ) {
        ui_gap ( UI_ROW_GAP );
        ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
        ImGui::TextWrapped ( "%s", _ ( "The image has changed since the last check." ) );
        ImGui::PopStyleColor ();
    }
    panel_maint_card_end ();
}


/**
 * @brief Karta Convert copy: spuštění převodu, výsledek a Open in new window.
 * @param c Kontext.
 */
static void qdm_card_convert ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    const int to = (int) panel_qd_maint_convert_target ( c->doc );
    char desc[320];
    snprintf ( desc, sizeof ( desc ),
               _ ( "Saves a copy of this image in the %s format to another file, with a full report of what changes. "
                   "The open image does not change." ),
               to == QD_FORMAT_QDF ? "QDF" : "MZQ" );
    if ( panel_maint_card_begin ( "qd_maint_convert", _ ( "Convert copy" ), desc, _L ( "Convert copy..." ),
                                  !c->busy && to != QD_FORMAT_UNKNOWN ) ) {
        const en_MZDSK_QD_RES res = panel_qd_maint_convert_prepare ( d, c->doc );
        if ( res == MZDSK_QD_OK ) {
            d->conv_open = true;
        } else {
            /* převod nejde ani připravit (obraz bez bloků): výsledek karty a chybový modál */
            d->conv_result = PANEL_QD_MAINT_RESULT_FAILED;
            d->conv_res = res;
            d->conv_path[0] = '\0';
            d->conv_save_error[0] = '\0';
            d->conv_rescue[0] = '\0';
            qdm_op ( c, N_ ( "Convert copy" ), PANEL_QD_MAINT_TONE_FAILED );
            if ( c->err ) {
                mzdisk_dlg_error_set_reason ( c->err, N_ ( "Convert copy failed" ), NULL,
                                              mzdisk_dlg_qd_res_reason ( res ), NULL );
            }
        }
    }
    if ( d->conv_result != PANEL_QD_MAINT_RESULT_NONE ) {
        char txt[PANEL_QD_MAINT_PATH_MAX * 2 + 256];
        panel_qd_maint_convert_result_text ( d, txt, sizeof ( txt ) );
        panel_maint_result ( d->conv_result == PANEL_QD_MAINT_RESULT_OK, txt );
        if ( d->conv_result == PANEL_QD_MAINT_RESULT_OK ) {
            ui_gap ( UI_ROW_GAP );
            if ( ui_button ( _L ( "Open in new window" ), UI_BUTTON_DEFAULT ) ) d->conv_open_new = true;
        }
    }
    panel_maint_card_end ();
}


/**
 * @brief Karta Format: tlačítko potvrzení a výsledek.
 * @param c Kontext.
 */
static void qdm_card_format ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    if ( panel_maint_card_begin ( "qd_maint_format", _ ( "Format" ),
                                  _ ( "Erases everything on the image and writes an empty directory. Works on any image, "
                                      "also one with findings; the confirmation lists what will be lost." ),
                                  _L ( "Format..." ), !c->busy ) ) {
        d->format_open = true;
    }
    if ( d->format_result != PANEL_QD_MAINT_RESULT_NONE ) {
        char txt[512];
        panel_qd_maint_format_result_text ( d, txt, sizeof ( txt ) );
        panel_maint_result ( d->format_result == PANEL_QD_MAINT_RESULT_OK, txt );
    }
    panel_maint_card_end ();
}


/**
 * @brief Otevře souborový dialog cíle kopie (přípona formátu kopie, potvrzení přepisu).
 * @param c      Kontext.
 * @param key    Klíč dialogu (`conv_key`, `copy_key`).
 * @param title  Přeložený titulek.
 * @param ext    Přípona formátu kopie (panel_qd_maint_format_ext()).
 * @param suffix Doplněk jména zdroje před příponou (panel_qd_maint_copy_suffix()); "" = žádný.
 */
static void qdm_open_save_dialog ( st_QDM_CTX *c, const char *key, const char *title, const char *ext, const char *suffix )
{
    char name[PANEL_QD_MAINT_PATH_MAX];
    panel_qd_maint_copy_file_name ( c->s->filepath, suffix, ext, name, sizeof ( name ) );
    mzdisk_file_dialog_open_save ( key, title, ext, name, c->cfg );
}


/**
 * @brief Přeloží popisky řádků zprávy a spočítá šířku nejdelší hodnoty.
 * @param rows   Řádky.
 * @param n      Počet.
 * @param labels Výstup: přeložené popisky (n položek).
 * @return Šířka v px.
 */
static float qdm_rows_need ( const st_PANEL_QD_MAINT_ROW *rows, int n, const char **labels )
{
    float need = 0.0f;
    UiMonoFontScope mono;
    for ( int i = 0; i < n; i++ ) {
        labels[i] = _ ( rows[i].label );
        need = ImMax ( need, ImGui::CalcTextSize ( rows[i].value ).x );
    }
    return need;
}


/**
 * @brief Nakreslí řádky zprávy do otevřeného formuláře: popisek hlavní barvou, hodnota vedlejší, ztráta jantarově.
 * @param rows   Řádky.
 * @param labels Přeložené popisky (qdm_rows_need()).
 * @param from   První řádek.
 * @param to     Řádek za posledním.
 */
static void qdm_rows_draw ( const st_PANEL_QD_MAINT_ROW *rows, const char *const *labels, int from, int to )
{
    for ( int i = from; i < to; i++ ) {
        ui_form_row ( labels[i] );
        UiMonoFontScope mono;
        ImGui::PushStyleColor ( ImGuiCol_Text, rows[i].loss ? UI_COL_AMBER : UI_COL_TEXT_SECONDARY );
        ImGui::TextUnformatted ( rows[i].value );
        ImGui::PopStyleColor ();
    }
}


/**
 * @brief Modál zprávy převodu: celá zpráva, souhlas jen při needs_accept, Save As... a Cancel.
 *
 * Po odmítnutém cíli se zpráva znovu otevře až po zavření chybového modálu
 * session (panel_qd_maint_convert_reopen_poll(), bug 2026-12-16-001).
 *
 * @param c Kontext.
 */
static void qdm_convert_modal ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    (void) panel_qd_maint_convert_reopen_poll ( d, c->err && c->err->open );
    if ( !d->conv_open ) return;
    if ( !d->conv_ready ) {
        d->conv_open = false;
        return;
    }
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_CONV_ROWS];
    const int n = panel_qd_maint_convert_rows ( d, rows, PANEL_QD_MAINT_CONV_ROWS );
    const char *labels[PANEL_QD_MAINT_CONV_ROWS];
    float need = qdm_rows_need ( rows, n, labels );
    /* zaškrtávátko souhlasu leží ve sloupci prvků: sloupec musí pojmout i ono */
    const char *accept_label = _L ( "I accept that the copy loses the data listed above" );
    if ( panel_qd_maint_convert_needs_accept ( d ) ) {
        const ImGuiStyle &st = ImGui::GetStyle ();
        const float w = ImGui::GetFrameHeight () + st.ItemInnerSpacing.x
                        + ImGui::CalcTextSize ( accept_label, NULL, true ).x;
        if ( w > need ) need = w;
    }
    if ( mzdisk_dlg_form_begin ( "qd_convert", &d->conv_open, _ ( "Convert copy" ), labels, n, need ) ) {
        qdm_rows_draw ( rows, labels, 0, n );
        ui_form_hint_wide ( _ ( panel_qd_maint_convert_note () ) );
        if ( panel_qd_maint_convert_needs_accept ( d ) ) {
            ui_form_row_nolabel ();
            ui_checkbox ( accept_label, &d->conv_accept );
        }
        const bool can = panel_qd_maint_convert_can_save ( d );
        const int r = mzdisk_dlg_form_end ( NULL, _L ( "Save As..." ), can, false );
        if ( r == 1 ) {
            qdm_open_save_dialog ( c, c->conv_key, _ ( "Save Converted Copy As" ), panel_qd_maint_format_ext ( d->conv_to ),
                                   "" );
        } else if ( r == 0 ) {
            panel_qd_maint_convert_discard ( d );
        }
    } else if ( !d->conv_open ) {
        /* modál zavřel někdo jiný: jako Cancel */
        panel_qd_maint_convert_discard ( d );
    }
}


/**
 * @brief Souborový dialog cíle převodu: uložení, výsledek a chyba.
 * @param c Kontext.
 */
static void qdm_convert_dialog ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    if ( !mzdisk_file_dialog_display ( c->conv_key, NULL ) ) return;
    if ( ImGuiFileDialog::Instance ()->IsOk () ) {
        const std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
        /* kontrola cíle těsně před zápisem: mezitím se mohlo otevřít další okno */
        const en_MZDSK_QD_RES res = panel_qd_maint_convert_save ( d, c->doc,
                                                                  mzdisk_session_check_target ( c->mgr, c->s, path.c_str () ),
                                                                  path.c_str () );
        qdm_op ( c, N_ ( "Convert copy" ), res == MZDSK_QD_OK ? PANEL_QD_MAINT_TONE_OK : PANEL_QD_MAINT_TONE_FAILED );
        if ( res != MZDSK_QD_OK && c->err ) {
            char txt[PANEL_QD_MAINT_PATH_MAX * 2 + 256];
            panel_qd_maint_convert_failure_text ( d, txt, sizeof ( txt ) );
            mzdisk_dlg_error_set_text ( c->err, N_ ( "Convert copy failed" ), path.c_str (), txt,
                                        res == MZDSK_QD_ERR_SAME_PATH ? N_ ( "Choose another file name." ) : NULL );
        }
        const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
        snprintf ( c->cfg->last_open_dir, sizeof ( c->cfg->last_open_dir ), "%s", dir.c_str () );
        mzdisk_config_save ( c->cfg );
    }
    if ( d->conv_ready && ImGuiFileDialog::Instance ()->IsOk () ) {
        /* odmítnutý cíl: převod (i souhlas) zůstává, zpráva se znovu otevře až po zavření chybového modálu
           (ten kreslí session až na konci okna, otevřená zpráva by ho ve frontě modálů předběhla) */
        panel_qd_maint_convert_reopen_later ( d );
    } else {
        /* zrušený dialog: převod se zahodí, nový začne tlačítkem karty (uložený a zastaralý zahodil model) */
        panel_qd_maint_convert_discard ( d );
    }
    ImGuiFileDialog::Instance ()->Close ();
}


/**
 * @brief Potvrzení Formatu se seznamem ztrát a provedení.
 * @param c Kontext.
 */
static void qdm_format_confirm ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    if ( !d->format_open ) return;
    static char items[PANEL_QD_MAINT_ITEMS_MAX][PANEL_QD_MAINT_LINE_MAX];
    static const char *ptrs[PANEL_QD_MAINT_ITEMS_MAX];
    const int n = panel_qd_maint_format_items ( c->doc, panel_qd_charset_jp ( c->cfg->fsmz_name_charset ), items,
                                                PANEL_QD_MAINT_ITEMS_MAX );
    for ( int i = 0; i < n; i++ ) ptrs[i] = items[i];
    const int r = mzdisk_dlg_confirm_list ( "qd_format_confirm", &d->format_open,
                                            _ ( "Format erases everything on the image" ), ptrs, n,
                                            _L ( "Format" ) );
    if ( r == 1 && !c->busy ) {
        const en_MZDSK_QD_RES res = panel_qd_maint_format_run ( d, c->doc );
        qdm_op ( c, N_ ( "Format" ), res == MZDSK_QD_OK ? PANEL_QD_MAINT_TONE_OK : PANEL_QD_MAINT_TONE_FAILED );
        if ( res == MZDSK_QD_OK ) {
            c->frame.wrote = true;
        } else if ( c->err ) {
            mzdisk_dlg_error_set_reason ( c->err, N_ ( "Format failed" ), NULL, mzdisk_dlg_qd_res_reason ( res ),
                                          N_ ( "The image was not changed." ) );
        }
    }
}


/* ------------------------------------------------------------------------
 * Compact, Recover a Expert
 * ------------------------------------------------------------------------ */


/** @brief Nejvyšší počet zobrazených řádků seznamu nalezených souborů (delší seznam má posuvník). */
#define QDM_RECOVER_ROWS_MAX 8

/** @brief Nejvyšší počet zobrazených řádků přeskočených bloků. */
#define QDM_SKIP_ROWS_MAX 5

/** @brief Nejnižší počet zobrazených řádků seznamů Recover v nízkém okně. */
#define QDM_RECOVER_ROWS_MIN 2

/** @brief Výška modálu Recover bez řádků obou tabulek (logické px, i s dvouřádkovým upozorněním a souhrnem). */
#define QDM_RECOVER_CHROME_H 380


/**
 * @brief Vysvětlení v kartě vedlejší barvou, zalomené do šířky karty.
 * @param text Přeložený text; "" = nic.
 */
static void qdm_note ( const char *text )
{
    if ( !text[0] ) return;
    ui_gap ( UI_ROW_GAP );
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
    ImGui::TextWrapped ( "%s", text );
    ImGui::PopStyleColor ();
}


/**
 * @brief Výsledek posledního uložení kopie operace v kartě a po úspěchu tlačítko Open in new window.
 * @param c  Kontext.
 * @param op en_PANEL_QD_MAINT_COPY.
 */
static void qdm_copy_result ( st_QDM_CTX *c, int op )
{
    st_PANEL_QD_MAINT_SAVED *s = &c->d->saved[op];
    if ( s->result == PANEL_QD_MAINT_RESULT_NONE ) return;
    char txt[PANEL_QD_MAINT_PATH_MAX * 2 + 256];
    panel_qd_maint_copy_result_text ( c->d, op, txt, sizeof ( txt ) );
    panel_maint_result ( s->result == PANEL_QD_MAINT_RESULT_OK, txt );
    if ( s->result != PANEL_QD_MAINT_RESULT_OK ) return;
    ui_gap ( UI_ROW_GAP );
    ImGui::PushID ( op );
    if ( ui_button ( _L ( "Open in new window" ), UI_BUTTON_DEFAULT ) ) s->open_new = true;
    ImGui::PopID ();
}


/**
 * @brief Ohlásí neúspěch operace kopie: stavový řádek a chybový modál session.
 * @param c    Kontext.
 * @param op   en_PANEL_QD_MAINT_COPY.
 * @param path Cíl, nebo NULL (k uložení nedošlo).
 * @param note Věta pod důvodem (msgid), nebo NULL.
 */
static void qdm_copy_failed ( st_QDM_CTX *c, int op, const char *path, const char *note )
{
    qdm_op ( c, panel_qd_maint_copy_name ( op ), PANEL_QD_MAINT_TONE_FAILED );
    if ( !c->err ) return;
    char txt[PANEL_QD_MAINT_PATH_MAX * 2 + 256];
    panel_qd_maint_copy_failure_text ( c->d, op, txt, sizeof ( txt ) );
    mzdisk_dlg_error_set_text ( c->err, panel_qd_maint_copy_fail_title ( op ), path, txt, note );
}


/**
 * @brief Spustí Recover: záchranný rozbor a dialog.
 * @param c Kontext.
 */
static void qdm_recover_start ( st_QDM_CTX *c )
{
    if ( panel_qd_maint_recover_open ( c->d, c->doc ) != MZDSK_QD_OK ) {
        qdm_copy_failed ( c, PANEL_QD_MAINT_COPY_RECOVER, NULL, NULL );
    }
}


/**
 * @brief Karta Compact: čistý obraz na místě, s nálezy kopie, jinak důvod a odkaz na Recover (bez bloků jen důvod).
 * @param c Kontext.
 */
static void qdm_card_compact ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    const bool copy = d->compact_mode == PANEL_QD_MAINT_COMPACT_COPY;
    const bool blocked = d->compact_mode == PANEL_QD_MAINT_COMPACT_BLOCKED;
    const char *desc = copy ? _ ( "Moves the files together and drops everything between and after them. The image has "
                                  "findings, so the result is saved to another file. The open image does not change." )
                            : d->compact_mode == PANEL_QD_MAINT_COMPACT_IN_PLACE
                              ? _ ( "Moves the files together and drops everything between and after them. Changes the open "
                                    "image; the file changes after Save." )
                              : _ ( "Moves the files together and drops everything between and after them." );
    if ( panel_maint_card_begin ( "qd_maint_compact", _ ( "Compact" ), desc,
                                  copy ? _L ( "Compact copy..." ) : _L ( "Compact..." ), !c->busy && !blocked ) ) {
        const en_MZDSK_QD_RES res = panel_qd_maint_compact_prepare ( d, c->doc );
        if ( res == MZDSK_QD_OK ) {
            if ( copy ) d->copy_open[PANEL_QD_MAINT_COPY_COMPACT] = true;
            else d->compact_open = true;
        } else if ( copy ) {
            qdm_copy_failed ( c, PANEL_QD_MAINT_COPY_COMPACT, NULL, NULL );
        } else {
            qdm_op ( c, N_ ( "Compact" ), PANEL_QD_MAINT_TONE_FAILED );
            if ( c->err ) {
                mzdisk_dlg_error_set_reason ( c->err, N_ ( "Compact failed" ), NULL, d->compact_error,
                                              N_ ( "The image was not changed." ) );
            }
        }
    }
    if ( blocked ) {
        char why[512];
        panel_qd_maint_compact_reason ( d, why, sizeof ( why ) );
        qdm_note ( why );
        if ( !c->busy && !d->blank ) {
            ui_gap ( UI_ROW_GAP );
            if ( ui_link ( _L ( "Recover..." ) ) ) qdm_recover_start ( c );
        }
    }
    if ( d->compact_result != PANEL_QD_MAINT_RESULT_NONE ) {
        char txt[512];
        panel_qd_maint_compact_result_text ( d, txt, sizeof ( txt ) );
        panel_maint_result ( d->compact_result == PANEL_QD_MAINT_RESULT_OK, txt );
    }
    qdm_copy_result ( c, PANEL_QD_MAINT_COPY_COMPACT );
    panel_maint_card_end ();
}


/**
 * @brief Karta Recover.
 * @param c Kontext.
 */
static void qdm_card_recover ( st_QDM_CTX *c )
{
    if ( panel_maint_card_begin ( "qd_maint_recover", _ ( "Recover" ),
                                  _ ( "Finds readable files even when the block count or a block length is damaged and "
                                      "saves the selected ones to a new image. The open image does not change." ),
                                  _L ( "Recover..." ), !c->busy ) ) {
        qdm_recover_start ( c );
    }
    qdm_copy_result ( c, PANEL_QD_MAINT_COPY_RECOVER );
    panel_maint_card_end ();
}


/**
 * @brief Karta Expert: řádky Fix CRC bloku vybraného v panelu Track a Set count, obojí do nového souboru.
 *
 * Bez vybraného bloku QDF nabízí odkaz Select in Track, u obrazu bez bloků žádný.
 *
 * @param c Kontext.
 */
static void qdm_card_expert ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    const st_PANEL_QD_TRACK_DATA *track = &c->s->qd_track;
    (void) panel_maint_card_begin ( "qd_maint_expert", _ ( "Expert" ),
                                    _ ( "Direct repairs of the image structure. The result is always saved to another "
                                        "file, the open image does not change." ),
                                    NULL, false );

    const char *why = panel_qd_maint_crc_reason ( d, track, c->doc );
    const int sel = panel_qd_maint_crc_selected ( track, c->doc );
    char txt[256];
    if ( why ) {
        snprintf ( txt, sizeof ( txt ), "%s", _ ( why ) );
    } else {
        snprintf ( txt, sizeof ( txt ), _ ( "Recomputes the CRC of block %d, selected in the Track panel." ), sel );
    }
    ui_gap ( UI_GROUP_GAP );
    if ( panel_maint_card_row ( _ ( "Fix CRC" ), txt, _L ( "Fix CRC..." ), !c->busy && !why ) && sel >= 0 ) {
        if ( panel_qd_maint_crc_prepare ( d, c->doc, (uint32_t) sel ) == MZDSK_QD_OK ) {
            d->copy_open[PANEL_QD_MAINT_COPY_FIX_CRC] = true;
        } else {
            qdm_copy_failed ( c, PANEL_QD_MAINT_COPY_FIX_CRC, NULL, NULL );
        }
    }
    if ( sel < 0 && c->doc->img.format == QD_FORMAT_QDF && !d->blank ) {
        ui_gap ( UI_ROW_GAP );
        if ( ui_link ( _L ( "Select in Track" ) ) ) c->frame.show_tab = MZDISK_TAB_BLOCK_MAP;
    }
    qdm_copy_result ( c, PANEL_QD_MAINT_COPY_FIX_CRC );

    ui_gap ( UI_GROUP_GAP );
    const char *count_desc = d->has_count ? N_ ( "Changes how many blocks the directory has. Blocks are not erased or added." )
                                          : panel_qd_maint_no_count_reason ( d );
    if ( panel_maint_card_row ( _ ( "Set count" ), _ ( count_desc ), _L ( "Set count..." ), !c->busy && d->has_count )
         && panel_qd_maint_count_open ( d, c->doc ) != MZDSK_QD_OK ) {
        qdm_copy_failed ( c, PANEL_QD_MAINT_COPY_SET_COUNT, NULL, NULL );
    }
    qdm_copy_result ( c, PANEL_QD_MAINT_COPY_SET_COUNT );
    panel_maint_card_end ();
}


/**
 * @brief Potvrzení Compact na místě s předpovědí a provedení.
 * @param c Kontext.
 */
static void qdm_compact_confirm ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    if ( !d->compact_open ) return;
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_COMPACT_ROWS];
    st_MZDISK_DLG_ROW lines[PANEL_QD_MAINT_COMPACT_ROWS];
    const int n = panel_qd_maint_compact_rows ( d, rows, PANEL_QD_MAINT_COMPACT_ROWS );
    for ( int i = 0; i < n; i++ ) {
        lines[i].label = _ ( rows[i].label );
        lines[i].value = rows[i].value;
        lines[i].mono = true;
        lines[i].warn = rows[i].loss;
    }
    const char *warn = panel_qd_maint_compact_warning ( d );
    const bool drops = panel_qd_maint_compact_drops ( d );
    st_MZDISK_DLG_CONFIRM cf;
    memset ( &cf, 0, sizeof ( cf ) );
    cf.title = _ ( "Compact the image" );
    char text[768];
    panel_qd_maint_compact_text ( d, text, sizeof ( text ) );
    cf.text = text;
    cf.rows = lines;
    cf.row_count = n;
    cf.warning = warn ? _ ( warn ) : NULL;
    cf.warning_tone = UI_FOOTER_TONE_WARN;
    cf.confirm_label = _L ( "Compact" );
    cf.destructive = drops;
    const int r = mzdisk_dlg_confirm ( "qd_compact_confirm", &d->compact_open, &cf );
    if ( r != 1 || c->busy ) return;
    const en_MZDSK_QD_RES res = panel_qd_maint_compact_run ( d, c->doc );
    qdm_op ( c, N_ ( "Compact" ), res == MZDSK_QD_OK ? PANEL_QD_MAINT_TONE_OK : PANEL_QD_MAINT_TONE_FAILED );
    if ( res == MZDSK_QD_OK ) {
        c->frame.wrote = true;
    } else if ( c->err ) {
        mzdisk_dlg_error_set_reason ( c->err, N_ ( "Compact failed" ), NULL, d->compact_error,
                                      N_ ( "The image was not changed." ) );
    }
}


/**
 * @brief Jantarová věta přes celou šířku formuláře.
 * @param text Přeložený text.
 */
static void qdm_form_warning ( const char *text )
{
    ui_form_row_wide ();
    ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_AMBER );
    ImGui::PushTextWrapPos ( 0.0f );  /* k pravému okraji okna, ne jen na šířku sloupce ovládání */
    ImGui::TextUnformatted ( text );
    ImGui::PopTextWrapPos ();
    ImGui::PopStyleColor ();
}


/**
 * @brief Dokončí modál operace kopie: Save As... otevře souborový dialog, Cancel kopii zahodí.
 * @param c     Kontext.
 * @param op    en_PANEL_QD_MAINT_COPY.
 * @param error Důvod, proč nejde uložit (přeložený), nebo NULL.
 */
static void qdm_copy_form_end ( st_QDM_CTX *c, int op, const char *error )
{
    const int r = mzdisk_dlg_form_end ( error, _L ( "Save As..." ), !error && c->d->copy_ready, false );
    if ( r == 1 ) {
        qdm_open_save_dialog ( c, c->copy_key, _ ( "Save Copy As" ),
                               panel_qd_maint_format_ext ( (int) c->d->copy_img.format ),
                               panel_qd_maint_copy_suffix ( op ) );
    } else if ( r == 0 ) {
        panel_qd_maint_copy_discard ( c->d );
    }
}


/**
 * @brief Modál Compact copy: předpověď, upozornění a povinný souhlas s přesunem chráněných bloků (jen s nimi).
 * @param c Kontext.
 */
static void qdm_compact_modal ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    bool *open = &d->copy_open[PANEL_QD_MAINT_COPY_COMPACT];
    if ( !*open ) return;
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_COMPACT_ROWS];
    const char *labels[PANEL_QD_MAINT_COMPACT_ROWS];
    const int n = panel_qd_maint_compact_rows ( d, rows, PANEL_QD_MAINT_COMPACT_ROWS );
    float need = qdm_rows_need ( rows, n, labels );
    const char *keep = _L ( "I accept that protected blocks may move" );
    const bool has_protected = d->compact_rep.kept_protected > 0;
    if ( has_protected ) {
        need = ImMax ( need, ImGui::GetFrameHeight () + ImGui::GetStyle ().ItemInnerSpacing.x
                             + ImGui::CalcTextSize ( keep, NULL, true ).x );
    }
    if ( !mzdisk_dlg_form_begin ( "qd_compact", open, _ ( "Compact copy" ), labels, n, need ) ) {
        if ( !*open ) panel_qd_maint_copy_discard ( d );
        return;
    }
    qdm_rows_draw ( rows, labels, 0, n );
    const char *warn = panel_qd_maint_compact_warning ( d );
    if ( warn ) qdm_form_warning ( _ ( warn ) );
    if ( d->compact_free_ok && d->compact_free_new == d->compact_free_old ) ui_form_hint_wide ( _ ( "No free space is gained." ) );
    if ( has_protected ) {
        /* poznámka nad souhlasem, odkazuje se na ni i důvod zakázaného uložení */
        char note[768];
        panel_qd_maint_compact_protected_note ( d, note, sizeof ( note ) );
        ui_form_hint_wide ( note );
        ui_form_row_nolabel ();
        ui_checkbox ( keep, &d->compact_keep );
    }
    const char *error = panel_qd_maint_compact_copy_error ( d );
    qdm_copy_form_end ( c, PANEL_QD_MAINT_COPY_COMPACT, error ? _ ( error ) : NULL );
}


/**
 * @brief Modál Fix CRC: blok, uložené a spočítané CRC a jantarově následek (poškozená data projdou jako CRC OK).
 * @param c Kontext.
 */
static void qdm_crc_modal ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    bool *open = &d->copy_open[PANEL_QD_MAINT_COPY_FIX_CRC];
    if ( !*open ) return;
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_EXPERT_ROWS];
    const char *labels[PANEL_QD_MAINT_EXPERT_ROWS];
    const int n = panel_qd_maint_crc_rows ( d, c->doc, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    const float need = qdm_rows_need ( rows, n, labels );
    if ( !mzdisk_dlg_form_begin ( "qd_fix_crc", open, _ ( "Fix CRC" ), labels, n, need ) ) {
        if ( !*open ) panel_qd_maint_copy_discard ( d );
        return;
    }
    qdm_rows_draw ( rows, labels, 0, n );
    qdm_form_warning ( _ ( "The block will be reported as CRC OK even if its data are damaged." ) );
    ui_form_hint_wide ( _ ( "Only the two CRC bytes change. The data of the block stay as they are, also when they are "
                            "damaged." ) );
    qdm_copy_form_end ( c, PANEL_QD_MAINT_COPY_FIX_CRC, NULL );
}


/**
 * @brief Modál Set count: nový počet a výčet přidaných nebo ubraných bloků.
 * @param c Kontext.
 */
static void qdm_count_modal ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    bool *open = &d->copy_open[PANEL_QD_MAINT_COPY_SET_COUNT];
    if ( !*open ) return;
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_EXPERT_ROWS];
    const char *labels[PANEL_QD_MAINT_EXPERT_ROWS + 1];
    const int n = panel_qd_maint_count_rows ( d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    float need = qdm_rows_need ( rows, n, labels );
    labels[n] = _ ( "New count" );
    float num_w;
    {
        UiMonoFontScope mono;
        num_w = ceilf ( ImGui::CalcTextSize ( "W" ).x * 10.0f ) + 2.0f * ui_px ( UI_CONTROL_PAD_X );
        /* šířka podle nejdelší věty, ať okno při psaní neskáče */
        char text[192];
        snprintf ( text, sizeof ( text ), _ ( "Blocks %u to %u are added to the count" ), 126u, 126u );
        need = ImMax ( need, ImGui::CalcTextSize ( text ).x );
        snprintf ( text, sizeof ( text ), _ ( "Blocks %u to %u are no longer counted" ), 126u, 126u );
        need = ImMax ( need, ImGui::CalcTextSize ( text ).x );
        need = ImMax ( need, ImGui::CalcTextSize ( _ ( "Only the count, the same blocks stay counted" ) ).x );
        need = ImMax ( need, ImGui::CalcTextSize ( _ ( "Nothing, this is the current count" ) ).x );
    }
    if ( !mzdisk_dlg_form_begin ( "qd_set_count", open, _ ( "Set count" ), labels, n + 1, need ) ) {
        if ( !*open ) panel_qd_maint_copy_discard ( d );
        return;
    }
    /* poslední řádek zprávy (What changes) patří pod pole */
    qdm_rows_draw ( rows, labels, 0, n - 1 );
    ui_form_row ( labels[n] );
    {
        UiMonoFontScope mono;
        ImGui::SetNextItemWidth ( num_w );
        if ( ImGui::InputText ( "##qd_count", d->count_text, sizeof ( d->count_text ) ) ) {
            (void) panel_qd_maint_count_update ( d, c->doc );
        }
    }
    char rule[96];
    panel_qd_maint_count_rule ( d, rule, sizeof ( rule ) );
    ui_form_hint ( rule );
    ui_form_hint ( _ ( "Numbers are decimal, or hexadecimal with 0x or h." ) );
    qdm_rows_draw ( rows, labels, n - 1, n );
    char error[256];
    const bool ok = panel_qd_maint_count_error ( d, error, sizeof ( error ) );
    /* nezměněný počet: Save As... je zakázané bez chybové věty, důvod říká řádek What changes */
    qdm_copy_form_end ( c, PANEL_QD_MAINT_COPY_SET_COUNT, ( ok || !error[0] ) ? NULL : error );
}


/**
 * @brief Šířka sloupce tabulky dialogu Recover: nadpis verzálkami nebo vzorová hodnota.
 * @param title  Přeložený nadpis.
 * @param sample Vzor hodnoty neproporcionálním písmem.
 * @return Šířka v px.
 */
static float qdm_col_w ( const char *title, const char *sample )
{
    char up[64];
    ui_text_upper ( up, (int) sizeof ( up ), title );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float tw = ImGui::CalcTextSize ( up ).x;
    ImGui::PopFont ();
    UiMonoFontScope mono;
    return ceilf ( ImMax ( tw, ImGui::CalcTextSize ( sample ).x ) );
}


/**
 * @brief Šířka jména ze 17 bajtů hlavičky v buňce tabulky (qdm_name_cell()).
 * @param c     Kontext.
 * @param fname Jméno v Sharp MZ ASCII.
 * @return Šířka v px.
 */
static float qdm_name_w ( const st_QDM_CTX *c, const uint8_t *fname )
{
    return ceilf ( mzname_display_width ( fname, panel_qd_name_len ( fname ), c->cfg->fsmz_name_charset ) );
}


/** @brief Sloupce seznamu nalezených souborů za zaškrtávátkem. */
enum { QDM_RC_NUM = 0, QDM_RC_NAME, QDM_RC_TYPE, QDM_RC_BYTES, QDM_RC_OFFSET, QDM_RC_NOTE, QDM_RC_COLS };

/** @brief Sloupce tabulky přeskočených bloků. */
enum { QDM_SK_BLOCK = 0, QDM_SK_NAME, QDM_SK_OFFSET, QDM_SK_BYTES, QDM_SK_REASON, QDM_SK_COLS };


/**
 * @brief Nakreslí jméno ze 17 bajtů hlavičky Quick Disku do buňky tabulky v kódování adresáře.
 * @param c     Kontext.
 * @param fname Jméno v Sharp MZ ASCII (MZDSK_QD_NAME_SIZE bajtů, do 0Dh).
 */
static void qdm_name_cell ( const st_QDM_CTX *c, const uint8_t *fname )
{
    char raw[MZDSK_QD_NAME_SIZE];
    const int len = ImMin ( panel_qd_name_len ( fname ), MZDSK_QD_NAME_SIZE - 1 );
    memcpy ( raw, fname, (size_t) len );
    raw[len] = '\0';
    panel_fsmz_name_cell_raw ( raw, c->cfg->fsmz_name_charset );
}


/**
 * @brief Seznam nalezených souborů: zaškrtnutí, číslo nálezu, jméno, typ, délka, offset v souboru a poznámka.
 * @param c     Kontext.
 * @param width Šířka seznamu v px.
 * @param cols  Nadpisy sloupců (QDM_RC_*).
 * @param col_w Šířky sloupců v px (poznámka je roztažná).
 * @param shown  Počet zobrazených řádků (qdm_recover_shown_rows()).
 * @param scroll true = odrolovat na vybraný řádek.
 */
static void qdm_recover_list ( st_QDM_CTX *c, float width, const char *const *cols, const float *col_w, int shown, bool scroll )
{
    st_PANEL_QD_MAINT_RECOVER *r = &c->d->recover;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    ImGui::BeginChild ( "##qd_recover_list", ImVec2 ( width, (float) ( shown + 1 ) * row_h + 2.0f * ui_border_px () ),
                        ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar );
    if ( ui_tool_table_begin ( "qd_recover", QDM_RC_COLS + 1, ImGuiTableFlags_NoSavedSettings ) ) {
        const ImGuiTableColumnFlags fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupColumn ( "##sel", fixed, ui_px ( UI_CHECKBOX_SIZE ) );
        for ( int k = 0; k < QDM_RC_COLS; k++ ) {
            if ( k == QDM_RC_NOTE ) ImGui::TableSetupColumn ( cols[k], ImGuiTableColumnFlags_WidthStretch );
            else ImGui::TableSetupColumn ( cols[k], fixed, col_w[k] );
        }
        ui_tool_table_headers ();
        for ( int i = 0; i < r->n; i++ ) {
            const int cand = r->order[i];
            const st_MZDSK_QD_CANDIDATE *f = &r->rec.cand[cand];
            char note[128];
            panel_qd_maint_recover_note ( c->d, cand, note, sizeof ( note ) );
            ImGui::PushID ( cand );
            ui_tool_table_row ( i == r->sel );
            if ( scroll && i == r->sel ) ImGui::SetScrollHereY ( 0.5f );
            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            if ( ImGui::Selectable ( "##row", false,
                                     PANEL_ROW_SELECTABLE_FLAGS | ImGuiSelectableFlags_AllowOverlap,
                                     ImVec2 ( 0.0f, row_h ) ) ) {
                r->sel = i;
            }
            /* poznámka se v úzkém sloupci zkrátí, celá je v bublině */
            if ( note[0] ) ui_tooltip ( note );
            ImGui::SetCursorScreenPos ( cell );
            bool on = r->pick[cand];
            if ( ui_checkbox ( "##cb", &on ) ) panel_qd_maint_recover_pick ( c->d, cand, on );

            char num[32];
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_NUM );
            snprintf ( num, sizeof ( num ), "%d", cand + 1 );
            ui_tool_cell_static ( num, cand == i ? UI_COL_TEXT_SECONDARY : UI_COL_TEXT, true, true );
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_NAME );
            qdm_name_cell ( c, f->hdr.fname );
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_TYPE );
            snprintf ( num, sizeof ( num ), "%02Xh", (unsigned) f->hdr.ftype );
            ui_tool_cell_static ( num, UI_COL_TEXT, true, false );
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_BYTES );
            snprintf ( num, sizeof ( num ), "%u", (unsigned) f->hdr.fsize );
            ui_tool_cell_static ( num, UI_COL_TEXT, true, true );
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_OFFSET );
            panel_qd_offset_text ( panel_qd_maint_recover_offset ( c->d, cand ), num, sizeof ( num ) );
            ui_tool_cell_static ( num, UI_COL_TEXT, true, true );
            ImGui::TableSetColumnIndex ( 1 + QDM_RC_NOTE );
            ui_tool_cell_static ( note, UI_COL_AMBER, false, false );
            ImGui::PopID ();
        }
        ui_tool_table_end ();
    }
    ImGui::EndChild ();
}


/**
 * @brief Tabulka přeskočených bloků: číslo, jméno ztraceného souboru, offset v souboru, délka a důvod.
 * @param c     Kontext.
 * @param width Šířka tabulky v px.
 * @param cols  Nadpisy sloupců (QDM_SK_*).
 * @param col_w Šířky sloupců v px (důvod je roztažný).
 * @param shown Počet zobrazených řádků (qdm_recover_shown_rows()).
 */
static void qdm_skip_list ( st_QDM_CTX *c, float width, const char *const *cols, const float *col_w, int shown )
{
    st_PANEL_QD_MAINT_RECOVER *r = &c->d->recover;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    const int n = (int) r->rec.n_skip;
    ImGui::BeginChild ( "##qd_skip_list",
                        ImVec2 ( width, (float) ( shown + 1 ) * row_h + 2.0f * ui_border_px () ),
                        ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar );
    if ( ui_tool_table_begin ( "qd_skipped", QDM_SK_COLS, ImGuiTableFlags_NoSavedSettings ) ) {
        const ImGuiTableColumnFlags fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        for ( int k = 0; k < QDM_SK_COLS; k++ ) {
            if ( k == QDM_SK_REASON ) ImGui::TableSetupColumn ( cols[k], ImGuiTableColumnFlags_WidthStretch );
            else ImGui::TableSetupColumn ( cols[k], fixed, col_w[k] );
        }
        ui_tool_table_headers ();
        for ( int i = 0; i < n; i++ ) {
            const st_MZDSK_QD_SKIPPED *s = &r->rec.skip[i];
            char reason[128];
            panel_qd_maint_skip_reason ( s, reason, sizeof ( reason ) );
            ImGui::PushID ( i );
            ui_tool_table_row ( i == r->skip_sel );
            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            if ( ImGui::Selectable ( "##row", false, PANEL_ROW_SELECTABLE_FLAGS, ImVec2 ( 0.0f, row_h ) ) ) {
                r->skip_sel = i;
            }
            ui_tooltip ( reason );
            ImGui::SetCursorScreenPos ( cell );
            ImGui::TableSetColumnIndex ( QDM_SK_NAME );
            const char *owner = panel_qd_maint_skip_owner_label ( s->lost );
            if ( owner ) ui_tool_cell_static ( owner, UI_COL_TEXT_SECONDARY, false, false );
            else qdm_name_cell ( c, s->fname );
            const unsigned values[QDM_SK_REASON] = { (unsigned) s->block, 0, (unsigned) s->offset, (unsigned) s->size };
            for ( int k = 0; k < QDM_SK_REASON; k++ ) {
                if ( k == QDM_SK_NAME ) continue;
                char num[PANEL_QD_OFFSET_MAX];
                ImGui::TableSetColumnIndex ( k );
                /* hlavička uvnitř jiných dat číslo bloku nemá */
                if ( values[k] == MZDSK_QD_BLOCK_NONE ) snprintf ( num, sizeof ( num ), "-" );
                else if ( k == QDM_SK_OFFSET ) panel_qd_offset_text ( values[k], num, sizeof ( num ) );
                else snprintf ( num, sizeof ( num ), "%u", values[k] );
                ui_tool_cell_static ( num, UI_COL_TEXT, true, true );
            }
            ImGui::TableSetColumnIndex ( QDM_SK_REASON );
            ui_tool_cell_static ( reason, UI_COL_TEXT_SECONDARY, false, false );
            ImGui::PopID ();
        }
        ui_tool_table_end ();
    }
    ImGui::EndChild ();
}


/**
 * @brief Počty zobrazených řádků obou tabulek Recover tak, aby se modál vešel do výšky okna volajícího.
 *
 * @pre Volá se před otevřením modálu: okno systému určuje aktuální okno
 *      (u odpojeného okna session jeho vlastní, ne hlavní).
 *
 * @param n     Počet souborů.
 * @param skip  Počet přeskočených bloků.
 * @param files Výstup: řádky seznamu souborů.
 * @param skips Výstup: řádky přeskočených bloků.
 */
static void qdm_recover_shown_rows ( int n, int skip, int *files, int *skips )
{
    *files = ImMin ( n, QDM_RECOVER_ROWS_MAX );
    *skips = ImMin ( skip, QDM_SKIP_ROWS_MAX );
    const float h = ImGui::GetWindowViewport ()->WorkSize.y - ui_px ( QDM_RECOVER_CHROME_H );
    const int budget = (int) ( h / ui_px ( UI_TOOL_ROW_H ) );
    while ( *files + *skips > budget && ( *files > QDM_RECOVER_ROWS_MIN || *skips > QDM_RECOVER_ROWS_MIN ) ) {
        if ( *files >= *skips ) ( *files )--;
        else ( *skips )--;
    }
}


/**
 * @brief Modál Recover: soubory se zaškrtnutím a pořadím, formát, přeskočené bloky, Show in Hexdump a souhrn ztrát.
 *
 * Show in Hexdump modál zavře a výběr nechá v modelu; Recover... ho nad
 * touž revizí znovu otevře. Save As... sestaví obraz; neúspěch nechá modál
 * otevřený s důvodem. Bez nalezených souborů jen věta, přeskočené bloky a Close.
 * Volba formátu stojí vpravo vedle tlačítek pořadí, v úzkém modálu pod nimi.
 *
 * @param c Kontext.
 */
static void qdm_recover_modal ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    st_PANEL_QD_MAINT_RECOVER *r = &d->recover;
    bool *open = &d->copy_open[PANEL_QD_MAINT_COPY_RECOVER];
    if ( !*open ) return;
    if ( !r->ready || r->revision != c->doc->revision ) {
        /* dokument se změnil: seznam patří jinému obsahu */
        panel_qd_maint_recover_discard ( d );
        return;
    }

    const char *rc[QDM_RC_COLS] = { "#", _ ( "Name" ), _ ( "Type" ), _ ( "Bytes" ), _ ( "File offset" ), _ ( "Note" ) };
    const char *sk[QDM_SK_COLS] = { _ ( "Block" ), _ ( "Name" ), _ ( "File offset" ), _ ( "Bytes" ), _ ( "Reason" ) };
    /* jména, poznámky a důvody podle skutečného obsahu: se vzorem nejdelšího jména se modál nevešel do úzkého okna */
    float rc_w[QDM_RC_COLS] = { qdm_col_w ( rc[0], "999" ), qdm_col_w ( rc[1], "" ), qdm_col_w ( rc[2], "FFh" ),
                                qdm_col_w ( rc[3], "65535" ), qdm_col_w ( rc[4], "0xFFFFF" ), 0.0f };
    float sk_w[QDM_SK_COLS] = { qdm_col_w ( sk[0], "9999" ), qdm_col_w ( sk[1], "" ), qdm_col_w ( sk[2], "0xFFFFF" ),
                                qdm_col_w ( sk[3], "65535" ), 0.0f };
    for ( int i = 0; i < r->n; i++ ) {
        rc_w[QDM_RC_NAME] = ImMax ( rc_w[QDM_RC_NAME], qdm_name_w ( c, r->rec.cand[i].hdr.fname ) );
    }
    for ( uint32_t i = 0; i < r->rec.n_skip; i++ ) {
        const char *owner = panel_qd_maint_skip_owner_label ( r->rec.skip[i].lost );
        sk_w[QDM_SK_NAME] = ImMax ( sk_w[QDM_SK_NAME], owner ? ceilf ( ImGui::CalcTextSize ( owner ).x )
                                                             : qdm_name_w ( c, r->rec.skip[i].fname ) );
    }
    const float pad = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    /* mezi sloupci a po obvodu tabulky jsou linky */
    float need = ui_px ( UI_CHECKBOX_SIZE ) + pad * (float) ( QDM_RC_COLS + 1 ) + ui_border_px () * (float) ( QDM_RC_COLS + 3 );
    for ( int k = 0; k < QDM_RC_NOTE; k++ ) need += rc_w[k];
    const char *none = r->n == 0 ? panel_qd_maint_recover_error ( d ) : NULL;
    /* nejdelší skutečná poznámka i se spojením dvou ("after the count, same name as 3") */
    float note_w = qdm_col_w ( rc[QDM_RC_NOTE], "" );
    for ( int i = 0; i < r->n; i++ ) {
        char note[128];
        panel_qd_maint_recover_note ( d, i, note, sizeof ( note ) );
        note_w = ImMax ( note_w, ceilf ( ImGui::CalcTextSize ( note ).x ) );
    }
    need += note_w;
    /* bez souborů se tabulka souborů nekreslí, jen věta */
    if ( none ) need = ceilf ( ImGui::CalcTextSize ( _ ( none ) ).x );
    int files_shown, skips_shown;
    qdm_recover_shown_rows ( r->n, (int) r->rec.n_skip, &files_shown, &skips_shown );
    if ( r->n > files_shown ) need += ImGui::GetStyle ().ScrollbarSize;
    if ( r->rec.n_skip > 0 ) {
        float sn = pad * (float) QDM_SK_COLS + ui_border_px () * (float) ( QDM_SK_COLS + 2 );
        for ( int k = 0; k < QDM_SK_REASON; k++ ) sn += sk_w[k];
        float widest = 0.0f;
        for ( uint32_t k = 0; k < r->rec.n_skip; k++ ) {
            char text[128];
            panel_qd_maint_skip_reason ( &r->rec.skip[k], text, sizeof ( text ) );
            widest = ImMax ( widest, ImGui::CalcTextSize ( text ).x );
        }
        if ( (int) r->rec.n_skip > skips_shown ) sn += ImGui::GetStyle ().ScrollbarSize;
        need = ImMax ( need, sn + ceilf ( widest ) );
    }

    if ( !mzdisk_dlg_form_begin ( "qd_recover", open, _ ( "Recover files" ), NULL, 0, need ) ) {
        if ( !*open ) panel_qd_maint_recover_discard ( d );
        return;
    }
    bool scroll = false;
    bool to_hex = false;
    if ( none ) {
        ui_form_row_wide ();
        ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + ui_form_control_width () );
        ImGui::TextUnformatted ( _ ( none ) );
        ImGui::PopTextWrapPos ();
    }
    if ( r->n > 0 ) {
        ui_form_row_wide ();
        ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + ui_form_control_width () );
        ImGui::TextUnformatted ( _ ( "The ticked files are saved to a new image in this order." ) );
        ImGui::PopTextWrapPos ();

        ui_form_row_wide ();
        ImGui::BeginDisabled ( r->sel <= 0 );
        if ( ui_button_icon ( _L ( "Move up##qd_order" ), ICON_LC_ARROW_UP, UI_BUTTON_DEFAULT, 0.0f ) ) {
            scroll |= panel_qd_maint_recover_move ( d, -1 );
        }
        ImGui::EndDisabled ();
        ImGui::SameLine ();
        ImGui::BeginDisabled ( r->sel < 0 || r->sel >= r->n - 1 );
        if ( ui_button_icon ( _L ( "Move down##qd_order" ), ICON_LC_ARROW_DOWN, UI_BUTTON_DEFAULT, 0.0f ) ) {
            scroll |= panel_qd_maint_recover_move ( d, 1 );
        }
        ImGui::EndDisabled ();
        ImGui::SameLine ();
        {
            /* formát nového obrazu (jména formátů se nepřekládají) */
            const char *items[2] = { "QDF", "MZQ" };
            int idx = ( r->format == QD_FORMAT_MZQ ) ? 1 : 0;
            const float w = ui_segmented_fit_width ( items, 2 );
            const char *label = _ ( "Image format" );
            const float right = ImGui::GetContentRegionAvail ().x;
            const float whole = ImGui::CalcTextSize ( label ).x + ui_px ( UI_ROW_GAP ) + w;
            if ( right >= whole ) {
                ImGui::SetCursorPosX ( ImGui::GetCursorPosX () + right - whole );
            } else {
                /* ui_form_row_wide() vrací jen vodorovnou polohu: po SameLine() je třeba řádek nejdřív ukončit */
                ImGui::NewLine ();
                ui_form_row_wide ();
            }
            ImGui::AlignTextToFramePadding ();
            ImGui::TextUnformatted ( label );
            ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
            ImGui::SetNextItemWidth ( w );
            if ( ui_segmented ( "##qd_recover_format", items, 2, &idx ) ) {
                r->format = ( idx == 1 ) ? QD_FORMAT_MZQ : QD_FORMAT_QDF;
                r->error = NULL;
            }
        }

        ui_form_row_wide ();
        qdm_recover_list ( c, ui_form_control_width (), rc, rc_w, files_shown, scroll );
        if ( r->same_picked ) {
            qdm_form_warning ( _ ( "Some of the ticked files have the same name. All of them are saved; you can rename them "
                                   "in the new image." ) );
        }
    }
    if ( r->rec.n_skip > 0 ) {
        ui_form_section ( _ ( "Skipped blocks" ) );
        ui_form_row_wide ();
        qdm_skip_list ( c, ui_form_control_width (), sk, sk_w, skips_shown );
        ui_form_row_wide ();
        ImGui::BeginDisabled ( r->skip_sel < 0 );
        to_hex = ui_button ( _L ( "Show in Hexdump" ), UI_BUTTON_DEFAULT );
        ImGui::EndDisabled ();
    }
    if ( to_hex ) ImGui::CloseCurrentPopup ();
    {
        /* souhrn těsně nad tlačítky: vidět i bez posunu seznamů; nejdelší překlad (uk) má 261 bajtů */
        char sum[512];
        if ( panel_qd_maint_recover_summary ( d, sum, sizeof ( sum ) ) ) qdm_form_warning ( sum );
        else if ( r->n > 0 ) ui_form_hint_wide ( sum );
    }

    const char *error = panel_qd_maint_recover_error ( d );
    /* bez souborů není co uložit: jediné tlačítko Close */
    const int res = none ? mzdisk_dlg_form_end_close ()
                         : mzdisk_dlg_form_end ( error ? _ ( error ) : NULL, _L ( "Save As..." ), error == NULL, false );
    if ( to_hex ) {
        c->frame.hex_offset = r->rec.skip[r->skip_sel].offset;
        *open = false;
    } else if ( res == 1 ) {
        if ( panel_qd_maint_recover_build ( d, c->doc ) == MZDSK_QD_OK ) {
            qdm_open_save_dialog ( c, c->copy_key, _ ( "Save Copy As" ), panel_qd_maint_format_ext ( r->format ),
                                   panel_qd_maint_copy_suffix ( PANEL_QD_MAINT_COPY_RECOVER ) );
        } else {
            *open = true;
        }
    } else if ( res == 0 ) {
        panel_qd_maint_recover_discard ( d );
    }
}


/**
 * @brief Souborový dialog karet Compact, Recover a Expert: kontrola cíle, uložení, výsledek a chyba.
 * @param c Kontext.
 */
static void qdm_copy_dialog ( st_QDM_CTX *c )
{
    st_PANEL_QD_MAINT_DATA *d = c->d;
    (void) panel_qd_maint_copy_reopen_poll ( d, c->err && c->err->open );
    if ( !mzdisk_file_dialog_display ( c->copy_key, NULL ) ) return;
    const bool ok = ImGuiFileDialog::Instance ()->IsOk ();
    if ( ok ) {
        const std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
        const int op = d->copy_op;
        /* kontrola cíle těsně před zápisem: mezitím se mohlo otevřít další okno */
        const en_MZDISK_TARGET target = mzdisk_session_check_target ( c->mgr, c->s, path.c_str () );
        const en_MZDSK_QD_RES res = ( target == MZDISK_TARGET_OK )
                                    ? panel_qd_maint_save_copy ( d, c->doc, &d->copy_img, path.c_str (), c->s->filepath )
                                    : panel_qd_maint_copy_refuse ( d, target, path.c_str () );
        if ( res == MZDSK_QD_OK ) {
            qdm_op ( c, panel_qd_maint_copy_name ( op ), PANEL_QD_MAINT_TONE_OK );
        } else {
            qdm_copy_failed ( c, op, path.c_str (),
                              res == MZDSK_QD_ERR_SAME_PATH ? N_ ( "Choose another file name." ) : NULL );
        }
        const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
        snprintf ( c->cfg->last_open_dir, sizeof ( c->cfg->last_open_dir ), "%s", dir.c_str () );
        mzdisk_config_save ( c->cfg );
    }
    /* odmítnutý cíl: kopie zůstává a modál se otevře po zavření chyby; zrušený dialog kopii zahodí (výběr Recover zůstane) */
    if ( ok && d->copy_ready ) panel_qd_maint_copy_reopen_later ( d );
    else panel_qd_maint_copy_discard ( d );
    ImGuiFileDialog::Instance ()->Close ();
}


st_PANEL_QD_MAINT_FRAME panel_qd_maint_render ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc,
                                                const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s,
                                                st_MZDISK_CONFIG *cfg, bool busy, st_MZDISK_ERROR_DIALOG *err )
{
    st_QDM_CTX c;
    memset ( &c, 0, sizeof ( c ) );
    c.frame.show_tab = -1;
    c.frame.hex_offset = UINT32_MAX;
    c.frame.tone = PANEL_QD_MAINT_TONE_OK;
    if ( !d || !s || !cfg ) return c.frame;
    if ( !doc || !doc->img.data ) {
        ImGui::TextDisabled ( "%s", _ ( "No Quick Disk data." ) );
        return c.frame;
    }
    c.d = d;
    c.doc = doc;
    c.mgr = mgr;
    c.s = s;
    c.cfg = cfg;
    c.busy = busy;
    c.err = err;
    snprintf ( c.conv_key, sizeof ( c.conv_key ), "QdConvDlg-%llu", (unsigned long long) s->id );
    snprintf ( c.copy_key, sizeof ( c.copy_key ), "QdMaintDlg-%llu", (unsigned long long) s->id );
    panel_qd_maint_state_load ( d, doc );

    /* karty pod sebou ve vnořeném okně s posuvníkem (seznam nálezů může být dlouhý) */
    ImGui::BeginChild ( "##qd_maint_cards", ImVec2 ( 0, 0 ), ImGuiChildFlags_None );
    qdm_card_check ( &c );
    qdm_card_convert ( &c );
    qdm_card_compact ( &c );
    qdm_card_recover ( &c );
    qdm_card_expert ( &c );
    qdm_card_format ( &c );
    ImGui::EndChild ();

    /* modály a souborový dialog na úrovni okna panelu, za obsahem */
    qdm_convert_modal ( &c );
    qdm_convert_dialog ( &c );
    qdm_compact_confirm ( &c );
    qdm_compact_modal ( &c );
    qdm_recover_modal ( &c );
    qdm_crc_modal ( &c );
    qdm_count_modal ( &c );
    qdm_copy_dialog ( &c );
    qdm_format_confirm ( &c );

    c.frame.open_path = panel_qd_maint_take_open_new ( d );
    return c.frame;
}
