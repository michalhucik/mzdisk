/**
 * @file panel_fsmz_imgui.cpp
 * @brief ImGui rendering FSMZ directory listingu, souborových operací a Maintenance tabu.
 *
 * Adresář podle sdíleného vzoru (panel_dir_imgui.h, koncept d3-states A):
 * lišta Get MZF / Put MZF | Delete / Rename | Attributes..., vpravo
 * kódování jmen (Encoding), filtr a přepínač detailu; tabulka ui_tool_table
 * se zaškrtávátky, ikonou zámku a jmény i v glyfech CG-ROM; souhrn s počtem
 * volných položek; detail s poli hlavičky Type, Start, Exec a zámkem, které
 * se zapíší hned; modál Attributes s jediným řádkem Locked.
 *
 * Maintenance (karty sdíleného vzoru panel_maint_imgui.h, koncept d3-maint-v2;
 * výsledek v kartě a ve stavovém řádku, modál výsledku není - K06):
 * - Repair: přepočet DINFO bitmapy z adresáře a bootstrapu
 * - Defrag: potvrzení; běh je úloha session (mzdisk_session_start_defrag()), karta ukazuje její log a výsledek
 * - Format (File Area): vyčistí adresář a bitmapu, zachová bootstrap
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_places_imgui.h"
#include "file_dialogs_imgui.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

extern "C" {
#include "panels/panel_fsmz.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzglyphs/mzglyphs.h"
#include "libs/mz_vcode/mz_vcode.h"
#include "config.h"
#include "fs_utf8.h"
#include "dragdrop.h"
#include "i18n.h"
}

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
#include "panels/panel_maint_imgui.h"


/** @brief Popisky pro combo výběr kódování Sharp MZ ASCII jmen. */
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
 * @brief Konvertuje raw Sharp MZ ASCII jméno do zobrazitelného řetězce.
 *
 * Podle zvoleného režimu konvertuje bajty z Sharp MZ ASCII
 * do ASCII, UTF-8 nebo CG-ROM glyfů (mzglyphs font).
 *
 * @param mz_src Zdrojové bajty v Sharp MZ ASCII.
 * @param mz_len Počet platných bajtů.
 * @param dst Výstupní buffer (null-terminated).
 * @param dst_size Velikost výstupního bufferu.
 * @param charset Režim konverze (en_MZDSK_NAME_CHARSET).
 */
static void convert_mzname_display ( const uint8_t *mz_src, int mz_len,
                                      char *dst, int dst_size, int charset )
{
    if ( mz_len == 0 || dst_size < 2 ) {
        dst[0] = '\0';
        return;
    }

    int pos = 0;

    switch ( charset ) {
        case MZDSK_NAME_CHARSET_EU_UTF8:
        case MZDSK_NAME_CHARSET_JP_UTF8: {
            sharpmz_charset_t cs = ( charset == MZDSK_NAME_CHARSET_EU_UTF8 )
                                   ? SHARPMZ_CHARSET_EU : SHARPMZ_CHARSET_JP;
            sharpmz_str_to_utf8 ( mz_src, (size_t) mz_len, dst, (size_t) dst_size, cs );
            return;
        }
        case MZDSK_NAME_CHARSET_EU_ASCII:
        case MZDSK_NAME_CHARSET_JP_ASCII:
            for ( int i = 0; i < mz_len && pos < dst_size - 1; i++ ) {
                dst[pos++] = (char) ( ( charset == MZDSK_NAME_CHARSET_JP_ASCII )
                                      ? sharpmz_jp_cnv_from ( mz_src[i] )
                                      : sharpmz_cnv_from ( mz_src[i] ) );
            }
            break;
        case MZDSK_NAME_CHARSET_EU_CG1:
        case MZDSK_NAME_CHARSET_EU_CG2:
        case MZDSK_NAME_CHARSET_JP_CG1:
        case MZDSK_NAME_CHARSET_JP_CG2: {
            en_MZ_VCODE_CHARSET vvar = ( charset <= MZDSK_NAME_CHARSET_EU_CG2 )
                                       ? MZ_VCODE_EU : MZ_VCODE_JP;
            en_MZGLYPHS_CHARSET gset;
            if ( charset == MZDSK_NAME_CHARSET_EU_CG1 )      gset = MZGLYPHS_EU1;
            else if ( charset == MZDSK_NAME_CHARSET_EU_CG2 ) gset = MZGLYPHS_EU2;
            else if ( charset == MZDSK_NAME_CHARSET_JP_CG1 ) gset = MZGLYPHS_JP1;
            else                                              gset = MZGLYPHS_JP2;

            for ( int i = 0; i < mz_len && pos < dst_size - 5; i++ ) {
                uint8_t vcode = mz_vcode_from_ascii_dump ( mz_src[i], vvar );
                char gbuf[8];
                mzglyphs_to_utf8_buf ( vcode, gset, gbuf );
                int glen = (int) strlen ( gbuf );
                if ( pos + glen < dst_size - 1 ) {
                    memcpy ( dst + pos, gbuf, glen );
                    pos += glen;
                }
            }
            break;
        }
        default:
            break;
    }
    dst[pos] = '\0';
}

/**
 * @brief Nakreslí CG-ROM glyfy (PUA mzglyphs) od zadané pozice, každý vystředěný v buňce šířky znaku "W".
 *
 * Šířka buňky z neproporcionálního písma dává stejný rastr jako hexdump
 * panel; glyf sám může mít jinou šířku, proto se v buňce vystředí.
 *
 * @param dl    Seznam kreslení.
 * @param pos   Levý horní roh prvního glyfu.
 * @param text  UTF-8 řetězec s PUA glyfy (convert_mzname_display() v CG režimu).
 * @param color Barva glyfů.
 * @return Šířka nakresleného řetězce v px.
 * @pre Neproporcionální písmo je nastavené (UiMonoFontScope).
 */
static float draw_cg_glyphs ( ImDrawList *dl, ImVec2 pos, const char *text, ImU32 color )
{
    const float char_w = ImGui::CalcTextSize ( "W" ).x;
    float x = pos.x;
    const char *p = text;
    while ( *p ) {
        /* délka jednoho znaku UTF-8 */
        int clen = 1;
        if ( ( *p & 0xF0 ) == 0xF0 ) clen = 4;
        else if ( ( *p & 0xE0 ) == 0xE0 ) clen = 3;
        else if ( ( *p & 0xC0 ) == 0xC0 ) clen = 2;
        char buf[8];
        int k = 0;
        while ( k < clen && p[k] ) {
            buf[k] = p[k];
            k++;
        }
        buf[k] = '\0';
        const ImVec2 tsz = ImGui::CalcTextSize ( buf );
        dl->AddText ( ImVec2 ( x + ( char_w - tsz.x ) * 0.5f, pos.y ), color, buf );
        x += char_w;
        p += k;
    }
    return x - pos.x;
}


/**
 * @brief Vrátí délku platných bajtů v Sharp MZ jméně.
 *
 * @param mz_fname Pole bajtů Sharp MZ ASCII (FSMZ_FNAME_LENGTH).
 * @return Počet bajtů před terminátorem (0x0d) nebo < 0x20.
 */
static int mz_fname_valid_len ( const uint8_t *mz_fname )
{
    int len = 0;
    while ( len < FSMZ_FNAME_LENGTH && mz_fname[len] != FSMZ_FNAME_TERMINATOR && mz_fname[len] >= 0x20 ) len++;
    return len;
}


/**
 * @brief Zobrazitelné jméno souboru podle režimu kódování (text, nebo PUA glyfy v CG režimu).
 *
 * @param f        Položka adresáře.
 * @param charset  Režim kódování (en_MZDSK_NAME_CHARSET).
 * @param out      Výstupní buffer.
 * @param out_size Velikost bufferu (doporučeno 64 a víc, glyf má až 4 bajty).
 */
static void fsmz_display_name ( const st_PANEL_FSMZ_FILE *f, int charset, char *out, int out_size )
{
    convert_mzname_display ( f->mz_fname, mz_fname_valid_len ( f->mz_fname ), out, out_size, charset );
}


/** @brief Šířka pole filtru FSMZ, když je v liště místa dost (logické px, koncept d3-states A). */
#define FSMZ_FILTER_W 160.0f

/** @brief Počet sloupců tabulky adresáře (zaškrtávátko, #, Type, zámek, Name, Size, Start, Exec, Block). */
#define FSMZ_DIR_COLUMNS 9

/** @brief Index sloupce zámku (bez titulku). */
#define FSMZ_COL_LOCK 3

/** @brief Index sloupce Name (roztahuje se). */
#define FSMZ_COL_NAME 4


/**
 * @brief Klíče souborových dialogů IGFD jedné session.
 *
 * IGFD je singleton; klíč s id session drží dialog v okně, které ho otevřelo
 * (dvě okna s FSMZ si dialogy nepřeberou). Platí po dobu jednoho volání
 * panel_fsmz_render().
 */
