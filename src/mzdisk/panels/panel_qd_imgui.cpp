/**
 * @file panel_qd_imgui.cpp
 * @brief ImGui render panelu Directory Quick Disku (sdílený vzor adresáře, model panel_qd.c).
 *
 * Lišta Put, Get | Rename, Delete | Properties, vpravo Encoding, filtr
 * a přepínač detailu; pruh nálezů pod lištou; tabulka ui_tool_table se
 * zaškrtávátky ve fyzickém pořadí souborů; prázdné stavy; souhrn volného
 * místa; detail vybraného souboru jen ke čtení. Úpravy jdou přes modály
 * (Delete se seznamem, Rename, Properties) a funkce modelu; Put přes
 * dnd_import_files(), Get přes souborový dialog IGFD a panel_qd_get_file().
 * Nabídka More: Replace (i v kontextové nabídce řádku), Change order, Put
 * raw data, Import MZT (kolize se řeší dotazem předem, pak jedna úprava)
 * a Export MZT.
 * Řádky jsou zdrojem přetažení (dnd_fill_payload_qd()) a plocha tabulky
 * cílem (dnd_handle_drop(); Ctrl+drop = přesun), jako adresáře disket.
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
#include <vector>

extern "C" {
#include "panels/panel_qd.h"
#include "panels/panel_fsmz.h"
#include "fs_utf8.h"
#include "config.h"
#include "dragdrop.h"
#include "i18n.h"
}

#include "panels/panel_qd_imgui.h"
#include "panels/mzname_display_imgui.h"
#include "ui_helpers.h"
#include "dialogs_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/IconsLucide.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_bulk_get_imgui.h"


/** @brief Výchozí šířka pole filtru v logických px (jako FSMZ). */
#define QD_FILTER_W 160.0f

/** @brief Šířka pole komentáře ve formuláři Properties ve znacích neproporcionálního písma (38 znaků). */
#define QD_PROPS_CMNT_CHARS 38

/** @brief Popisky kódování jmen (technické, nepřekládají se; pořadí en_MZDSK_NAME_CHARSET jako FSMZ). */
static const char *const s_qd_charset_labels[] = {
    "SharpMZ-EU -> UTF-8",
    "SharpMZ-JP -> UTF-8",
    "SharpMZ-EU -> ASCII",
    "SharpMZ-JP -> ASCII",
    "SharpMZ-EU -> MZ-CG1",
    "SharpMZ-EU -> MZ-CG2",
    "SharpMZ-JP -> MZ-CG1",
    "SharpMZ-JP -> MZ-CG2",
};

/** @brief Nejvyšší počet zobrazených řádků seznamu Change order; delší seznam má posuvník. */
#define QD_ORDER_ROWS_MAX 12

/** @brief Nejnižší počet zobrazených řádků seznamu Change order v nízkém okně. */
#define QD_ORDER_ROWS_MIN 3

/** @brief Výška modálu Change order bez řádků seznamu (logické px, i s chybou zápisu v patičce a odstupem od horní hrany okna). */
#define QD_ORDER_CHROME_H 290

/** @brief Šířka jména v seznamu Change order ve znacích neproporcionálního písma. */
#define QD_ORDER_NAME_CHARS 28

/** @brief Index tlačítka More v poli tlačítek lišty (za akcemi s vlastním tlačítkem). */
#define QD_TB_MORE PANEL_QD_ACT_BAR_COUNT

/** @brief Počet tlačítek lišty vlevo: akce a More. */
#define QD_TB_COUNT ( PANEL_QD_ACT_BAR_COUNT + 1 )

/** @brief Popisky akcí v nabídkách (msgid; index en_PANEL_QD_ACT). */
static const char *const QD_ACT_LABELS[PANEL_QD_ACT_COUNT] = {
    N_ ( "Put" ), N_ ( "Get" ), N_ ( "Rename" ), N_ ( "Delete" ), N_ ( "Properties" ),
    N_ ( "Replace..." ), N_ ( "Change order..." ), N_ ( "Put raw data..." ), N_ ( "Import MZT..." ),
    N_ ( "Export MZT..." )
};

/** @brief Popisky tlačítek lišty (msgid; index en_PANEL_QD_ACT, nakonec QD_TB_MORE). */
static const char *const QD_TB_LABELS[QD_TB_COUNT] = {
    N_ ( "Put" ), N_ ( "Get" ), N_ ( "Rename" ), N_ ( "Delete" ), N_ ( "Properties" ), N_ ( "More" )
};

/** @brief Ikony tlačítek lišty (Lucide; index jako QD_TB_LABELS). */
static const char *const QD_TB_ICONS[QD_TB_COUNT] = {
    ICON_LC_FILE_INPUT, ICON_LC_FILE_OUTPUT, ICON_LC_PENCIL, ICON_LC_TRASH_2, ICON_LC_SLIDERS_HORIZONTAL,
    ICON_LC_ELLIPSIS
};

/** @brief Náhradní text ikony bez písma ikon (index jako QD_TB_LABELS). */
static const char *const QD_TB_FALLBACK[QD_TB_COUNT] = { "P", "G", "R", "D", "S", "..." };

/** @brief Bubliny povolených akcí (msgid; NULL = bez bubliny). */
static const char *const QD_ACT_TIPS[PANEL_QD_ACT_COUNT] = {
    N_ ( "Import MZF files" ), N_ ( "Export selected files as MZF" ), NULL, NULL,
    N_ ( "Edit the header of the selected file" ),
    N_ ( "Put new contents from an MZF file into the selected file" ),
    N_ ( "Change the order of the files on the disk" ),
    N_ ( "Add any file as data with a header that you enter" ),
    N_ ( "Add all files from an MZT tape image" ),
    N_ ( "Save the selected files to one MZT tape image" )
};

/** @brief Titulky sloupců (msgid; index en_PANEL_QD_COL; "#" se nepřekládá). */
static const char *const QD_COL_TITLES[PANEL_QD_COL_COUNT] = {
    "#", N_ ( "Name" ), N_ ( "Type" ), N_ ( "Bytes" ), N_ ( "Start" ), N_ ( "Exec" ), N_ ( "Blocks" ), N_ ( "Status" )
};


/**
 * @brief Klíče souborových dialogů IGFD jedné session ("QdGetDlg-<id>", "QdPutDlg-<id>" a další).
 *
 * Předpony zná mzdisk_frame_dialog_key_is_panel() (app_frame.c), rám je po
 * přepnutí panelu zavírá.
 */
typedef struct st_QD_DLG_KEYS {
    char get[48];       /**< Get (export MZF). */
    char put[48];       /**< Put (import MZF). */
    char replace[48];   /**< Replace, "QdReplaceDlg-<id>" (výběr MZF). */
    char raw[48];       /**< Put raw data, "QdRawDlg-<id>" (výběr libovolného souboru). */
    char mzt_in[48];    /**< Import MZT, "QdMztInDlg-<id>". */
    char mzt_out[48];   /**< Export MZT, "QdMztOutDlg-<id>". */
} st_QD_DLG_KEYS;


/**
 * @brief Stav jednoho snímku renderu (předává se pomocným funkcím).
 *
 * Platí jen během panel_qd_render(); ukazatele patří volajícímu.
 */
typedef struct st_QD_CTX {
    st_PANEL_QD_DATA *d;            /**< Model. */
    st_MZDSK_QD_DOC *doc;           /**< Dokument. */
    st_MZDISK_CONFIG *cfg;          /**< Konfigurace. */
    st_MZDISK_ERROR_DIALOG *err;    /**< Chybový modál session. */
    const st_MZDISK_SESSION_MANAGER *mgr; /**< Správce session (kontrola cíle zápisu). */
    const st_MZDISK_SESSION *s;     /**< Session panelu (kontrola cíle zápisu). */
    uint64_t owner_session_id;      /**< Id session (cíl Put). */
    bool busy;                      /**< Session je zaneprázdněná. */
    st_QD_DLG_KEYS keys;            /**< Klíče souborových dialogů. */
    st_PANEL_QD_FRAME frame;        /**< Výsledek snímku. */
} st_QD_CTX;


/**
 * @brief Jméno souboru do bufferu s nulou na konci (bajty Sharp MZ ASCII do 0Dh).
 * @param f   Soubor.
 * @param out Výstup, aspoň MZDSK_QD_NAME_SIZE bajtů.
 * @return Počet bajtů jména.
 */
static int qd_raw_name ( const st_PANEL_QD_FILE *f, char out[MZDSK_QD_NAME_SIZE] )
{
    const int n = panel_qd_name_len ( f->hdr.fname );
    memcpy ( out, f->hdr.fname, (size_t) n );
    out[n] = '\0';
    return n;
}


/**
 * @brief Jméno souboru v UTF-8 podle kódování panelu (pro modály, filtr, bublinu).
 * @param c   Kontext.
 * @param f   Soubor.
 * @param out Výstup.
 * @param size Velikost výstupu.
 */
static void qd_name_utf8 ( const st_QD_CTX *c, const st_PANEL_QD_FILE *f, char *out, size_t size )
{
    panel_qd_name_utf8 ( f, panel_qd_charset_jp ( c->cfg->fsmz_name_charset ), out, size );
}


/**
 * @brief Nastaví výsledek operace snímku.
 * @param c     Kontext.
 * @param msgid Operace (msgid).
 * @param ok    Výsledek.
 * @param wrote true = dokument se změnil.
 */
static void qd_op ( st_QD_CTX *c, const char *msgid, bool ok, bool wrote )
{
    c->frame.op_msgid = msgid;
    c->frame.ok = ok;
    if ( wrote ) c->frame.wrote = true;
}


/**
 * @brief Chybový modál session s důvodem z operace modelu Quick Disku.
 * @param c     Kontext.
 * @param title Titulek (msgid).
 * @param file  Jméno souboru (UTF-8) nebo NULL.
 * @param res   Výsledek operace.
 */
static void qd_error ( st_QD_CTX *c, const char *title, const char *file, en_MZDSK_QD_RES res )
{
    if ( !c->err ) return;
    mzdisk_dlg_error_set_reason ( c->err, title, file, panel_qd_res_reason ( res, c->doc->lib_err ), NULL );
}


/**
 * @brief Chybový modál zápisu na disk: odmítnutý cíl řekne proč, jinak důvod z operace modelu.
 * @param c      Kontext.
 * @param title  Titulek (msgid).
 * @param file   Jméno nebo cesta (UTF-8).
 * @param res    Výsledek operace.
 * @param target Výsledek kontroly cíle.
 */
