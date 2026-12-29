/**
 * @file test_igfd_utf8.cpp
 * @brief Headless testy kopie ImGuiFileDialog (src/mzdisk/libs/igfd): složka s diakritikou a skupina Bookmarks.
 *
 * Bez okna a bez rendereru (kontext ImGui jen počítá rozvržení). Dialog čte skutečný dočasný
 * adresář `<tmp>/Jiří` s podadresářem `podsložka` a souborem `žluť.dsk` (3 bajty) a ověřuje:
 *  - výpis souboru s diakritikou a jeho velikost, výpis podadresáře (dirent: opendir, readdir, stat),
 *  - `IsFileExist()` a `IsDirectoryExist()` s cestou v UTF-8,
 *  - po konstrukci existuje editovatelná skupina Bookmarks (USE_PLACES_BOOKMARKS), zavřená.
 * Jména s '%' a '##', Shift+klik a Ctrl+A (bug 2026-12-19-004) zkouší nad složkou st_IGFD_NAMES.
 *
 * Obdoba testu `ui-s31-filechooser-utf8` emulátoru mz800new. Adresář a soubory vznikají
 * a zanikají přes fs_utf8 (UTF-8 i na Windows).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <memory>
#include <vector>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"

extern "C" {
#include "fs_utf8.h"
}

#include "libs/igfd/ImGuiFileDialog.h"

/** @brief Jméno testovací složky s diakritikou. */
#define IGFD_T_DIR "Jiří"
/** @brief Jméno podadresáře s diakritikou. */
#define IGFD_T_SUBDIR "podsložka"
/** @brief Jméno souboru s diakritikou (3 bajty obsahu). */
#define IGFD_T_FILE "žluť.dsk"
/** @brief Klíč dialogu testů. */
#define IGFD_T_KEY "IgfdUtf8Dlg"
/** @brief Druhý soubor složky (test výběru Ctrl+klikem). */
#define IGFD_T_FILE2 "b.dsk"

/**
 * @brief Přístup k chráněnému IGFD::FileDialog::m_FileDialogInternal (jen testy).
 *
 * Ukazatel na člen se bere v kontextu odvozené třídy, kde je chráněný člen přístupný.
 */
struct IgfdPeek : IGFD::FileDialog {
    /** @brief Ukazatel na člen m_FileDialogInternal. */
    static IGFD::FileDialogInternal IGFD::FileDialog::*member ( void ) { return &IgfdPeek::m_FileDialogInternal; }
};

/** @brief Vnitřní stav dialogu @p d. */
static IGFD::FileDialogInternal &internal_of ( IGFD::FileDialog *d )
{
    return d->*IgfdPeek::member ();
}

/** @brief Smaže prázdný adresář s cestou v UTF-8; 0 = OK. */
static int rmdir_utf8 ( const char *path )
{
#ifdef _WIN32
    wchar_t w[1024];
    if ( MultiByteToWideChar ( CP_UTF8, 0, path, -1, w, 1024 ) <= 0 ) return -1;
    return _wrmdir ( w );
#else
    return rmdir ( path );
#endif
}

/**
 * @brief Headless kontext ImGui a dočasný adresář s úklidem i při selhání assertu.
 *
 * @invariant root je prázdný řetězec, nebo existující dočasný adresář testu.
 */
struct st_IGFD_FIX {
    ImGuiContext *ctx;  /**< Kontext ImGui; NULL po zrušení. */
    char root[512];     /**< Dočasný adresář z test_make_tmpdir(). */
    char dir[640];      /**< `<root>/Jiří`. */
    char sub[700];      /**< `<root>/Jiří/podsložka`. */
    char file[700];     /**< `<root>/Jiří/žluť.dsk`. */
    char file2[700];    /**< `<root>/Jiří/b.dsk`. */

