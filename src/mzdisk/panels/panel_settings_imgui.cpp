/**
 * @file panel_settings_imgui.cpp
 * @brief ImGui rendering Settings okna.
 *
 * Formulářové okno (uikit `ui_window_begin`, druh UI_WINDOW_KIND_FORM, vzor
 * form-b): řádky Language (roletka s vlajkami) a UI scale (posuvník 75 až
 * 150 %, krok 5 %), oddíly Export, Drag&Drop, Windows a Settings Folder
 * (cesta adresáře nastavení, Open Folder, Reset Settings... s potvrzovacím
 * modálem a řádek hlášky), patička Cancel / Save. Změny se zapisují do configu přímo (náhled; jazyk
 * a měřítko UI se projeví hned, měřítko tažené myší až po puštění jezdce).
 * Save volá panel_settings_commit(), Cancel, Esc a křížek
 * panel_settings_cancel() (vrátí jen pole okna). Příznaky v data
 * signalizují app_imgui.cpp, jaké akce provést.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_window.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>

#include "dialogs_imgui.h"

#include "app.h"
#include "config.h"
#include "fs_utf8.h"

extern "C" {
#include "panels/panel_settings.h"
#include "texture_utils.h"
#include "i18n.h"
}


/* ====================================================================
 *  Textury vlajek (lazy loading)
 * ==================================================================== */

/** @brief Textury vlajek - 0 = ještě nenačtené. */
static mzdisk_texture_t s_flag_textures[PANEL_SETTINGS_LANG_COUNT] = {};

/** @brief Příznak: textury byly načteny. */
static bool s_flags_loaded = false;


/**
 * @brief Načte textury vlajek (volat jednou při prvním otevření).
 *
 * Relativní cesty z panel_settings_get_flag_paths() spojí s kořenem zdrojů
 * mzdisk_app_resource_root() ("" = pracovní adresář). Vlajka, jejíž cesta
 * se nevejde do bufferu nebo se nenačte, zůstane MZDISK_TEXTURE_INVALID
 * (combo ji vynechá); další pokus už neproběhne.
 *
 * @pre Existuje kontext OpenGL (volá se uvnitř snímku).
 */
static void load_flag_textures ( void )
{
    if ( s_flags_loaded ) return;
    s_flags_loaded = true;
    const char * const *paths = panel_settings_get_flag_paths ();
    const char *root = mzdisk_app_resource_root ();
    for ( int i = 0; i < PANEL_SETTINGS_LANG_COUNT; i++ ) {
        char path[MZDISK_CONFIG_PATH_MAX];
        if ( mzdisk_fs_path_join ( root, paths[i], path, sizeof ( path ) ) != 0 ) {
            s_flag_textures[i] = MZDISK_TEXTURE_INVALID;
            continue;
        }
        s_flag_textures[i] = mzdisk_texture_load_png ( path, nullptr, nullptr );
    }
}


/**
 * @brief Uvolní textury vlajek (audit M-33).
 *
 * Volat před ImGui shutdown při ukončování aplikace. OS by textury
 * uvolnil sám, ale explicitní cleanup uklidí log valgrindu a chrání
 * případné budoucí hot-reload.
 */
extern "C" void panel_settings_shutdown ( void )
{
    for ( int i = 0; i < PANEL_SETTINGS_LANG_COUNT; i++ ) {
        if ( s_flag_textures[i] != MZDISK_TEXTURE_INVALID ) {
            mzdisk_texture_free ( s_flag_textures[i] );
            s_flag_textures[i] = MZDISK_TEXTURE_INVALID;
        }
    }
    s_flags_loaded = false;
}


/* ====================================================================
 *  Pomocná funkce: vlajka + text na řádek
 * ==================================================================== */

/**
 * @brief Vykreslí vlajku a text na jednom řádku (pro combo items).
 *
 * @param idx Index jazyka.
 * @param name Zobrazovaný název jazyka.
 */
