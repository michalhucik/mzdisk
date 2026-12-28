/**
 * @file file_dialogs_imgui.cpp
 * @brief Správa souborových dialogů IGFD na úrovni rámu okna - viz file_dialogs_imgui.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cstdio>
#include <cstring>
#include <string>

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/igfd/ImGuiFileDialog.h"

extern "C" {
#include "app_frame.h"
}

#include "file_dialogs_imgui.h"
#include "file_places_imgui.h"
#include "libs/uikit/ui_scale.h"


bool mzdisk_file_dialogs_close_panel ( uint64_t session_id )
{
    ImGuiFileDialog *fd = ImGuiFileDialog::Instance ();
    const std::string key = fd->GetOpenedKey ();
    if ( key.empty () || !mzdisk_frame_dialog_key_is_panel ( key.c_str (), session_id ) ) return false;
    fd->Close ();
    return true;
}


std::map<std::string, std::string> mzdisk_file_dialog_pick ( const std::map<std::string, std::string> &selection,
                                                             const std::string &typed_name,
                                                             const std::string &typed_path )
{
    if ( typed_name.empty () || typed_path.empty () ) return selection;
    /* text pole, který IGFD vypíše při výběru víc řádků ("N files Selected"), není jméno; "0 files Selected"
     * dávala starší kopie IGFD po odznačení posledního řádku (dnes pole vymaže), kontrola je pojistka */
    if ( typed_name == std::to_string ( selection.size () ) + " files Selected" ) return selection;
    if ( selection.size () == 1 && selection.begin ()->first == typed_name ) return selection;
    const size_t sep = typed_name.find_last_of ( "/\\" );
    const std::string key = ( sep == std::string::npos ) ? typed_name : typed_name.substr ( sep + 1 );
    if ( key.empty () ) return selection;
    std::map<std::string, std::string> out;
    out[key] = typed_path;
    return out;
}


std::map<std::string, std::string> mzdisk_file_dialog_selection ( void )
{
    ImGuiFileDialog *fd = ImGuiFileDialog::Instance ();
    return mzdisk_file_dialog_pick ( fd->GetSelection (), fd->GetCurrentFileName (), fd->GetFilePathName () );
}


/** @brief Výchozí šířka souborového dialogu (logické px). */
#define FILE_DIALOG_W 686
/** @brief Výchozí výška souborového dialogu (logické px). */
#define FILE_DIALOG_H 439
/** @brief Počet snímků po otevření, ve kterých se dialogu vnucuje poloha (první snímek modálu je skrytý). */
#define FILE_DIALOG_PLACE_FRAMES 2


/**
 * @brief Velikost, ve které se dialog otevře: poslední z tohoto běhu, jinak uložená v rozložení oken, jinak výchozí.
 *
 * IGFD pojmenuje okno "<titulek>##<klíč>", klíč nese id session; velikost z jiného okna session se proto nepřebírá.
 *
 * @param key Klíč dialogu.
 * @return Velikost (px).
 */
static ImVec2 dialog_size ( const std::string &key )
{
    const std::string tail = "##" + key;
    auto is_dialog = [&tail] ( const char *name ) {
        const size_t n = name ? strlen ( name ) : 0;
        return n >= tail.size () && tail == name + n - tail.size ();
    };
    ImGuiContext &g = *ImGui::GetCurrentContext ();
    const ImGuiWindow *best = NULL;
    for ( const ImGuiWindow *w : g.Windows ) {
        if ( is_dialog ( w->Name ) && ( !best || w->LastFrameActive > best->LastFrameActive ) ) best = w;
    }
    if ( best && best->SizeFull.x > 0.0f && best->SizeFull.y > 0.0f ) return best->SizeFull;
    for ( ImGuiWindowSettings *w = g.SettingsWindows.begin (); w != NULL; w = g.SettingsWindows.next_chunk ( w ) ) {
        if ( is_dialog ( w->GetName () ) && w->Size.x > 0 && w->Size.y > 0 ) return ImVec2 ( (float) w->Size.x, (float) w->Size.y );
    }
    return ImVec2 ( ui_px ( FILE_DIALOG_W ), ui_px ( FILE_DIALOG_H ) );
}


/**
 * @brief Střed dialogu nad oknem hostitele, posunutý tak, aby byl dialog celý na monitoru.
 * @param root Kořenové okno hostitele.
 * @param size Velikost dialogu (px, dialog_size()).
 * @return Střed dialogu (px obrazovky).
 */
