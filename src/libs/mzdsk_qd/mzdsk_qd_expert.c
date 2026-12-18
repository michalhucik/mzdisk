/**
 * @file   mzdsk_qd_expert.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: expertní zásahy do nového obrazu (přepis bajtů, CRC bloku, počet bloků).
 *
 * Popis rozhraní je v mzdsk_qd.h, rozhodnutí RB7
 * v `devdocs/quick-disk/plan-etapa-b.md`.
 *
 * Dokument se nikdy nemění. mzdsk_qd_fix_crc() a mzdsk_qd_set_count() jen
 * spočítají, které bajty se mají změnit, a kopii obrazu vyrobí
 * mzdsk_qd_patch(); ta jediná zapisuje a ověřuje.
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

#include <string.h>

#include "mzdsk_qd.h"
#include "mzdsk_qd_internal.h"


en_MZDSK_QD_RES mzdsk_qd_patch ( const st_MZDSK_QD_DOC *doc, uint32_t file_off, const uint8_t *bytes, uint32_t n,
                                 st_QD_IMAGE *out ) {
    mzdsk_qd_test_hook_take ();
    if ( out ) memset ( out, 0, sizeof ( *out ) );
    if ( !doc || !out ) return MZDSK_QD_ERR_LIB;
    const st_QD_IMAGE *src = &doc->img;
    /* porovnává se se zbytkem obrazu, součet file_off + n by mohl přetéct */
    if ( !n || ( file_off >= src->size ) || ( n > src->size - file_off ) ) return MZDSK_QD_ERR_INDEX;
    if ( !bytes ) return MZDSK_QD_ERR_LIB;

    st_QD_IMAGE work;
    if ( QD_OK != qd_image_from_buffer ( &work, src->format, src->data, src->size ) ) return MZDSK_QD_ERR_LIB;
    memcpy ( work.data + file_off, bytes, n );
    mzdsk_qd_test_hook_apply ( &work );

    uint32_t end = file_off + n;
    if ( ( work.size != src->size ) || ( 0 != memcmp ( work.data, src->data, file_off ) )
         || ( 0 != memcmp ( work.data + file_off, bytes, n ) )
         || ( 0 != memcmp ( work.data + end, src->data + end, src->size - end ) ) ) {
        qd_image_free ( &work );
        return MZDSK_QD_ERR_VERIFY;
    };
    *out = work;
    return MZDSK_QD_OK;
}


/**
 * @brief Zjistí, zda jsou v úseku jen bajty, které mezera za blokem běžně má: 00h, 16h a vzor 55h, 0AAh.
 * @param track Stopa.
 * @param a Začátek úseku.
 * @param b Konec úseku (první bajt za ním).
 * @return true = nic jiného (i prázdný úsek).
 */
static bool mzdsk_qd_plain_gap ( const uint8_t *track, uint32_t a, uint32_t b ) {
    for ( uint32_t i = a; i < b; i++ ) {
        uint8_t v = track[i];
        if ( ( v != 0x00 ) && ( v != QD_SYNC ) && ( v != 0x55 ) && ( v != 0xAA ) ) return false;
    };
    return true;
}


