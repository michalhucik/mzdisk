/**
 * @file   mzdsk_qd.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model obrazu Quick Disku: rozpoznání, dokument, nálezy a pravidlo čistého obrazu.
 *
 * Popis rozhraní a pravidel je v mzdsk_qd.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "mzdsk_qd.h"
#include "mzdsk_qd_fs.h"
#include "../qd/qd_mzq.h"
#include "../qd/qd_qdf.h"


/* ------------------------------------------------------------------------
 * Texty
 * ------------------------------------------------------------------------ */


const char* mzdsk_qd_res_string ( en_MZDSK_QD_RES res ) {
    switch ( res ) {
        case MZDSK_QD_OK: return "OK";
        case MZDSK_QD_ERR_LIB: return "Quick Disk library error";
        case MZDSK_QD_ERR_IO: return "Cannot read or write the file";
        case MZDSK_QD_ERR_LIMIT: return "File is too large for a Quick Disk image";
        case MZDSK_QD_ERR_NOT_QD: return "Not a Quick Disk image";
        case MZDSK_QD_ERR_NOT_CLEAN: return "Image has findings, editing is not allowed";
        case MZDSK_QD_ERR_VERIFY: return "Verification of the result failed";
        case MZDSK_QD_ERR_INDEX: return "Index out of range";
        case MZDSK_QD_ERR_NAME: return "Invalid file name";
        case MZDSK_QD_ERR_EXISTS: return "A file with this name already exists";
        case MZDSK_QD_ERR_ENTRY_DAMAGED: return "File entry is damaged";
        case MZDSK_QD_ERR_NO_BLOCKS: return "Image contains no blocks";
        case MZDSK_QD_ERR_LOSS: return "Conversion would lose data";
        case MZDSK_QD_ERR_SAME_PATH: return "Source and target are the same file";
        case MZDSK_QD_ERR_FORMAT: return "Data are not a valid MZT file";
        case MZDSK_QD_ERR_UNSUPPORTED: return "Not available for this image format";
    };
    return "Unknown error";
}


const char* mzdsk_qd_finding_msgid ( en_MZDSK_QD_FINDING f ) {
    switch ( f ) {
        case MZDSK_QD_F_NO_COUNT: return "Track does not start with a block count";
        case MZDSK_QD_F_COUNT_ODD: return "Block count is odd (file without body)";
        case MZDSK_QD_F_COUNT_INVALID: return "Block count exceeds the maximum";
        case MZDSK_QD_F_TRUNCATED: return "Last block extends past the end of the track";
        case MZDSK_QD_F_MISSING_BLOCKS: return "Blocks are missing in the counted range";
        case MZDSK_QD_F_BAD_PAIRS: return "Blocks in the counted range are not header and body pairs";
        case MZDSK_QD_F_BAD_TAILS: return "Blocks in the counted range have a bad CRC";
        case MZDSK_QD_F_NONSTD_MARKERS: return "Blocks with a non-standard marker";
        case MZDSK_QD_F_PROTECTED: return "Protected blocks after the counted range";
        case MZDSK_QD_F_EXTRA_BAD_TAILS: return "Blocks with a bad CRC after the counted range";
        case MZDSK_QD_F_UNKNOWN_DATA: return "Unknown data outside blocks";
        case MZDSK_QD_F_SIZE_NONSTD: return "Non-standard image size or header";
        case MZDSK_QD_F_COUNT: break;
    };
    return "Unknown finding";
}


/* ------------------------------------------------------------------------
 * Rozpoznání
 * ------------------------------------------------------------------------ */


/**
 * @brief Zjistí, zda má cesta danou příponu (ASCII bez ohledu na velikost písmen).
 *
 * Přípona je text za poslední tečkou posledního úseku cesty (oddělovače
 * `/` a `\`).
 *
 * @param path Cesta; NULL = žádná přípona.
 * @param ext Přípona malými písmeny bez tečky ("mzq").
 * @return true = shoda.
 */
