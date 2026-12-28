/**
 * @file panel_mrs_imgui.cpp
 * @brief ImGui rendering MRS directory listingu, souborových operací a Maintenance tabu.
 *
 * Directory: sdílený vzor adresáře (D3, koncept d3-states C): lišta
 * Get / Put / Get MZF / Put MZF | Delete / Rename, vpravo filtr a přepínač
 * detailu; tabulka (ID, Name, Ext, Blocks, Size, Start, Exec), souhrn
 * "Free blocks N" a detail s poli Start a Exec, která se zapíší hned
 * (panel_mrs_commit_header(); dřívější modál Set Addr zmizel). Mapu bloků
 * podle FAT (dřívější vnořená záložka FAT Map) kreslí od dávky D4 Block Map
 * (panel_map_imgui.cpp).
 *
 * Maintenance (karty sdíleného vzoru panel_maint_imgui.h, koncept d3-maint-v2;
 * výsledek v kartě a ve stavovém řádku, modál výsledku není - K06):
 * - Defrag: potvrzení; běh je úloha session (mzdisk_session_start_defrag()), karta ukazuje její log a výsledek
 * - Format (File Area): reinicializuje FAT a adresář, zachová systémovou oblast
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
#include <cmath>
#include <vector>

extern "C" {
#include "panels/panel_mrs.h"
#include "config.h"
#include "fs_utf8.h"
#include "dragdrop.h"
#include "i18n.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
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
 * @brief Klíče souborových dialogů IGFD jedné session.
 *
 * IGFD je singleton a Display(klíč) ukáže jen dialog otevřený se shodným
 * klíčem; klíč s id session drží dialog v okně, které ho otevřelo (dvě
 * okna s MRS si dialogy nepřeberou). Platí po dobu jednoho volání
 * panel_mrs_render().
 */
typedef struct st_MRS_DLG_KEYS {
    char get_mzf[48];   /**< Get MZF (soubor nebo adresář), "MrsGetDlg-<id>". */
    char get_raw[48];   /**< Get raw (soubor nebo adresář), "MrsGetRawDlg-<id>". */
    char put_mzf[48];   /**< Put MZF, "MrsPutDlg-<id>". */
    char put_raw[48];   /**< Put raw binárního souboru, "MrsPutRawDlg-<id>". */
} st_MRS_DLG_KEYS;


/**
 * @brief Naplní klíče souborových dialogů pro session.
 *
 * @param k                Výstupní klíče.
 * @param owner_session_id Id session, která panel vlastní (0 = "...-0").
 */
static void mrs_dlg_keys_init ( st_MRS_DLG_KEYS *k, uint64_t owner_session_id )
{
    const unsigned long long id = (unsigned long long) owner_session_id;
    snprintf ( k->get_mzf, sizeof ( k->get_mzf ), "MrsGetDlg-%llu", id );
    snprintf ( k->get_raw, sizeof ( k->get_raw ), "MrsGetRawDlg-%llu", id );
    snprintf ( k->put_mzf, sizeof ( k->put_mzf ), "MrsPutDlg-%llu", id );
    snprintf ( k->put_raw, sizeof ( k->put_raw ), "MrsPutRawDlg-%llu", id );
}

/**
 * @brief Odvodí cílové MRS 8.3 jméno z MZF hlavičky s vybranou Sharp MZ variantou.
 *
 * Načte 128B hlavičku z `mzf_path`, zavolá `mzf_tools_get_fname_ex()`
 * a výsledek rozparsuje na 8.3 podle poslední tečky. Vnitřní mezery
 * a netisknutelné znaky jsou nahrazeny `_` - výsledek tak splňuje MRS
 * omezení na jméno (8 + 3 znaky, printable ASCII bez mezer).
 *
 * @param[in]  mzf_path  Cesta k MZF souboru. Nesmí být NULL.
 * @param[in]  encoding  Varianta Sharp MZ znakové sady (EU nebo JP ASCII).
 * @param[out] out_buf   Výstupní buffer pro řetězec NAME.EXT. Nesmí být NULL.
 * @param[in]  buf_size  Velikost výstupního bufferu v bajtech.
 *
 * @return true při úspěchu, false pokud se MZF nepodařilo načíst.
 *         Při neúspěchu není `out_buf` modifikován.
 */
static bool mrs_derive_name_from_mzf ( const char *mzf_path,
                                         en_MZF_NAME_ENCODING encoding,
                                         char *out_buf, size_t buf_size )
{
    FILE *fp = fopen ( mzf_path, "rb" );
    if ( !fp ) return false;

    st_MZF_HEADER hdr;
    size_t read_count = fread ( &hdr, 1, sizeof ( hdr ), fp );
    fclose ( fp );
    if ( read_count != sizeof ( hdr ) ) return false;

    mzf_header_items_correction ( &hdr );

    char ascii_name[MZF_FILE_NAME_LENGTH + 1] = { 0 };
    mzf_tools_get_fname_ex ( &hdr, ascii_name, sizeof ( ascii_name ), encoding );

    /* Oříznout úvodní a koncové mezery, pak split na name.ext podle
       poslední tečky. */
    char *p = ascii_name;
    while ( *p == ' ' ) p++;
    size_t len = strlen ( p );
    while ( len > 0 && p[len - 1] == ' ' ) p[--len] = '\0';

    char *dot = strrchr ( p, '.' );
    const char *name_src;
    const char *ext_src;
    size_t name_len, ext_len;
    if ( dot ) {
        name_src = p;
        name_len = (size_t) ( dot - p );
        ext_src = dot + 1;
        ext_len = strlen ( ext_src );
    } else {
        name_src = p;
        name_len = strlen ( p );
        ext_src = "";
        ext_len = 0;
    }

    /* Sanitizace - MRS 8.3: printable ASCII bez mezer, max 8/3 znaků. */
    char name_part[9] = { 0 };
    char ext_part[4] = { 0 };
    if ( name_len > 8 ) name_len = 8;
    if ( ext_len > 3 ) ext_len = 3;
    for ( size_t i = 0; i < name_len; i++ ) {
        unsigned char c = (unsigned char) name_src[i];
        name_part[i] = ( c > 0x20 && c <= 0x7E ) ? (char) c : '_';
    }
    for ( size_t i = 0; i < ext_len; i++ ) {
        unsigned char c = (unsigned char) ext_src[i];
        ext_part[i] = ( c > 0x20 && c <= 0x7E ) ? (char) c : '_';
    }

    if ( name_part[0] == '\0' ) {
        /* Po sanitizaci prázdné jméno - fallback. */
        snprintf ( out_buf, buf_size, "FILE" );
    } else if ( ext_part[0] != '\0' ) {
        snprintf ( out_buf, buf_size, "%s.%s", name_part, ext_part );
    } else {
        snprintf ( out_buf, buf_size, "%s", name_part );
    }
    return true;
}


/**
 * @brief Provede tolerantní zkrácení MRS jména na 8.3 (case zachovává).
 *
 * Dělí na první tečce stejně jako validátor mzdsk_validate_83_name(), který
 * zkrácení povolí (NAME_TOO_LONG, EXT_TOO_LONG); přejmenování dělí na poslední
 * tečce (panel_mrs_split_name()), protože jeho vstup je jméno ze seznamu.
 */
static void mrs_truncate_name ( const char *input, char *out_name, char *out_ext )
{
    memset ( out_name, 0, 9 );
    memset ( out_ext, 0, 4 );
    const char *dot = strchr ( input, '.' );
    int nlen = dot ? (int) ( dot - input ) : (int) strlen ( input );
    if ( nlen > 8 ) nlen = 8;
    memcpy ( out_name, input, nlen );
    if ( dot ) {
        int elen = (int) strlen ( dot + 1 );
        if ( elen > 3 ) elen = 3;
        memcpy ( out_ext, dot + 1, elen );
    }
}


/**
 * @brief Sestaví lokalizovanou chybovou hlášku pro tooltip Put dialogu.
 */
static void mrs_put_format_error ( en_MZDSK_NAMEVAL code, char bad, char *buf, size_t buf_size )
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

static void format_fullname ( const st_PANEL_MRS_FILE *f, char *buf, int buf_size )
{
    snprintf ( buf, buf_size, "%s.%s", f->name, f->ext );
}


/**
 * @brief Spočítá vybrané zobrazené soubory (model adresáře).
 *
 * @param data Datový model.
 * @return Počet zobrazených souborů s selected[i] == true.
 */
static int count_selected ( const st_PANEL_MRS_DATA *data )
{
    return panel_dir_count_selected ( &data->dir, data->selected );
}


/* =========================================================================
 * Get a Get MZF
 * ========================================================================= */

