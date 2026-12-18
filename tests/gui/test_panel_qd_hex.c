/**
 * @file test_panel_qd_hex.c
 * @brief Testy modelu panelu Hexdump Quick Disku (panel_qd_hex.c): offsety, řádky, Go to, znaky, hledání, export a editace kopie.
 *
 * Dokumenty vznikají v paměti přes gui/fx_qd.h a mzdsk_qd_doc_from_buffer(),
 * soubory v dočasném adresáři (cesty i s diakritikou); stráž neuložené
 * editace se ověřuje nad skutečnou session. Žádná externí data.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_framework.h"
#include "fx_qd.h"

#include "app.h"
#include "disk_session.h"
#include "fs_utf8.h"
#include "panels/panel_qd_hex.h"


/**
 * @brief Popisek řádku sloupce offsetu.
 * @param d    Model.
 * @param line Řádek.
 * @return Statický buffer s popiskem.
 */
static const char *label ( const st_PANEL_QD_HEX_DATA *d, uint32_t line )
{
    static char buf[32];
    panel_qd_hex_line_label ( d, line, buf, sizeof ( buf ) );
    return buf;
}


/** @brief Výchozí jsou offsety souboru (přežijí načtení); QDF: offset stopy = offset souboru - 16, hlavička offset stopy nemá; MZQ: offsety shodné. */
static int test_qd_hex_offsets_qdf_mzq ( void )
{
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "QDF" );
    TEST_ASSERT ( panel_qd_hex_load ( &d, &doc ), "loaded" );
    TEST_ASSERT_EQ_UINT ( d.file_size, QD_QDF_FILE_SIZE );
    TEST_ASSERT_EQ_UINT ( d.header_size, QD_QDF_HEADER_SIZE );
    TEST_ASSERT_EQ_INT ( d.offsets, PANEL_QD_HEX_OFF_FILE );
    uint32_t t = 12345;
    TEST_ASSERT ( !panel_qd_hex_track_offset ( &d, 0, &t ), "header byte 0" );
    TEST_ASSERT ( !panel_qd_hex_track_offset ( &d, 15, &t ), "header byte 15" );
    TEST_ASSERT ( panel_qd_hex_track_offset ( &d, 16, &t ), "first track byte" );
    TEST_ASSERT_EQ_UINT ( t, 0 );
    TEST_ASSERT ( panel_qd_hex_track_offset ( &d, 100, &t ), "track byte" );
    TEST_ASSERT_EQ_UINT ( t, 84 );
    TEST_ASSERT ( !panel_qd_hex_track_offset ( &d, QD_QDF_FILE_SIZE, &t ), "outside" );

    /* sloupec offsetu: stopa ("-" u hlavičky) a soubor; 5 číslic pro 81 936 B */
    TEST_ASSERT_EQ_INT ( panel_qd_hex_offset_digits ( &d ), 5 );
    d.offsets = PANEL_QD_HEX_OFF_TRACK;
    TEST_ASSERT_EQ_STR ( label ( &d, 0 ), "-" );
    TEST_ASSERT_EQ_STR ( label ( &d, 1 ), "00000" );
    TEST_ASSERT_EQ_STR ( label ( &d, 2 ), "00010" );
    d.offsets = PANEL_QD_HEX_OFF_FILE;
    TEST_ASSERT_EQ_STR ( label ( &d, 0 ), "00000" );
    TEST_ASSERT_EQ_STR ( label ( &d, 1 ), "00010" );

    /* Go to: v režimu souboru přímo, v režimu stopy + 16 */
    uint32_t f = 0;
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &d, "32", &f ) );
    TEST_ASSERT_EQ_UINT ( f, 32 );
    d.offsets = PANEL_QD_HEX_OFF_TRACK;
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &d, "0x10", &f ) );
    TEST_ASSERT_EQ_UINT ( f, 32 );
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &d, " 1F2Eh ", &f ) );
    TEST_ASSERT_EQ_UINT ( f, 0x1F2E + 16 );
    TEST_ASSERT_EQ_STR ( panel_qd_hex_parse_goto ( &d, "", &f ), "Enter an offset." );
    TEST_ASSERT_EQ_STR ( panel_qd_hex_parse_goto ( &d, "12xy", &f ), "Not a valid offset." );
    TEST_ASSERT_EQ_STR ( panel_qd_hex_parse_goto ( &d, "81920", &f ), "The offset is outside the image." );
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &d, "81919", &f ) );
    TEST_ASSERT_EQ_UINT ( f, QD_QDF_FILE_SIZE - 1 );

    snprintf ( d.goto_buf, sizeof ( d.goto_buf ), "%s", "zz" );
    TEST_ASSERT ( !panel_qd_hex_goto ( &d ), "invalid goto" );
    TEST_ASSERT_NOT_NULL ( d.goto_error );
    snprintf ( d.goto_buf, sizeof ( d.goto_buf ), "%s", "100" );
    TEST_ASSERT ( panel_qd_hex_goto ( &d ), "goto" );
    TEST_ASSERT_NULL ( d.goto_error );
    TEST_ASSERT_EQ_UINT ( d.cursor, 116 );
    TEST_ASSERT ( d.scroll_to_cursor, "scroll requested" );
    mzdsk_qd_doc_free ( &doc );

    /* MZQ: offset stopy = offset souboru (session model při uvolnění média vynuluje) */
    panel_qd_hex_reset ( &d );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "MZQ" );
    TEST_ASSERT ( panel_qd_hex_load ( &d, &doc ), "loaded MZQ" );
    TEST_ASSERT_EQ_UINT ( d.header_size, 0 );
    TEST_ASSERT_EQ_UINT ( d.cursor, 0 );
    TEST_ASSERT ( panel_qd_hex_track_offset ( &d, 0, &t ), "MZQ byte 0" );
    TEST_ASSERT_EQ_UINT ( t, 0 );
    TEST_ASSERT ( panel_qd_hex_track_offset ( &d, 77, &t ), "MZQ byte 77" );
    TEST_ASSERT_EQ_UINT ( t, 77 );
    TEST_ASSERT_EQ_STR ( label ( &d, 0 ), d.file_size > 0x10000 ? "00000" : "0000" );
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &d, "0x10", &f ) );
    TEST_ASSERT_EQ_UINT ( f, 16 );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Poslední řádek je kratší než 16 B a za koncem obrazu žádný řádek není. */