static void qd_target_error ( st_QD_CTX *c, const char *title, const char *file, en_MZDSK_QD_RES res,
                              en_MZDISK_TARGET target )
{
    if ( target == MZDISK_TARGET_OK ) {
        qd_error ( c, title, file, res );
    } else if ( c->err ) {
        mzdisk_dlg_error_set_reason ( c->err, title, file, mzdisk_dlg_target_reason ( target ),
                                      N_ ( "Choose another file name." ) );
    }
}


/**
 * @brief Otevře souborový dialog Get: jeden soubor = cílový soubor "<jméno>.mzf", víc = cílový adresář.
 * @param c Kontext.
 */
static void qd_open_get ( st_QD_CTX *c )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    config.path = mzdisk_config_dialog_dir ( c->cfg, c->cfg->last_get_dir );
    const int single = panel_dir_single_selected ( &c->d->dir, c->d->selected );
    mzdisk_places_before_open ();
    if ( single >= 0 ) {
        config.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
        char name[PANEL_QD_NAME_UTF8_MAX + 8];
        panel_qd_host_file_name ( &c->d->files[single], panel_qd_charset_jp ( c->cfg->fsmz_name_charset ), name,
                                  sizeof ( name ) );
        config.fileName = name;
        ImGuiFileDialog::Instance ()->OpenDialog ( c->keys.get, _ ( "Export to MZF" ), ".mzf", config );
    } else {
        ImGuiFileDialog::Instance ()->OpenDialog ( c->keys.get, _ ( "Export to directory" ), nullptr, config );
    }
}


/**
 * @brief Otevře souborový dialog Put (výběr více souborů MZF).
 * @param c Kontext.
 */
static void qd_open_put ( st_QD_CTX *c )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 0;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    config.path = mzdisk_config_dialog_dir ( c->cfg, c->cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( c->keys.put, _ ( "Import MZF File" ), ".mzf", config );
}


/**
 * @brief Otevře souborový dialog výběru jednoho souboru ze složky Put.
 * @param c      Kontext.
 * @param key    Klíč dialogu (z `c->keys`).
 * @param title  Přeložený titulek.
 * @param filter Filtr IGFD (".mzf", ".mzt", "((.*))" = všechny soubory).
 */
static void qd_open_source ( st_QD_CTX *c, const char *key, const char *title, const char *filter )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    config.path = mzdisk_config_dialog_dir ( c->cfg, c->cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( key, title, filter, config );
}


/**
 * @brief Otevře souborový dialog Export MZT (cílový soubor, jméno podle panel_qd_mzt_file_name()).
 * @param c Kontext.
 */
static void qd_open_export_mzt ( st_QD_CTX *c )
{
    char name[PANEL_QD_NAME_UTF8_MAX + 264];
    panel_qd_mzt_file_name ( c->d, c->s ? c->s->filepath : NULL, name, sizeof ( name ) );
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering | ImGuiFileDialogFlags_ConfirmOverwrite;
    config.path = mzdisk_config_dialog_dir ( c->cfg, c->cfg->last_get_dir );
    config.fileName = name;
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( c->keys.mzt_out, _ ( "Export to MZT" ), ".mzt", config );
}


/**
 * @brief Spustí akci (lišta, nabídka More, kontextové menu, dvojklik, prázdný stav, klávesy); nepovolenou ignoruje.
 * @param c   Kontext.
 * @param act Akce en_PANEL_QD_ACT.
 * @post Otevřený dialog nebo modál akce; dokument se tu nemění.
 */
static void qd_run_action ( st_QD_CTX *c, int act )
{
    if ( !panel_qd_action_enabled ( c->d, act, c->busy, NULL ) ) return;
    st_PANEL_QD_DATA *d = c->d;
    switch ( act ) {
        case PANEL_QD_ACT_PUT:
            qd_open_put ( c );
            break;
        case PANEL_QD_ACT_GET:
            qd_open_get ( c );
            break;
        case PANEL_QD_ACT_RENAME: {
            const int i = panel_dir_single_selected ( &d->dir, d->selected );
            if ( i < 0 ) break;
            (void) panel_qd_rename_open ( d, i, panel_qd_charset_jp ( c->cfg->fsmz_name_charset ) );
            break;
        }
        case PANEL_QD_ACT_DELETE:
            d->dlg.pending_delete = true;
            break;
        case PANEL_QD_ACT_PROPERTIES: {
            const int i = panel_dir_single_selected ( &d->dir, d->selected );
            if ( i >= 0 ) (void) panel_qd_props_open ( d, i, c->cfg->fsmz_name_charset );
            break;
        }
        case PANEL_QD_ACT_REPLACE:
            /* řádek se zvolí už teď; když se dokument za souborovým dialogem změní, nové načtení
               modelu řádek zruší a panel_qd_replace_prepare() skončí chybou */
            d->dlg.replace.row = panel_dir_single_selected ( &d->dir, d->selected );
            if ( d->dlg.replace.row >= 0 ) {
                qd_open_source ( c, c->keys.replace, _ ( "Replace file" ), ".mzf" );
            }
            break;
        case PANEL_QD_ACT_ORDER:
            (void) panel_qd_order_open ( d );
            break;
        case PANEL_QD_ACT_PUT_RAW:
            qd_open_source ( c, c->keys.raw, _ ( "Put raw data" ), "((.*))" );
            break;
        case PANEL_QD_ACT_IMPORT_MZT:
            qd_open_source ( c, c->keys.mzt_in, _ ( "Import MZT" ), ".mzt" );
            break;
        case PANEL_QD_ACT_EXPORT_MZT:
            qd_open_export_mzt ( c );
            break;
        default:
            break;
    }
}


/**
 * @brief Text bubliny akce: důvod nedostupnosti, jinak bublina akce.
 * @param c   Kontext.
 * @param act Akce.
 * @param enabled Výstup: akce je povolená.
 * @return Přeložený text, nebo NULL.
 */
static const char *qd_action_tip ( const st_QD_CTX *c, int act, bool *enabled )
{
    const char *reason = NULL;
    *enabled = panel_qd_action_enabled ( c->d, act, c->busy, &reason );
    if ( reason ) return _ ( reason );
    return QD_ACT_TIPS[act] ? _ ( QD_ACT_TIPS[act] ) : NULL;
}


/**
 * @brief Nabídka More: akce bez vlastního tlačítka v liště.
 *
 * Zakázaná položka má v bublině důvod, povolená popis akce.
 *
 * @param c Kontext.
 * @pre Po tlačítku More (popup "##qd_more" otevírá klik na něj).
 */
static void qd_more_menu ( st_QD_CTX *c )
{
    if ( !ImGui::BeginPopup ( "##qd_more" ) ) return;
    for ( int a = PANEL_QD_ACT_BAR_COUNT; a < PANEL_QD_ACT_COUNT; a++ ) {
        if ( a == PANEL_QD_ACT_PUT_RAW || a == PANEL_QD_ACT_IMPORT_MZT ) ImGui::Separator ();
        bool enabled = false;
        const char *tip = qd_action_tip ( c, a, &enabled );
        if ( ImGui::MenuItem ( _L ( QD_ACT_LABELS[a] ), NULL, false, enabled ) ) qd_run_action ( c, a );
        if ( tip && ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
            ui_tooltip_show ( tip );
        }
    }
    ImGui::EndPopup ();
}


/**
 * @brief Lišta: akce a More vlevo (zkracování na ikony), Encoding, filtr a přepínač detailu vpravo.
 *
 * Pořadí zkracování: Properties, Rename, Delete, More, Get, nakonec Put
 * (panel_dir_toolbar_fit() jako FSMZ). More drží text déle než akce se
 * známou ikonou a klávesou: "..." samo neříká, že skrývá další akce.
 *
 * @param c      Kontext.
 * @param narrow true = okno je pro detail příliš úzké.
 * @param shown  Vstup/výstup: detail je zobrazený.
 * @post Kurzor je PANEL_TOOLBAR_BODY_GAP pod lištou; po změně filtru nebo kódování je viditelnost přepočtená.
 */