/** @brief Odkud a jak Get čte; platí jen během snímku. */
struct st_MRS_GET_CTX {
    st_PANEL_MRS_DATA *data;                /**< Model panelu. */
    st_FSMRS_CONFIG *config;                /**< Konfigurace MRS FS. */
    uint64_t session_id;                    /**< Okno panelu. */
    mzdisk_target_check_cb check;           /**< Kontrola cíle; NULL = bez kontroly. */
    bool mzf;                               /**< true = MZF, false = surová data. */
    const st_PANEL_MRS_MZF_EXPORT *opts;    /**< Jméno a adresy do hlavičky MZF (jeden soubor); NULL = z adresáře. */
};


/** @brief Jméno cílového souboru: "NAME.EXT", u MZF s příponou ".mzf" (panel_bulk_get_name_cb). */
static void mrs_get_name ( void *ctx, int idx, char *out, int size )
{
    const st_MRS_GET_CTX *c = (const st_MRS_GET_CTX *) ctx;
    char fname[16];
    format_fullname ( &c->data->files[idx], fname, sizeof ( fname ) );
    snprintf ( out, (size_t) size, "%s%s", fname, c->mzf ? ".mzf" : "" );
}


/** @brief Zapíše soubor do počítače; cíl už ověřil panel_bulk_get_one() (panel_bulk_get_write_cb). */
static const char *mrs_get_write ( void *ctx, int idx, const char *path )
{
    st_MRS_GET_CTX *c = (st_MRS_GET_CTX *) ctx;

    const st_PANEL_MRS_FILE *file = &c->data->files[idx];
    en_MZDSK_RES res;
    if ( !c->mzf ) res = panel_mrs_get_file ( c->config, file, path );
    else if ( c->opts )
        res = panel_mrs_get_file_mzf_ex ( c->config, file, path, c->opts->name, (uint16_t) c->opts->fstrt,
                                          (uint16_t) c->opts->fexec );
    else res = panel_mrs_get_file_mzf ( c->config, file, path );
    return ( res == MZDSK_RES_OK ) ? NULL : mzdisk_dlg_res_reason ( res );
}


/**
 * @brief Zdroj hromadného Get nad adresářem panelu.
 * @param c   Kontext (musí přežít použití zdroje).
 * @param cfg Konfigurace (režim existujícího souboru).
 * @return Naplněný zdroj.
 */
static st_PANEL_BULK_GET_SRC mrs_get_src ( st_MRS_GET_CTX *c, const st_MZDISK_CONFIG *cfg )
{
    return { c->data->file_count, c->data->selected, cfg->export_dup_mode, mrs_get_name, mrs_get_write, c,
             c->check, c->session_id };
}


/**
 * @brief Ukončí hromadný Get: chyby do modálu panelu.
 * @param data Model panelu.
 */
static void mrs_bulk_get_finish ( st_PANEL_MRS_DATA *data )
{
    st_PANEL_MRS_BULK_GET *b = &data->bulk_get;
    if ( panel_bulk_get_finish ( &b->run, b->is_mzf ? _ ( "Export MZF" ) : _ ( "Export" ), data->error_msg,
                                 (int) sizeof ( data->error_msg ) ) > 0 ) {
        data->has_error = true;
        fprintf ( stderr, "MRS %s\n", data->error_msg );
    }
}


/**
 * @brief Get jednoho souboru do zvolené cesty; chyba jde do modálu panelu.
 * @param c    Kontext.
 * @param cfg  Konfigurace.
 * @param idx  Index souboru; mimo rozsah = nic.
 * @param path Zvolený cílový soubor (přepis potvrdil souborový dialog).
 */
static void mrs_get_single ( st_MRS_GET_CTX *c, const st_MZDISK_CONFIG *cfg, int idx, const char *path )
{
    if ( idx < 0 || idx >= c->data->file_count ) return;
    const st_PANEL_BULK_GET_SRC src = mrs_get_src ( c, cfg );
    const char *reason = panel_bulk_get_one ( &src, idx, path );
    if ( !reason ) return;
    char name[PANEL_BULK_GET_NAME_MAX];
    mrs_get_name ( c, idx, name, (int) sizeof ( name ) );
    snprintf ( c->data->error_msg, sizeof ( c->data->error_msg ), "%s: %s", name, _ ( reason ) );
    c->data->has_error = true;
}


/**
 * @brief Začne hromadný Get výběru do složky.
 * @param c   Kontext.
 * @param cfg Konfigurace (režim existujícího souboru).
 * @param dir Zvolená složka.
 */
static void mrs_bulk_get_start ( st_MRS_GET_CTX *c, const st_MZDISK_CONFIG *cfg, const char *dir )
{
    c->data->bulk_get.is_mzf = c->mzf;
    const st_PANEL_BULK_GET_SRC src = mrs_get_src ( c, cfg );
    if ( panel_bulk_get_start ( &c->data->bulk_get.run, &src, dir ) ) mrs_bulk_get_finish ( c->data );
}


/* =========================================================================
 * Directory tab - rendering (sdílený vzor adresáře, koncept d3-states C)
 * ========================================================================= */

/** @brief Šířka pole filtru MRS, když je v liště místa dost (logické px, jako CP/M). */
#define MRS_FILTER_W 200.0f

/** @brief Počet sloupců tabulky adresáře (zaškrtávátko, ID, Name, Ext, Blocks, Size, Start, Exec). */
#define MRS_DIR_COLUMNS 8

/** @brief Index sloupce Name (roztahuje se). */
#define MRS_COL_NAME 2

/** @brief Počet akcí lišty MRS (bez akce FS: MRS nemá atributy). */
#define MRS_ACT_COUNT 6

/** @brief Akce lišty MRS v pořadí zobrazení (en_PANEL_DIR_ACT). */
static const int MRS_ACTS[MRS_ACT_COUNT] = {
    PANEL_DIR_ACT_GET, PANEL_DIR_ACT_PUT, PANEL_DIR_ACT_GET_MZF, PANEL_DIR_ACT_PUT_MZF,
    PANEL_DIR_ACT_DELETE, PANEL_DIR_ACT_RENAME
};

/** @brief Popisky akcí (msgid; index en_PANEL_DIR_ACT). */
static const char *const MRS_ACT_LABELS[PANEL_DIR_ACT_COUNT] = {
    N_ ( "Get" ), N_ ( "Put" ), N_ ( "Get MZF" ), N_ ( "Put MZF" ),
    N_ ( "Delete" ), N_ ( "Rename" ), N_ ( "Attributes..." )
};

/** @brief Ikony akcí (Lucide; index en_PANEL_DIR_ACT). */
static const char *const MRS_ACT_ICONS[PANEL_DIR_ACT_COUNT] = {
    ICON_LC_DOWNLOAD, ICON_LC_UPLOAD, ICON_LC_FILE_OUTPUT, ICON_LC_FILE_INPUT,
    ICON_LC_TRASH_2, ICON_LC_PENCIL, ICON_LC_TAG
};

/** @brief Náhradní text ikony, když písmo ikon chybí (index en_PANEL_DIR_ACT). */
static const char *const MRS_ACT_FALLBACK[PANEL_DIR_ACT_COUNT] = {
    "G", "P", "GM", "PM", "D", "R", "A"
};

/** @brief Bubliny akcí (msgid; NULL = bez bubliny, zkrácené tlačítko ukáže aspoň popisek). */
static const char *const MRS_ACT_TIPS[PANEL_DIR_ACT_COUNT] = {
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
static void mrs_open_get ( st_PANEL_MRS_DATA *data, st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig fconfig;
    fconfig.countSelectionMax = 1;
    fconfig.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    fconfig.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );

    const int single = panel_dir_single_selected ( &data->dir, data->selected );
    if ( single >= 0 ) {
        fconfig.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
        char fname[16];
        format_fullname ( &data->files[single], fname, sizeof ( fname ) );
        mzdisk_fs_safe_name ( fname, sizeof ( fname ) );
        fconfig.fileName = fname;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_raw, _ ( "Export file" ), "((.*))", fconfig );
    } else {
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_raw, _ ( "Export to directory" ), nullptr, fconfig );
    }
}


/**
 * @brief Spustí Get MZF: jeden soubor otevře modál MZF Export Options (#28), víc souborů výběr adresáře.
 *
 * @param data Datový model (výběr).
 * @param cfg  Konfigurace (last_get_dir).
 * @param keys Klíče IGFD session.
 */