static void render_flag_and_name ( int idx, const char *name )
{
    if ( s_flag_textures[idx] != MZDISK_TEXTURE_INVALID ) {
        /* vertikálně centrovat vlajku s textem */
        float text_h = ImGui::GetTextLineHeight ();
        float flag_h = ui_px ( 9 );
        float offset_y = ( text_h - flag_h ) * 0.5f;
        ImVec2 cursor = ImGui::GetCursorPos ();
        ImGui::SetCursorPos ( ImVec2 ( cursor.x, cursor.y + offset_y ) );
        ImGui::Image ( (ImTextureID)(intptr_t) s_flag_textures[idx], ImVec2 ( ui_px ( 14 ), flag_h ) );
        ImGui::SameLine ();
        /* vrátit vertikální pozici pro text */
        ImGui::SetCursorPosY ( cursor.y );
    }
    ImGui::TextUnformatted ( name );
}



/* ====================================================================
 *  Stav okna mezi snímky
 * ==================================================================== */

/** @brief Okno bylo otevřené v minulém snímku (detekce otevření kvůli poloze a stavu posuvníku). */
static bool s_was_open = false;

/** @brief Počítadlo snímků s vnucenou polohou okna (mzdisk_dlg_place_next_window()). */
static int s_place_frames = 0;

/** @brief Krok měřítka UI v procentech; meze MZDISK_CONFIG_UI_SCALE_MIN a _MAX jsou jeho násobky. */
static const float s_scale_step = 5.0f;

/** @brief Hodnota posuvníku měřítka při tažení myší (do configu jde až po puštění). */
static float s_scale_drag = 0.0f;

/** @brief Posuvník měřítka se táhne a s_scale_drag čeká na zápis do configu. */
static bool s_scale_pending = false;


/**
 * @brief Texty voleb režimu duplicit (Export i Drag&Drop) v pořadí en_MZDSK_EXPORT_DUP_MODE.
 *
 * @param names Výstup: MZDSK_EXPORT_DUP_COUNT přeložených textů (platí do změny jazyka).
 */
static void dup_mode_names ( const char *names[MZDSK_EXPORT_DUP_COUNT] )
{
    names[MZDSK_EXPORT_DUP_RENAME]    = _ ( "Auto rename (~N)" );
    names[MZDSK_EXPORT_DUP_OVERWRITE] = _ ( "Overwrite" );
    names[MZDSK_EXPORT_DUP_SKIP]      = _ ( "Skip" );
    names[MZDSK_EXPORT_DUP_ASK]       = _ ( "Ask" );
}


/**
 * @brief Text bubliny u volby Drag&Drop (stejný v bublině prvku i ve značce nápovědy).
 *
 * Bez pevných zalomení: bublinu zalamuje ui_tooltip() na UI_TOOLTIP_WRAP.
 * Věta o CP/M chuser zanikla (D6): změna usera při kolizi jmen dál končí
 * chybou se jménem souboru (rozhodnutí Michala).
 */
static const char *dnd_help_text ( void )
{
    return _ ( "What to do when a file dropped from another window has the same name as a file on the target disk." );
}


/** @brief Text bubliny u tlačítka Reset Settings... (zalamuje ui_tooltip()). */
static const char *reset_help_text ( void )
{
    return _ ( "Restores default settings. The recent files list and remembered folders are kept. The window layout returns to default after restart." );
}


/** @brief Text bubliny u volby otevírání v novém okně. */
static const char *window_help_text ( void )
{
    return _ ( "File > Open Disk and Recent open the DSK in a new detached window instead of replacing the disk in the current window." );
}


/**
 * @brief Šířka vlajky v rozbalovacím poli jazyka včetně mezery k textu, v px.
 * @return 0, když textura vlajky chybí.
 */
static float flag_slot_width ( int idx )
{
    if ( idx < 0 || idx >= PANEL_SETTINGS_LANG_COUNT || s_flag_textures[idx] == MZDISK_TEXTURE_INVALID ) return 0.0f;
    return ui_px ( 14 ) + ui_px ( UI_ROW_GAP );
}


/* ====================================================================
 *  Řádky formuláře
 * ==================================================================== */

