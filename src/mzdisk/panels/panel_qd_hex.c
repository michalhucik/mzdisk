/**
 * @file panel_qd_hex.c
 * @brief Panel Hexdump pro Quick Disk: lineární model souboru obrazu, hledání, export rozsahu a editace kopie (čisté C).
 *
 * Pohled ukazuje celý soubor obrazu po PANEL_QD_HEX_COLS bajtech na řádek.
 * Offset stopy je offset souboru minus hlavička (QDF 16 B, MZQ 0); bajty
 * hlavičky QDF offset stopy nemají. Dokument se tu nikdy nemění: editace
 * přepisuje jen snímek bajtů v modelu a ukládá ho do jiného souboru, export
 * zapíše zvolený rozsah. Popis modelu je v panel_qd_hex.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panels/panel_qd_hex.h"
#include "panels/panel_qd_info.h"
#include "libs/qd/qd.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "i18n.h"


void panel_qd_hex_reset ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d ) return;
    free ( d->edit_data );
    free ( d->edit_orig );
    memset ( d, 0, sizeof ( *d ) );
    /* výchozí offset souboru od 0 (zadání: rozhodnutí z review výsledku 2026-12-15) */
    d->offsets = PANEL_QD_HEX_OFF_FILE;
}


bool panel_qd_hex_load ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return false;
    if ( !doc || !doc->img.data ) {
        if ( !d->is_loaded && d->file_size == 0 ) return false;
        const int offsets = d->offsets;
        panel_qd_hex_reset ( d );
        d->offsets = offsets;
        return true;
    }
    /* editace ukazuje snímek, i když se dokument mezitím změnil; model se dorovná po jejím konci */
    if ( d->edit_mode ) return false;
    if ( d->is_loaded && d->key_doc == (const void *) doc && d->key_data == doc->img.data
         && d->key_size == doc->img.size && d->revision == doc->revision ) {
        return false;
    }
    const bool same_doc = d->is_loaded && d->key_doc == (const void *) doc;
    d->is_loaded = true;
    d->key_doc = (const void *) doc;
    d->key_data = doc->img.data;
    d->key_size = doc->img.size;
    d->revision = doc->revision;
    d->format = doc->img.format;
    d->file_size = doc->img.size;
    d->header_size = 0;
    if ( doc->img.format == QD_FORMAT_QDF ) {
        d->header_size = ( d->file_size < QD_QDF_HEADER_SIZE ) ? d->file_size : QD_QDF_HEADER_SIZE;
    }
    d->hit_len = 0;
    if ( d->find_state != PANEL_QD_HEX_FIND_INVALID ) d->find_state = PANEL_QD_HEX_FIND_NONE;
    if ( !same_doc ) {
        d->cursor = 0;
        d->goto_error = NULL;
        d->goto_buf[0] = '\0';
    }
    if ( d->file_size == 0 ) d->cursor = 0;
    else if ( d->cursor >= d->file_size ) d->cursor = d->file_size - 1;
    return true;
}


uint32_t panel_qd_hex_line_count ( const st_PANEL_QD_HEX_DATA *d )
{
    if ( !d || !d->is_loaded ) return 0;
    return ( d->file_size + PANEL_QD_HEX_COLS - 1 ) / PANEL_QD_HEX_COLS;
}


uint32_t panel_qd_hex_line_bytes ( const st_PANEL_QD_HEX_DATA *d, uint32_t line )
{
    if ( line >= panel_qd_hex_line_count ( d ) ) return 0;
    const uint32_t start = line * PANEL_QD_HEX_COLS;
    const uint32_t rest = d->file_size - start;
    return rest < PANEL_QD_HEX_COLS ? rest : PANEL_QD_HEX_COLS;
}


bool panel_qd_hex_track_offset ( const st_PANEL_QD_HEX_DATA *d, uint32_t file_off, uint32_t *track_off )
{
    if ( !d || !d->is_loaded || file_off >= d->file_size || file_off < d->header_size ) return false;
    if ( track_off ) *track_off = file_off - d->header_size;
    return true;
}