static int test_qd_hex_last_line_short ( void )
{
    uint8_t buf[37];
    for ( size_t i = 0; i < sizeof ( buf ); i++ ) buf[i] = (uint8_t) i;
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_MZQ, buf, sizeof ( buf ) ), MZDSK_QD_OK );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    panel_qd_hex_load ( &d, &doc );
    TEST_ASSERT_EQ_UINT ( d.file_size, 37 );
    TEST_ASSERT_EQ_UINT ( panel_qd_hex_line_count ( &d ), 3 );
    TEST_ASSERT_EQ_UINT ( panel_qd_hex_line_bytes ( &d, 0 ), 16 );
    TEST_ASSERT_EQ_UINT ( panel_qd_hex_line_bytes ( &d, 2 ), 5 );
    TEST_ASSERT_EQ_UINT ( panel_qd_hex_line_bytes ( &d, 3 ), 0 );

    /* kurzor zůstane v obrazu */
    panel_qd_hex_set_cursor ( &d, 1000 );
    TEST_ASSERT_EQ_UINT ( d.cursor, 36 );
    panel_qd_hex_move ( &d, -100 );
    TEST_ASSERT_EQ_UINT ( d.cursor, 0 );
    panel_qd_hex_move ( &d, 16 );
    TEST_ASSERT_EQ_UINT ( d.cursor, 16 );
    mzdsk_qd_doc_free ( &doc );

    /* bez dokumentu: žádné řádky */
    panel_qd_hex_load ( &d, NULL );
    TEST_ASSERT ( !d.is_loaded, "no document" );
    TEST_ASSERT_EQ_UINT ( panel_qd_hex_line_count ( &d ), 0 );
    TEST_ASSERT_EQ_UINT ( d.cursor, 0 );
    return 0;
}


/**
 * @brief View bytes z Track (offsety stopy) a Show in Hexdump z Recover (offsety souboru): model se naplní, zvolí
 *        offsety volajícího a kurzor ukáže na bajt; revize kurzor zachová.
 */
