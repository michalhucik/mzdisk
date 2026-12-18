/**
 * @file   mzdsk_qd_rebuild.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: změna pořadí souborů, Replace a Compact.
 *
 * Popis rozhraní je v mzdsk_qd.h, postup úpravy na kopii s ověřením
 * v mzdsk_qd_ops.c a mzdsk_qd_internal.h. Knihovna `qd` nemá přesun ani
 * náhradu souboru na místě, proto (rozhodnutí RB1
 * v `devdocs/quick-disk/plan-etapa-b.md`):
 *
 * - Replace se stejnou délkou těla přepíše na pracovní kopii data hlavičky
 *   a těla a u QDF jejich CRC; bloky, mezery ani synchronizace se nehýbou;
 * - Replace s jinou délkou a změna pořadí přepíší konec disku: od prvního
 *   dotčeného souboru se soubory smažou (od posledního) a přidají v novém
 *   pořadí s celou původní hlavičkou (mzdsk_qd_rewrite_tail()).
 *
 * Compact čistého obrazu je úprava dokumentu, Compact obrazu s nálezy
 * (RB3) píše jen do nového obrazu.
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


/* ------------------------------------------------------------------------
 * Změna pořadí a Replace
 * ------------------------------------------------------------------------ */


/**
 * @brief Přepíše konec disku od souboru `k`: smaže soubory `n-1` až `k` a přidá je podle `map`.
 *
 * Soubory před `k` zůstanou bajtově na svém místě. Přidává se s volbou
 * QD_DIR_OPT_ALLOW_DUP, protože čistý obraz smí mít víc souborů stejného
 * jména. Smí se změnit jen oblast od mezery před souborem `k` do konce
 * a blok počtu.
 *
 * Řada 0FFh do konce MZQ se napřed vynuluje (mzdsk_qd_clear_ff_tail()).
 *
 * @param doc Čistý dokument s aspoň jedním souborem.
 * @param k První dotčený soubor (menší než počet souborů).
 * @param map Pro každou pozici index původního souboru, nebo
 *            MZDSK_QD_MAP_TARGET pro nový obsah; pozice před `k` jsou identické.
 * @param thdr Hlavička nového obsahu (NULL, když `map` cíl nemá).
 * @param tbody Tělo nového obsahu (smí být NULL při délce 0).
 * @param tlen Délka těla nového obsahu.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`
 *         (QD_ERROR_NO_SPACE, když se soubory v kanonickém tvaru nevejdou).
 * @post Při chybě je dokument beze změny (kromě `lib_err`).
 */
static en_MZDSK_QD_RES mzdsk_qd_rewrite_tail ( st_MZDSK_QD_DOC *doc, uint32_t k, const uint32_t *map,
                                               const st_QD_FILE_HEADER *thdr, const uint8_t *tbody, uint32_t tlen ) {
    uint32_t n = doc->dir.n_entries;
    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res != MZDSK_QD_OK ) return res;

    mzdsk_qd_clear_ff_tail ( doc, &work );

    en_QD_ERROR err = QD_OK;
    for ( uint32_t i = n; ( err == QD_OK ) && ( i-- > k ); ) err = qd_dir_delete ( &work, i );
    for ( uint32_t i = k; ( err == QD_OK ) && ( i < n ); i++ ) {
        const st_QD_FILE_HEADER *hdr = thdr;
        const uint8_t *body = tbody;
        uint32_t len = tlen;
        if ( map[i] != MZDSK_QD_MAP_TARGET ) {
            hdr = &doc->dir.entries[map[i]].hdr;
            err = qd_dir_body ( &doc->img, &doc->dir, map[i], &body, &len );
            if ( err != QD_OK ) break;
        };
        err = qd_dir_add ( &work, hdr, body, len, 0, QD_DIR_OPT_ALLOW_DUP );
    };
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        return mzdsk_qd_lib_fail ( doc, err );
    };

    uint8_t raw[QD_HEADER_SIZE];
    if ( thdr ) qd_file_header_encode ( thdr, raw );
    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = n;
    exp.map = map;
    exp.target_hdr = raw;
    exp.target_body = tbody;
    exp.target_len = tlen;
    exp.cmp_bytes = true;
    exp.size_may_grow = ( doc->img.format == QD_FORMAT_MZQ );
    mzdsk_qd_expect_count_range ( &exp, doc );
    const st_QD_BLOCK *hb = &doc->dir.layout.blocks[doc->dir.entries[k].header_block];
    exp.range_a[exp.n_ranges] = mzdsk_qd_track_base ( &doc->img ) + hb->gap_start;
    exp.range_b[exp.n_ranges] = MZDSK_QD_RANGE_END;
    exp.n_ranges++;
    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