int panel_qd_hex_offset_digits ( const st_PANEL_QD_HEX_DATA *d )
{
    const uint32_t max = ( d && d->file_size > 0 ) ? d->file_size - 1 : 0;
    int digits = 4;
    while ( digits < 8 && ( max >> ( 4 * digits ) ) != 0 ) digits++;
    return digits;
}


void panel_qd_hex_line_label ( const st_PANEL_QD_HEX_DATA *d, uint32_t line, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;
    const uint32_t file_off = line * PANEL_QD_HEX_COLS;
    uint32_t off = file_off;
    if ( d->offsets == PANEL_QD_HEX_OFF_TRACK ) {
        /* řádek pohledu začíná na offsetu souboru; s 16 B hlavičkou QDF začíná stopa přesně řádkem 1 */
        if ( file_off < d->header_size ) {
            snprintf ( buf, size, "-" );
            return;
        }
        off = file_off - d->header_size;
    }
    snprintf ( buf, size, "%0*X", panel_qd_hex_offset_digits ( d ), (unsigned) off );
}


/**
 * @brief Hodnota šestnáctkové číslice.
 * @param c Znak.
 * @return 0 až 15, nebo -1 pro jiný znak.
 */
static int hex_digit ( char c )
{
    if ( c >= '0' && c <= '9' ) return c - '0';
    if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
    if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
    return -1;
}


/**
 * @brief Rozebere celé nezáporné číslo: dekadicky, nebo šestnáctkově s "0x" či "h".
 * @param text Text (mezery kolem se ignorují).
 * @param v    Výstup; přes 32 bitů zůstane UINT32_MAX + 1.
 * @return 0 = OK, 1 = prázdný text, 2 = není číslo.
 */
static int parse_number ( const char *text, uint64_t *v )
{
    *v = 0;
    const char *s = text;
    while ( *s && isspace ( (unsigned char) *s ) ) s++;
    size_t len = strlen ( s );
    while ( len > 0 && isspace ( (unsigned char) s[len - 1] ) ) len--;
    if ( len == 0 ) return 1;

    int base = 10;
    if ( len > 2 && s[0] == '0' && ( s[1] == 'x' || s[1] == 'X' ) ) {
        base = 16;
        s += 2;
        len -= 2;
    } else if ( len > 1 && ( s[len - 1] == 'h' || s[len - 1] == 'H' ) ) {
        base = 16;
        len--;
    }
    for ( size_t i = 0; i < len; i++ ) {
        const int dg = ( base == 16 ) ? hex_digit ( s[i] ) : ( ( s[i] >= '0' && s[i] <= '9' ) ? s[i] - '0' : -1 );
        if ( dg < 0 ) return 2;
        *v = *v * (uint64_t) base + (uint64_t) dg;
        if ( *v > 0xFFFFFFFFull ) *v = 0x100000000ull;
    }
    return 0;
}


const char *panel_qd_hex_parse_goto ( const st_PANEL_QD_HEX_DATA *d, const char *text, uint32_t *file_off )
{
    if ( !d || !text || !file_off ) return N_ ( "Enter an offset." );
    uint64_t v = 0;
    const int r = parse_number ( text, &v );
    if ( r == 1 ) return N_ ( "Enter an offset." );
    if ( r == 2 ) return N_ ( "Not a valid offset." );
    if ( d->offsets == PANEL_QD_HEX_OFF_TRACK ) v += d->header_size;
    if ( v >= d->file_size ) return N_ ( "The offset is outside the image." );
    *file_off = (uint32_t) v;
    return NULL;
}


bool panel_qd_hex_goto ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d ) return false;
    uint32_t off = 0;
    d->goto_error = panel_qd_hex_parse_goto ( d, d->goto_buf, &off );
    if ( d->goto_error ) return false;
    panel_qd_hex_set_cursor ( d, off );
    return true;
}