static int test_qd_hex_reveal ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "QDF" );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    d.offsets = PANEL_QD_HEX_OFF_FILE;
    panel_qd_hex_reveal ( &d, &doc, 7998, PANEL_QD_HEX_OFF_TRACK );
    TEST_ASSERT ( d.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( d.offsets, PANEL_QD_HEX_OFF_TRACK );
    TEST_ASSERT_EQ_UINT ( d.cursor, 7998 );
    TEST_ASSERT ( d.scroll_to_cursor, "scroll" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "NEXT", 10, 1 ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_hex_load ( &d, &doc ), "new revision" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 7998 );
    TEST_ASSERT ( !panel_qd_hex_load ( &d, &doc ), "same revision" );

    /* Recover uvádí offsety souboru: adresní sloupec je musí ukazovat také */
    panel_qd_hex_reveal ( &d, &doc, 8000, PANEL_QD_HEX_OFF_FILE );
    TEST_ASSERT_EQ_INT ( d.offsets, PANEL_QD_HEX_OFF_FILE );
    TEST_ASSERT_EQ_UINT ( d.cursor, 8000 );
    char label[16];
    panel_qd_hex_line_label ( &d, 8000 / PANEL_QD_HEX_COLS, label, sizeof ( label ) );
    TEST_ASSERT ( strstr ( label, "1F40" ) != NULL, "address is the file offset" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Sloupec Sharp MZ ASCII: tisknutelný znak podle sady, jinak tečka. */
static int test_qd_hex_chars ( void )
{
    char c[8];
    TEST_ASSERT ( panel_qd_hex_char ( 0x41, false, c ), "A printable" );
    TEST_ASSERT_EQ_STR ( c, "A" );
    TEST_ASSERT ( !panel_qd_hex_char ( 0x00, false, c ), "00 not printable" );
    TEST_ASSERT_EQ_STR ( c, "." );
    TEST_ASSERT ( !panel_qd_hex_char ( 0x0D, true, c ), "0D not printable" );
    TEST_ASSERT_EQ_STR ( c, "." );
    TEST_ASSERT ( panel_qd_hex_char ( 0x31, true, c ), "1 printable JP" );
    TEST_ASSERT_EQ_STR ( c, "1" );
    return 0;
}


/** @brief Vzor hledání: hex s mezerou, předponou i dohromady, text v uvozovkách v obou sadách, důvody odmítnutí. */
static int test_qd_hex_parse_pattern ( void )
{
    uint8_t out[8];
    uint32_t n = 99;
    static const struct { const char *text; uint32_t n; uint8_t b[6]; } ok[] = {
        { "A5 16", 2, { 0xA5, 0x16 } },
        { "0xA5", 1, { 0xA5 } },
        { "A516", 2, { 0xA5, 0x16 } },
        { " a5,16h  0X00ff ", 4, { 0xA5, 0x16, 0x00, 0xFF } },
        { "\"HELLO\"", 5, { 'H', 'E', 'L', 'L', 'O' } },
        { "01\"A B\"0D", 5, { 0x01, 'A', ' ', 'B', 0x0D } },
    };
    for ( size_t i = 0; i < sizeof ( ok ) / sizeof ( ok[0] ); i++ ) {
        for ( int jp = 0; jp < 2; jp++ ) {
            TEST_ASSERT_NULL ( panel_qd_hex_parse_pattern ( ok[i].text, jp != 0, out, &n, sizeof ( out ) ) );
            TEST_ASSERT_EQ_UINT ( n, ok[i].n );
            TEST_ASSERT_EQ_INT ( memcmp ( out, ok[i].b, n ), 0 );
        }
    }
    /* malé písmeno má v Sharp MZ ASCII jiný kód než v ASCII a v evropské sadě jde zpátky na sebe */
    TEST_ASSERT_NULL ( panel_qd_hex_parse_pattern ( "\"a\"", false, out, &n, sizeof ( out ) ) );
    char c[8];
    TEST_ASSERT ( n == 1 && out[0] != 'a' && panel_qd_hex_char ( out[0], false, c ), "lower case" );
    TEST_ASSERT_EQ_STR ( c, "a" );

    static const char *const bad[] = { "", "  ", "\"\"", "A", "A5 1", "0x", "0xA", "G0", "HELLO", "\"HELLO", "\"\xF0\x9F\x98\x80\"",
                                       "001122334455667788" };
    for ( size_t i = 0; i < sizeof ( bad ) / sizeof ( bad[0] ); i++ ) {
        const char *why = panel_qd_hex_parse_pattern ( bad[i], false, out, &n, sizeof ( out ) );
        if ( !why ) printf ( "accepted: %s\n", bad[i] );
        TEST_ASSERT_NOT_NULL ( why );
        TEST_ASSERT_EQ_UINT ( n, 0 );
    }
    return 0;
}


/** @brief Dokument MZQ z bufferu 64 KiB nul se třemi výskyty vzoru 11 22 11 (100, 102 překrytý, 60000). */
static bool make_find_doc ( st_MZDSK_QD_DOC *doc )
{
    if ( !fx_qd_make_doc ( doc, false, 0 ) ) return false;
    /* jen bajty pro hledání, rozbor dokumentu test nepotřebuje */
    if ( doc->img.size < 65536 ) {
        uint8_t *p = realloc ( doc->img.data, 65536 );
        if ( !p ) return false;
        doc->img.data = p;
        doc->img.size = 65536;
    }
    memset ( doc->img.data, 0, doc->img.size );
    static const uint8_t five[5] = { 0x11, 0x22, 0x11, 0x22, 0x11 };
    memcpy ( doc->img.data + 100, five, 5 );
    memcpy ( doc->img.data + 60000, five, 3 );
    return true;
}


/** @brief Hledání vpřed i vzad: překryté výskyty, přetočení jednou, bez nálezu kurzor stojí, první nález i na kurzoru. */
static int test_qd_hex_find_wraps ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( make_find_doc ( &doc ), "doc" );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    (void) panel_qd_hex_load ( &d, &doc );
    static const uint8_t pat[3] = { 0x11, 0x22, 0x11 };

    /* nález na kurzoru, pak další a po konci obrazu přetočení na první */
    panel_qd_hex_set_cursor ( &d, 100 );
    static const uint32_t fwd[] = { 100, 102, 60000, 100 };
    for ( int i = 0; i < 4; i++ ) {
        TEST_ASSERT ( panel_qd_hex_find ( &d, &doc, pat, 3, false ), "found" );
        TEST_ASSERT_EQ_UINT ( d.cursor, fwd[i] );
        TEST_ASSERT_EQ_INT ( d.find_state, i == 3 ? PANEL_QD_HEX_FIND_WRAPPED : PANEL_QD_HEX_FIND_FOUND );
        TEST_ASSERT_EQ_UINT ( d.hit_len, 3 );
    }
    static const uint32_t back[] = { 60000, 102, 100 };
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT ( panel_qd_hex_find ( &d, &doc, pat, 3, true ), "found back" );
        TEST_ASSERT_EQ_UINT ( d.cursor, back[i] );
        TEST_ASSERT_EQ_INT ( d.find_state, i == 0 ? PANEL_QD_HEX_FIND_WRAPPED : PANEL_QD_HEX_FIND_FOUND );
    }
    /* jediný nález leží před kurzorem */
    memset ( doc.img.data + 60000, 0, 3 );
    memset ( doc.img.data + 102, 0, 3 );
    doc.img.data[102] = 0x11;
    panel_qd_hex_set_cursor ( &d, 5000 );
    TEST_ASSERT ( panel_qd_hex_find ( &d, &doc, pat, 3, false ), "before the cursor" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 100 );
    TEST_ASSERT_EQ_INT ( d.find_state, PANEL_QD_HEX_FIND_WRAPPED );
    TEST_ASSERT ( panel_qd_hex_find ( &d, &doc, pat, 3, false ), "the only hit again" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 100 );
    /* bez nálezu */
    static const uint8_t none[2] = { 0x33, 0x44 };
    panel_qd_hex_set_cursor ( &d, 777 );
    TEST_ASSERT ( !panel_qd_hex_find ( &d, &doc, none, 2, false ), "not found" );
    TEST_ASSERT ( !panel_qd_hex_find ( &d, &doc, none, 2, true ), "not found back" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 777 );
    TEST_ASSERT_EQ_INT ( d.find_state, PANEL_QD_HEX_FIND_NOT_FOUND );
    TEST_ASSERT_EQ_UINT ( d.hit_len, 0 );

    /* text z pole: prázdný otevře řádek, neplatný ukáže důvod, platný najde */
    TEST_ASSERT ( !panel_qd_hex_find_next ( &d, &doc, false, false ), "empty" );
    TEST_ASSERT ( d.find_open && d.find_focus && !d.find_error, "opened" );
    snprintf ( d.find_buf, sizeof ( d.find_buf ), "%s", "112" );
    TEST_ASSERT ( !panel_qd_hex_find_next ( &d, &doc, false, false ), "odd" );
    TEST_ASSERT_EQ_INT ( d.find_state, PANEL_QD_HEX_FIND_INVALID );
    TEST_ASSERT_NOT_NULL ( d.find_error );
    TEST_ASSERT_EQ_UINT ( d.cursor, 777 );
    snprintf ( d.find_buf, sizeof ( d.find_buf ), "%s", "11 22" );
    TEST_ASSERT ( panel_qd_hex_find_next ( &d, &doc, false, true ), "valid" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 100 );
    TEST_ASSERT_NULL ( d.find_error );
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Zvýraznění nálezu zmizí po přepsání kteréhokoli jeho bajtu; zápis mimo nález ani stejná hodnota ho nezruší.
 */
static int test_qd_hex_edit_clears_hit ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "doc" );
    /* jediný výskyt vzoru v jinak nulových bajtech */
    memset ( doc.img.data + 100, 0, 300 );
    static const uint8_t pat[3] = { 0x11, 0x22, 0x33 };
    memcpy ( doc.img.data + 200, pat, sizeof ( pat ) );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    (void) panel_qd_hex_load ( &d, &doc );
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &d, &doc ), "edit" );
    for ( uint32_t i = 0; i < 3; i++ ) {
        /* hledá se z místa za nálezem, stav je tedy Wrapped */
        panel_qd_hex_set_cursor ( &d, 300 );
        TEST_ASSERT ( panel_qd_hex_find ( &d, &doc, pat, 3, false ), "found" );
        TEST_ASSERT ( d.hit_off == 200 && d.hit_len == 3, "hit" );
        TEST_ASSERT_EQ_INT ( d.find_state, PANEL_QD_HEX_FIND_WRAPPED );

        TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 199, (uint8_t) ( 0x70 + i ) ), "byte before the hit" );
        TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 203, (uint8_t) ( 0x70 + i ) ), "byte after the hit" );
        TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 200 + i, pat[i] ), "same value" );
        TEST_ASSERT_EQ_UINT ( d.hit_len, 3 );

        TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 200 + i, 0x55 ), "byte of the hit" );
        TEST_ASSERT_EQ_UINT ( d.hit_len, 0 );
        TEST_ASSERT_EQ_INT ( d.find_state, PANEL_QD_HEX_FIND_NONE );
        /* přepsaný nález už hledání nenajde, vrácený ano */
        TEST_ASSERT ( !panel_qd_hex_find ( &d, &doc, pat, 3, false ), "gone" );
        TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 200 + i, pat[i] ), "restored" );
    }
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Zda soubor obsahuje přesně dané bajty. */
static bool file_is ( const char *path, const uint8_t *data, uint32_t len )
{
    uint32_t n = 0;
    uint8_t *f = fx_qd_read_file ( path, &n );
    const bool same = f && n == len && memcmp ( f, data, len ) == 0;
    free ( f );
    return same;
}