static bool mzdsk_qd_path_has_ext ( const char *path, const char *ext ) {
    if ( !path ) return false;
    const char *base = path;
    for ( const char *p = path; *p; p++ ) {
        if ( ( *p == '/' ) || ( *p == '\\' ) ) base = p + 1;
    };
    const char *dot = strrchr ( base, '.' );
    if ( !dot ) return false;
    const char *e = dot + 1;
    size_t i = 0;
    for ( ; e[i] && ext[i]; i++ ) {
        char c = e[i];
        if ( ( c >= 'A' ) && ( c <= 'Z' ) ) c = ( char ) ( c - 'A' + 'a' );
        if ( c != ext[i] ) return false;
    };
    return ( e[i] == '\0' ) && ( ext[i] == '\0' );
}


/**
 * @brief Zjistí, zda data začínají daným textem.
 * @param data Data.
 * @param size Délka dat.
 * @param text Text (bez koncové nuly v porovnání).
 * @return true = začínají.
 */
static bool mzdsk_qd_starts_with ( const uint8_t *data, uint32_t size, const char *text ) {
    size_t n = strlen ( text );
    return ( size >= n ) && ( 0 == memcmp ( data, text, n ) );
}


/**
 * @brief Zjistí, zda rozbor jako MZQ dokládá obraz MZQ: první blok je blok s počtem s koncem `CRC`.
 * @param data Data souboru.
 * @param size Délka.
 * @return true = důkaz nalezen; false i při chybě rozboru.
 */
static bool mzdsk_qd_mzq_evidence ( const uint8_t *data, uint32_t size ) {
    st_QD_LAYOUT lay;
    if ( QD_OK != qd_layout_scan ( data, size, QD_FORMAT_MZQ, &lay ) ) return false;
    bool ok = ( lay.n_blocks > 0 ) && ( lay.blocks[0].kind == QD_BLOCK_COUNT ) && ( lay.blocks[0].tail == QD_TAIL_TEXT );
    qd_layout_free ( &lay );
    return ok;
}


en_MZDSK_QD_PROBE mzdsk_qd_probe ( const uint8_t *data, uint32_t size, const char *path ) {
    bool ext_mzq = mzdsk_qd_path_has_ext ( path, "mzq" );
    bool ext_qd = ext_mzq || mzdsk_qd_path_has_ext ( path, "qdf" );
    en_MZDSK_QD_PROBE fallback = ext_qd ? MZDSK_QD_PROBE_UNKNOWN : MZDSK_QD_PROBE_NONE;

    if ( !data || ( size == 0 ) ) return fallback;

    if ( mzdsk_qd_starts_with ( data, size, "MV - CPC" ) || mzdsk_qd_starts_with ( data, size, "EXTENDED CPC DSK" ) ) {
        return MZDSK_QD_PROBE_NONE;
    };

    if ( mzdsk_qd_starts_with ( data, size, QD_QDF_SIGNATURE ) ) {
        return ( size < QD_QDF_HEADER_SIZE ) ? MZDSK_QD_PROBE_UNKNOWN : MZDSK_QD_PROBE_QDF;
    };

    if ( mzdsk_qd_mzq_evidence ( data, size ) ) return MZDSK_QD_PROBE_MZQ;

    if ( ext_mzq ) {
        uint32_t i = 0;
        while ( ( i < size ) && ( data[i] == 0x00 ) ) i++;
        if ( i == size ) return MZDSK_QD_PROBE_MZQ;
    };

    return fallback;
}


/* ------------------------------------------------------------------------
 * Nálezy
 * ------------------------------------------------------------------------ */


bool mzdsk_qd_findings_clean ( const st_MZDSK_QD_FINDINGS *f ) {
    if ( !f ) return false;
    for ( int i = 0; i < MZDSK_QD_F_COUNT; i++ ) {
        if ( f->n[i] ) return false;
    };
    return true;
}


/**
 * @brief Vrátí kanonický konec bloku vzoru po formátování pro formát stopy (pravidla R-C a R-D).
 *
 * MZQ: text `CRC`. QDF: MZDSK_QD_PATTERN_QDF_CRC nižším bajtem napřed.
 *
 * @param format Formát stopy.
 * @param tail Výstup: nejméně 3 B.
 * @return Délka konce; 0 pro jiný formát (pravidla R-C a R-D se pak neuplatní).
 */