void panel_qd_hex_set_cursor ( st_PANEL_QD_HEX_DATA *d, uint32_t file_off )
{
    if ( !d ) return;
    d->cursor_low_nibble = false;
    if ( d->file_size == 0 ) {
        d->cursor = 0;
        return;
    }
    d->cursor = ( file_off < d->file_size ) ? file_off : d->file_size - 1;
    d->scroll_to_cursor = true;
}


void panel_qd_hex_move ( st_PANEL_QD_HEX_DATA *d, int64_t delta )
{
    if ( !d || d->file_size == 0 ) return;
    int64_t c = (int64_t) d->cursor + delta;
    if ( c < 0 ) c = 0;
    if ( c >= (int64_t) d->file_size ) c = (int64_t) d->file_size - 1;
    panel_qd_hex_set_cursor ( d, (uint32_t) c );
}


void panel_qd_hex_reveal ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, uint32_t file_off,
                           en_PANEL_QD_HEX_OFFSETS offsets )
{
    if ( !d ) return;
    (void) panel_qd_hex_load ( d, doc );
    d->offsets = offsets;
    d->goto_error = NULL;
    panel_qd_hex_set_cursor ( d, file_off );
}


bool panel_qd_hex_char ( uint8_t b, bool jp, char *out )
{
    if ( !out ) return false;
    int converted = 0;
    int printable = 0;
    const char *u = jp ? sharpmz_jp_convert_to_UTF8 ( b, &converted, &printable )
                       : sharpmz_eu_convert_to_UTF8 ( b, &converted, &printable );
    if ( !u || !converted || !printable || strlen ( u ) >= 8 || u[0] == '\0' ) {
        snprintf ( out, 8, "." );
        return false;
    }
    snprintf ( out, 8, "%s", u );
    return true;
}


const uint8_t *panel_qd_hex_bytes ( const st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( d && d->edit_mode ) return d->edit_data;
    /* model ještě nedorovnaný na kratší dokument by četl za konec */
    return ( d && doc && doc->img.size >= d->file_size ) ? doc->img.data : NULL;
}


/* ------------------------------------------------------------------------
 * Klávesy
 * ------------------------------------------------------------------------ */


/**
 * @brief Bajt Sharp MZ ASCII prvního znaku UTF-8 řetězce.
 * @param ch Jeden znak UTF-8 ukončený nulou.
 * @param jp Japonská sada.
 * @return 20h až FFh; -1 = znak v sadě není (kódy pod 20h jsou řídicí, text je neobsahuje).
 */
static int sharp_code ( const char *ch, bool jp )
{
    const int code = sharpmz_from_utf8 ( ch, jp ? SHARPMZ_CHARSET_JP : SHARPMZ_CHARSET_EU );
    return code < 0x20 ? -1 : code;
}