static ImVec2 dialog_center ( const ImGuiWindow *root, ImVec2 size )
{
    ImVec2 c = root->Rect ().GetCenter ();
    const ImGuiPlatformIO &pio = ImGui::GetPlatformIO ();
    const int m = root->Viewport ? root->Viewport->PlatformMonitor : -1;
    if ( !( ImGui::GetIO ().ConfigFlags & ImGuiConfigFlags_ViewportsEnable ) || m < 0 || m >= pio.Monitors.Size ) return c;
    const ImVec2 lo = pio.Monitors[m].WorkPos;
    const ImVec2 hi ( lo.x + pio.Monitors[m].WorkSize.x, lo.y + pio.Monitors[m].WorkSize.y );
    /* dialog větší než plocha začíná v jejím levém horním rohu, titulek zůstane dosažitelný */
    c.x = ImMax ( lo.x + size.x * 0.5f, ImMin ( c.x, hi.x - size.x * 0.5f ) );
    c.y = ImMax ( lo.y + size.y * 0.5f, ImMin ( c.y, hi.y - size.y * 0.5f ) );
    return c;
}


bool mzdisk_file_dialog_display ( const std::string &key, const char *host )
{
    static std::string s_placed_key;  /* dialog, kterému se právě vnucuje nebo už vnutila poloha */
    static int s_place_frames = 0;
    static int s_last_frame = 0;      /* snímek posledního volání s otevřeným dialogem */

    ImGuiFileDialog *fd = ImGuiFileDialog::Instance ();
    if ( !fd->IsOpened ( key ) ) {
        if ( s_placed_key == key ) s_placed_key.clear ();
        return false;
    }
    /* volající se po zavření dialogu už nemusí ptát: nové otevření se pozná i podle přestávky ve snímcích */
    const int frame = ImGui::GetFrameCount ();
    if ( s_placed_key != key || frame > s_last_frame + 1 || frame < s_last_frame ) {
        s_placed_key = key;
        s_place_frames = FILE_DIALOG_PLACE_FRAMES;
    }
    s_last_frame = frame;

    const ImGuiWindow *root = host ? ImGui::FindWindowByName ( host ) : ImGui::GetCurrentWindowRead ()->RootWindow;
    if ( root && ( root->IsFallbackWindow || !( root->Active || root->WasActive ) ) ) root = NULL;
    const ImVec2 size ( ui_px ( FILE_DIALOG_W ), ui_px ( FILE_DIALOG_H ) );
    ImGui::SetNextWindowSize ( size, ImGuiCond_FirstUseEver );
    if ( s_place_frames > 0 ) {
        s_place_frames--;
        ImGui::SetNextWindowPos ( root ? dialog_center ( root, dialog_size ( key ) ) : ImGui::GetMainViewport ()->GetCenter (),
                                  ImGuiCond_Always, ImVec2 ( 0.5f, 0.5f ) );
    }
    /* zadává se každý snímek, protože třída okna v ImGui přetrvává */
    ImGuiWindowClass wc;
    /* dialog kreslený mimo okna: jeho okno systému patří nad okno hostitele (-1 = výchozí rodič) */
    if ( host && root && root->Viewport ) wc.ParentViewportId = root->Viewport->ID;
    /* dialog odpojeného okna ImGui nesmí vložit do hlavního okna pod ním, viz mzdisk_dlg_window_class() */
    if ( root && root->Viewport && root->Viewport != ImGui::GetMainViewport () ) {
        wc.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
    }
    ImGui::SetNextWindowClass ( &wc );
    return fd->Display ( key, ImGuiWindowFlags_NoCollapse );
}


void mzdisk_file_dialog_open_save ( const std::string &key, const char *title, const char *filters, const char *name,
                                    const st_MZDISK_CONFIG *cfg )
{
    IGFD::FileDialogConfig config;
    config.path = mzdisk_config_dialog_dir ( cfg, cfg->last_open_dir );
    config.countSelectionMax = 1;
    config.fileName = name;
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_DontShowHiddenFiles
                   | ImGuiFileDialogFlags_ConfirmOverwrite | ImGuiFileDialogFlags_CaseInsensitiveExtentionFiltering;
    mzdisk_places_before_open ();
    ImGuiFileDialog::Instance ()->OpenDialog ( key, title, filters, config );
}


int mzdisk_file_dialog_poll_save ( const std::string &key, st_MZDISK_CONFIG *cfg, std::string *path )
{
    ImGuiFileDialog *fd = ImGuiFileDialog::Instance ();
    if ( !mzdisk_file_dialog_display ( key, NULL ) ) return -1;
    const bool ok = fd->IsOk ();
    if ( ok ) {
        *path = fd->GetFilePathName ();
        snprintf ( cfg->last_open_dir, sizeof ( cfg->last_open_dir ), "%s", fd->GetCurrentPath ().c_str () );
        mzdisk_config_save ( cfg );
    }
    fd->Close ();
    return ok ? 1 : 0;
}
