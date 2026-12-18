/**
 * @file test_file_places_imgui.cpp
 * @brief Headless testy synchronizace záložek, Recent a rozbalení skupin Places (file_places_imgui.cpp).
 *
 * Bez okna a bez rendereru (kontext ImGui jen počítá rozvržení). Konfigurace je jen v paměti
 * (mzdisk_config_init(), nic se nečte ani nezapisuje do souboru); dialog se otevírá na dočasném
 * adresáři z test_make_tmpdir(). Pracuje se se singletonem ImGuiFileDialog::Instance() jako
 * aplikace; každý test začíná mzdisk_places_reset_for_tests() a zavřeným dialogem.
 *
 * Výsledek OK se vyvolá jako v aplikaci po tlačítku OK: příznak isOk ve vnitřním stavu dialogu
 * (přístup k chráněnému členu přes odvozenou třídu, IGFD se nemění) a Close().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"

#include "libs/igfd/ImGuiFileDialog.h"

extern "C" {
#include "config.h"
#include "dir_memory.h"
#include "panels/panel_settings.h"
}

#include "i18n.h"
#include "file_places_imgui.h"

/** @brief Klíč dialogu testů. */
#define PLACES_T_KEY "PlacesTestDlg"

/**
 * @brief Přístup k chráněnému IGFD::FileDialog::m_FileDialogInternal (jen testy).
 *
 * Ukazatel na člen se bere v kontextu odvozené třídy, kde je chráněný člen přístupný.
 */
struct PlacesPeek : IGFD::FileDialog {
    /** @brief Ukazatel na člen m_FileDialogInternal. */
    static IGFD::FileDialogInternal IGFD::FileDialog::*member ( void ) { return &PlacesPeek::m_FileDialogInternal; }
};

/** @brief Sdílený dialog aplikace (singleton). */
static ImGuiFileDialog *dlg ( void )
{
    return ImGuiFileDialog::Instance ();
}

/** @brief Jméno skupiny Recent tak, jak ho skládá file_places_imgui.cpp. */
static std::string recent_name ( void )
{
    return std::string ( ICON_IGFD_FOLDER_OPEN " " ) + _ ( "Recent" );
}

/** @brief Skupina Places se jménem @p name; NULL = neexistuje. */
static auto *group_of ( const std::string &name )
{
    return dlg ()->GetPlacesGroupPtr ( name );
}

/** @brief Převede zpětná lomítka na obyčejná (porovnání cest nezávislé na oddělovači). */
static std::string slashes ( std::string s )
{
    for ( char &c : s ) if ( c == '\\' ) c = '/';
    return s;
}

/**
 * @brief Headless kontext ImGui, konfigurace v paměti a dočasný adresář.
 *
 * @invariant tmp je prázdný řetězec, nebo existující prázdný dočasný adresář testu.
 */
struct st_PLACES_FIX {
    ImGuiContext *ctx;          /**< Kontext ImGui; NULL po zrušení. */
    st_MZDISK_CONFIG cfg;       /**< Konfigurace testu (jen v paměti). */
    char tmp[TEST_TMP_PATH_MAX]; /**< Dočasný adresář z test_make_tmpdir() (cíl dialogu). */

    /** @brief Vytvoří kontext, výchozí konfiguraci a dočasný adresář (na POSIX v kanonickém tvaru z realpath()); vrátí vrstvu na začátek. */
    st_PLACES_FIX () : ctx ( NULL )
    {
        tmp[0] = '\0';
        ctx = ImGui::CreateContext ();
        ImGuiIO &io = ImGui::GetIO ();
        io.IniFilename = NULL;
        io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
        io.DisplaySize = ImVec2 ( 1280.0f, 800.0f );
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault ();
        dlg ()->Close ();
        mzdisk_places_reset_for_tests ();
        mzdisk_config_init ( &cfg );
        if ( !test_make_tmpdir ( tmp, sizeof ( tmp ), "places" ) ) tmp[0] = '\0';
#ifndef _WIN32
        /* IGFD na POSIX volá realpath() (na macOS je $TMPDIR pod symlinkem /var), takže
           cesty hlášené dialogem se porovnávají s kanonickým tvarem adresáře */
        char real[TEST_TMP_PATH_MAX];
        if ( tmp[0] != '\0' && realpath ( tmp, real ) != NULL && strlen ( real ) < sizeof ( tmp ) ) {
            strcpy ( tmp, real );
        }
#endif
    }