en_PANEL_QD_HEX_KEY panel_qd_hex_handle_keys ( st_PANEL_QD_HEX_DATA *d, const st_HEXDUMP_KEYS *k, int page_rows, bool jp )
{
    if ( !d || !k || !d->is_loaded || d->file_size == 0 ) return PANEL_QD_HEX_KEY_NONE;
    if ( d->pending != PANEL_QD_HEX_PENDING_NONE || d->saving ) return PANEL_QD_HEX_KEY_NONE;

    const uint32_t before = d->cursor;
    const int64_t page = (int64_t) ( page_rows > 1 ? page_rows : 1 ) * PANEL_QD_HEX_COLS;
    if ( k->left ) panel_qd_hex_move ( d, -1 );
    if ( k->right ) panel_qd_hex_move ( d, 1 );
    if ( k->up ) panel_qd_hex_move ( d, -PANEL_QD_HEX_COLS );
    if ( k->down ) panel_qd_hex_move ( d, PANEL_QD_HEX_COLS );
    if ( k->page_up ) panel_qd_hex_move ( d, -page );
    if ( k->page_down ) panel_qd_hex_move ( d, page );
    const uint32_t row = d->cursor - d->cursor % PANEL_QD_HEX_COLS;
    if ( k->home ) panel_qd_hex_set_cursor ( d, k->ctrl ? 0 : row );
    if ( k->end ) panel_qd_hex_set_cursor ( d, k->ctrl ? d->file_size - 1 : row + PANEL_QD_HEX_COLS - 1 );
    const bool moved = d->cursor != before;
    if ( !d->edit_mode ) return moved ? PANEL_QD_HEX_KEY_HANDLED : PANEL_QD_HEX_KEY_NONE;

    if ( k->escape ) {
        if ( !panel_qd_hex_request ( d, PANEL_QD_HEX_PENDING_LEAVE, -1 ) ) panel_qd_hex_edit_discard ( d );
        return PANEL_QD_HEX_KEY_HANDLED;
    }
    if ( k->ctrl_enter ) return panel_qd_hex_edit_dirty ( d ) ? PANEL_QD_HEX_KEY_SAVE : PANEL_QD_HEX_KEY_NONE;
    if ( k->tab ) {
        d->cursor_in_ascii = !d->cursor_in_ascii;
        d->cursor_low_nibble = false;
        return PANEL_QD_HEX_KEY_HANDLED;
    }

    /* Ctrl bez Alt je zkratka aplikace; Alt a AltGr píšou jen znak ve sloupci znaků (jako Hexdump disket) */
    const en_HEXDUMP_KEY_INPUT mode = panel_hexdump_key_input_mode ( k->ctrl, k->alt );
    const uint32_t pos = d->cursor;
    if ( d->cursor_in_ascii && mode != HEXDUMP_KEY_INPUT_NONE && k->ch >= 0x20 && k->ch <= 0x7E ) {
        const char ch[2] = { (char) k->ch, '\0' };
        const int code = sharp_code ( ch, jp );
        if ( code < 0 ) {
            /* znak mimo sadu: nic nezapsat, render ukáže hlášku */
            d->bad_char = (char) k->ch;
            return PANEL_QD_HEX_KEY_HANDLED;
        }
        (void) panel_qd_hex_edit_set_byte ( d, pos, (uint8_t) code );
        panel_qd_hex_move ( d, 1 );
        return PANEL_QD_HEX_KEY_HANDLED;
    }
    if ( !d->cursor_in_ascii && mode == HEXDUMP_KEY_INPUT_KEYS && k->nibble >= 0 && k->nibble <= 15 ) {
        const uint8_t b = d->edit_data[pos];
        if ( d->cursor_low_nibble ) {
            (void) panel_qd_hex_edit_set_byte ( d, pos, (uint8_t) ( ( b & 0xF0 ) | k->nibble ) );
            panel_qd_hex_move ( d, 1 );     /* vrátí i horní nibble */
        } else {
            (void) panel_qd_hex_edit_set_byte ( d, pos, (uint8_t) ( ( k->nibble << 4 ) | ( b & 0x0F ) ) );
            d->cursor_low_nibble = true;
        }
        return PANEL_QD_HEX_KEY_HANDLED;
    }
    return moved ? PANEL_QD_HEX_KEY_HANDLED : PANEL_QD_HEX_KEY_NONE;
}


bool panel_qd_hex_inspector_shown ( float avail_w, float min_w, float insp_w, float frame_w )
{
    return avail_w >= min_w && avail_w - insp_w >= frame_w;
}


/* ------------------------------------------------------------------------
 * Hledání
 * ------------------------------------------------------------------------ */


/**
 * @brief Délka znaku UTF-8.
 * @param p Řetězec ukončený nulou.
 * @return 1 až 4; 0 = neplatná sekvence.
 */
static int utf8_len ( const char *p )
{
    const unsigned char c = (unsigned char) p[0];
    const int n = c < 0x80 ? 1 : ( c >= 0xC2 && c <= 0xDF ) ? 2 : ( c >= 0xE0 && c <= 0xEF ) ? 3
                  : ( c >= 0xF0 && c <= 0xF4 ) ? 4 : 0;
    for ( int i = 1; i < n; i++ ) {
        if ( ( (unsigned char) p[i] & 0xC0 ) != 0x80 ) return 0;
    }
    return n;
}