    /** @brief Vytvoří kontext (písmo ImGui, bez rendereru) a adresář se souborem. */
    st_IGFD_FIX () : ctx ( NULL )
    {
        root[0] = dir[0] = sub[0] = file[0] = file2[0] = '\0';
        ctx = ImGui::CreateContext ();
        ImGuiIO &io = ImGui::GetIO ();
        io.IniFilename = NULL;
        io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
        io.DisplaySize = ImVec2 ( 1280.0f, 800.0f );
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault ();
        if ( !test_make_tmpdir ( root, sizeof ( root ), "igfd_utf8" ) ) { root[0] = '\0'; return; }
        snprintf ( dir, sizeof ( dir ), "%s/" IGFD_T_DIR, root );
        snprintf ( sub, sizeof ( sub ), "%s/" IGFD_T_SUBDIR, dir );
        snprintf ( file, sizeof ( file ), "%s/" IGFD_T_FILE, dir );
        snprintf ( file2, sizeof ( file2 ), "%s/" IGFD_T_FILE2, dir );
        if ( mzdisk_fs_mkdir_p ( sub ) != 0 ) return;
        FILE *f = mzdisk_fs_fopen ( file, "wb" );
        if ( f ) { fwrite ( "abc", 1, 3, f ); fclose ( f ); }
        f = mzdisk_fs_fopen ( file2, "wb" );
        if ( f ) { fwrite ( "xy", 1, 2, f ); fclose ( f ); }
    }

    /** @brief Zruší kontext a smaže adresář. */
    ~st_IGFD_FIX ()
    {
        if ( ctx ) {
            for ( ImTextureData *tex : ImGui::GetPlatformIO ().Textures ) {
                tex->SetTexID ( ImTextureID_Invalid );
                tex->SetStatus ( ImTextureStatus_Destroyed );
            }
            ImGui::DestroyContext ( ctx );
        }
        if ( root[0] ) {
            mzdisk_fs_remove ( file );
            mzdisk_fs_remove ( file2 );
            rmdir_utf8 ( sub );
            rmdir_utf8 ( dir );
            rmdir_utf8 ( root );
        }
    }

    /** @brief Fixture se nekopíruje. */
    st_IGFD_FIX ( const st_IGFD_FIX & ) = delete;
    st_IGFD_FIX &operator= ( const st_IGFD_FIX & ) = delete;
};

/** @brief Některý snímek od posledního vynulování potvrdil dialog (Display() vrátil true a IsOk()). */
static bool s_confirmed = false;

/** @brief Jeden snímek s dialogem @p d; potvrzení si zapamatuje v s_confirmed (IsOk() platí jen do dalšího Display()). */
static void frame ( IGFD::FileDialog *d )
{
    ImGui::GetIO ().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    if ( d->Display ( IGFD_T_KEY ) && d->IsOk () ) s_confirmed = true;
    ImGui::EndFrame ();
}

/** @brief Řádek seznamu se jménem @p name; prázdný ukazatel = není. */
static std::shared_ptr<IGFD::FileInfos> row_of ( IGFD::FileDialog *d, const char *name )
{
    IGFD::FileManager &fm = internal_of ( d ).fileManager;
    for ( size_t i = 0; i < fm.GetFilteredListSize (); i++ ) {
        auto f = fm.GetFilteredFileAt ( i );
        if ( f && f->fileNameExt == name ) return f;
    }
    return nullptr;
}

/** @brief Výpis adresáře s diakritikou: soubor s velikostí, podadresář, IsFileExist a IsDirectoryExist. */
static int test_igfd_utf8_dir_listing ( void )
{
    st_IGFD_FIX fx;
    TEST_ASSERT ( fx.root[0] != '\0' && mzdisk_fs_is_file ( fx.file ), "fixture (tmp dir with diacritics)" );

    IGFD::FileDialog d;
    IGFD::FileDialogConfig cfg;
    cfg.path = fx.dir;
    cfg.countSelectionMax = 1;
    d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    for ( int i = 0; i < 3; i++ ) frame ( &d );

    auto f = row_of ( &d, IGFD_T_FILE );
    TEST_ASSERT ( f != nullptr, "listing contains the file with diacritics" );
    TEST_ASSERT ( f->fileType.isFile (), "the file is listed as a file" );
    TEST_ASSERT_EQ_UINT ( (unsigned) f->fileSize, 3 );
    auto s = row_of ( &d, IGFD_T_SUBDIR );
    TEST_ASSERT ( s != nullptr, "listing contains the subdirectory with diacritics" );
    TEST_ASSERT ( s->fileType.isDir (), "the subdirectory is listed as a directory" );

    IGFD::IFileSystem *fs = internal_of ( &d ).fileManager.GetFileSystemInstance ();
    TEST_ASSERT ( fs != NULL, "file system instance" );
    TEST_ASSERT ( fs->IsFileExist ( fx.file ), "IsFileExist with diacritics" );
    TEST_ASSERT ( fs->IsDirectoryExist ( fx.dir ), "IsDirectoryExist with diacritics" );
    d.Close ();
    return 0;
}