en_MZDSK_QD_RES mzdsk_qd_reorder ( st_MZDSK_QD_DOC *doc, const uint32_t *order, uint32_t n ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( ( n != doc->dir.n_entries ) || ( !order && n ) ) return MZDSK_QD_ERR_INDEX;

    bool used[QD_DIR_FILES_MAX];
    memset ( used, 0, sizeof ( used ) );
    uint32_t first = n;
    for ( uint32_t i = 0; i < n; i++ ) {
        if ( ( order[i] >= n ) || used[order[i]] ) return MZDSK_QD_ERR_INDEX;
        used[order[i]] = true;
        if ( ( first == n ) && ( order[i] != i ) ) first = i;
    };
    if ( first == n ) return MZDSK_QD_OK;
    return mzdsk_qd_rewrite_tail ( doc, first, order, NULL, NULL, 0 );
}


/**
 * @brief Na pracovní kopii přepíše data bloku a u QDF jeho CRC.
 * @param work Pracovní kopie obrazu dokumentu.
 * @param b Blok z rozboru dokumentu (polohy platí i v kopii).
 * @param data Nová data délky `b->payload_size` (smí být NULL při délce 0).
 */
static void mzdsk_qd_overwrite_block ( st_QD_IMAGE *work, const st_QD_BLOCK *b, const uint8_t *data ) {
    uint8_t *track = qd_image_track ( work, NULL );
    if ( b->payload_size ) memcpy ( track + b->payload_offset, data, b->payload_size );
    if ( work->format != QD_FORMAT_QDF ) return;
    uint16_t crc = qd_crc16 ( track + b->marker_offset, b->tail_offset - b->marker_offset );
    track[b->tail_offset] = ( uint8_t ) crc;
    track[b->tail_offset + 1] = ( uint8_t ) ( crc >> 8 );
}


/**
 * @brief Replace se stejnou délkou těla: přepíše data dvou bloků na místě.
 *
 * Smějí se změnit jen data a konec bloku hlavičky a bloku těla cíle.
 *
 * @param doc Čistý dokument.
 * @param index Nahrazovaný soubor (v rozsahu výpisu).
 * @param hdr Nová hlavička (celá, jak se má zapsat).
 * @param body Nové tělo délky dosavadního těla (smí být NULL při délce 0).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`.
 * @post Při chybě je dokument beze změny (kromě `lib_err`).
 */
static en_MZDSK_QD_RES mzdsk_qd_replace_in_place ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr,
                                                   const uint8_t *body ) {
    const st_QD_BLOCK *hb = &doc->dir.layout.blocks[doc->dir.entries[index].header_block];
    const st_QD_BLOCK *bb = &doc->dir.layout.blocks[doc->dir.entries[index].body_block];
    uint8_t raw[QD_HEADER_SIZE];
    qd_file_header_encode ( hdr, raw );

    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res != MZDSK_QD_OK ) return res;
    mzdsk_qd_overwrite_block ( &work, hb, raw );
    mzdsk_qd_overwrite_block ( &work, bb, body );

    uint32_t n = doc->dir.n_entries;
    uint32_t map[QD_DIR_FILES_MAX];
    for ( uint32_t i = 0; i < n; i++ ) map[i] = i;
    map[index] = MZDSK_QD_MAP_TARGET;
    uint32_t base = mzdsk_qd_track_base ( &doc->img );

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = n;
    exp.map = map;
    exp.target_hdr = raw;
    exp.target_body = body;
    exp.target_len = bb->payload_size;
    exp.cmp_bytes = true;
    exp.n_ranges = 2;
    exp.range_a[0] = base + hb->payload_offset;
    exp.range_b[0] = base + hb->end;
    exp.range_a[1] = base + bb->payload_offset;
    exp.range_b[1] = base + bb->end;
    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