/**
 * @brief Zda znak odděluje části vzoru.
 * @param c Znak.
 * @return true pro mezeru, tabulátor a čárku.
 */
static bool pattern_sep ( char c )
{
    return c == ' ' || c == '\t' || c == ',';
}


const char *panel_qd_hex_parse_pattern ( const char *text, bool jp, uint8_t *out, uint32_t *n, uint32_t max )
{
    static const char *const too_long = N_ ( "The pattern is too long." );
    if ( n ) *n = 0;
    if ( !text || !out || !n ) return N_ ( "Enter hex bytes or \"text\"." );
    uint32_t len = 0;
    const char *p = text;
    while ( *p ) {
        if ( pattern_sep ( *p ) ) {
            p++;
            continue;
        }
        if ( *p == '"' ) {
            /* text v uvozovkách */
            for ( p++; *p != '"'; ) {
                if ( *p == '\0' ) return N_ ( "Close the text with a quotation mark." );
                const int cl = utf8_len ( p );
                char ch[5] = "";
                if ( cl > 0 ) memcpy ( ch, p, (size_t) cl );
                const int code = cl > 0 ? sharp_code ( ch, jp ) : -1;
                if ( code < 0 ) return N_ ( "The text has a character that is not in the Sharp MZ character set." );
                if ( len >= max ) return too_long;
                out[len++] = (uint8_t) code;
                p += cl;
            }
            p++;
            continue;
        }
        /* hex bajty do oddělovače nebo uvozovky */
        const char *e = p;
        while ( *e && !pattern_sep ( *e ) && *e != '"' ) e++;
        const char *next = e;
        if ( e - p > 2 && p[0] == '0' && ( p[1] == 'x' || p[1] == 'X' ) ) p += 2;
        else if ( e - p > 1 && ( e[-1] == 'h' || e[-1] == 'H' ) ) e--;
        for ( const char *q = p; q < e; q++ ) {
            if ( hex_digit ( *q ) < 0 ) return N_ ( "Not valid hex bytes. Put text in quotation marks." );
        }
        if ( ( e - p ) % 2 != 0 ) return N_ ( "Enter two hex digits for each byte." );
        for ( ; p < e; p += 2 ) {
            if ( len >= max ) return too_long;
            out[len++] = (uint8_t) ( ( hex_digit ( p[0] ) << 4 ) | hex_digit ( p[1] ) );
        }
        p = next;
    }
    if ( len == 0 ) return N_ ( "Enter hex bytes or \"text\"." );
    *n = len;
    return NULL;
}


/**
 * @brief Najde první (poslední) výskyt vzoru v rozsahu (Knuth-Morris-Pratt, lineárně).
 * @param data     Data.
 * @param lo       První bajt rozsahu.
 * @param hi       Bajt za rozsahem; celý výskyt leží v [lo, hi).
 * @param pat      Vzor.
 * @param n        Délka vzoru (1 až PANEL_QD_HEX_PATTERN_MAX).
 * @param backward true = poslední výskyt (hledá se odzadu obráceným vzorem).
 * @param pos      Výstup: offset výskytu.
 * @return true = nalezeno.
 */