static void qd_toolbar ( st_QD_CTX *c, bool narrow, bool *shown )
{
    st_PANEL_QD_DATA *d = c->d;
    st_MZDISK_CONFIG *cfg = c->cfg;
    const float gap = ui_px ( UI_ROW_GAP );
    const float side = ui_px ( UI_CONTROL_H );

    float full_w[QD_TB_COUNT];
    float left_full = 2.0f * ui_border_px () + (float) ( QD_TB_COUNT + 2 - 1 ) * gap;
    for ( int a = 0; a < QD_TB_COUNT; a++ ) {
        full_w[a] = ui_button_icon_fit_width ( _L ( QD_TB_LABELS[a] ), QD_TB_ICONS[a] );
        left_full += full_w[a];
    }
    static const int order[QD_TB_COUNT] = { PANEL_QD_ACT_PROPERTIES, PANEL_QD_ACT_RENAME, PANEL_QD_ACT_DELETE,
                                            QD_TB_MORE, PANEL_QD_ACT_GET, PANEL_QD_ACT_PUT };
    float saving[QD_TB_COUNT];
    for ( int k = 0; k < QD_TB_COUNT; k++ ) saving[k] = full_w[order[k]] - side;

    const int n_enc = (int) IM_ARRAYSIZE ( s_qd_charset_labels );
    const float combo_w = ui_combo_fit_width ( s_qd_charset_labels, n_enc );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float label_w = ceilf ( ImGui::CalcTextSize ( _ ( "Encoding" ) ).x );
    ImGui::PopFont ();
    const float right_fixed = ui_px ( UI_TOOLBAR_GROUP_GAP ) + label_w + gap + combo_w + gap + gap + side;
    const st_PANEL_DIR_TOOLBAR_FIT fit = panel_dir_toolbar_fit ( ImGui::GetContentRegionAvail ().x, left_full, saving,
                                                                 QD_TB_COUNT, 1, right_fixed,
                                                                 ui_px ( QD_FILTER_W ), ui_px ( UI_FILTER_MIN_W ),
                                                                 label_w + gap, ui_px ( PANEL_DIR_FILTER_FLOOR_W ) );
    bool icon_only[QD_TB_COUNT] = { false };
    for ( int k = 0; k < fit.icon_only_count && k < QD_TB_COUNT; k++ ) icon_only[order[k]] = true;

    bool changed = false;
    ui_toolbar_begin ( "qd_dir_tb" );
    for ( int a = 0; a < QD_TB_COUNT; a++ ) {
        if ( a == PANEL_QD_ACT_RENAME || a == PANEL_QD_ACT_PROPERTIES ) ui_toolbar_separator ();
        /* More jen otevírá nabídku, důvody zakázaných akcí mají její položky */
        bool enabled = ( a == QD_TB_MORE );
        const char *tip = ( a == QD_TB_MORE ) ? NULL : qd_action_tip ( c, a, &enabled );
        bool pressed;
        if ( icon_only[a] ) {
            char t[320];
            snprintf ( t, sizeof ( t ), "%s%s%s", _ ( QD_TB_LABELS[a] ), tip ? "\n" : "", tip ? tip : "" );
            pressed = ui_toolbar_icon_button ( QD_TB_LABELS[a], QD_TB_ICONS[a], QD_TB_FALLBACK[a], enabled, t );
        } else {
            pressed = ui_toolbar_button ( _L ( QD_TB_LABELS[a] ), QD_TB_ICONS[a], enabled, tip );
        }
        if ( a == QD_TB_MORE ) {
            if ( pressed ) {
                const ImVec2 bmin = ImGui::GetItemRectMin ();
                const ImVec2 bmax = ImGui::GetItemRectMax ();
                ImGui::SetNextWindowPos ( ImVec2 ( bmin.x, bmax.y + ui_px ( 4.0f ) ) );
                ImGui::OpenPopup ( "##qd_more" );
            }
            qd_more_menu ( c );
        } else if ( pressed && enabled ) {
            qd_run_action ( c, a );
        }
    }

    ui_toolbar_right ();
    if ( !fit.hide_label ) ui_toolbar_text ( _ ( "Encoding" ) );
    ui_toolbar_item ();
    ImGui::SetNextItemWidth ( combo_w );
    if ( ui_combo ( "##qd_name_charset", &cfg->fsmz_name_charset, s_qd_charset_labels, n_enc ) ) {
        mzdisk_config_save ( cfg );
        changed = true;
    }
    if ( fit.hide_label ) ui_tooltip ( _ ( "Encoding" ) );
    if ( ui_filter_field ( "qd_filter", d->dir.filter, (int) sizeof ( d->dir.filter ), _ ( "Filter" ),
                           (size_t) d->dir.visible_count, (size_t) d->file_count, fit.filter_w / ui_scale_get () ) ) {
        changed = true;
    }
    bool on = *shown;
    if ( ui_toolbar_icon_toggle ( "qd_detail", ICON_LC_PANEL_RIGHT, "D", &on, _ ( "Details" ) ) ) {
        if ( narrow ) {
            d->dir.detail_narrow_on = on;
        } else {
            cfg->dir_detail_visible = on;
            mzdisk_config_save ( cfg );
        }
        *shown = on;
    }
    ui_toolbar_end ();
    ui_gap ( PANEL_TOOLBAR_BODY_GAP );

    if ( changed ) panel_qd_dir_update ( d, cfg->fsmz_name_charset );
}


/**
 * @brief Šířky pevných sloupců z obsahu a titulků (měří všechny soubory, ne jen zobrazené).
 * @param d     Model.
 * @param col_w Výstup: šířky sloupců bez odsazení buněk (index en_PANEL_QD_COL; Name 0).
 * @param jp    Kódování jmen (texty buněk).
 * @return Součet šířek pevných sloupců včetně odsazení buněk (bez zaškrtávátek).
 */
static float qd_column_widths ( const st_PANEL_QD_DATA *d, float col_w[PANEL_QD_COL_COUNT], bool jp )
{
    float content[PANEL_QD_COL_COUNT] = { 0 };
    {
        UiMonoFontScope mono;
        for ( int i = 0; i < d->file_count; i++ ) {
            for ( int c = 0; c < PANEL_QD_COL_COUNT; c++ ) {
                if ( c == PANEL_QD_COL_NAME || c == PANEL_QD_COL_STATUS ) continue;
                char buf[PANEL_QD_CELL_MAX];
                panel_qd_cell_text ( d, i, c, jp, buf, sizeof ( buf ) );
                content[c] = ImMax ( content[c], ImGui::CalcTextSize ( buf ).x );
            }
        }
        content[PANEL_QD_COL_START] = ImMax ( content[PANEL_QD_COL_START], ImGui::CalcTextSize ( "FFFFh" ).x );
        content[PANEL_QD_COL_EXEC] = content[PANEL_QD_COL_START];
    }
    for ( int i = 0; i < d->file_count; i++ ) {
        char buf[PANEL_QD_CELL_MAX];
        panel_qd_cell_text ( d, i, PANEL_QD_COL_STATUS, jp, buf, sizeof ( buf ) );
        content[PANEL_QD_COL_STATUS] = ImMax ( content[PANEL_QD_COL_STATUS], ImGui::CalcTextSize ( buf ).x );
    }

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float total = 0.0f;
    const float pad2 = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    for ( int c = 0; c < PANEL_QD_COL_COUNT; c++ ) {
        if ( c == PANEL_QD_COL_NAME ) {
            col_w[c] = 0.0f;
            continue;
        }
        char up[64];
        ui_text_upper ( up, (int) sizeof ( up ), c == PANEL_QD_COL_NUM ? QD_COL_TITLES[c] : _ ( QD_COL_TITLES[c] ) );
        col_w[c] = ceilf ( ImMax ( ImGui::CalcTextSize ( up ).x, content[c] ) );
        total += col_w[c] + pad2;
    }
    ImGui::PopFont ();
    return total;
}


/**
 * @brief Položky kontextového menu řádku: tytéž akce a povolení jako lišta a k nim Replace.
 * @param c Kontext.
 * @pre Uvnitř otevřeného popupu.
 */
static void qd_row_menu ( st_QD_CTX *c )
{
    static const int acts[] = { PANEL_QD_ACT_PUT, PANEL_QD_ACT_GET, PANEL_QD_ACT_RENAME, PANEL_QD_ACT_REPLACE,
                                PANEL_QD_ACT_DELETE, PANEL_QD_ACT_PROPERTIES };
    for ( int a : acts ) {
        if ( a == PANEL_QD_ACT_RENAME || a == PANEL_QD_ACT_PROPERTIES ) ImGui::Separator ();
        const bool enabled = panel_qd_action_enabled ( c->d, a, c->busy, NULL );
        if ( ImGui::MenuItem ( _L ( QD_ACT_LABELS[a] ), NULL, false, enabled ) ) qd_run_action ( c, a );
    }
}


/**
 * @brief Prázdný stav tabulky podle panel_qd_empty_state() s akcí.
 * @param c Kontext.
 */
static void qd_empty_state ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    switch ( panel_qd_empty_state ( d ) ) {
        case PANEL_QD_EMPTY_NO_FILES: {
            const bool put_ok = panel_qd_action_enabled ( d, PANEL_QD_ACT_PUT, c->busy, NULL );
            ImGui::BeginDisabled ( !put_ok );
            if ( ui_empty_state_ex ( ICON_LC_FOLDER_OPEN, _ ( "No files yet" ),
                                     _ ( "Use Put or drop files here from another disk window." ),
                                     _L ( "Put##qd_empty_put" ), ICON_LC_FILE_INPUT ) && put_ok ) {
                qd_run_action ( c, PANEL_QD_ACT_PUT );
            }
            ImGui::EndDisabled ();
            break;
        }
        case PANEL_QD_EMPTY_NO_MATCHES:
            if ( ui_empty_state_ex ( ICON_LC_SEARCH, _ ( "No matches" ), _ ( "Clear the filter to show all files." ),
                                     _L ( "Clear Filter##qd_clear" ), ICON_LC_X ) ) {
                d->dir.filter[0] = '\0';
                panel_qd_dir_update ( d, c->cfg->fsmz_name_charset );
            }
            break;
        case PANEL_QD_EMPTY_NO_COUNT:
            if ( ui_empty_state_ex ( ICON_LC_TRIANGLE_ALERT, _ ( "No directory count" ),
                                     _ ( "The track does not start with a block count, so there is no file listing." ),
                                     _L ( "Inspect Track##qd_track" ), ICON_LC_ROWS_3 ) ) {
                c->frame.show_tab = MZDISK_TAB_BLOCK_MAP;
            }
            break;
        case PANEL_QD_EMPTY_EXTRA_BLOCKS:
            if ( ui_empty_state_ex ( ICON_LC_TRIANGLE_ALERT, _ ( "No listed files. Additional blocks found." ),
                                     _ ( "The block count is 0, but the track has more blocks after it." ),
                                     _L ( "Show Blocks##qd_blocks" ), ICON_LC_ROWS_3 ) ) {
                c->frame.show_tab = MZDISK_TAB_BLOCK_MAP;
            }
            break;
        default:
            break;
    }
}


/**
 * @brief Tabulka adresáře: hlavička se zaškrtávátkem "vše", řádky s výběrem, kontextovým menu a dvojklikem (Get).
 * @param c      Kontext.
 * @param col_w  Šířky pevných sloupců (qd_column_widths()).
 * @param hidden Maska skrytých sloupců (panel_qd_hidden_columns()).
 */