/**
 * @brief Společná část Replace (háček už převzal volající).
 * @param doc Dokument (ne NULL).
 * @param index Nahrazovaný soubor.
 * @param hdr Hlavička nového obsahu (jméno se nepoužije).
 * @param body Nové tělo.
 * @param len Délka těla.
 * @return Jako mzdsk_qd_replace_entry().
 */
static en_MZDSK_QD_RES mzdsk_qd_replace_common ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr,
                                                 const uint8_t *body, uint32_t len ) {
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( index >= doc->dir.n_entries ) return MZDSK_QD_ERR_INDEX;
    if ( !hdr || ( !body && len ) || ( hdr->fsize != len ) ) return mzdsk_qd_lib_fail ( doc, QD_ERROR_ARG );

    st_QD_FILE_HEADER h = *hdr;
    memcpy ( h.fname, doc->dir.entries[index].hdr.fname, sizeof ( h.fname ) );
    if ( len == doc->dir.entries[index].body_size ) return mzdsk_qd_replace_in_place ( doc, index, &h, body );

    uint32_t map[QD_DIR_FILES_MAX];
    for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) map[i] = i;
    map[index] = MZDSK_QD_MAP_TARGET;
    return mzdsk_qd_rewrite_tail ( doc, index, map, &h, body, len );
}


en_MZDSK_QD_RES mzdsk_qd_replace_entry ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr,
                                         const uint8_t *body, uint32_t len ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    return mzdsk_qd_replace_common ( doc, index, hdr, body, len );
}


en_MZDSK_QD_RES mzdsk_qd_replace_mzf ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_MZF *mzf, en_QD_CONV conv ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzf || ( mzf->body_size < mzf->header.fsize ) ) return mzdsk_qd_replace_common ( doc, index, NULL, NULL, 0 );
    st_QD_FILE_HEADER hdr;
    qd_file_header_from_mzf ( &mzf->header, conv, &hdr );
    return mzdsk_qd_replace_common ( doc, index, &hdr, mzf->body, mzf->header.fsize );
}


/* ------------------------------------------------------------------------
 * Compact
 * ------------------------------------------------------------------------ */


/**
 * @brief Zjistí, zda má blok platný konec (CRC sedí, v MZQ text `CRC`).
 * @param b Blok.
 * @return true = platný.
 */
static bool mzdsk_qd_tail_ok ( const st_QD_BLOCK *b ) {
    return ( b->tail == QD_TAIL_CRC_OK ) || ( b->tail == QD_TAIL_TEXT );
}


/**
 * @brief Zjistí, zda je blok za rozsahem počtu chráněný (platný konec, ne vzor), stejně jako qd_dir.
 * @param b Blok.
 * @return true = chráněný.
 */
static bool mzdsk_qd_block_protected ( const st_QD_BLOCK *b ) {
    return mzdsk_qd_tail_ok ( b ) && ( b->kind != QD_BLOCK_PATTERN );
}


en_MZDSK_QD_COMPACT_STATE mzdsk_qd_compact_check ( const st_MZDSK_QD_DOC *doc, uint32_t *block ) {
    if ( block ) *block = UINT32_MAX;
    if ( !doc || !doc->dir_ok || !doc->dir.layout.has_count ) return MZDSK_QD_COMPACT_NO_COUNT;
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    uint32_t count = lay->count;
    if ( ( count & 1 ) || ( count > QD_COUNT_MAX ) ) return MZDSK_QD_COMPACT_COUNT_INVALID;
    /* useknutý je vždy poslední blok; za rozsahem počtu ho Compact zahodí jako jiné vadné bloky */
    if ( lay->truncated && ( lay->n_blocks - 1 <= count ) ) return MZDSK_QD_COMPACT_TRUNCATED;
    if ( lay->n_blocks < count + 1 ) return MZDSK_QD_COMPACT_BLOCKS_MISSING;
    for ( uint32_t i = 0; i <= count; i++ ) {
        if ( mzdsk_qd_tail_ok ( &lay->blocks[i] ) ) continue;
        if ( block ) *block = i;
        return MZDSK_QD_COMPACT_BAD_TAIL;
    };
    for ( uint32_t i = count + 1; i < lay->n_blocks; i++ ) {
        if ( !mzdsk_qd_block_protected ( &lay->blocks[i] ) ) continue;
        if ( block ) *block = i;
        return MZDSK_QD_COMPACT_PROTECTED;
    };
    return MZDSK_QD_COMPACT_OK;
}


