/**
 * @file panel_cpm_imgui.cpp
 * @brief ImGui rendering CP/M directory listingu, souborových operací a Maintenance tabu.
 *
 * Directory: sdílený vzor adresáře D3 (lišta s filtrem a userem, tabulka
 * s výběrem, kontextové menu, souhrnný řádek, sloupec detailu, modál
 * Attributes...), viz panel_dir_imgui.h. Mapu bloků s vlastníky souborů
 * (dřívější vnořená záložka Alloc Map) kreslí od dávky D4 Block Map
 * (panel_map_imgui.cpp).
 *
 * Maintenance (karty sdíleného vzoru panel_maint_imgui.h, koncept d3-maint-v2;
 * výsledek v kartě a ve stavovém řádku, modál výsledku není - K06):
 * - Check: read-only kontrola konzistence extentů všech souborů
 * - Defrag: potvrzení; běh je úloha session (mzdisk_session_start_defrag()), karta ukazuje její log a výsledek
 * - Format (File Area): vymaže adresář (0xE5), zachová system tracks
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
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#include <vector>

extern "C" {
#include "panels/panel_cpm.h"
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


/**
 * @brief Odvodí cílové 8.3 jméno z MZF hlavičky s vybranou Sharp MZ variantou.
 *
 * Načte 128B hlavičku z `mzf_path`, zavolá `mzdsk_cpm_mzf_decode_ex()`
 * s daným `encoding` a do `out_buf` zapíše řetězec ve formátu "NAME.EXT"
 * (nebo jen "NAME" pokud je přípona prázdná). Používá se pro předvyplnění
 * target inputu v "Put file as..." dialogu a pro přegenerování při
 * změně charset roletky.
 *
 * @param[in]  mzf_path  Cesta k MZF souboru na hostiteli. Nesmí být NULL.
 * @param[in]  encoding  Varianta Sharp MZ znakové sady (EU nebo JP ASCII).
 * @param[out] out_buf   Výstupní buffer pro řetězec NAME.EXT. Nesmí být NULL.
 * @param[in]  buf_size  Velikost výstupního bufferu v bajtech.
 *
 * @return true při úspěchu, false pokud se MZF nepodařilo načíst nebo dekódovat.
 *         Při neúspěchu není `out_buf` modifikován.
 */
static bool cpm_derive_name_from_mzf ( const char *mzf_path,
                                         en_MZF_NAME_ENCODING encoding,
                                         char *out_buf, size_t buf_size )
{
    FILE *fp = fopen ( mzf_path, "rb" );
    if ( !fp ) return false;

    fseek ( fp, 0, SEEK_END );
    long file_size = ftell ( fp );
    fseek ( fp, 0, SEEK_SET );

    if ( file_size < 128 ) { fclose ( fp ); return false; }

    uint8_t *mzf_data = (uint8_t *) malloc ( (size_t) file_size );
    if ( !mzf_data ) { fclose ( fp ); return false; }

    size_t read_count = fread ( mzf_data, 1, (size_t) file_size, fp );
    fclose ( fp );
    if ( (long) read_count != file_size ) { free ( mzf_data ); return false; }

    char cpm_name[9] = { 0 };
    char cpm_ext[4] = { 0 };
    uint8_t *body = NULL;
    uint32_t body_size = 0;

    en_MZDSK_RES res = mzdsk_cpm_mzf_decode_ex ( mzf_data, (uint32_t) file_size,
        encoding, cpm_name, cpm_ext, NULL, NULL, &body, &body_size );

    free ( mzf_data );
    free ( body );

    if ( res != MZDSK_RES_OK ) return false;

    if ( cpm_ext[0] != '\0' ) {
        snprintf ( out_buf, buf_size, "%s.%s", cpm_name, cpm_ext );
    } else {
        snprintf ( out_buf, buf_size, "%s", cpm_name );
    }
    return true;
}


/**
 * @brief Provede tolerantní zkrácení CP/M jména na 8.3 s toupper normalizací.
 *
 * @param[in]  input    Vstupní "name.ext" nebo "name".
 * @param[out] out_name Výstupní jméno (9 B, NUL-term, UPPERCASE).
 * @param[out] out_ext  Výstupní přípona (4 B, NUL-term, UPPERCASE).
 *
 * @pre input != NULL && out_name != NULL && out_ext != NULL.
 */
static void cpm_truncate_name ( const char *input, char *out_name, char *out_ext )
{
    memset ( out_name, 0, 9 );
    memset ( out_ext, 0, 4 );
    const char *dot = strchr ( input, '.' );
    int nlen = dot ? (int) ( dot - input ) : (int) strlen ( input );
    if ( nlen > 8 ) nlen = 8;
    for ( int i = 0; i < nlen; i++ ) {
        out_name[i] = (char) toupper ( (unsigned char) input[i] );
    }
    if ( dot ) {
        int elen = (int) strlen ( dot + 1 );
        if ( elen > 3 ) elen = 3;
        for ( int i = 0; i < elen; i++ ) {
            out_ext[i] = (char) toupper ( (unsigned char) dot[1 + i] );
        }
    }
}


/**
 * @brief Sestaví chybovou hlášku pro tooltip Put dialogu.
 *
 * @param[in]  code     Kód validace.
 * @param[in]  bad      Zakázaný znak (pro BAD_CHAR).
 * @param[out] buf      Výstupní buffer pro lokalizovanou hlášku.
 * @param[in]  buf_size Velikost bufferu.
 */
static void cpm_put_format_error ( en_MZDSK_NAMEVAL code, char bad, char *buf, size_t buf_size )
{
    switch ( code ) {
        case MZDSK_NAMEVAL_EMPTY:
            snprintf ( buf, buf_size, "%s", _ ( "Empty filename" ) );
            break;
        case MZDSK_NAMEVAL_NAME_TOO_LONG:
            snprintf ( buf, buf_size, "%s", _ ( "Name exceeds 8 characters" ) );
            break;
        case MZDSK_NAMEVAL_EXT_TOO_LONG:
            snprintf ( buf, buf_size, "%s", _ ( "Extension exceeds 3 characters" ) );
            break;
        case MZDSK_NAMEVAL_BAD_CHAR:
            snprintf ( buf, buf_size, "%s '%c'", _ ( "Forbidden character" ), bad );
            break;
        default:
            buf[0] = '\0';
    }
}


/* =========================================================================
 * Pomocné funkce pro directory tab
 * ========================================================================= */

/**
 * @brief Sestaví řetězec atributů CP/M souboru.
 */
static void format_attrs ( const st_MZDSK_CPM_FILE_INFO_EX *f, char *buf )
{
    buf[0] = f->read_only ? 'R' : '-';
    buf[1] = f->system    ? 'S' : '-';
    buf[2] = f->archived  ? 'A' : '-';
    buf[3] = '\0';
}


/**
 * @brief Sestaví CP/M jméno souboru ve formátu NAME.EXT.
 */
static void format_fullname ( const st_MZDSK_CPM_FILE_INFO_EX *f, char *buf, int buf_size )
{
    if ( f->extension[0] ) {
        snprintf ( buf, buf_size, "%s.%s", f->filename, f->extension );
    } else {
        snprintf ( buf, buf_size, "%s", f->filename );
    }
}


/**
 * @brief Rozparsuje NAME.EXT na jméno a příponu.
 *
 * @return true při úspěchu.
 */
static bool parse_cpm_name ( const char *input, char *name, char *ext )
{
    memset ( name, 0, 9 );
    memset ( ext, 0, 4 );

    const char *dot = strchr ( input, '.' );
    int name_len, ext_len = 0;

    if ( dot ) {
        name_len = (int) ( dot - input );
        ext_len = (int) strlen ( dot + 1 );
    } else {
        name_len = (int) strlen ( input );
    }

    if ( name_len < 1 || name_len > 8 || ext_len > 3 ) return false;

    for ( int i = 0; i < name_len; i++ ) {
        name[i] = (char) toupper ( (unsigned char) input[i] );
    }
    if ( dot ) {
        for ( int i = 0; i < ext_len; i++ ) {
            ext[i] = (char) toupper ( (unsigned char) dot[1 + i] );
        }
    }
    /* zakázané znaky CP/M (zástupné znaky, oddělovače); mezera uvnitř jména zůstává dovolená */
    return mzdsk_83_field_bad_char ( (const uint8_t *) name, strlen ( name ), " " ) < 0
           && mzdsk_83_field_bad_char ( (const uint8_t *) ext, strlen ( ext ), " " ) < 0;
}


/**
 * @brief Spočítá vybrané zobrazené soubory (model adresáře).
 *
 * @param data Datový model.
 * @return Počet zobrazených souborů s selected[i] == true.
 */
static int count_selected ( const st_PANEL_CPM_DATA *data )
{
    return panel_dir_count_selected ( &data->dir, data->selected );
}


/* =========================================================================
 * Directory tab - sdílený vzor adresáře (dávka D3, koncept d3-dir)
 * ========================================================================= */

/**
 * @brief Nejmenší šířka comba User v liště adresáře (logické px, koncept d3-dir).
 *
 * Skutečná šířka je větší z této hodnoty a šířky nejdelší položky
 * (ui_combo_fit_width()), aby se přeložené "All" nezkrátilo (pl, sk, es, fr, it, ja).
 */
#define CPM_USER_COMBO_W 64.0f

/** @brief Šířka pole filtru, když je v liště místa dost (logické px, koncept d3-dir). */
#define CPM_FILTER_W 200.0f

/** @brief Počet sloupců tabulky adresáře (zaškrtávátko, User, Name, Ext, Size, Attr, Ext#). */
#define CPM_DIR_COLUMNS 7

/**
 * @brief Velikost položky seznamu modálu Delete v bajtech ("NAME.EXT (user N)" po překladu).
 *
 * Nejdelší dnešní překlad (uk "%s (користувач %d)") dá pro jméno 8.3
 * a user 15 38 B; 96 B nechává rezervu pro delší překlady. Delší text se
 * ořízne po celých znacích UTF-8 (mzdisk_dlg_append_line()).
 */
#define PANEL_CPM_DEL_NAME_MAX 96


/**
 * @brief Klíče souborových dialogů IGFD jedné session.
 *
 * IGFD je singleton a Display(klíč) ukáže jen dialog otevřený se shodným
 * klíčem; klíč s id session proto drží dialog v okně, které ho otevřelo
 * (dvě okna s CP/M si dialogy nepřeberou). Řetězce platí po dobu jednoho
 * volání panel_cpm_render().
 */
typedef struct st_CPM_DLG_KEYS {
    char get[48];       /**< Get (raw export), "CpmGetDlg-<id>". */
    char put[48];       /**< Put (raw import), "CpmPutDlg-<id>". */
    char get_mzf[48];   /**< Get MZF, "CpmGetMzfDlg-<id>". */
    char put_mzf[48];   /**< Put MZF, "CpmPutMzfDlg-<id>". */
} st_CPM_DLG_KEYS;