static void qd_table ( st_QD_CTX *c, const float col_w[PANEL_QD_COL_COUNT], unsigned hidden )
{
    st_PANEL_QD_DATA *d = c->d;
    const int charset = c->cfg->fsmz_name_charset;
    const bool jp = panel_qd_charset_jp ( charset );

    int cols[PANEL_QD_COL_COUNT];
    int n_cols = 0;
    for ( int k = 0; k < PANEL_QD_COL_COUNT; k++ ) {
        if ( !( hidden & ( 1u << k ) ) ) cols[n_cols++] = k;
    }

    const int sel = panel_qd_count_selected ( d );
    const bool any = d->dir.visible_count > 0;
    const bool dnd_on = ( c->owner_session_id != 0 && !c->busy && d->is_loaded );
    if ( ui_tool_table_begin_ex ( "qd_dir", n_cols + 1, ImGuiTableFlags_NoSavedSettings, any ) ) {
        ImGui::TableSetupColumn ( "##sel", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                  ui_px ( UI_CHECKBOX_SIZE ) );
        for ( int k = 0; k < n_cols; k++ ) {
            const int col = cols[k];
            const char *title = col == PANEL_QD_COL_NUM ? QD_COL_TITLES[col] : _ ( QD_COL_TITLES[col] );
            if ( col == PANEL_QD_COL_NAME ) {
                ImGui::TableSetupColumn ( title, ImGuiTableColumnFlags_WidthStretch );
            } else {
                ImGui::TableSetupColumn ( title, ImGuiTableColumnFlags_WidthFixed, col_w[col] );
            }
        }
        ui_tool_table_headers ();
        ImGui::TableSetColumnIndex ( 0 );
        const int sa = ui_select_all_header ( "##qd_select_all", (size_t) sel, (size_t) d->dir.visible_count );
        if ( sa >= 0 ) panel_dir_select_all ( &d->dir, d->selected, sa == 1 );

        const float row_h = ui_px ( UI_TOOL_ROW_H );
        for ( int i = 0; i < d->file_count; i++ ) {
            if ( !d->dir.visible[i] ) continue;
            const st_PANEL_QD_FILE *f = &d->files[i];
            ImGui::PushID ( i );
            ui_tool_table_row ( d->selected[i] );
            panel_dir_imgui_scroll_row ( &d->dir, i );

            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            const bool clicked = ImGui::Selectable ( "##row", false,
                                                     PANEL_ROW_SELECTABLE_FLAGS
                                                     | ImGuiSelectableFlags_AllowOverlap
                                                     | ImGuiSelectableFlags_AllowDoubleClick,
                                                     ImVec2 ( 0.0f, row_h ) );
            if ( clicked ) {
                if ( !c->busy && ImGui::IsMouseDoubleClicked ( ImGuiMouseButton_Left ) ) {
                    panel_dir_select_only ( &d->dir, d->selected, i );
                    qd_run_action ( c, PANEL_QD_ACT_GET );
                } else {
                    panel_dir_imgui_row_click ( &d->dir, d->selected, i );
                }
            }
            if ( !c->busy ) {
                if ( ImGui::IsItemClicked ( ImGuiMouseButton_Right ) ) {
                    panel_dir_context_click ( &d->dir, d->selected, i );
                }
                if ( ImGui::BeginPopupContextItem ( "##qd_row_menu" ) ) {
                    qd_row_menu ( c );
                    ImGui::EndPopup ();
                }
            }
            /* tah do okna jiného disku: kopie, s Ctrl přesun; payload nese revizi dokumentu */
            if ( dnd_on && ImGui::BeginDragDropSource ( ImGuiDragDropFlags_None ) ) {
                st_DND_FILE_PAYLOAD payload;
                dnd_fill_payload_qd ( &payload, c->owner_session_id, c->doc->revision, i, d->selected, d->file_count );
                ImGui::SetDragDropPayload ( DND_PAYLOAD_FILE, &payload, sizeof ( payload ) );
                const char *verb = ImGui::GetIO ().KeyCtrl ? _ ( "Move:" ) : _ ( "Copy:" );
                if ( payload.count > 1 ) {
                    ImGui::Text ( "%s %d %s", verb, payload.count, _ ( "files" ) );
                } else {
                    char name[PANEL_QD_NAME_UTF8_MAX];
                    qd_name_utf8 ( c, f, name, sizeof ( name ) );
                    ImGui::Text ( "%s %s", verb, name );
                }
                ImGui::EndDragDropSource ();
            }

            ImGui::SetCursorScreenPos ( cell );
            bool cb = d->selected[i];
            if ( ui_checkbox ( "##cb", &cb ) ) panel_dir_click ( &d->dir, d->selected, i, PANEL_DIR_CLICK_CHECKBOX );

            for ( int k = 0; k < n_cols; k++ ) {
                const int col = cols[k];
                ImGui::TableSetColumnIndex ( k + 1 );
                if ( col == PANEL_QD_COL_NAME && ( f->flags & QD_DIR_F_HEADER_KIND ) == 0 ) {
                    char raw[MZDSK_QD_NAME_SIZE];
                    (void) qd_raw_name ( f, raw );
                    panel_fsmz_name_cell_raw ( raw, charset );
                    continue;
                }
                char buf[PANEL_QD_CELL_MAX];
                panel_qd_cell_text ( d, i, col, jp, buf, sizeof ( buf ) );
                if ( col == PANEL_QD_COL_STATUS ) {
                    ui_tool_cell_static ( buf, f->flags ? UI_COL_AMBER : UI_COL_TEXT_SECONDARY, false, false );
                } else {
                    const bool right = ( col == PANEL_QD_COL_NUM || col == PANEL_QD_COL_BYTES );
                    ui_tool_cell_static ( buf, UI_COL_TEXT, true, right );
                }
            }
            ImGui::PopID ();
        }
        ui_tool_table_end ();
    }
    if ( !any ) qd_empty_state ( c );
}


/**
 * @brief Detail jednoho souboru jen ke čtení: jméno, hex jména a údaje hlavičky, bloky a stav.
 * @param c   Kontext.
 * @param idx Index souboru.
 * @pre Uvnitř sloupce detailu.
 */
static void qd_detail_single ( st_QD_CTX *c, int idx )
{
    const st_PANEL_QD_DATA *d = c->d;
    const st_PANEL_QD_FILE *f = &d->files[idx];
    const int charset = c->cfg->fsmz_name_charset;
    const bool jp = panel_qd_charset_jp ( charset );
    const bool hok = ( f->flags & QD_DIR_F_HEADER_KIND ) == 0;

    if ( hok ) {
        char raw[MZDSK_QD_NAME_SIZE];
        const int n = qd_raw_name ( f, raw );
        mzname_display_text ( (const uint8_t *) raw, n, charset );
    } else {
        ImGui::TextUnformatted ( "?" );
    }

    char v[PANEL_QD_CMNT_UTF8_MAX];
    char line[160];
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    panel_qd_cell_text ( d, idx, PANEL_QD_COL_NUM, jp, v, sizeof ( v ) );
    ui_info_row ( "#", v, true );
    if ( hok ) {
        /* jméno hex: bajty do 0Dh (Sharp MZ ASCII) */
        size_t pos = 0;
        line[0] = '\0';
        const int n = panel_qd_name_len ( f->hdr.fname );
        for ( int i = 0; i < n && pos + 4 < sizeof ( line ); i++ ) {
            pos += (size_t) snprintf ( line + pos, sizeof ( line ) - pos, i ? " %02X" : "%02X", f->hdr.fname[i] );
        }
        ui_info_row_wrapped ( _ ( "Name (hex)" ), line, true, UI_STATUS_OK );
    }
    panel_qd_cell_text ( d, idx, PANEL_QD_COL_TYPE, jp, v, sizeof ( v ) );
    ui_info_row ( _ ( "Type" ), v, true );
    if ( hok ) snprintf ( line, sizeof ( line ), "%u B", (unsigned) f->hdr.fsize );
    else snprintf ( line, sizeof ( line ), "?" );
    ui_info_row ( _ ( "Header size" ), line, true );
    if ( f->body_block != QD_DIR_NO_BLOCK ) snprintf ( line, sizeof ( line ), "%u B", (unsigned) f->body_size );
    else snprintf ( line, sizeof ( line ), "?" );
    ui_info_row ( _ ( "Body size" ), line, true );
    panel_qd_cell_text ( d, idx, PANEL_QD_COL_START, jp, v, sizeof ( v ) );
    ui_info_row ( _ ( "Start" ), v, true );
    panel_qd_cell_text ( d, idx, PANEL_QD_COL_EXEC, jp, v, sizeof ( v ) );
    ui_info_row ( _ ( "Exec" ), v, true );
    if ( hok ) snprintf ( line, sizeof ( line ), "%02Xh %02Xh", f->hdr.extra[0], f->hdr.extra[1] );
    else snprintf ( line, sizeof ( line ), "?" );
    ui_info_row ( _ ( "Extra bytes" ), line, true );
    if ( hok ) panel_qd_comment_utf8 ( f->hdr.cmnt, jp, v, sizeof ( v ) );
    else snprintf ( v, sizeof ( v ), "?" );
    ui_info_row_wrapped ( _ ( "Comment" ), v, false, UI_STATUS_OK );
    snprintf ( line, sizeof ( line ), "%u", (unsigned) f->header_block );
    ui_info_row ( _ ( "Header block" ), line, true );
    if ( f->body_block != QD_DIR_NO_BLOCK ) snprintf ( line, sizeof ( line ), "%u", (unsigned) f->body_block );
    else snprintf ( line, sizeof ( line ), "?" );
    ui_info_row ( _ ( "Body block" ), line, true );
    panel_qd_status_text ( f->flags, v, sizeof ( v ) );
    ui_info_row_wrapped ( _ ( "Status" ), v, false, f->flags ? UI_STATUS_WARN : UI_STATUS_OK );
}


/**
 * @brief Detail výběru více souborů: ikona, počet a součet velikostí z hlaviček.
 * @param c Kontext.
 * @param n Počet vybraných (>= 2).
 */