const char* mzdsk_qd_compact_state_string ( en_MZDSK_QD_COMPACT_STATE st ) {
    switch ( st ) {
        case MZDSK_QD_COMPACT_OK: return "The image can be compacted";
        case MZDSK_QD_COMPACT_NO_COUNT: return "The track has no block count";
        case MZDSK_QD_COMPACT_COUNT_INVALID: return "The block count is not valid";
        case MZDSK_QD_COMPACT_BLOCKS_MISSING: return "Counted blocks are missing";
        case MZDSK_QD_COMPACT_TRUNCATED: return "The last counted block runs past the end of the track";
        case MZDSK_QD_COMPACT_BAD_TAIL: return "A counted block has a bad CRC";
        case MZDSK_QD_COMPACT_PROTECTED: return "The image has protected blocks";
    };
    return "Unknown state";
}


/**
 * @brief Spočítá, co Compact zahodí a co zachová (podle rozboru zdroje).
 * @param doc Zdroj s platným výpisem a blokem počtu.
 * @param keep_protected true = chráněné bloky se zachovají.
 * @param rep Zpráva; vyplní `dropped_outside`, `dropped_blocks`, `kept_protected`, `old_size`.
 * @return Index prvního zachovaného chráněného bloku, nebo 0, když žádný není.
 */
static uint32_t mzdsk_qd_compact_account ( const st_MZDSK_QD_DOC *doc, bool keep_protected, st_MZDSK_QD_COMPACT *rep ) {
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    uint32_t first = 0;
    rep->old_size = doc->img.size;
    rep->dropped_outside = qd_layout_stray_bytes ( qd_image_track ( &doc->img, NULL ), lay );
    for ( uint32_t i = ( uint32_t ) lay->count + 1; i < lay->n_blocks; i++ ) {
        if ( keep_protected && mzdsk_qd_block_protected ( &lay->blocks[i] ) ) {
            if ( !first ) first = i;
            rep->kept_protected++;
        } else {
            rep->dropped_blocks++;
        };
    };
    return first;
}


en_MZDSK_QD_RES mzdsk_qd_compact ( st_MZDSK_QD_DOC *doc, st_MZDSK_QD_COMPACT *rep ) {
    mzdsk_qd_test_hook_take ();
    if ( rep ) memset ( rep, 0, sizeof ( *rep ) );
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;

    st_MZDSK_QD_COMPACT r;
    memset ( &r, 0, sizeof ( r ) );
    mzdsk_qd_compact_account ( doc, false, &r );

    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res == MZDSK_QD_OK ) {
        en_QD_ERROR err = qd_dir_compact ( &work, 0 );
        if ( err != QD_OK ) {
            qd_image_free ( &work );
            res = mzdsk_qd_lib_fail ( doc, err );
        };
    };
    if ( res == MZDSK_QD_OK ) {
        uint32_t map[QD_DIR_FILES_MAX];
        for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) map[i] = i;
        /* bloky se stěhují po celé stopě: ověřuje se čistota a obsah souborů, ne bajty mimo ně */
        st_MZDSK_QD_EXPECT exp;
        memset ( &exp, 0, sizeof ( exp ) );
        exp.format = doc->img.format;
        exp.clean = true;
        exp.n_entries = doc->dir.n_entries;
        exp.map = map;
        res = mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
    };
    if ( !rep ) return res;
    if ( res == MZDSK_QD_OK ) {
        r.new_size = doc->img.size;
        *rep = r;
    } else if ( res == MZDSK_QD_ERR_LIB ) {
        rep->lib_err = doc->lib_err;
    };
    return res;
}


/**
 * @brief Ověří výsledek Compact do nového obrazu: zachované bloky jsou bajtově stejné a nic nepřibylo.
 *
 * Porovnává blok počtu, bloky v rozsahu počtu a zachované chráněné bloky
 * v pořadí: druh a všechny bajty od značky po konec bloku (značka, příznak,
 * délka, data a CRC nebo text `CRC`).
 *
 * @param src Zdroj s platným výpisem.
 * @param out Výsledek.
 * @param keep_protected true = chráněné bloky se zachovaly.
 * @param lay Rozbor výsledku (qd_image_scan()).
 * @return true = výsledek odpovídá.
 */