    /** @brief Zavře dialog, vrátí vrstvu na začátek, zruší kontext a smaže adresář. */
    ~st_PLACES_FIX ()
    {
        dlg ()->Close ();
        mzdisk_places_reset_for_tests ();
        if ( ctx ) {
            for ( ImTextureData *tex : ImGui::GetPlatformIO ().Textures ) {
                tex->SetTexID ( ImTextureID_Invalid );
                tex->SetStatus ( ImTextureStatus_Destroyed );
            }
            ImGui::DestroyContext ( ctx );
        }
        if ( tmp[0] ) rmdir ( tmp );
    }

    /** @brief Fixture se nekopíruje. */
    st_PLACES_FIX ( const st_PLACES_FIX & ) = delete;
    st_PLACES_FIX &operator= ( const st_PLACES_FIX & ) = delete;
};

/**
 * @brief Jeden snímek ImGui, ve kterém se kreslí dialog testů (jako panel aplikace).
 *
 * Výchozí velikost okna 686 x 439 jako v aplikaci (SetNextWindowDefaultCentered()); bez ní má okno
 * v prvních snímcích nulovou výšku obsahu, panel Places se přeskočí a IGFD skupiny "zavře"
 * (CollapsingHeader vrátí false).
 */
static void ui_frame ( void )
{
    ImGui::GetIO ().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowSize ( ImVec2 ( 686.0f, 439.0f ), ImGuiCond_FirstUseEver );
    dlg ()->Display ( PLACES_T_KEY, ImGuiWindowFlags_NoCollapse );
    ImGui::EndFrame ();
}

/** @brief Otevře dialog výběru adresáře na @p path jako aplikace (hook + OpenDialog) a nakreslí snímek. */
static void open_dialog ( const char *path )
{
    IGFD::FileDialogConfig c;
    c.path = path;
    c.countSelectionMax = 1;
    mzdisk_places_before_open ();
    dlg ()->OpenDialog ( PLACES_T_KEY, "Places test", nullptr, c );
    ui_frame ();
}

/** @brief Ukončí otevřený dialog jako tlačítko OK v aplikaci: isOk a Close(). */
static void finish_ok ( void )
{
    ( dlg ()->*PlacesPeek::member () ).isOk = true;
    dlg ()->Close ();
}

/** @brief Nastaví záložky konfigurace na @p n položek (mzdisk_dirs_bookmarks_assign()). */
static void set_bookmarks ( st_MZDISK_CONFIG *cfg, int n, const char *const *names, const char *const *paths )
{
    int rejected = -1;
    mzdisk_dirs_bookmarks_assign ( cfg, names, paths, n, &rejected );
}

/** @brief Výchozí dvě záložky testů. */
static const char *const k_names2[] = { "Alpha", "Beta" };
/** @brief Cesty výchozích dvou záložek. */
static const char *const k_paths2[] = { "/data/alpha", "/data/beta" };


/** @brief První snímek načte záložky, Recent a příznaky z konfigurace do IGFD a nehlásí uložení. */
static int test_places_initial_load ( void )
{
    st_PLACES_FIX fx;
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    mzdisk_dirs_recent_push ( &fx.cfg, "/data/recent1" );
    fx.cfg.places_bookmarks_open = true;
    fx.cfg.places_recent_open = false;
    fx.cfg.places_devices_open = true;

    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load does not request a save" );

    auto *bm = group_of ( placesBookmarksGroupName );
    auto *rc = group_of ( recent_name () );
    auto *dv = group_of ( placesDevicesGroupName );
    TEST_ASSERT ( bm != NULL && rc != NULL && dv != NULL, "Bookmarks, Recent and Devices groups exist" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 2 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Alpha" );
    TEST_ASSERT_EQ_STR ( bm->places[0].path.c_str (), "/data/alpha" );
    TEST_ASSERT_EQ_STR ( bm->places[1].name.c_str (), "Beta" );
    TEST_ASSERT_EQ_STR ( bm->places[1].path.c_str (), "/data/beta" );
    TEST_ASSERT_EQ_UINT ( (unsigned) rc->places.size (), 1 );
    TEST_ASSERT_EQ_STR ( rc->places[0].name.c_str (), "recent1" );
    TEST_ASSERT_EQ_STR ( rc->places[0].path.c_str (), "/data/recent1" );
    TEST_ASSERT ( !rc->canBeEdited, "Recent group is not editable" );
    TEST_ASSERT ( bm->opened && !rc->opened && dv->opened, "opened flags 1/0/1 from the config" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "next frame without changes does not request a save" );
    return 0;
}

/** @brief Záložka přidaná v otevřeném dialogu (tlačítko +) přejde do konfigurace a ohlásí uložení jednou. */
static int test_places_user_edit_to_config ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    open_dialog ( fx.tmp );
    TEST_ASSERT ( dlg ()->IsOpened (), "dialog is open" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "opening the dialog does not request a save" );

    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT ( bm != NULL, "Bookmarks group" );
    bm->AddPlace ( "Gamma", "/data/gamma", true );

    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "user change requests a save" );
    TEST_ASSERT_EQ_INT ( fx.cfg.bookmark_count, 3 );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[2].name, "Gamma" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[2].path, "/data/gamma" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "next frame does not request a save again" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 3 );
    return 0;
}