/** @brief Po konstrukci existuje editovatelná zavřená skupina Bookmarks. */
static int test_igfd_bookmarks_group_exists ( void )
{
    st_IGFD_FIX fx;
    IGFD::FileDialog d;
    auto *g = d.GetPlacesGroupPtr ( placesBookmarksGroupName );
    TEST_ASSERT ( g != NULL, "Bookmarks group exists" );
    TEST_ASSERT ( g->canBeEdited, "Bookmarks group is editable" );
    TEST_ASSERT ( !g->opened, "Bookmarks group is closed by default" );
    return 0;
}

/**
 * @brief Ctrl+klik: po odznačení jednoho ze dvou řádků ukazuje pole File Name zbylý řádek.
 *
 * Výběr A, B, pak odznačení B: pole File Name musí nést A (výběr), ne odebrané B,
 * jinak by Put vzal odznačený soubor jako přepsané jméno (bug 2026-12-15-002,
 * m_RemoveFileNameInSelection(), oprava z emulátoru bd88c85a8). Po odznačení i A je
 * pole prázdné (ne "0 files Selected") a výběr je prázdný. Nový výběr obou řádků
 * zmizí po OpenCurrentPath() (změna složky nebo filtru, tamtéž).
 */
static int test_igfd_ctrl_deselect_keeps_remaining_name ( void )
{
    st_IGFD_FIX fx;
    TEST_ASSERT ( fx.root[0] != '\0' && mzdisk_fs_is_file ( fx.file2 ), "fixture with two files" );

    IGFD::FileDialog d;
    IGFD::FileDialogConfig cfg;
    cfg.path = fx.dir;
    cfg.countSelectionMax = 0;
    d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    for ( int i = 0; i < 3; i++ ) frame ( &d );
    auto a = row_of ( &d, IGFD_T_FILE );
    auto b = row_of ( &d, IGFD_T_FILE2 );
    if ( !a || !b ) d.Close ();
    TEST_ASSERT ( a && b, "both files are listed" );

    IGFD::FileDialogInternal &in = internal_of ( &d );
    ImGuiIO &io = ImGui::GetIO ();
    io.AddKeyEvent ( ImGuiMod_Ctrl, true );
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    in.fileManager.SelectOrDeselectFileName ( in, a );
    in.fileManager.SelectOrDeselectFileName ( in, b );
    const std::string two = in.fileManager.fileNameBuffer;
    in.fileManager.SelectOrDeselectFileName ( in, b );
    const std::string one = in.fileManager.fileNameBuffer;
    const size_t one_count = d.GetSelection ().size ();
    in.fileManager.SelectOrDeselectFileName ( in, a );
    const std::string none = in.fileManager.fileNameBuffer;
    const size_t none_count = d.GetSelection ().size ();
    in.fileManager.SelectOrDeselectFileName ( in, a );
    in.fileManager.SelectOrDeselectFileName ( in, b );
    const size_t before_rescan = d.GetSelection ().size ();
    in.fileManager.OpenCurrentPath ( in );
    const size_t after_rescan = d.GetSelection ().size ();
    ImGui::EndFrame ();
    io.AddKeyEvent ( ImGuiMod_Ctrl, false );
    d.Close ();

    TEST_ASSERT_EQ_STR ( two.c_str (), "2 files Selected" );
    TEST_ASSERT_EQ_UINT ( (unsigned) one_count, 1 );
    TEST_ASSERT_EQ_STR ( one.c_str (), IGFD_T_FILE );
    TEST_ASSERT_EQ_UINT ( (unsigned) none_count, 0 );
    TEST_ASSERT_EQ_STR ( none.c_str (), "" );
    TEST_ASSERT_EQ_UINT ( (unsigned) before_rescan, 2 );
    TEST_ASSERT_EQ_UINT ( (unsigned) after_rescan, 0 );
    return 0;
}

/** @brief Stisk a puštění levého tlačítka na místě @p pos, každé v jednom snímku. */
static void click ( IGFD::FileDialog *d, ImVec2 pos )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.AddMousePosEvent ( pos.x, pos.y );
    frame ( d );
    io.AddMouseButtonEvent ( 0, true );
    frame ( d );
    io.AddMouseButtonEvent ( 0, false );
    frame ( d );
    frame ( d );
}