static uint32_t mzdsk_qd_pattern_tail ( en_QD_FORMAT format, uint8_t *tail ) {
    if ( format == QD_FORMAT_MZQ ) {
        memcpy ( tail, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE );
        return QD_MZQ_TAIL_SIZE;
    };
    if ( format == QD_FORMAT_QDF ) {
        tail[0] = ( uint8_t ) ( MZDSK_QD_PATTERN_QDF_CRC & 0xFF );
        tail[1] = ( uint8_t ) ( MZDSK_QD_PATTERN_QDF_CRC >> 8 );
        return QD_QDF_TAIL_SIZE;
    };
    return 0;
}


/**
 * @brief Zapíše třídu bajtu do pole tříd (když existuje).
 * @param cls Pole tříd stopy, nebo NULL.
 * @param k Offset bajtu ve stopě.
 * @param c Třída (en_MZDSK_QD_OUTSIDE).
 */
static void mzdsk_qd_cls_set ( uint8_t *cls, uint32_t k, en_MZDSK_QD_OUTSIDE c ) {
    if ( cls ) cls[k] = ( uint8_t ) c;
}


/**
 * @brief Pravidlo R-K (1): zbytek starého bloku počtu na začátku úseku za novým blokem počtu (jen QDF).
 *
 * Nový blok počtu zapsaný dřív na stopě (ROM MZ-800 dává synchronizaci od
 * 4807, `mzdsk-qd create` od QD_GAP_FIRST = 4826) přepíše začátek starého
 * bloku počtu; za koncem nového bloku a jeho řadou 16h pak zůstane konec
 * starého: značka A5h, bajt počtu, CRC-16 a řada 16h. Zbytek se uzná, jen
 * když:
 *
 * - formát stopy je QDF, úsek začíná hned za blokem druhu QD_BLOCK_COUNT
 *   a ten má za koncem aspoň jeden bajt 16h (`post_sync >= 1`);
 * - na prvním bajtu úseku je celá struktura značka, počet a CRC (4 bajty)
 *   a uložené CRC (nižší bajt napřed) se rovná qd_crc16() nad značkou
 *   a počtem, stejně jako u bloků knihovny `qd`;
 * - za CRC následuje bajt 16h, nebo úsek končí.
 *
 * Neúplný zbytek (značku už přepsal nový blok, nebo úsek končí dřív, než je
 * CRC celé) se neuznává: CRC nejde ověřit, takže jeho 1 až 3 bajty zůstanou
 * neznámé a obraz s ním není čistý. Cena: falešný nález u takového obrazu
 * (v datech emulátoru ani atlasu nepozorováno), místo rizika, že se jako
 * známé uznají neověřené bajty.
 *
 * @param t Stopa.
 * @param a Začátek úseku.
 * @param b Konec úseku (první bajt za ním).
 * @param prev Blok před úsekem, nebo NULL.
 * @param format Formát stopy.
 * @return Počet bajtů zbytku (4), nebo 0, když zbytek není.
 */
static uint32_t mzdsk_qd_count_remnant ( const uint8_t *t, uint32_t a, uint32_t b, const st_QD_BLOCK *prev,
                                         en_QD_FORMAT format ) {
    if ( format != QD_FORMAT_QDF || !prev || prev->kind != QD_BLOCK_COUNT || prev->post_sync < 1 ) return 0;
    if ( b - a < 4 || t[a] != QD_MARKER ) return 0;
    uint16_t crc = qd_crc16 ( t + a, 2 );
    uint16_t stored = ( uint16_t ) ( t[a + 2] | ( t[a + 3] << 8 ) );
    if ( crc != stored ) return 0;
    if ( a + 4 < b && t[a + 4] != QD_SYNC ) return 0;
    return 4;
}


