/**
 * @file panel_raw_io_imgui.cpp
 * @brief ImGui rendering okna Raw I/O (formulář dávky D2).
 *
 * Nemodální formulářové okno session (uikit `ui_window_begin`, druh
 * UI_WINDOW_KIND_FORM, automatická velikost) podle konceptu
 * `d2-rawio-v1.png` (`d2-rawio.spec.md`). Get (export) a Put (import)
 * sdílejí tělo formuláře:
 *   - Mode a Sector Order (segmentové přepínače, u Sector Order značka
 *     nápovědy),
 *   - Track / Sector: Start Track, Start Sector, Count; Block: Start Block,
 *     Count a vždy rozbalený oddíl Origin (Origin Track, Origin Sector,
 *     First Block #, Sectors/Block),
 *   - oddíl Data: Invert, Byte offset, Byte count (s nápovědou pod polem),
 *   - oddíl File: Path s Browse..., File offset, u Put "Whole file (auto
 *     count)",
 *   - patička: výsledek (úspěch tónem INFO, chyba tónem ERROR), Close a Get
 *     nebo Put.
 * Všechna čísla jsou `ui_stepper_int_ex()` s dnešními kroky (Ctrl = rychlý
 * krok, K07). Put se potvrzuje destruktivním modálem vrstvy dialogů (#44).
 * Esc = Close (jen bez aktivního pole), Enter = Get / Put jen mimo textová
 * pole.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/igfd/ImGuiFileDialog.h"
#include "file_dialogs_imgui.h"
#include "file_places_imgui.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_window.h"

#include <climits>
#include <cstdio>
#include <cstring>

#include "dialogs_imgui.h"

extern "C" {
#include "panels/panel_raw_io.h"
#include "i18n.h"
}


static_assert ( PANEL_RAW_IO_RECENTER_FRAMES == UI_MODAL_RECENTER_FRAMES,
                "PANEL_RAW_IO_RECENTER_FRAMES must match UI_MODAL_RECENTER_FRAMES" );


/** @brief Základ klíče IGFD file dialogu Raw I/O; skutečný klíč je "RawIOFileDlg-<id session>" (IGFD je singleton, klíč drží dialog v okně své session). */
static const char *RAW_IO_FILE_DIALOG_KEY = "RawIOFileDlg";

/**
 * @brief Popisky segmentů režimu adresování jako msgid (index = en_HEXDUMP_ADDR_MODE).
 *
 * Stejné msgid jako lišta Hexdumpu; překládá je panel_raw_io_render() do
 * lokálního pole při každém snímku (změna jazyka za běhu se projeví hned).
 */
static const char *const s_addr_mode_msgids[] = {
    N_ ( "Track / Sector" ),
    N_ ( "Block" ),
};

/**
 * @brief Popisky segmentů pořadí sektorů jako msgid (index = en_HEXDUMP_SECTOR_ORDER).
 *
 * Stejné msgid jako inspektor Hexdumpu; překlad jako s_addr_mode_msgids.
 */
static const char *const s_sector_order_msgids[] = {
    N_ ( "ID" ),
    /* TRANSLATORS: zkratka fyzického pořadí sektorů */
    N_ ( "Phys" ),
};

/** @brief Výchozí šířka okna v logických px (spec d2-rawio); delší překlad okno rozšíří. */
#define RAW_IO_WINDOW_W 520.0f

/** @brief Mez "bez meze" pro Start Block a First Block # (dnes i záporné hodnoty). */
#define RAW_IO_BLOCK_LIMIT 999999

/** @brief Největší číslo sektoru (ID) v polích Start Sector a Origin Sector (typ uint16_t). */
#define RAW_IO_SECTOR_MAX 65535

/** @brief Počet popisků formuláře (pole labels v panel_raw_io_render()). */
#define RAW_IO_LABEL_COUNT 14


/** @brief Text bubliny u Sector Order. */
static const char *sector_order_help ( void )
{
    return _ ( "ID: Advances by sector ID (1, 2, 3, ...). "
               "Skips non-sequential IDs.\n\n"
               "Phys: Advances by physical position on the track." );
}