/**
 * @brief Dvojklik na složku do ní jen vstoupí, soubor ani složku pod kurzorem v novém výpisu neotevře (bug 2026-12-17-014).
 *
 * Řádek složky se hledá klikáním po řádcích seznamu (poloha prvního řádku závisí na písmu). Po dvojkliku
 * ukazuje dialog obsah složky a je otevřený; pozdější dvojklik na soubor ho potvrdí jako dřív.
 */
static int test_igfd_double_click_enters_dir_only ( void )
{
    st_IGFD_FIX fx;
    TEST_ASSERT ( fx.root[0] != '\0' && mzdisk_fs_is_file ( fx.file ), "fixture" );
    ImGui::GetIO ().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; /* jako aplikace: složku otevírá jeden klik */

    IGFD::FileDialog d;
    IGFD::FileDialogConfig cfg;
    cfg.path = fx.root;
    cfg.countSelectionMax = 1;
    d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    ImGui::GetIO ().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowSize ( ImVec2 ( 900, 600 ) ); /* bez velikosti vznikne okno bez místa na seznam */
    d.Display ( IGFD_T_KEY );
    ImGui::EndFrame ();
    for ( int i = 0; i < 4; i++ ) frame ( &d );
    ImGuiContext &g = *GImGui;
    const ImGuiTable *table = NULL;
    for ( int i = 0; i < g.Tables.GetMapSize (); i++ ) {
        ImGuiTable *t = g.Tables.TryGetMapData ( i );
        if ( t && t->LastFrameActive >= g.FrameCount - 1 ) table = t;
    }
    if ( !table ) d.Close ();
    TEST_ASSERT ( table != NULL, "file list table" );

    const float x = table->WorkRect.Min.x + 40.0f;
    const float row = ImGui::GetTextLineHeightWithSpacing ();
    ImVec2 at ( x, 0.0f );
    bool found = false;
    for ( int r = 0; r < 6 && !found; r++ ) {
        at.y = table->WorkRect.Min.y + row * ( (float) r + 0.5f );
        click ( &d, at );
        const std::string path = d.GetCurrentPath ();
        if ( path.find ( IGFD_T_DIR ) != std::string::npos ) { found = true; break; }
        if ( r == 5 ) break;
        for ( int i = 0; i < 40; i++ ) frame ( &d ); /* ať další klik není dvojklik */
    }
    if ( !found ) d.Close ();
    TEST_ASSERT ( found, "a single click entered the directory" );
    const std::string entered = d.GetCurrentPath ();

    /* druhý klik dvojkliku trefí řádky nového výpisu (složku, pak po sobě i soubory) */
    s_confirmed = false;
    click ( &d, at );
    TEST_ASSERT_EQ_STR ( d.GetCurrentPath ().c_str (), entered.c_str () );
    TEST_ASSERT ( d.IsOpened () && !s_confirmed, "the dialog stays open and nothing is confirmed" );
    TEST_ASSERT_EQ_UINT ( (unsigned) d.GetSelection ().size (), 0 );

    /* běžný dvojklik na soubor dialog dál potvrdí; na řádku podsložky nebo ".." jen změní složku */
    cfg.path = fx.dir;
    for ( int r = 0; r < 8 && !s_confirmed; r++ ) {
        d.Close ();
        d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
        for ( int i = 0; i < 40; i++ ) frame ( &d );
        const ImVec2 p ( x, table->WorkRect.Min.y + row * ( (float) r + 0.5f ) );
        click ( &d, p );
        if ( d.GetCurrentPath () == entered ) click ( &d, p );
    }
    TEST_ASSERT ( s_confirmed, "a double click on a file confirms the dialog" );
    d.Close ();
    return 0;
}

/**
 * @brief Adresář s koncovým oddělovačem (Windows po ".." nebo kliku v cestě) nedá v cestě souboru dva (bug 2026-12-17-029).
 */