/**
 * @brief Řádek Language: rozbalovací pole s vlajkou a jménem jazyka v náhledu i v roletě.
 *
 * Náhled kreslí funkce sama přes rám ui_combo_begin() (uikit obrázky
 * nekreslí): vlajka 14 x 9 svisle vystředěná, za ní jméno. Výběr zapíše
 * cfg->language hned (náhled) a nastaví data->lang_changed.
 *
 * @param data Datový model okna.
 * @param cfg  Konfigurace aplikace.
 * @pre Uvnitř formuláře okna Settings.
 */
static void render_language_row ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    const char * const *lang_names = panel_settings_get_lang_names ();
    const int lang_idx = panel_settings_lang_str_to_idx ( cfg->language );

    ui_form_row ( _ ( "Language" ) );
    /* rám a šipku kreslí uikit, náhled s vlajkou přes něj (kreslicí seznam okna, ne rolety) */
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    const float h = ui_px ( UI_CONTROL_H );
    const bool open = ui_combo_begin ( "lang_combo", "" );

    float x = pos.x + ui_px ( UI_CONTROL_PAD_X );
    if ( s_flag_textures[lang_idx] != MZDISK_TEXTURE_INVALID ) {
        const float flag_h = ui_px ( 9 );
        const float fy = floorf ( pos.y + ( h - flag_h ) * 0.5f );
        dl->AddImage ( (ImTextureID)(intptr_t) s_flag_textures[lang_idx], ImVec2 ( x, fy ),
                       ImVec2 ( x + ui_px ( 14 ), fy + flag_h ) );
        x += flag_slot_width ( lang_idx );
    }
    const float ty = pos.y + floorf ( ( h - ImGui::GetFontSize () ) * 0.5f );
    dl->AddText ( ImVec2 ( x, ty ), UI_COL_TEXT, lang_names[lang_idx] );

    if ( open ) {
        for ( int i = 0; i < PANEL_SETTINGS_LANG_COUNT; i++ ) {
            const bool is_selected = ( lang_idx == i );
            ImGui::PushID ( i );
            if ( ImGui::Selectable ( "##lang_sel", is_selected, 0, ImVec2 ( 0, 0 ) ) && !is_selected ) {
                strncpy ( cfg->language, panel_settings_lang_idx_to_str ( i ), MZDISK_CONFIG_LANG_MAX - 1 );
                cfg->language[MZDISK_CONFIG_LANG_MAX - 1] = '\0';
                data->lang_changed = true;
            }
            if ( is_selected ) ImGui::SetItemDefaultFocus ();
            /* vlajka + text vedle Selectable */
            ImGui::SameLine ( 0, 0 );
            render_flag_and_name ( i, lang_names[i] );
            ImGui::PopID ();
        }
        ui_combo_end ();
    }
}


/**
 * @brief Zapíše měřítko UI do configu a ohlásí změnu volajícímu.
 *
 * @param data    Datový model okna.
 * @param cfg     Konfigurace aplikace.
 * @param percent Nové měřítko v % (už přichycené na násobek 5).
 */
static void apply_scale ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg, int percent )
{
    if ( percent == cfg->ui_scale_percent ) return;
    cfg->ui_scale_percent = percent;
    data->ui_scale_changed = true;
}


/**
 * @brief Řádek UI scale: posuvník 75 až 150 % s hodnotou v poli vpravo, krok 5 %.
 *
 * Násobky 5 drží posuvník sám (ui_slider_float_step()), číslo vedle jezdce
 * tak ukazuje totéž, co se uloží. Tažení myší drží hodnotu jen v okně
 * (s_scale_drag) a do configu ji zapíše až po puštění jezdce, aby se okno
 * při změně měřítka nepohybovalo pod myší. Krok klávesovou šipkou (prvek
 * se neaktivuje) a zápis číslem se zapíšou hned.
 *
 * @param data Datový model okna.
 * @param cfg  Konfigurace aplikace.
 * @pre Uvnitř formuláře okna Settings.
 */