static bool mzdsk_qd_compact_verify ( const st_MZDSK_QD_DOC *src, const st_QD_IMAGE *out, bool keep_protected,
                                      const st_QD_LAYOUT *lay ) {
    const st_QD_LAYOUT *sl = &src->dir.layout;
    const uint8_t *st = qd_image_track ( &src->img, NULL );
    const uint8_t *ot = qd_image_track ( out, NULL );
    uint32_t j = 0;
    for ( uint32_t i = 0; i < sl->n_blocks; i++ ) {
        const st_QD_BLOCK *a = &sl->blocks[i];
        if ( ( i > sl->count ) && !( keep_protected && mzdsk_qd_block_protected ( a ) ) ) continue;
        if ( j >= lay->n_blocks ) return false;
        const st_QD_BLOCK *b = &lay->blocks[j++];
        uint32_t len = a->end - a->marker_offset;
        if ( ( b->kind != a->kind ) || ( b->end - b->marker_offset != len ) ) return false;
        if ( 0 != memcmp ( st + a->marker_offset, ot + b->marker_offset, len ) ) return false;
    };
    return j == lay->n_blocks;
}


en_MZDSK_QD_RES mzdsk_qd_compact_to ( const st_MZDSK_QD_DOC *doc, bool keep_protected, st_QD_IMAGE *out,
                                      st_MZDSK_QD_COMPACT *rep ) {
    mzdsk_qd_test_hook_take ();
    st_MZDSK_QD_COMPACT local;
    if ( !rep ) rep = &local;
    memset ( rep, 0, sizeof ( *rep ) );
    if ( out ) memset ( out, 0, sizeof ( *out ) );
    if ( !doc || !out ) {
        rep->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };

    switch ( mzdsk_qd_compact_check ( doc, NULL ) ) {
        case MZDSK_QD_COMPACT_OK:
            break;
        case MZDSK_QD_COMPACT_BAD_TAIL:
            return MZDSK_QD_ERR_ENTRY_DAMAGED;
        case MZDSK_QD_COMPACT_PROTECTED:
            if ( keep_protected ) break;
            rep->lib_err = QD_ERROR_PROTECTED;
            return MZDSK_QD_ERR_LIB;
        case MZDSK_QD_COMPACT_NO_COUNT:
            rep->lib_err = QD_ERROR_NO_COUNT;
            return MZDSK_QD_ERR_LIB;
        case MZDSK_QD_COMPACT_COUNT_INVALID:
        case MZDSK_QD_COMPACT_BLOCKS_MISSING:
        case MZDSK_QD_COMPACT_TRUNCATED:
            rep->lib_err = QD_ERROR_DAMAGED;
            return MZDSK_QD_ERR_LIB;
    };

    st_QD_IMAGE work;
    st_QD_LAYOUT lay;
    en_QD_ERROR err = qd_image_from_buffer ( &work, doc->img.format, doc->img.data, doc->img.size );
    if ( err == QD_OK ) err = qd_dir_compact ( &work, keep_protected ? QD_DIR_OPT_FORCE : 0 );
    if ( err == QD_OK ) mzdsk_qd_test_hook_apply ( &work );
    if ( err == QD_OK ) err = qd_image_scan ( &work, &lay );
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        rep->lib_err = err;
        return MZDSK_QD_ERR_LIB;
    };
    bool ok = mzdsk_qd_compact_verify ( doc, &work, keep_protected, &lay );
    if ( ok ) {
        uint32_t base = mzdsk_qd_track_base ( &doc->img );
        uint32_t first = mzdsk_qd_compact_account ( doc, keep_protected, rep );
        rep->new_size = work.size;
        if ( first ) {
            rep->protected_old_offset = base + doc->dir.layout.blocks[first].sync_offset;
            rep->protected_new_offset = base + lay.blocks[( uint32_t ) lay.count + 1].sync_offset;
        };
    };
    qd_layout_free ( &lay );
    if ( !ok ) {
        qd_image_free ( &work );
        return MZDSK_QD_ERR_VERIFY;
    };
    *out = work;
    return MZDSK_QD_OK;
}