/** @brief Export rozsahu: přesné bajty i do cesty s diakritikou, přepis existujícího, odmítnutý rozsah a cíl nic nezapíšou; formulář. */
static int test_qd_hex_export_range_utf8_path ( void )
{
    char dir[512], path[600];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( dir, sizeof ( dir ), "qdhexexp" ) );
    snprintf ( path, sizeof ( path ), "%s/v\xc3\xbd\xc5\x99" "ez.bin", dir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "doc" );
    const uint32_t size = doc.img.size;

    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, 5, 300, MZDISK_TARGET_OK, path ), MZDSK_QD_OK );
    TEST_ASSERT ( file_is ( path, doc.img.data + 5, 300 ), "300 bytes" );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, size - 7, 7, MZDISK_TARGET_OK, path ), MZDSK_QD_OK );
    TEST_ASSERT ( file_is ( path, doc.img.data + size - 7, 7 ), "last bytes, replaced file" );
    /* prázdný rozsah, rozsah mimo obraz a přetečení součtu */
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, 0, 0, MZDISK_TARGET_OK, path ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, size - 7, 8, MZDISK_TARGET_OK, path ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, size, 1, MZDISK_TARGET_OK, path ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, 16, UINT32_MAX, MZDISK_TARGET_OK, path ), MZDSK_QD_ERR_INDEX );
    /* soubor otevřený v okně a nezapisovatelný cíl */
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, 0, 4, MZDISK_TARGET_OPEN_ELSEWHERE, path ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT ( file_is ( path, doc.img.data + size - 7, 7 ), "refused export keeps the file" );
    char missing[640];
    snprintf ( missing, sizeof ( missing ), "%s/missing/x.bin", dir );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_export_bytes ( doc.img.data, size, 0, 4, MZDISK_TARGET_OK, missing ), MZDSK_QD_ERR_IO );

    /* formulář: výchozí rozsah od kurzoru, offset stopy, důvody */
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    (void) panel_qd_hex_load ( &d, &doc );
    panel_qd_hex_set_cursor ( &d, size - 10 );
    panel_qd_hex_export_show ( &d );
    uint32_t from = 0, len = 0;
    TEST_ASSERT ( d.export_open, "form open" );
    TEST_ASSERT_NULL ( panel_qd_hex_export_check ( &d, &from, &len ) );
    TEST_ASSERT ( from == size - 10 && len == 10, "to the end of the image" );
    d.offsets = PANEL_QD_HEX_OFF_TRACK;
    panel_qd_hex_set_cursor ( &d, 3 );      /* hlavička QDF offset stopy nemá */
    panel_qd_hex_export_show ( &d );
    TEST_ASSERT_NULL ( panel_qd_hex_export_check ( &d, &from, &len ) );
    TEST_ASSERT ( from == 16 && len == 256, "start of the track" );
    snprintf ( d.export_from, sizeof ( d.export_from ), "%s", "10h" );
    snprintf ( d.export_len, sizeof ( d.export_len ), "%s", "0x20" );
    TEST_ASSERT_NULL ( panel_qd_hex_export_check ( &d, &from, &len ) );
    TEST_ASSERT ( from == 32 && len == 32, "track offset 10h" );
    static const char *const bad_len[] = { "", "0", "x", "99999999", "0xFFFFFFFFFF" };
    for ( int i = 0; i < 5; i++ ) {
        snprintf ( d.export_len, sizeof ( d.export_len ), "%s", bad_len[i] );
        TEST_ASSERT_NOT_NULL ( panel_qd_hex_export_check ( &d, &from, &len ) );
    }
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    (void) mzdisk_fs_remove ( path );
    return 0;
}