static void mrs_open_get_mzf ( st_PANEL_MRS_DATA *data, st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    const int single = panel_dir_single_selected ( &data->dir, data->selected );
    if ( single >= 0 ) {
        /* options z položky adresáře vybraného souboru */
        memset ( &data->mzf_export, 0, sizeof ( data->mzf_export ) );
        data->mzf_export.file_idx = single;
        data->mzf_export.fstrt = data->files[single].start_addr;
        data->mzf_export.fexec = data->files[single].exec_addr;
        char fname[16];
        format_fullname ( &data->files[single], fname, sizeof ( fname ) );
        snprintf ( data->mzf_export.name, sizeof ( data->mzf_export.name ), "%s", fname );
        data->mzf_export.show_opts = true;
        return;
    }
    /* víc souborů: rovnou výběr adresáře, hodnoty z položek adresáře */
    IGFD::FileDialogConfig fconfig;
    fconfig.countSelectionMax = 1;
    fconfig.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    fconfig.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_mzf, _ ( "Export MZFs to directory" ), nullptr, fconfig );
}


/**
 * @brief Otevře souborový dialog Put (raw import; po výběru modál Put file as...).
 *
 * @param cfg  Konfigurace (last_put_dir).
 * @param keys Klíče IGFD session.
 */
static void mrs_open_put ( st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig fconfig;
    fconfig.countSelectionMax = 0;
    fconfig.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    fconfig.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put_raw, _ ( "Import file" ), "((.*))", fconfig );
}


/**
 * @brief Otevře souborový dialog Put MZF.
 *
 * @param cfg  Konfigurace (last_put_dir).
 * @param keys Klíče IGFD session.
 */
static void mrs_open_put_mzf ( st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    IGFD::FileDialogConfig fconfig;
    fconfig.countSelectionMax = 0;
    fconfig.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
    fconfig.path = mzdisk_config_dialog_dir ( cfg, cfg->last_put_dir );
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( keys->put_mzf, _ ( "Import MZF File" ), ".mzf", fconfig );
}


/**
 * @brief Spustí akci adresáře (lišta, kontextové menu, dvojklik, prázdný stav, klávesy).
 *
 * Akci, kterou panel_dir_action_enabled() při současném výběru nepovolí,
 * ignoruje (zaneprázdnění řeší volající).
 *
 * @param act  Akce en_PANEL_DIR_ACT (jen akce z MRS_ACTS).
 * @param data Datový model.
 * @param cfg  Konfigurace.
 * @param keys Klíče IGFD session.
 * @post Otevřený dialog nebo modál akce; disk se tu nemění.
 */
static void mrs_run_action ( int act, st_PANEL_MRS_DATA *data, st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    if ( !panel_dir_action_enabled ( act, count_selected ( data ), false ) ) return;
    switch ( act ) {
        case PANEL_DIR_ACT_GET:
            mrs_open_get ( data, cfg, keys );
            break;
        case PANEL_DIR_ACT_PUT:
            mrs_open_put ( cfg, keys );
            break;
        case PANEL_DIR_ACT_GET_MZF:
            mrs_open_get_mzf ( data, cfg, keys );
            break;
        case PANEL_DIR_ACT_PUT_MZF:
            mrs_open_put_mzf ( cfg, keys );
            break;
        case PANEL_DIR_ACT_DELETE:
            data->dlg.pending_delete = true;
            break;
        case PANEL_DIR_ACT_RENAME: {
            const int i = panel_dir_single_selected ( &data->dir, data->selected );
            if ( i < 0 ) break;
            data->dlg.rename_index = i;
            format_fullname ( &data->files[i], data->dlg.rename_buf, sizeof ( data->dlg.rename_buf ) );
            data->dlg.pending_rename = true;
            break;
        }
        default:
            break;
    }
}


/**
 * @brief Znovu načte adresář (panel_mrs_load() nad výsledkem detekce) a hned přepočte viditelnost.
 *
 * @param data   Datový model.
 * @param detect Výsledek detekce (MRS konfigurace už odpovídá disku).
 * @post `dir.visible[]` platí už ve zbytku tohoto snímku; výběr je prázdný.
 */
static void mrs_reload ( st_PANEL_MRS_DATA *data, st_MZDSK_DETECT_RESULT *detect )
{
    panel_mrs_load ( data, detect );
    panel_mrs_dir_update ( data );
}


/**
 * @brief Spočítá šířky pevných sloupců tabulky z obsahu a titulků.
 *
 * Name dostane zbytek. Šířka se počítá ze všech souborů, takže se při
 * psaní do filtru nemění. Titulek se měří verzálkami písmem UI_FONT_SMALL,
 * údaje neproporcionálním písmem.
 *
 * @param data  Datový model.
 * @param col_w Výstup: šířky sloupců v px (index sloupce; Name = 0).
 * @return Součet šířek pevných sloupců včetně vnitřního odsazení buněk (px).
 * @pre Uvnitř snímku ImGui.
 */