static bool find_in ( const uint8_t *data, uint32_t lo, uint32_t hi, const uint8_t *pat, uint32_t n, bool backward, uint32_t *pos )
{
    if ( hi < lo || hi - lo < n ) return false;
    uint8_t q[PANEL_QD_HEX_PATTERN_MAX];        /* vzor ve směru hledání */
    uint32_t fail[PANEL_QD_HEX_PATTERN_MAX];    /* délka nejdelší předpony, která je i příponou q[0..i] */
    for ( uint32_t i = 0; i < n; i++ ) q[i] = backward ? pat[n - 1 - i] : pat[i];
    fail[0] = 0;
    for ( uint32_t i = 1, j = 0; i < n; i++ ) {
        while ( j > 0 && q[i] != q[j] ) j = fail[j - 1];
        if ( q[i] == q[j] ) j++;
        fail[i] = j;
    }
    uint32_t j = 0;
    for ( uint32_t i = 0; i < hi - lo; i++ ) {
        const uint8_t b = backward ? data[hi - 1 - i] : data[lo + i];
        while ( j > 0 && b != q[j] ) j = fail[j - 1];
        if ( b == q[j] ) j++;
        if ( j == n ) {
            *pos = backward ? hi - 1 - i : lo + i + 1 - n;
            return true;
        }
    }
    return false;
}


bool panel_qd_hex_find ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, const uint8_t *pat, uint32_t n, bool backward )
{
    const uint8_t *data = panel_qd_hex_bytes ( d, doc );
    if ( !d || !data || !pat || n == 0 || n > PANEL_QD_HEX_PATTERN_MAX ) return false;
    const uint32_t size = d->file_size;
    const bool on_hit = d->hit_len == n && d->cursor == d->hit_off;
    uint32_t pos = 0;
    bool found = false;
    bool wrapped = false;
    if ( !backward ) {
        /* výskyty od kurzoru (za posledním nálezem), pak od začátku až po tuto mez */
        const uint32_t start = d->cursor + ( on_hit ? 1u : 0u );
        found = find_in ( data, start, size, pat, n, false, &pos );
        if ( !found ) wrapped = found = find_in ( data, 0, size, pat, n, false, &pos );
    } else {
        /* výskyty začínající nejvýš na kurzoru (před posledním nálezem), pak od konce */
        uint64_t end = (uint64_t) d->cursor + n - ( on_hit ? 1u : 0u );
        if ( end > size ) end = size;
        found = find_in ( data, 0, (uint32_t) end, pat, n, true, &pos );
        if ( !found ) wrapped = found = find_in ( data, 0, size, pat, n, true, &pos );
    }
    if ( !found ) {
        d->hit_len = 0;
        d->find_state = PANEL_QD_HEX_FIND_NOT_FOUND;
        return false;
    }
    d->hit_off = pos;
    d->hit_len = n;
    d->find_state = wrapped ? PANEL_QD_HEX_FIND_WRAPPED : PANEL_QD_HEX_FIND_FOUND;
    panel_qd_hex_set_cursor ( d, pos );
    return true;
}


void panel_qd_hex_find_show ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d ) return;
    d->find_open = true;
    d->find_focus = true;
}


void panel_qd_hex_find_hide ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d ) return;
    d->find_open = false;
    d->find_focus = false;
    d->find_state = PANEL_QD_HEX_FIND_NONE;
    d->find_error = NULL;
}


bool panel_qd_hex_find_next ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, bool jp, bool backward )
{
    if ( !d ) return false;
    d->find_error = NULL;
    if ( d->find_buf[0] == '\0' ) {
        panel_qd_hex_find_show ( d );
        return false;
    }
    uint8_t pat[PANEL_QD_HEX_PATTERN_MAX];
    uint32_t n = 0;
    d->find_error = panel_qd_hex_parse_pattern ( d->find_buf, jp, pat, &n, sizeof ( pat ) );
    if ( d->find_error ) {
        d->find_state = PANEL_QD_HEX_FIND_INVALID;
        d->hit_len = 0;
        d->find_open = true;
        return false;
    }
    const bool found = panel_qd_hex_find ( d, doc, pat, n, backward );
    /* bez nálezu musí být vidět proč, i když řádek hledání je zavřený (F3) */
    if ( !found ) d->find_open = true;
    return found;
}


/* ------------------------------------------------------------------------
 * Editace kopie
 * ------------------------------------------------------------------------ */