static int test_igfd_no_doubled_separator ( void )
{
    st_IGFD_FIX fx;
    TEST_ASSERT ( fx.root[0] != '\0' && mzdisk_fs_is_file ( fx.file ), "fixture" );
    IGFD::FileDialog d;
    IGFD::FileDialogConfig cfg;
    cfg.path = fx.dir;
    cfg.countSelectionMax = 1;
    d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    for ( int i = 0; i < 3; i++ ) frame ( &d );
    auto row = row_of ( &d, IGFD_T_FILE );
    if ( !row ) d.Close ();
    TEST_ASSERT ( row != nullptr, "the file is listed" );

    IGFD::FileDialogInternal &in = internal_of ( &d );
    ImGui::NewFrame ();
    in.fileManager.SelectOrDeselectFileName ( in, row );
    const std::string sep = IGFD::Utils::GetPathSeparator ();
    const std::string dir = d.GetCurrentPath ();
    const std::string want = dir + sep + IGFD_T_FILE;
    for ( int k = 0; k < 2; k++ ) {
        in.fileManager.SetCurrentPath ( k ? dir + sep : dir );
        const std::string path = d.GetFilePathName ();
        auto sel = d.GetSelection ();
        auto ordered = d.GetSelectionOrdered ();
        in.fileManager.dLGDirectoryMode = true; /* výběr složky: vybraná položka za adresářem */
        const std::string picked = d.GetCurrentPath ();
        in.fileManager.dLGDirectoryMode = false;
        if ( path != want || picked != want || sel.size () != 1 || sel.begin ()->second != want || ordered.size () != 1 || ordered[0] != want ) {
            ImGui::EndFrame ();
            d.Close ();
            TEST_ASSERT_EQ_STR ( path.c_str (), want.c_str () );
            TEST_ASSERT_EQ_STR ( picked.c_str (), want.c_str () );
            TEST_ASSERT ( false, "GetSelection and GetSelectionOrdered give the path with one separator" );
        }
    }
    ImGui::EndFrame ();
    d.Close ();
    return 0;
}

/**
 * @brief Dočasná složka s danými soubory (1 bajt) a podsložkami; destruktor ji smaže.
 *
 * @invariant root je prázdný řetězec, nebo existující dočasný adresář. ok = vše se vytvořilo.
 */
struct st_IGFD_NAMES {
    char root[512];                 /**< Složka z test_make_tmpdir(). */
    std::vector<std::string> dirs;  /**< Podsložky, nadřazená před vnořenou. */
    std::vector<std::string> files; /**< Soubory, cesta proti root s oddělovačem '/'. */
    bool ok;                        /**< Složka, podsložky i soubory existují. */

    /** @brief Založí složku. @param d Podsložky. @param f Soubory. */
    st_IGFD_NAMES ( const std::vector<std::string> &d, const std::vector<std::string> &f ) : dirs ( d ), files ( f ), ok ( false )
    {
        if ( !test_make_tmpdir ( root, sizeof ( root ), "igfd_names" ) ) { root[0] = '\0'; return; }
        ok = true;
        for ( const std::string &n : dirs ) ok = mzdisk_fs_mkdir_p ( full ( n ).c_str () ) == 0 && ok;
        for ( const std::string &n : files ) {
            FILE *h = mzdisk_fs_fopen ( full ( n ).c_str (), "wb" );
            if ( !h ) { ok = false; continue; }
            fputc ( 'x', h );
            fclose ( h );
        }
    }

    /** @brief Smaže soubory, podsložky i složku. */
    ~st_IGFD_NAMES ()
    {
        if ( !root[0] ) return;
        for ( const std::string &n : files ) mzdisk_fs_remove ( full ( n ).c_str () );
        for ( size_t i = dirs.size (); i > 0; i-- ) rmdir_utf8 ( full ( dirs[i - 1] ).c_str () );
        rmdir_utf8 ( root );
    }

    /** @brief Složka se nekopíruje. */
    st_IGFD_NAMES ( const st_IGFD_NAMES & ) = delete;
    st_IGFD_NAMES &operator= ( const st_IGFD_NAMES & ) = delete;

    /** @brief Celá cesta položky @p n. */
    std::string full ( const std::string &n ) const { return std::string ( root ) + "/" + n; }
};

/** @brief Otevře dialog nad složkou @p dir v okně, do kterého se vejdou všechny řádky. @param max_sel 0 = více souborů. */
static void open_names ( IGFD::FileDialog *d, const std::string &dir, int max_sel )
{
    IGFD::FileDialogConfig cfg;
    cfg.path = dir;
    cfg.countSelectionMax = max_sel;
    cfg.flags = ImGuiFileDialogFlags_ReadOnlyFileNameField;
    d->OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    ImGui::GetIO ().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowSize ( ImVec2 ( 1200, 700 ) );
    d->Display ( IGFD_T_KEY );
    ImGui::EndFrame ();
    for ( int i = 0; i < 4; i++ ) frame ( d );
}