typedef struct st_FSMZ_DLG_KEYS {
    char get[48];       /**< Get MZF (export), "FsmzGetDlg-<id>". */
    char put[48];       /**< Put MZF (import), "FsmzPutDlg-<id>". */
} st_FSMZ_DLG_KEYS;


/**
 * @brief Naplní klíče souborových dialogů pro session.
 *
 * @param k                Výstupní klíče.
 * @param owner_session_id Id session, která panel vlastní (0 = "...-0").
 */
static void fsmz_dlg_keys_init ( st_FSMZ_DLG_KEYS *k, uint64_t owner_session_id )
{
    const unsigned long long id = (unsigned long long) owner_session_id;
    snprintf ( k->get, sizeof ( k->get ), "FsmzGetDlg-%llu", id );
    snprintf ( k->put, sizeof ( k->put ), "FsmzPutDlg-%llu", id );
}


/**
 * @brief Znovu načte adresář z disku a hned přepočte viditelnost řádků.
 *
 * panel_fsmz_load() zachová filtr a stav dialogů, výběr vynuluje.
 * Okamžitý panel_fsmz_dir_update() drží invariant "vybrané jsou zobrazené"
 * a platné `dir.visible[]` už ve zbytku tohoto snímku.
 *
 * @param data    Datový model.
 * @param disc    Otevřený disk.
 * @param charset Režim kódování jmen (filtr).
 */
static void fsmz_reload ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, int charset )
{
    panel_fsmz_load ( data, disc );
    panel_fsmz_dir_update ( data, charset );
}


/**
 * @brief Počet vybraných zobrazených souborů.
 *
 * @param data Datový model.
 * @return Počet zobrazených souborů s selected[i] == true.
 */
static int count_selected ( const st_PANEL_FSMZ_DATA *data )
{
    return panel_dir_count_selected ( &data->dir, data->selected );
}


/** @brief Počet akcí lišty FSMZ. */
#define FSMZ_ACT_COUNT 5

/** @brief Akce lišty FSMZ v pořadí zobrazení (en_PANEL_DIR_ACT; bez raw Get/Put). */
static const int FSMZ_ACTS[FSMZ_ACT_COUNT] = {
    PANEL_DIR_ACT_GET_MZF, PANEL_DIR_ACT_PUT_MZF, PANEL_DIR_ACT_DELETE, PANEL_DIR_ACT_RENAME, PANEL_DIR_ACT_ATTRS
};

/** @brief Popisky akcí (msgid; index en_PANEL_DIR_ACT). */
static const char *const FSMZ_ACT_LABELS[PANEL_DIR_ACT_COUNT] = {
    N_ ( "Get" ), N_ ( "Put" ), N_ ( "Get MZF" ), N_ ( "Put MZF" ),
    N_ ( "Delete" ), N_ ( "Rename" ), N_ ( "Attributes..." )
};

/** @brief Ikony akcí (Lucide; index en_PANEL_DIR_ACT). */
static const char *const FSMZ_ACT_ICONS[PANEL_DIR_ACT_COUNT] = {
    ICON_LC_DOWNLOAD, ICON_LC_UPLOAD, ICON_LC_FILE_OUTPUT, ICON_LC_FILE_INPUT,
    ICON_LC_TRASH_2, ICON_LC_PENCIL, ICON_LC_TAG
};

/** @brief Náhradní text ikony, když písmo ikon chybí (index en_PANEL_DIR_ACT). */
static const char *const FSMZ_ACT_FALLBACK[PANEL_DIR_ACT_COUNT] = {
    "G", "P", "GM", "PM", "D", "R", "A"
};

/** @brief Bubliny akcí (msgid; NULL = bez bubliny, zkrácené tlačítko ukáže aspoň popisek). */
static const char *const FSMZ_ACT_TIPS[PANEL_DIR_ACT_COUNT] = {
    NULL, NULL, N_ ( "Export selected files as MZF" ), N_ ( "Import MZF files" ), NULL, NULL, NULL
};


/**
 * @brief Otevře souborový dialog Get MZF nad výběrem.
 *
 * Jeden vybraný soubor: výběr cílového souboru "<jméno>.mzf"; víc souborů:
 * výběr cílového adresáře.
 *
 * @param data Datový model (výběr).
 * @param cfg  Konfigurace (last_get_dir).
 * @param keys Klíče IGFD session.
 */
static void fsmz_open_get ( st_PANEL_FSMZ_DATA *data, st_MZDISK_CONFIG *cfg, const st_FSMZ_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );

    const int single = panel_dir_single_selected ( &data->dir, data->selected );
    if ( single >= 0 ) {
        config.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
        char default_name[32];
        snprintf ( default_name, sizeof ( default_name ), "%s.mzf", data->files[single].name );
        mzdisk_fs_safe_name ( default_name, sizeof ( default_name ) );
        config.fileName = default_name;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get, _ ( "Export to MZF" ), ".mzf", config );
    } else {
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get, _ ( "Export to directory" ), nullptr, config );
    }
}


/**
 * @brief Otevře souborový dialog Put MZF (import, výběr více souborů).
 *
 * @param cfg  Konfigurace (last_put_dir).
 * @param keys Klíče IGFD session.
 */
static void fsmz_open_put ( st_MZDISK_CONFIG *cfg, const st_FSMZ_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 0;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put, _ ( "Import MZF File" ), ".mzf", config );
}


/**
 * @brief Spustí akci adresáře (lišta, kontextové menu, dvojklik, prázdný stav, klávesy).
 *
 * Akci, kterou panel_dir_action_enabled() při současném výběru nepovolí,
 * ignoruje (zaneprázdnění řeší volající).
 *
 * @param act  Akce en_PANEL_DIR_ACT (jen akce z FSMZ_ACTS).
 * @param data Datový model.
 * @param cfg  Konfigurace.
 * @param keys Klíče IGFD session.
 * @post Otevřený dialog nebo modál akce; disk se tu nemění.
 */
static void fsmz_run_action ( int act, st_PANEL_FSMZ_DATA *data, st_MZDISK_CONFIG *cfg, const st_FSMZ_DLG_KEYS *keys )
{
    if ( !panel_dir_action_enabled ( act, count_selected ( data ), false ) ) return;
    switch ( act ) {
        case PANEL_DIR_ACT_GET_MZF:
            fsmz_open_get ( data, cfg, keys );
            break;
        case PANEL_DIR_ACT_PUT_MZF:
            fsmz_open_put ( cfg, keys );
            break;
        case PANEL_DIR_ACT_DELETE:
            data->dlg.pending_delete = true;
            break;
        case PANEL_DIR_ACT_RENAME: {
            const int i = panel_dir_single_selected ( &data->dir, data->selected );
            if ( i < 0 ) break;
            data->dlg.rename_index = i;
            snprintf ( data->dlg.rename_buf, sizeof ( data->dlg.rename_buf ), "%s", data->files[i].name );
            data->dlg.pending_rename = true;
            break;
        }
        case PANEL_DIR_ACT_ATTRS:
            data->dlg.attr_locked = PANEL_DIR_TRI_KEEP;
            data->dlg.attr_open = true;
            break;
        default:
            break;
    }
}


/**
 * @brief Spočítá šířky pevných sloupců tabulky z obsahu a titulků.
 *
 * Sloupce mají ImGuiTableColumnFlags_WidthFixed s touto šířkou; Name
 * dostane zbytek. Šířka se počítá ze všech souborů, ne jen ze zobrazených,
 * takže se při psaní do filtru nemění. Titulek se měří verzálkami písmem
 * UI_FONT_SMALL, údaje neproporcionálním písmem.
 *
 * @param data  Datový model.
 * @param col_w Výstup: šířky sloupců v px (index sloupce; Name = 0).
 * @return Součet šířek pevných sloupců včetně vnitřního odsazení buněk (px).
 * @pre Uvnitř snímku ImGui.
 */