/**
 * @brief Pravidlo R-L: řada 0FFh od @p k až do konce souboru MZQ.
 *
 * Volá se jen na místě, kde začíná úsek za rozpoznaným blokem, nebo hned za
 * rozpoznaným kanonickým koncem vzoru (R-C, R-D). Řada musí sahat až na konec
 * stopy (u MZQ konec souboru) a úsek musí být poslední.
 *
 * @param t Stopa.
 * @param k Začátek řady.
 * @param b Konec úseku.
 * @param size Délka stopy.
 * @param format Formát stopy.
 * @return true = bajty k..b-1 jsou všechny 0FFh, b == size, formát MZQ a k < b.
 */
static bool mzdsk_qd_mzq_ff_tail ( const uint8_t *t, uint32_t k, uint32_t b, uint32_t size, en_QD_FORMAT format ) {
    if ( format != QD_FORMAT_MZQ || b != size || k >= b ) return false;
    for ( uint32_t i = k; i < b; i++ ) {
        if ( t[i] != 0xFF ) return false;
    };
    return true;
}


/**
 * @brief Roztřídí bajty jednoho úseku mimo bloky (pravidla R3, R-C, R-D, R-K a R-L).
 *
 * R-D: na začátku úseku za rozpoznaným blokem je známá i koncová část
 * kanonického konce vzoru (MZQ `RC` nebo `C`, QDF `C4`): nový blok přepsal
 * začátek konce starého bloku vzoru. Jinde je taková část neznámá.
 * R-K (1) viz mzdsk_qd_count_remnant(), R-K (2): osamělý 55h nebo 0AAh,
 * jehož sousedé (ve stejném úseku) jsou 00h nebo 16h, případně hranice
 * úseku. R-L viz mzdsk_qd_mzq_ff_tail().
 *
 * @param t Stopa.
 * @param a Začátek úseku.
 * @param b Konec úseku (první bajt za ním), `a <= b <= size`.
 * @param size Délka stopy.
 * @param prev Blok před úsekem (úsek začíná na jeho `end + post_sync`), NULL u úseku před prvním blokem.
 * @param format Formát stopy.
 * @param tail Kanonický konec bloku vzoru.
 * @param tail_len Délka konce (0 = pravidla R-C a R-D se neuplatní).
 * @param first Průběžný první neznámý bajt (UINT32_MAX = zatím žádný); aktualizuje se.
 * @param cls Pole tříd stopy (smí být NULL), indexované offsetem stopy: bajt úseku,
 *        který není 00h ani 16h, dostane třídu en_MZDSK_QD_OUTSIDE; ostatní bajty se
 *        nemění (nuluje je volající).
 * @return Počet neznámých bajtů v úseku.
 */