/** @brief Text, který dialog vykreslí v jednom snímku (záznam textu ImGui). */
static std::string shown_text ( IGFD::FileDialog *d )
{
    ImGui::NewFrame ();
    ImGui::LogToBuffer ();
    d->Display ( IGFD_T_KEY );
    std::string s = GImGui->LogBuffer.c_str ();
    ImGui::LogFinish ();
    ImGui::EndFrame ();
    return s;
}

/** @brief Vybraná jména v pořadí výběru, oddělená čárkou. */
static std::string selected ( IGFD::FileDialog *d )
{
    std::string out;
    for ( const std::string &path : d->GetSelectionOrdered () ) {
        if ( !out.empty () ) out += ",";
        out += path.substr ( path.find_last_of ( "/\\" ) + 1 );
    }
    return out;
}

/** @brief Klik na řádek se jménem @p name. @param shift Se Shiftem. @return false = řádek v seznamu není. */
static bool pick ( IGFD::FileDialog *d, const char *name, bool shift )
{
    auto row = row_of ( d, name );
    if ( !row ) return false;
    IGFD::FileDialogInternal &in = internal_of ( d );
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, shift );
    ImGui::NewFrame ();
    in.fileManager.SelectOrDeselectFileName ( in, row );
    ImGui::EndFrame ();
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, false );
    frame ( d );
    return true;
}

/** @brief Stiskne a pustí Ctrl+A. */
static void press_ctrl_a ( IGFD::FileDialog *d )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.AddKeyEvent ( ImGuiMod_Ctrl, true );
    io.AddKeyEvent ( ImGuiKey_A, true );
    for ( int i = 0; i < 3; i++ ) frame ( d );
    io.AddKeyEvent ( ImGuiKey_A, false );
    io.AddKeyEvent ( ImGuiMod_Ctrl, false );
    for ( int i = 0; i < 3; i++ ) frame ( d );
}

/**
 * @brief Poslední řádek dlouhého výpisu jde doscrollovat a vybrat (bug 2026-12-29-001).
 *
 * Styl jako v aplikaci (uikit): ItemSpacing.y 2 a CellPadding.y 2, řádek tabulky je tedy vyšší než
 * GetTextLineHeightWithSpacing(). Výpis se posune na konec jako tahem posuvníku a klik těsně nad dolní hranou
 * seznamu musí vybrat poslední soubor.
 */
static int test_igfd_last_row_reachable ( void )
{
    st_IGFD_FIX fx;
    TEST_ASSERT ( fx.root[0] != '\0', "fixture" );
    ImGui::GetStyle ().ItemSpacing.y = 2.0f;
    ImGui::GetStyle ().CellPadding.y = 2.0f;
    std::vector<std::string> files;
    for ( int i = 0; i < 60; i++ ) {
        char name[16];
        snprintf ( name, sizeof ( name ), "f%02d.dsk", i );
        files.push_back ( name );
    }
    st_IGFD_NAMES nm ( {}, files );
    TEST_ASSERT ( nm.ok, "files created" );

    IGFD::FileDialog d;
    IGFD::FileDialogConfig cfg;
    cfg.path = nm.root;
    cfg.countSelectionMax = 1;
    d.OpenDialog ( IGFD_T_KEY, "Test", ".dsk", cfg );
    ImGui::GetIO ().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowSize ( ImVec2 ( 900, 500 ) );
    d.Display ( IGFD_T_KEY );
    ImGui::EndFrame ();
    for ( int i = 0; i < 4; i++ ) frame ( &d );
    ImGuiContext &g = *GImGui;
    ImGuiTable *table = NULL;
    for ( int i = 0; i < g.Tables.GetMapSize (); i++ ) {
        ImGuiTable *t = g.Tables.TryGetMapData ( i );
        if ( t && t->LastFrameActive >= g.FrameCount - 1 ) table = t;
    }
    if ( !table || !table->InnerWindow ) d.Close ();
    TEST_ASSERT ( table != NULL && table->InnerWindow != NULL, "file list table" );
    ImGuiWindow *list = table->InnerWindow;
    TEST_ASSERT ( list->ScrollMax.y > 0.0f, "the list needs scrolling" );

    /* na konec jako tahem posuvníku; opakovaně, obsah se může ještě dopočítat */
    for ( int i = 0; i < 30; i++ ) {
        ImGui::SetScrollY ( list, list->ScrollMax.y );
        frame ( &d );
    }
    const float x = table->WorkRect.Min.x + 40.0f;
    const float bottom = list->InnerClipRect.Max.y;
    std::string got;
    for ( float dy = 2.0f; dy < 40.0f && got.empty (); dy += 3.0f ) {
        click ( &d, ImVec2 ( x, bottom - dy ) );
        got = selected ( &d );
        for ( int i = 0; i < 40; i++ ) frame ( &d ); /* ať další klik není dvojklik */
    }
    d.Close ();
    TEST_ASSERT_EQ_STR ( got.c_str (), "f59.dsk" );
    return 0;
}