/** @brief Text bubliny u "Whole file (auto count)". */
static const char *whole_file_help ( void )
{
    return _ ( "When checked, the whole file from 'File offset' onward is "
               "written. Count and Byte count are ignored." );
}


/**
 * @brief Řádek formuláře s číselným polem s kroky (`ui_stepper_int_ex()`).
 *
 * @param label     Přeložený popisek řádku.
 * @param id        ID prvku.
 * @param value     Hodnota (vstup i výstup).
 * @param min       Nejmenší hodnota.
 * @param max       Největší hodnota (>= min).
 * @param step_fast Krok při drženém Ctrl (krok tlačítek je vždy 1).
 * @param field_w   Šířka textové části v px.
 * @return true = hodnota se změnila.
 * @pre Uvnitř formuláře okna Raw I/O.
 */
static bool stepper_row ( const char *label, const char *id, int *value, int min, int max, int step_fast,
                          float field_w )
{
    ui_form_row ( label );
    return ui_stepper_int_ex ( id, value, min, max, 1, step_fast, field_w, NULL );
}


/**
 * @brief Řádky adresace v režimu Track / Sector: Start Track, Start Sector, Count.
 *
 * @param data           Datový model Raw I/O.
 * @param count_disabled Count zakázaný (Put s "Whole file").
 * @param field_w        Šířka textové části steppers v px.
 * @param labels         Popisky formuláře (indexy jako v panel_raw_io_render()).
 */
static void render_ts_rows ( st_PANEL_RAW_IO_DATA *data, bool count_disabled, float field_w,
                             const char *const *labels )
{
    int track = (int) data->start_track;
    if ( stepper_row ( labels[2], "##start_track", &track, 0, (int) data->max_track, 10, field_w ) ) {
        data->start_track = (uint16_t) track;
    }

    int sector = (int) data->start_sector;
    if ( stepper_row ( labels[3], "##start_sector", &sector, 1, RAW_IO_SECTOR_MAX, 1, field_w ) ) {
        data->start_sector = (uint16_t) sector;
    }

    ui_form_disabled_begin ( count_disabled );
    int count = (int) data->sector_count;
    if ( stepper_row ( labels[4], "##sector_count", &count, 1, INT_MAX, 10, field_w ) ) {
        data->sector_count = (int32_t) count;
    }
    ui_form_disabled_end ();
}


/**
 * @brief Řádky adresace v režimu Block: Start Block, Count a oddíl Origin (vždy rozbalený, K20).
 *
 * @param data           Datový model Raw I/O.
 * @param count_disabled Count zakázaný (Put s "Whole file").
 * @param field_w        Šířka textové části steppers v px.
 * @param labels         Popisky formuláře (indexy jako v panel_raw_io_render()).
 */
static void render_block_rows ( st_PANEL_RAW_IO_DATA *data, bool count_disabled, float field_w,
                                const char *const *labels )
{
    int block = (int) data->start_block;
    if ( stepper_row ( labels[5], "##start_block", &block, -RAW_IO_BLOCK_LIMIT, RAW_IO_BLOCK_LIMIT, 10, field_w ) ) {
        data->start_block = (int32_t) block;
    }

    ui_form_disabled_begin ( count_disabled );
    int count = (int) data->block_count;
    if ( stepper_row ( labels[4], "##block_count", &count, 1, INT_MAX, 10, field_w ) ) {
        data->block_count = (int32_t) count;
    }
    ui_form_disabled_end ();

    ui_form_section ( _ ( "Origin" ) );

    int ot = (int) data->block_config.origin_track;
    if ( stepper_row ( labels[6], "##rio_orig_track", &ot, 0, (int) data->max_track, 1, field_w ) ) {
        data->block_config.origin_track = (uint16_t) ot;
    }

    int os = (int) data->block_config.origin_sector;
    if ( stepper_row ( labels[7], "##rio_orig_sector", &os, 1, RAW_IO_SECTOR_MAX, 1, field_w ) ) {
        data->block_config.origin_sector = (uint16_t) os;
    }

    int fb = (int) data->block_config.first_block;
    if ( stepper_row ( labels[8], "##rio_first_block", &fb, -RAW_IO_BLOCK_LIMIT, RAW_IO_BLOCK_LIMIT, 1, field_w ) ) {
        data->block_config.first_block = (int32_t) fb;
    }

    int spb = (int) data->block_config.sectors_per_block;
    if ( stepper_row ( labels[9], "##rio_sec_per_block", &spb, 1, PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK, 1,
                       field_w ) ) {
        data->block_config.sectors_per_block = (uint16_t) spb;
    }

    /* ruční změna počátku vypne mapování bloků knihovnou CP/M (P-CP/M80) */
    panel_raw_io_block_config_edited ( data );
}


