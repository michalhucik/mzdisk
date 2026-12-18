/**
 * @file file_places_imgui.cpp
 * @brief Synchronizace záložek, Recent a rozbalení skupin Places s IGFD - viz file_places_imgui.h.
 *
 * Skupiny Places se čtou a plní přímo přes GroupStruct::places (jméno a cesta),
 * ne přes SerializePlaces(): formát IGFD dělí položky "##", takže by se jméno
 * nebo cesta s "##" rozpadly (rozhodnutí R1 plánu). Čistá logika (Recent,
 * ověření záložek, automat sledování dialogu) je v dir_memory.c.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <string>
#include <utility>
#include <vector>

#include "libs/igfd/ImGuiFileDialog.h"

extern "C" {
#include "config.h"
#include "dir_memory.h"
}

#include "i18n.h"
#include "file_places_imgui.h"


/** @brief Počet sledovaných skupin Places: 0 = Bookmarks, 1 = Recent, 2 = Devices. */
#define PLACES_GROUPS 3

/** @brief Index skupiny Recent v polích příznaků. */
#define PLACES_GROUP_RECENT 1

/** @brief Pořadí skupiny Recent v panelu Places (mezi Bookmarks 0 a Devices 10). */
#define PLACES_RECENT_ORDER 5


/** @brief Seznam záložek jako dvojice (jméno, cesta) v pořadí zobrazení. */
typedef std::vector<std::pair<std::string, std::string> > places_bookmarks_t;


/**
 * @brief Naposledy známý stav jedné strany synchronizace (IGFD nebo konfigurace).
 *
 * @invariant open[i] odpovídá skupině i (0 = Bookmarks, 1 = Recent, 2 = Devices).
 */
typedef struct st_PLACES_SNAP {
    places_bookmarks_t bookmarks;       /**< Záložky (jméno, cesta). */
    std::vector<std::string> recent;    /**< Recent (jen kopie konfigurace; u IGFD se nepoužívá). */
    bool open[PLACES_GROUPS];           /**< Rozbalení skupin. */
} st_PLACES_SNAP;


/**
 * @brief Vnitřní stav vrstvy (jen UI vlákno).
 *
 * @invariant Je-li loaded, existuje v IGFD skupina recent_group_name
 *            a obě kopie stavu odpovídají poslední synchronizaci.
 * @invariant pending_ok obsahuje adresáře vyzvednuté v mzdisk_places_before_open(),
 *            které ještě nejsou v konfiguraci; vyprázdní ho nejbližší mzdisk_places_frame().
 */
typedef struct st_PLACES_STATE {
    bool loaded = false;                                  /**< První synchronizace proběhla. */
    en_MZDISK_DLG_TRACK track = MZDISK_DLG_TRACK_IDLE;    /**< Sledování dialogu pro vyzvednutí výsledku. */
    bool was_open = false;                                /**< Dialog byl otevřený při předchozím snímku. */
    std::vector<std::string> pending_ok;                  /**< Adresáře z OK čekající na zápis do Recent. */
    std::string recent_group_name;                        /**< Jméno skupiny Recent (lokalizované při vzniku). */
    st_PLACES_SNAP igfd = {};                             /**< Naposledy známý stav IGFD. */
    st_PLACES_SNAP cfg = {};                              /**< Naposledy známý stav konfigurace. */
} st_PLACES_STATE;


/** @brief Stav vrstvy. */
static st_PLACES_STATE s_places;


/**
 * @brief Vrátí skupinu Places podle indexu.
 * @param i Index skupiny (0 = Bookmarks, 1 = Recent, 2 = Devices).
 * @return Skupina IGFD; nullptr, když neexistuje (Recent před první synchronizací).
 */
static auto *places_group ( int i )
{
    ImGuiFileDialog *d = ImGuiFileDialog::Instance ();
    switch ( i ) {
        case 0: return d->GetPlacesGroupPtr ( placesBookmarksGroupName );
        case PLACES_GROUP_RECENT:
            return s_places.recent_group_name.empty () ? nullptr : d->GetPlacesGroupPtr ( s_places.recent_group_name );
        default: return d->GetPlacesGroupPtr ( placesDevicesGroupName );
    }
}


/**
 * @brief Vrátí příznak rozbalení skupiny v konfiguraci.
 * @param cfg Konfigurace (nesmí být NULL).
 * @param i   Index skupiny (0 = Bookmarks, 1 = Recent, 2 = Devices).
 * @return Ukazatel na places_bookmarks_open, places_recent_open nebo places_devices_open.
 */
static bool *places_cfg_flag ( st_MZDISK_CONFIG *cfg, int i )
{
    switch ( i ) {
        case 0: return &cfg->places_bookmarks_open;
        case PLACES_GROUP_RECENT: return &cfg->places_recent_open;
        default: return &cfg->places_devices_open;
    }
}