static void render_scale_row ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    ui_form_row ( _ ( "UI scale" ) );
    float v = s_scale_pending ? s_scale_drag : (float) cfg->ui_scale_percent;
    const bool changed = ui_slider_float_step ( "##ui_scale", &v, (float) MZDISK_CONFIG_UI_SCALE_MIN,
                                                (float) MZDISK_CONFIG_UI_SCALE_MAX, s_scale_step, "%.0f %%",
                                                (float) MZDISK_CONFIG_UI_SCALE_DEFAULT );
    const bool active = ImGui::IsItemActive ();
    const bool deactivated = ImGui::IsItemDeactivatedAfterEdit ();

    if ( changed ) {
        if ( active ) {
            s_scale_drag = v;
            s_scale_pending = true;
        } else {
            apply_scale ( data, cfg, (int) v );
            s_scale_pending = false;
        }
    }
    /* po puštění jezdce (nebo když prvek přestal být aktivní jinak) zapsat taženou hodnotu */
    if ( s_scale_pending && ( deactivated || !active ) ) {
        apply_scale ( data, cfg, (int) s_scale_drag );
        s_scale_pending = false;
    }
}


/**
 * @brief Rozbalovací pole režimu duplicit (Export nebo Drag&Drop) na právě začatém řádku formuláře.
 *
 * @param id        ID prvku.
 * @param mode      Režim v configu (en_MZDSK_EXPORT_DUP_MODE); mimo rozsah se ukáže @p fallback.
 * @param fallback  Režim zobrazený pro neplatnou hodnotu.
 * @param help      Bublina prvku a značky nápovědy za ním; NULL = bez nápovědy (pole přes celý sloupec).
 */
static void render_dup_combo ( const char *id, int *mode, int fallback, const char *help )
{
    const char *names[MZDSK_EXPORT_DUP_COUNT];
    dup_mode_names ( names );
    int idx = *mode;
    if ( idx < 0 || idx >= MZDSK_EXPORT_DUP_COUNT ) idx = fallback;
    if ( help ) ImGui::SetNextItemWidth ( ui_form_control_width () - ui_help_marker_width () );
    if ( ui_combo ( id, &idx, names, MZDSK_EXPORT_DUP_COUNT ) ) *mode = idx;
    if ( help ) {
        ui_tooltip ( help );
        ui_help_marker ( help );
    }
}


/**
 * @brief Šířka řádku tlačítek oddílu Settings Folder (Open Folder, mezera, Reset Settings...), v px.
 * @pre Uvnitř snímku ImGui (měří se současným písmem).
 */
static float folder_buttons_width ( void )
{
    return ui_button_icon_fit_width ( _L ( "Open Folder" ), NULL ) + ImGui::GetStyle ().ItemSpacing.x
           + ui_button_icon_fit_width ( _L ( "Reset Settings..." ), NULL );
}


/**
 * @brief Text zalomený na pravý okraj sloupce prvků formuláře danou barvou.
 *
 * Dlouhou cestu bez mezer ImGui zalomí i uprostřed slova, takže šířku
 * formuláře (a okna s automatickou velikostí) nezvětší.
 *
 * @param text  Text (UTF-8).
 * @param color Barva textu.
 * @pre Hned po ui_form_row_nolabel() (kurzor na začátku sloupce prvků).
 */
static void form_wrapped_text ( const char *text, ImU32 color )
{
    ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + ui_form_control_width () );
    ImGui::PushStyleColor ( ImGuiCol_Text, color );
    ImGui::TextUnformatted ( text );
    ImGui::PopStyleColor ();
    ImGui::PopTextWrapPos ();
}


/**
 * @brief Oddíl Settings Folder: cesta adresáře nastavení, tlačítka Open Folder a Reset Settings..., hláška.
 *
 * Cesta (data->config_dir) se kreslí barvou zakázaného textu a zalamuje
 * na šířku sloupce prvků. Open Folder nastaví data->open_folder_requested
 * (otevření provede rám), Reset Settings... otevře potvrzovací modál
 * (data->reset_confirm_open, kreslí ho panel_settings_render() na konci
 * okna). Hláška data->folder_msg: OPEN_FAILED, SAVE_FAILED a LAYOUT_FAILED barvou chyby
 * (UI_COL_RED_TEXT), RESET_DONE tlumeně (UI_COL_TEXT_SECONDARY).
 *
 * @param data Datový model okna.
 * @pre Uvnitř formuláře okna Settings.
 */