/**
 * @brief Naplní klíče souborových dialogů pro session.
 *
 * @param k                Výstupní klíče.
 * @param owner_session_id Id session, která panel vlastní (0 = bez session, klíče "...-0").
 */
static void cpm_dlg_keys_init ( st_CPM_DLG_KEYS *k, uint64_t owner_session_id )
{
    const unsigned long long id = (unsigned long long) owner_session_id;
    snprintf ( k->get, sizeof ( k->get ), "CpmGetDlg-%llu", id );
    snprintf ( k->put, sizeof ( k->put ), "CpmPutDlg-%llu", id );
    snprintf ( k->get_mzf, sizeof ( k->get_mzf ), "CpmGetMzfDlg-%llu", id );
    snprintf ( k->put_mzf, sizeof ( k->put_mzf ), "CpmPutMzfDlg-%llu", id );
}


/**
 * @brief Znovu načte adresář z disku a hned přepočte viditelnost řádků.
 *
 * panel_cpm_load() zachová filtr a stav dialogů, výběr vynuluje.
 * Okamžitý panel_cpm_dir_update() drží invariant "vybrané jsou zobrazené"
 * a platné `dir.visible[]` už ve zbytku tohoto snímku (M2), ne až od
 * dalšího.
 *
 * @param data Datový model.
 * @param disc Otevřený disk.
 * @post `data` odpovídá disku, `dir.visible[]` a `dir.visible_count` jsou aktuální.
 */
static void cpm_reload ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc )
{
    st_MZDSK_DETECT_RESULT det;
    memset ( &det, 0, sizeof ( det ) );
    memcpy ( &det.cpm_dpb, &data->dpb, sizeof ( det.cpm_dpb ) );
    det.cpm_format = data->cpm_format;
    panel_cpm_load ( data, disc, &det );
    panel_cpm_dir_update ( data );
}


/** @brief Popisky akcí lišty a kontextového menu (msgid; index en_PANEL_DIR_ACT). */
static const char *const CPM_ACT_LABELS[PANEL_DIR_ACT_COUNT] = {
    N_ ( "Get" ), N_ ( "Put" ), N_ ( "Get MZF" ), N_ ( "Put MZF" ),
    N_ ( "Delete" ), N_ ( "Rename" ), N_ ( "Attributes..." )
};

/** @brief Ikony akcí (Lucide; index en_PANEL_DIR_ACT). */
static const char *const CPM_ACT_ICONS[PANEL_DIR_ACT_COUNT] = {
    ICON_LC_DOWNLOAD, ICON_LC_UPLOAD, ICON_LC_FILE_OUTPUT, ICON_LC_FILE_INPUT,
    ICON_LC_TRASH_2, ICON_LC_PENCIL, ICON_LC_TAG
};

/** @brief Náhradní text ikony, když písmo ikon chybí (index en_PANEL_DIR_ACT). */
static const char *const CPM_ACT_FALLBACK[PANEL_DIR_ACT_COUNT] = {
    "G", "P", "GM", "PM", "D", "R", "A"
};

/** @brief Bubliny akcí (msgid; NULL = bez bubliny, zkrácené tlačítko ukáže aspoň popisek). */
static const char *const CPM_ACT_TIPS[PANEL_DIR_ACT_COUNT] = {
    N_ ( "Export selected files" ), N_ ( "Import files" ),
    N_ ( "Export selected files as MZF" ), N_ ( "Import MZF files" ),
    NULL, NULL, NULL
};


/**
 * @brief Otevře souborový dialog Get (raw export) nad výběrem.
 *
 * Jeden vybraný soubor: výběr cílového souboru s předvyplněným jménem;
 * víc souborů: výběr cílového adresáře.
 *
 * @param data Datový model (výběr).
 * @param cfg  Konfigurace (last_get_dir).
 * @param keys Klíče IGFD session.
 */
static void cpm_open_get ( st_PANEL_CPM_DATA *data, st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 1;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );

    const int single = panel_dir_single_selected ( &data->dir, data->selected );
    if ( single >= 0 ) {
        config.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
        char fname[16];
        format_fullname ( &data->files[single], fname, sizeof ( fname ) );
        mzdisk_fs_safe_name ( fname, sizeof ( fname ) );
        config.fileName = fname;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get, _ ( "Export file" ), "((.*))", config );
    } else {
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get, _ ( "Export to directory" ), nullptr, config );
    }
}


/**
 * @brief Otevře souborový dialog Put (raw import).
 *
 * @param cfg  Konfigurace (last_put_dir).
 * @param keys Klíče IGFD session.
 */
static void cpm_open_put ( st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 0;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put, _ ( "Import file" ), "((.*))", config );
}


/**
 * @brief Otevře souborový dialog Put MZF (import z CPM-IC MZF).
 *
 * @param cfg  Konfigurace (last_put_dir).
 * @param keys Klíče IGFD session.
 */
static void cpm_open_put_mzf ( st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig config;
    config.countSelectionMax = 0;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put_mzf, _ ( "Import MZF (CPM-IC)" ), ".mzf", config );
}


/**
 * @brief Otevře modál Rename (#18) pro jediný vybraný soubor; jinak nic.
 *
 * @param data Datový model.
 */
static void cpm_open_rename ( st_PANEL_CPM_DATA *data )
{
    const int i = panel_dir_single_selected ( &data->dir, data->selected );
    if ( i < 0 ) return;
    data->dlg.rename_index = i;
    format_fullname ( &data->files[i], data->dlg.rename_buf, sizeof ( data->dlg.rename_buf ) );
    data->dlg.pending_rename = true;
}


/**
 * @brief Otevře formulář Attributes... se všemi poli Keep.
 *
 * @param data Datový model.
 * @post `data->dlg.attr.open == true`, user -1, ro/sys/arc PANEL_DIR_TRI_KEEP.
 */
static void cpm_open_attrs ( st_PANEL_CPM_DATA *data )
{
    memset ( &data->dlg.attr, 0, sizeof ( data->dlg.attr ) );
    data->dlg.attr.user = -1;
    data->dlg.attr.ro = PANEL_DIR_TRI_KEEP;
    data->dlg.attr.sys = PANEL_DIR_TRI_KEEP;
    data->dlg.attr.arc = PANEL_DIR_TRI_KEEP;
    data->dlg.attr.open = true;
}


/**
 * @brief Spustí akci adresáře (lišta, kontextové menu, dvojklik, prázdný stav, klávesy).
 *
 * Akci, kterou panel_dir_action_enabled() při současném výběru nepovolí,
 * ignoruje (zaneprázdnění řeší volající, akce se pak vůbec nenabídnou).
 *
 * @param act  Akce en_PANEL_DIR_ACT.
 * @param data Datový model.
 * @param cfg  Konfigurace (poslední adresáře dialogů).
 * @param keys Klíče IGFD session.
 * @post Otevřený dialog nebo modál akce; disk se tu nemění.
 */
static void cpm_run_action ( int act, st_PANEL_CPM_DATA *data, st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys )
{
    if ( !panel_dir_action_enabled ( act, count_selected ( data ), false ) ) return;
    switch ( act ) {
        case PANEL_DIR_ACT_GET:
            cpm_open_get ( data, cfg, keys );
            break;
        case PANEL_DIR_ACT_PUT:
            cpm_open_put ( cfg, keys );
            break;
        case PANEL_DIR_ACT_GET_MZF:
            panel_cpm_mzf_export_init ( &data->mzf_export );
            data->mzf_export.show_opts = true;
            break;
        case PANEL_DIR_ACT_PUT_MZF:
            cpm_open_put_mzf ( cfg, keys );
            break;
        case PANEL_DIR_ACT_DELETE:
            data->dlg.pending_delete = true;
            break;
        case PANEL_DIR_ACT_RENAME:
            cpm_open_rename ( data );
            break;
        case PANEL_DIR_ACT_ATTRS:
            cpm_open_attrs ( data );
            break;
        default:
            break;
    }
}


/**
 * @brief Spočítá šířky pevných sloupců tabulky z obsahu a titulků.
 *
 * Sloupce mají ImGuiTableColumnFlags_WidthFixed s touto výchozí šířkou
 * (SizingFixedFit podle obsahu, K18); Name dostane zbytek. Šířka se počítá
 * ze všech souborů, ne jen ze zobrazených, takže se při psaní do filtru
 * nemění. Titulek se měří verzálkami písmem UI_FONT_SMALL, údaje
 * neproporcionálním písmem.
 *
 * @param data  Datový model.
 * @param col_w Výstup: šířky sloupců v px (index sloupce; Name = 0).
 * @return Součet šířek pevných sloupců včetně vnitřního odsazení buněk (px).
 * @pre Uvnitř snímku ImGui.
 */
static float cpm_column_widths ( const st_PANEL_CPM_DATA *data, float col_w[CPM_DIR_COLUMNS] )
{
    const char *titles[CPM_DIR_COLUMNS] = { "", _ ( "User" ), _ ( "Name" ), _ ( "Ext" ), _ ( "Size" ), _ ( "Attr" ),
                                            _ ( "Ext#" ) };
    float content[CPM_DIR_COLUMNS] = { 0 };
    ImFont *mono = ui_font_mono ();
    if ( mono ) ImGui::PushFont ( mono, 0.0f );
    for ( int i = 0; i < data->file_count; i++ ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[i];
        char buf[24];
        snprintf ( buf, sizeof ( buf ), "%d", f->user );
        content[1] = ImMax ( content[1], ImGui::CalcTextSize ( buf ).x );
        content[3] = ImMax ( content[3], ImGui::CalcTextSize ( f->extension ).x );
        panel_cpm_size_text ( f->size, false, buf, (int) sizeof ( buf ) );
        content[4] = ImMax ( content[4], ImGui::CalcTextSize ( buf ).x );
        snprintf ( buf, sizeof ( buf ), "%d", f->extent_count );
        content[6] = ImMax ( content[6], ImGui::CalcTextSize ( buf ).x );
    }
    content[5] = ImGui::CalcTextSize ( "RSA" ).x;
    if ( mono ) ImGui::PopFont ();

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float total = 0.0f;
    const float pad2 = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    for ( int c = 0; c < CPM_DIR_COLUMNS; c++ ) {
        char up[64];
        ui_text_upper ( up, (int) sizeof ( up ), titles[c] );
        const float title_w = ImGui::CalcTextSize ( up ).x;
        col_w[c] = ceilf ( ImMax ( title_w, content[c] ) );
        if ( c == 0 ) col_w[c] = ui_px ( UI_CHECKBOX_SIZE );
        if ( c == 2 ) {
            col_w[c] = 0.0f; /* Name: stretch */
            continue;
        }
        total += col_w[c] + pad2;
    }
    ImGui::PopFont ();
    return total;
}


/**
 * @brief Položky kontextového menu řádku: tytéž akce a povolení jako lišta.
 *
 * @param data Datový model.
 * @param cfg  Konfigurace.
 * @param keys Klíče IGFD session.
 * @pre Uvnitř otevřeného popupu (BeginPopupContextItem); volá se jen mimo zaneprázdnění.
 */