/**
 * @brief Zjistí, zda první blok stopy opravdu může být blok počtu.
 *
 * qd_layout_scan() označí za blok počtu vždy první blok stopy, i když je počet
 * zničený a prvním blokem je hlavička prvního souboru. Platný konec bloku počtu
 * rozhoduje hned. Jinak se bajty za značkou čtou jako běžný blok (příznak
 * a délka) a blok počtu to není, když:
 *
 * - na konci takto určené délky sedí CRC (QDF) nebo text `CRC` (MZQ);
 * - je to hlavička souboru s vadným koncem (příznak 00h, délka 64);
 * - je to tělo s vadným koncem (příznak 05h, délka se vejde do stopy). Hodnotu
 *   05h může mít i poškozený blok počtu, proto navíc hned za ním nejsou aspoň
 *   dva bajty 16h (píše je ROM i knihovna do QDF), v rozsahu těla neleží žádný
 *   blok s platným koncem a bajty před dalším blokem nejsou jen mezera
 *   (mzdsk_qd_plain_gap());
 * - je to blok vzoru po formátování (55h, 0AAh, 55h).
 *
 * Zbývající omyly. Tělo s vadným koncem projde jako blok počtu, když:
 *
 * - jeho data jsou jen bajty mezery;
 * - jeho data začínají 16h 16h (QDF), v MZQ je 16h druhý a třetí bajt dat:
 *   vypadají jako synchronizace za blokem počtu, na zbytku dat nezáleží;
 * - v MZQ je 16h 16h kdekoli od druhého bajtu dat: rozbor tam najde synchronizaci
 *   a surový blok, kterému jako konec poslouží text `CRC` dalšího bloku.
 *
 * Skutečný blok počtu s vadným koncem se odmítne, když má hodnotu 05h a v mezeře
 * cizí bajty, nebo při jakékoli hodnotě, když délka přečtená z jeho poškozených
 * bajtů náhodou ukáže na platný konec, v MZQ na text `CRC` jiného bloku.
 *
 * @param doc Dokument.
 * @return true = blok počtu; false = stopa ho nemá (ani jiný blok), nebo končí
 *         dřív než on.
 */
static bool mzdsk_qd_has_count_block ( const st_MZDSK_QD_DOC *doc ) {
    /* dokument bez výpisu má prázdný rozbor */
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    if ( !lay->has_count || ( lay->blocks[0].tail == QD_TAIL_MISSING ) ) return false;
    const st_QD_BLOCK *b = &lay->blocks[0];
    if ( ( b->tail == QD_TAIL_CRC_OK ) || ( b->tail == QD_TAIL_TEXT ) ) return true;

    uint32_t size;
    const uint8_t *track = qd_image_track ( &doc->img, &size );
    uint32_t data = b->marker_offset + 4;
    if ( data > size ) return true;
    uint8_t flag = track[data - 3];
    uint32_t len = ( uint32_t ) track[data - 2] | ( ( uint32_t ) track[data - 1] << 8 );
    if ( ( flag == QD_FORMAT_PATTERN_FIRST ) && ( len == 0x55AA ) ) return false;
    if ( len > size - data ) return true;

    uint32_t end = data + len;
    if ( doc->img.format == QD_FORMAT_QDF ) {
        if ( size - end >= QD_QDF_TAIL_SIZE ) {
            uint16_t crc = qd_crc16 ( track + b->marker_offset, end - b->marker_offset );
            if ( ( track[end] == ( uint8_t ) crc ) && ( track[end + 1] == ( uint8_t ) ( crc >> 8 ) ) ) return false;
        };
    } else if ( ( size - end >= QD_MZQ_TAIL_SIZE ) && ( 0 == memcmp ( track + end, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE ) ) ) {
        return false;
    };

    if ( ( flag == QD_FLAG_HEADER ) && ( len == QD_HEADER_SIZE ) ) return false;
    if ( ( flag != QD_FLAG_BODY ) || ( b->post_sync >= 2 ) ) return true;
    for ( uint32_t i = 1; ( i < lay->n_blocks ) && ( lay->blocks[i].marker_offset < end ); i++ ) {
        if ( ( lay->blocks[i].tail == QD_TAIL_CRC_OK ) || ( lay->blocks[i].tail == QD_TAIL_TEXT ) ) return true;
    };
    uint32_t next = ( lay->n_blocks > 1 ) ? lay->blocks[1].sync_offset : size;
    return mzdsk_qd_plain_gap ( track, b->end, next );
}