static float mrs_column_widths ( const st_PANEL_MRS_DATA *data, float col_w[MRS_DIR_COLUMNS] )
{
    const char *titles[MRS_DIR_COLUMNS] = { "", _ ( "ID" ), _ ( "Name" ), _ ( "Ext" ), _ ( "Blocks" ), _ ( "Size" ),
                                            _ ( "Start" ), _ ( "Exec" ) };
    float content[MRS_DIR_COLUMNS] = { 0 };
    {
        UiMonoFontScope mono;
        for ( int i = 0; i < data->file_count; i++ ) {
            const st_PANEL_MRS_FILE *f = &data->files[i];
            char buf[24];
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->file_id );
            content[1] = ImMax ( content[1], ImGui::CalcTextSize ( buf ).x );
            content[3] = ImMax ( content[3], ImGui::CalcTextSize ( f->ext ).x );
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->bsize );
            content[4] = ImMax ( content[4], ImGui::CalcTextSize ( buf ).x );
            snprintf ( buf, sizeof ( buf ), "%u B", (unsigned) f->size_bytes );
            content[5] = ImMax ( content[5], ImGui::CalcTextSize ( buf ).x );
        }
        content[6] = ImGui::CalcTextSize ( "FFFFh" ).x;
        content[7] = content[6];
    }

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float total = 0.0f;
    const float pad2 = 2.0f * ui_px ( UI_TOOL_CELL_PAD_X );
    for ( int c = 0; c < MRS_DIR_COLUMNS; c++ ) {
        char up[64];
        ui_text_upper ( up, (int) sizeof ( up ), titles[c] );
        col_w[c] = ceilf ( ImMax ( ImGui::CalcTextSize ( up ).x, content[c] ) );
        if ( c == 0 ) col_w[c] = ui_px ( UI_CHECKBOX_SIZE );
        if ( c == MRS_COL_NAME ) {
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
 * @pre Uvnitř otevřeného popupu; volá se jen mimo zaneprázdnění.
 */
static void render_row_menu ( st_PANEL_MRS_DATA *data, st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys )
{
    const int sel = count_selected ( data );
    for ( int k = 0; k < MRS_ACT_COUNT; k++ ) {
        const int a = MRS_ACTS[k];
        if ( a == PANEL_DIR_ACT_DELETE ) ImGui::Separator ();
        if ( ImGui::MenuItem ( _L ( MRS_ACT_LABELS[a] ), NULL, false, panel_dir_action_enabled ( a, sel, false ) ) ) {
            mrs_run_action ( a, data, cfg, keys );
        }
    }
}


/**
 * @brief Lišta adresáře: akce vlevo, filtr a přepínač detailu vpravo (MRS nemá akci FS ani popisek vpravo).
 *
 * Když se lišta nevejde, zkracuje na ikonu (s povinnou bublinou) v pořadí
 * Rename, Put MZF, Get MZF a pak zúží filtr (panel_dir_toolbar_fit());
 * když se nevejde ani filtr UI_FILTER_MIN_W, zkrátí na ikonu i Delete, Put
 * a Get (poslední stupeň K07, přepínač detailu se neořízne). Přepínač
 * detailu v širokém okně mění `cfg->dir_detail_visible` (a ukládá), v úzkém
 * jen `dir.detail_narrow_on`.
 *
 * @param data   Datový model.
 * @param cfg    Konfigurace.
 * @param keys   Klíče IGFD session.
 * @param busy   true = akce zakázané (filtr a přepínač fungují).
 * @param narrow true = okno je pro detail příliš úzké.
 * @param shown  Vstup/výstup: zda je detail zobrazený.
 * @post Po změně filtru je viditelnost řádků přepočtená.
 * @post Kurzor stojí PANEL_TOOLBAR_BODY_GAP (16 px) pod spodní hranou lišty (rozhodnutí D6).
 */
static void render_dir_toolbar ( st_PANEL_MRS_DATA *data, st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys,
                                 bool busy, bool narrow, bool *shown )
{
    const int sel = count_selected ( data );
    const float gap = ui_px ( UI_ROW_GAP );
    const float side = ui_px ( UI_CONTROL_H );

    /* levá skupina s plnými popisky: 6 tlačítek a 1 oddělovač, mezi prvky UI_ROW_GAP */
    float full_w[PANEL_DIR_ACT_COUNT] = { 0 };
    float left_full = ui_border_px () + (float) ( MRS_ACT_COUNT + 1 - 1 ) * gap;
    for ( int k = 0; k < MRS_ACT_COUNT; k++ ) {
        const int a = MRS_ACTS[k];
        full_w[a] = ui_button_icon_fit_width ( _L ( MRS_ACT_LABELS[a] ), MRS_ACT_ICONS[a] );
        left_full += full_w[a];
    }
    /* pořadí zkracování K01 (bez akce FS): Rename, Put MZF, Get MZF;
       poslední stupeň (K07, jen když se nevejde ani filtr na minimu): Delete, Put, Get */
    static const int order[6] = { PANEL_DIR_ACT_RENAME, PANEL_DIR_ACT_PUT_MZF, PANEL_DIR_ACT_GET_MZF,
                                   PANEL_DIR_ACT_DELETE, PANEL_DIR_ACT_PUT, PANEL_DIR_ACT_GET };
    float saving[6];
    for ( int k = 0; k < 6; k++ ) saving[k] = full_w[order[k]] - side;

    /* pravá skupina bez filtru: mezera skupin, mezera a přepínač */
    const float right_fixed = ui_px ( UI_TOOLBAR_GROUP_GAP ) + gap + side;
    const st_PANEL_DIR_TOOLBAR_FIT fit = panel_dir_toolbar_fit ( ImGui::GetContentRegionAvail ().x, left_full,
                                                                 saving, 6, 3, right_fixed, ui_px ( MRS_FILTER_W ),
                                                                 ui_px ( UI_FILTER_MIN_W ), 0.0f,
                                                                 ui_px ( PANEL_DIR_FILTER_FLOOR_W ) );
    bool icon_only[PANEL_DIR_ACT_COUNT] = { false };
    for ( int k = 0; k < fit.icon_only_count && k < 6; k++ ) icon_only[order[k]] = true;

    bool changed = false;
    ui_toolbar_begin ( "mrs_dir_tb" );
    for ( int k = 0; k < MRS_ACT_COUNT; k++ ) {
        const int a = MRS_ACTS[k];
        if ( a == PANEL_DIR_ACT_DELETE ) ui_toolbar_separator ();
        const bool enabled = panel_dir_action_enabled ( a, sel, busy );
        const char *tip = MRS_ACT_TIPS[a] ? _ ( MRS_ACT_TIPS[a] ) : NULL;
        bool pressed;
        if ( icon_only[a] ) {
            /* zkrácené tlačítko: popisek je první věta povinné bubliny */
            char t[256];
            snprintf ( t, sizeof ( t ), "%s%s%s", _ ( MRS_ACT_LABELS[a] ), tip ? "\n" : "", tip ? tip : "" );
            pressed = ui_toolbar_icon_button ( MRS_ACT_LABELS[a], MRS_ACT_ICONS[a], MRS_ACT_FALLBACK[a], enabled, t );
        } else {
            pressed = ui_toolbar_button ( _L ( MRS_ACT_LABELS[a] ), MRS_ACT_ICONS[a], enabled, tip );
        }
        if ( pressed && enabled ) mrs_run_action ( a, data, cfg, keys );
    }

    ui_toolbar_right ();
    if ( ui_filter_field ( "mrs_filter", data->dir.filter, (int) sizeof ( data->dir.filter ), _ ( "Filter" ),
                           (size_t) data->dir.visible_count, (size_t) data->file_count,
                           fit.filter_w / ui_scale_get () ) ) {
        changed = true;
    }
    bool on = *shown;
    if ( ui_toolbar_icon_toggle ( "mrs_detail", ICON_LC_PANEL_RIGHT, "D", &on, _ ( "Details" ) ) ) {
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

    if ( changed ) panel_mrs_dir_update ( data );
}


/**
 * @brief Detail jednoho vybraného souboru: jméno, velikost, ID, Blocks a pole hlavičky Start a Exec.
 *
 * Start a Exec se zapíší hned po opuštění pole se změnou
 * (panel_mrs_commit_header(), K13; dřívější modál Set Addr #29 zmizel).
 * Stisk řádku tabulky rozpracovanou hodnotu zahodí
 * (panel_dir_imgui_hdr_field()). Chyba zápisu jde do chybového modálu
 * a pole se vrátí na hodnotu z disku. Po zápisu zůstane vybraný tentýž soubor.
 *
 * @param data        Datový model.
 * @param config      MRS konfigurace.
 * @param detect      Výsledek detekce (nové načtení).
 * @param is_dirty    Příznak neuložených změn session.
 * @param idx         Index vybraného souboru v `files[]`.
 * @param row_pressed true = v tomto snímku byl stisknut řádek tabulky.
 * @pre Uvnitř sloupce detailu (panel_dir_imgui_detail_begin()).
 */
static void render_detail_single ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config, st_MZDSK_DETECT_RESULT *detect,
                                   bool *is_dirty, int idx, bool row_pressed )
{
    const st_PANEL_MRS_FILE *f = &data->files[idx];
    char full[16];
    format_fullname ( f, full, sizeof ( full ) );
    {
        UiMonoFontScope mono;
        ImGui::TextUnformatted ( full );
    }
    char line[48];
    snprintf ( line, sizeof ( line ), "%u B", (unsigned) f->size_bytes );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( line );
    ImGui::PopStyleColor ();
    ImGui::PopFont ();

    const char *labels[2] = { _ ( "Start" ), _ ( "Exec" ) };
    if ( !ui_form_begin ( "mrs_detail_form", labels, 2 ) ) return;

    ui_form_section ( _ ( "File" ) );
    ui_form_row_wide ();
    snprintf ( line, sizeof ( line ), "%u", (unsigned) f->file_id );
    ui_info_row ( _ ( "ID" ), line, true );
    snprintf ( line, sizeof ( line ), "%u", (unsigned) f->bsize );
    ui_info_row ( _ ( "Blocks" ), line, true );

    /* rozpracovaná pole patří tomuto souboru; jiný soubor než minulý snímek = načíst z disku a nic nezapsat */
    st_PANEL_DIR_HDR_EDIT *h = &data->dlg.hdr;
    const bool discard = row_pressed || h->file_idx != idx;
    const unsigned int vals[2] = { f->start_addr, f->exec_addr };
    panel_dir_hdr_sync ( h, idx, vals, 2 );

    ui_form_section ( _ ( "Header" ) );
    int commit = -1;
    ui_form_row ( labels[0] );
    if ( panel_dir_imgui_hdr_field ( "##mrs_hdr_start", h, idx, 0, 4, discard ) ) commit = 0;
    ui_form_row ( labels[1] );
    if ( panel_dir_imgui_hdr_field ( "##mrs_hdr_exec", h, idx, 1, 4, discard ) ) commit = 1;
    ui_form_end ();

    /* zápis až po formuláři: nové načtení mění data->files[] */
    if ( commit >= 0 ) {
        const en_MZDSK_RES res = panel_mrs_commit_header ( data, config, detect, idx, commit, h->value[commit] );
        if ( res == MZDSK_RES_OK ) {
            *is_dirty = true;
        } else {
            /* pole načte další snímek znovu z disku (take zamítnutou hodnotu už přijal jako orig) */
            h->file_idx = -1;
            data->has_error = true;
            snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s: %s", full,
                       _ ( mzdisk_dlg_res_reason ( res ) ) );
        }
    }
}


/**
 * @brief Detail výběru více souborů: ikona, počet a součet velikostí.
 *
 * @param data Datový model.
 * @param n    Počet vybraných souborů (>= 2).
 * @pre Uvnitř sloupce detailu.
 */
static void render_detail_multi ( const st_PANEL_MRS_DATA *data, int n )
{
    unsigned long long total = 0;
    for ( int i = 0; i < data->file_count; i++ ) {
        if ( data->selected[i] && data->dir.visible[i] ) total += data->files[i].size_bytes;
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
 * @brief Vykreslí záložku Directory: lišta, pruh zaneprázdnění, tabulka, souhrn, detail a klávesy.
 *
 * Rozvržení podle `d3-dir.spec.md` a `d3-states.spec.md` C: pod lištou
 * vlevo tabulka (dětské okno), pod ní souhrnný řádek ("Free blocks N"),
 * vpravo sloupec detailu. Řádek se vybírá klikem (Ctrl, Shift),
 * zaškrtávátkem a Ctrl+A; dvojklik = Get, pravé tlačítko = kontextové menu.
 * Drag and drop zdroj (řádek) a cíl (celá plocha tabulky).
 *
 * Při `busy`: pruh pod lištou, akce zakázané, detail v BeginDisabled,
 * dvojklik, kontextové menu, klávesy a drag and drop nic; filtr a výběr
 * řádků fungují.
 *
 * @param data             Datový model.
 * @param config           MRS konfigurace.
 * @param detect           Výsledek detekce (nové načtení).
 * @param is_dirty         Příznak neuložených změn session.
 * @param cfg              Konfigurace.
 * @param owner_session_id Id session (drag and drop; 0 = DnD vypnutý).
 * @param busy             true = session je zaneprázdněná.
 * @param keys             Klíče IGFD session.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void render_directory_tab ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                   st_MZDSK_DETECT_RESULT *detect, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                   uint64_t owner_session_id, bool busy, const st_MRS_DLG_KEYS *keys )
{
    /* viditelnost řádků (filtr jména) a invariant "vybrané jsou zobrazené" */
    panel_mrs_dir_update ( data );
    const bool dnd_on = ( owner_session_id != 0 && !busy );

    ui_layout_push ();

    float col_w[MRS_DIR_COLUMNS];
    const float fixed_w = mrs_column_widths ( data, col_w );
    const float scale = ui_scale_get ();
    const bool narrow = panel_dir_detail_narrow ( ImGui::GetContentRegionAvail ().x / scale, fixed_w / scale );
    if ( !narrow ) data->dir.detail_narrow_on = false; /* rozšířené okno: dočasné zapnutí končí */
    bool shown = panel_dir_detail_shown ( cfg->dir_detail_visible, narrow, data->dir.detail_narrow_on );

    render_dir_toolbar ( data, cfg, keys, busy, narrow, &shown );
    if ( busy ) panel_dir_imgui_busy_notice ( "mrs_busy" );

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

    ImGui::BeginChild ( "##mrs_dir_area", ImVec2 ( table_w, table_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        const bool any = data->dir.visible_count > 0;
        /* úzká tabulka: skrýt Exec, Start, Blocks, Size (v tomto pořadí), jméno musí zůstat vidět */
        static const int hide_order[] = { 7, 6, 4, 5 };
        const unsigned hidden = panel_dir_hidden_columns ( table_w, col_w, MRS_DIR_COLUMNS, 2.0f * ui_px ( UI_TOOL_CELL_PAD_X ),
                                                           hide_order, IM_ARRAYSIZE ( hide_order ), ui_px ( PANEL_DIR_NAME_MIN_W ) );
        if ( ui_tool_table_begin_ex ( "mrs_dir", MRS_DIR_COLUMNS, ImGuiTableFlags_NoSavedSettings, any ) ) {
            ImGui::TableSetupColumn ( "##sel", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize,
                                      col_w[0] );
            ImGui::TableSetupColumn ( _ ( "ID" ), ImGuiTableColumnFlags_WidthFixed, col_w[1] );
            ImGui::TableSetupColumn ( _ ( "Name" ), ImGuiTableColumnFlags_WidthStretch );
            ImGui::TableSetupColumn ( _ ( "Ext" ), ImGuiTableColumnFlags_WidthFixed, col_w[3] );
            ImGui::TableSetupColumn ( _ ( "Blocks" ), panel_dir_column_flags ( hidden, 4 ), col_w[4] );
            ImGui::TableSetupColumn ( _ ( "Size" ), panel_dir_column_flags ( hidden, 5 ), col_w[5] );
            ImGui::TableSetupColumn ( _ ( "Start" ), panel_dir_column_flags ( hidden, 6 ), col_w[6] );
            ImGui::TableSetupColumn ( _ ( "Exec" ), panel_dir_column_flags ( hidden, 7 ), col_w[7] );
            ui_tool_table_headers ();
            ImGui::TableSetColumnIndex ( 0 );
            const int sa = ui_select_all_header ( "##mrs_select_all", (size_t) sel, (size_t) data->dir.visible_count );
            if ( sa >= 0 ) panel_dir_select_all ( &data->dir, data->selected, sa == 1 );

            const float row_h = ui_px ( UI_TOOL_ROW_H );
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->dir.visible[i] ) continue;
                const st_PANEL_MRS_FILE *f = &data->files[i];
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
                if ( ImGui::IsItemActivated () ) row_pressed = true;
                if ( clicked ) {
                    if ( !busy && ImGui::IsMouseDoubleClicked ( ImGuiMouseButton_Left ) ) {
                        panel_dir_select_only ( &data->dir, data->selected, i );
                        mrs_run_action ( PANEL_DIR_ACT_GET, data, cfg, keys );
                    } else {
                        panel_dir_imgui_row_click ( &data->dir, data->selected, i );
                    }
                }
                if ( !busy ) {
                    if ( ImGui::IsItemClicked ( ImGuiMouseButton_Right ) ) {
                        panel_dir_context_click ( &data->dir, data->selected, i );
                    }
                    if ( ImGui::BeginPopupContextItem ( "##mrs_row_menu" ) ) {
                        render_row_menu ( data, cfg, keys );
                        ImGui::EndPopup ();
                    }
                }
                if ( dnd_on && ImGui::BeginDragDropSource ( ImGuiDragDropFlags_None ) ) {
                    st_DND_FILE_PAYLOAD payload;
                    dnd_fill_payload ( &payload, owner_session_id, MZDSK_FS_MRS, i, data->selected, data->file_count );
                    ImGui::SetDragDropPayload ( DND_PAYLOAD_FILE, &payload, sizeof ( payload ) );
                    const char *verb = ImGui::GetIO ().KeyCtrl ? _ ( "Move:" ) : _ ( "Copy:" );
                    if ( payload.count > 1 ) {
                        ImGui::Text ( "%s %d %s", verb, payload.count, _ ( "files" ) );
                    } else {
                        ImGui::Text ( "%s %s.%s", verb, f->name, f->ext );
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
                snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->file_id );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( MRS_COL_NAME );
                ui_tool_cell_static ( f->name, UI_COL_TEXT, true, false );
                ImGui::TableSetColumnIndex ( 3 );
                ui_tool_cell_static ( f->ext, UI_COL_TEXT, true, false );
                ImGui::TableSetColumnIndex ( 4 );
                snprintf ( buf, sizeof ( buf ), "%u", (unsigned) f->bsize );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 5 );
                snprintf ( buf, sizeof ( buf ), "%u B", (unsigned) f->size_bytes );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 6 );
                snprintf ( buf, sizeof ( buf ), "%04Xh", (unsigned) f->start_addr );
                ui_tool_cell_static ( buf, UI_COL_TEXT, true, true );
                ImGui::TableSetColumnIndex ( 7 );
                snprintf ( buf, sizeof ( buf ), "%04Xh", (unsigned) f->exec_addr );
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
                                         _L ( "Put##mrs_empty_put" ), ICON_LC_UPLOAD ) && !busy ) {
                    mrs_run_action ( PANEL_DIR_ACT_PUT, data, cfg, keys );
                }
                ImGui::EndDisabled ();
            } else if ( ui_empty_state_ex ( ICON_LC_SEARCH, _ ( "No files match the filter" ),
                                            _ ( "Clear the filter to show all files." ),
                                            _L ( "Clear Filter##mrs_clear" ), ICON_LC_X ) ) {
                data->dir.filter[0] = '\0';
                panel_mrs_dir_update ( data );
            }
        }
    }
    ImGui::EndChild ();

    /* drop cíl přes celou plochu tabulky (i prázdnou) */
    if ( dnd_on ) {
        const ImRect area ( body, ImVec2 ( body.x + table_w, body.y + table_h ) );
        if ( ImGui::BeginDragDropTargetCustom ( area, ImGui::GetID ( "##mrs_dnd_area" ) ) ) {
            const ImGuiPayload *p = ImGui::AcceptDragDropPayload ( DND_PAYLOAD_FILE );
            if ( p && p->DataSize == (int) sizeof ( st_DND_FILE_PAYLOAD ) ) {
                const st_DND_FILE_PAYLOAD *payload = (const st_DND_FILE_PAYLOAD *) p->Data;
                char err[256] = { 0 };
                const bool is_move = ImGui::GetIO ().KeyCtrl;
                /* cílový CP/M user -1: MRS cíl ho ignoruje */
                const en_MZDSK_RES r = dnd_handle_drop ( payload, owner_session_id, is_move, cfg->dnd_dup_mode, -1,
                                                         err, sizeof ( err ) );
                if ( r != MZDSK_RES_OK ) fprintf ( stderr, "DnD failed: %s\n", err );
                /* drop mohl znovu načíst panely session: viditelnost musí platit už v tomto snímku */
                panel_mrs_dir_update ( data );
            }
            ImGui::EndDragDropTarget ();
        }
    }

    /* souhrnný řádek pod tabulkou (šířka tabulky) */
    ImGui::SetCursorScreenPos ( ImVec2 ( body.x, body.y + table_h ) );
    ImGui::BeginChild ( "##mrs_summary", ImVec2 ( table_w, summary_h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    {
        char info[64];
        snprintf ( info, sizeof ( info ), _ ( "Free blocks %d" ), data->free_blocks );
        panel_dir_imgui_summary ( count_selected ( data ), info );
    }
    ImGui::EndChild ();

    /* sloupec detailu vpravo, od horní hrany tabulky k souhrnnému řádku */
    bool single_shown = false;
    if ( shown ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( body.x + table_w + ui_px ( PANEL_DIR_DETAIL_GAP ), body.y ) );
        if ( panel_dir_imgui_detail_begin ( "##mrs_detail" ) ) {
            ImGui::BeginDisabled ( busy );
            const int n = count_selected ( data );
            const int single = panel_dir_single_selected ( &data->dir, data->selected );
            if ( single >= 0 ) {
                render_detail_single ( data, config, detect, is_dirty, single, row_pressed );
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
            mrs_run_action ( PANEL_DIR_ACT_DELETE, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_RENAME:
            mrs_run_action ( PANEL_DIR_ACT_RENAME, data, cfg, keys );
            break;
        case PANEL_DIR_KEY_SELECT_ALL:
            panel_dir_select_all ( &data->dir, data->selected, true );
            break;
        default:
            break;
    }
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
static void mrs_import ( uint64_t owner_session_id, const std::vector<st_DND_IMPORT_ITEM> &items )
{
    if ( items.empty () ) return;
    char err[256];
    if ( dnd_import_files ( owner_session_id, items.data (), (int) items.size (), MZDSK_EXPORT_DUP_ASK, err,
                            sizeof ( err ) ) != MZDSK_RES_OK ) {
        fprintf ( stderr, "MRS Put: %s\n", err );
    }
}


/**
 * @brief Zpracuje souborové dialogy IGFD (Get, Get MZF, Put, Put MZF) a modál Put file as... (#24).
 *
 * Dialogy mají klíč s id session, takže se ukáží jen v okně session,
 * která je otevřela. Put (hromadný Put MZF i Put file as) zapisuje přes
 * import session mrs_import() s dotazem při existujícím jméně (bug
 * 2026-12-14-013); přenačtení adresáře a příznak změn řeší import. Get do
 * souboru otevřeného v některém okně se odmítne.
 *
 * @param data     Datový model panelu.
 * @param config   Konfigurace MRS FS.
 * @param cfg      Konfigurace aplikace (poslední adresáře).
 * @param keys     Klíče IGFD session.
 * @param owner_session_id Id session panelu (cíl Put).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void process_dialogs ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                              st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys, uint64_t owner_session_id,
                              mzdisk_target_check_cb check )
{
    /* --- Get raw dialog (tělo souboru bez MZF hlavičky) --- */
    if ( mzdisk_file_dialog_display ( keys->get_raw, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            st_MRS_GET_CTX gc = { data, config, owner_session_id, check, false, nullptr };
            if ( count_selected ( data ) == 1 ) {
                for ( int i = 0; i < data->file_count; i++ ) {
                    if ( !data->selected[i] ) continue;
                    mrs_get_single ( &gc, cfg, i, ImGuiFileDialog::Instance ()->GetFilePathName ().c_str () );
                    break;
                }
            } else {
                mrs_bulk_get_start ( &gc, cfg, ImGuiFileDialog::Instance ()->GetCurrentPath ().c_str () );
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_get_dir, dir.c_str (), sizeof ( cfg->last_get_dir ) - 1 );
            cfg->last_get_dir[sizeof ( cfg->last_get_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* --- Get MZF dialog ---
       Single file: user prošel přes options popup (data->mzf_export
       má name/fstrt/fexec), file picker je s filter .mzf a předvyplněným
       jménem, do hlavičky jdou hodnoty z popupu.
       Multi-file: výběr složky, hromadný Get. */
    if ( mzdisk_file_dialog_display ( keys->get_mzf, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            if ( count_selected ( data ) == 1 ) {
                st_MRS_GET_CTX gc = { data, config, owner_session_id, check, true, &data->mzf_export };
                const int idx = data->mzf_export.file_idx;
                if ( idx >= 0 && idx < data->file_count && data->selected[idx] ) {
                    mrs_get_single ( &gc, cfg, idx, ImGuiFileDialog::Instance ()->GetFilePathName ().c_str () );
                }
            } else {
                st_MRS_GET_CTX gc = { data, config, owner_session_id, check, true, nullptr };
                mrs_bulk_get_start ( &gc, cfg, ImGuiFileDialog::Instance ()->GetCurrentPath ().c_str () );
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_get_dir, dir.c_str (), sizeof ( cfg->last_get_dir ) - 1 );
            cfg->last_get_dir[sizeof ( cfg->last_get_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Put raw dialog - single-select otevře "Put as..." popup. */
    if ( mzdisk_file_dialog_display ( keys->put_raw, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            auto selection = mzdisk_file_dialog_selection (); /* i jméno napsané v poli (bug 2026-12-15-002) */
            if ( !selection.empty () ) {
                auto it = selection.begin ();
                strncpy ( data->dlg.put_as.src_path, it->second.c_str (),
                          sizeof ( data->dlg.put_as.src_path ) - 1 );
                data->dlg.put_as.src_path[sizeof ( data->dlg.put_as.src_path ) - 1] = '\0';

                const char *bname = strrchr ( it->first.c_str (), '/' );
                if ( !bname ) bname = strrchr ( it->first.c_str (), '\\' );
                if ( bname ) bname++; else bname = it->first.c_str ();
                strncpy ( data->dlg.put_as.target_buf, bname,
                          sizeof ( data->dlg.put_as.target_buf ) - 1 );
                data->dlg.put_as.target_buf[sizeof ( data->dlg.put_as.target_buf ) - 1] = '\0';

                data->dlg.put_as.is_mzf = false;
                data->dlg.put_as.auto_truncate = false;
                data->dlg.put_as.fstrt = 0;
                data->dlg.put_as.fexec = 0;
                data->dlg.put_as.open = true;
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_put_dir, dir.c_str (), sizeof ( cfg->last_put_dir ) - 1 );
            cfg->last_put_dir[sizeof ( cfg->last_put_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* Put MZF dialog - single-select otevře "Put as...", multi-select
       použije tolerantní cestu (jméno z MZF hlavičky). */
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
                bool derived = mrs_derive_name_from_mzf ( data->dlg.put_as.src_path,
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
                data->dlg.put_as.open = true;
            } else {
                /* hromadný Put MZF: jméno z hlavičky, dotaz při existujícím jméně (bug 2026-12-14-013) */
                std::vector<st_DND_IMPORT_ITEM> items;
                for ( auto &sel : selection ) {
                    st_DND_IMPORT_ITEM it;
                    memset ( &it, 0, sizeof ( it ) );
                    it.kind = DND_IMPORT_MZF;
                    snprintf ( it.path, sizeof ( it.path ), "%s", sel.second.c_str () );
                    items.push_back ( it );
                }
                mrs_import ( owner_session_id, items );
            }

            std::string dir = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            strncpy ( cfg->last_put_dir, dir.c_str (), sizeof ( cfg->last_put_dir ) - 1 );
            cfg->last_put_dir[sizeof ( cfg->last_put_dir ) - 1] = '\0';
            mzdisk_config_save ( cfg );
        }
        ImGuiFileDialog::Instance ()->Close ();
    }

    /* === #24 "Put file as..." (buňka D, chyba validace v patičce) ===
     * Stav je v data->dlg.put_as: kreslí panel, jehož dlg dialog vyvolal. */
    {
        /* řádky: zdroj, cílové jméno, pak buď znaková sada (Put MZF), nebo Start a Exec (raw put) */
        const char *labels[4];
        int label_count = 0;
        labels[label_count++] = _ ( "Source file" );
        labels[label_count++] = _ ( "Target name" );
        if ( data->dlg.put_as.is_mzf ) {
            labels[label_count++] = _ ( "MZF fname charset" );
        } else {
            labels[label_count++] = _ ( "Start" );
            labels[label_count++] = _ ( "Exec" );
        }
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
        if ( mzdisk_dlg_form_begin ( "mrs_put_as", &data->dlg.put_as.open, _ ( "Put file as..." ), labels,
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

            char tmp_name[9], tmp_ext[4];
            data->dlg.put_as.last_err = mzdsk_validate_83_name ( data->dlg.put_as.target_buf,
                MZDSK_NAMEVAL_FLAVOR_MRS, tmp_name, tmp_ext, &data->dlg.put_as.bad_char );

            const bool is_valid = ( data->dlg.put_as.last_err == MZDSK_NAMEVAL_OK );
            const bool length_only = ( data->dlg.put_as.last_err == MZDSK_NAMEVAL_NAME_TOO_LONG
                                    || data->dlg.put_as.last_err == MZDSK_NAMEVAL_EXT_TOO_LONG );

            /* Fokus a select-all buď při prvním zobrazení dialogu, nebo po změně
               charset roletky. */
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
                enter_pressed = ImGui::InputText ( "##mrs_put_target", data->dlg.put_as.target_buf,
                                                   sizeof ( data->dlg.put_as.target_buf ), input_flags );
            }
            ui_form_hint ( _ ( "Hint: 8 chars max for name, 3 for ext." ) );

            if ( data->dlg.put_as.is_mzf ) {
                /* Varianta Sharp MZ znakové sady pro odvození jména z MZF hlavičky.
                   Jen pro Put MZF (raw put nepoužívá konverzi). Po změně se jméno
                   přegeneruje a v dalším frame se InputText zaostří + vybere. */
                ui_form_row ( labels[2] );
                int cs_idx = ( data->dlg.put_as.charset == MZF_NAME_ASCII_JP ) ? 1 : 0;
                if ( ui_combo ( "##mrs_put_charset", &cs_idx, cs_items, 2 ) ) {
                    data->dlg.put_as.charset = ( cs_idx == 1 )
                        ? MZF_NAME_ASCII_JP : MZF_NAME_ASCII_EU;
                    mrs_derive_name_from_mzf ( data->dlg.put_as.src_path,
                        data->dlg.put_as.charset, data->dlg.put_as.target_buf,
                        sizeof ( data->dlg.put_as.target_buf ) );
                    data->dlg.put_as.refocus_name = true;
                }
            } else {
                /* STRT a EXEC adresy - jen pro raw put (MZF put je bere z MZF
                   hlavičky); uživatel je může editovat v hex formátu. */
                unsigned int v = (unsigned int) data->dlg.put_as.fstrt & 0xFFFF;
                ui_form_row ( labels[2] );
                if ( ui_hex_field ( "##mrs_put_strt", &v, 4 ) ) data->dlg.put_as.fstrt = (int) v;
                v = (unsigned int) data->dlg.put_as.fexec & 0xFFFF;
                ui_form_row ( labels[3] );
                if ( ui_hex_field ( "##mrs_put_exec", &v, 4 ) ) data->dlg.put_as.fexec = (int) v;
            }

            ui_form_row_nolabel ();
            (void) ui_checkbox ( _L ( "Auto-truncate on overflow" ), &data->dlg.put_as.auto_truncate );

            /* chyba validace v patičce; OK povolen pokud: validní jméno, NEBO (auto_truncate && jen délka) */
            char err_msg[128] = "";
            if ( !is_valid ) {
                mrs_put_format_error ( data->dlg.put_as.last_err, data->dlg.put_as.bad_char, err_msg, sizeof ( err_msg ) );
            }
            const bool ok_enabled = is_valid || ( data->dlg.put_as.auto_truncate && length_only );
            const int pr = mzdisk_dlg_form_end ( err_msg, _L ( "OK##mrs_put_ok" ), ok_enabled, enter_pressed );

            if ( pr == 0 ) {
                data->dlg.put_as.src_path[0] = '\0';
            } else if ( pr == 1 ) {
                char final_name[9], final_ext[4];
                if ( is_valid ) {
                    strncpy ( final_name, tmp_name, sizeof ( final_name ) );
                    strncpy ( final_ext, tmp_ext, sizeof ( final_ext ) );
                } else {
                    mrs_truncate_name ( data->dlg.put_as.target_buf, final_name, final_ext );
                }

                /* zápis přes import: existující jméno vyvolá dotaz jako drag and drop (bug 2026-12-14-013) */
                st_DND_IMPORT_ITEM it;
                memset ( &it, 0, sizeof ( it ) );
                it.kind = data->dlg.put_as.is_mzf ? DND_IMPORT_MZF_NAMED : DND_IMPORT_RAW_NAMED;
                snprintf ( it.path, sizeof ( it.path ), "%s", data->dlg.put_as.src_path );
                snprintf ( it.name, sizeof ( it.name ), "%s", final_name );
                snprintf ( it.ext, sizeof ( it.ext ), "%s", final_ext );
                it.fstrt = (uint16_t) data->dlg.put_as.fstrt;
                it.fexec = (uint16_t) data->dlg.put_as.fexec;
                mrs_import ( owner_session_id, std::vector<st_DND_IMPORT_ITEM> ( 1, it ) );

                data->dlg.put_as.src_path[0] = '\0';
            }
        }
    }
}


/**
 * @brief Zpracuje modální popupy panelu: Delete (#25), Rename (#26), chyba (#27),
 *        MZF Export Options (#28) a dotaz bulk Get (#23).
 *
 * Všechny dialogy mají stav per panel (`data->dlg`, `data->bulk_get`, ...):
 * modál se kreslí v okně panelu, jehož stav ho vyvolal. Dřívější modál
 * Set Addr (#29) nahradila pole Start a Exec v detailu (D3).
 *
 * @param data     Datový model panelu.
 * @param config   Konfigurace MRS FS.
 * @param detect   Výsledek detekce FS (reload panelu).
 * @param is_dirty Příznak neuložených změn session (nastaví se po změně disku).
 * @param cfg      Konfigurace aplikace (poslední adresáře, režim duplicit).
 * @param keys     Klíče IGFD session (Get MZF po modálu #28).
 * @param owner_session_id Id session panelu (kontrola cíle Get).
 * @param check    Kontrola cíle Get; NULL = bez kontroly.
 * @pre Uvnitř okna panelu, UI vlákno.
 */
static void process_popups ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                             st_MZDSK_DETECT_RESULT *detect, bool *is_dirty,
                             st_MZDISK_CONFIG *cfg, const st_MRS_DLG_KEYS *keys, uint64_t owner_session_id,
                             mzdisk_target_check_cb check )
{
    /* #25 Delete N files (buňka F) - stav je v data->dlg.
       s_del_names je jen pomocný buffer renderu (plní se každý snímek před modálem, nenese stav). */
    {
        static char s_del_names[PANEL_MRS_MAX_FILES][16];
        const char *del_items[PANEL_MRS_MAX_FILES];
        int del_count = 0;
        if ( data->dlg.pending_delete ) {
            for ( int i = 0; i < data->file_count; i++ ) {
                if ( !data->selected[i] ) continue;
                snprintf ( s_del_names[del_count], sizeof ( s_del_names[0] ), "%s.%s", data->files[i].name,
                           data->files[i].ext );
                del_items[del_count] = s_del_names[del_count];
                del_count++;
            }
        }
        char del_title[64];
        snprintf ( del_title, sizeof ( del_title ), ngettext ( "Delete %d file?", "Delete %d files?", del_count ),
                   del_count );
        if ( mzdisk_dlg_confirm_list ( "mrs_delete", &data->dlg.pending_delete, del_title, del_items, del_count,
                                       _L ( "Delete" ) ) == 1 ) {
            const int attempted = count_selected ( data );
            /* chybová hláška: řádek s vlastním důvodem pro každý soubor, který se smazat nepodařilo */
            char errors[512] = "";
            const int failed = panel_mrs_delete_selected ( data, config, NULL, errors, (int) sizeof ( errors ) );

            if ( failed < attempted ) {
                *is_dirty = true;
                mrs_reload ( data, detect );
            }
            if ( errors[0] ) {
                data->has_error = true;
                strncpy ( data->error_msg, errors, sizeof ( data->error_msg ) - 1 );
            }
        }
    }

    /* #26 Rename (buňka D) - stav je v data->dlg */
    {
        const bool idx_ok = ( data->dlg.rename_index >= 0 && data->dlg.rename_index < data->file_count );
        /* soubor mezitím zmizel (reload): nic k přejmenování */
        if ( !idx_ok ) data->dlg.pending_rename = false;
        char cur_name[16] = "";
        if ( idx_ok ) {
            const st_PANEL_MRS_FILE *f = &data->files[data->dlg.rename_index];
            snprintf ( cur_name, sizeof ( cur_name ), "%s.%s", f->name, f->ext );
        }
        const int rr = mzdisk_dlg_rename ( "mrs_rename", &data->dlg.pending_rename, cur_name, _ ( "New name (NAME.EXT)" ),
                                           data->dlg.rename_buf, (int) sizeof ( data->dlg.rename_buf ), NULL );
        if ( rr == 1 && idx_ok ) {
            st_PANEL_MRS_FILE *f = &data->files[data->dlg.rename_index];
            /* poslední tečka jako CLI: OK bez úprav u "kdos..   " nesmí jméno rozbít */
            char new_name[9], new_ext[4];
            bool has_ext = false;
            panel_mrs_split_name ( data->dlg.rename_buf, new_name, new_ext, &has_ext );

            en_MZDSK_RES res = panel_mrs_rename_file ( config, f,
                new_name, has_ext ? new_ext : NULL );
            if ( res == MZDSK_RES_OK ) {
                *is_dirty = true;
                /* ID souboru se přejmenováním nemění: přejmenovaný soubor zůstane vybraný, pokud ho filtr ukáže */
                const uint8_t fid = f->file_id;
                mrs_reload ( data, detect );
                for ( int k = 0; k < data->file_count; k++ ) {
                    if ( data->files[k].file_id == fid && data->dir.visible[k] ) {
                        panel_dir_select_only ( &data->dir, data->selected, k );
                        break;
                    }
                }
            } else {
                data->has_error = true;
                snprintf ( data->error_msg, sizeof ( data->error_msg ),
                           "%s: %s", data->dlg.rename_buf, _ ( mzdisk_dlg_res_reason ( res ) ) );
            }
        }
        if ( rr != -1 ) data->dlg.rename_index = -1;
    }

    /* #27 chyba operace (MM, bez řádku File); stav je per panel */
    (void) mzdisk_dlg_message ( "mrs_error", &data->has_error, _ ( "Error" ), data->error_msg );

    /* --- #28 MZF Export Options (single-file Get MZF; buňka D, ui_hex_field) --- */
    {
        st_PANEL_MRS_MZF_EXPORT *mo = &data->mzf_export;
        const char *labels[3] = { _ ( "Name" ), _ ( "Start" ), _ ( "Exec" ) };
        /* nejmenší šířka pole jména jako v modálu Rename (MZDISK_DLG_RENAME_FIELD_W v dialogs_imgui.cpp) */
        if ( mzdisk_dlg_form_begin ( "mrs_mzf_opts", &mo->show_opts, _ ( "MZF Export Options" ), labels, 3,
                                     ui_px ( 200.0f ) ) ) {
            ui_form_row ( labels[0] );
            {
                UiMonoFontScope mono;
                ImGui::InputText ( "##mrs_mzf_name", mo->name, sizeof ( mo->name ) );
            }
            unsigned int v = (unsigned int) mo->fstrt & 0xFFFF;
            ui_form_row ( labels[1] );
            if ( ui_hex_field ( "##mrs_mzf_strt", &v, 4 ) ) mo->fstrt = (int) v;
            v = (unsigned int) mo->fexec & 0xFFFF;
            ui_form_row ( labels[2] );
            if ( ui_hex_field ( "##mrs_mzf_exec", &v, 4 ) ) mo->fexec = (int) v;

            const int er = mzdisk_dlg_form_end ( NULL, _L ( "Export.." ), true, false );
            if ( er == 1 ) {
                mo->open_file_dlg = true;
            } else if ( er == 0 ) {
                mo->file_idx = -1;
            }
        }
    }

    /* Po confirm options otevřít file dialog. */
    if ( data->mzf_export.open_file_dlg ) {
        data->mzf_export.open_file_dlg = false;
        IGFD::FileDialogConfig fconfig;
        fconfig.countSelectionMax = 1;
        fconfig.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                      | ImGuiFileDialogFlags_ConfirmOverwrite;
        fconfig.path = mzdisk_config_dialog_dir ( cfg, cfg->last_get_dir );
        char mzfname[24];
        snprintf ( mzfname, sizeof ( mzfname ), "%s.mzf", data->mzf_export.name );
        mzdisk_fs_safe_name ( mzfname, sizeof ( mzfname ) );
        fconfig.fileName = mzfname;
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( keys->get_mzf, _ ( "Export to MZF" ), ".mzf", fconfig );
    }

    /* #23 dotaz bulk Get (Skip / Rename / Overwrite, Apply to all). */
    st_MRS_GET_CTX gc = { data, config, owner_session_id, check, data->bulk_get.is_mzf, nullptr };
    const st_PANEL_BULK_GET_SRC src = mrs_get_src ( &gc, cfg );
    if ( panel_bulk_get_ask ( "mrs_bulk_get_ask", &data->bulk_get.run, &src ) ) mrs_bulk_get_finish ( data );
}


/* =========================================================================
 * Hlavní render funkce
 * ========================================================================= */

extern "C" void panel_mrs_render ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                    st_MZDSK_DETECT_RESULT *detect, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                    uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check )
{
    if ( !data || !data->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No MRS directory data." ) );
        return;
    }

    st_MRS_DLG_KEYS keys;
    mrs_dlg_keys_init ( &keys, owner_session_id );

    render_directory_tab ( data, config, detect, is_dirty, cfg, owner_session_id, busy, &keys );

    /* popupy a dialogy jsou na úrovni okna, za obsahem */
    process_popups ( data, config, detect, is_dirty, cfg, &keys, owner_session_id, check );
    process_dialogs ( data, config, cfg, &keys, owner_session_id, check );
}


/* =========================================================================
 *  MRS Maintenance tab
 * ========================================================================= */


extern "C" bool panel_mrs_maintenance_render ( st_PANEL_MRS_DATA *data,
                                               st_FSMRS_CONFIG *config,
                                               st_MZDSK_DETECT_RESULT *detect,
                                               bool *is_dirty,
                                               st_MZDISK_BG_JOB *job,
                                               bool busy )
{
    bool start_defrag = false;

    /* Karty pod sebou (koncept d3-maint-v2, buňka C); během úlohy jsou tlačítka
       zakázaná a výsledek ukazuje jen karta operace `job->op` (K06). */

    /* defragmentace běží jako úloha session, průběh a výsledek v `job`;
       konfiguraci MRS po konci obnoví nová detekce v reload_panels */
    if ( panel_maint_card_begin ( "mrs_maint_defrag", _ ( "Defragmentation" ),
                                  _ ( "Reads all files into memory, formats file area, and writes files sequentially without gaps. System area is preserved." ),
                                  _L ( "Defragment" ), !busy ) ) {
        data->dlg.pending_defrag = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_DEFRAG, busy, "defrag_log" );
    panel_maint_card_end ();

    if ( panel_maint_card_begin ( "mrs_maint_format", _ ( "Format (File Area)" ),
                                  _ ( "Reinitializes FAT and directory. System area (boot + MRS driver) is preserved. All files become inaccessible." ),
                                  _L ( "Format File Area" ), !busy ) ) {
        data->dlg.pending_format = true;
    }
    panel_maint_job_view ( job, MZDISK_MAINT_OP_FORMAT, busy, "format_log" );
    panel_maint_card_end ();

    /* ======= Potvrzovací dialogy (stav je v data->dlg, kreslí panel, jehož dlg je vyvolal) ======= */

    /* #30 Defragmentation (buňka A): po potvrzení ji spustí volající jako úlohu session */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Defragmentation" );
        c.text = _ ( "This will read all files into memory, format the file area, and write files sequentially without gaps. System area (boot code, MRS driver) will be preserved." );
        c.warning = _ ( "WARNING: If the process is interrupted, data may be lost!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Defragment" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "mrs_defrag_confirm", &data->dlg.pending_defrag, &c ) == 1 && !busy ) {
            start_defrag = true;
        }
    }

    /* #31 Format File Area (buňka A) */
    {
        st_MZDISK_DLG_CONFIRM c;
        memset ( &c, 0, sizeof ( c ) );
        c.title = _ ( "Format File Area" );
        c.text = _ ( "This will reinitialize the FAT table and directory. All files will become inaccessible. System area (boot code, MRS driver) will be preserved." );
        c.warning = _ ( "WARNING: This operation cannot be undone!" );
        c.warning_tone = UI_FOOTER_TONE_ERROR;
        c.confirm_label = _L ( "Format" );
        c.destructive = true;
        if ( mzdisk_dlg_confirm ( "mrs_format_confirm", &data->dlg.pending_format, &c ) == 1 && !busy ) {
            en_MZDSK_RES res = fsmrs_format_fs ( config->disc, config->fat_block );
            /* výsledek v kartě a ve stavovém řádku (mzdisk_session_poll_job), K06 */
            mzdisk_bg_job_set_result ( job, MZDISK_MAINT_OP_FORMAT, res );
            /* neúspěch označí a obnoví mzdisk_session_poll_job() (obraz mohl být přepsán napůl) */
            if ( res == MZDSK_RES_OK ) {
                /* reinicializovat config z nové FAT */
                en_MZDSK_RES init_res = fsmrs_init ( config->disc, config->fat_block, config );
                (void) init_res;
                *is_dirty = true;
                panel_mrs_load ( data, detect );
            }
        }
    }

    /* modál výsledku #32 zmizel (K06): výsledek je v kartě a ve stavovém řádku */
    return start_defrag;
}