/** @brief Klávesy editace: hex po nibblech, Tab a znak převedený do Sharp MZ ASCII, Ctrl nic nepíše, Esc a Ctrl+Enter. */
static int test_qd_hex_edit_keys ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "doc" );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    (void) panel_qd_hex_load ( &d, &doc );
    st_HEXDUMP_KEYS k = { .nibble = 5 };
    TEST_ASSERT_EQ_INT ( panel_qd_hex_handle_keys ( &d, &k, 10, false ), PANEL_QD_HEX_KEY_NONE );    /* mimo editaci */
    const uint8_t before = doc.img.data[32];
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &d, &doc ) && !panel_qd_hex_edit_dirty ( &d ), "edit" );
    panel_qd_hex_set_cursor ( &d, 32 );
    k.nibble = 0xA;
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT_EQ_UINT ( d.cursor, 32 );
    TEST_ASSERT ( d.cursor_low_nibble, "low nibble next" );
    k.nibble = 0xB;
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT_EQ_UINT ( d.cursor, 33 );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_bytes ( &d, &doc )[32], 0xAB );
    TEST_ASSERT_EQ_INT ( doc.img.data[32], before );        /* dokument se nemění */
    TEST_ASSERT_EQ_UINT ( d.edit_changed, 1 );

    /* Ctrl+číslice je zkratka aplikace */
    k = ( st_HEXDUMP_KEYS ) { .nibble = 1, .ctrl = true };
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT_EQ_UINT ( d.edit_changed, 1 );
    /* sloupec znaků: Tab, převod malého písmene, znak mimo sadu */
    k = ( st_HEXDUMP_KEYS ) { .nibble = -1, .tab = true };
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT ( panel_qd_hex_wants_text_input ( &d ), "character column" );
    k = ( st_HEXDUMP_KEYS ) { .nibble = 10, .ch = 'a' };
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    char c[8];
    TEST_ASSERT ( panel_qd_hex_char ( d.edit_data[33], false, c ), "printable" );
    TEST_ASSERT_EQ_STR ( c, "a" );
    TEST_ASSERT_EQ_UINT ( d.cursor, 34 );

    /* návrat bajtů na původní hodnotu = beze změny */
    k = ( st_HEXDUMP_KEYS ) { .nibble = -1, .ctrl_enter = true, .ctrl = true };
    TEST_ASSERT_EQ_INT ( panel_qd_hex_handle_keys ( &d, &k, 10, false ), PANEL_QD_HEX_KEY_SAVE );
    (void) panel_qd_hex_edit_set_byte ( &d, 32, before );
    (void) panel_qd_hex_edit_set_byte ( &d, 33, doc.img.data[33] );
    TEST_ASSERT ( !panel_qd_hex_edit_dirty ( &d ), "clean again" );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_handle_keys ( &d, &k, 10, false ), PANEL_QD_HEX_KEY_NONE );
    TEST_ASSERT ( !panel_qd_hex_edit_set_byte ( &d, d.file_size, 1 ), "outside" );

    /* Esc: se změnou čeká na volbu, beze změny skončí hned */
    (void) panel_qd_hex_edit_set_byte ( &d, 40, (uint8_t) ~doc.img.data[40] );
    k = ( st_HEXDUMP_KEYS ) { .nibble = -1, .escape = true };
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT ( d.edit_mode && d.pending == PANEL_QD_HEX_PENDING_LEAVE, "waits" );
    k = ( st_HEXDUMP_KEYS ) { .nibble = 1 };
    TEST_ASSERT_EQ_INT ( panel_qd_hex_handle_keys ( &d, &k, 10, false ), PANEL_QD_HEX_KEY_NONE );    /* pod dotazem nic */
    panel_qd_hex_pending_cancel ( &d );
    (void) panel_qd_hex_edit_set_byte ( &d, 40, doc.img.data[40] );
    k = ( st_HEXDUMP_KEYS ) { .nibble = -1, .escape = true };
    (void) panel_qd_hex_handle_keys ( &d, &k, 10, false );
    TEST_ASSERT ( !d.edit_mode && !d.edit_data, "left" );
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Změna dokumentu během editace: snímek i změny zůstanou a kopie je označená za zastaralou; po konci platí nový dokument. */
static int test_qd_hex_edit_stale ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "doc" );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    (void) panel_qd_hex_load ( &d, &doc );
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &d, &doc ), "edit" );
    TEST_ASSERT ( !panel_qd_hex_edit_stale ( &d, &doc ), "fresh" );
    TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 7, 0x5A ), "set" );
    const uint32_t size = d.file_size;

    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "NEW", 3000, 9 ), MZDSK_QD_OK );
    TEST_ASSERT ( !panel_qd_hex_load ( &d, &doc ), "not reloaded while editing" );
    TEST_ASSERT ( panel_qd_hex_edit_stale ( &d, &doc ), "stale" );
    TEST_ASSERT ( panel_qd_hex_edit_dirty ( &d ) && d.file_size == size, "edit kept" );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_bytes ( &d, &doc )[7], 0x5A );

    panel_qd_hex_edit_discard ( &d );
    TEST_ASSERT ( !panel_qd_hex_edit_stale ( &d, &doc ), "over" );
    TEST_ASSERT ( panel_qd_hex_load ( &d, &doc ), "reloaded" );
    TEST_ASSERT ( panel_qd_hex_bytes ( &d, &doc ) == doc.img.data && d.file_size == doc.img.size, "document again" );
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Save copy: vlastní soubor okna (i jiným zápisem), cizí okno a přípona druhého formátu se odmítnou; jiný soubor uloží přesně snímek. */
static int test_qd_hex_edit_save_same_path ( void )
{
    char dir[512], path[600], other[600], out[600], bad_ext[600];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( dir, sizeof ( dir ), "qdhexsave" ) );
    snprintf ( path, sizeof ( path ), "%s/a.qdf", dir );
    snprintf ( other, sizeof ( other ), "%s/./a.qdf", dir );
    snprintf ( out, sizeof ( out ), "%s/a-\xc3\xbapravy.qdf", dir );
    snprintf ( bad_ext, sizeof ( bad_ext ), "%s/a.mzq", dir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, path ), "file" );
    st_PANEL_QD_HEX_DATA d = { 0 };
    panel_qd_hex_reset ( &d );
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &d, &doc ), "edit" );
    /* i rozbitá hlavička QDF se uloží tak, jak je */
    TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &d, 0, 'x' ) && panel_qd_hex_edit_set_byte ( &d, 5000, 0x5A ), "bytes" );
    uint8_t *want = malloc ( d.file_size );
    TEST_ASSERT_NOT_NULL ( want );
    memcpy ( want, d.edit_data, d.file_size );

    static st_PANEL_QD_MAINT_SAVED saved;
    char txt[512];
    en_PANEL_QD_HEX_PENDING rel = PANEL_QD_HEX_PENDING_EXIT;
    TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &d, MZDISK_TARGET_OK, path, path, &saved, &rel, NULL ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &d, MZDISK_TARGET_OK, other, path, &saved, &rel, NULL ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &d, MZDISK_TARGET_OPEN_ELSEWHERE, out, path, &saved, &rel, NULL ), MZDSK_QD_ERR_SAME_PATH );
    panel_qd_maint_saved_failure_text ( &saved, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "The file is open in another window." );
    TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &d, MZDISK_TARGET_OK, bad_ext, path, &saved, &rel, NULL ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( rel, PANEL_QD_HEX_PENDING_NONE );
    TEST_ASSERT ( panel_qd_hex_edit_dirty ( &d ), "edit kept" );
    TEST_ASSERT ( file_is ( path, doc.img.data, doc.img.size ), "image file untouched" );

    TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &d, MZDISK_TARGET_OK, out, path, &saved, &rel, NULL ), MZDSK_QD_OK );
    TEST_ASSERT ( file_is ( out, want, doc.img.size ), "edited bytes" );
    TEST_ASSERT ( !d.edit_mode, "edit over" );
    TEST_ASSERT ( file_is ( path, doc.img.data, doc.img.size ), "image file untouched" );

    panel_qd_maint_copy_file_name ( "C:\\x/hra.qdf", PANEL_QD_HEX_COPY_SUFFIX, ".qdf", txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "hra-edited.qdf" );
    panel_qd_maint_copy_file_name ( NULL, "", ".mzq", txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "copy.mzq" );
    free ( want );
    panel_qd_hex_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Začne editaci Hexdumpu session a změní jeden bajt. */