static void qd_detail_multi ( const st_QD_CTX *c, int n )
{
    const st_PANEL_QD_DATA *d = c->d;
    unsigned long long total = 0;
    for ( int i = 0; i < d->file_count; i++ ) {
        if ( d->selected[i] && d->dir.visible[i] && ( d->files[i].flags & QD_DIR_F_HEADER_KIND ) == 0 ) {
            total += d->files[i].hdr.fsize;
        }
    }
    const float side = ui_px ( UI_EMPTY_ICON );
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    if ( ui_draw_icon ( ImGui::GetWindowDrawList (), pos, side, ICON_LC_FILES, ui_col ( UI_COL_TEXT_SECONDARY ) ) ) {
        ImGui::Dummy ( ImVec2 ( side, side ) );
    }
    char line[96];
    snprintf ( line, sizeof ( line ), ngettext ( "%d file selected", "%d files selected", n ), n );
    ImGui::TextUnformatted ( line );
    snprintf ( line, sizeof ( line ), "%llu B", total );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( line );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Adresář: lišta, pruh nálezů, tabulka, souhrn, detail a klávesy.
 * @param c    Kontext.
 * @param info Model Info (souhrn), smí být NULL.
 */
static void qd_directory ( st_QD_CTX *c, const st_PANEL_QD_INFO_DATA *info )
{
    st_PANEL_QD_DATA *d = c->d;
    st_MZDISK_CONFIG *cfg = c->cfg;
    panel_qd_dir_update ( d, cfg->fsmz_name_charset );

    ui_layout_push ();

    float col_w[PANEL_QD_COL_COUNT];
    const float fixed_w = qd_column_widths ( d, col_w, panel_qd_charset_jp ( cfg->fsmz_name_charset ) );
    const float scale = ui_scale_get ();
    const bool narrow = panel_dir_detail_narrow ( ImGui::GetContentRegionAvail ().x / scale, fixed_w / scale );
    if ( !narrow ) d->dir.detail_narrow_on = false;
    bool shown = panel_dir_detail_shown ( cfg->dir_detail_visible, narrow, d->dir.detail_narrow_on );

    qd_toolbar ( c, narrow, &shown );
    if ( c->busy ) panel_dir_imgui_busy_notice ( "qd_busy" );
    if ( d->is_loaded && !d->clean ) {
        if ( ui_notice_bar ( "qd_not_clean", _ ( PANEL_QD_NOT_CLEAN_TIP ), _L ( "Show Info##qd_show_info" ),
                             ICON_LC_INFO ) ) {
            c->frame.show_tab = MZDISK_TAB_INFO;
        }
        ui_gap ( UI_ROW_GAP );
    }

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float summary_h = ui_px ( PANEL_DIR_SUMMARY_H );
    const float detail_w = shown ? ui_px ( PANEL_DIR_DETAIL_W ) + ui_px ( PANEL_DIR_DETAIL_GAP ) : 0.0f;
    float table_w = floorf ( avail.x - detail_w );
    float table_h = floorf ( avail.y - summary_h );
    if ( table_w < 1.0f ) table_w = 1.0f;
    if ( table_h < ui_px ( UI_CONTROL_H ) ) table_h = ui_px ( UI_CONTROL_H );

    /* úzká tabulka: skrýt Blocks, Exec, Start (méně důležité nejdřív) */
    float fixed[PANEL_QD_COL_COUNT];
    const float pad2 = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    for ( int k = 0; k < PANEL_QD_COL_COUNT; k++ ) fixed[k] = col_w[k] + pad2;
    const unsigned hidden = panel_qd_hidden_columns ( table_w, fixed, ui_px ( UI_CHECKBOX_SIZE ) + pad2,
                                                      ui_px ( PANEL_DIR_NAME_MIN_W ) );

    ImGui::BeginChild ( "##qd_dir_area", ImVec2 ( table_w, table_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    qd_table ( c, col_w, hidden );
    ImGui::EndChild ();

    /* drop cíl přes celou plochu tabulky (i prázdnou), jako adresáře disket; obraz s nálezy
       drop odmítne s chybovým modálem (dnd_handle_drop()), Ctrl+drop je přesun (dnd_plan.h) */
    if ( c->owner_session_id != 0 && !c->busy ) {
        const ImRect area ( body, ImVec2 ( body.x + table_w, body.y + table_h ) );
        if ( ImGui::BeginDragDropTargetCustom ( area, ImGui::GetID ( "##qd_dnd_area" ) ) ) {
            const ImGuiPayload *p = ImGui::AcceptDragDropPayload ( DND_PAYLOAD_FILE );
            if ( p && p->DataSize == (int) sizeof ( st_DND_FILE_PAYLOAD ) ) {
                const st_DND_FILE_PAYLOAD *payload = (const st_DND_FILE_PAYLOAD *) p->Data;
                char err[256] = { 0 };
                const bool is_move = ImGui::GetIO ().KeyCtrl;
                /* cílový CP/M user -1: Quick Disk ho ignoruje */
                const en_MZDSK_RES r = dnd_handle_drop ( payload, c->owner_session_id, is_move, cfg->dnd_dup_mode, -1,
                                                         err, sizeof ( err ) );
                if ( r != MZDSK_RES_OK ) fprintf ( stderr, "DnD failed: %s\n", err );
                /* drop mohl znovu načíst panely session: viditelnost musí platit už v tomto snímku */
                panel_qd_dir_update ( d, cfg->fsmz_name_charset );
            }
            ImGui::EndDragDropTarget ();
        }
    }

    ImGui::SetCursorScreenPos ( ImVec2 ( body.x, body.y + table_h ) );
    ImGui::BeginChild ( "##qd_summary", ImVec2 ( table_w, summary_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        char text[256];
        panel_qd_summary_text ( info, text, sizeof ( text ) );
        panel_dir_imgui_summary ( panel_qd_count_selected ( d ), text );
    }
    ImGui::EndChild ();

    if ( shown ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( body.x + table_w + ui_px ( PANEL_DIR_DETAIL_GAP ), body.y ) );
        if ( panel_dir_imgui_detail_begin ( "##qd_detail" ) ) {
            const int n = panel_qd_count_selected ( d );
            const int single = panel_dir_single_selected ( &d->dir, d->selected );
            if ( single >= 0 ) {
                qd_detail_single ( c, single );
            } else if ( n > 1 ) {
                qd_detail_multi ( c, n );
            } else {
                panel_dir_imgui_detail_empty ();
            }
        }
        panel_dir_imgui_detail_end ();
    }

    ui_layout_pop ();

    switch ( panel_dir_imgui_key ( c->busy ) ) {
        case PANEL_DIR_KEY_DELETE:
            qd_run_action ( c, PANEL_QD_ACT_DELETE );
            break;
        case PANEL_DIR_KEY_RENAME:
            qd_run_action ( c, PANEL_QD_ACT_RENAME );
            break;
        case PANEL_DIR_KEY_SELECT_ALL:
            panel_dir_select_all ( &d->dir, d->selected, true );
            break;
        default:
            break;
    }
}


/**
 * @brief Modály Delete (seznam), Rename a Properties.
 *
 * Úspěšná úprava nastaví výsledek snímku (zápis a operace). Při chybě
 * zůstane dokument beze změny (operace modelu) a výsledek je FAILED:
 * Delete otevře chybový modál session, Rename a Properties zůstanou
 * otevřené s chybou ve formuláři (panel_qd_rename_error(),
 * panel_qd_props_error()), takže se rozpracované hodnoty neztratí.
 *
 * @param c Kontext.
 */
static void qd_popups ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    const int charset = c->cfg->fsmz_name_charset;
    const bool jp = panel_qd_charset_jp ( charset );

    /* Delete: jména v UTF-8 (s_names je jen pomocný buffer renderu, plní se každý snímek) */
    {
        static char s_names[PANEL_QD_MAX_FILES][PANEL_QD_NAME_UTF8_MAX];
        static const char *s_items[PANEL_QD_MAX_FILES];
        int n = 0;
        if ( d->dlg.pending_delete ) {
            for ( int i = 0; i < d->file_count; i++ ) {
                if ( !d->selected[i] || !d->dir.visible[i] ) continue;
                qd_name_utf8 ( c, &d->files[i], s_names[n], sizeof ( s_names[0] ) );
                s_items[n] = s_names[n];
                n++;
            }
            if ( n == 0 ) d->dlg.pending_delete = false;
        }
        char title[64];
        snprintf ( title, sizeof ( title ), ngettext ( "Delete %d file?", "Delete %d files?", n ), n );
        if ( mzdisk_dlg_confirm_list ( "qd_delete", &d->dlg.pending_delete, title, s_items, n, _L ( "Delete" ) )
             == 1 ) {
            const en_MZDSK_QD_RES res = panel_qd_delete_selected ( d, c->doc, charset );
            if ( res == MZDSK_QD_OK ) {
                qd_op ( c, N_ ( "Delete" ), true, true );
            } else {
                qd_op ( c, N_ ( "Delete" ), false, false );
                qd_error ( c, N_ ( "Delete failed" ), NULL, res );
            }
        }
    }

    /* Rename: chyba zápisu (např. kolize jména) nechá modál otevřený s chybou, dokud se jméno nezmění */
    {
        const int ri = d->dlg.rename_index;
        const bool idx_ok = ( ri >= 0 && ri < d->file_count );
        if ( !idx_ok ) d->dlg.pending_rename = false;
        char cur[PANEL_QD_NAME_UTF8_MAX] = "";
        if ( idx_ok ) qd_name_utf8 ( c, &d->files[ri], cur, sizeof ( cur ) );
        const char *why = d->dlg.pending_rename ? panel_qd_rename_error ( d, jp ) : NULL;
        const int rr = mzdisk_dlg_rename ( "qd_rename", &d->dlg.pending_rename, cur, _ ( "New name" ), d->dlg.rename_buf,
                                           (int) sizeof ( d->dlg.rename_buf ), why ? _ ( why ) : NULL );
        if ( rr == 1 && idx_ok ) {
            const en_MZDSK_QD_RES res = panel_qd_rename_submit ( d, c->doc, charset );
            qd_op ( c, N_ ( "Rename" ), res == MZDSK_QD_OK, res == MZDSK_QD_OK );
        } else if ( rr == 0 ) {
            d->dlg.rename_index = -1;
        }
    }

    /* Properties: chyba zápisu nechá formulář otevřený s chybou až do další úpravy pole */
    {
        st_PANEL_QD_PROPS *p = &d->dlg.props;
        if ( p->open && ( p->row < 0 || p->row >= d->file_count ) ) p->open = false;
        const char *labels[7] = { _ ( "Name" ), _ ( "Type" ), _ ( "Start" ), _ ( "Exec" ), _ ( "Comment" ),
                                  _ ( "Size" ), _ ( "Extra bytes" ) };
        float field_w;
        {
            UiMonoFontScope mono;
            field_w = ceilf ( ImGui::CalcTextSize ( "W" ).x * (float) QD_PROPS_CMNT_CHARS )
                      + 2.0f * ui_px ( UI_CONTROL_PAD_X );
        }
        if ( mzdisk_dlg_form_begin ( "qd_props", &p->open, _ ( "Properties" ), labels, 7, field_w ) ) {
            bool submit = false;
            bool edited = false;
            ui_form_row ( labels[0] );
            {
                UiMonoFontScope mono;
                ImGui::SetNextItemWidth ( field_w );
                submit |= ImGui::InputText ( "##qd_props_name", p->name, sizeof ( p->name ),
                                             ImGuiInputTextFlags_EnterReturnsTrue );
                edited |= ImGui::IsItemEdited ();
            }
            ui_form_row ( labels[1] );
            edited |= ui_hex_field ( "##qd_props_type", &p->hdr.value[0], 2 );
            ui_form_row ( labels[2] );
            edited |= ui_hex_field ( "##qd_props_start", &p->hdr.value[1], 4 );
            ui_form_row ( labels[3] );
            edited |= ui_hex_field ( "##qd_props_exec", &p->hdr.value[2], 4 );
            ui_form_row ( labels[4] );
            {
                UiMonoFontScope mono;
                ImGui::SetNextItemWidth ( field_w );
                submit |= ImGui::InputText ( "##qd_props_cmnt", p->cmnt, sizeof ( p->cmnt ),
                                             ImGuiInputTextFlags_EnterReturnsTrue );
                edited |= ImGui::IsItemEdited ();
            }
            /* velikost a bajty 12h a 13h jen ke čtení: Properties tělo nemění */
            char ro[32];
            ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
            ui_form_row ( labels[5] );
            snprintf ( ro, sizeof ( ro ), "%u B", (unsigned) p->fsize );
            {
                UiMonoFontScope mono;
                ImGui::TextUnformatted ( ro );
            }
            ui_form_row ( labels[6] );
            snprintf ( ro, sizeof ( ro ), "%02Xh %02Xh", p->extra[0], p->extra[1] );
            {
                UiMonoFontScope mono;
                ImGui::TextUnformatted ( ro );
            }
            ImGui::PopStyleColor ();

            /* úprava pole ruší chybu posledního zápisu */
            if ( edited ) p->error = NULL;
            const char *why = panel_qd_props_error ( d );
            const bool ok_enabled = !why && panel_qd_props_changed ( d );
            const int r = mzdisk_dlg_form_end ( why ? _ ( why ) : NULL, _L ( "Apply##qd_props" ), ok_enabled, submit );
            if ( r == 1 ) {
                const en_MZDSK_QD_RES res = panel_qd_props_apply ( d, c->doc );
                qd_op ( c, N_ ( "Properties" ), res == MZDSK_QD_OK, res == MZDSK_QD_OK );
            }
        }
    }
}


/**
 * @brief Klávesy modálu Change order: šipky mění výběr, Alt+šipky posouvají vybraný soubor.
 *
 * Šipky si modál přivlastní každý snímek, i když je vidět kurzor navigace
 * (po otevření z klávesnice ho má tlačítko patičky): jinak by tentýž stisk
 * posunul soubor a zároveň fokus. Tlačítka jsou dál dostupná klávesou Tab
 * a šipkami vlevo a vpravo.
 *
 * @param d Model s otevřeným modálem.
 * @return true = výběr se posunul (seznam má odrolovat na vybraný řádek).
 * @pre Uvnitř okna modálu.
 */
static bool qd_order_keys ( st_PANEL_QD_DATA *d )
{
    const ImGuiID owner = ImGui::GetID ( "##qd_order_keys" );
    ImGui::SetKeyOwner ( ImGuiKey_UpArrow, owner );
    ImGui::SetKeyOwner ( ImGuiKey_DownArrow, owner );
    const int delta = ( ImGui::IsKeyPressed ( ImGuiKey_DownArrow ) ? 1 : 0 )
                      - ( ImGui::IsKeyPressed ( ImGuiKey_UpArrow ) ? 1 : 0 );
    if ( delta == 0 ) return false;
    if ( ImGui::GetIO ().KeyAlt ) return panel_qd_order_move ( d, delta );
    const int sel = d->dlg.order.sel + delta;
    if ( sel < 0 || sel >= d->dlg.order.n ) return false;
    d->dlg.order.sel = sel;
    return true;
}


/**
 * @brief Seznam modálu Change order: nové číslo, dosavadní číslo a jméno všech souborů v novém pořadí.
 *
 * Soubor, který číslo mění, má dosavadní číslo hlavní barvou, ostatní vedlejší.
 *
 * @param c      Kontext.
 * @param scroll true = odrolovat na vybraný řádek.
 * @param width  Šířka seznamu v px.
 * @param num_w  Šířky sloupců nového a dosavadního čísla v px.
 * @param host_h Výška okna systému, nad kterým modál stojí (u odpojeného okna session jeho vlastní).
 */
static void qd_order_list ( st_QD_CTX *c, bool scroll, float width, const float num_w[2], float host_h )
{
    st_PANEL_QD_DATA *d = c->d;
    st_PANEL_QD_ORDER *o = &d->dlg.order;
    const int charset = c->cfg->fsmz_name_charset;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    /* modál i s tlačítky se má vejít do okna aplikace (P09) */
    const int fit = (int) ( ( host_h - ui_px ( QD_ORDER_CHROME_H ) ) / row_h );
    const int rows = ImMin ( o->n, ImClamp ( fit, QD_ORDER_ROWS_MIN, QD_ORDER_ROWS_MAX ) );
    const float list_h = (float) ( rows + 1 ) * row_h + 2.0f * ui_border_px ();

    ImGui::BeginChild ( "##qd_order_list", ImVec2 ( width, list_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar );
    /* výběr řeší šipky modálu (qd_order_keys()), navigace ImGui do řádků nevstupuje */
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );
    if ( ui_tool_table_begin ( "qd_order", 3, ImGuiTableFlags_NoSavedSettings ) ) {
        const ImGuiTableColumnFlags fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize;
        ImGui::TableSetupColumn ( _ ( "New #" ), fixed, num_w[0] );
        ImGui::TableSetupColumn ( _ ( "Old #" ), fixed, num_w[1] );
        ImGui::TableSetupColumn ( _ ( "Name" ), ImGuiTableColumnFlags_WidthStretch );
        ui_tool_table_headers ();
        for ( int i = 0; i < o->n; i++ ) {
            const int old = o->order[i];
            if ( old < 0 || old >= d->file_count ) break;
            const st_PANEL_QD_FILE *f = &d->files[old];
            ImGui::PushID ( i );
            ui_tool_table_row ( i == o->sel );
            if ( scroll && i == o->sel ) ImGui::SetScrollHereY ( 0.5f );
            const ImVec2 cell = ImGui::GetCursorScreenPos ();
            if ( ImGui::Selectable ( "##row", false, PANEL_ROW_SELECTABLE_FLAGS, ImVec2 ( 0.0f, row_h ) ) ) {
                o->sel = i;
            }
            ImGui::SetCursorScreenPos ( cell );
            char num[16];
            snprintf ( num, sizeof ( num ), "%d", i + 1 );
            ui_tool_cell_static ( num, UI_COL_TEXT, true, true );
            ImGui::TableSetColumnIndex ( 1 );
            snprintf ( num, sizeof ( num ), "%d", old + 1 );
            ui_tool_cell_static ( num, old == i ? UI_COL_TEXT_SECONDARY : UI_COL_TEXT, true, true );
            ImGui::TableSetColumnIndex ( 2 );
            if ( ( f->flags & QD_DIR_F_HEADER_KIND ) == 0 ) {
                char raw[MZDSK_QD_NAME_SIZE];
                (void) qd_raw_name ( f, raw );
                panel_fsmz_name_cell_raw ( raw, charset );
            } else {
                ui_tool_cell_static ( "?", UI_COL_TEXT, true, false );
            }
            ImGui::PopID ();
        }
        ui_tool_table_end ();
    }
    ImGui::PopItemFlag ();
    ImGui::EndChild ();
}


/**
 * @brief Modál Change order: věta, Move up a Move down, seznam všech souborů (bez filtru) a Apply při změně.
 *
 * Chyba zápisu nechá modál otevřený s rozpracovaným pořadím a důvodem.
 *
 * @param c Kontext.
 */
static void qd_order_modal ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    st_PANEL_QD_ORDER *o = &d->dlg.order;
    const char *titles[2] = { _ ( "New #" ), _ ( "Old #" ) };
    float num_w[2];
    float width;
    {
        UiMonoFontScope mono;
        width = ceilf ( ImGui::CalcTextSize ( "W" ).x * (float) QD_ORDER_NAME_CHARS );
        num_w[0] = num_w[1] = ceilf ( ImGui::CalcTextSize ( "999" ).x );
    }
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    for ( int k = 0; k < 2; k++ ) {
        char up[64];
        ui_text_upper ( up, (int) sizeof ( up ), titles[k] );
        num_w[k] = ImMax ( num_w[k], ceilf ( ImGui::CalcTextSize ( up ).x ) );
    }
    ImGui::PopFont ();
    width += num_w[0] + num_w[1] + 6.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    /* ještě v okně volajícího: odpojené okno má jinou výšku než hlavní */
    const float host_h = ImGui::GetWindowViewport ()->WorkSize.y;

    if ( !mzdisk_dlg_form_begin ( "qd_order", &o->open, _ ( "Change order" ), NULL, 0, width ) ) return;

    /* po otevření víc snímků: v prvním ImGui nezná výšku seznamu a posun by ořízl */
    bool scroll = ( o->scroll_frames > 0 );
    if ( scroll ) o->scroll_frames--;
    scroll |= qd_order_keys ( d );

    ui_form_row_wide ();
    ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + ui_form_control_width () );
    ImGui::TextUnformatted ( _ ( "The ROM loader reads files in this order." ) );
    ImGui::PopTextWrapPos ();

    ui_form_row_wide ();
    ImGui::BeginDisabled ( o->sel <= 0 );
    if ( ui_button_icon ( _L ( "Move up##qd_order" ), ICON_LC_ARROW_UP, UI_BUTTON_DEFAULT, 0.0f ) ) {
        scroll |= panel_qd_order_move ( d, -1 );
    }
    ImGui::EndDisabled ();
    ui_tooltip ( "Alt+Up" );
    ImGui::SameLine ();
    ImGui::BeginDisabled ( o->sel >= o->n - 1 );
    if ( ui_button_icon ( _L ( "Move down##qd_order" ), ICON_LC_ARROW_DOWN, UI_BUTTON_DEFAULT, 0.0f ) ) {
        scroll |= panel_qd_order_move ( d, 1 );
    }
    ImGui::EndDisabled ();
    ui_tooltip ( "Alt+Down" );

    ui_form_row_wide ();
    qd_order_list ( c, scroll, ui_form_control_width (), num_w, host_h );

    const int r = mzdisk_dlg_form_end ( o->error ? _ ( o->error ) : NULL, _L ( "Apply##qd_order" ),
                                        panel_qd_order_changed ( d ), false );
    if ( r == 1 ) {
        const uint32_t revision = c->doc->revision;
        const en_MZDSK_QD_RES res = panel_qd_order_apply ( d, c->doc );
        qd_op ( c, N_ ( "Change order" ), res == MZDSK_QD_OK, c->doc->revision != revision );
    }
}