static void render_folder_section ( st_PANEL_SETTINGS_DATA *data )
{
    ui_form_section ( _ ( "Settings Folder" ) );
    ui_form_row_nolabel ();
    form_wrapped_text ( data->config_dir, ImGui::GetColorU32 ( ImGuiCol_TextDisabled ) );

    ui_form_row_nolabel ();
    if ( ui_button ( _L ( "Open Folder" ), UI_BUTTON_DEFAULT ) ) data->open_folder_requested = true;
    ImGui::SameLine ();
    if ( ui_button ( _L ( "Reset Settings..." ), UI_BUTTON_DEFAULT ) ) data->reset_confirm_open = true;
    ui_tooltip ( reset_help_text () );

    const char *msg = NULL;
    ImU32 color = UI_COL_TEXT_SECONDARY;
    switch ( data->folder_msg ) {
        case PANEL_SETTINGS_FOLDER_MSG_OPEN_FAILED:
            msg = _ ( "Could not open the folder." );
            color = UI_COL_RED_TEXT;
            break;
        case PANEL_SETTINGS_FOLDER_MSG_RESET_DONE:
            msg = _ ( "Settings were reset. The window layout returns to default after restart." );
            break;
        case PANEL_SETTINGS_FOLDER_MSG_SAVE_FAILED:
            msg = _ ( "Settings could not be saved." );
            color = UI_COL_RED_TEXT;
            break;
        case PANEL_SETTINGS_FOLDER_MSG_LAYOUT_FAILED:
            msg = _ ( "Settings were reset, but the window layout file could not be deleted." );
            color = UI_COL_RED_TEXT;
            break;
        case PANEL_SETTINGS_FOLDER_MSG_NONE:
        default:
            break;
    }
    if ( msg != NULL ) {
        ui_form_row_nolabel ();
        form_wrapped_text ( msg, color );
    }
}


/**
 * @brief Potvrzovací modál Reset Settings; potvrzení provede panel_settings_apply_reset().
 *
 * Destruktivní akce (UI_BUTTON_DANGER, Enter = Cancel). Viditelnost řídí
 * data->reset_confirm_open.
 *
 * @param data Datový model okna.
 * @param cfg  Konfigurace aplikace (při potvrzení se resetuje).
 * @pre Uvnitř okna Settings (modál se kreslí na jeho konci).
 */
static void render_reset_confirm ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = _ ( "Reset Settings" );
    c.text = _ ( "Restore default settings?\nThe recent files list and remembered folders are kept. The window layout returns to default after the next start." );
    c.confirm_label = _L ( "Reset" );
    c.destructive = true;
    if ( mzdisk_dlg_confirm ( "settings_reset", &data->reset_confirm_open, &c ) == 1 ) {
        panel_settings_apply_reset ( data, cfg );
    }
}


/* ====================================================================
 *  Hlavní render funkce
 * ==================================================================== */