static bool guard_dirty ( st_MZDISK_SESSION *s )
{
    s->active_tab = MZDISK_TAB_HEXDUMP;
    return panel_qd_hex_edit_begin ( &s->qd_hex, s->qd )
           && panel_qd_hex_edit_set_byte ( &s->qd_hex, 100, (uint8_t) ~s->qd->img.data[100] );
}


/** @brief Stráž neuložené editace: každá akce čeká; Cancel nic, Discard uvolní, Save copy s chybou akci zruší a editaci nechá. */
static int test_qd_hex_edit_guard ( void )
{
    char dir[512], path[600], out[600], missing[640];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( dir, sizeof ( dir ), "qdhexguard" ) );
    snprintf ( path, sizeof ( path ), "%s/a.qdf", dir );
    snprintf ( out, sizeof ( out ), "%s/b.qdf", dir );
    snprintf ( missing, sizeof ( missing ), "%s/missing/b.qdf", dir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, path ), "file" );
    mzdsk_qd_doc_free ( &doc );
    static st_MZDISK_SESSION_MANAGER mgr;
    static st_PANEL_QD_MAINT_SAVED saved;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, path ), MZDSK_RES_OK );

    /* Open a New Disk jdou přes HEXDUMP_PENDING_OPEN; TAB přes mzdisk_session_request_tab() */
    static const struct { en_HEXDUMP_PENDING kind; en_PANEL_QD_HEX_PENDING want; } acts[5] = {
        { HEXDUMP_PENDING_NONE, PANEL_QD_HEX_PENDING_TAB },
        { HEXDUMP_PENDING_OPEN, PANEL_QD_HEX_PENDING_OPEN },
        { HEXDUMP_PENDING_RELOAD, PANEL_QD_HEX_PENDING_RELOAD },
        { HEXDUMP_PENDING_CLOSE, PANEL_QD_HEX_PENDING_CLOSE },
        { HEXDUMP_PENDING_EXIT, PANEL_QD_HEX_PENDING_EXIT },
    };