/** @brief Přečte záložky ze skupiny Bookmarks v IGFD (prázdný seznam, když skupina chybí). */
static places_bookmarks_t places_igfd_bookmarks ( void )
{
    places_bookmarks_t out;
    auto *g = places_group ( 0 );
    if ( g == nullptr ) return out;
    for ( const auto &p : g->places ) out.push_back ( std::make_pair ( p.name, p.path ) );
    return out;
}


/** @brief Přečte záložky z konfigurace @p cfg. */
static places_bookmarks_t places_cfg_bookmarks ( const st_MZDISK_CONFIG *cfg )
{
    places_bookmarks_t out;
    for ( int i = 0; i < cfg->bookmark_count; i++ ) {
        out.push_back ( std::make_pair ( std::string ( cfg->bookmarks[i].name ), std::string ( cfg->bookmarks[i].path ) ) );
    }
    return out;
}


/** @brief Přečte seznam Recent z konfigurace @p cfg (nejnovější první). */
static std::vector<std::string> places_cfg_recent ( const st_MZDISK_CONFIG *cfg )
{
    std::vector<std::string> out;
    for ( int i = 0; i < cfg->recent_dir_count; i++ ) out.push_back ( cfg->recent_dirs[i] );
    return out;
}


/**
 * @brief Zjistí, zda uživatel právě přejmenovává záložku (IGFD píše jméno při každém znaku).
 *
 * Index upravované položky drží IGFD v selectedPlaceForEdition skupiny Bookmarks;
 * Close() ho nenuluje, proto se hodnota bere v úvahu jen u otevřeného dialogu
 * (v prvním snímku po zavření se rozpracované jméno vezme jako je).
 *
 * @param dialog_open Dialog je v tomto snímku otevřený.
 * @return true, když je dialog otevřený a skupina Bookmarks má vybranou položku k editaci.
 */
static bool places_bookmarks_editing ( bool dialog_open )
{
    if ( !dialog_open ) return false;
    auto *g = places_group ( 0 );
    return g != nullptr && g->selectedPlaceForEdition >= 0;
}


/**
 * @brief Nahradí obsah skupiny Bookmarks v IGFD seznamem @p list.
 *
 * Zruší i rozpracovaný výběr položky k editaci (index by ukazoval jinam).
 *
 * @param list Záložky (jméno, cesta); položky s prázdným jménem nebo cestou IGFD nepřijme.
 * @pre Dialog není otevřený (uživatel skupinu needituje), mimo Display().
 */
static void places_load_bookmarks ( const places_bookmarks_t &list )
{
    auto *g = places_group ( 0 );
    if ( g == nullptr ) return;
    g->places.clear ();
    g->selectedPlaceForEdition = -1;
    for ( const auto &b : list ) g->AddPlace ( b.first, b.second, true );
}


/**
 * @brief Přestaví skupinu Recent v IGFD ze seznamu @p list.
 *
 * Jméno položky je mzdisk_dirs_display_name() cesty (poslední část, u kořene
 * celá cesta); položky jsou needitovatelné a neserializují se (canBeSaved false).
 *
 * @param list Adresáře, nejnovější první.
 * @pre Skupina Recent existuje (po první synchronizaci), mimo Display().
 */
static void places_rebuild_recent ( const std::vector<std::string> &list )
{
    auto *g = places_group ( PLACES_GROUP_RECENT );
    if ( g == nullptr ) return;
    g->places.clear ();
    for ( const auto &p : list ) g->AddPlace ( mzdisk_dirs_display_name ( p.c_str () ), p, false );
}


/**
 * @brief Vyzvedne výsledek zavřeného sledovaného dialogu.
 *
 * IGFD po Close() drží IsOk() i GetCurrentPath() až do dalšího Display()
 * otevřeného dialogu, takže výsledek jde vyzvednout i snímek po zavření.
 * Při IsOk() zařadí GetCurrentPath() do pending_ok.
 */
static void places_collect_result ( void )
{
    ImGuiFileDialog *d = ImGuiFileDialog::Instance ();
    if ( !d->IsOk () ) return;
    std::string dir = d->GetCurrentPath ();
    if ( !dir.empty () ) s_places.pending_ok.push_back ( dir );
}


/**
 * @brief První synchronizace: konfigurace do IGFD a vznik skupiny Recent.
 * @param cfg Konfigurace (nesmí být NULL).
 * @post s_places.loaded a obě kopie stavu odpovídají @p cfg a IGFD.
 */
static void places_initial_load ( st_MZDISK_CONFIG *cfg )
{
    ImGuiFileDialog *d = ImGuiFileDialog::Instance ();
    s_places.recent_group_name = std::string ( ICON_IGFD_FOLDER_OPEN " " ) + _ ( "Recent" );
    /* needitovatelná = neserializuje se mezi záložky */
    d->AddPlacesGroup ( s_places.recent_group_name, PLACES_RECENT_ORDER, false, cfg->places_recent_open );

    s_places.cfg.bookmarks = places_cfg_bookmarks ( cfg );
    s_places.cfg.recent = places_cfg_recent ( cfg );
    places_load_bookmarks ( s_places.cfg.bookmarks );
    places_rebuild_recent ( s_places.cfg.recent );
    s_places.igfd.bookmarks = places_igfd_bookmarks ();
    for ( int i = 0; i < PLACES_GROUPS; i++ ) {
        bool v = *places_cfg_flag ( cfg, i );
        auto *g = places_group ( i );
        if ( g != nullptr ) g->opened = v;
        s_places.cfg.open[i] = s_places.igfd.open[i] = v;
    }
    s_places.loaded = true;
}


