/**
 * @file help_keys.c
 * @brief Tabulka klávesových zkratek modálu Help > Keyboard Shortcuts - viz help_keys.h.
 *
 * Každá skupina uvádí, kde se její zkratky obsluhují; při změně obsluhy
 * se musí upravit i tabulka (a příručka docs/{cz,en}/gui-mzdisk.md).
 * Klávesy jsou msgid stejně jako akce (rozhodnutí R2 plánu
 * devdocs/mzdisk/14-napoveda/plan.md): překladatel akordy jako "Ctrl+O"
 * nechá beze změny, slova ("click", "Arrows") smí přeložit.
 */

#include <stddef.h>
#include <string.h>
#include "help_keys.h"
#include "i18n.h"


/** @brief Počet prvků statického pole. */
#define HELP_KEYS_COUNT( a ) ( (int) ( sizeof ( a ) / sizeof ( ( a )[0] ) ) )


/**
 * @brief Soubor a okna: process_shortcuts() v app_imgui.cpp (globální zkratky,
 *        neplatí v textovém poli ani pod modálem), Shift+klik v Open Recent
 *        (render_main_menu()) a v seznamu RECENT prázdného stavu (empty_recent_row()).
 */
static const st_MZDISK_HELP_KEY s_keys_file[] = {
    { N_ ( "Ctrl+N" ),       N_ ( "New window" ) },
    { N_ ( "Ctrl+Shift+N" ), N_ ( "Start another mzdisk process" ) },
    { N_ ( "Ctrl+O" ),       N_ ( "Open a disk" ) },
    { N_ ( "Ctrl+S" ),       N_ ( "Save the disk" ) },
    { N_ ( "Ctrl+Shift+S" ), N_ ( "Save the disk as a new file" ) },
    { N_ ( "Ctrl+W" ),       N_ ( "Close the disk (or the window, if it is not the main one)" ) },
    { N_ ( "Ctrl+Q" ),       N_ ( "Exit" ) },
    { N_ ( "Shift+click" ),  N_ ( "Open a recent disk in a new window" ) },
};

/**
 * @brief Panely: Ctrl+1 až Ctrl+7 v process_shortcuts() (app_imgui.cpp),
 *        pořadí podle s_nav_items v app_frame.c (mzdisk_frame_tab_for_digit()).
 *        Akce jsou jména panelů, stejné msgid jako v navigaci. Nad obrazem
 *        Quick Disku vrací mzdisk_frame_tab_for_digit_media() pro Ctrl+2
 *        a Ctrl+3 -1 (panel není) a Ctrl+4 je slot Track (R5 plánu Quick Disku).
 */
static const st_MZDISK_HELP_KEY s_keys_panels[] = {
    { N_ ( "Ctrl+1" ), N_ ( "Info" ) },
    { N_ ( "Ctrl+2" ), N_ ( "Geometry" ) },
    { N_ ( "Ctrl+3" ), N_ ( "Boot Sector" ) },
    { N_ ( "Ctrl+4" ), N_ ( "Block Map" ) },
    { N_ ( "Ctrl+5" ), N_ ( "Hexdump" ) },
    { N_ ( "Ctrl+6" ), N_ ( "Directory" ) },
    { N_ ( "Ctrl+7" ), N_ ( "Maintenance" ) },
    { N_ ( "Ctrl+2, Ctrl+3" ), N_ ( "Nothing on a Quick Disk image; there Ctrl+4 opens Track" ) },
};

/**
 * @brief Adresář: panel_dir_imgui_key() a panel_dir_imgui_row_click()
 *        v panels/panel_dir_imgui.cpp (sdílí je i adresář Quick Disku),
 *        dvojklik a pustění s Ctrl v řádcích adresáře
 *        panels/panel_{cpm,fsmz,mrs,qd}_imgui.cpp. Dvojklik v adresáři Quick
 *        Disku spustí Get (export MZF, qd_run_action() s PANEL_QD_ACT_GET);
 *        Ctrl+drop je přesun i se zdrojem nebo cílem Quick Disk (dnd_handle_drop());
 *        Alt+šipky v modálu Change order qd_order_keys() (panels/panel_qd_imgui.cpp).
 */
static const st_MZDISK_HELP_KEY s_keys_dir[] = {
    { N_ ( "Ctrl+click" ),   N_ ( "Add a file to the selection or remove it" ) },
    { N_ ( "Shift+click" ),  N_ ( "Select a range of files" ) },
    { N_ ( "Ctrl+A" ),       N_ ( "Select all visible files" ) },
    { N_ ( "Double click" ), N_ ( "Get the file (FSMZ: Get MZF, Quick Disk: Get as MZF)" ) },
    { N_ ( "Del" ),          N_ ( "Delete the selected files" ) },
    { N_ ( "F2" ),           N_ ( "Rename the file" ) },
    { N_ ( "Ctrl+drop" ),    N_ ( "Move files to another window (a plain drop copies)" ) },
    { N_ ( "Alt+Up, Alt+Down" ), N_ ( "Move the file in the Change order window (Quick Disk)" ) },
};