/**
 * @brief Potvrzení Replace: číslo a jméno souboru na disku, dosavadní a nová délka.
 * @param c Kontext.
 */
static void qd_replace_modal ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    st_PANEL_QD_REPLACE *rp = &d->dlg.replace;
    const bool row_ok = ( rp->row >= 0 && rp->row < d->file_count );
    if ( !row_ok ) rp->open = false;

    char num[16] = "";
    char name[PANEL_QD_NAME_UTF8_MAX] = "";
    char old_size[32] = "";
    char new_size[32];
    if ( row_ok ) {
        snprintf ( num, sizeof ( num ), "%u", (unsigned) d->files[rp->row].index + 1u );
        qd_name_utf8 ( c, &d->files[rp->row], name, sizeof ( name ) );
        snprintf ( old_size, sizeof ( old_size ), "%u B", (unsigned) d->files[rp->row].body_size );
    }
    snprintf ( new_size, sizeof ( new_size ), "%u B", (unsigned) rp->new_size );
    const st_MZDISK_DLG_ROW rows[] = {
        { "#", num, true },
        { _ ( "Name" ), name, true },
        { _ ( "Old size" ), old_size, true },
        { _ ( "New size" ), new_size, true },
    };
    st_MZDISK_DLG_CONFIRM cf;
    memset ( &cf, 0, sizeof ( cf ) );
    cf.title = _ ( "Replace file" );
    cf.text = _ ( "The contents, type and addresses come from the MZF file.\nThe name and position on the disk stay." );
    cf.rows = rows;
    cf.row_count = (int) IM_ARRAYSIZE ( rows );
    cf.confirm_label = _L ( "Replace##qd_replace" );
    cf.destructive = true;
    const bool was_open = rp->open;
    const int r = mzdisk_dlg_confirm ( "qd_replace", &rp->open, &cf );
    if ( !was_open || r == -1 ) return;
    const int row = rp->row;
    rp->row = -1;
    if ( r != 1 || !row_ok ) return;
    /* cesta do vlastního bufferu: nové načtení modelu po úspěchu stav dialogu vynuluje */
    const std::string path = rp->path;
    const en_MZDSK_QD_RES res = panel_qd_replace_file ( d, c->doc, d->files[row].index, path.c_str () );
    qd_op ( c, N_ ( "Replace" ), res == MZDSK_QD_OK, res == MZDSK_QD_OK );
    if ( res != MZDSK_QD_OK ) qd_error ( c, N_ ( "Replace failed" ), name, res );
}