static uint32_t mzdsk_qd_unknown_in_gap ( const uint8_t *t, uint32_t a, uint32_t b, uint32_t size,
                                          const st_QD_BLOCK *prev, en_QD_FORMAT format,
                                          const uint8_t *tail, uint32_t tail_len, uint32_t *first,
                                          uint8_t *cls ) {
    const bool after_block = ( prev != NULL );
    uint32_t n = 0;
    uint32_t k = a;
    /* místo, odkud smí začít řada 0FFh podle R-L (začátek úseku za blokem, konec vzoru) */
    uint32_t ff_from = after_block ? a : UINT32_MAX;

    /* R-K (1): zbytek starého bloku počtu za novým blokem počtu */
    uint32_t rem = mzdsk_qd_count_remnant ( t, a, b, prev, format );
    if ( rem ) {
        for ( uint32_t i = a; i < a + rem; i++ ) mzdsk_qd_cls_set ( cls, i, MZDSK_QD_OUTSIDE_REMNANT );
        k = a + rem;
        ff_from = UINT32_MAX;
    };

    /*
     * R-C a R-D na začátku úseku za blokem: celý konec vzoru, nebo jeho koncová
     * část, jejíž začátek přepsal blok před úsekem. Nejdelší shoda napřed, jinak
     * by z celého `CRC` vzalo jen koncové `C`.
     */
    if ( !rem && after_block && tail_len ) {
        for ( uint32_t s = tail_len; s >= 1; s-- ) {
            if ( ( b - a >= s ) && ( 0 == memcmp ( t + a, tail + ( tail_len - s ), s ) ) ) {
                for ( uint32_t i = a; i < a + s; i++ ) mzdsk_qd_cls_set ( cls, i, MZDSK_QD_OUTSIDE_PATTERN );
                k = a + s;
                ff_from = k;
                break;
            };
        };
    };

    while ( k < b ) {
        /* R-L: řada 0FFh do konce souboru MZQ za blokem nebo za kanonickým koncem vzoru */
        if ( k == ff_from && mzdsk_qd_mzq_ff_tail ( t, k, b, size, format ) ) {
            for ( uint32_t i = k; i < b; i++ ) mzdsk_qd_cls_set ( cls, i, MZDSK_QD_OUTSIDE_REMNANT );
            break;
        };

        /* R-C: kanonický konec vzoru hned za 55h (konec řady) nebo na začátku úseku za blokem */
        if ( tail_len && ( b - k >= tail_len ) && ( 0 == memcmp ( t + k, tail, tail_len ) ) ) {
            bool after_run = ( k > a ) && ( t[k - 1] == QD_FORMAT_PATTERN_FIRST );
            bool at_block_end = ( k == a ) && after_block;
            if ( after_run || at_block_end ) {
                for ( uint32_t i = k; i < k + tail_len; i++ ) mzdsk_qd_cls_set ( cls, i, MZDSK_QD_OUTSIDE_PATTERN );
                k += tail_len;
                ff_from = k;
                continue;
            };
        };

        uint8_t c = t[k];
        bool known = ( c == 0x00 ) || ( c == QD_SYNC );
        if ( !known && ( ( c == 0x55 ) || ( c == 0xAA ) ) ) {
            uint8_t comp = ( uint8_t ) ~c;
            known = ( ( k > a ) && ( t[k - 1] == comp ) ) || ( ( k + 1 < b ) && ( t[k + 1] == comp ) );
            /* R-C: řada vzoru délky 1, osamělý 55h hned před kanonickým koncem */
            if ( !known && ( c == QD_FORMAT_PATTERN_FIRST ) && tail_len && ( b - ( k + 1 ) >= tail_len )
                 && ( 0 == memcmp ( t + k + 1, tail, tail_len ) ) ) {
                known = true;
            };
            /* R-K (2): osamělý bajt vzoru mezi 00h nebo 16h, nebo na hranici úseku */
            if ( !known ) {
                bool left = ( k == a ) || ( t[k - 1] == 0x00 ) || ( t[k - 1] == QD_SYNC );
                bool right = ( k + 1 == b ) || ( t[k + 1] == 0x00 ) || ( t[k + 1] == QD_SYNC );
                known = left && right;
            };
            if ( known ) mzdsk_qd_cls_set ( cls, k, MZDSK_QD_OUTSIDE_PATTERN );
        };
        if ( !known ) {
            if ( *first == UINT32_MAX ) *first = k;
            mzdsk_qd_cls_set ( cls, k, MZDSK_QD_OUTSIDE_UNKNOWN );
            n++;
        };
        k++;
    };
    return n;
}


/**
 * @brief Jediná implementace pravidel R3, R-C, R-D, R-K a R-L přes celou stopu (úseky mimo bloky).
 *
 * Úsek před blokem i je od `end + post_sync` předchozího bloku (u prvního 0)
 * do `sync_offset` bloku i, za posledním blokem do konce stopy; úseky se
 * oříznou na @p size.
 *
 * @param track Stopa.
 * @param size Délka stopy.
 * @param layout Rozbor stopy.
 * @param first Výstup (smí být NULL): první neznámý bajt, nebo UINT32_MAX.
 * @param cls Výstup (smí být NULL): nejméně @p size bajtů; celý se nastaví na
 *        MZDSK_QD_OUTSIDE_NONE a bajty mimo bloky, které nejsou 00h ani 16h,
 *        na svou třídu en_MZDSK_QD_OUTSIDE.
 * @return Počet neznámých bajtů; 0 při NULL @p track nebo @p layout (pak se @p cls nemění).
 */