static void render_row_menu ( st_PANEL_CPM_DATA *data, st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys )
{
    const int sel = count_selected ( data );
    for ( int a = 0; a < PANEL_DIR_ACT_COUNT; a++ ) {
        if ( a == PANEL_DIR_ACT_DELETE || a == PANEL_DIR_ACT_ATTRS ) ImGui::Separator ();
        if ( ImGui::MenuItem ( _L ( CPM_ACT_LABELS[a] ), NULL, false, panel_dir_action_enabled ( a, sel, false ) ) ) {
            cpm_run_action ( a, data, cfg, keys );
        }
    }
}


/**
 * @brief Lišta adresáře (K01): akce vlevo, User, filtr a přepínač detailu vpravo.
 *
 * Když se lišta nevejde, zkracuje na ikonu (s povinnou bublinou) v pořadí
 * Attributes... (akce FS), Rename, Put MZF, Get MZF a pak zúží filtr
 * (panel_dir_toolbar_fit()). Když se nevejde ani filtr UI_FILTER_MIN_W,
 * skryje popisek "User" (přejde na začátek bubliny comba) a filtr zúží
 * nejvýš na PANEL_DIR_FILTER_FLOOR_W. Když lišta přetéká i tak (uk při
 * 900x700), zkrátí na ikonu i Delete, Put a Get (poslední stupeň K07), aby
 * přepínač detailu zůstal celý v okně.
 * Přepínač detailu v širokém okně mění `cfg->dir_detail_visible` a hned
 * ukládá konfiguraci, v úzkém mění jen dočasné `dir.detail_narrow_on`.
 *
 * @param data   Datový model.
 * @param cfg    Konfigurace.
 * @param keys   Klíče IGFD session.
 * @param busy   true = akce zakázané (filtr, User a přepínač fungují).
 * @param narrow true = okno je pro detail příliš úzké (panel_dir_detail_narrow()).
 * @param shown  Vstup/výstup: zda je detail zobrazený (přepnutí se projeví hned).
 * @post Po změně filtru nebo usera je viditelnost řádků přepočtená.
 * @post Kurzor stojí PANEL_TOOLBAR_BODY_GAP (16 px) pod spodní hranou lišty (rozhodnutí D6).
 */
static void render_dir_toolbar ( st_PANEL_CPM_DATA *data, st_MZDISK_CONFIG *cfg, const st_CPM_DLG_KEYS *keys,
                                 bool busy, bool narrow, bool *shown )
{
    const int sel = count_selected ( data );
    const float gap = ui_px ( UI_ROW_GAP );
    const float side = ui_px ( UI_CONTROL_H );

    /* šířka levé skupiny s plnými popisky: 7 tlačítek a 2 oddělovače, mezi prvky UI_ROW_GAP */
    float full_w[PANEL_DIR_ACT_COUNT];
    float left_full = 2.0f * ui_border_px () + (float) ( PANEL_DIR_ACT_COUNT + 2 - 1 ) * gap;
    for ( int a = 0; a < PANEL_DIR_ACT_COUNT; a++ ) {
        full_w[a] = ui_button_icon_fit_width ( _L ( CPM_ACT_LABELS[a] ), CPM_ACT_ICONS[a] );
        left_full += full_w[a];
    }
    /* pořadí zkracování K01: akce FS (Attributes...), Rename, Put MZF, Get MZF;
       poslední stupeň (K07, jen když se nevejde ani nejužší filtr): Delete, Put, Get */
    static const int order[7] = { PANEL_DIR_ACT_ATTRS, PANEL_DIR_ACT_RENAME, PANEL_DIR_ACT_PUT_MZF,
                                   PANEL_DIR_ACT_GET_MZF, PANEL_DIR_ACT_DELETE, PANEL_DIR_ACT_PUT,
                                   PANEL_DIR_ACT_GET };
    float saving[7];
    for ( int k = 0; k < 7; k++ ) saving[k] = full_w[order[k]] - side;

    /* položky comba User: "All" a user 0 až 15; šířka comba podle nejdelší přeložené položky
       (měří se písmem, kterým se combo kreslí) */
    static const char *const nums[16] = { "0", "1", "2", "3", "4", "5", "6", "7",
                                          "8", "9", "10", "11", "12", "13", "14", "15" };
    const char *user_items[17];
    user_items[0] = _ ( "All" );
    for ( int u = 0; u < 16; u++ ) user_items[u + 1] = nums[u];
    const float combo_w = ImMax ( ui_px ( CPM_USER_COMBO_W ), ui_combo_fit_width ( user_items, 17 ) );

    /* pravá skupina bez filtru: mezera skupin, "User", combo, mezera před filtrem, mezera a přepínač */
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float user_w = ceilf ( ImGui::CalcTextSize ( _ ( "User" ) ).x );
    ImGui::PopFont ();
    const float right_fixed = ui_px ( UI_TOOLBAR_GROUP_GAP ) + user_w + gap + combo_w + gap + gap + side;
    const st_PANEL_DIR_TOOLBAR_FIT fit = panel_dir_toolbar_fit ( ImGui::GetContentRegionAvail ().x, left_full,
                                                                 saving, 7, 3, right_fixed, ui_px ( CPM_FILTER_W ),
                                                                 ui_px ( UI_FILTER_MIN_W ), user_w + gap,
                                                                 ui_px ( PANEL_DIR_FILTER_FLOOR_W ) );
    bool icon_only[PANEL_DIR_ACT_COUNT] = { false };
    for ( int k = 0; k < fit.icon_only_count && k < 7; k++ ) icon_only[order[k]] = true;

    bool changed = false;
    ui_toolbar_begin ( "cpm_dir_tb" );
    for ( int a = 0; a < PANEL_DIR_ACT_COUNT; a++ ) {
        if ( a == PANEL_DIR_ACT_DELETE || a == PANEL_DIR_ACT_ATTRS ) ui_toolbar_separator ();
        const bool enabled = panel_dir_action_enabled ( a, sel, busy );
        const char *tip = CPM_ACT_TIPS[a] ? _ ( CPM_ACT_TIPS[a] ) : NULL;
        bool pressed;
        if ( icon_only[a] ) {
            /* zkrácené tlačítko: popisek je první věta povinné bubliny */
            char t[256];
            snprintf ( t, sizeof ( t ), "%s%s%s", _ ( CPM_ACT_LABELS[a] ), tip ? "\n" : "", tip ? tip : "" );
            pressed = ui_toolbar_icon_button ( CPM_ACT_LABELS[a], CPM_ACT_ICONS[a], CPM_ACT_FALLBACK[a], enabled, t );
        } else {
            pressed = ui_toolbar_button ( _L ( CPM_ACT_LABELS[a] ), CPM_ACT_ICONS[a], enabled, tip );
        }
        if ( pressed && enabled ) cpm_run_action ( a, data, cfg, keys );
    }

    ui_toolbar_right ();
    /* úzké okno: popisek "User" se skryje a přejde do bubliny comba (panel_dir_toolbar_fit()) */
    if ( !fit.hide_label ) ui_toolbar_text ( _ ( "User" ) );
    ui_toolbar_item ();
    {
        int idx = ( data->filter_user < 0 || data->filter_user > 15 ) ? 0 : data->filter_user + 1;
        ImGui::SetNextItemWidth ( combo_w );
        if ( ui_combo ( "##cpm_user", &idx, user_items, 17 ) ) {
            data->filter_user = ( idx == 0 ) ? -1 : idx - 1;
            changed = true;
        }
        /* bez pevných \n: bublinu zalamuje ui_tooltip() na UI_TOOLTIP_WRAP (D6) */
        const char *user_tip = _ ( "Filters the directory by CP/M user area. The selected user is also the target user for "
                                   "Put, Import and drag and drop. All shows every user, imports go to user 0 and files "
                                   "dropped from a CP/M disk keep their user." );
        if ( fit.hide_label ) {
            char tip[768];
            snprintf ( tip, sizeof ( tip ), "%s\n\n%s", _ ( "User" ), user_tip );
            ui_tooltip ( tip );
        } else {
            ui_tooltip ( user_tip );
        }
    }
    if ( ui_filter_field ( "cpm_filter", data->dir.filter, (int) sizeof ( data->dir.filter ), _ ( "Filter" ),
                           (size_t) data->dir.visible_count, (size_t) data->file_count,
                           fit.filter_w / ui_scale_get () ) ) {
        changed = true;
    }
    bool on = *shown;
    if ( ui_toolbar_icon_toggle ( "cpm_detail", ICON_LC_PANEL_RIGHT, "D", &on, _ ( "Details" ) ) ) {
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

    if ( changed ) panel_cpm_dir_update ( data );
}


/**
 * @brief Detail jednoho vybraného souboru: jméno, velikost v bajtech, Extents, User a atributy (změna se zapíše hned).
 *
 * Po zápisu usera nebo atributů znovu načte adresář a vybere tentýž
 * soubor (panel_cpm_find(), jméno se nemění); když ho filtr usera skryje,
 * zůstane výběr prázdný. Chyba zápisu jde do chybového modálu panelu.
 *
 * @param data     Datový model.
 * @param disc     Otevřený disk.
 * @param is_dirty Příznak neuložených změn session.
 * @param idx      Index vybraného souboru v `files[]`.
 * @pre Uvnitř sloupce detailu (panel_dir_imgui_detail_begin()).
 */
static void render_detail_single ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, int idx )
{
    const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[idx];
    char full[16];
    format_fullname ( f, full, sizeof ( full ) );

    bool mono = UiPushMono ();
    ImGui::TextUnformatted ( full );
    UiPopMono ( mono );

    /* přesné bajty jako detail FSMZ a MRS (KB a bajty v jednom textu si odporovaly, N1) */
    char size[48];
    panel_cpm_size_text ( f->size, true, size, (int) sizeof ( size ) );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( size );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();

    if ( !ui_form_begin ( "cpm_detail_form", NULL, 0 ) ) return;

    ui_form_section ( _ ( "File" ) );
    ui_form_row_wide ();
    char ext_n[16];
    snprintf ( ext_n, sizeof ( ext_n ), "%d", f->extent_count );
    ui_info_row ( _ ( "Extents" ), ext_n, true );

    /* identita souboru pro obnovení výběru po novém načtení */
    char name[9], ext[4];
    snprintf ( name, sizeof ( name ), "%s", f->filename );
    snprintf ( ext, sizeof ( ext ), "%s", f->extension );
    int user_after = f->user;
    bool reload = false;

    ui_form_section ( _ ( "User" ) );
    ui_form_row_wide ();
    {
        static const char *const nums[16] = { "0", "1", "2", "3", "4", "5", "6", "7",
                                              "8", "9", "10", "11", "12", "13", "14", "15" };
        int u = f->user;
        ImGui::SetNextItemWidth ( ImGui::GetContentRegionAvail ().x );
        if ( ui_combo ( "##cpm_detail_user", &u, nums, 16 ) && u != (int) f->user ) {
            const en_MZDSK_RES res = panel_cpm_set_user ( disc, &data->dpb, f, (uint8_t) u );
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                user_after = u;
                reload = true;
            } else {
                data->has_error = true;
                char who[96];
                snprintf ( who, sizeof ( who ), _ ( "%s (user %d)" ), full, (int) f->user );
                snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s: %s", who,
                           _ ( mzdisk_dlg_res_reason ( res ) ) );
            }
        }
    }

    ui_form_section ( _ ( "Attributes" ) );
    ui_form_row_wide ();
    if ( !reload ) {
        static const char *const chips[3] = { "R/O", "SYS", "ARC" };
        bool st[3] = { f->read_only != 0, f->system != 0, f->archived != 0 };
        if ( ui_toggle_chips ( "cpm_detail_attr", chips, st, 3 ) ) {
            uint8_t attrs = 0;
            if ( st[0] ) attrs |= MZDSK_CPM_ATTR_READ_ONLY;
            if ( st[1] ) attrs |= MZDSK_CPM_ATTR_SYSTEM;
            if ( st[2] ) attrs |= MZDSK_CPM_ATTR_ARCHIVED;
            const en_MZDSK_RES res = panel_cpm_set_attrs ( disc, &data->dpb, f, attrs );
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                reload = true;
            } else {
                data->has_error = true;
                char who[96];
                snprintf ( who, sizeof ( who ), _ ( "%s (user %d)" ), full, (int) f->user );
                snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s: %s", who,
                           _ ( mzdisk_dlg_res_reason ( res ) ) );
            }
        }
    }
    ui_form_end ();

    if ( reload ) {
        cpm_reload ( data, disc );
        const int ni = panel_cpm_find ( data, name, ext, user_after );
        if ( ni >= 0 && data->dir.visible[ni] ) panel_dir_select_only ( &data->dir, data->selected, ni );
    }
}