void mzdisk_places_before_open ( void )
{
    if ( mzdisk_dlg_track_before_open ( &s_places.track, ImGuiFileDialog::Instance ()->IsOpened () ) ) {
        places_collect_result ();
    }
}


bool mzdisk_places_frame ( st_MZDISK_CONFIG *cfg )
{
    if ( cfg == NULL ) return false;
    if ( !s_places.loaded ) places_initial_load ( cfg );

    ImGuiFileDialog *d = ImGuiFileDialog::Instance ();
    const bool open = d->IsOpened ();
    bool changed = false;

    /* výsledek OK do Recent (i ten vyzvednutý před OpenDialog) */
    if ( mzdisk_dlg_track_frame ( &s_places.track, open ) ) places_collect_result ();
    for ( const auto &dir : s_places.pending_ok ) {
        if ( mzdisk_dirs_recent_push ( cfg, dir.c_str () ) ) changed = true;
    }
    s_places.pending_ok.clear ();

    /* změny uživatele v IGFD do konfigurace; záložky edituje jen otevřený dialog,
       snímek po zavření se čte ještě jednou kvůli úpravě z posledního snímku dialogu;
       za probíhajícího přejmenování (IGFD píše jméno při každém znaku) se čeká na jeho konec */
    bool bookmarks_user = false;
    bool flag_user[PLACES_GROUPS] = { false, false, false };
    if ( ( open || s_places.was_open ) && !places_bookmarks_editing ( open ) ) {
        places_bookmarks_t cur = places_igfd_bookmarks ();
        if ( cur != s_places.igfd.bookmarks ) {
            std::vector<const char *> names, paths;
            for ( const auto &b : cur ) {
                names.push_back ( b.first.c_str () );
                paths.push_back ( b.second.c_str () );
            }
            int rejected = 0;
            if ( mzdisk_dirs_bookmarks_assign ( cfg, names.data (), paths.data (), (int) cur.size (), &rejected ) ) {
                changed = true;
            }
            if ( rejected > 0 ) {
                fprintf ( stderr, "Warning: %d file dialog bookmark(s) not saved (empty path, path too long"
                          " or too many bookmarks); kept in the dialog until restart or the next bookmark change from another instance.\n", rejected );
            }
            s_places.igfd.bookmarks = cur;
            s_places.cfg.bookmarks = places_cfg_bookmarks ( cfg );
            bookmarks_user = true;
        }
    }
    for ( int i = 0; i < PLACES_GROUPS; i++ ) {
        auto *g = places_group ( i );
        if ( g == nullptr || g->opened == s_places.igfd.open[i] ) continue;
        bool *flag = places_cfg_flag ( cfg, i );
        if ( *flag != g->opened ) {
            *flag = g->opened;
            changed = true;
        }
        s_places.igfd.open[i] = s_places.cfg.open[i] = g->opened;
        flag_user[i] = true;
    }

    /* změny konfigurace zvenku (Reset Settings, jiná instance) do IGFD; záložky a Recent
       jen při zavřeném dialogu, jinak se odloží (kopie konfigurace zůstane stará) */
    for ( int i = 0; i < PLACES_GROUPS; i++ ) {
        bool v = *places_cfg_flag ( cfg, i );
        if ( flag_user[i] || v == s_places.cfg.open[i] ) continue;
        auto *g = places_group ( i );
        if ( g != nullptr ) g->opened = v;
        s_places.cfg.open[i] = s_places.igfd.open[i] = v;
    }
    if ( !open ) {
        if ( !bookmarks_user ) {
            places_bookmarks_t cur = places_cfg_bookmarks ( cfg );
            if ( cur != s_places.cfg.bookmarks ) {
                places_load_bookmarks ( cur );
                s_places.cfg.bookmarks = cur;
                s_places.igfd.bookmarks = places_igfd_bookmarks ();
            }
        }
        std::vector<std::string> recent = places_cfg_recent ( cfg );
        if ( recent != s_places.cfg.recent ) {
            places_rebuild_recent ( recent );
            s_places.cfg.recent = recent;
        }
    }

    s_places.was_open = open;
    return changed;
}


void mzdisk_places_reset_for_tests ( void )
{
    if ( !s_places.recent_group_name.empty () ) {
        ImGuiFileDialog::Instance ()->RemovePlacesGroup ( s_places.recent_group_name );
    }
    s_places = st_PLACES_STATE ();
}