static float fsmz_column_widths ( const st_PANEL_FSMZ_DATA *data, float col_w[FSMZ_DIR_COLUMNS] )
{
    const char *titles[FSMZ_DIR_COLUMNS] = { "", "#", _ ( "Type" ), "", _ ( "Name" ), _ ( "Size" ), _ ( "Start" ),
                                             _ ( "Exec" ), _ ( "Block" ) };
    float content[FSMZ_DIR_COLUMNS] = { 0 };
    {
        UiMonoFontScope mono;
        for ( int i = 0; i < data->file_count; i++ ) {
            const st_PANEL_FSMZ_FILE *f = &data->files[i];
            char buf[24];
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->index );
            content[1] = ImMax ( content[1], ImGui::CalcTextSize ( buf ).x );
            content[2] = ImMax ( content[2], ImGui::CalcTextSize ( panel_fsmz_type_str ( f->ftype ) ).x );
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->size );
            content[5] = ImMax ( content[5], ImGui::CalcTextSize ( buf ).x );
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->block );
            content[8] = ImMax ( content[8], ImGui::CalcTextSize ( buf ).x );
        }
        content[6] = ImGui::CalcTextSize ( "FFFFh" ).x;
        content[7] = content[6];
    }

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float total = 0.0f;
    const float pad2 = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    for ( int c = 0; c < FSMZ_DIR_COLUMNS; c++ ) {
        char up[64];
        ui_text_upper ( up, (int) sizeof ( up ), titles[c] );
        col_w[c] = ceilf ( ImMax ( ImGui::CalcTextSize ( up ).x, content[c] ) );
        if ( c == 0 ) col_w[c] = ui_px ( UI_CHECKBOX_SIZE );
        if ( c == FSMZ_COL_LOCK ) col_w[c] = ui_px ( UI_ICON_SIZE );
        if ( c == FSMZ_COL_NAME ) {
            col_w[c] = 0.0f; /* Name: stretch */
            continue;
        }
        total += col_w[c] + pad2;
    }
    ImGui::PopFont ();
    return total;
}


/**
 * @brief Plocha pasivní buňky tabulky přes celou šířku buňky a výšku řádku (jako ui_tool_cell_static()).
 *
 * Buňka není položkou s chováním tlačítka, takže klik projde na položku
 * řádku (Selectable přes celý řádek).
 *
 * @param bb Výstup: plocha buňky v souřadnicích obrazovky.
 * @return true = buňka je vidět a má se kreslit.
 * @pre Uvnitř buňky otevřené tabulky nástroje.
 */
static bool fsmz_cell_rect ( ImRect *bb )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return false;
    const float h = ui_px ( UI_TOOL_ROW_H );
    const float w = ImGui::GetContentRegionAvail ().x;
    const ImVec2 pos = window->DC.CursorPos;
    *bb = ImRect ( pos, ImVec2 ( pos.x + ( w > 1.0f ? w : 1.0f ), pos.y + h ) );
    ImGui::ItemSize ( bb->GetSize () );
    return ImGui::ItemAdd ( *bb, 0 );
}


/**
 * @brief Buňka jména: v CG režimu glyfy CG-ROM po jednom (oříznuté hranou buňky), jinak mono text.
 *
 * @param display Zobrazitelné jméno (fsmz_display_name()).
 * @param cg      true = CG režim (PUA glyfy).
 * @pre Uvnitř buňky otevřené tabulky nástroje.
 */
static void fsmz_name_cell ( const char *display, bool cg )
{
    if ( !cg ) {
        ui_tool_cell_static ( display, UI_COL_TEXT, true, false );
        return;
    }
    ImRect bb;
    if ( !fsmz_cell_rect ( &bb ) ) return;
    UiMonoFontScope mono;
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const float y = floorf ( bb.Min.y + ( bb.GetHeight () - ImGui::GetFontSize () ) * 0.5f );
    dl->PushClipRect ( bb.Min, bb.Max, true );
    (void) draw_cg_glyphs ( dl, ImVec2 ( bb.Min.x, y ), display, ui_col ( UI_COL_TEXT ) );
    dl->PopClipRect ();
}


extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    uint8_t raw[FSMZ_FNAME_LENGTH];
    memset ( raw, 0, sizeof ( raw ) );
    for ( int i = 0; mz_name && i < FSMZ_FNAME_LENGTH && mz_name[i]; i++ ) raw[i] = (uint8_t) mz_name[i];
    char display[256];
    convert_mzname_display ( raw, mz_fname_valid_len ( raw ), display, (int) sizeof ( display ), charset );
    fsmz_name_cell ( display, charset >= MZDSK_NAME_CHARSET_EU_CG1 );
}


/**
 * @brief Buňka zámku: ikona lock jantarově u zamčeného souboru, jinak prázdná.
 *
 * Bez písma ikon se kreslí "L" stejnou barvou.
 *
 * @param locked true = soubor je zamčený.
 * @pre Uvnitř buňky otevřené tabulky nástroje.
 */
static void fsmz_lock_cell ( bool locked )
{
    ImRect bb;
    if ( !fsmz_cell_rect ( &bb ) || !locked ) return;
    const float is = ui_px ( UI_ICON_SIZE );
    const ImVec2 p ( floorf ( bb.Min.x + ( bb.GetWidth () - is ) * 0.5f ),
                     floorf ( bb.Min.y + ( bb.GetHeight () - is ) * 0.5f ) );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    if ( !ui_draw_icon ( dl, p, is, ICON_LC_LOCK, ui_col ( UI_COL_AMBER ) ) ) {
        const float y = floorf ( bb.Min.y + ( bb.GetHeight () - ImGui::GetFontSize () ) * 0.5f );
        dl->AddText ( ImVec2 ( bb.Min.x, y ), ui_col ( UI_COL_AMBER ), "L" );
    }
}


/**
 * @brief Položky kontextového menu řádku: tytéž akce a povolení jako lišta.
 *
 * @param data Datový model.
 * @param cfg  Konfigurace.
 * @param keys Klíče IGFD session.
 * @pre Uvnitř otevřeného popupu; volá se jen mimo zaneprázdnění.
 */
static void render_row_menu ( st_PANEL_FSMZ_DATA *data, st_MZDISK_CONFIG *cfg, const st_FSMZ_DLG_KEYS *keys )
{
    const int sel = count_selected ( data );
    for ( int k = 0; k < FSMZ_ACT_COUNT; k++ ) {
        const int a = FSMZ_ACTS[k];
        if ( a == PANEL_DIR_ACT_DELETE || a == PANEL_DIR_ACT_ATTRS ) ImGui::Separator ();
        if ( ImGui::MenuItem ( _L ( FSMZ_ACT_LABELS[a] ), NULL, false, panel_dir_action_enabled ( a, sel, false ) ) ) {
            fsmz_run_action ( a, data, cfg, keys );
        }
    }
}


/**
 * @brief Lišta adresáře: akce vlevo, Encoding, filtr a přepínač detailu vpravo.
 *
 * Když se lišta nevejde, zkracuje na ikonu (s povinnou bublinou) v pořadí
 * Attributes..., Rename, Put MZF, Get MZF a pak zúží filtr
 * (panel_dir_toolbar_fit()). Když se nevejde ani filtr UI_FILTER_MIN_W,
 * skryje popisek "Encoding" (přejde do bubliny comba) a filtr zúží nejvýš
 * na PANEL_DIR_FILTER_FLOOR_W; když lišta přetéká i tak, zkrátí na ikonu
 * i Delete (poslední stupeň K07, přepínač detailu se neořízne). Změna
 * kódování se hned uloží do konfigurace. Přepínač detailu v širokém okně mění
 * `cfg->dir_detail_visible` (a ukládá), v úzkém jen `dir.detail_narrow_on`.
 *
 * @param data   Datový model.
 * @param cfg    Konfigurace.
 * @param keys   Klíče IGFD session.
 * @param busy   true = akce zakázané (filtr, Encoding a přepínač fungují).
 * @param narrow true = okno je pro detail příliš úzké.
 * @param shown  Vstup/výstup: zda je detail zobrazený.
 * @post Po změně filtru nebo kódování je viditelnost řádků přepočtená.
 * @post Kurzor stojí PANEL_TOOLBAR_BODY_GAP (16 px) pod spodní hranou lišty (rozhodnutí D6).
 */