/**
 * @brief Detail výběru více souborů (d3-states B): ikona, počet, součet velikostí
 *        v bajtech (panel_cpm_size_text()) a odkaz na Attributes....
 *
 * @param data Datový model.
 * @param n    Počet vybraných souborů (>= 2).
 * @pre Uvnitř sloupce detailu.
 */
static void render_detail_multi ( const st_PANEL_CPM_DATA *data, int n )
{
    uint64_t total = 0;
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

    panel_cpm_size_text ( total, true, line, (int) sizeof ( line ) );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( line );
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    ImGui::TextWrapped ( "%s", _ ( "Use Attributes... to change the user or attributes of all selected files." ) );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();
}


/**
 * @brief Vykreslí záložku Directory: lišta, pruh zaneprázdnění, tabulka, souhrn, detail a klávesy.
 *
 * Rozvržení podle `d3-dir.spec.md`: pod lištou vlevo tabulka (dětské okno,
 * aby nechala místo souhrnu a detailu), pod ní souhrnný řádek, vpravo
 * sloupec detailu PANEL_DIR_DETAIL_W s mezerou PANEL_DIR_DETAIL_GAP. Řádek
 * se vybírá klikem (Ctrl, Shift), zaškrtávátkem a Ctrl+A; dvojklik = Get,
 * pravé tlačítko = kontextové menu. Drag and drop zdroj (řádek) a cíl
 * (celá plocha tabulky včetně prázdné) beze změny chování.
 *
 * Při `busy` (defragmentace): pod lištou pruh upozornění, akce lišty
 * zakázané, detail v BeginDisabled, dvojklik, kontextové menu, klávesy
 * a drag and drop nic; filtr, User a výběr řádků fungují.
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
static void render_directory_tab ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                    bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                    uint64_t owner_session_id, bool busy, const st_CPM_DLG_KEYS *keys )
{
    /* viditelnost řádků (filtr jména a user oblasti) a invariant "vybrané jsou zobrazené" */
    panel_cpm_dir_update ( data );
    const bool dnd_on = ( owner_session_id != 0 && !busy );

    ui_layout_push ();

    float col_w[CPM_DIR_COLUMNS];
    const float fixed_w = cpm_column_widths ( data, col_w );
    const float scale = ui_scale_get ();
    const bool narrow = panel_dir_detail_narrow ( ImGui::GetContentRegionAvail ().x / scale, fixed_w / scale );
    if ( !narrow ) data->dir.detail_narrow_on = false; /* rozšířené okno: dočasné zapnutí končí */
    bool shown = panel_dir_detail_shown ( cfg->dir_detail_visible, narrow, data->dir.detail_narrow_on );

    render_dir_toolbar ( data, cfg, keys, busy, narrow, &shown );
    if ( busy ) panel_dir_imgui_busy_notice ( "cpm_busy" );

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float summary_h = ui_px ( PANEL_DIR_SUMMARY_H );
    const float detail_w = shown ? ui_px ( PANEL_DIR_DETAIL_W ) + ui_px ( PANEL_DIR_DETAIL_GAP ) : 0.0f;
    float table_w = floorf ( avail.x - detail_w );
    float table_h = floorf ( avail.y - summary_h );
    if ( table_w < 1.0f ) table_w = 1.0f;
    if ( table_h < ui_px ( UI_CONTROL_H ) ) table_h = ui_px ( UI_CONTROL_H );

    const int sel = count_selected ( data );

    /* tabulka nebo prázdný stav v dětském okně pevné velikosti */
    ImGui::BeginChild ( "##cpm_dir_area", ImVec2 ( table_w, table_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        const bool any = data->dir.visible_count > 0;
        /* úzká tabulka: skrýt Ext#, Attr, Size (v tomto pořadí), jméno musí zůstat vidět */
        static const int hide_order[] = { 6, 5, 4 };
        const unsigned hidden = panel_dir_hidden_columns ( table_w, col_w, CPM_DIR_COLUMNS, 2.0f * ui_px ( UI_TOOL_CELL_PAD_X ),
                                                           hide_order, IM_ARRAYSIZE ( hide_order ), ui_px ( PANEL_DIR_NAME_MIN_W ) );
        if ( ui_tool_table_begin_ex ( "cpm_dir", CPM_DIR_COLUMNS, ImGuiTableFlags_NoSavedSettings, any ) ) {
            ImGui::TableSetupColumn ( "##sel", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                      col_w[0] );
            ImGui::TableSetupColumn ( _ ( "User" ), ImGuiTableColumnFlags_WidthFixed, col_w[1] );
            ImGui::TableSetupColumn ( _ ( "Name" ), ImGuiTableColumnFlags_WidthStretch );
            ImGui::TableSetupColumn ( _ ( "Ext" ), ImGuiTableColumnFlags_WidthFixed, col_w[3] );
            ImGui::TableSetupColumn ( _ ( "Size" ), panel_dir_column_flags ( hidden, 4 ), col_w[4] );
            ImGui::TableSetupColumn ( _ ( "Attr" ), panel_dir_column_flags ( hidden, 5 ), col_w[5] );
            ImGui::TableSetupColumn ( _ ( "Ext#" ), panel_dir_column_flags ( hidden, 6 ), col_w[6] );
            ui_tool_table_headers ();
            ImGui::TableSetColumnIndex ( 0 );
            const int sa = ui_select_all_header ( "##cpm_select_all", (size_t) sel, (size_t) data->dir.visible_count );
            if ( sa >= 0 ) panel_dir_select_all ( &data->dir, data->selected, sa == 1 );

            const float row_h = ui_px ( UI_TOOL_ROW_H );
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->dir.visible[i] ) continue;
                const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[i];
                ImGui::PushID ( i );
                ui_tool_table_row ( data->selected[i] );
                panel_dir_imgui_scroll_row ( &data->dir, i );

                /* řádek jako celek: klik, dvojklik, kontextové menu, DnD zdroj */
                const ImVec2 cell = ImGui::GetCursorScreenPos ();
                const bool clicked = ImGui::Selectable ( "##row", false,
                                                         PANEL_ROW_SELECTABLE_FLAGS
                                                         | ImGuiSelectableFlags_AllowOverlap
                                                         | ImGuiSelectableFlags_AllowDoubleClick,
                                                         ImVec2 ( 0.0f, row_h ) );
                if ( clicked ) {
                    if ( !busy && ImGui::IsMouseDoubleClicked ( ImGuiMouseButton_Left ) ) {
                        panel_dir_select_only ( &data->dir, data->selected, i );
                        cpm_run_action ( PANEL_DIR_ACT_GET, data, cfg, keys );
                    } else {
                        panel_dir_imgui_row_click ( &data->dir, data->selected, i );
                    }
                }
                if ( !busy ) {
                    if ( ImGui::IsItemClicked ( ImGuiMouseButton_Right ) ) {
                        panel_dir_context_click ( &data->dir, data->selected, i );
                    }
                    if ( ImGui::BeginPopupContextItem ( "##cpm_row_menu" ) ) {
                        render_row_menu ( data, cfg, keys );
                        ImGui::EndPopup ();
                    }
                }
                if ( dnd_on && ImGui::BeginDragDropSource ( ImGuiDragDropFlags_None ) ) {
                    st_DND_FILE_PAYLOAD payload;
                    dnd_fill_payload ( &payload, owner_session_id, MZDSK_FS_CPM, i, data->selected, data->file_count );
                    ImGui::SetDragDropPayload ( DND_PAYLOAD_FILE, &payload, sizeof ( payload ) );
                    const char *verb = ImGui::GetIO ().KeyCtrl ? _ ( "Move:" ) : _ ( "Copy:" );
                    if ( payload.count > 1 ) {
                        ImGui::Text ( "%s %d %s", verb, payload.count, _ ( "files" ) );
                    } else {
                        ImGui::Text ( "%s %s.%s", verb, f->filename, f->extension );
                    }
                    ImGui::EndDragDropSource ();
                }

                /* zaškrtávátko přes řádek (AllowOverlap): přepne jen svůj řádek */
                ImGui::SetCursorScreenPos ( cell );
                bool cb = data->selected[i];
                if ( ui_checkbox ( "##cb", &cb ) ) {
                    panel_dir_click ( &data->dir, data->selected, i, PANEL_DIR_CLICK_CHECKBOX );
                }

                char buf[24];
                ImGui::TableSetColumnIndex ( 1 );
                snprintf ( buf, sizeof ( buf ), "%d", f->user );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 2 );
                ui_tool_cell_static ( f->filename, UI_COL_TEXT, true, false );
                ImGui::TableSetColumnIndex ( 3 );
                ui_tool_cell_static ( f->extension, UI_COL_TEXT, true, false );
                ImGui::TableSetColumnIndex ( 4 );
                panel_cpm_size_text ( f->size, false, buf, (int) sizeof ( buf ) );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 5 );
                format_attrs ( f, buf );
                /* K10: "-S-" (R/O nebo SYS) jantarově jako dřív, ostatní vedlejší barvou */
                ui_tool_cell_static ( buf, ( f->read_only || f->system ) ? UI_COL_AMBER : UI_COL_TEXT_SECONDARY, true,
                                      false );
                ImGui::TableSetColumnIndex ( 6 );
                snprintf ( buf, sizeof ( buf ), "%d", f->extent_count );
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
                                         _L ( "Put##cpm_empty_put" ), ICON_LC_UPLOAD ) && !busy ) {
                    cpm_run_action ( PANEL_DIR_ACT_PUT, data, cfg, keys );
                }
                ImGui::EndDisabled ();
            } else if ( ui_empty_state_ex ( ICON_LC_SEARCH, _ ( "No files match the filter" ),
                                            _ ( "Clear the filter or choose another user." ),
                                            _L ( "Clear Filter##cpm_clear" ), ICON_LC_X ) ) {
                /* K12: vymaže text filtru i filtr usera */
                data->dir.filter[0] = '\0';
                data->filter_user = -1;
                panel_cpm_dir_update ( data );
            }
        }
    }
    ImGui::EndChild ();

    /* drop cíl přes celou plochu tabulky (i prázdnou) */
    if ( dnd_on ) {
        const ImRect area ( body, ImVec2 ( body.x + table_w, body.y + table_h ) );
        if ( ImGui::BeginDragDropTargetCustom ( area, ImGui::GetID ( "##cpm_dnd_area" ) ) ) {
            const ImGuiPayload *p = ImGui::AcceptDragDropPayload ( DND_PAYLOAD_FILE );
            if ( p && p->DataSize == (int) sizeof ( st_DND_FILE_PAYLOAD ) ) {
                const st_DND_FILE_PAYLOAD *payload = (const st_DND_FILE_PAYLOAD *) p->Data;
                char err[256] = { 0 };
                const bool is_move = ImGui::GetIO ().KeyCtrl;
                /* cílový user: filtr (-1 = auto: zdroj CP/M zachová usera, jinak 0) */
                const en_MZDSK_RES r = dnd_handle_drop ( payload, owner_session_id, is_move, cfg->dnd_dup_mode,
                                                         data->filter_user, err, sizeof ( err ) );
                if ( r != MZDSK_RES_OK ) fprintf ( stderr, "DnD failed: %s\n", err );
                /* drop mohl znovu načíst panely session (mzdisk_session_reload_panels()); viditelnost
                 * a invariant výběru musí platit už ve zbytku tohoto snímku (M2) */
                panel_cpm_dir_update ( data );
            }
            ImGui::EndDragDropTarget ();
        }
    }

    /* souhrnný řádek pod tabulkou (šířka tabulky) */
    ImGui::SetCursorScreenPos ( ImVec2 ( body.x, body.y + table_h ) );
    ImGui::BeginChild ( "##cpm_summary", ImVec2 ( table_w, summary_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        char info[64];
        snprintf ( info, sizeof ( info ), _ ( "Preset %s" ), data->preset_name );
        panel_dir_imgui_summary ( count_selected ( data ), info );
    }
    ImGui::EndChild ();

    /* sloupec detailu vpravo, od horní hrany tabulky k souhrnnému řádku */
    if ( shown ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( body.x + table_w + ui_px ( PANEL_DIR_DETAIL_GAP ), body.y ) );
        if ( panel_dir_imgui_detail_begin ( "##cpm_detail" ) ) {
            ImGui::BeginDisabled ( busy );
            const int n = count_selected ( data );
            const int single = panel_dir_single_selected ( &data->dir, data->selected );
            if ( single >= 0 ) {
                render_detail_single ( data, disc, is_dirty, single );
            } else if ( n > 1 ) {
                render_detail_multi ( data, n );
            } else {
                panel_dir_imgui_detail_empty ();
            }
            ImGui::EndDisabled ();
        }
        panel_dir_imgui_detail_end ();
    }

    ui_layout_pop ();

    /* klávesy adresáře: jen ve fokusovaném okně bez aktivního prvku, mimo modál a popup */
    switch ( panel_dir_imgui_key ( busy ) ) {
        case PANEL_DIR_KEY_DELETE:
            cpm_run_action ( PANEL_DIR_ACT_DELETE, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_RENAME:
            cpm_run_action ( PANEL_DIR_ACT_RENAME, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_SELECT_ALL:
            panel_dir_select_all ( &data->dir, data->selected, true );
            break;
        default:
            break;
    }
}


/* =========================================================================
 * Get a Get MZF
 * ========================================================================= */

/** @brief Odkud a jak Get čte; platí jen během snímku. */
struct st_CPM_GET_CTX {
    st_PANEL_CPM_DATA *data;                /**< Model panelu. */
    st_MZDSK_DISC *disc;                    /**< Otevřený disk. */
    uint64_t session_id;                    /**< Okno panelu. */
    mzdisk_target_check_cb check;           /**< Kontrola cíle; NULL = bez kontroly. */
    bool mzf;                               /**< true = MZF, false = surová data. */
    const st_PANEL_CPM_MZF_EXPORT *opts;    /**< Volby MZF; jen při `mzf`. */
};


/** @brief Jméno cílového souboru: "NAME.EXT", u MZF s příponou ".mzf" (panel_bulk_get_name_cb). */
static void cpm_get_name ( void *ctx, int idx, char *out, int size )
{
    const st_CPM_GET_CTX *c = (const st_CPM_GET_CTX *) ctx;
    char fname[16];
    format_fullname ( &c->data->files[idx], fname, sizeof ( fname ) );
    snprintf ( out, (size_t) size, "%s%s", fname, c->mzf ? ".mzf" : "" );
}


/** @brief Zapíše soubor do počítače; cíl už ověřil panel_bulk_get_one() (panel_bulk_get_write_cb). */
static const char *cpm_get_write ( void *ctx, int idx, const char *path )
{
    st_CPM_GET_CTX *c = (st_CPM_GET_CTX *) ctx;

    const st_MZDSK_CPM_FILE_INFO_EX *file = &c->data->files[idx];
    const st_PANEL_CPM_BULK_GET *b = &c->data->bulk_get;
    en_MZDSK_RES res;
    if ( c->mzf ) res = panel_cpm_get_file_mzf_ex ( c->disc, &c->data->dpb, file, path, c->opts );
    else if ( b->shared_buf )
        res = panel_cpm_get_file_with_buffer ( c->disc, &c->data->dpb, file, path, b->shared_buf, b->shared_buf_size );
    else res = panel_cpm_get_file ( c->disc, &c->data->dpb, file, path );
    return ( res == MZDSK_RES_OK ) ? NULL : mzdisk_dlg_res_reason ( res );
}


/**
 * @brief Zdroj hromadného Get nad adresářem panelu.
 * @param c   Kontext (musí přežít použití zdroje).
 * @param cfg Konfigurace (režim existujícího souboru).
 * @return Naplněný zdroj.
 */
static st_PANEL_BULK_GET_SRC cpm_get_src ( st_CPM_GET_CTX *c, const st_MZDISK_CONFIG *cfg )
{
    return { c->data->file_count, c->data->selected, cfg->export_dup_mode, cpm_get_name, cpm_get_write, c,
             c->check, c->session_id };
}


/**
 * @brief Ukončí hromadný Get: chyby do modálu panelu, uvolní sdílený buffer.
 * @param data Model panelu.
 */
static void cpm_bulk_get_finish ( st_PANEL_CPM_DATA *data )
{
    st_PANEL_CPM_BULK_GET *b = &data->bulk_get;
    if ( panel_bulk_get_finish ( &b->run, b->is_mzf ? _ ( "Export MZF" ) : _ ( "Export" ), data->error_msg,
                                 (int) sizeof ( data->error_msg ) ) > 0 ) {
        data->has_error = true;
        fprintf ( stderr, "CP/M %s\n", data->error_msg );
    }
    free ( b->shared_buf );
    b->shared_buf = NULL;
}


/**
 * @brief Get výběru: jeden soubor do zvolené cesty, víc souborů do složky.
 * @param c    Kontext; u MZF i volby.
 * @param cfg  Konfigurace (režim existujícího souboru).
 * @param file Zvolený cílový soubor (jeden vybraný; přepis potvrdil souborový dialog).
 * @param dir  Zvolená složka (víc vybraných).
 */
static void cpm_get_selected ( st_CPM_GET_CTX *c, const st_MZDISK_CONFIG *cfg, const char *file, const char *dir )
{
    st_PANEL_CPM_DATA *data = c->data;
    const st_PANEL_BULK_GET_SRC src = cpm_get_src ( c, cfg );
    if ( count_selected ( data ) == 1 ) {
        for ( int i = 0; i < data->file_count; i++ ) {
            if ( !data->selected[i] ) continue;
            const char *reason = panel_bulk_get_one ( &src, i, file );
            if ( reason ) {
                char name[PANEL_BULK_GET_NAME_MAX];
                cpm_get_name ( c, i, name, (int) sizeof ( name ) );
                snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s: %s", name, _ ( reason ) );
                data->has_error = true;
            }
            break;
        }
        return;
    }

    st_PANEL_CPM_BULK_GET *b = &data->bulk_get;
    free ( b->shared_buf );
    b->shared_buf = NULL;
    b->is_mzf = c->mzf;
    if ( c->mzf ) {
        b->mzf_opts = *c->opts;
    } else {
        /* společný buffer čtení (audit M-36); bez něj si ho alokuje každý soubor sám */
        b->shared_buf_size = panel_cpm_get_file_buffer_size ( &data->dpb );
        if ( b->shared_buf_size > 0 ) b->shared_buf = (uint8_t *) malloc ( b->shared_buf_size );
    }
    if ( panel_bulk_get_start ( &b->run, &src, dir ) ) cpm_bulk_get_finish ( data );
}


/* =========================================================================
 * Popupy a dialogy (sdílené)
 * ========================================================================= */

/**
 * @brief Předá soubory Put do importu session s dotazem při existujícím jméně.
 *
 * Volá dnd_import_files() v režimu Ask (bug 2026-12-14-013); přenačtení panelů,
 * příznak změn, stavový řádek a chybový modál řeší import. Prázdný seznam nic nedělá.
 *
 * @param owner_session_id Id session panelu (cíl).
 * @param items            Položky importu.
 */
static void cpm_import ( uint64_t owner_session_id, const std::vector<st_DND_IMPORT_ITEM> &items )
{
    if ( items.empty () ) return;
    char err[256];
    if ( dnd_import_files ( owner_session_id, items.data (), (int) items.size (), MZDSK_EXPORT_DUP_ASK, err,
                            sizeof ( err ) ) != MZDSK_RES_OK ) {
        fprintf ( stderr, "CP/M Put: %s\n", err );
    }
}


/**
 * @brief Zpracuje souborové dialogy IGFD panelu (Get, Put, Get MZF, Put MZF) a modály MZF exportu a Put as.
 *
 * Dialogy se zobrazují jen pod klíči session (`keys`), takže dialog
 * otevřený v jednom okně se neukáže v jiném okně se stejným FS. Put (hromadný
 * i Put file as) zapisuje přes import session cpm_import() s dotazem při
 * existujícím jméně; přenačtení adresáře a příznak změn řeší import. Get
 * do souboru otevřeného v některém okně se odmítne.
 *
 * @param data     Datový model panelu.
 * @param disc     Otevřený disk.
 * @param cfg      Konfigurace (poslední adresáře, režim duplicit).
 * @param keys     Klíče IGFD session.
 * @param owner_session_id Id session panelu (cíl Put).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void process_dialogs ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                              st_MZDISK_CONFIG *cfg,
                              const st_CPM_DLG_KEYS *keys, uint64_t owner_session_id, mzdisk_target_check_cb check )
{
    /* Get dialog */
    if ( mzdisk_file_dialog_display ( keys->get, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            st_CPM_GET_CTX gc = { data, disc, owner_session_id, check, false, nullptr };
            cpm_get_selected ( &gc, cfg, ImGuiFileDialog::Instance ()->GetFilePathName ().c_str (),
                               ImGuiFileDialog::Instance ()->GetCurrentPath ().c_str () );

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_get_dir, dir.c_str (), sizeof ( cfg->last_get_dir ) - 1 );
            cfg->last_get_dir[sizeof ( cfg->last_get_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Put dialog - po vybrání jednoho souboru otevře "Put file as..." popup
       pro striktní validaci jména. Multi-select použije tolerantní cestu:
       parse_cpm_name, platná jména jdou do cpm_import() (dotaz při existujícím
       jméně), neplatná hlásí chybový modál panelu. */
    if ( mzdisk_file_dialog_display ( keys->put, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            auto selection = mzdisk_file_dialog_selection (); /* i jméno napsané v poli (bug 2026-12-15-002) */

            if ( selection.size () == 1 ) {
                /* Jediný soubor -> otevřít dialog s validací. */
                auto it = selection.begin ();
                strncpy ( data->dlg.put_as.src_path, it->second.c_str (),
                          sizeof ( data->dlg.put_as.src_path ) - 1 );
                data->dlg.put_as.src_path[sizeof ( data->dlg.put_as.src_path ) - 1] = '\0';

                /* Předvyplnit target name z basename souboru. */
                const char *bname = strrchr ( it->first.c_str (), '/' );
                if ( !bname ) bname = strrchr ( it->first.c_str (), '\\' );
                if ( bname ) bname++; else bname = it->first.c_str ();
                strncpy ( data->dlg.put_as.target_buf, bname,
                          sizeof ( data->dlg.put_as.target_buf ) - 1 );
                data->dlg.put_as.target_buf[sizeof ( data->dlg.put_as.target_buf ) - 1] = '\0';

                data->dlg.put_as.is_mzf = false;
                data->dlg.put_as.auto_truncate = false;
                /* Výchozí target user: pokud filter je konkrétní, použij ho;
                   jinak (all) předvyplň 0. */
                data->dlg.put_as.target_user = ( data->filter_user >= 0 )
                                        ? data->filter_user : 0;
                data->dlg.put_as.open = true;
            } else {
                /* Multi-select -> tolerantní bulk put; platná jména jdou do importu s dotazem
                   při existujícím jméně (bug 2026-12-14-013), neplatná hlásí panel. */
                std::vector<st_DND_IMPORT_ITEM> items;
                char errors[512] = "";
                int err_len = 0;

                for ( auto &sel : selection ) {
                    const char *bname = strrchr ( sel.first.c_str (), '/' );
                    if ( !bname ) bname = strrchr ( sel.first.c_str (), '\\' );
                    if ( bname ) bname++; else bname = sel.first.c_str ();

                    char name[9], ext[4];
                    if ( !parse_cpm_name ( bname, name, ext ) ) {
                        (void) mzdisk_dlg_append_line ( errors, sizeof ( errors ), &err_len,
                                                        "%s: %s\n", bname, _ ( "Invalid CP/M name" ) );
                        continue;
                    }

                    /* Multi-file put (Import batch) jde vždy do user oblasti
                       určené filtrem - při filter=all (-1) do user 0. */
                    uint8_t batch_user = ( data->filter_user >= 0 )
                                         ? (uint8_t) data->filter_user : 0;
                    st_DND_IMPORT_ITEM it;
                    memset ( &it, 0, sizeof ( it ) );
                    it.kind = DND_IMPORT_RAW_NAMED;
                    snprintf ( it.path, sizeof ( it.path ), "%s", sel.second.c_str () );
                    snprintf ( it.name, sizeof ( it.name ), "%s", name );
                    snprintf ( it.ext, sizeof ( it.ext ), "%s", ext );
                    it.cpm_user = batch_user;
                    items.push_back ( it );
                }

                cpm_import ( owner_session_id, items );
                if ( err_len > 0 ) {
                    data->has_error = true;
                    strncpy ( data->error_msg, errors, sizeof ( data->error_msg ) - 1 );
                    data->error_msg[sizeof ( data->error_msg ) - 1] = '\0';
                }
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_put_dir, dir.c_str (), sizeof ( cfg->last_put_dir ) - 1 );
            cfg->last_put_dir[sizeof ( cfg->last_put_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* #15 MZF Export Options (buňka D, ui_hex_field); stav je per panel (data->mzf_export) */
    {
        st_PANEL_CPM_MZF_EXPORT *mo = &data->mzf_export;
        const char *labels[3] = { _ ( "File type" ), _ ( "Exec address" ), _ ( "Load address" ) };
        if ( mzdisk_dlg_form_begin ( "cpm_mzf_opts", &mo->show_opts, _ ( "MZF Export Options" ), labels, 3, 0.0f ) ) {
            unsigned int v = (unsigned int) mo->ftype & 0xFF;
            ui_form_row ( labels[0] );
            if ( ui_hex_field ( "##mzf_ftype_hex", &v, 2 ) ) mo->ftype = (int) v;
            ui_form_hint ( "(0x22 default)" );
            v = (unsigned int) mo->exec_addr & 0xFFFF;
            ui_form_row ( labels[1] );
            if ( ui_hex_field ( "##mzf_exec", &v, 4 ) ) mo->exec_addr = (int) v;
            /* Load address platí pro všechny ftype */
            v = (unsigned int) mo->strt_addr & 0xFFFF;
            ui_form_row ( labels[2] );
            if ( ui_hex_field ( "##mzf_strt", &v, 4 ) ) mo->strt_addr = (int) v;

            /* Encode attrs - jen pro ftype 0x22 (konvence SOKODI CMT.COM) */
            const bool is_cpm_ic = ( mo->ftype == 0x22 );
            ui_form_row_nolabel ();
            ImGui::BeginDisabled ( !is_cpm_ic );
            (void) ui_checkbox ( _L ( "Encode CP/M attrs" ), &mo->encode_attrs );
            ImGui::EndDisabled ();
            ui_form_hint ( "(0x22 only)" );

            if ( mzdisk_dlg_form_end ( NULL, _L ( "Export.." ), true, false ) == 1 ) {
                mo->open_file_dlg = true;
            }
        }
    }

    /* Po potvrzení options otevřít file dialog.
       Single-select: file picker s předvyplněným jménem a ConfirmOverwrite.
       Multi-select: directory picker - do zvoleného adresáře se bulk uloží
       `<fname>.mzf` pro každý vybraný soubor. */
    if ( data->mzf_export.open_file_dlg ) {
        data->mzf_export.open_file_dlg = false;
        int mzf_sel_count = count_selected ( data );
        IGFD::FileDialogConfig config;
        config.countSelectionMax = 1;
        config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
        config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );
        if ( mzf_sel_count == 1 ) {
            config.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( data->selected[i] ) {
                    char fname[16];
                    format_fullname ( &data->files[i], fname, sizeof ( fname ) );
                    char mzfname[20];
                    std::snprintf ( mzfname, sizeof ( mzfname ), "%s.mzf", fname );
                    mzdisk_fs_safe_name ( mzfname, sizeof ( mzfname ) );
                    config.fileName = mzfname;
                    break;
                }
            }
            mzdisk_places_before_open ();
            ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_mzf, _ ( "Export to MZF" ), ".mzf", config );
        } else {
            mzdisk_places_before_open ();
            ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_mzf, _ ( "Export MZFs to directory" ), nullptr, config );
        }
    }

    /* Get MZF file dialog.
       Single: file picker → přímý export do zvoleného souboru.
       Multi:  výběr složky, hromadný Get. */
    if ( mzdisk_file_dialog_display ( keys->get_mzf, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            st_CPM_GET_CTX gc = { data, disc, owner_session_id, check, true, &data->mzf_export };
            cpm_get_selected ( &gc, cfg, ImGuiFileDialog::Instance ()->GetFilePathName ().c_str (),
                               ImGuiFileDialog::Instance ()->GetCurrentPath ().c_str () );

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_get_dir, dir.c_str (), sizeof ( cfg->last_get_dir ) - 1 );
            cfg->last_get_dir[sizeof ( cfg->last_get_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Put MZF dialog (CPM-IC import) - analogicky k Put: single-select
       otevře "Put as..." popup, multi-select tolerantní bulk put. */
    if ( mzdisk_file_dialog_display ( keys->put_mzf, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            auto selection = mzdisk_file_dialog_selection (); /* i jméno napsané v poli (bug 2026-12-15-002) */

            if ( selection.size () == 1 ) {
                auto it = selection.begin ();
                strncpy ( data->dlg.put_as.src_path, it->second.c_str (),
                          sizeof ( data->dlg.put_as.src_path ) - 1 );
                data->dlg.put_as.src_path[sizeof ( data->dlg.put_as.src_path ) - 1] = '\0';

                /* Resetovat charset na EU default a pokusit se odvodit jméno
                   z MZF hlavičky. Při neúspěchu fallback na basename bez .mzf. */
                data->dlg.put_as.charset = MZF_NAME_ASCII_EU;
                bool derived = cpm_derive_name_from_mzf ( data->dlg.put_as.src_path,
                    data->dlg.put_as.charset, data->dlg.put_as.target_buf,
                    sizeof ( data->dlg.put_as.target_buf ) );

                if ( !derived ) {
                    const char *bname = strrchr ( it->first.c_str (), '/' );
                    if ( !bname ) bname = strrchr ( it->first.c_str (), '\\' );
                    if ( bname ) bname++; else bname = it->first.c_str ();
                    strncpy ( data->dlg.put_as.target_buf, bname,
                              sizeof ( data->dlg.put_as.target_buf ) - 1 );
                    data->dlg.put_as.target_buf[sizeof ( data->dlg.put_as.target_buf ) - 1] = '\0';
                    size_t tlen = strlen ( data->dlg.put_as.target_buf );
                    if ( tlen > 4 && strcasecmp ( data->dlg.put_as.target_buf + tlen - 4, ".mzf" ) == 0 ) {
                        data->dlg.put_as.target_buf[tlen - 4] = '\0';
                    }
                }

                data->dlg.put_as.is_mzf = true;
                data->dlg.put_as.auto_truncate = false;
                data->dlg.put_as.target_user = ( data->filter_user >= 0 )
                                        ? data->filter_user : 0;
                data->dlg.put_as.open = true;
            } else {
                /* hromadný Put MZF: jméno z hlavičky, dotaz při existujícím jméně (bug 2026-12-14-013) */
                std::vector<st_DND_IMPORT_ITEM> items;
                for ( auto &sel : selection ) {
                    st_DND_IMPORT_ITEM it;
                    memset ( &it, 0, sizeof ( it ) );
                    it.kind = DND_IMPORT_MZF;
                    snprintf ( it.path, sizeof ( it.path ), "%s", sel.second.c_str () );
                    it.cpm_user = ( data->filter_user >= 0 ) ? (uint8_t) data->filter_user : 0;
                    items.push_back ( it );
                }
                cpm_import ( owner_session_id, items );
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_put_dir, dir.c_str (), sizeof ( cfg->last_put_dir ) - 1 );
            cfg->last_put_dir[sizeof ( cfg->last_put_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* === #16 "Put file as..." (buňka D, chyba validace v patičce) ===
     * Stav je v data->dlg.put_as: kreslí panel, jehož dlg dialog vyvolal. */
    {
        const char *labels[4] = { _ ( "Source file" ), _ ( "Target name" ), _ ( "User" ),
                                  _ ( "MZF fname charset" ) };
        const int label_count = data->dlg.put_as.is_mzf ? 4 : 3;
        const char *cs_items[2] = { "EU (MZ-700/800)", "JP (MZ-1500)" };
        /* nejmenší šířka pole jména jako v modálu Rename (MZDISK_DLG_RENAME_FIELD_W v dialogs_imgui.cpp) */
        float need = ui_px ( 200.0f );
        if ( data->dlg.put_as.open ) {
            float pw = 0.0f;
            {
                UiMonoFontScope mono;
                pw = ImGui::CalcTextSize ( data->dlg.put_as.src_path ).x;
            }
            if ( pw > ui_px ( UI_CONFIRM_WRAP ) ) pw = ui_px ( UI_CONFIRM_WRAP );
            if ( pw > need ) need = pw;
            if ( data->dlg.put_as.is_mzf ) {
                const float cw = ui_combo_fit_width ( cs_items, 2 );
                if ( cw > need ) need = cw;
            }
        }
        if ( mzdisk_dlg_form_begin ( "cpm_put_as", &data->dlg.put_as.open, _ ( "Put file as..." ), labels,
                                     label_count, need ) ) {
            const bool appearing = ImGui::IsWindowAppearing ();

            /* zdrojový soubor: cesta jen pro čtení, zalomená na šířku sloupce prvků */
            ui_form_row ( labels[0] );
            ImGui::PushStyleColor ( ImGuiCol_Text, UI_COL_TEXT_SECONDARY );
            ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + ui_form_control_width () );
            {
                UiMonoFontScope mono;
                ImGui::TextUnformatted ( data->dlg.put_as.src_path );
            }
            ImGui::PopTextWrapPos ();
            ImGui::PopStyleColor ();

            /* Přepočítat validaci pro každý frame (po event změny textu). */
            char tmp_name[9], tmp_ext[4];
            data->dlg.put_as.last_err = mzdsk_validate_83_name ( data->dlg.put_as.target_buf,
                MZDSK_NAMEVAL_FLAVOR_CPM, tmp_name, tmp_ext, &data->dlg.put_as.bad_char );

            const bool is_valid = ( data->dlg.put_as.last_err == MZDSK_NAMEVAL_OK );
            const bool length_only = ( data->dlg.put_as.last_err == MZDSK_NAMEVAL_NAME_TOO_LONG
                                    || data->dlg.put_as.last_err == MZDSK_NAMEVAL_EXT_TOO_LONG );

            /* Fokus a select-all buď při prvním zobrazení dialogu, nebo po změně
               charset roletky (uživatel typicky chce celé jméno přepsat). */
            ui_form_row ( labels[1] );
            ImGuiInputTextFlags input_flags = ImGuiInputTextFlags_EnterReturnsTrue;
            if ( appearing || data->dlg.put_as.refocus_name ) {
                ImGui::SetKeyboardFocusHere ();
                input_flags |= ImGuiInputTextFlags_AutoSelectAll;
                data->dlg.put_as.refocus_name = false;
            }
            bool enter_pressed = false;
            {
                UiMonoFontScope mono;
                enter_pressed = ImGui::InputText ( "##cpm_put_target", data->dlg.put_as.target_buf,
                                                   sizeof ( data->dlg.put_as.target_buf ), input_flags );
            }
            ui_form_hint ( _ ( "Hint: 8 chars max for name, 3 for ext." ) );

            /* cílový user (0-15) */
            ui_form_row ( labels[2] );
            {
                static const char *const user_items[16] = {
                    "0", "1", "2", "3", "4", "5", "6", "7",
                    "8", "9", "10", "11", "12", "13", "14", "15"
                };
                int u_idx = data->dlg.put_as.target_user;
                if ( u_idx < 0 ) u_idx = 0;
                if ( u_idx > 15 ) u_idx = 15;
                if ( ui_combo ( "##cpm_put_user", &u_idx, user_items, 16 ) ) {
                    data->dlg.put_as.target_user = u_idx;
                }
            }

            /* Varianta Sharp MZ znakové sady pro odvození jména z MZF hlavičky.
               Zobrazuje se jen pro Put MZF (raw put žádnou konverzi nepotřebuje).
               Po změně se jméno přegeneruje a v dalším frame se zaostří + vybere,
               aby ho uživatel mohl rovnou přepsat. */
            if ( data->dlg.put_as.is_mzf ) {
                ui_form_row ( labels[3] );
                int cs_idx = ( data->dlg.put_as.charset == MZF_NAME_ASCII_JP ) ? 1 : 0;
                if ( ui_combo ( "##cpm_put_charset", &cs_idx, cs_items, 2 ) ) {
                    data->dlg.put_as.charset = ( cs_idx == 1 )
                        ? MZF_NAME_ASCII_JP : MZF_NAME_ASCII_EU;
                    /* Přegenerovat jméno z MZF hlavičky s novou variantou.
                       Při neúspěchu nech stávající buffer beze změny. */
                    cpm_derive_name_from_mzf ( data->dlg.put_as.src_path,
                        data->dlg.put_as.charset, data->dlg.put_as.target_buf,
                        sizeof ( data->dlg.put_as.target_buf ) );
                    data->dlg.put_as.refocus_name = true;
                }
            }

            ui_form_row_nolabel ();
            (void) ui_checkbox ( _L ( "Auto-truncate on overflow" ), &data->dlg.put_as.auto_truncate );

            /* chyba validace v patičce; OK povolen pokud: validní jméno, NEBO (auto_truncate && jen délka) */
            char err_msg[128] = "";
            if ( !is_valid ) {
                cpm_put_format_error ( data->dlg.put_as.last_err, data->dlg.put_as.bad_char, err_msg, sizeof ( err_msg ) );
            }
            const bool ok_enabled = is_valid || ( data->dlg.put_as.auto_truncate && length_only );
            const int pr = mzdisk_dlg_form_end ( err_msg, _L ( "OK##cpm_put_ok" ), ok_enabled, enter_pressed );

            if ( pr == 0 ) {
                data->dlg.put_as.src_path[0] = '\0';
            } else if ( pr == 1 ) {
                char final_name[9], final_ext[4];
                if ( is_valid ) {
                    strncpy ( final_name, tmp_name, sizeof ( final_name ) );
                    strncpy ( final_ext, tmp_ext, sizeof ( final_ext ) );
                } else {
                    /* length_only + auto_truncate: zkrátíme ručně. */
                    cpm_truncate_name ( data->dlg.put_as.target_buf, final_name, final_ext );
                }

                /* zápis přes import: existující jméno vyvolá dotaz jako drag and drop (bug 2026-12-14-013) */
                st_DND_IMPORT_ITEM it;
                memset ( &it, 0, sizeof ( it ) );
                it.kind = data->dlg.put_as.is_mzf ? DND_IMPORT_MZF_NAMED : DND_IMPORT_RAW_NAMED;
                snprintf ( it.path, sizeof ( it.path ), "%s", data->dlg.put_as.src_path );
                snprintf ( it.name, sizeof ( it.name ), "%s", final_name );
                snprintf ( it.ext, sizeof ( it.ext ), "%s", final_ext );
                it.cpm_user = (uint8_t) ( data->dlg.put_as.target_user & 0x0F );
                cpm_import ( owner_session_id, std::vector<st_DND_IMPORT_ITEM> ( 1, it ) );

                data->dlg.put_as.src_path[0] = '\0';
            }
        }
    }
}


/**
 * @brief Zpracuje modální popupy panelu: Delete (#17), Rename (#18), Attributes..., dotaz bulk Get (#14) a chybu (#19).
 *
 * Delete, Rename, dotaz bulk Get i chyba mají stav per panel (`data->dlg`,
 * `data->bulk_get`, `data->has_error`): modál se kreslí v okně svého panelu.
 *
 * @param data     Datový model panelu.
 * @param disc     Otevřený disk.
 * @param is_dirty Příznak neuložených změn session (nastaví se po změně disku).
 * @param cfg      Konfigurace (režim duplicit bulk Get).
 * @param owner_session_id Id session panelu (kontrola cíle Get).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void process_popups ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty,
                              st_MZDISK_CONFIG *cfg, uint64_t owner_session_id, mzdisk_target_check_cb check )
{
    /* #17 Delete N files (buňka F) - stav je v data->dlg.
       s_del_names je jen pomocný buffer renderu (plní se každý snímek před modálem, nenese stav). */
    {
        static char s_del_names[PANEL_CPM_MAX_FILES][PANEL_CPM_DEL_NAME_MAX];
        const char *del_items[PANEL_CPM_MAX_FILES];
        int del_count = 0;
        if ( data->dlg.pending_delete ) {
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->selected[i] ) continue;
                char fn[16];
                format_fullname ( &data->files[i], fn, sizeof ( fn ) );
                /* ořez jen po celých znacích UTF-8 (překlad "user" bývá delší než anglický) */
                int name_len = 0;
                s_del_names[del_count][0] = '\0';
                (void) mzdisk_dlg_append_line ( s_del_names[del_count], sizeof ( s_del_names[0] ), &name_len,
                                                _ ( "%s (user %d)" ), fn, (int) data->files[i].user );
                del_items[del_count] = s_del_names[del_count];
                del_count++;
            }
        }
        char del_title[64];
        snprintf ( del_title, sizeof ( del_title ), ngettext ( "Delete %d file?", "Delete %d files?", del_count ),
                   del_count );
        if ( mzdisk_dlg_confirm_list ( "cpm_delete", &data->dlg.pending_delete, del_title, del_items, del_count,
                                       _L ( "Delete" ) ) == 1 ) {
            const int attempted = count_selected ( data );
            /* chybová hláška: řádek s vlastním důvodem pro každý soubor, který se smazat nepodařilo */
            char errors[512] = "";
            const int failed = panel_cpm_delete_selected ( data, disc, NULL, errors, (int) sizeof ( errors ) );

            if ( failed < attempted ) {
                *is_dirty = true;
                cpm_reload ( data, disc );
            }
            if ( errors[0] ) {
                data->has_error = true;
                strncpy ( data->error_msg, errors, sizeof ( data->error_msg ) - 1 );
            }
        }
    }

    /* #18 Rename (buňka D) - stav je v data->dlg */
    {
        const bool idx_ok = ( data->dlg.rename_index >= 0 && data->dlg.rename_index < data->file_count );
        /* soubor mezitím zmizel (reload): nic k přejmenování */
        if ( !idx_ok ) data->dlg.pending_rename = false;
        char cur_name[16] = "";
        if ( idx_ok ) {
            const st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[data->dlg.rename_index];
            snprintf ( cur_name, sizeof ( cur_name ), "%s.%s", f->filename, f->extension );
        }
        const int rr = mzdisk_dlg_rename ( "cpm_rename", &data->dlg.pending_rename, cur_name, _ ( "New name (NAME.EXT)" ),
                                           data->dlg.rename_buf, (int) sizeof ( data->dlg.rename_buf ), NULL );
        if ( rr == 1 && idx_ok ) {
            st_MZDSK_CPM_FILE_INFO_EX *f = &data->files[data->dlg.rename_index];
            char new_name[9], new_ext[4];
            if ( parse_cpm_name ( data->dlg.rename_buf, new_name, new_ext ) ) {
                en_MZDSK_RES res = panel_cpm_rename_file ( disc, &data->dpb, f, new_name, new_ext );
                if ( res == MZDSK_RES_OK ) {
                    *is_dirty = true;
                    const int user = f->user;
                    cpm_reload ( data, disc );
                    /* přejmenovaný soubor zůstane vybraný (indexy se po načtení mění) */
                    const int ni = panel_cpm_find ( data, new_name, new_ext, user );
                    if ( ni >= 0 && data->dir.visible[ni] ) panel_dir_select_only ( &data->dir, data->selected, ni );
                } else {
                    data->has_error = true;
                    snprintf ( data->error_msg, sizeof ( data->error_msg ),
                               "%s: %s", data->dlg.rename_buf, _ ( mzdisk_dlg_res_reason ( res ) ) );
                }
            } else {
                data->has_error = true;
                snprintf ( data->error_msg, sizeof ( data->error_msg ),
                           "%s: %s", _ ( "Invalid CP/M name" ), data->dlg.rename_buf );
            }
        }
        if ( rr != -1 ) data->dlg.rename_index = -1;
    }

    /* Attributes... (d3-states E): hromadná změna usera a atributů, výběr >= 2 (K08) */
    {
        st_PANEL_CPM_ATTR_FORM *af = &data->dlg.attr;
        const int n = count_selected ( data );
        /* výběr mezitím zmizel (nové načtení): nic ke změně */
        if ( af->open && n < 1 ) af->open = false;
        const char *labels[4] = { _ ( "User" ), _ ( "Read-only" ), _ ( "System" ), _ ( "Archive" ) };
        const char *tri[3] = { _ ( "Keep" ), _ ( "Set" ), _ ( "Clear" ) };
        static const char *const nums[16] = { "0", "1", "2", "3", "4", "5", "6", "7",
                                              "8", "9", "10", "11", "12", "13", "14", "15" };
        const char *users[17];
        users[0] = _ ( "Keep" );
        for ( int u = 0; u < 16; u++ ) users[u + 1] = nums[u];
        const float need = ImMax ( ui_segmented_fit_width ( tri, 3 ), ui_combo_fit_width ( users, 17 ) );
        if ( mzdisk_dlg_form_begin ( "cpm_attrs", &af->open, _ ( "Attributes" ), labels, 4, need ) ) {
            char sentence[96];
            snprintf ( sentence, sizeof ( sentence ),
                       ngettext ( "Change attributes of %d file.", "Change attributes of %d files.", n ), n );
            ui_form_row_wide ();
            ImGui::TextUnformatted ( sentence );
            int uidx = ( af->user >= 0 && af->user <= 15 ) ? af->user + 1 : 0;
            ui_form_row ( labels[0] );
            if ( ui_combo ( "##cpm_attrs_user", &uidx, users, 17 ) ) af->user = uidx - 1;
            ui_form_row ( labels[1] );
            (void) ui_segmented ( "##cpm_attrs_ro", tri, 3, &af->ro );
            ui_form_row ( labels[2] );
            (void) ui_segmented ( "##cpm_attrs_sys", tri, 3, &af->sys );
            ui_form_row ( labels[3] );
            (void) ui_segmented ( "##cpm_attrs_arc", tri, 3, &af->arc );
            if ( mzdisk_dlg_form_end ( NULL, _L ( "Apply##cpm_attrs" ), true, false ) == 1 ) {
                char err[1024] = "";
                int writes = 0;
                const int failed = panel_cpm_apply_attr_form ( data, disc, af, &writes, err, (int) sizeof ( err ) );
                /* příznak změny podle skutečných zápisů (i když u všech souborů něco selhalo) */
                if ( writes > 0 ) *is_dirty = true;
                if ( failed > 0 ) {
                    data->has_error = true;
                    snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", err );
                }
            }
        }
    }

    /* #14 dotaz bulk Get - musí být PŘED chybou, aby se nepřekrývaly. */
    {
        st_CPM_GET_CTX gc = { data, disc, owner_session_id, check, data->bulk_get.is_mzf, &data->bulk_get.mzf_opts };
        const st_PANEL_BULK_GET_SRC src = cpm_get_src ( &gc, cfg );
        if ( panel_bulk_get_ask ( "cpm_bulk_get_ask", &data->bulk_get.run, &src ) ) cpm_bulk_get_finish ( data );
    }

    /* #19 chyba operace (MM, bez řádku File); stav je per panel */
    (void) mzdisk_dlg_message ( "cpm_error", &data->has_error, _ ( "Error" ), data->error_msg );
}


/* =========================================================================
 * Hlavní render funkce
 * ========================================================================= */

extern "C" void panel_cpm_render ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                    bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                    uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check )
{
    if ( !data || !data->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No CP/M directory data." ) );
        return;
    }

    st_CPM_DLG_KEYS keys;
    cpm_dlg_keys_init ( &keys, owner_session_id );

    render_directory_tab ( data, disc, is_dirty, cfg, owner_session_id, busy, &keys );

    /* popupy a dialogy jsou na úrovni okna, za obsahem */
    process_popups ( data, disc, is_dirty, cfg, owner_session_id, check );
    process_dialogs ( data, disc, cfg, &keys, owner_session_id, check );
}


/* =========================================================================
 *  CP/M Maintenance tab
 * ========================================================================= */


extern "C" bool panel_cpm_maintenance_render ( st_PANEL_CPM_DATA *data,
                                               st_MZDSK_DISC *disc,
                                               st_MZDSK_DETECT_RESULT *detect,
                                               bool *is_dirty,
                                               st_MZDISK_BG_JOB *job,
                                               bool busy )
{
    bool start_defrag = false;

    /* Karty pod sebou (koncept d3-maint-v2, buňky B, D, E, F); během úlohy
       jsou tlačítka zakázaná a výsledek údržby ukazuje jen karta `job->op` (K06). */

    /* Check Extents: výsledek patří datům panelu, každý zápis na disk ho smaže
       (panel_cpm_load, K16); během defragmentace se neukazuje (disk se mění) */
    if ( panel_maint_card_begin ( "cpm_maint_check", _ ( "Check Extents" ),
                                  _ ( "Verifies extent consistency for all files. Read-only operation - no data is modified." ),
                                  _L ( "Check" ), !busy ) ) {
        panel_cpm_check_extents ( data, disc );
    }
    if ( !busy && data->check.done ) {
        char text[128];
        const bool ok = ( data->check.errors == 0 );
        if ( ok ) {
            snprintf ( text, sizeof ( text ), "%s", _ ( "All files OK." ) );
            panel_maint_result ( true, text );
        } else {
            snprintf ( text, sizeof ( text ),
                       ngettext ( "%d file with errors", "%d files with errors", data->check.errors ),
                       data->check.errors );
            /* nálezy nejsou selhání kontroly: jantarově, mezera jako u panel_maint_result() (D6) */
            ui_gap ( UI_ROW_GAP );
            panel_maint_result_tone ( UI_STATUS_WARN, text );
        }
        /* log kontroly je anglický technický výpis (K20) */
        panel_maint_log ( "check_log", data->check.log );
    }
    panel_maint_card_end ();

    /* defragmentace běží jako úloha session, průběh a výsledek v `job` */
    if ( panel_maint_card_begin ( "cpm_maint_defrag", _ ( "Defragmentation" ),
                                  _ ( "Reads all files into memory, formats directory, and writes files sequentially without gaps. System tracks and attributes are preserved." ),
                                  _L ( "Defragment" ), !busy ) ) {
        data->dlg.pending_defrag = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_DEFRAG, busy, "defrag_log" );
    panel_maint_card_end ();

    if ( panel_maint_card_begin ( "cpm_maint_format", _ ( "Format (File Area)" ),
                                  _ ( "Erases directory (fills with 0xE5). System tracks (CCP+BDOS+BIOS) are preserved. All files become inaccessible." ),
                                  _L ( "Format File Area" ), !busy ) ) {
        data->dlg.pending_format = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_FORMAT, busy, "format_log" );
    panel_maint_card_end ();

    /* ======= Potvrzovací dialogy (stav je v data->dlg, kreslí panel, jehož dlg je vyvolal) ======= */

    /* #20 Defragmentation (buňka A): po potvrzení ji spustí volající jako úlohu session */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Defragmentation" );
        c.text = _ ( "This will read all files into memory, format the directory, and write files sequentially without gaps. System tracks, attributes and user numbers are preserved." );
        c.warning = _ ( "WARNING: If the process is interrupted, data may be lost!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Defragment" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "cpm_defrag_confirm", &data->dlg.pending_defrag, &c ) == 1 && !busy ) {
            start_defrag = true;
        }
    }

    /* #21 Format File Area (buňka A) */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Format File Area" );
        c.text = _ ( "This will erase the entire CP/M directory. All files will become inaccessible. System tracks will be preserved." );
        c.warning = _ ( "WARNING: This operation cannot be undone!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Format" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "cpm_format_confirm", &data->dlg.pending_format, &c ) == 1 && !busy ) {
            en_MZDSK_RES res = mzdsk_cpm_format_directory ( disc, &data->dpb );
            /* výsledek v kartě a ve stavovém řádku (mzdisk_session_poll_job), K06 */
            mzdisk_bg_job_set_result ( job, MZDISK_MAINT_OP_FORMAT, res );
            /* i neúspěšný Format mohl adresář částečně přepsat: výsledek Check
             * zahodit vždy (K16); úspěch označí a znovu načte panel, neúspěch
             * mzdisk_session_poll_job() (dirty a obnova všech panelů) */
            panel_cpm_check_invalidate ( data );
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                panel_cpm_load ( data, disc, detect );
            }
        }
    }

    /* modál výsledku #22 zmizel (K06): výsledek je v kartě a ve stavovém řádku */
    return start_defrag;
}