#define GUARD_ASK( a ) ( ( a ) == 0 ? !mzdisk_session_request_tab ( s, MZDISK_TAB_FS_DIR ) : mzdisk_session_hex_request ( s, acts[a].kind ) )
    for ( int a = 0; a < 5; a++ ) {
        int tab = -1;
        en_PANEL_QD_HEX_PENDING rel;
        /* bez editace i s editací beze změn akce projde */
        TEST_ASSERT ( !GUARD_ASK ( a ), "no edit" );
        s->active_tab = MZDISK_TAB_HEXDUMP;
        TEST_ASSERT ( panel_qd_hex_edit_begin ( &s->qd_hex, s->qd ), "edit" );
        TEST_ASSERT ( !GUARD_ASK ( a ) && !s->qd_hex.edit_mode, "unchanged edit ends" );

        /* Cancel: nic se neprovede, editace zůstane */
        TEST_ASSERT ( guard_dirty ( s ), "dirty" );
        TEST_ASSERT ( GUARD_ASK ( a ), "waits" );
        TEST_ASSERT_EQ_INT ( s->qd_hex.pending, acts[a].want );
        TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_HEXDUMP );
        TEST_ASSERT_EQ_INT ( mzdisk_session_hex_open_waits ( s ), a == 1 );
        panel_qd_hex_pending_cancel ( &s->qd_hex );
        TEST_ASSERT ( panel_qd_hex_edit_dirty ( &s->qd_hex ) && s->media == MZDISK_MEDIA_QD, "kept" );

        /* Save copy s chybou zápisu: akce zanikne, editace zůstane */
        TEST_ASSERT ( GUARD_ASK ( a ), "waits 2" );
        s->qd_hex.saving = true;
        TEST_ASSERT ( GUARD_ASK ( 4 ) && s->qd_hex.pending == (int) acts[a].want, "nothing replaces the action while saving" );
        TEST_ASSERT ( panel_qd_hex_save_copy ( &s->qd_hex, MZDISK_TARGET_OK, missing, s->filepath, &saved, &rel, &tab ) != MZDSK_QD_OK, "save fails" );
        TEST_ASSERT_EQ_INT ( rel, PANEL_QD_HEX_PENDING_NONE );
        TEST_ASSERT ( panel_qd_hex_edit_dirty ( &s->qd_hex ) && !s->qd_hex.saving && s->qd_hex.pending == PANEL_QD_HEX_PENDING_NONE, "kept 2" );

        /* Discard: akce se uvolní */
        TEST_ASSERT ( GUARD_ASK ( a ), "waits 3" );
        TEST_ASSERT_EQ_INT ( panel_qd_hex_pending_discard ( &s->qd_hex, &tab ), acts[a].want );
        TEST_ASSERT_EQ_INT ( tab, a == 0 ? MZDISK_TAB_FS_DIR : -1 );
        TEST_ASSERT ( !s->qd_hex.edit_mode && !GUARD_ASK ( a ), "released" );

        /* úspěšné Save copy: akce se uvolní, dokument session beze změny */
        TEST_ASSERT ( guard_dirty ( s ) && GUARD_ASK ( a ), "waits 4" );
        TEST_ASSERT_EQ_INT ( panel_qd_hex_save_copy ( &s->qd_hex, MZDISK_TARGET_OK, out, s->filepath, &saved, &rel, &tab ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( rel, acts[a].want );
        TEST_ASSERT ( !s->qd_hex.edit_mode && !s->is_dirty, "document unchanged" );
    }
    /* zavření a ukončení čekající akci nepřepíšou, novější Open ano */
    TEST_ASSERT ( guard_dirty ( s ) && GUARD_ASK ( 2 ) && GUARD_ASK ( 3 ), "reload, close" );
    TEST_ASSERT_EQ_INT ( s->qd_hex.pending, PANEL_QD_HEX_PENDING_RELOAD );
    TEST_ASSERT ( GUARD_ASK ( 1 ) && s->qd_hex.pending == PANEL_QD_HEX_PENDING_OPEN, "open" );
#undef GUARD_ASK
    /* Hexdump sám na Hexdump se neptá; zavření session editaci uvolní */
    panel_qd_hex_pending_cancel ( &s->qd_hex );
    TEST_ASSERT ( mzdisk_session_request_tab ( s, MZDISK_TAB_HEXDUMP ), "same panel" );
    TEST_ASSERT ( !mzdisk_session_hex_request ( NULL, HEXDUMP_PENDING_OPEN ) && !mzdisk_session_request_tab ( NULL, 0 ), "NULL" );
    mzdisk_session_close_all ( &mgr );
    return 0;
}