/**
 * @brief Destruktivní potvrzení Put (#44): "Write data from file to disk?".
 *
 * Buňka A vrstvy dialogů: řádek File s cestou (neproporcionálně), varování
 * v patičce tónem ERROR, červené Write bez Enteru. Write zapíše data na
 * disk; při úspěchu nastaví *is_dirty a obnoví sektor v hexdumpu.
 *
 * @param data     Datový model; řídí ho data->show_put_confirm.
 * @param disc     Otevřený disk.
 * @param hd       Data hexdumpu session (refresh po zápisu); smí být NULL.
 * @param is_dirty Příznak neuložených změn session; smí být NULL.
 * @pre Uvnitř okna Raw I/O (modál stojí nad ním), UI vlákno.
 */
static void render_put_confirm ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc, st_PANEL_HEXDUMP_DATA *hd,
                                 bool *is_dirty )
{
    const st_MZDISK_DLG_ROW rows[1] = { { _ ( "File" ), data->filepath, true } };
    st_MZDISK_DLG_CONFIRM c = {};
    c.title = _ ( "Write data from file to disk?" );
    c.rows = rows;
    c.row_count = 1;
    c.warning = _ ( "This will overwrite disk sectors. Continue?" );
    c.warning_tone = UI_FOOTER_TONE_ERROR;
    c.confirm_label = _L ( "Write" );
    c.destructive = true;
    if ( mzdisk_dlg_confirm ( "raw_io_put_confirm", &data->show_put_confirm, &c ) != 1 ) return;

    if ( panel_raw_io_execute_put ( data, disc ) == MZDSK_RES_OK ) {
        if ( is_dirty ) *is_dirty = true;
        /* hexdump drží kopii naposledy přečteného sektoru; bez obnovy by ukazoval
           starý obsah. refresh, ne read_sector: neuloženou editaci nepřepíše
           (přepočet počká přes refresh_pending, D5 úkol 3) */
        if ( hd ) panel_hexdump_refresh ( hd, disc );
    }
}


/**
 * @brief Provede Get s kontrolou cíle; soubor, který celý zapsal, další Get v tomto okně přepíše bez dotazu.
 *
 * Po vložení na File offset větší než 0 se přepis celého souboru dál potvrzuje: zbytek jeho obsahu není z Raw I/O.
 *
 * @param data     Datový model.
 * @param disc     Otevřený disk.
 * @param owner_id Id session okna.
 * @param check    Kontrola cíle proti otevřeným oknům; NULL = bez kontroly.
 */
static void run_get ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc, uint64_t owner_id, mzdisk_target_check_cb check )
{
    if ( panel_raw_io_execute_get_checked ( data, disc, check ? check ( owner_id, data->filepath ) : MZDISK_TARGET_OK )
         == MZDSK_RES_OK && data->file_offset == 0 ) {
        snprintf ( data->overwrite_ok, sizeof ( data->overwrite_ok ), "%s", data->filepath );
    }
}


/**
 * @brief Dotaz na přepis existujícího souboru při Get s cestou napsanou do pole (souborový dialog se ptá sám).
 *
 * Soubor otevřený v některém okně Get i po potvrzení odmítne (kontrola cíle těsně před zápisem).
 *
 * @param data     Datový model; řídí ho data->show_get_confirm.
 * @param disc     Otevřený disk.
 * @param owner_id Id session okna.
 * @param check    Kontrola cíle proti otevřeným oknům; NULL = bez kontroly.
 * @pre Uvnitř okna Raw I/O (modál stojí nad ním), UI vlákno.
 */