static uint32_t mzdsk_qd_unknown_scan ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                        uint32_t *first, uint8_t *cls ) {
    uint32_t first_local = UINT32_MAX;
    if ( first ) *first = UINT32_MAX;
    if ( !track || !layout ) return 0;
    if ( cls && size ) memset ( cls, MZDSK_QD_OUTSIDE_NONE, size );

    uint8_t tail[QD_MZQ_TAIL_SIZE];
    uint32_t tail_len = mzdsk_qd_pattern_tail ( layout->format, tail );

    uint32_t n = 0;
    for ( uint32_t i = 0; i <= layout->n_blocks; i++ ) {
        uint32_t a = 0;
        const st_QD_BLOCK *prev = NULL;
        if ( i > 0 ) {
            prev = &layout->blocks[i - 1];
            a = prev->end + prev->post_sync;
        };
        uint32_t b = ( i < layout->n_blocks ) ? layout->blocks[i].sync_offset : size;
        if ( b > size ) b = size;
        if ( a > b ) continue;
        n += mzdsk_qd_unknown_in_gap ( track, a, b, size, prev, layout->format, tail, tail_len, &first_local, cls );
    };
    if ( first ) *first = first_local;
    return n;
}


uint32_t mzdsk_qd_unknown_bytes ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                  uint32_t *first ) {
    return mzdsk_qd_unknown_scan ( track, size, layout, first, NULL );
}


uint32_t mzdsk_qd_unknown_mask ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                 uint8_t *mask ) {
    uint32_t n = mzdsk_qd_unknown_scan ( track, size, layout, NULL, mask );
    if ( mask && track && layout ) {
        for ( uint32_t k = 0; k < size; k++ ) mask[k] = ( mask[k] == MZDSK_QD_OUTSIDE_UNKNOWN ) ? 1 : 0;
    };
    return n;
}


uint32_t mzdsk_qd_outside_classes ( const uint8_t *track, uint32_t size, const st_QD_LAYOUT *layout,
                                    uint8_t *classes ) {
    return mzdsk_qd_unknown_scan ( track, size, layout, NULL, classes );
}


/**
 * @brief Doplní nálezy z rozboru stopy a jeho kontroly.
 *
 * Chráněné bloky počítá stejným pravidlem jako qd_dir (`qd_dir_protected()`
 * v `qd_dir.c`): blok za rozsahem počtu s platným koncem, který není vzor.
 *
 * @param f Nálezy (doplní se).
 * @param track Stopa.
 * @param tsize Délka stopy.
 * @param lay Rozbor.
 * @param chk Kontrola rozboru (qd_layout_check()).
 * @param n_protected Počet chráněných bloků; UINT32_MAX = spočítat z rozboru.
 */
static void mzdsk_qd_findings_from_layout ( st_MZDSK_QD_FINDINGS *f, const uint8_t *track, uint32_t tsize,
                                            const st_QD_LAYOUT *lay, const st_QD_CHECK *chk, uint32_t n_protected ) {
    f->n[MZDSK_QD_F_NO_COUNT] = chk->has_count ? 0 : 1;
    f->n[MZDSK_QD_F_COUNT_ODD] = chk->count_odd ? 1 : 0;
    f->n[MZDSK_QD_F_COUNT_INVALID] = ( chk->has_count && ( chk->count > QD_COUNT_MAX ) ) ? 1 : 0;
    f->n[MZDSK_QD_F_TRUNCATED] = chk->truncated ? 1 : 0;
    f->n[MZDSK_QD_F_MISSING_BLOCKS] = chk->missing_blocks;
    f->n[MZDSK_QD_F_BAD_PAIRS] = chk->bad_pairs;
    f->n[MZDSK_QD_F_BAD_TAILS] = chk->bad_tails;
    f->n[MZDSK_QD_F_NONSTD_MARKERS] = chk->nonstd_markers;
    f->n[MZDSK_QD_F_EXTRA_BAD_TAILS] = chk->extra_bad_tails;

    if ( n_protected == UINT32_MAX ) {
        n_protected = 0;
        if ( lay->has_count ) {
            for ( uint32_t j = ( uint32_t ) lay->count + 1; j < lay->n_blocks; j++ ) {
                const st_QD_BLOCK *b = &lay->blocks[j];
                bool tail_ok = ( b->tail == QD_TAIL_CRC_OK ) || ( b->tail == QD_TAIL_TEXT );
                if ( tail_ok && ( b->kind != QD_BLOCK_PATTERN ) ) n_protected++;
            };
        };
    };
    f->n[MZDSK_QD_F_PROTECTED] = n_protected;

    f->n[MZDSK_QD_F_UNKNOWN_DATA] = mzdsk_qd_unknown_bytes ( track, tsize, lay, &f->unknown_first );
}