bool panel_qd_hex_edit_begin ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return false;
    if ( d->edit_mode ) return true;
    (void) panel_qd_hex_load ( d, doc );
    if ( !doc || !doc->img.data || d->file_size == 0 ) return false;
    uint8_t *data = malloc ( d->file_size );
    uint8_t *orig = malloc ( d->file_size );
    if ( !data || !orig ) {
        free ( data );
        free ( orig );
        return false;
    }
    memcpy ( data, doc->img.data, d->file_size );
    memcpy ( orig, doc->img.data, d->file_size );
    d->edit_data = data;
    d->edit_orig = orig;
    d->edit_changed = 0;
    d->base_revision = doc->revision;
    d->edit_mode = true;
    d->cursor_low_nibble = false;
    d->bad_char = 0;
    return true;
}


bool panel_qd_hex_edit_set_byte ( st_PANEL_QD_HEX_DATA *d, uint32_t file_off, uint8_t value )
{
    if ( !d || !d->edit_mode || file_off >= d->file_size ) return false;
    const uint8_t orig = d->edit_orig[file_off];
    const bool was = d->edit_data[file_off] != orig;
    const bool is = value != orig;
    if ( is && !was ) d->edit_changed++;
    if ( !is && was ) d->edit_changed--;
    if ( d->edit_data[file_off] != value && file_off >= d->hit_off && file_off - d->hit_off < d->hit_len ) {
        /* přepsaný nález už vzoru neodpovídá: zvýraznění ani hláška hledání neplatí */
        d->hit_len = 0;
        d->find_state = PANEL_QD_HEX_FIND_NONE;
    }
    d->edit_data[file_off] = value;
    d->bad_char = 0;
    return true;
}


void panel_qd_hex_edit_discard ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d || !d->edit_mode ) return;
    free ( d->edit_data );
    free ( d->edit_orig );
    d->edit_data = NULL;
    d->edit_orig = NULL;
    d->edit_changed = 0;
    d->edit_mode = false;
    d->cursor_in_ascii = false;
    d->cursor_low_nibble = false;
    d->bad_char = 0;
    d->hit_len = 0;     /* nález mohl ležet v upravených bajtech */
    panel_qd_hex_pending_cancel ( d );
}


bool panel_qd_hex_edit_dirty ( const st_PANEL_QD_HEX_DATA *d )
{
    return d && d->edit_mode && d->edit_changed > 0;
}


bool panel_qd_hex_edit_stale ( const st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    return d && d->edit_mode && doc && doc->revision != d->base_revision;
}


bool panel_qd_hex_wants_text_input ( const st_PANEL_QD_HEX_DATA *d )
{
    return d && d->edit_mode && d->cursor_in_ascii;
}


bool panel_qd_hex_request ( st_PANEL_QD_HEX_DATA *d, en_PANEL_QD_HEX_PENDING kind, int tab )
{
    if ( !d || !d->edit_mode || kind == PANEL_QD_HEX_PENDING_NONE ) return false;
    if ( d->saving ) return true;
    if ( !panel_qd_hex_edit_dirty ( d ) ) {
        panel_qd_hex_edit_discard ( d );
        return false;
    }
    const bool keeps = kind == PANEL_QD_HEX_PENDING_CLOSE || kind == PANEL_QD_HEX_PENDING_EXIT;
    if ( keeps && d->pending != PANEL_QD_HEX_PENDING_NONE ) return true;
    d->pending = kind;
    d->pending_tab = ( kind == PANEL_QD_HEX_PENDING_TAB ) ? tab : -1;
    return true;
}


en_PANEL_QD_HEX_PENDING panel_qd_hex_pending_discard ( st_PANEL_QD_HEX_DATA *d, int *tab )
{
    if ( !d || d->pending == PANEL_QD_HEX_PENDING_NONE ) return PANEL_QD_HEX_PENDING_NONE;
    const en_PANEL_QD_HEX_PENDING kind = (en_PANEL_QD_HEX_PENDING) d->pending;
    if ( tab ) *tab = d->pending_tab;
    panel_qd_hex_edit_discard ( d );
    return kind;
}