/**
 * @brief Jména s '%' a '##' se zobrazí celá a nejsou formátem printf (bug 2026-12-19-004).
 *
 * Dřív šlo jméno do vsnprintf() jako formát: "%s" četlo neexistující argumenty a mohlo program shodit.
 */
static int test_igfd_special_names_shown ( void )
{
    st_IGFD_FIX fx;
    const std::vector<std::string> files = { "100%d.dsk", "50%.dsk", "a##b.dsk", "c###d.dsk", "%s%s%s%s%s%s%s%s.dsk" };
    st_IGFD_NAMES t ( { "sub##2 100%" }, files );
    TEST_ASSERT ( t.ok, "fixture" );
    IGFD::FileDialog d;
    open_names ( &d, t.root, 1 );
    const std::string text = shown_text ( &d );
    d.Close ();
    for ( const std::string &n : files ) TEST_ASSERT ( text.find ( n ) != std::string::npos, n.c_str () );
    TEST_ASSERT ( text.find ( t.dirs[0] ) != std::string::npos, t.dirs[0].c_str () );
    return 0;
}

/** @brief Jména se stejnou částí od "###" jdou kliknutím vybrat obě (bug 2026-12-19-004, dřív měla totéž ID). */
static int test_igfd_hash_names_clickable ( void )
{
    st_IGFD_FIX fx;
    st_IGFD_NAMES t ( {}, { "x###1.dsk", "y###1.dsk" } );
    TEST_ASSERT ( t.ok, "fixture" );
    IGFD::FileDialog d;
    open_names ( &d, t.root, 1 );
    ImGuiContext &g = *GImGui;
    const ImGuiTable *table = NULL;
    for ( int i = 0; i < g.Tables.GetMapSize (); i++ ) {
        ImGuiTable *c = g.Tables.TryGetMapData ( i );
        if ( c && c->LastFrameActive >= g.FrameCount - 1 ) table = c;
    }
    if ( !table ) d.Close ();
    TEST_ASSERT ( table != NULL, "file list table" );
    const float row = ImGui::GetTextLineHeightWithSpacing ();
    const ImVec2 first ( table->WorkRect.Min.x + 40.0f, table->WorkRect.Min.y + row * 0.5f );
    bool x = false, y = false;
    for ( int r = 5; r >= 0 && !( x && y ); r-- ) { /* odspodu: první řádek ".." by složku opustil */
        click ( &d, ImVec2 ( first.x, first.y + row * (float) r ) );
        for ( int i = 0; i < 40; i++ ) frame ( &d );
        const std::string s = selected ( &d );
        x = x || s == "x###1.dsk";
        y = y || s == "y###1.dsk";
    }
    d.Close ();
    TEST_ASSERT ( x && y, "a click selects each of the two rows" );
    return 0;
}