/**
 * @brief Hexdump: hex_keys_collect() v panels/hex_keys_imgui.cpp
 *        a panel_hexdump_handle_keys() v panels/panel_hexdump.c.
 */
static const st_MZDISK_HELP_KEY s_keys_hexdump[] = {
    { N_ ( "PgUp, PgDn" ),           N_ ( "Previous or next sector (block in Block mode)" ) },
    { N_ ( "Ctrl+PgUp, Ctrl+PgDn" ), N_ ( "Previous or next track (Track / Sector mode)" ) },
    { N_ ( "Arrows" ),               N_ ( "Move the cursor" ) },
    { N_ ( "Home, End" ),            N_ ( "Start or end of the row" ) },
    { N_ ( "Ctrl+Home, Ctrl+End" ),  N_ ( "Start or end of the data" ) },
    { N_ ( "Tab" ),                  N_ ( "Switch between the hex and ASCII column (edit mode)" ) },
    { N_ ( "Esc" ),                  N_ ( "Leave edit mode" ) },
    { N_ ( "Ctrl+Enter" ),           N_ ( "Write the changes (edit mode)" ) },
};

/** @brief Block Map: map_keys() v panels/panel_map_imgui.cpp (fokusovaný panel, bez aktivního prvku). */
static const st_MZDISK_HELP_KEY s_keys_map[] = {
    { N_ ( "Up, Down" ), N_ ( "Previous or next file" ) },
    { N_ ( "Enter" ),    N_ ( "Show in Directory" ) },
    { N_ ( "Esc" ),      N_ ( "Clear the selection" ) },
};

/** @brief Geometry: table_keys() v panels/panel_geometry_imgui.cpp (fokus v tabulce stop). */
static const st_MZDISK_HELP_KEY s_keys_geometry[] = {
    { N_ ( "Up, Down" ), N_ ( "Previous or next track" ) },
};

/** @brief Boot Sector: F2 v panel_boot_render() (panels/panel_boot_imgui.cpp), jen je-li Rename dostupné. */
static const st_MZDISK_HELP_KEY s_keys_boot[] = {
    { N_ ( "F2" ), N_ ( "Rename the bootstrap" ) },
};

/**
 * @brief Track (Quick Disk): track_keys() v panels/panel_qd_track_imgui.cpp
 *        (fokusovaný panel, bez aktivního prvku; šipky a PgUp/PgDn přes
 *        panel_qd_track_select_step(), Home/End první a poslední blok,
 *        Enter = View bytes), dvojklik řádku
 *        bloku v render_table() a Ctrl+kolečko a tažení nad pásem stopy
 *        v render_map() (tažení posouvá jen přiblížený pohled).
 */
static const st_MZDISK_HELP_KEY s_keys_qd_track[] = {
    { N_ ( "Up, Down" ),     N_ ( "Previous or next block" ) },
    { N_ ( "PgUp, PgDn" ),   N_ ( "Previous or next page" ) },
    { N_ ( "Home, End" ),    N_ ( "First or last block" ) },
    { N_ ( "Enter" ),        N_ ( "Show the bytes of the selected block in Hexdump" ) },
    { N_ ( "Double click" ), N_ ( "Show the bytes of the block in Hexdump (block table)" ) },
    { N_ ( "Esc" ),          N_ ( "Clear the selection" ) },
    { N_ ( "Ctrl+wheel" ),   N_ ( "Zoom the track map in or out around the mouse pointer" ) },
    { N_ ( "Drag" ),         N_ ( "Move the zoomed track map" ) },
};

/**
 * @brief Hexdump (Quick Disk): qhx_keys() v panels/panel_qd_hex_imgui.cpp
 *        (fokusovaný panel; Ctrl+F a F3 i s aktivním polem), logika
 *        panel_qd_hex_handle_keys(), Enter v poli Go to (qhx_toolbar(),
 *        panel_qd_hex_goto()) a Enter a Esc v poli hledání (qhx_find_row();
 *        Enter je totéž co F3 a vlastní položku nemá, Esc řádek zavře
 *        a sdílí položku s ukončením editace, protože se klávesa ve
 *        skupině neopakuje).
 */
static const st_MZDISK_HELP_KEY s_keys_qd_hex[] = {
    { N_ ( "Arrows" ),              N_ ( "Move the cursor" ) },
    { N_ ( "PgUp, PgDn" ),          N_ ( "Previous or next page" ) },
    { N_ ( "Home, End" ),           N_ ( "Start or end of the row" ) },
    { N_ ( "Ctrl+Home, Ctrl+End" ), N_ ( "Start or end of the image" ) },
    { N_ ( "Enter" ),               N_ ( "Go to the offset typed in the Go to field" ) },
    { N_ ( "Ctrl+F" ),              N_ ( "Find bytes or text" ) },
    { N_ ( "F3, Shift+F3" ),        N_ ( "Next or previous match" ) },
    { N_ ( "Tab" ),                 N_ ( "Switch between the hex and ASCII column (edit mode)" ) },
    { N_ ( "Esc" ),                 N_ ( "Close the search row (in the search field) or leave edit mode" ) },
    { N_ ( "Ctrl+Enter" ),          N_ ( "Save the edited copy to another file (edit mode)" ) },
};