extern "C" void panel_settings_render ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg )
{
    if ( !data->is_open ) {
        s_was_open = false;
        s_scale_pending = false;
        return;
    }
    if ( !s_was_open ) {
        /* právě otevřené: poloha se vnutí, dokud se automatická velikost neustálí */
        s_was_open = true;
        s_place_frames = UI_MODAL_RECENTER_FRAMES;
        s_scale_pending = false;
    }

    /* lazy load textur vlajek */
    load_flag_textures ();

    const char *labels[3] = { _ ( "Language" ), _ ( "UI scale" ), _ ( "If file exists" ) };
    const char * const *lang_names = panel_settings_get_lang_names ();
    const char *dup_names[MZDSK_EXPORT_DUP_COUNT];
    dup_mode_names ( dup_names );

    /* šířka nejširšího prvku: roleta jazyka s vlajkou, roleta DnD se značkou nápovědy, zaškrtávátko */
    float lang_w = 0.0f;
    for ( int i = 0; i < PANEL_SETTINGS_LANG_COUNT; i++ ) {
        const float w = ui_combo_fit_width ( &lang_names[i], 1 ) + flag_slot_width ( i );
        if ( w > lang_w ) lang_w = w;
    }
    float control_px = lang_w;
    const float dup_w = ui_combo_fit_width ( dup_names, MZDSK_EXPORT_DUP_COUNT ) + ui_help_marker_width ();
    if ( dup_w > control_px ) control_px = dup_w;
    const float check_w = ui_px ( UI_CHECKBOX_SIZE ) + ui_px ( UI_ROW_GAP )
                          + ImGui::CalcTextSize ( _ ( "Open disks in new window" ) ).x + ui_help_marker_width ();
    if ( check_w > control_px ) control_px = check_w;
    /* tlačítka oddílu Settings Folder v jednom řádku (cesta se zalamuje, šířku neurčuje) */
    const float folder_w = folder_buttons_width ();
    if ( folder_w > control_px ) control_px = folder_w;
    const float win_w = ui_form_fit_window_width ( 560.0f, labels, 3, control_px );

    st_UI_WINDOW_SPEC spec = {};
    spec.title = _ ( "Settings" );
    spec.id = "settings";
    spec.w = win_w;
    spec.min_w = win_w;
    spec.flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse;
    spec.place = UI_WINDOW_PLACE_NONE;
    spec.kind = UI_WINDOW_KIND_FORM;

    /* horní třetina okna, ze kterého se Settings otevírá (volá se uvnitř ##MainWindow) */
    mzdisk_dlg_place_next_window ( &s_place_frames, 0.12f );

    bool request_cancel = false;
    bool request_save = false;
    bool open = data->is_open;
    if ( ui_window_begin ( &spec, &open ) ) {
        /* Esc se posuzuje před prvky (aktivní pole a otevřená roleta ho vyřizují samy) */
        if ( ui_window_escape_pressed () ) request_cancel = true;

        ui_form_set_next_control_need ( control_px );
        if ( ui_form_begin ( "settings_form", labels, 3 ) ) {
            render_language_row ( data, cfg );
            render_scale_row ( data, cfg );

            ui_form_section ( _ ( "Export" ) );
            ui_form_row ( labels[2] );
            render_dup_combo ( "export_dup", &cfg->export_dup_mode, MZDSK_EXPORT_DUP_RENAME, NULL );

            ui_form_section ( _ ( "Drag&Drop" ) );
            ui_form_row ( labels[2] );
            render_dup_combo ( "dnd_dup", &cfg->dnd_dup_mode, MZDSK_EXPORT_DUP_ASK, dnd_help_text () );

            ui_form_section ( _ ( "Windows" ) );
            ui_form_row_nolabel ();
            bool flag = cfg->open_in_new_window;
            if ( ui_checkbox ( _L ( "Open disks in new window" ), &flag ) ) cfg->open_in_new_window = flag;
            ui_tooltip ( window_help_text () );
            ui_help_marker ( window_help_text () );

            render_folder_section ( data );

            ui_form_end ();
        }

        const char *footer[2] = { _L ( "Cancel" ), _L ( "Save" ) };
        ui_dialog_footer_begin ( NULL, footer, 2 );
        if ( ui_dialog_footer_button ( footer[0], UI_BUTTON_DEFAULT ) ) request_cancel = true;
        if ( ui_dialog_footer_button ( footer[1], UI_BUTTON_PRIMARY ) ) request_save = true;
        ui_dialog_footer_end ();

        /* modál potvrzení resetu na konci okna Settings */
        render_reset_confirm ( data, cfg );
    }
    ui_window_end ();

    /* Save do INI deleguje volající (app_imgui.cpp) přes save_and_mark, aby se notifikoval file watch */
    if ( request_save && !request_cancel ) {
        /* tažená hodnota měřítka, která ještě nešla do configu, se ukládá také */
        if ( s_scale_pending ) apply_scale ( data, cfg, (int) s_scale_drag );
        panel_settings_commit ( data );
    } else if ( request_cancel || !open ) {
        /* Cancel, Esc i křížek: vrátit jen pole okna (bug 2026-12-10-003) */
        panel_settings_cancel ( data, cfg );
    }
    if ( !data->is_open ) {
        s_was_open = false;
        s_scale_pending = false;
    }
}