/**
 * @brief Nález neobvyklé délky: QDF podle qd_qdf_check() (délka, rezerva hlavičky), MZQ podle qd_mzq_check() (přesah).
 * @param img Obraz.
 * @return 1 = neobvyklá délka nebo hlavička, jinak 0.
 */
static uint32_t mzdsk_qd_size_nonstd ( const st_QD_IMAGE *img ) {
    if ( img->format == QD_FORMAT_QDF ) {
        /* qd_qdf_check() obraz kratší než hlavička odmítne dřív, než nastaví příznaky */
        if ( img->size < QD_QDF_HEADER_SIZE ) return 1;
        st_QD_QDF_CHECK qc;
        qd_qdf_check ( img, &qc );
        return ( qc.size_nonstd || qc.header_nonstd ) ? 1 : 0;
    };
    int oversize = 0;
    qd_mzq_check ( img, NULL, &oversize );
    return oversize ? 1 : 0;
}


/* ------------------------------------------------------------------------
 * Dokument
 * ------------------------------------------------------------------------ */


en_MZDSK_QD_RES mzdsk_qd_doc_refresh ( st_MZDSK_QD_DOC *doc ) {
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    qd_dir_close ( &doc->dir );
    doc->dir_ok = false;
    doc->space_ok = false;
    memset ( &doc->space, 0, sizeof ( doc->space ) );
    memset ( &doc->findings, 0, sizeof ( doc->findings ) );
    doc->findings.unknown_first = UINT32_MAX;
    doc->lib_err = QD_OK;

    if ( !doc->img.data ) {
        doc->lib_err = QD_ERROR_ARG;
        doc->findings.n[MZDSK_QD_F_NO_COUNT] = 1;
        return MZDSK_QD_ERR_LIB;
    };

    uint32_t tsize;
    const uint8_t *track = qd_image_track ( &doc->img, &tsize );
    en_MZDSK_QD_RES res = MZDSK_QD_OK;

    en_QD_ERROR err = qd_dir_open ( &doc->img, &doc->dir );
    if ( err == QD_OK ) {
        doc->dir_ok = true;
        mzdsk_qd_findings_from_layout ( &doc->findings, track, tsize, &doc->dir.layout, &doc->dir.check,
                                        doc->dir.n_protected );
    } else {
        doc->lib_err = err;
        st_QD_LAYOUT lay;
        en_QD_ERROR serr = qd_image_scan ( &doc->img, &lay );
        if ( serr == QD_OK ) {
            st_QD_CHECK chk;
            qd_layout_check ( &lay, &chk );
            mzdsk_qd_findings_from_layout ( &doc->findings, track, tsize, &lay, &chk, UINT32_MAX );
            qd_layout_free ( &lay );
        } else {
            /* bez stopy (QDF kratší než hlavička) jen nález bez bloku s počtem; jinak chyba knihovny */
            doc->findings.n[MZDSK_QD_F_NO_COUNT] = 1;
            if ( serr != QD_ERROR_FORMAT ) res = MZDSK_QD_ERR_LIB;
        };
    };

    doc->findings.n[MZDSK_QD_F_SIZE_NONSTD] = mzdsk_qd_size_nonstd ( &doc->img );

    if ( QD_OK == qd_dir_space ( &doc->img, 0, &doc->space ) ) {
        doc->space_ok = true;
    } else {
        memset ( &doc->space, 0, sizeof ( doc->space ) );
    };
    return res;
}