/**
 * @brief Dialogy: Esc v modálech vrstvy dialogů (dialogs_imgui.cpp), Enter
 *        hlavního tlačítka patičky uikit (ui_dialog_footer_button()) a Enter
 *        jako Cancel u destruktivní akce (dlg_enter_cancels() v dialogs_imgui.cpp).
 */
static const st_MZDISK_HELP_KEY s_keys_dialogs[] = {
    { N_ ( "Enter" ), N_ ( "Main button of the dialog (Cancel when the action button is red)" ) },
    { N_ ( "Esc" ),   N_ ( "Close the dialog or cancel" ) },
};

/** @brief Nápověda: F1 v process_shortcuts() (app_imgui.cpp, app_open_manual()). */
static const st_MZDISK_HELP_KEY s_keys_help[] = {
    { N_ ( "F1" ), N_ ( "User manual" ) },
};

/** @brief Skupiny v pořadí zobrazení v modálu. */
static const st_MZDISK_HELP_KEY_GROUP s_groups[] = {
    { N_ ( "File and Windows" ),  s_keys_file,      HELP_KEYS_COUNT ( s_keys_file ) },
    { N_ ( "Panels" ),            s_keys_panels,    HELP_KEYS_COUNT ( s_keys_panels ) },
    { N_ ( "Directory" ),         s_keys_dir,       HELP_KEYS_COUNT ( s_keys_dir ) },
    { N_ ( "Hexdump" ),           s_keys_hexdump,   HELP_KEYS_COUNT ( s_keys_hexdump ) },
    { N_ ( "Block Map" ),         s_keys_map,       HELP_KEYS_COUNT ( s_keys_map ) },
    { N_ ( "Geometry" ),          s_keys_geometry,  HELP_KEYS_COUNT ( s_keys_geometry ) },
    { N_ ( "Boot Sector" ),       s_keys_boot,      HELP_KEYS_COUNT ( s_keys_boot ) },
    { N_ ( "Quick Disk Track" ),  s_keys_qd_track,  HELP_KEYS_COUNT ( s_keys_qd_track ) },
    { N_ ( "Quick Disk Hexdump" ), s_keys_qd_hex,   HELP_KEYS_COUNT ( s_keys_qd_hex ) },
    { N_ ( "Dialogs" ),           s_keys_dialogs,   HELP_KEYS_COUNT ( s_keys_dialogs ) },
    { N_ ( "Help" ),              s_keys_help,      HELP_KEYS_COUNT ( s_keys_help ) },
};


int mzdisk_help_key_groups ( const st_MZDISK_HELP_KEY_GROUP **out )
{
    if ( out ) *out = s_groups;
    return HELP_KEYS_COUNT ( s_groups );
}


/** @brief Znak Cmd (U+2318) v UTF-8. */
#define HELP_KEYS_CMD "\xE2\x8C\x98"


/**
 * @brief Připíše úsek do výstupu mzdisk_keys_mac(), jen celý (znaky UTF-8 se nedělí).
 * @param out      Výstup, nebo NULL.
 * @param out_size Velikost výstupu.
 * @param pos      Dosavadní délka celého výsledku (i za koncem bufferu).
 * @param written  Kolik bajtů je opravdu ve výstupu.
 * @param s        Úsek.
 * @param n        Délka úseku (jeden znak UTF-8 nebo celý token).
 */
static void keys_put ( char *out, size_t out_size, size_t *pos, size_t *written, const char *s, size_t n )
{
    if ( out && *written == *pos && *written + n < out_size ) {
        memcpy ( out + *written, s, n );
        *written += n;
    }
    *pos += n;
}


size_t mzdisk_keys_mac ( const char *in, char *out, size_t out_size )
{
    size_t pos = 0, written = 0;
    const char *p = in ? in : "";
    while ( *p ) {
        const int boundary = ( p == in ) || !( ( p[-1] >= 'A' && p[-1] <= 'Z' ) || ( p[-1] >= 'a' && p[-1] <= 'z' ) );
        if ( boundary && strncmp ( p, "Ctrl+", 5 ) == 0 ) {
            keys_put ( out, out_size, &pos, &written, HELP_KEYS_CMD "+", sizeof ( HELP_KEYS_CMD "+" ) - 1 );
            p += 5;
            continue;
        }
        /* celý znak UTF-8 (vedoucí bajt a pokračovací bajty 10xxxxxx) */
        size_t n = 1;
        while ( ( (unsigned char) p[n] & 0xC0 ) == 0x80 ) n++;
        keys_put ( out, out_size, &pos, &written, p, n );
        p += n;
    }
    if ( out && out_size > 0 ) out[written] = '\0';
    return pos;
}


const char *mzdisk_keys_text ( const char *text )
{
#ifdef __APPLE__
    static char bufs[8][256];
    static int next = 0;
    if ( !text ) return NULL;
    char *b = bufs[next];
    next = ( next + 1 ) % 8;
    mzdisk_keys_mac ( text, b, sizeof ( bufs[0] ) );
    return b;
#else
    return text;
#endif
}