void panel_qd_hex_pending_cancel ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d ) return;
    d->pending = PANEL_QD_HEX_PENDING_NONE;
    d->pending_tab = -1;
    d->saving = false;
}


en_MZDSK_QD_RES panel_qd_hex_save_copy ( st_PANEL_QD_HEX_DATA *d, en_MZDISK_TARGET target, const char *path,
                                         const char *doc_path, st_PANEL_QD_MAINT_SAVED *saved,
                                         en_PANEL_QD_HEX_PENDING *released, int *tab )
{
    *released = PANEL_QD_HEX_PENDING_NONE;
    st_QD_IMAGE img;
    memset ( &img, 0, sizeof ( img ) );
    if ( d && d->edit_mode ) {
        /* obraz přímo nad snímkem: qd_image_from_buffer() by odmítla upravenou hlavičku QDF */
        img.format = (en_QD_FORMAT) d->format;
        img.data = d->edit_data;
        img.size = d->file_size;
    }
    const en_MZDSK_QD_RES res = panel_qd_maint_write_copy ( &img, target, path, doc_path, saved );
    if ( !d ) return res;
    if ( res != MZDSK_QD_OK ) {
        panel_qd_hex_pending_cancel ( d );
        return res;
    }
    *released = (en_PANEL_QD_HEX_PENDING) d->pending;
    if ( tab ) *tab = d->pending_tab;
    panel_qd_hex_edit_discard ( d );
    return res;
}


/* ------------------------------------------------------------------------
 * Export rozsahu
 * ------------------------------------------------------------------------ */


en_MZDSK_QD_RES panel_qd_hex_export_bytes ( const uint8_t *data, uint32_t size, uint32_t from, uint32_t len,
                                            en_MZDISK_TARGET target, const char *path )
{
    if ( !data || len == 0 || from >= size || len > size - from ) return MZDSK_QD_ERR_INDEX;
    if ( target != MZDISK_TARGET_OK ) return MZDSK_QD_ERR_SAME_PATH;
    if ( !path || path[0] == '\0' ) return MZDSK_QD_ERR_IO;
    return mzdsk_qd_fs_write_replace ( path, data + from, len, NULL, 0 ) == 0 ? MZDSK_QD_OK : MZDSK_QD_ERR_IO;
}


void panel_qd_hex_export_show ( st_PANEL_QD_HEX_DATA *d )
{
    if ( !d || d->file_size == 0 ) return;
    /* bajt hlavičky QDF offset stopy nemá: nabídnout začátek stopy */
    uint32_t off = d->cursor;
    uint32_t shown = off;
    if ( d->offsets == PANEL_QD_HEX_OFF_TRACK && !panel_qd_hex_track_offset ( d, off, &shown ) ) {
        off = d->header_size;
        shown = 0;
    }
    uint32_t len = ( d->hit_len > 0 && d->hit_off == off ) ? d->hit_len : 256u;
    const uint32_t rest = off < d->file_size ? d->file_size - off : 0;
    if ( len > rest ) len = rest;
    panel_qd_offset_text ( shown, d->export_from, sizeof ( d->export_from ) );
    snprintf ( d->export_len, sizeof ( d->export_len ), "%u", (unsigned) len );
    d->export_open = true;
}


const char *panel_qd_hex_export_check ( const st_PANEL_QD_HEX_DATA *d, uint32_t *from, uint32_t *len )
{
    if ( !d ) return N_ ( "Enter an offset." );
    uint32_t off = 0;
    const char *why = panel_qd_hex_parse_goto ( d, d->export_from, &off );
    if ( why ) return why;
    uint64_t n = 0;
    const int r = parse_number ( d->export_len, &n );
    if ( r == 1 ) return N_ ( "Enter a length." );
    if ( r == 2 || n == 0 ) return N_ ( "Not a valid length." );
    if ( n > d->file_size - off ) return N_ ( "The range goes past the end of the image." );
    if ( from ) *from = off;
    if ( len ) *len = (uint32_t) n;
    return NULL;
}