/**
 * @brief Převezme obraz do dokumentu: sestaví nový dokument, a když se podaří, nahradí jím původní.
 *
 * @param doc Cílový dokument (vynulovaný nebo platný); při chybě beze změny.
 * @param img Obraz; jeho data dokument převezme při úspěchu, při chybě je funkce uvolní.
 * @return MZDSK_QD_OK nebo chyba mzdsk_qd_doc_refresh().
 * @post Při chybě je `img` uvolněný a `doc` beze změny.
 */
static en_MZDSK_QD_RES mzdsk_qd_doc_adopt ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *img ) {
    st_MZDSK_QD_DOC tmp;
    memset ( &tmp, 0, sizeof ( tmp ) );
    tmp.img = *img;
    memset ( img, 0, sizeof ( *img ) );
    en_MZDSK_QD_RES res = mzdsk_qd_doc_refresh ( &tmp );
    if ( res != MZDSK_QD_OK ) {
        mzdsk_qd_doc_free ( &tmp );
        return res;
    };
    mzdsk_qd_doc_free ( doc );
    *doc = tmp;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_doc_from_buffer ( st_MZDSK_QD_DOC *doc, en_QD_FORMAT format,
                                           const uint8_t *data, uint32_t size ) {
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( size > MZDSK_QD_LOAD_MAX ) return MZDSK_QD_ERR_LIMIT;
    st_QD_IMAGE img;
    if ( QD_OK != qd_image_from_buffer ( &img, format, data, size ) ) return MZDSK_QD_ERR_LIB;
    return mzdsk_qd_doc_adopt ( doc, &img );
}


en_MZDSK_QD_RES mzdsk_qd_doc_load ( st_MZDSK_QD_DOC *doc, const char *path_utf8 ) {
    if ( !doc || !path_utf8 ) return MZDSK_QD_ERR_IO;

    /* velikost se zjistí z otevřeného souboru před čtením, nad stropem bez čtení */
    uint8_t *data = NULL;
    uint32_t size = 0;
    if ( mzdsk_qd_fs_read_file ( path_utf8, MZDSK_QD_LOAD_MAX, &data, &size ) != 0 ) {
        return ( errno == EFBIG ) ? MZDSK_QD_ERR_LIMIT : MZDSK_QD_ERR_IO;
    };

    en_QD_FORMAT format;
    switch ( mzdsk_qd_probe ( data, size, path_utf8 ) ) {
        case MZDSK_QD_PROBE_QDF:
            format = QD_FORMAT_QDF;
            break;
        case MZDSK_QD_PROBE_MZQ:
            format = QD_FORMAT_MZQ;
            break;
        default:
            free ( data );
            return MZDSK_QD_ERR_NOT_QD;
    };

    /* obraz převezme načtený buffer (malloc), bez druhé kopie */
    st_QD_IMAGE img;
    img.format = format;
    img.data = data;
    img.size = size;
    return mzdsk_qd_doc_adopt ( doc, &img );
}


en_MZDSK_QD_RES mzdsk_qd_doc_clone ( const st_MZDSK_QD_DOC *src, st_MZDSK_QD_DOC *dst ) {
    if ( !src || !dst || !src->img.data ) return MZDSK_QD_ERR_LIB;
    if ( src == dst ) return MZDSK_QD_OK;
    en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( dst, src->img.format, src->img.data, src->img.size );
    if ( res == MZDSK_QD_OK ) dst->revision = src->revision;
    return res;
}


bool mzdsk_qd_doc_is_clean ( const st_MZDSK_QD_DOC *doc ) {
    if ( !doc || !doc->img.data || !doc->dir_ok ) return false;
    return mzdsk_qd_findings_clean ( &doc->findings );
}


void mzdsk_qd_doc_free ( st_MZDSK_QD_DOC *doc ) {
    if ( !doc ) return;
    qd_dir_close ( &doc->dir );
    qd_image_free ( &doc->img );
    memset ( doc, 0, sizeof ( *doc ) );
}