static void render_dir_toolbar ( st_PANEL_FSMZ_DATA *data, st_MZDISK_CONFIG *cfg, const st_FSMZ_DLG_KEYS *keys,
                                 bool busy, bool narrow, bool *shown )
{
    const int sel = count_selected ( data );
    const float gap = ui_px ( UI_ROW_GAP );
    const float side = ui_px ( UI_CONTROL_H );

    /* levá skupina s plnými popisky: 5 tlačítek a 2 oddělovače, mezi prvky UI_ROW_GAP */
    float full_w[PANEL_DIR_ACT_COUNT] = { 0 };
    float left_full = 2.0f * ui_border_px () + (float) ( FSMZ_ACT_COUNT + 2 - 1 ) * gap;
    for ( int k = 0; k < FSMZ_ACT_COUNT; k++ ) {
        const int a = FSMZ_ACTS[k];
        full_w[a] = ui_button_icon_fit_width ( _L ( FSMZ_ACT_LABELS[a] ), FSMZ_ACT_ICONS[a] );
        left_full += full_w[a];
    }
    /* pořadí zkracování K01: akce FS (Attributes...), Rename, Put MZF, Get MZF;
       poslední stupeň (K07, jen když se nevejde ani nejužší filtr): Delete */
    static const int order[5] = { PANEL_DIR_ACT_ATTRS, PANEL_DIR_ACT_RENAME, PANEL_DIR_ACT_PUT_MZF,
                                   PANEL_DIR_ACT_GET_MZF, PANEL_DIR_ACT_DELETE };
    float saving[5];
    for ( int k = 0; k < 5; k++ ) saving[k] = full_w[order[k]] - side;

    /* pravá skupina bez filtru: mezera skupin, "Encoding", combo, mezera před filtrem, mezera a přepínač */
    const int n_enc = (int) IM_ARRAYSIZE ( s_name_charset_labels );
    const float combo_w = ui_combo_fit_width ( s_name_charset_labels, n_enc );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float label_w = ceilf ( ImGui::CalcTextSize ( _ ( "Encoding" ) ).x );
    ImGui::PopFont ();
    const float right_fixed = ui_px ( UI_TOOLBAR_GROUP_GAP ) + label_w + gap + combo_w + gap + gap + side;
    const st_PANEL_DIR_TOOLBAR_FIT fit = panel_dir_toolbar_fit ( ImGui::GetContentRegionAvail ().x, left_full,
                                                                 saving, 5, 1, right_fixed, ui_px ( FSMZ_FILTER_W ),
                                                                 ui_px ( UI_FILTER_MIN_W ), label_w + gap,
                                                                 ui_px ( PANEL_DIR_FILTER_FLOOR_W ) );
    bool icon_only[PANEL_DIR_ACT_COUNT] = { false };
    for ( int k = 0; k < fit.icon_only_count && k < 5; k++ ) icon_only[order[k]] = true;

    bool changed = false;
    ui_toolbar_begin ( "fsmz_dir_tb" );
    for ( int k = 0; k < FSMZ_ACT_COUNT; k++ ) {
        const int a = FSMZ_ACTS[k];
        if ( a == PANEL_DIR_ACT_DELETE || a == PANEL_DIR_ACT_ATTRS ) ui_toolbar_separator ();
        const bool enabled = panel_dir_action_enabled ( a, sel, busy );
        const char *tip = FSMZ_ACT_TIPS[a] ? _ ( FSMZ_ACT_TIPS[a] ) : NULL;
        bool pressed;
        if ( icon_only[a] ) {
            /* zkrácené tlačítko: popisek je první věta povinné bubliny */
            char t[256];
            snprintf ( t, sizeof ( t ), "%s%s%s", _ ( FSMZ_ACT_LABELS[a] ), tip ? "\n" : "", tip ? tip : "" );
            pressed = ui_toolbar_icon_button ( FSMZ_ACT_LABELS[a], FSMZ_ACT_ICONS[a], FSMZ_ACT_FALLBACK[a], enabled, t );
        } else {
            pressed = ui_toolbar_button ( _L ( FSMZ_ACT_LABELS[a] ), FSMZ_ACT_ICONS[a], enabled, tip );
        }
        if ( pressed && enabled ) fsmz_run_action ( a, data, cfg, keys );
    }

    ui_toolbar_right ();
    /* úzké okno: popisek "Encoding" se skryje a přejde do bubliny comba */
    if ( !fit.hide_label ) ui_toolbar_text ( _ ( "Encoding" ) );
    ui_toolbar_item ();
    ImGui::SetNextItemWidth ( combo_w );
    /* názvy kódování jsou technické a nepřekládají se */
    if ( ui_combo ( "##fsmz_name_charset", &cfg->fsmz_name_charset, s_name_charset_labels, n_enc ) ) {
        mzdisk_config_save ( cfg );
        changed = true;
    }
    if ( fit.hide_label ) ui_tooltip ( _ ( "Encoding" ) );
    if ( ui_filter_field ( "fsmz_filter", data->dir.filter, (int) sizeof ( data->dir.filter ), _ ( "Filter" ),
                           (size_t) data->dir.visible_count, (size_t) data->file_count,
                           fit.filter_w / ui_scale_get () ) ) {
        changed = true;
    }
    bool on = *shown;
    if ( ui_toolbar_icon_toggle ( "fsmz_detail", ICON_LC_PANEL_RIGHT, "D", &on, _ ( "Details" ) ) ) {
        if ( narrow ) {
            /* úzké okno: zapnutí jen dočasně, neukládá se */
            data->dir.detail_narrow_on = on;
        } else {
            cfg->dir_detail_visible = on;
            mzdisk_config_save ( cfg );
        }
        *shown = on;
    }
    ui_toolbar_end ();
    /* mezera 16 px pod lištou jako u ostatních panelů (rozhodnutí D6); pruh zaneprázdnění následuje pod ní */
    ui_gap ( PANEL_TOOLBAR_BODY_GAP );

    if ( changed ) panel_fsmz_dir_update ( data, cfg->fsmz_name_charset );
}


/**
 * @brief Nastaví chybový modál panelu: "<jméno>: <důvod>".
 *
 * @param data   Datový model.
 * @param name   Jméno souboru (ASCII z `files[].name`).
 * @param reason Přeložený důvod.
 */
static void fsmz_set_error ( st_PANEL_FSMZ_DATA *data, const char *name, const char *reason )
{
    data->has_error = true;
    snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s: %s", name, reason );
}


/**
 * @brief Nápověda názvu typu vedle pole Type na stejném řádku (d3-states.spec.md A: "OBJ" vpravo od pole).
 *
 * Text UI_FONT_SMALL vedlejší barvou, od pole UI_ROW_GAP, svisle na střed
 * pole. Kreslí se jako položka ImGui, takže v BeginDisabled zešedne spolu
 * s polem; výšku řádku formuláře nemění (je nižší než pole).
 *
 * @param text Název typu (panel_fsmz_type_str()); NULL nebo prázdný = nic.
 * @pre Hned po poli Type (poslední položka ImGui je textové pole).
 */
static void fsmz_type_hint_beside ( const char *text )
{
    if ( !text || !*text ) return;
    const ImVec2 fmin = ImGui::GetItemRectMin ();
    const ImVec2 fmax = ImGui::GetItemRectMax ();
    ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float th = ImGui::GetTextLineHeight ();
    /* text na stejném řádku jako rámované pole posune ImGui o odsazení účaří řádku: odečíst */
    const float base = ImGui::GetCurrentWindow ()->DC.CurrLineTextBaseOffset;
    ImGui::SetCursorScreenPos ( ImVec2 ( ImGui::GetCursorScreenPos ().x,
                                         floorf ( fmin.y + ( fmax.y - fmin.y - th ) * 0.5f - base ) ) );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( text );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Detail jednoho vybraného souboru: jméno, velikost, Start block, pole hlavičky a zámek.
 *
 * Pole Type, Start a Exec se zapíší hned po opuštění pole se změnou
 * (panel_fsmz_commit_header(), K13); u zamčeného souboru jsou zakázaná.
 * Neplatný Type (00) a chybu zápisu ukáže chybový modál a pole se vrátí na
 * hodnotu z disku. Stisk řádku tabulky rozpracovanou hodnotu zahodí
 * (panel_dir_imgui_hdr_field()). Zaškrtávátko Locked zapíše zámek hned. Po
 * zápisu zůstane vybraný tentýž soubor.
 *
 * @param data        Datový model.
 * @param disc        Otevřený disk.
 * @param is_dirty    Příznak neuložených změn session.
 * @param cfg         Konfigurace (kódování jmen).
 * @param idx         Index vybraného souboru v `files[]`.
 * @param row_pressed true = v tomto snímku byl stisknut řádek tabulky.
 * @pre Uvnitř sloupce detailu (panel_dir_imgui_detail_begin()).
 */
static void render_detail_single ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty,
                                   const st_MZDISK_CONFIG *cfg, int idx, bool row_pressed )
{
    const st_PANEL_FSMZ_FILE *f = &data->files[idx];
    const int charset = cfg->fsmz_name_charset;

    /* jméno: v CG režimu glyfy CG-ROM, jinak text */
    {
        char display[96];
        fsmz_display_name ( f, charset, display, (int) sizeof ( display ) );
        UiMonoFontScope mono;
        if ( charset >= MZDSK_NAME_CHARSET_EU_CG1 ) {
            const ImVec2 pos = ImGui::GetCursorScreenPos ();
            const float w = draw_cg_glyphs ( ImGui::GetWindowDrawList (), pos, display, ui_col ( UI_COL_TEXT ) );
            ImGui::Dummy ( ImVec2 ( w, ImGui::GetTextLineHeight () ) );
        } else {
            ImGui::TextUnformatted ( display );
        }
    }
    char line[48];
    snprintf ( line, sizeof ( line ), "%u B", (unsigned) f->size );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( line );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();

    const char *labels[3] = { _ ( "Type" ), _ ( "Start" ), _ ( "Exec" ) };
    if ( !ui_form_begin ( "fsmz_detail_form", labels, 3 ) ) return;

    ui_form_section ( _ ( "File" ) );
    ui_form_row_wide ();
    snprintf ( line, sizeof ( line ), "%u", (unsigned) f->block );
    ui_info_row ( _ ( "Start block" ), line, true );

    /* rozpracovaná pole patří tomuto souboru; jiný soubor než minulý snímek = načíst z disku a nic nezapsat */
    st_PANEL_DIR_HDR_EDIT *h = &data->dlg.hdr;
    const bool discard = row_pressed || h->file_idx != idx;
    const unsigned int vals[3] = { f->ftype, f->start_addr, f->exec_addr };
    panel_dir_hdr_sync ( h, idx, vals, 3 );

    ui_form_section ( _ ( "Header" ) );
    int commit = -1;
    /* zamčený soubor knihovna nepřepíše (MZDSK_RES_FILE_LOCKED), pole jsou proto zakázaná */
    ImGui::BeginDisabled ( f->locked );
    ui_form_row ( labels[0] );
    if ( panel_dir_imgui_hdr_field ( "##fsmz_hdr_type", h, idx, 0, 2, discard ) ) commit = 0;
    fsmz_type_hint_beside ( panel_fsmz_type_str ( (uint8_t) ( h->value[0] & 0xFF ) ) );
    ui_form_row ( labels[1] );
    if ( panel_dir_imgui_hdr_field ( "##fsmz_hdr_start", h, idx, 1, 4, discard ) ) commit = 1;
    ui_form_row ( labels[2] );
    if ( panel_dir_imgui_hdr_field ( "##fsmz_hdr_exec", h, idx, 2, 4, discard ) ) commit = 2;
    ImGui::EndDisabled ();

    ui_form_row_wide ();
    bool locked = f->locked;
    const bool lock_changed = ui_checkbox ( _ ( "Locked" ), &locked ) && locked != f->locked;
    ui_form_end ();

    /* zápisy až po formuláři: nové načtení mění data->files[] */
    char name[20];
    snprintf ( name, sizeof ( name ), "%s", f->name );
    if ( commit >= 0 ) {
        const unsigned int value = h->value[commit];
        const en_MZDSK_RES res = panel_fsmz_commit_header ( data, disc, idx, commit, value );
        if ( res == MZDSK_RES_OK ) {
            *is_dirty = true;
            panel_fsmz_dir_update ( data, charset );
        } else {
            /* pole načte další snímek znovu z disku (take zamítnutou hodnotu už přijal jako orig) */
            h->file_idx = -1;
            if ( res == MZDSK_RES_INVALID_PARAM && commit == 0 ) {
                fsmz_set_error ( data, name, _ ( "File type must be 01 to FF." ) );
            } else {
                fsmz_set_error ( data, name, _ ( mzdisk_dlg_res_reason ( res ) ) );
            }
        }
    } else if ( lock_changed ) {
        /* jediný vybraný soubor je právě tento: zámek přes hromadnou funkci se zachováním výběru */
        en_MZDSK_RES err = MZDSK_RES_OK;
        const int writes = panel_fsmz_lock_selected ( data, disc, locked ? PANEL_DIR_TRI_SET : PANEL_DIR_TRI_CLEAR,
                                                      &err, NULL, 0 );
        if ( writes > 0 ) *is_dirty = true;
        panel_fsmz_dir_update ( data, charset );
        if ( err != MZDSK_RES_OK ) fsmz_set_error ( data, name, _ ( mzdisk_dlg_res_reason ( err ) ) );
    }
}