/** @brief Rozbalení skupiny Recent uživatelem přejde do konfigurace a ohlásí uložení. */
static int test_places_toggle_opened_to_config ( void )
{
    st_PLACES_FIX fx;
    fx.cfg.places_recent_open = false;
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    auto *rc = group_of ( recent_name () );
    TEST_ASSERT ( rc != NULL, "Recent group" );
    rc->opened = true;

    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "toggle requests a save" );
    TEST_ASSERT ( fx.cfg.places_recent_open, "places_recent_open follows the group" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "next frame does not request a save again" );
    TEST_ASSERT ( rc->opened, "group stays open" );
    return 0;
}

/** @brief Změna záložek v konfiguraci zvenku se převezme do IGFD jen při zavřeném dialogu, bez uložení. */
static int test_places_external_change_reloads_when_closed ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    /* jako po mzdisk_config_load() jiné instance */
    static const char *const n1[] = { "Delta" };
    static const char *const p1[] = { "/data/delta" };
    set_bookmarks ( &fx.cfg, 1, n1, p1 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "external change does not request a save" );
    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT ( bm != NULL, "Bookmarks group" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 1 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Delta" );
    TEST_ASSERT_EQ_STR ( bm->places[0].path.c_str (), "/data/delta" );

    /* při otevřeném dialogu se IGFD nemění */
    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "opening the dialog" );
    static const char *const n2[] = { "Epsilon", "Zeta" };
    static const char *const p2[] = { "/data/epsilon", "/data/zeta" };
    set_bookmarks ( &fx.cfg, 2, n2, p2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "external change while open" );
    ui_frame ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "external change while open, next frame" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 1 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Delta" );

    /* po zavření (Cancel) ano, konfigurace zůstane */
    dlg ()->Close ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "closing with Cancel does not request a save" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 2 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Epsilon" );
    TEST_ASSERT_EQ_STR ( bm->places[1].path.c_str (), "/data/zeta" );
    TEST_ASSERT_EQ_INT ( fx.cfg.bookmark_count, 2 );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[0].name, "Epsilon" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "stable afterwards" );
    return 0;
}

/** @brief Reset Settings zachová záložky v IGFD a vrátí rozbalení skupin na výchozí 0/0/1. */
static int test_places_reset_keeps_bookmarks_resets_open ( void )
{
    st_PLACES_FIX fx;
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    fx.cfg.places_bookmarks_open = true;
    fx.cfg.places_recent_open = true;
    fx.cfg.places_devices_open = false;
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    static st_MZDISK_CONFIG out;
    panel_settings_reset_config ( &fx.cfg, &out );
    fx.cfg = out;
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "reset is an external change, no save" );

    auto *bm = group_of ( placesBookmarksGroupName );
    auto *rc = group_of ( recent_name () );
    auto *dv = group_of ( placesDevicesGroupName );
    TEST_ASSERT ( bm != NULL && rc != NULL && dv != NULL, "groups exist" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 2 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Alpha" );
    TEST_ASSERT_EQ_STR ( bm->places[1].name.c_str (), "Beta" );
    TEST_ASSERT ( !bm->opened && !rc->opened && dv->opened, "opened flags 0/0/1 after reset" );
    TEST_ASSERT_EQ_INT ( fx.cfg.bookmark_count, 2 );
    return 0;
}