static void render_get_confirm ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc, uint64_t owner_id,
                                 mzdisk_target_check_cb check )
{
    const st_MZDISK_DLG_ROW rows[1] = { { _ ( "File" ), data->filepath, true } };
    st_MZDISK_DLG_CONFIRM c = {};
    c.title = _ ( "File already exists" );
    c.rows = rows;
    c.row_count = 1;
    c.confirm_label = _L ( "Overwrite" );
    c.destructive = true;
    if ( mzdisk_dlg_confirm ( "raw_io_get_confirm", &data->show_get_confirm, &c ) == 1 ) run_get ( data, disc, owner_id, check );
}


extern "C" void panel_raw_io_render ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc,
                                       st_PANEL_HEXDUMP_DATA *hd,
                                       bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                       uint64_t owner_id, mzdisk_target_check_cb check )
{
    if ( !data || !data->is_open ) return;

    const bool is_get = ( data->action == RAW_IO_ACTION_GET );
    /* Put "celý soubor": Count a Byte count se počítají z velikosti souboru */
    const bool whole_file_active = !is_get && data->put_whole_file;
    const bool block_mode = ( data->addr_mode == HEXDUMP_ADDR_BLOCK );

    /* přeložené popisky segmentů (msgid v s_addr_mode_msgids a s_sector_order_msgids) */
    const char *addr_mode_labels[2] = { _ ( s_addr_mode_msgids[0] ), _ ( s_addr_mode_msgids[1] ) };
    const char *sector_order_labels[2] = { _ ( s_sector_order_msgids[0] ), _ ( s_sector_order_msgids[1] ) };

    /* indexy: 0 Mode, 1 Sector Order, 2-4 T/S, 5 Start Block, 6-9 Origin, 10-11 Data, 12-13 File;
     * sloupec popisků se měří ze všech, takže se při přepnutí Mode nemění */
    const char *labels[RAW_IO_LABEL_COUNT] = {
        _ ( "Mode" ), _ ( "Sector Order" ), _ ( "Start Track" ), _ ( "Start Sector" ), _ ( "Count" ),
        _ ( "Start Block" ), _ ( "Origin Track" ), _ ( "Origin Sector" ), _ ( "First Block #" ),
        _ ( "Sectors/Block" ), _ ( "Byte offset" ), _ ( "Byte count" ), _ ( "Path" ), _ ( "File offset" )
    };

    /* sloupec prvků: nejširší z přepínače Mode, přepínače Sector Order se značkou a stepperu */
    const float field_w = ui_stepper_field_width ( 0, 9999999 );
    float control_px = ui_segmented_fit_width ( addr_mode_labels, 2 );
    const float order_w = ui_segmented_fit_width ( sector_order_labels, 2 );
    if ( order_w + ui_help_marker_width () > control_px ) control_px = order_w + ui_help_marker_width ();
    const float stepper_w = ui_stepper_width ( field_w, NULL );
    if ( stepper_w > control_px ) control_px = stepper_w;
    const float win_w = ui_form_fit_window_width ( RAW_IO_WINDOW_W, labels, RAW_IO_LABEL_COUNT, control_px );

    /* jedinečné ID okna na session (víc sessions může mít Raw I/O otevřené současně) */
    char win_id[48];
    char dlg_key[48];
    snprintf ( dlg_key, sizeof ( dlg_key ), "%s-%llu", RAW_IO_FILE_DIALOG_KEY, (unsigned long long) owner_id );
    if ( owner_id != 0 ) {
        snprintf ( win_id, sizeof ( win_id ), "RawIOWin-%llu", (unsigned long long) owner_id );
    } else {
        snprintf ( win_id, sizeof ( win_id ), "RawIOWin" );
    }

    st_UI_WINDOW_SPEC spec = {};
    spec.title = is_get ? _ ( "Raw I/O - Get (Export)" ) : _ ( "Raw I/O - Put (Import)" );
    spec.id = win_id;
    spec.w = win_w;
    spec.min_w = win_w;
    spec.flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse;
    spec.place = UI_WINDOW_PLACE_NONE;
    spec.kind = UI_WINDOW_KIND_FORM;

    /* nad oknem session, horní hrana na 12 % jeho výšky; při změně Mode horní hrana drží (K20) */
    mzdisk_dlg_place_next_window ( &data->recenter_frames, 0.12f );
    /* okno disku jiná okna nehostí: bez třídy by ImGui Raw I/O vložil do hlavního okna, pod okno disku */
    mzdisk_dlg_window_class ();

    bool open = data->is_open;
    bool browse = false;
    if ( ui_window_begin ( &spec, &open ) ) {
        /* Esc se posuzuje před prvky (aktivní pole a otevřená roleta ho vyřizují samy) */
        if ( ui_window_escape_pressed () ) open = false;

        ui_form_set_next_control_need ( control_px );
        if ( ui_form_begin ( "raw_io_form", labels, RAW_IO_LABEL_COUNT ) ) {
            /* Mode */
            ui_form_row ( labels[0] );
            {
                int mode = (int) data->addr_mode;
                ImGui::SetNextItemWidth ( ui_segmented_fit_width ( addr_mode_labels, 2 ) );
                if ( ui_segmented ( "##rio_addr_mode", addr_mode_labels, 2, &mode ) ) {
                    data->addr_mode = (en_HEXDUMP_ADDR_MODE) mode;
                }
            }

            /* Sector Order + nápověda */
            ui_form_row ( labels[1] );
            {
                int sord = (int) data->sector_order;
                ImGui::SetNextItemWidth ( order_w );
                if ( ui_segmented ( "##rio_sector_order", sector_order_labels, 2, &sord ) ) {
                    data->sector_order = (en_HEXDUMP_SECTOR_ORDER) sord;
                }
                ui_help_marker ( sector_order_help () );
            }

            if ( block_mode ) {
                render_block_rows ( data, whole_file_active, field_w, labels );
            } else {
                render_ts_rows ( data, whole_file_active, field_w, labels );
            }

            ui_form_section ( _ ( "Data" ) );
            ui_form_row_nolabel ();
            ui_checkbox ( _L ( "Invert (XOR 0xFF)" ), &data->invert );

            int boff = (int) data->byte_offset;
            if ( stepper_row ( labels[10], "##byte_offset", &boff, 0, INT_MAX, 16, field_w ) ) {
                data->byte_offset = (int32_t) boff;
            }

            ui_form_disabled_begin ( whole_file_active );
            int bcnt = (int) data->byte_count;
            if ( stepper_row ( labels[11], "##byte_count", &bcnt, 0, INT_MAX, 16, field_w ) ) {
                data->byte_count = (int32_t) bcnt;
            }
            ui_form_hint ( _ ( "0 = all (no limit)" ) );
            ui_form_disabled_end ();

            ui_form_section ( _ ( "File" ) );
            ui_form_row ( labels[12] );
            ui_path_field ( "##rio_filepath", data->filepath, (int) sizeof ( data->filepath ), NULL, &browse );

            /* File offset je int64_t, stepper pracuje s int: větší hodnota se ořízne na INT_MAX */
            int foff = ( data->file_offset > (int64_t) INT_MAX ) ? INT_MAX : (int) data->file_offset;
            if ( stepper_row ( labels[13], "##file_offset", &foff, 0, INT_MAX, 256, field_w ) ) {
                data->file_offset = (int64_t) foff;
            }

            /* Put: celý soubor od File offset (Count a Byte count se ignorují) */
            if ( !is_get ) {
                ui_form_row_nolabel ();
                ui_checkbox ( _L ( "Whole file (auto count)" ), &data->put_whole_file );
                ui_help_marker ( whole_file_help () );
            }

            ui_form_end ();
        }

        /* patička: výsledek poslední operace (úspěch INFO, chyba ERROR, K11), Close a Get / Put */
        st_UI_FOOTER_MESSAGE msgs[2] = {
            { ( data->show_success && data->success_msg[0] ) ? data->success_msg : NULL, UI_FOOTER_TONE_INFO },
            { ( data->show_error && data->error_msg[0] ) ? data->error_msg : NULL, UI_FOOTER_TONE_ERROR },
        };
        const char *footer[2] = { _L ( "Close" ), is_get ? _L ( "Get" ) : _L ( "Put" ) };
        ui_dialog_footer_begin_messages ( msgs, 2, footer, 2 );
        if ( ui_dialog_footer_button ( footer[0], UI_BUTTON_DEFAULT ) ) open = false;
        const bool can_exec = ( data->filepath[0] != '\0' );
        if ( !can_exec ) ImGui::BeginDisabled ();
        /* Enter = Get / Put jen mimo textová pole: Enter v poli (stepper, cesta) jen dokončí zápis */
        const bool enter_ok = !ImGui::GetIO ().WantTextInput;
        if ( ui_dialog_footer_button_ex ( footer[1], UI_BUTTON_PRIMARY, enter_ok ) ) {
            if ( is_get ) {
                /* nedovolený cíl se odmítne hned, bez dotazu na přepis */
                const bool target_ok = !check || check ( owner_id, data->filepath ) == MZDISK_TARGET_OK;
                if ( target_ok && panel_raw_io_get_needs_confirm ( data ) ) data->show_get_confirm = true;
                else run_get ( data, disc, owner_id, check );
            } else {
                data->show_put_confirm = true;
            }
        }
        if ( !can_exec ) ImGui::EndDisabled ();
        ui_dialog_footer_end ();

        render_put_confirm ( data, disc, hd, is_dirty );
        render_get_confirm ( data, disc, owner_id, check );
    }

    if ( browse ) {
        IGFD::FileDialogConfig igfd_cfg;
        igfd_cfg.path = mzdisk_config_dialog_dir ( cfg, is_get ? cfg->last_get_dir : cfg->last_put_dir );
        igfd_cfg.countSelectionMax = 1;
        igfd_cfg.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles;
        if ( is_get ) igfd_cfg.flags |= ImGuiFileDialogFlags_ConfirmOverwrite;
        /* Regex ((.*)) místo .*: IGFD považuje ".*" za "soubor s tečkou a libovolnou příponou",
           takže skryje soubory bez přípony; (( ... )) matchuje úplně vše. */
        mzdisk_places_before_open ();
        ImGuiFileDialog::Instance ()->OpenDialog ( dlg_key, _ ( "Select File" ), "((.*))", igfd_cfg );
    }

    /* výběr souboru patří oknu Raw I/O: s rodičem v okně session by ho Raw I/O s vlastním oknem systému
       zakrylo (bug 2026-12-17-016) */
    if ( mzdisk_file_dialog_display ( dlg_key, NULL ) ) {
        if ( ImGuiFileDialog::Instance ()->IsOk () ) {
            std::string fpath = ImGuiFileDialog::Instance ()->GetFilePathName ();
            std::string dpath = ImGuiFileDialog::Instance ()->GetCurrentPath ();
            snprintf ( data->filepath, sizeof ( data->filepath ), "%s", fpath.c_str () );
            /* uložit poslední adresář */
            if ( is_get ) {
                /* na přepis existujícího souboru se dialog už zeptal */
                snprintf ( data->overwrite_ok, sizeof ( data->overwrite_ok ), "%s", data->filepath );
                snprintf ( cfg->last_get_dir, sizeof ( cfg->last_get_dir ), "%s", dpath.c_str () );
            } else {
                snprintf ( cfg->last_put_dir, sizeof ( cfg->last_put_dir ), "%s", dpath.c_str () );
            }
        }
        ImGuiFileDialog::Instance ()->Close ();
    }
    ui_window_end ();

    if ( !open ) {
        data->is_open = false;
        /* potvrzení Put a Get zaniká s oknem */
        data->show_put_confirm = false;
        data->show_get_confirm = false;
    }
}