/**
 * @brief Formulář Put raw data: jméno, typ, adresy a soubor s délkou.
 *
 * Chyba zápisu nechá formulář otevřený s hodnotami až do další úpravy pole.
 *
 * @param c Kontext.
 */
static void qd_raw_modal ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    st_PANEL_QD_RAW *p = &d->dlg.raw;
    const char *labels[6] = { _ ( "Name" ), _ ( "Type" ), _ ( "Start" ), _ ( "Exec" ), _ ( "File" ), _ ( "Size" ) };
    float field_w;
    float num_w;
    {
        UiMonoFontScope mono;
        const float ch = ImGui::CalcTextSize ( "W" ).x;
        field_w = ceilf ( ch * (float) QD_PROPS_CMNT_CHARS ) + 2.0f * ui_px ( UI_CONTROL_PAD_X );
        num_w = ceilf ( ch * 10.0f ) + 2.0f * ui_px ( UI_CONTROL_PAD_X );
    }
    if ( !mzdisk_dlg_form_begin ( "qd_raw", &p->open, _ ( "Put raw data" ), labels, 6, field_w ) ) return;

    bool submit = false;
    bool edited = false;
    const struct { const char *id; char *buf; size_t size; float w; } fields[4] = {
        { "##qd_raw_name", p->name, sizeof ( p->name ), field_w },
        { "##qd_raw_type", p->type, sizeof ( p->type ), num_w },
        { "##qd_raw_start", p->start, sizeof ( p->start ), num_w },
        { "##qd_raw_exec", p->exec, sizeof ( p->exec ), num_w },
    };
    for ( int k = 0; k < 4; k++ ) {
        ui_form_row ( labels[k] );
        UiMonoFontScope mono;
        ImGui::SetNextItemWidth ( fields[k].w );
        submit |= ImGui::InputText ( fields[k].id, fields[k].buf, fields[k].size, ImGuiInputTextFlags_EnterReturnsTrue );
        edited |= ImGui::IsItemEdited ();
    }
    ui_form_hint ( _ ( "Numbers are decimal, or hexadecimal with 0x or h." ) );

    ui_form_row ( labels[4] );
    /* cesta se kreslí od kurzoru, ne na účaří řádku jako text: dorovnat k popisku */
    ImGui::SetCursorPosY ( ImGui::GetCursorPosY () + ImGui::GetStyle ().FramePadding.y );
    ui_path_text_colored ( p->path, ui_form_control_width (), UI_COL_TEXT_SECONDARY );
    ui_form_row ( labels[5] );
    {
        char ro[32];
        if ( p->size >= 0 ) snprintf ( ro, sizeof ( ro ), "%lld B", p->size );
        else snprintf ( ro, sizeof ( ro ), "?" );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        UiMonoFontScope mono;
        ImGui::TextUnformatted ( ro );
        ImGui::PopStyleColor ();
    }

    if ( edited ) p->error = NULL;
    const char *why = panel_qd_raw_error ( d );
    const int r = mzdisk_dlg_form_end ( why ? _ ( why ) : NULL, _L ( "Put##qd_raw" ), why == NULL, submit );
    if ( r == 1 ) {
        const en_MZDSK_QD_RES res = panel_qd_raw_submit ( d, c->doc );
        qd_op ( c, N_ ( "Put raw data" ), res == MZDSK_QD_OK, res == MZDSK_QD_OK );
    }
}


/**
 * @brief Provede rozhodnutý import MZT jednou úpravou a ohlásí výsledek.
 *
 * Stavový řádek vždy nese počet vložených souborů ze všech, takže samé Skip
 * netvrdí, že se něco vložilo; dirty se nastaví jen při změně revize.
 *
 * @param c Kontext.
 * @pre Import běží a panel_qd_mzt_next_collision() vrátila false.
 */
static void qd_mzt_finish ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    const bool jp = panel_qd_charset_jp ( c->cfg->fsmz_name_charset );
    const uint32_t revision = c->doc->revision;
    st_PANEL_QD_MZT_RESULT r;
    const en_MZDSK_QD_RES res = panel_qd_mzt_commit ( d, c->doc, &r );
    qd_op ( c, N_ ( "Import MZT" ), res == MZDSK_QD_OK, c->doc->revision != revision );
    c->frame.op_done = (int) ( r.added + r.replaced );
    c->frame.op_total = (int) r.total;
    if ( res == MZDSK_QD_OK ) {
        panel_qd_note_import ( d, &r );
        return;
    }
    if ( !c->err ) return;
    const char *why = r.reason ? r.reason : panel_qd_res_reason ( res, c->doc->lib_err );
    if ( r.failed_record == 0 ) {
        mzdisk_dlg_error_set_reason ( c->err, N_ ( "Import MZT failed" ), NULL, why, N_ ( "No file was added." ) );
        return;
    }
    char name[PANEL_QD_NAME_UTF8_MAX];
    char text[512];
    mzdsk_qd_name_to_utf8 ( r.failed_name, jp, name, sizeof ( name ) );
    snprintf ( text, sizeof ( text ), _ ( "File %d of %u in the MZT: %s" ), r.failed_record, (unsigned) r.total,
               _ ( why ) );
    mzdisk_dlg_error_set_text ( c->err, N_ ( "Import MZT failed" ), name, text, N_ ( "No file was added." ) );
}


/**
 * @brief Import MZT: dotaz na kolizi jména, po poslední volbě provedení; zpráva po importu a exportu.
 *
 * Cancel v dotazu zahodí celý import, dokument se nemění (RB5).
 *
 * @param c Kontext.
 */
static void qd_mzt_modals ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    const bool jp = panel_qd_charset_jp ( c->cfg->fsmz_name_charset );
    const bool running = ( d->dlg.mzt != NULL );
    const bool asking = running && panel_qd_mzt_next_collision ( d );
    const bool can_replace = asking && d->dlg.mzt->can_replace;
    char name[PANEL_QD_NAME_UTF8_MAX] = "";
    if ( asking ) mzdsk_qd_name_to_utf8 ( d->dlg.mzt->name, jp, name, sizeof ( name ) );
    bool open = asking;
    const int r = mzdisk_dlg_file_exists_ex ( "qd_mzt_ask", &open, name, panel_qd_exists_note ( can_replace ),
                                              &d->dlg.mzt_apply_all, _L ( "Auto rename" ), _L ( "Replace" ),
                                              can_replace );
    if ( asking ) {
        if ( r == MZDISK_DLG_DUP_CANCEL ) {
            panel_qd_mzt_cancel ( d );
        } else if ( r != MZDISK_DLG_DUP_PENDING ) {
            const en_MZDSK_QD_ITEM act = ( r == MZDISK_DLG_DUP_SKIP )        ? MZDSK_QD_ITEM_SKIP
                                         : ( r == MZDISK_DLG_DUP_OVERWRITE ) ? MZDSK_QD_ITEM_REPLACE
                                                                             : MZDSK_QD_ITEM_RENAME;
            (void) panel_qd_mzt_choose ( d, act, d->dlg.mzt_apply_all );
        }
    } else if ( running ) {
        qd_mzt_finish ( c );
    }

    (void) mzdisk_dlg_message ( "qd_note", &d->dlg.note_open, d->dlg.note_title ? _ ( d->dlg.note_title ) : "",
                                d->dlg.note );
}


/**
 * @brief Uloží soubor jako MZF, pokud cíl není soubor žádného okna (RB7).
 * @param c      Kontext.
 * @param index  Index souboru v dokumentu.
 * @param path   Cíl (UTF-8).
 * @param target Výstup: výsledek kontroly cíle (při jiném než OK se nic nezapsalo).
 * @return Výsledek panel_qd_get_file_checked().
 */
static en_MZDSK_QD_RES qd_get_checked ( const st_QD_CTX *c, uint32_t index, const char *path, en_MZDISK_TARGET *target )
{
    *target = mzdisk_session_check_target ( c->mgr, c->s, path );
    return panel_qd_get_file_checked ( c->doc, index, *target, path );
}


/** @brief Jméno cílového souboru hromadného Get (panel_bulk_get_name_cb). */
static void qd_get_name ( void *ctx, int idx, char *out, int size )
{
    const st_QD_CTX *c = (const st_QD_CTX *) ctx;
    panel_qd_host_file_name ( &c->d->files[idx], panel_qd_charset_jp ( c->cfg->fsmz_name_charset ), out, (size_t) size );
}


/** @brief Zapíše soubor hromadného Get po kontrole cíle (panel_bulk_get_write_cb). */
static const char *qd_get_write ( void *ctx, int idx, const char *path )
{
    const st_QD_CTX *c = (const st_QD_CTX *) ctx;
    en_MZDISK_TARGET target = MZDISK_TARGET_OK;
    const en_MZDSK_QD_RES res = qd_get_checked ( c, c->d->files[idx].index, path, &target );
    if ( target != MZDISK_TARGET_OK ) return mzdisk_dlg_target_reason ( target );
    return ( res == MZDSK_QD_OK ) ? NULL : panel_qd_res_reason ( res, c->doc->lib_err );
}