/** @brief Dialog ukončený OK přidá GetCurrentPath() do Recent, ohlásí uložení a přestaví skupinu Recent. */
static int test_places_recent_after_ok ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog open" );
    ui_frame ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog still open" );
    finish_ok ();

    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "OK requests a save" );
    TEST_ASSERT_EQ_INT ( fx.cfg.recent_dir_count, 1 );
    TEST_ASSERT_EQ_STR ( slashes ( fx.cfg.recent_dirs[0] ).c_str (), fx.tmp );
    auto *rc = group_of ( recent_name () );
    TEST_ASSERT ( rc != NULL, "Recent group" );
    TEST_ASSERT_EQ_UINT ( (unsigned) rc->places.size (), 1 );
    TEST_ASSERT_EQ_STR ( slashes ( rc->places[0].path ).c_str (), fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "result is taken only once" );
    return 0;
}

/** @brief Zřetězené dialogy: OK prvního a otevření druhého bez snímku mezi nimi Recent neztratí. */
static int test_places_recent_chained_open ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );

    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "first dialog open" );
    ui_frame ();
    finish_ok ();
    open_dialog ( "." );    /* ve stejném snímku: před ním hook */
    TEST_ASSERT ( dlg ()->IsOpened (), "second dialog is open" );

    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "result of the first dialog requests a save" );
    TEST_ASSERT_EQ_INT ( fx.cfg.recent_dir_count, 1 );
    TEST_ASSERT_EQ_STR ( slashes ( fx.cfg.recent_dirs[0] ).c_str (), fx.tmp );

    /* skupina Recent se přestaví až po zavření druhého dialogu */
    auto *rc = group_of ( recent_name () );
    TEST_ASSERT ( rc != NULL, "Recent group" );
    TEST_ASSERT_EQ_UINT ( (unsigned) rc->places.size (), 0 );
    dlg ()->Close ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "second dialog cancelled" );
    TEST_ASSERT_EQ_UINT ( (unsigned) rc->places.size (), 1 );
    return 0;
}

/** @brief Záložka, kterou konfigurace odmítne (dlouhá cesta), zůstane v IGFD a další snímek ji nesmaže. */
static int test_places_rejected_bookmark_stays ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );
    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog open" );

    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT ( bm != NULL, "Bookmarks group" );
    std::string long_path = "/" + std::string ( MZDISK_CONFIG_PATH_MAX, 'x' );
    bm->AddPlace ( "Long", long_path, true );

    /* stderr dostane varování; konfigurace se nezmění, takže se neukládá */
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "rejected bookmark does not change the config" );
    TEST_ASSERT_EQ_INT ( fx.cfg.bookmark_count, 2 );
    ui_frame ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "next frame" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 3 );
    dlg ()->Close ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "close" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "after close" );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 3 );
    TEST_ASSERT_EQ_STR ( bm->places[2].name.c_str (), "Long" );
    return 0;
}

/**
 * @brief Odebrání upravované záložky tlačítkem "-" úpravu ukončí a hned se uloží, sousední se nepřejmenuje (bug 2026-12-17-015).
 *
 * Kliká na skutečné tlačítko IGFD, hlídá tedy i opravu v kopii knihovny (emulátor cd1cebda1).
 */
static int test_places_remove_ends_edit ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );
    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog open" );

    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT ( bm != NULL && bm->places.size () == 2, "Bookmarks group" );
    dlg ()->SetPlacesPaneShown ( true );
    bm->opened = true;
    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "the opened group is taken to the config" );
    bm->selectedPlaceForEdition = 0;
    snprintf ( bm->editBuffer, sizeof ( bm->editBuffer ), "%s", "Alpha" );
    for ( int i = 0; i < 3; i++ ) ui_frame ();
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "edit in progress" );

    /* druhé tlačítko prvního řádku skupiny, za "+" */
    const ImGuiWindow *child = NULL;
    for ( const ImGuiWindow *w : GImGui->Windows ) {
        if ( w->WasActive && strstr ( w->Name, "##group_child" ) && strstr ( w->Name, placesBookmarksGroupName ) ) child = w;
    }
    TEST_ASSERT ( child != NULL, "the Bookmarks group is drawn" );
    const ImGuiStyle &style = ImGui::GetStyle ();
    const float add_w = ImGui::CalcTextSize ( addPlaceButtonString, NULL, true ).x + style.FramePadding.x * 2.0f;
    ImGuiIO &io = ImGui::GetIO ();
    io.AddMousePosEvent ( child->Pos.x + add_w + style.ItemSpacing.x + style.FramePadding.x + 2.0f,
                          child->Pos.y + ImGui::GetFrameHeight () * 0.5f );
    ui_frame ();
    io.AddMouseButtonEvent ( 0, true );
    ui_frame ();
    io.AddMouseButtonEvent ( 0, false );
    for ( int i = 0; i < 2; i++ ) ui_frame ();
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 1 );

    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "removal requests a save at once" );
    TEST_ASSERT_EQ_INT ( bm->selectedPlaceForEdition, -1 );
    TEST_ASSERT_EQ_INT ( fx.cfg.bookmark_count, 1 );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[0].name, "Beta" );
    dlg ()->Close ();
    (void) mzdisk_places_frame ( &fx.cfg );
    return 0;
}