/** @brief Inspektor: práh společný s disketou a zároveň místo na celý rám řádků. */
static int test_qd_hex_inspector_shown ( void )
{
    TEST_ASSERT ( panel_qd_hex_inspector_shown ( 908.0f, 908.0f, 280.0f, 628.0f ), "both limits met exactly" );
    TEST_ASSERT ( !panel_qd_hex_inspector_shown ( 907.0f, 908.0f, 280.0f, 600.0f ), "below the shared threshold" );
    TEST_ASSERT ( !panel_qd_hex_inspector_shown ( 908.0f, 908.0f, 280.0f, 629.0f ), "the rows do not fit" );
    TEST_ASSERT ( panel_qd_hex_inspector_shown ( 909.0f, 908.0f, 280.0f, 629.0f ), "the rows fit" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_qd_hex_offsets_qdf_mzq );
    RUN_TEST ( test_qd_hex_last_line_short );
    RUN_TEST ( test_qd_hex_reveal );
    RUN_TEST ( test_qd_hex_chars );
    RUN_TEST ( test_qd_hex_parse_pattern );
    RUN_TEST ( test_qd_hex_find_wraps );
    RUN_TEST ( test_qd_hex_edit_clears_hit );
    RUN_TEST ( test_qd_hex_export_range_utf8_path );
    RUN_TEST ( test_qd_hex_edit_keys );
    RUN_TEST ( test_qd_hex_edit_stale );
    RUN_TEST ( test_qd_hex_edit_save_same_path );
    RUN_TEST ( test_qd_hex_edit_guard );
    RUN_TEST ( test_qd_hex_inspector_shown );
    TEST_SUMMARY ();
}