/** @brief Shift+klik, když začátek rozsahu není v seznamu, vybere jen kliknutý řádek, další už rozsah (bug 2026-12-19-004). */
static int test_igfd_shift_without_anchor ( void )
{
    st_IGFD_FIX fx;
    st_IGFD_NAMES t ( { "sub" }, { "a.dsk", "b.dsk", "sub/a.dsk", "sub/d.dsk", "sub/e.dsk", "sub/f.dsk" } );
    TEST_ASSERT ( t.ok, "fixture" );
    IGFD::FileDialog d;
    open_names ( &d, t.root, 0 );
    IGFD::FileDialogInternal &in = internal_of ( &d );
    bool rows = pick ( &d, "b.dsk", false );
    ImGui::NewFrame ();
    in.fileManager.SetCurrentPath ( t.full ( "sub" ) );
    in.fileManager.OpenCurrentPath ( in );
    ImGui::EndFrame ();
    frame ( &d );
    /* druhý a třetí soubor zobrazení, pořadí řazení test nepředepisuje */
    std::vector<std::string> list;
    for ( size_t i = 0; i < in.fileManager.GetFilteredListSize (); i++ ) {
        auto f = in.fileManager.GetFilteredFileAt ( i );
        if ( f && !f->fileType.isDir () ) list.push_back ( f->fileNameExt );
    }
    if ( list.size () != 4 ) d.Close ();
    TEST_ASSERT_EQ_UINT ( (unsigned) list.size (), 4 );
    rows = pick ( &d, list[1].c_str (), true ) && rows;
    const std::string one = selected ( &d );
    rows = pick ( &d, list[2].c_str (), true ) && rows;
    const std::string two = selected ( &d );
    d.Close ();
    TEST_ASSERT ( rows, "all clicked rows are listed" );
    TEST_ASSERT_EQ_STR ( one.c_str (), list[1].c_str () );
    TEST_ASSERT_EQ_STR ( two.c_str (), ( list[1] + "," + list[2] ).c_str () );
    return 0;
}

/** @brief Ctrl+A v poli hledání patří textu, jinde označí soubory bez složek (bug 2026-12-19-004). */
static int test_igfd_ctrl_a_files_only ( void )
{
    st_IGFD_FIX fx;
    st_IGFD_NAMES t ( { "sub" }, { "a.dsk", "b.dsk", "c.dsk" } );
    TEST_ASSERT ( t.ok, "fixture" );
    IGFD::FileDialog d;
    open_names ( &d, t.root, 0 );
    ImGuiWindow *win = NULL;
    const char *fields[] = { "##FileName", "##InputImGuiFileDialogSearchField" };
    bool rows = pick ( &d, "b.dsk", false ), active = true;
    std::string in_field[2];
    for ( int k = 0; k < 2; k++ ) {
        for ( ImGuiWindow *w : GImGui->Windows ) { /* pole leží v podokně, jehož ID je z titulku dialogu */
            if ( w->ParentWindow && w->ChildId == w->ParentWindow->GetID ( "Test##" IGFD_T_KEY ) ) win = w;
        }
        if ( !win ) break;
        const ImGuiID id = win->GetID ( fields[k] );
        ImGui::NewFrame ();
        ImGui::FocusWindow ( win );
        ImGui::ActivateItemByID ( id );
        d.Display ( IGFD_T_KEY );
        ImGui::EndFrame ();
        for ( int i = 0; i < 3; i++ ) frame ( &d );
        active = active && GImGui->ActiveId == id;
        press_ctrl_a ( &d );
        in_field[k] = selected ( &d );
        ImGui::NewFrame ();
        ImGui::ClearActiveID ();
        d.Display ( IGFD_T_KEY );
        ImGui::EndFrame ();
        frame ( &d );
    }
    press_ctrl_a ( &d );
    const size_t count = d.GetSelectionOrdered ().size ();
    const std::string all = selected ( &d );
    d.Close ();
    TEST_ASSERT ( rows && win != NULL && active, "the row is listed and both fields can be activated" );
    TEST_ASSERT_EQ_STR ( in_field[0].c_str (), "b.dsk" );
    TEST_ASSERT_EQ_STR ( in_field[1].c_str (), "b.dsk" );
    TEST_ASSERT_EQ_UINT ( (unsigned) count, 3 );
    TEST_ASSERT ( all.find ( "sub" ) == std::string::npos, "the folder is not selected" );
    return 0;
}

int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_igfd_utf8_dir_listing );
    RUN_TEST ( test_igfd_bookmarks_group_exists );
    RUN_TEST ( test_igfd_ctrl_deselect_keeps_remaining_name );
    RUN_TEST ( test_igfd_double_click_enters_dir_only );
    RUN_TEST ( test_igfd_no_doubled_separator );
    RUN_TEST ( test_igfd_hash_names_clickable );
    RUN_TEST ( test_igfd_shift_without_anchor );
    RUN_TEST ( test_igfd_ctrl_a_files_only );
    RUN_TEST ( test_igfd_special_names_shown );
    RUN_TEST ( test_igfd_last_row_reachable );
    TEST_SUMMARY ();
}