/**
 * @brief Zdroj hromadného Get nad adresářem panelu.
 * @param c Kontext (musí přežít použití zdroje).
 * @return Naplněný zdroj.
 */
static st_PANEL_BULK_GET_SRC qd_get_src ( st_QD_CTX *c )
{
    return { c->d->file_count, c->d->selected, c->cfg->export_dup_mode, qd_get_name, qd_get_write, c,
             NULL, 0 /* cíl ověří qd_get_checked() */ };
}


/**
 * @brief Ukončí hromadný Get: výsledek snímku a souhrn chyb do chybového modálu session.
 *
 * Zrušený Get, který nic nezapsal, není operace a stavový řádek se nemění.
 *
 * @param c Kontext.
 */
static void qd_bulk_get_finish ( st_QD_CTX *c )
{
    char text[PANEL_BULK_GET_ERR_MAX];
    const int failed = panel_bulk_get_finish ( &c->d->bulk_get, NULL, text, (int) sizeof ( text ) );
    const st_PANEL_BULK_GET *b = &c->d->bulk_get;
    if ( !b->cancelled || b->ok_count > 0 || failed > 0 ) qd_op ( c, N_ ( "Get" ), failed == 0, false );
    if ( failed > 0 ) mzdisk_dlg_error_set_text ( c->err, N_ ( "Get failed" ), NULL, text, NULL );
}


/**
 * @brief Dotaz hromadného Get na existující soubor.
 * @param c Kontext.
 */
static void qd_bulk_get_modal ( st_QD_CTX *c )
{
    const st_PANEL_BULK_GET_SRC src = qd_get_src ( c );
    if ( panel_bulk_get_ask ( "qd_bulk_get_ask", &c->d->bulk_get, &src ) ) qd_bulk_get_finish ( c );
}


/**
 * @brief Souborové dialogy Get (export MZF) a Put (import přes dnd_import_files()).
 * @param c Kontext.
 */
static void qd_dialogs ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    st_MZDISK_CONFIG *cfg = c->cfg;
    const bool jp = panel_qd_charset_jp ( cfg->fsmz_name_charset );

    if ( mzdisk_file_dialog_display ( c->keys.get, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            const int single = panel_dir_single_selected ( &d->dir, d->selected );
            const std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
            if ( single >= 0 ) {
                en_MZDISK_TARGET target = MZDISK_TARGET_OK;
                const en_MZDSK_QD_RES res = qd_get_checked ( c, d->files[single].index, path.c_str (), &target );
                qd_op ( c, N_ ( "Get" ), res == MZDSK_QD_OK, false );
                if ( res != MZDSK_QD_OK ) {
                    char name[PANEL_QD_NAME_UTF8_MAX + 8];
                    panel_qd_host_file_name ( &d->files[single], jp, name, sizeof ( name ) );
                    qd_target_error ( c, N_ ( "Get failed" ), name, res, target );
                }
            } else {
                const st_PANEL_BULK_GET_SRC src = qd_get_src ( c );
                /* ve výběru složky vrací GetFilePathName() prázdný text (bug 2026-12-17-011) */
                if ( panel_bulk_get_start ( &d->bulk_get, &src, ImGuiFileDialog::Instance ()->GetCurrentPath ().c_str () ) )
                    qd_bulk_get_finish ( c );
            }

            const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( cfg->last_get_dir, sizeof ( cfg->last_get_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    if ( mzdisk_file_dialog_display ( c->keys.put, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            auto selection = mzdisk_file_dialog_selection ();
            std::vector<st_DND_IMPORT_ITEM> items;
            for ( auto &s : selection ) {
                st_DND_IMPORT_ITEM it;
                memset ( &it, 0, sizeof ( it ) );
                it.kind = DND_IMPORT_MZF;
                snprintf ( it.path, sizeof ( it.path ), "%s", s.second.c_str () );
                items.push_back ( it );
            }
            if ( !items.empty () ) {
                char err[256];
                /* kolize jmen: dotaz Skip / Auto rename / Replace / Cancel kreslí rám session */
                if ( dnd_import_files ( c->owner_session_id, items.data (), (int) items.size (), MZDSK_EXPORT_DUP_ASK,
                                        err, sizeof ( err ) ) != MZDSK_RES_OK ) {
                    fprintf ( stderr, "QD Put: %s\n", err );
                }
            }
            const std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( cfg->last_put_dir, sizeof ( cfg->last_put_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }
}


/**
 * @brief Nakreslí souborový dialog s jedním souborem a po volbě ho zavře.
 * @param c    Kontext.
 * @param key  Klíč dialogu.
 * @param path Výstup: zvolená cesta (UTF-8); beze změny, když nic nevybral.
 * @param dir  Zapamatovaná složka v konfiguraci (last_put_dir nebo last_get_dir).
 * @param size Velikost @p dir.
 * @return true = uživatel v tomto snímku vybral soubor.
 */
static bool qd_pick_file ( st_QD_CTX *c, const char *key, std::string *path, char *dir, size_t size )
{
    if ( !mzdisk_file_dialog_display ( key, NULL ) ) return false;
    const bool ok = ImGuiFileDialog::Instance ()->IsOk ();
    if ( ok ) {
        *path = ImGuiFileDialog::Instance ()->GetFilePathName ();
        const std::string folder = ImGuiFileDialog::Instance ()->GetCurrentPath ();
        snprintf ( dir, size, "%s", folder.c_str () );
        mzdisk_config_save ( c->cfg );
    }
    ImGuiFileDialog::Instance ()->Close ();
    return ok;
}


/**
 * @brief Souborové dialogy nabídky More: Replace, Put raw data, Import MZT a Export MZT.
 *
 * Replace, Put raw data a Import MZT po výběru souboru jen otevřou
 * potvrzení, formulář nebo import (dokument se tu nemění); Export MZT
 * zapisuje hned, cíl se kontroluje těsně před zápisem (RB7).
 *
 * @param c Kontext.
 */
static void qd_more_dialogs ( st_QD_CTX *c )
{
    st_PANEL_QD_DATA *d = c->d;
    st_MZDISK_CONFIG *cfg = c->cfg;
    std::string path;

    if ( qd_pick_file ( c, c->keys.replace, &path, cfg->last_put_dir, sizeof ( cfg->last_put_dir ) ) ) {
        const en_MZDSK_QD_RES res = panel_qd_replace_prepare ( d, path.c_str () );
        if ( res != MZDSK_QD_OK ) {
            qd_op ( c, N_ ( "Replace" ), false, false );
            qd_error ( c, N_ ( "Replace failed" ), path.c_str (), res );
        }
    }

    if ( qd_pick_file ( c, c->keys.raw, &path, cfg->last_put_dir, sizeof ( cfg->last_put_dir ) )
         && !panel_qd_raw_open ( d, path.c_str () ) ) {
        qd_op ( c, N_ ( "Put raw data" ), false, false );
        qd_error ( c, N_ ( "Put failed" ), path.c_str (), MZDSK_QD_ERR_IO );
    }

    if ( qd_pick_file ( c, c->keys.mzt_in, &path, cfg->last_put_dir, sizeof ( cfg->last_put_dir ) ) ) {
        d->dlg.mzt_apply_all = false;
        const en_MZDSK_QD_RES res = panel_qd_mzt_begin ( d, c->doc, path.c_str () );
        if ( res != MZDSK_QD_OK ) {
            qd_op ( c, N_ ( "Import MZT" ), false, false );
            qd_error ( c, N_ ( "Import MZT failed" ), path.c_str (), res );
        }
    }

    if ( qd_pick_file ( c, c->keys.mzt_out, &path, cfg->last_get_dir, sizeof ( cfg->last_get_dir ) ) ) {
        uint32_t lost_extra = 0;
        const en_MZDISK_TARGET target = mzdisk_session_check_target ( c->mgr, c->s, path.c_str () );
        const en_MZDSK_QD_RES res = panel_qd_export_mzt ( d, c->doc, target, path.c_str (), NULL, &lost_extra );
        qd_op ( c, N_ ( "Export MZT" ), res == MZDSK_QD_OK, false );
        if ( res == MZDSK_QD_OK ) panel_qd_note_export ( d, lost_extra );
        else qd_target_error ( c, N_ ( "Export MZT failed" ), path.c_str (), res, target );
    }
}


extern "C" st_PANEL_QD_FRAME panel_qd_render ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc,
                                               const st_PANEL_QD_INFO_DATA *info, st_MZDISK_CONFIG *cfg,
                                               const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s,
                                               uint64_t owner_session_id, bool busy, st_MZDISK_ERROR_DIALOG *err )
{
    st_QD_CTX c;
    memset ( &c, 0, sizeof ( c ) );
    c.frame.show_tab = -1;
    c.frame.op_done = -1;
    c.frame.op_total = -1;
    if ( !d || !doc || !cfg ) {
        ImGui::TextDisabled ( "%s", _ ( "No Quick Disk data." ) );
        return c.frame;
    }
    /* dokument se změnil mimo panel (Put, Reload, uložení jako jiný formát): model znovu naplnit */
    if ( !d->is_loaded || d->revision != doc->revision ) panel_qd_load ( d, doc );

    c.d = d;
    c.doc = doc;
    c.cfg = cfg;
    c.err = err;
    c.mgr = mgr;
    c.s = s;
    c.owner_session_id = owner_session_id;
    c.busy = busy;
    const unsigned long long id = (unsigned long long) owner_session_id;
    snprintf ( c.keys.get, sizeof ( c.keys.get ), "QdGetDlg-%llu", id );
    snprintf ( c.keys.put, sizeof ( c.keys.put ), "QdPutDlg-%llu", id );
    snprintf ( c.keys.replace, sizeof ( c.keys.replace ), "QdReplaceDlg-%llu", id );
    snprintf ( c.keys.raw, sizeof ( c.keys.raw ), "QdRawDlg-%llu", id );
    snprintf ( c.keys.mzt_in, sizeof ( c.keys.mzt_in ), "QdMztInDlg-%llu", id );
    snprintf ( c.keys.mzt_out, sizeof ( c.keys.mzt_out ), "QdMztOutDlg-%llu", id );

    qd_directory ( &c, info );
    qd_popups ( &c );
    qd_order_modal ( &c );
    qd_replace_modal ( &c );
    qd_raw_modal ( &c );
    qd_mzt_modals ( &c );
    qd_bulk_get_modal ( &c );
    qd_dialogs ( &c );
    qd_more_dialogs ( &c );
    return c.frame;
}