/**
 * @brief Přejmenování záložky se do konfigurace vezme až po skončení editace (ne při každém znaku).
 *
 * IGFD píše jméno do place při každém stisku klávesy a selectedPlaceForEdition drží index
 * upravované položky; po jeho vynulování (Enter, klik jinam) se jméno vezme jednou.
 */
static int test_places_rename_syncs_after_edit ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );
    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog open" );

    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT ( bm != NULL && bm->places.size () == 2, "Bookmarks group" );

    /* editace probíhá: jméno se mění po znacích */
    bm->selectedPlaceForEdition = 0;
    bm->places[0].name = "R";
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "typing does not request a save" );
    bm->places[0].name = "Ren";
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "typing, next character" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[0].name, "Alpha" );

    /* konec editace (Enter): vezme se jednou */
    bm->places[0].name = "Renamed";
    bm->selectedPlaceForEdition = -1;
    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "end of the edit requests a save" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[0].name, "Renamed" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[0].path, "/data/alpha" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "taken only once" );

    /* zavření dialogu uprostřed editace: úprava se vezme v prvním snímku po zavření */
    bm->selectedPlaceForEdition = 1;
    bm->places[1].name = "Bx";
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "second edit in progress" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[1].name, "Beta" );
    dlg ()->Close ();
    TEST_ASSERT ( mzdisk_places_frame ( &fx.cfg ), "closing the dialog takes the edit" );
    TEST_ASSERT_EQ_STR ( fx.cfg.bookmarks[1].name, "Bx" );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "stable afterwards" );
    return 0;
}

/** @brief Příznak rozbalení skupiny změněný v konfiguraci zvenku se do IGFD promítne i při otevřeném dialogu. */
static int test_places_external_flags_while_open ( void )
{
    st_PLACES_FIX fx;
    TEST_ASSERT ( fx.tmp[0] != '\0', "fixture tmp dir" );
    fx.cfg.places_recent_open = false;
    set_bookmarks ( &fx.cfg, 2, k_names2, k_paths2 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "initial load" );
    open_dialog ( fx.tmp );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "dialog open" );

    auto *rc = group_of ( recent_name () );
    TEST_ASSERT ( rc != NULL && !rc->opened, "Recent group is collapsed" );
    fx.cfg.places_recent_open = true;
    static const char *const n1[] = { "Delta" };
    static const char *const p1[] = { "/data/delta" };
    set_bookmarks ( &fx.cfg, 1, n1, p1 );
    TEST_ASSERT ( !mzdisk_places_frame ( &fx.cfg ), "external change does not request a save" );
    TEST_ASSERT ( rc->opened, "flag applies immediately while open" );
    auto *bm = group_of ( placesBookmarksGroupName );
    TEST_ASSERT_EQ_UINT ( (unsigned) bm->places.size (), 2 );
    TEST_ASSERT_EQ_STR ( bm->places[0].name.c_str (), "Alpha" );
    return 0;
}

int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_places_initial_load );
    RUN_TEST ( test_places_user_edit_to_config );
    RUN_TEST ( test_places_toggle_opened_to_config );
    RUN_TEST ( test_places_external_change_reloads_when_closed );
    RUN_TEST ( test_places_reset_keeps_bookmarks_resets_open );
    RUN_TEST ( test_places_recent_after_ok );
    RUN_TEST ( test_places_recent_chained_open );
    RUN_TEST ( test_places_rejected_bookmark_stays );
    RUN_TEST ( test_places_rename_syncs_after_edit );
    RUN_TEST ( test_places_remove_ends_edit );
    RUN_TEST ( test_places_external_flags_while_open );
    TEST_SUMMARY ();
}