/**
 * @brief Detail výběru více souborů: ikona, počet, součet velikostí a odkaz na Attributes....
 *
 * @param data Datový model.
 * @param n    Počet vybraných souborů (>= 2).
 * @pre Uvnitř sloupce detailu.
 */
static void render_detail_multi ( const st_PANEL_FSMZ_DATA *data, int n )
{
    unsigned long long total = 0;
    for ( int i = 0; i < data->file_count; i++ ) {
        if ( data->selected[i] && data->dir.visible[i] ) total += data->files[i].size;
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
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    ImGui::TextWrapped ( "%s", _ ( "Use Attributes... to lock or unlock all selected files." ) );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Vykreslí adresář FSMZ: lišta, pruh zaneprázdnění, tabulka, souhrn, detail a klávesy.
 *
 * Rozvržení podle `d3-dir.spec.md` a `d3-states.spec.md` A: pod lištou
 * vlevo tabulka (dětské okno), pod ní souhrnný řádek ("N free entries"),
 * vpravo sloupec detailu. Řádek se vybírá klikem (Ctrl, Shift),
 * zaškrtávátkem a Ctrl+A; dvojklik = Get MZF, pravé tlačítko = kontextové
 * menu. Drag and drop zdroj (řádek) a cíl (celá plocha tabulky).
 *
 * Při `busy`: pruh pod lištou, akce zakázané, detail v BeginDisabled,
 * dvojklik, kontextové menu, klávesy a drag and drop nic; filtr, Encoding
 * a výběr řádků fungují.
 *
 * @param data             Datový model.
 * @param disc             Otevřený disk.
 * @param is_dirty         Příznak neuložených změn session.
 * @param cfg              Konfigurace.
 * @param owner_session_id Id session (drag and drop; 0 = DnD vypnutý).
 * @param busy             true = session je zaneprázdněná.
 * @param keys             Klíče IGFD session.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void render_directory ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                               uint64_t owner_session_id, bool busy, const st_FSMZ_DLG_KEYS *keys )
{
    /* viditelnost řádků (filtr) a invariant "vybrané jsou zobrazené" */
    panel_fsmz_dir_update ( data, cfg->fsmz_name_charset );
    const bool dnd_on = ( owner_session_id != 0 && !busy );

    ui_layout_push ();

    float col_w[FSMZ_DIR_COLUMNS];
    const float fixed_w = fsmz_column_widths ( data, col_w );
    const float scale = ui_scale_get ();
    const bool narrow = panel_dir_detail_narrow ( ImGui::GetContentRegionAvail ().x / scale, fixed_w / scale );
    if ( !narrow ) data->dir.detail_narrow_on = false; /* rozšířené okno: dočasné zapnutí končí */
    bool shown = panel_dir_detail_shown ( cfg->dir_detail_visible, narrow, data->dir.detail_narrow_on );

    render_dir_toolbar ( data, cfg, keys, busy, narrow, &shown );
    if ( busy ) panel_dir_imgui_busy_notice ( "fsmz_busy" );
    /* kódování se mohlo změnit v liště */
    const bool cg = ( cfg->fsmz_name_charset >= MZDSK_NAME_CHARSET_EU_CG1 );

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float summary_h = ui_px ( PANEL_DIR_SUMMARY_H );
    const float detail_w = shown ? ui_px ( PANEL_DIR_DETAIL_W ) + ui_px ( PANEL_DIR_DETAIL_GAP ) : 0.0f;
    float table_w = floorf ( avail.x - detail_w );
    float table_h = floorf ( avail.y - summary_h );
    if ( table_w < 1.0f ) table_w = 1.0f;
    if ( table_h < ui_px ( UI_CONTROL_H ) ) table_h = ui_px ( UI_CONTROL_H );

    const int sel = count_selected ( data );
    /* stisk řádku deaktivuje pole hlavičky v detailu dřív, než se změní výběr: úprava se zahodí */
    bool row_pressed = false;

    ImGui::BeginChild ( "##fsmz_dir_area", ImVec2 ( table_w, table_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        const bool any = data->dir.visible_count > 0;
        /* úzká tabulka: skrýt Block, Exec, Start, Size (v tomto pořadí), jméno musí zůstat vidět */
        static const int hide_order[] = { 8, 7, 6, 5 };
        const unsigned hidden = panel_dir_hidden_columns ( table_w, col_w, FSMZ_DIR_COLUMNS, 2.0f * ui_px ( UI_TOOL_CELL_PAD_X ),
                                                           hide_order, IM_ARRAYSIZE ( hide_order ), ui_px ( PANEL_DIR_NAME_MIN_W ) );
        if ( ui_tool_table_begin_ex ( "fsmz_dir", FSMZ_DIR_COLUMNS, ImGuiTableFlags_NoSavedSettings, any ) ) {
            ImGui::TableSetupColumn ( "##sel", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                      col_w[0] );
            ImGui::TableSetupColumn ( "#", ImGuiTableColumnFlags_WidthFixed, col_w[1] );
            ImGui::TableSetupColumn ( _ ( "Type" ), ImGuiTableColumnFlags_WidthFixed, col_w[2] );
            ImGui::TableSetupColumn ( "##lock", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                      col_w[FSMZ_COL_LOCK] );
            ImGui::TableSetupColumn ( _ ( "Name" ), ImGuiTableColumnFlags_WidthStretch );
            ImGui::TableSetupColumn ( _ ( "Size" ), panel_dir_column_flags ( hidden, 5 ), col_w[5] );
            ImGui::TableSetupColumn ( _ ( "Start" ), panel_dir_column_flags ( hidden, 6 ), col_w[6] );
            ImGui::TableSetupColumn ( _ ( "Exec" ), panel_dir_column_flags ( hidden, 7 ), col_w[7] );
            ImGui::TableSetupColumn ( _ ( "Block" ), panel_dir_column_flags ( hidden, 8 ), col_w[8] );
            ui_tool_table_headers ();
            ImGui::TableSetColumnIndex ( 0 );
            const int sa = ui_select_all_header ( "##fsmz_select_all", (size_t) sel, (size_t) data->dir.visible_count );
            if ( sa >= 0 ) panel_dir_select_all ( &data->dir, data->selected, sa == 1 );

            const float row_h = ui_px ( UI_TOOL_ROW_H );
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->dir.visible[i] ) continue;
                const st_PANEL_FSMZ_FILE *f = &data->files[i];
                ImGui::PushID ( i );
                ui_tool_table_row ( data->selected[i] );
                panel_dir_imgui_scroll_row ( &data->dir, i );

                /* řádek jako celek: klik, dvojklik, kontextové menu, DnD zdroj (jediná kopie pro text i CG) */
                const ImVec2 cell = ImGui::GetCursorScreenPos ();
                const bool clicked = ImGui::Selectable ( "##row", false,
                                                         PANEL_ROW_SELECTABLE_FLAGS
                                                         | ImGuiSelectableFlags_AllowOverlap
                                                         | ImGuiSelectableFlags_AllowDoubleClick,
                                                         ImVec2 ( 0.0f, row_h ) );
                if ( ImGui::IsItemActivated () ) row_pressed = true;
                if ( clicked ) {
                    if ( !busy && ImGui::IsMouseDoubleClicked ( ImGuiMouseButton_Left ) ) {
                        panel_dir_select_only ( &data->dir, data->selected, i );
                        fsmz_run_action ( PANEL_DIR_ACT_GET_MZF, data, cfg, keys );
                    } else {
                        panel_dir_imgui_row_click ( &data->dir, data->selected, i );
                    }
                }
                if ( !busy ) {
                    if ( ImGui::IsItemClicked ( ImGuiMouseButton_Right ) ) {
                        panel_dir_context_click ( &data->dir, data->selected, i );
                    }
                    if ( ImGui::BeginPopupContextItem ( "##fsmz_row_menu" ) ) {
                        render_row_menu ( data, cfg, keys );
                        ImGui::EndPopup ();
                    }
                }
                if ( dnd_on && ImGui::BeginDragDropSource ( ImGuiDragDropFlags_None ) ) {
                    st_DND_FILE_PAYLOAD payload;
                    dnd_fill_payload ( &payload, owner_session_id, MZDSK_FS_FSMZ, i, data->selected, data->file_count );
                    ImGui::SetDragDropPayload ( DND_PAYLOAD_FILE, &payload, sizeof ( payload ) );
                    const char *verb = ImGui::GetIO ().KeyCtrl ? _ ( "Move:" ) : _ ( "Copy:" );
                    if ( payload.count > 1 ) {
                        ImGui::Text ( "%s %d %s", verb, payload.count, _ ( "files" ) );
                    } else {
                        /* bublina tažení písmem UI: jméno jako text UTF-8, ne glyfy CG */
                        char uname[96];
                        panel_fsmz_name_utf8 ( f, cfg->fsmz_name_charset, uname, (int) sizeof ( uname ) );
                        ImGui::Text ( "%s %s", verb, uname );
                    }
                    ImGui::EndDragDropSource ();
                }

                /* zaškrtávátko přes řádek (AllowOverlap): přepne jen svůj řádek */
                ImGui::SetCursorScreenPos ( cell );
                bool cb = data->selected[i];
                if ( ui_checkbox ( "##cb", &cb ) ) {
                    panel_dir_click ( &data->dir, data->selected, i, PANEL_DIR_CLICK_CHECKBOX );
                }
                if ( ImGui::IsItemActivated () ) row_pressed = true;

                char buf[24];
                ImGui::TableSetColumnIndex ( 1 );
                snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->index );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 2 );
                ui_tool_cell_static ( panel_fsmz_type_str ( f->ftype ), UI_COL_TEXT, true, false );
                ImGui::TableSetColumnIndex ( FSMZ_COL_LOCK );
                fsmz_lock_cell ( f->locked );
                ImGui::TableSetColumnIndex ( FSMZ_COL_NAME );
                {
                    char display[96];
                    fsmz_display_name ( f, cfg->fsmz_name_charset, display, (int) sizeof ( display ) );
                    fsmz_name_cell ( display, cg );
                }
                ImGui::TableSetColumnIndex ( 5 );
                snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->size );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 6 );
                snprintf ( buf, sizeof ( buf ), "%04Xh", (unsigned) f->start_addr );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 7 );
                snprintf ( buf, sizeof ( buf ), "%04Xh", (unsigned) f->exec_addr );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 8 );
                snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->block );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::PopID ();
            }
            ui_tool_table_end ();
        }

        if ( !any ) {
            if ( data->file_count == 0 ) {
                ImGui::BeginDisabled ( busy );
                if ( ui_empty_state_ex ( ICON_LC_FOLDER_OPEN, _ ( "Directory is empty" ),
                                         _ ( "Use Put or drop files here from another disk window." ),
                                         _L ( "Put MZF##fsmz_empty_put" ), ICON_LC_FILE_INPUT ) && !busy ) {
                    fsmz_run_action ( PANEL_DIR_ACT_PUT_MZF, data, cfg, keys );
                }
                ImGui::EndDisabled ();
            } else if ( ui_empty_state_ex ( ICON_LC_SEARCH, _ ( "No files match the filter" ),
                                            _ ( "Clear the filter to show all files." ),
                                            _L ( "Clear Filter##fsmz_clear" ), ICON_LC_X ) ) {
                data->dir.filter[0] = '\0';
                panel_fsmz_dir_update ( data, cfg->fsmz_name_charset );
            }
        }
    }
    ImGui::EndChild ();

    /* drop cíl přes celou plochu tabulky (i prázdnou) */
    if ( dnd_on ) {
        const ImRect area ( body, ImVec2 ( body.x + table_w, body.y + table_h ) );
        if ( ImGui::BeginDragDropTargetCustom ( area, ImGui::GetID ( "##fsmz_dnd_area" ) ) ) {
            const ImGuiPayload *p = ImGui::AcceptDragDropPayload ( DND_PAYLOAD_FILE );
            if ( p && p->DataSize == (int) sizeof ( st_DND_FILE_PAYLOAD ) ) {
                const st_DND_FILE_PAYLOAD *payload = (const st_DND_FILE_PAYLOAD *) p->Data;
                char err[256] = { 0 };
                const bool is_move = ImGui::GetIO ().KeyCtrl;
                /* cílový CP/M user -1: FSMZ cíl ho ignoruje */
                const en_MZDSK_RES r = dnd_handle_drop ( payload, owner_session_id, is_move, cfg->dnd_dup_mode, -1,
                                                         err, sizeof ( err ) );
                if ( r != MZDSK_RES_OK ) fprintf ( stderr, "DnD failed: %s\n", err );
                /* drop mohl znovu načíst panely session: viditelnost musí platit už v tomto snímku */
                panel_fsmz_dir_update ( data, cfg->fsmz_name_charset );
            }
            ImGui::EndDragDropTarget ();
        }
    }

    /* souhrnný řádek pod tabulkou (šířka tabulky) */
    ImGui::SetCursorScreenPos ( ImVec2 ( body.x, body.y + table_h ) );
    ImGui::BeginChild ( "##fsmz_summary", ImVec2 ( table_w, summary_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        const int free_entries = panel_fsmz_free_entries ( data );
        char info[64];
        snprintf ( info, sizeof ( info ), ngettext ( "%d free entry", "%d free entries", free_entries ), free_entries );
        panel_dir_imgui_summary ( count_selected ( data ), info );
    }
    ImGui::EndChild ();

    /* sloupec detailu vpravo, od horní hrany tabulky k souhrnnému řádku */
    bool single_shown = false;
    if ( shown ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( body.x + table_w + ui_px ( PANEL_DIR_DETAIL_GAP ), body.y ) );
        if ( panel_dir_imgui_detail_begin ( "##fsmz_detail" ) ) {
            ImGui::BeginDisabled ( busy );
            const int n = count_selected ( data );
            const int single = panel_dir_single_selected ( &data->dir, data->selected );
            if ( single >= 0 ) {
                render_detail_single ( data, disc, is_dirty, cfg, single, row_pressed );
                single_shown = true;
            } else if ( n > 1 ) {
                render_detail_multi ( data, n );
            } else {
                panel_dir_imgui_detail_empty ();
            }
            ImGui::EndDisabled ();
        }
        panel_dir_imgui_detail_end ();
    }
    /* pole hlavičky se nekreslí: rozpracované hodnoty neplatí */
    if ( !single_shown ) panel_dir_hdr_sync ( &data->dlg.hdr, -1, NULL, 0 );

    ui_layout_pop ();

    /* klávesy adresáře: jen ve fokusovaném okně bez aktivního prvku, mimo modál a popup */
    switch ( panel_dir_imgui_key ( busy ) ) {
        case PANEL_DIR_KEY_DELETE:
            fsmz_run_action ( PANEL_DIR_ACT_DELETE, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_RENAME:
            fsmz_run_action ( PANEL_DIR_ACT_RENAME, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_SELECT_ALL:
            panel_dir_select_all ( &data->dir, data->selected, true );
            break;
        default:
            break;
    }
}


/** @brief Odkud Get MZF čte; platí jen během snímku. */
struct st_FSMZ_GET_CTX {
    st_PANEL_FSMZ_DATA *data;       /**< Model panelu. */
    st_MZDSK_DISC *disc;            /**< Otevřený disk. */
    uint64_t session_id;            /**< Okno panelu. */
    mzdisk_target_check_cb check;   /**< Kontrola cíle; NULL = bez kontroly. */
};


/** @brief Jméno cílového souboru "<jméno>.mzf" (panel_bulk_get_name_cb). */
static void fsmz_get_name ( void *ctx, int idx, char *out, int size )
{
    snprintf ( out, (size_t) size, "%s.mzf", ( (const st_FSMZ_GET_CTX *) ctx )->data->files[idx].name );
}


/** @brief Zapíše soubor do počítače; cíl už ověřil panel_bulk_get_one() (panel_bulk_get_write_cb). */
static const char *fsmz_get_write ( void *ctx, int idx, const char *path )
{
    st_FSMZ_GET_CTX *c = (st_FSMZ_GET_CTX *) ctx;
    const en_MZDSK_RES res = panel_fsmz_get_file ( c->disc, &c->data->files[idx], path );
    return ( res == MZDSK_RES_OK ) ? NULL : mzdisk_dlg_res_reason ( res );
}


/**
 * @brief Zdroj hromadného Get nad adresářem panelu.
 * @param c   Kontext (musí přežít použití zdroje).
 * @param cfg Konfigurace (režim existujícího souboru).
 * @return Naplněný zdroj.
 */
static st_PANEL_BULK_GET_SRC fsmz_get_src ( st_FSMZ_GET_CTX *c, const st_MZDISK_CONFIG *cfg )
{
    return { c->data->file_count, c->data->selected, cfg->export_dup_mode, fsmz_get_name, fsmz_get_write, c,
             c->check, c->session_id };
}


/**
 * @brief Ukončí hromadný Get: chyby do modálu panelu.
 * @param data Model panelu.
 */
static void fsmz_bulk_get_finish ( st_PANEL_FSMZ_DATA *data )
{
    if ( panel_bulk_get_finish ( &data->bulk_get, _ ( "Export MZF" ), data->error_msg,
                                 (int) sizeof ( data->error_msg ) ) > 0 ) {
        data->has_error = true;
        fprintf ( stderr, "FSMZ %s\n", data->error_msg );
    }
}


/**
 * @brief Zpracuje výsledky souborových dialogů Get MZF a Put MZF.
 *
 * Get více souborů řeší existující cíle podle nastavení včetně dotazu
 * (bug 2026-12-17-006); cíl otevřený v některém okně se odmítne
 * (bug 2026-12-17-003). Chyby ukáže modál panelu.
 *
 * Put předá vybrané soubory dnd_import_files() (režim Ask): soubor se
 * jménem, které na disku už je, vyvolá stejný dotaz jako drag and drop
 * (Cancel / Skip / Rename / Overwrite, bug 2026-12-14-013). Přenačtení
 * panelů, příznak změn, stavový řádek a chyby řeší import v session.
 *
 * @param data     Datový model.
 * @param disc     Otevřený disk.
 * @param cfg      Konfigurace (cesty dialogů, kódování jmen).
 * @param keys     Klíče IGFD session.
 * @param owner_session_id Id session panelu (cíl Put).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 */
static void process_dialogs ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, st_MZDISK_CONFIG *cfg,
                              const st_FSMZ_DLG_KEYS *keys, uint64_t owner_session_id, mzdisk_target_check_cb check )
{
    /* Get MZF */
    if ( mzdisk_file_dialog_display ( keys->get, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            st_FSMZ_GET_CTX gc = { data, disc, owner_session_id, check };
            const int single = panel_dir_single_selected ( &data->dir, data->selected );
            if ( single >= 0 ) {
                std::string path = ImGuiFileDialog::Instance ()->GetFilePathName ();
                const st_PANEL_BULK_GET_SRC src = fsmz_get_src ( &gc, cfg );
                const char *reason = panel_bulk_get_one ( &src, single, path.c_str () );
                if ( reason ) fsmz_set_error ( data, data->files[single].name, _ ( reason ) );
            } else {
                /* ve výběru složky vrací GetFilePathName() prázdný text (bug 2026-12-17-011) */
                std::string dirpath = ImGuiFileDialog::Instance ()->GetCurrentPath ();
                const st_PANEL_BULK_GET_SRC src = fsmz_get_src ( &gc, cfg );
                if ( panel_bulk_get_start ( &data->bulk_get, &src, dirpath.c_str () ) ) fsmz_bulk_get_finish ( data );
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( cfg->last_get_dir, sizeof ( cfg->last_get_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Put MZF */
    if ( mzdisk_file_dialog_display ( keys->put, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            auto selection = mzdisk_file_dialog_selection (); /* i jméno napsané v poli (bug 2026-12-15-002) */
            /* import s dotazem při existujícím jméně jako drag and drop (bug 2026-12-14-013) */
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
                if ( dnd_import_files ( owner_session_id, items.data (), (int) items.size (), MZDSK_EXPORT_DUP_ASK, err,
                                        sizeof ( err ) ) != MZDSK_RES_OK ) {
                    fprintf ( stderr, "Put MZF: %s\n", err );
                }
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( cfg->last_put_dir, sizeof ( cfg->last_put_dir ), "%s", dir.c_str () );
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }
}


/**
 * @brief Modály panelu: Delete (#6), Rename (#7), Attributes (Locked Keep/Set/Clear, K08), dotaz hromadného Get a chyba (#9).
 *
 * Stav je v `data->dlg`, modál kreslí panel, jehož okno ho vyvolalo. Po
 * zápisu se adresář znovu načte a viditelnost přepočte ve stejném snímku.
 *
 * @param data     Datový model.
 * @param disc     Otevřený disk.
 * @param is_dirty Příznak neuložených změn session.
 * @param cfg      Konfigurace (kódování jmen, režim existujícího souboru).
 * @param owner_session_id Id session panelu (kontrola cíle Get).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 */
static void process_popups ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                             uint64_t owner_session_id, mzdisk_target_check_cb check )
{
    const int charset = cfg->fsmz_name_charset;

    /* #6 Delete N files (buňka F); jména jako text UTF-8 podle kódování (glyfy CG v modálu: odložená
       položka D2). s_del_names je jen pomocný buffer renderu (plní se každý snímek, nenese stav). */
    {
        static char s_del_names[PANEL_FSMZ_MAX_FILES][80];
        const char *del_items[PANEL_FSMZ_MAX_FILES];
        int del_count = 0;
        if ( data->dlg.pending_delete ) {
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->selected[i] || !data->dir.visible[i] ) continue;
                panel_fsmz_name_utf8 ( &data->files[i], charset, s_del_names[del_count],
                                       (int) sizeof ( s_del_names[0] ) );
                del_items[del_count] = s_del_names[del_count];
                del_count++;
            }
            /* výběr mezitím zmizel (nové načtení): nic ke smazání */
            if ( del_count == 0 ) data->dlg.pending_delete = false;
        }
        char del_title[64];
        snprintf ( del_title, sizeof ( del_title ), ngettext ( "Delete %d file?", "Delete %d files?", del_count ),
                   del_count );
        if ( mzdisk_dlg_confirm_list ( "fsmz_delete", &data->dlg.pending_delete, del_title, del_items, del_count,
                                       _L ( "Delete" ) ) == 1 ) {
            const int attempted = count_selected ( data );
            /* chybová hláška: řádek s vlastním důvodem pro každý soubor, který se smazat nepodařilo */
            char errors[512] = "";
            const int failed = panel_fsmz_delete_selected ( data, disc, NULL, errors, (int) sizeof ( errors ) );
            if ( failed < attempted ) {
                *is_dirty = true;
                fsmz_reload ( data, disc, charset );
            }
            if ( errors[0] ) {
                data->has_error = true;
                snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", errors );
            }
        }
    }

    /* #7 Rename (buňka D) */
    {
        const int ri = data->dlg.rename_index;
        const bool idx_ok = ( ri >= 0 && ri < data->file_count );
        /* soubor mezitím zmizel (nové načtení): nic k přejmenování */
        if ( !idx_ok ) data->dlg.pending_rename = false;
        char cur_name[96] = "";
        if ( idx_ok ) fsmz_display_name ( &data->files[ri], charset, cur_name, (int) sizeof ( cur_name ) );
        const int rr = mzdisk_dlg_rename ( "fsmz_rename", &data->dlg.pending_rename, cur_name, _ ( "New name" ),
                                           data->dlg.rename_buf, (int) sizeof ( data->dlg.rename_buf ), NULL );
        if ( rr == 1 && idx_ok ) {
            const en_MZDSK_RES res = panel_fsmz_rename_file ( disc, &data->files[ri], data->dlg.rename_buf );
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                /* pozice v adresáři se nemění: přejmenovaný soubor zůstane vybraný, pokud ho filtr ukáže */
                fsmz_reload ( data, disc, charset );
                if ( ri < data->file_count && data->dir.visible[ri] ) {
                    panel_dir_select_only ( &data->dir, data->selected, ri );
                }
            } else {
                fsmz_set_error ( data, data->dlg.rename_buf, _ ( mzdisk_dlg_res_reason ( res ) ) );
            }
        }
        if ( rr != -1 ) data->dlg.rename_index = -1;
    }

    /* Attributes... (d3-states E, FSMZ jen Locked): výběr >= 2 (K08) */
    {
        const int n = count_selected ( data );
        /* výběr mezitím zmizel (nové načtení): nic ke změně */
        if ( data->dlg.attr_open && n < 1 ) data->dlg.attr_open = false;
        const char *labels[1] = { _ ( "Locked" ) };
        const char *tri[3] = { _ ( "Keep" ), _ ( "Set" ), _ ( "Clear" ) };
        if ( mzdisk_dlg_form_begin ( "fsmz_attrs", &data->dlg.attr_open, _ ( "Attributes" ), labels, 1,
                                     ui_segmented_fit_width ( tri, 3 ) ) ) {
            char sentence[96];
            snprintf ( sentence, sizeof ( sentence ),
                       ngettext ( "Change attributes of %d file.", "Change attributes of %d files.", n ), n );
            ui_form_row_wide ();
            ImGui::TextUnformatted ( sentence );
            ui_form_row ( labels[0] );
            (void) ui_segmented ( "##fsmz_attrs_locked", tri, 3, &data->dlg.attr_locked );
            if ( mzdisk_dlg_form_end ( NULL, _L ( "Apply##fsmz_attrs" ), true, false ) == 1 ) {
                /* chyba nese jméno každého souboru, který selhal (jako Attributes CP/M) */
                const int writes = panel_fsmz_lock_selected ( data, disc, data->dlg.attr_locked, NULL,
                                                              data->error_msg, (int) sizeof ( data->error_msg ) );
                /* příznak změny podle skutečných zápisů */
                if ( writes > 0 ) *is_dirty = true;
                panel_fsmz_dir_update ( data, charset );
                if ( data->error_msg[0] ) data->has_error = true;
            }
        }
    }

    /* dotaz hromadného Get; před chybou, aby se nepřekrývaly */
    {
        st_FSMZ_GET_CTX gc = { data, disc, owner_session_id, check };
        const st_PANEL_BULK_GET_SRC src = fsmz_get_src ( &gc, cfg );
        if ( panel_bulk_get_ask ( "fsmz_bulk_get_ask", &data->bulk_get, &src ) ) fsmz_bulk_get_finish ( data );
    }

    /* #9 chyba operace (MM, bez řádku File); stav je per panel */
    (void) mzdisk_dlg_message ( "fsmz_error", &data->has_error, _ ( "Error" ), data->error_msg );
}


extern "C" void panel_fsmz_render ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc,
                                     bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                     uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check )
{
    if ( !data || !data->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No FSMZ directory data." ) );
        return;
    }

    st_FSMZ_DLG_KEYS keys;
    fsmz_dlg_keys_init ( &keys, owner_session_id );

    render_directory ( data, disc, is_dirty, cfg, owner_session_id, busy, &keys );

    /* modály a souborové dialogy na úrovni okna panelu */
    process_popups ( data, disc, is_dirty, cfg, owner_session_id, check );
    process_dialogs ( data, disc, cfg, &keys, owner_session_id, check );
}



/* =========================================================================
 *  FSMZ Maintenance tab
 * ========================================================================= */


extern "C" bool panel_fsmz_maintenance_render ( st_PANEL_FSMZ_DATA *data,
                                                st_MZDSK_DISC *disc,
                                                bool *is_dirty,
                                                st_MZDISK_BG_JOB *job,
                                                bool busy )
{
    bool start_defrag = false;

    /* Karty pod sebou (koncept d3-maint-v2, buňka A); během úlohy jsou tlačítka
       zakázaná a výsledek ukazuje jen karta operace `job->op` (K06). */
    if ( panel_maint_card_begin ( "fsmz_maint_repair", _ ( "Repair DINFO" ),
                                  _ ( "Recalculates allocation bitmap from directory contents and bootstrap. Corrects any bitmap inconsistencies." ),
                                  _L ( "Repair" ), !busy ) ) {
        data->dlg.pending_repair = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_REPAIR, busy, "repair_log" );
    panel_maint_card_end ();

    /* defragmentace běží jako úloha session, průběh a výsledek v `job` */
    if ( panel_maint_card_begin ( "fsmz_maint_defrag", _ ( "Defragmentation" ),
                                  _ ( "Reads all files into memory, formats disk, and writes files sequentially without gaps. Bootstrap is preserved if present." ),
                                  _L ( "Defragment" ), !busy ) ) {
        data->dlg.pending_defrag = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_DEFRAG, busy, "defrag_log" );
    panel_maint_card_end ();

    if ( panel_maint_card_begin ( "fsmz_maint_format", _ ( "Format (File Area)" ),
                                  _ ( "Clears directory and allocation bitmap. Bootstrap is preserved. All file data becomes inaccessible." ),
                                  _L ( "Format File Area" ), !busy ) ) {
        data->dlg.pending_format = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_FORMAT, busy, "format_log" );
    panel_maint_card_end ();

    /* ======= Potvrzovací dialogy (stav je v data->dlg, kreslí panel, jehož dlg je vyvolal) ======= */

    /* #10 Repair DINFO: destruktivní potvrzení (DECISIONS D2 - Repair Enter
       nepotvrzuje), přepisuje alokační bitmapu */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Repair DINFO" );
        c.text = _ ( "This will recalculate the allocation bitmap from directory contents. Any inconsistencies in the bitmap will be corrected." );
        c.warning = _ ( "WARNING: This operation cannot be undone!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Repair" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "fsmz_repair_confirm", &data->dlg.pending_repair, &c ) == 1 && !busy ) {
            /* počet položek adresáře FSMZ (63) jako ostatní operace panelu, ne kapacita tabulky */
            en_MZDSK_RES res = fsmz_tool_repair_dinfo ( disc, FSMZ_MAX_DIR_ITEMS );
            /* výsledek v kartě a ve stavovém řádku (mzdisk_session_poll_job), K06 */
            mzdisk_bg_job_set_result ( job, MZDISK_MAINT_OP_REPAIR, res );
            /* neúspěch označí a obnoví mzdisk_session_poll_job() (obraz mohl být přepsán napůl) */
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                panel_fsmz_load ( data, disc );
            }
        }
    }

    /* #11 Defragmentation (buňka A): po potvrzení ji spustí volající jako úlohu session */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Defragmentation" );
        c.text = _ ( "This will read all files into memory, format the disk, and write files sequentially without gaps. Bootstrap will be preserved if present." );
        c.warning = _ ( "WARNING: If the process is interrupted, data may be lost!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Defragment" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "fsmz_defrag_confirm", &data->dlg.pending_defrag, &c ) == 1 && !busy ) {
            start_defrag = true;
        }
    }

    /* #12 Format File Area (buňka A, dva odstavce) */
    {
        char text[512];
        snprintf ( text, sizeof ( text ), "%s\n%s",
                   _ ( "This will erase the directory and allocation bitmap. All file data will become inaccessible." ),
                   _ ( "Bootstrap will be preserved (including Normal bootstrap data in file area)." ) );
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Format File Area" );
        c.text = text;
        c.warning = _ ( "WARNING: This operation cannot be undone!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Format" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "fsmz_format_confirm", &data->dlg.pending_format, &c ) == 1 && !busy ) {
            en_MZDSK_RES res = fsmz_tool_format_file_area ( disc );
            mzdisk_bg_job_set_result ( job, MZDISK_MAINT_OP_FORMAT, res );
            /* neúspěch označí a obnoví mzdisk_session_poll_job() (obraz mohl být přepsán napůl) */
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                panel_fsmz_load ( data, disc );
            }
        }
    }

    /* modál výsledku #13 zmizel (K06): výsledek je v kartě a ve stavovém řádku */
    return start_defrag;
}