en_MZDSK_QD_RES mzdsk_qd_fix_crc ( const st_MZDSK_QD_DOC *doc, uint32_t block, st_QD_IMAGE *out, uint16_t *stored,
                                   uint16_t *computed ) {
    if ( out ) memset ( out, 0, sizeof ( *out ) );
    if ( stored ) *stored = 0;
    if ( computed ) *computed = 0;
    if ( !doc || !out ) return MZDSK_QD_ERR_LIB;
    if ( doc->img.format == QD_FORMAT_MZQ ) return MZDSK_QD_ERR_UNSUPPORTED;
    /* dokument bez výpisu má prázdný rozbor */
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    if ( block >= lay->n_blocks ) return MZDSK_QD_ERR_INDEX;
    if ( ( block == 0 ) && !mzdsk_qd_has_count_block ( doc ) ) return MZDSK_QD_ERR_INDEX;
    const st_QD_BLOCK *b = &lay->blocks[block];
    if ( ( b->tail != QD_TAIL_CRC_OK ) && ( b->tail != QD_TAIL_CRC_BAD ) ) return MZDSK_QD_ERR_INDEX;

    const uint8_t *track = qd_image_track ( &doc->img, NULL );
    uint16_t crc = qd_crc16 ( track + b->marker_offset, b->tail_offset - b->marker_offset );
    const uint8_t tail[QD_QDF_TAIL_SIZE] = { ( uint8_t ) crc, ( uint8_t ) ( crc >> 8 ) };
    uint32_t at = mzdsk_qd_track_base ( &doc->img ) + b->tail_offset;
    en_MZDSK_QD_RES res = mzdsk_qd_patch ( doc, at, tail, sizeof ( tail ), out );
    if ( res != MZDSK_QD_OK ) return res;
    if ( stored ) *stored = ( uint16_t ) ( track[b->tail_offset] | ( track[b->tail_offset + 1] << 8 ) );
    if ( computed ) *computed = crc;
    return MZDSK_QD_OK;
}


/**
 * @brief Vyplní zprávu o změně počtu.
 * @param rep Zpráva.
 * @param old_count Dosavadní počet (i neplatný).
 * @param new_count Nový počet, nejvýš `n`.
 * @param n Počet bloků na stopě za blokem počtu.
 */
static void mzdsk_qd_count_report ( st_MZDSK_QD_COUNT_FIX *rep, uint8_t old_count, uint8_t new_count, uint32_t n ) {
    memset ( rep, 0, sizeof ( *rep ) );
    rep->old_count = old_count;
    rep->new_count = new_count;
    uint32_t was = ( old_count < n ) ? old_count : n;
    if ( new_count > was ) {
        rep->added_from = was + 1;
        rep->added_to = new_count;
    } else if ( new_count < was ) {
        rep->removed_from = ( uint32_t ) new_count + 1;
        rep->removed_to = was;
    };
}


en_MZDSK_QD_RES mzdsk_qd_set_count ( const st_MZDSK_QD_DOC *doc, uint8_t count, st_QD_IMAGE *out,
                                     st_MZDSK_QD_COUNT_FIX *rep ) {
    if ( out ) memset ( out, 0, sizeof ( *out ) );
    if ( rep ) memset ( rep, 0, sizeof ( *rep ) );
    if ( !doc || !out ) return MZDSK_QD_ERR_LIB;
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    if ( !mzdsk_qd_has_count_block ( doc ) ) return MZDSK_QD_ERR_NO_BLOCKS;
    uint32_t n = lay->n_blocks - 1;
    if ( ( count & 1 ) || ( count > QD_COUNT_MAX ) || ( count > n ) ) return MZDSK_QD_ERR_INDEX;

    /* hodnota a CRC leží hned za sebou; MZQ má místo CRC text, ten se nemění */
    const st_QD_BLOCK *b = &lay->blocks[0];
    const uint8_t body[2] = { b->marker, count };
    uint16_t crc = qd_crc16 ( body, sizeof ( body ) );
    const uint8_t bytes[1 + QD_QDF_TAIL_SIZE] = { count, ( uint8_t ) crc, ( uint8_t ) ( crc >> 8 ) };
    uint32_t len = ( doc->img.format == QD_FORMAT_QDF ) ? sizeof ( bytes ) : 1;
    en_MZDSK_QD_RES res = mzdsk_qd_patch ( doc, mzdsk_qd_track_base ( &doc->img ) + b->payload_offset, bytes, len, out );
    if ( ( res == MZDSK_QD_OK ) && rep ) mzdsk_qd_count_report ( rep, lay->count, count, n );
    return res;
}
