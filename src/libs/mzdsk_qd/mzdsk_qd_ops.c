/**
 * @file   mzdsk_qd_ops.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: jména souborů a operace se soubory na kopii obrazu s ověřením.
 *
 * Popis rozhraní je v mzdsk_qd.h, společné funkce úprav a ověření (používá je
 * i mzdsk_qd_rebuild.c, mzdsk_qd_recover.c a mzdsk_qd_xchg.c) v mzdsk_qd_internal.h. Každá úprava postupuje stejně:
 *
 * 1. kontrola argumentů a čistého obrazu (kromě Format a Create), kolize
 *    jmen přes qd_dir_find() (bez QD_DIR_OPT_ALLOW_DUP a QD_DIR_OPT_FORCE);
 * 2. kopie bajtů obrazu (qd_image_from_buffer()) a volání API `qd` nad kopií;
 * 3. nový dokument z kopie (mzdsk_qd_doc_refresh()) a ověření proti
 *    očekávání (st_MZDSK_QD_EXPECT): čistota, počet a pořadí souborů,
 *    bajtová shoda hlaviček a těl ostatních souborů, očekávaná hlavička
 *    a tělo cíle, beze změny bajty mimo dovolené oblasti;
 * 4. teprve po úspěšném ověření nahradí nový dokument původní a zvýší se
 *    revize. Při jakékoli chybě se kopie uvolní a původní dokument zůstane
 *    beze změny (kromě `lib_err` při MZDSK_QD_ERR_LIB).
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

#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "mzdsk_qd.h"
#include "mzdsk_qd_fs.h"
#include "mzdsk_qd_internal.h"
#include "../qd/qd_mzq.h"
#include "../qd/qd_qdf.h"
#include "../sharpmz_ascii/sharpmz_ascii.h"


/* ------------------------------------------------------------------------
 * Testovací háček
 * ------------------------------------------------------------------------ */


/** @brief Nastavený háček: offset bajtu stopy pro příští úpravu; UINT32_MAX = vypnuto (mzdsk_qd_test_corrupt_after_op()). */
static uint32_t s_test_corrupt_armed = UINT32_MAX;

/** @brief Háček převzatý právě běžící úpravou (mzdsk_qd_test_hook_take()); UINT32_MAX = žádný. */
static uint32_t s_test_corrupt_op = UINT32_MAX;


void mzdsk_qd_test_corrupt_after_op ( uint32_t track_offset ) {
    s_test_corrupt_armed = track_offset;
}


void mzdsk_qd_test_hook_take ( void ) {
    s_test_corrupt_op = s_test_corrupt_armed;
    s_test_corrupt_armed = UINT32_MAX;
}


void mzdsk_qd_test_hook_apply ( st_QD_IMAGE *work ) {
    if ( s_test_corrupt_op == UINT32_MAX ) return;
    uint32_t at = s_test_corrupt_op;
    s_test_corrupt_op = UINT32_MAX;
    uint32_t tsize;
    uint8_t *track = qd_image_track ( work, &tsize );
    if ( track && ( at < tsize ) ) track[at] ^= 0xFF;
}


/* ------------------------------------------------------------------------
 * Jména souborů
 * ------------------------------------------------------------------------ */


/**
 * @brief Délka jednoho znaku UTF-8 s kontrolou pokračovacích bajtů.
 * @param p Začátek znaku (ne koncová nula).
 * @return 1 až 4; 0 = neplatná sekvence (osamělý pokračovací bajt, neplatný
 *         úvodní bajt, chybějící nebo špatný pokračovací bajt).
 */
static uint32_t mzdsk_qd_utf8_len ( const unsigned char *p ) {
    uint32_t n;
    if ( p[0] < 0x80 ) return 1;
    if ( ( p[0] >= 0xC2 ) && ( p[0] <= 0xDF ) ) {
        n = 2;
    } else if ( ( p[0] >= 0xE0 ) && ( p[0] <= 0xEF ) ) {
        n = 3;
    } else if ( ( p[0] >= 0xF0 ) && ( p[0] <= 0xF4 ) ) {
        n = 4;
    } else {
        return 0;
    };
    for ( uint32_t i = 1; i < n; i++ ) {
        if ( ( p[i] & 0xC0 ) != 0x80 ) return 0;
    };
    return n;
}


/**
 * @brief Počet znaků jména před zakončením 0Dh (nejvýš MZDSK_QD_NAME_SIZE).
 * @param name Jméno, MZDSK_QD_NAME_SIZE bajtů.
 * @return Počet bajtů před prvním 0Dh; MZDSK_QD_NAME_SIZE, když 0Dh chybí.
 */
static uint32_t mzdsk_qd_name_len ( const uint8_t *name ) {
    uint32_t n = 0;
    while ( ( n < MZDSK_QD_NAME_SIZE ) && ( name[n] != MZDSK_QD_NAME_TERMINATOR ) ) n++;
    return n;
}


bool mzdsk_qd_name_valid ( const uint8_t *name ) {
    if ( !name ) return false;
    uint32_t n = mzdsk_qd_name_len ( name );
    return ( n >= 1 ) && ( n <= MZDSK_QD_NAME_MAX );
}


en_MZDSK_QD_RES mzdsk_qd_name_from_utf8 ( const char *utf8, bool jp, uint8_t name[17] ) {
    if ( !utf8 || !name ) return MZDSK_QD_ERR_NAME;
    sharpmz_charset_t cs = jp ? SHARPMZ_CHARSET_JP : SHARPMZ_CHARSET_EU;
    uint8_t tmp[MZDSK_QD_NAME_SIZE];
    memset ( tmp, MZDSK_QD_NAME_TERMINATOR, sizeof ( tmp ) );
    uint32_t n = 0;
    const unsigned char *p = ( const unsigned char* ) utf8;
    while ( *p ) {
        uint32_t cl = mzdsk_qd_utf8_len ( p );
        if ( !cl || ( n >= MZDSK_QD_NAME_MAX ) ) return MZDSK_QD_ERR_NAME;
        char ch[5];
        memcpy ( ch, p, cl );
        ch[cl] = '\0';
        int code = sharpmz_from_utf8 ( ch, cs );
        /* -1 = znak v sadě není; kód pod 20h je řídicí (včetně zakončení 0Dh) */
        if ( code < 0x20 ) return MZDSK_QD_ERR_NAME;
        tmp[n++] = ( uint8_t ) code;
        p += cl;
    };
    if ( n == 0 ) return MZDSK_QD_ERR_NAME;
    memcpy ( name, tmp, sizeof ( tmp ) );
    return MZDSK_QD_OK;
}


void mzdsk_qd_name_to_utf8 ( const uint8_t name[17], bool jp, char *out, size_t out_size ) {
    if ( !out || ( out_size == 0 ) ) return;
    out[0] = '\0';
    if ( !name ) return;
    sharpmz_str_to_utf8 ( name, mzdsk_qd_name_len ( name ), out, out_size,
                          jp ? SHARPMZ_CHARSET_JP : SHARPMZ_CHARSET_EU );
}


en_MZDSK_QD_RES mzdsk_qd_name_auto_rename ( const st_MZDSK_QD_DOC *doc, const uint8_t name[17], uint8_t out[17] ) {
    if ( !name || !out ) return MZDSK_QD_ERR_NAME;
    if ( !doc || !doc->dir_ok ) return MZDSK_QD_ERR_LIB;
    uint32_t len = mzdsk_qd_name_len ( name );
    if ( len == 0 ) return MZDSK_QD_ERR_NAME;
    if ( len > MZDSK_QD_NAME_MAX ) len = MZDSK_QD_NAME_MAX;

    for ( uint32_t k = 1; k <= QD_DIR_FILES_MAX; k++ ) {
        /* "~N": vlnovka v Sharp MZ ASCII (EU), číslice jsou v Sharp MZ ASCII shodné s ASCII */
        uint8_t suf[8];
        uint32_t sl = 0;
        char digits[8];
        uint32_t nd = 0;
        for ( uint32_t v = k; v; v /= 10 ) digits[nd++] = ( char ) ( '0' + ( v % 10 ) );
        suf[sl++] = sharpmz_cnv_to ( ( uint8_t ) '~' );
        while ( nd ) suf[sl++] = ( uint8_t ) digits[--nd];

        uint32_t base = ( len + sl > MZDSK_QD_NAME_MAX ) ? MZDSK_QD_NAME_MAX - sl : len;
        uint8_t cand[MZDSK_QD_NAME_SIZE];
        memset ( cand, MZDSK_QD_NAME_TERMINATOR, sizeof ( cand ) );
        memcpy ( cand, name, base );
        memcpy ( cand + base, suf, sl );
        if ( qd_dir_find ( &doc->dir, cand ) < 0 ) {
            memcpy ( out, cand, sizeof ( cand ) );
            return MZDSK_QD_OK;
        };
    };
    return MZDSK_QD_ERR_EXISTS;
}


/* ------------------------------------------------------------------------
 * Ověření výsledku úpravy
 * ------------------------------------------------------------------------ */


uint32_t mzdsk_qd_track_base ( const st_QD_IMAGE *img ) {
    return ( img->format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
}


bool mzdsk_qd_entry_raw ( const st_MZDSK_QD_DOC *doc, uint32_t i, const uint8_t **hdr,
                          const uint8_t **body, uint32_t *blen ) {
    if ( !doc->dir_ok || ( i >= doc->dir.n_entries ) ) return false;
    const st_QD_DIR_ENTRY *e = &doc->dir.entries[i];
    if ( e->flags & ( QD_DIR_F_HEADER_KIND | QD_DIR_F_BODY_MISSING ) ) return false;
    if ( ( e->header_block >= doc->dir.layout.n_blocks ) || ( e->body_block >= doc->dir.layout.n_blocks ) ) return false;
    const st_QD_BLOCK *hb = &doc->dir.layout.blocks[e->header_block];
    const st_QD_BLOCK *bb = &doc->dir.layout.blocks[e->body_block];
    if ( hb->payload_size != QD_HEADER_SIZE ) return false;
    const uint8_t *track = qd_image_track ( &doc->img, NULL );
    if ( !track ) return false;
    *hdr = track + hb->payload_offset;
    *body = track + bb->payload_offset;
    *blen = bb->payload_size;
    return true;
}


/**
 * @brief Zjistí, zda offset leží v některé dovolené oblasti.
 * @param exp Očekávání.
 * @param k Offset v obrazu.
 * @return true = bajt se smí změnit.
 */
static bool mzdsk_qd_in_range ( const st_MZDSK_QD_EXPECT *exp, uint32_t k ) {
    for ( uint32_t r = 0; r < exp->n_ranges; r++ ) {
        if ( ( k >= exp->range_a[r] ) && ( k < exp->range_b[r] ) ) return true;
    };
    return false;
}


/**
 * @brief Ověří nový dokument (z upravené kopie) proti původnímu a očekávání.
 *
 * @param old Původní dokument (před úpravou; u Format a Create se z něj nic nebere).
 * @param nw Nový dokument po mzdsk_qd_doc_refresh().
 * @param exp Očekávání.
 * @return true = výsledek odpovídá.
 */
static bool mzdsk_qd_verify ( const st_MZDSK_QD_DOC *old, const st_MZDSK_QD_DOC *nw, const st_MZDSK_QD_EXPECT *exp ) {
    if ( !nw->img.data || ( nw->img.format != exp->format ) || !nw->dir_ok ) return false;
    if ( nw->dir.n_entries != exp->n_entries ) return false;

    if ( exp->clean ) {
        if ( !mzdsk_qd_doc_is_clean ( nw ) ) return false;
    } else {
        /* nenaformátovaný obraz: stopa samé nuly, nález bez bloku s počtem */
        uint32_t tsize;
        const uint8_t *track = qd_image_track ( &nw->img, &tsize );
        if ( !track ) return false;
        for ( uint32_t k = 0; k < tsize; k++ ) {
            if ( track[k] ) return false;
        };
        if ( !nw->findings.n[MZDSK_QD_F_NO_COUNT] || mzdsk_qd_doc_is_clean ( nw ) ) return false;
    };

    for ( uint32_t i = 0; i < exp->n_entries; i++ ) {
        const uint8_t *nh, *nb;
        uint32_t nl;
        if ( !mzdsk_qd_entry_raw ( nw, i, &nh, &nb, &nl ) ) return false;
        const st_QD_DIR_ENTRY *ne = &nw->dir.entries[i];
        if ( exp->map[i] == MZDSK_QD_MAP_TARGET ) {
            if ( 0 != memcmp ( nh, exp->target_hdr, QD_HEADER_SIZE ) ) return false;
            if ( nl != exp->target_len ) return false;
            if ( nl && ( 0 != memcmp ( nb, exp->target_body, nl ) ) ) return false;
            if ( ( ne->body_flag != QD_FLAG_BODY ) || ( ne->flags != exp->target_flags ) ) return false;
        } else {
            const uint8_t *oh, *ob;
            uint32_t ol;
            if ( !mzdsk_qd_entry_raw ( old, exp->map[i], &oh, &ob, &ol ) ) return false;
            const st_QD_DIR_ENTRY *oe = &old->dir.entries[exp->map[i]];
            if ( 0 != memcmp ( nh, oh, QD_HEADER_SIZE ) ) return false;
            if ( ( nl != ol ) || ( nl && ( 0 != memcmp ( nb, ob, nl ) ) ) ) return false;
            if ( ( ne->body_flag != oe->body_flag ) || ( ne->flags != oe->flags ) ) return false;
        };
    };

    if ( exp->cmp_bytes ) {
        if ( nw->img.size < old->img.size ) return false;
        if ( !exp->size_may_grow && ( nw->img.size != old->img.size ) ) return false;
        for ( uint32_t k = 0; k < nw->img.size; k++ ) {
            if ( mzdsk_qd_in_range ( exp, k ) ) continue;
            if ( k >= old->img.size ) return false;
            if ( nw->img.data[k] != old->img.data[k] ) return false;
        };
    };
    return true;
}


en_MZDSK_QD_RES mzdsk_qd_lib_fail ( st_MZDSK_QD_DOC *doc, en_QD_ERROR err ) {
    if ( err == QD_ERROR_EXISTS ) return MZDSK_QD_ERR_EXISTS;
    if ( err == QD_ERROR_NOT_FOUND ) return MZDSK_QD_ERR_INDEX;
    doc->lib_err = err;
    return MZDSK_QD_ERR_LIB;
}


en_MZDSK_QD_RES mzdsk_qd_work_copy ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work ) {
    en_QD_ERROR err = qd_image_from_buffer ( work, doc->img.format, doc->img.data, doc->img.size );
    if ( err != QD_OK ) return mzdsk_qd_lib_fail ( doc, err );
    return MZDSK_QD_OK;
}


void mzdsk_qd_clear_ff_tail ( const st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work ) {
    if ( work->format != QD_FORMAT_MZQ ) return;
    uint32_t size;
    uint8_t *track = qd_image_track ( work, &size );
    uint32_t end = doc->dir.layout.blocks[doc->dir.layout.n_blocks - 1].end;
    while ( ( size > end ) && ( track[size - 1] == 0xFF ) ) track[--size] = 0x00;
}


en_MZDSK_QD_RES mzdsk_qd_commit ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work, const st_MZDSK_QD_EXPECT *exp,
                                  uint32_t revision ) {
    mzdsk_qd_test_hook_apply ( work );

    st_MZDSK_QD_DOC tmp;
    memset ( &tmp, 0, sizeof ( tmp ) );
    tmp.img = *work;
    memset ( work, 0, sizeof ( *work ) );
    if ( MZDSK_QD_OK != mzdsk_qd_doc_refresh ( &tmp ) ) {
        doc->lib_err = tmp.lib_err;
        mzdsk_qd_doc_free ( &tmp );
        return MZDSK_QD_ERR_LIB;
    };
    if ( !mzdsk_qd_verify ( doc, &tmp, exp ) ) {
        mzdsk_qd_doc_free ( &tmp );
        return MZDSK_QD_ERR_VERIFY;
    };
    mzdsk_qd_doc_free ( doc );
    *doc = tmp;
    doc->revision = revision;
    return MZDSK_QD_OK;
}


void mzdsk_qd_expect_count_range ( st_MZDSK_QD_EXPECT *exp, const st_MZDSK_QD_DOC *doc ) {
    uint32_t base = mzdsk_qd_track_base ( &doc->img );
    const st_QD_BLOCK *cb = &doc->dir.layout.blocks[0];
    exp->range_a[exp->n_ranges] = base + cb->payload_offset;
    exp->range_b[exp->n_ranges] = base + cb->end;
    exp->n_ranges++;
}


/* ------------------------------------------------------------------------
 * Put a Get
 * ------------------------------------------------------------------------ */


/**
 * @brief Společná část Put: přidá soubor s hlavičkou a tělem a výsledek ověří.
 *
 * @param doc Dokument.
 * @param hdr Hlavička (`name_override` ověřil volající; prázdné jméno odmítne tato funkce).
 * @param body Tělo.
 * @param len Délka těla.
 * @return Jako mzdsk_qd_put_entry().
 */
static en_MZDSK_QD_RES mzdsk_qd_put_common ( st_MZDSK_QD_DOC *doc, const st_QD_FILE_HEADER *hdr,
                                             const uint8_t *body, uint32_t len ) {
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !hdr || ( !body && len ) || ( hdr->fsize != len ) ) {
        doc->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    /* prázdné jméno (0Dh hned na začátku) se nezapíše, ať přijde z MZF, nebo z hlavičky QD */
    if ( hdr->fname[0] == MZDSK_QD_NAME_TERMINATOR ) return MZDSK_QD_ERR_NAME;
    if ( qd_dir_find ( &doc->dir, hdr->fname ) >= 0 ) return MZDSK_QD_ERR_EXISTS;

    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res != MZDSK_QD_OK ) return res;
    en_QD_ERROR err = qd_dir_add ( &work, hdr, body, len, 0, 0 );
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        return mzdsk_qd_lib_fail ( doc, err );
    };

    uint32_t n = doc->dir.n_entries;
    uint32_t map[QD_DIR_FILES_MAX + 1];
    for ( uint32_t i = 0; i < n; i++ ) map[i] = i;
    map[n] = MZDSK_QD_MAP_TARGET;
    uint8_t thdr[QD_HEADER_SIZE];
    qd_file_header_encode ( hdr, thdr );

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = n + 1;
    exp.map = map;
    exp.target_hdr = thdr;
    exp.target_body = body;
    exp.target_len = len;
    exp.target_flags = 0;
    exp.cmp_bytes = true;
    exp.size_may_grow = ( doc->img.format == QD_FORMAT_MZQ );
    mzdsk_qd_expect_count_range ( &exp, doc );
    /* nový soubor se píše od konce posledního souboru (qd_dir_add(), st_QD_DIR_SPACE::used) */
    const st_QD_BLOCK *last = &doc->dir.layout.blocks[doc->dir.layout.count];
    exp.range_a[exp.n_ranges] = mzdsk_qd_track_base ( &doc->img ) + last->end + last->post_sync;
    exp.range_b[exp.n_ranges] = MZDSK_QD_RANGE_END;
    exp.n_ranges++;

    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


en_MZDSK_QD_RES mzdsk_qd_put_mzf ( st_MZDSK_QD_DOC *doc, const st_MZF *mzf, en_QD_CONV conv,
                                   const uint8_t *name_override ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !mzf ) {
        doc->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    uint32_t len = mzf->header.fsize;
    if ( ( len && !mzf->body ) || ( mzf->body_size < len ) ) {
        doc->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    st_QD_FILE_HEADER hdr;
    qd_file_header_from_mzf ( &mzf->header, conv, &hdr );
    if ( name_override ) {
        if ( !mzdsk_qd_name_valid ( name_override ) ) return MZDSK_QD_ERR_NAME;
        memcpy ( hdr.fname, name_override, MZDSK_QD_NAME_SIZE );
    };
    return mzdsk_qd_put_common ( doc, &hdr, mzf->body, len );
}


en_MZDSK_QD_RES mzdsk_qd_put_entry ( st_MZDSK_QD_DOC *doc, const st_QD_FILE_HEADER *hdr,
                                     const uint8_t *body, uint32_t len ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    return mzdsk_qd_put_common ( doc, hdr, body, len );
}


/**
 * @brief Společné kontroly Get: platný výpis, index, příznaky položky.
 * @param doc Dokument.
 * @param index Pořadí souboru.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX; MZDSK_QD_ERR_ENTRY_DAMAGED.
 */
static en_MZDSK_QD_RES mzdsk_qd_get_check ( const st_MZDSK_QD_DOC *doc, uint32_t index ) {
    if ( !doc->img.data || !doc->dir_ok || ( index >= doc->dir.n_entries ) ) return MZDSK_QD_ERR_INDEX;
    if ( doc->dir.entries[index].flags ) return MZDSK_QD_ERR_ENTRY_DAMAGED;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_get_mzf ( const st_MZDSK_QD_DOC *doc, uint32_t index, st_MZF **mzf ) {
    if ( !doc || !mzf ) return MZDSK_QD_ERR_LIB;
    en_MZDSK_QD_RES res = mzdsk_qd_get_check ( doc, index );
    if ( res != MZDSK_QD_OK ) return res;
    st_MZF *out = NULL;
    if ( QD_OK != qd_dir_read_mzf ( &doc->img, &doc->dir, index, &out ) ) return MZDSK_QD_ERR_LIB;
    *mzf = out;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_get_entry ( const st_MZDSK_QD_DOC *doc, uint32_t index, st_QD_FILE_HEADER *hdr,
                                     uint8_t **body, uint32_t *len ) {
    if ( !doc || !hdr || !body || !len ) return MZDSK_QD_ERR_LIB;
    en_MZDSK_QD_RES res = mzdsk_qd_get_check ( doc, index );
    if ( res != MZDSK_QD_OK ) return res;
    const uint8_t *data;
    uint32_t dlen;
    if ( QD_OK != qd_dir_body ( &doc->img, &doc->dir, index, &data, &dlen ) ) return MZDSK_QD_ERR_LIB;
    uint8_t *copy = malloc ( dlen ? dlen : 1 );
    if ( !copy ) return MZDSK_QD_ERR_LIB;
    if ( dlen ) memcpy ( copy, data, dlen );
    *hdr = doc->dir.entries[index].hdr;
    *body = copy;
    *len = dlen;
    return MZDSK_QD_OK;
}


void mzdsk_qd_mzf_header_encode ( const st_MZF_HEADER *hdr, uint8_t *out ) {
    memset ( out, 0, MZF_HEADER_SIZE );
    out[0] = hdr->ftype;
    memcpy ( &out[1], &hdr->fname, MZF_FNAME_FULL_LENGTH );
    out[18] = ( uint8_t ) ( hdr->fsize & 0xFF );
    out[19] = ( uint8_t ) ( hdr->fsize >> 8 );
    out[20] = ( uint8_t ) ( hdr->fstrt & 0xFF );
    out[21] = ( uint8_t ) ( hdr->fstrt >> 8 );
    out[22] = ( uint8_t ) ( hdr->fexec & 0xFF );
    out[23] = ( uint8_t ) ( hdr->fexec >> 8 );
    memcpy ( &out[24], hdr->cmnt, MZF_CMNT_LENGTH );
}


en_MZDSK_QD_RES mzdsk_qd_get_to_file ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *path_utf8 ) {
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !path_utf8 || !path_utf8[0] ) {
        errno = EINVAL;
        return MZDSK_QD_ERR_IO;
    };
    st_MZF *mzf = NULL;
    en_MZDSK_QD_RES res = mzdsk_qd_get_mzf ( doc, index, &mzf );
    if ( res != MZDSK_QD_OK ) return res;

    /* MZF: hlavička 128 B, potom tělo */
    uint8_t hdr[MZF_HEADER_SIZE];
    mzdsk_qd_mzf_header_encode ( &mzf->header, hdr );
    size_t body = mzf->header.fsize;
    if ( body > mzf->body_size ) body = mzf->body_size;

    int rc = mzdsk_qd_fs_write_replace ( path_utf8, hdr, sizeof ( hdr ), mzf->body, body );
    int e = errno;
    mzf_free ( mzf );
    errno = e;
    return ( rc == 0 ) ? MZDSK_QD_OK : MZDSK_QD_ERR_IO;
}


/* ------------------------------------------------------------------------
 * Rename a Properties
 * ------------------------------------------------------------------------ */


/**
 * @brief Přepíše hlavičku souboru na kopii a ověří, že se změnil jen blok cílové hlavičky.
 *
 * @param doc Čistý dokument; index a jméno už ověřené.
 * @param index Pořadí souboru.
 * @param hdr Nová hlavička (celá, jak se má zapsat).
 * @param rename true = zapsat qd_dir_rename() (jen jméno), false = qd_dir_set_header().
 * @return Jako mzdsk_qd_set_header().
 */
static en_MZDSK_QD_RES mzdsk_qd_rewrite_header ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr,
                                                 bool rename ) {
    const uint8_t *oh, *ob;
    uint32_t ol;
    if ( !mzdsk_qd_entry_raw ( doc, index, &oh, &ob, &ol ) ) return MZDSK_QD_ERR_ENTRY_DAMAGED;

    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res != MZDSK_QD_OK ) return res;
    en_QD_ERROR err = rename ? qd_dir_rename ( &work, index, hdr->fname, 0 )
                             : qd_dir_set_header ( &work, index, hdr, 0 );
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        return mzdsk_qd_lib_fail ( doc, err );
    };

    uint32_t n = doc->dir.n_entries;
    uint32_t map[QD_DIR_FILES_MAX];
    for ( uint32_t i = 0; i < n; i++ ) map[i] = i;
    map[index] = MZDSK_QD_MAP_TARGET;
    uint8_t thdr[QD_HEADER_SIZE];
    qd_file_header_encode ( hdr, thdr );

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = n;
    exp.map = map;
    exp.target_hdr = thdr;
    exp.target_body = ob;
    exp.target_len = ol;
    exp.target_flags = doc->dir.entries[index].flags;
    exp.cmp_bytes = true;
    exp.size_may_grow = false;
    /* data hlavičky a konec bloku (u QDF nové CRC) */
    const st_QD_BLOCK *hb = &doc->dir.layout.blocks[doc->dir.entries[index].header_block];
    uint32_t base = mzdsk_qd_track_base ( &doc->img );
    exp.range_a[0] = base + hb->payload_offset;
    exp.range_b[0] = base + hb->end;
    exp.n_ranges = 1;

    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


/**
 * @brief Ověří nové jméno souboru `index`: platné a nemá ho jiný soubor.
 * @param doc Dokument s platným výpisem.
 * @param index Pořadí souboru.
 * @param name Nové jméno.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NAME; MZDSK_QD_ERR_EXISTS.
 */
static en_MZDSK_QD_RES mzdsk_qd_check_new_name ( const st_MZDSK_QD_DOC *doc, uint32_t index, const uint8_t *name ) {
    if ( !mzdsk_qd_name_valid ( name ) ) return MZDSK_QD_ERR_NAME;
    int found = qd_dir_find ( &doc->dir, name );
    if ( ( found >= 0 ) && ( ( uint32_t ) found != index ) ) return MZDSK_QD_ERR_EXISTS;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_rename ( st_MZDSK_QD_DOC *doc, uint32_t index, const uint8_t name[17] ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( index >= doc->dir.n_entries ) return MZDSK_QD_ERR_INDEX;
    en_MZDSK_QD_RES res = mzdsk_qd_check_new_name ( doc, index, name );
    if ( res != MZDSK_QD_OK ) return res;
    st_QD_FILE_HEADER hdr = doc->dir.entries[index].hdr;
    memcpy ( hdr.fname, name, MZDSK_QD_NAME_SIZE );
    return mzdsk_qd_rewrite_header ( doc, index, &hdr, true );
}


en_MZDSK_QD_RES mzdsk_qd_set_header ( st_MZDSK_QD_DOC *doc, uint32_t index, const st_QD_FILE_HEADER *hdr ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !hdr ) {
        doc->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    if ( index >= doc->dir.n_entries ) return MZDSK_QD_ERR_INDEX;
    const st_QD_FILE_HEADER *cur = &doc->dir.entries[index].hdr;
    if ( hdr->fsize != cur->fsize ) return MZDSK_QD_ERR_VERIFY;
    if ( 0 != memcmp ( hdr->fname, cur->fname, MZDSK_QD_NAME_SIZE ) ) {
        en_MZDSK_QD_RES res = mzdsk_qd_check_new_name ( doc, index, hdr->fname );
        if ( res != MZDSK_QD_OK ) return res;
    };
    return mzdsk_qd_rewrite_header ( doc, index, hdr, false );
}


/* ------------------------------------------------------------------------
 * Delete
 * ------------------------------------------------------------------------ */


en_MZDSK_QD_RES mzdsk_qd_delete ( st_MZDSK_QD_DOC *doc, const uint32_t *indexes, uint32_t n ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !indexes || ( n == 0 ) ) return MZDSK_QD_ERR_INDEX;

    uint32_t total = doc->dir.n_entries;
    bool del[QD_DIR_FILES_MAX];
    memset ( del, 0, sizeof ( del ) );
    uint32_t first = UINT32_MAX;
    for ( uint32_t i = 0; i < n; i++ ) {
        uint32_t x = indexes[i];
        if ( ( x >= total ) || del[x] ) return MZDSK_QD_ERR_INDEX;
        del[x] = true;
        if ( x < first ) first = x;
    };

    st_QD_IMAGE work;
    en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
    if ( res != MZDSK_QD_OK ) return res;
    mzdsk_qd_clear_ff_tail ( doc, &work );
    /* od nejvyššího indexu, aby nižší indexy zůstaly platné */
    for ( uint32_t i = total; i-- > 0; ) {
        if ( !del[i] ) continue;
        en_QD_ERROR err = qd_dir_delete ( &work, i );
        if ( err != QD_OK ) {
            qd_image_free ( &work );
            return mzdsk_qd_lib_fail ( doc, err );
        };
    };

    uint32_t map[QD_DIR_FILES_MAX];
    uint32_t left = 0;
    for ( uint32_t i = 0; i < total; i++ ) {
        if ( !del[i] ) map[left++] = i;
    };

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = left;
    exp.map = map;
    exp.cmp_bytes = true;
    /* zbylé bloky se zapíšou kanonicky; blok MZQ bez mezery je pak o 1 B delší a obraz může narůst */
    exp.size_may_grow = ( doc->img.format == QD_FORMAT_MZQ );
    mzdsk_qd_expect_count_range ( &exp, doc );
    /* od úseku před hlavičkou prvního smazaného souboru se stopa přepisuje (qd_dir_delete()) */
    const st_QD_BLOCK *hb = &doc->dir.layout.blocks[doc->dir.entries[first].header_block];
    exp.range_a[exp.n_ranges] = mzdsk_qd_track_base ( &doc->img ) + hb->gap_start;
    exp.range_b[exp.n_ranges] = MZDSK_QD_RANGE_END;
    exp.n_ranges++;

    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


/* ------------------------------------------------------------------------
 * Format a Create
 * ------------------------------------------------------------------------ */


/**
 * @brief Zjistí, zda by qd_dir_format() nad obrazem nedal čistý výsledek kvůli délce nebo hlavičce (rozhodnutí R-E).
 *
 * qd_dir_format() zachová délku MZQ (doplní nulami) a 16 B hlavičky QDF.
 * Výsledek pak není čistý, když je MZQ delší než QD_MZQ_MAX_SIZE, nebo když
 * bajty 11 až 15 hlavičky QDF nejsou QD_QDF_RESERVED_BYTE (nález
 * MZDSK_QD_F_SIZE_NONSTD). Nestandardní délku QDF opraví qd_dir_format() sám.
 *
 * @param img Obraz.
 * @return true = formátovat novým standardním obrazem místo qd_dir_format().
 */
static bool mzdsk_qd_format_needs_new ( const st_QD_IMAGE *img ) {
    if ( img->format == QD_FORMAT_MZQ ) return img->size > QD_MZQ_MAX_SIZE;
    if ( img->format == QD_FORMAT_QDF ) {
        if ( img->size < QD_QDF_HEADER_SIZE ) return true;
        for ( uint32_t i = QD_QDF_SIGNATURE_SIZE; i < QD_QDF_HEADER_SIZE; i++ ) {
            if ( img->data[i] != QD_QDF_RESERVED_BYTE ) return true;
        };
    };
    return false;
}


en_MZDSK_QD_RES mzdsk_qd_format ( st_MZDSK_QD_DOC *doc ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !doc->img.data ) {
        doc->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    st_QD_IMAGE work;
    memset ( &work, 0, sizeof ( work ) );
    en_QD_ERROR err;
    if ( mzdsk_qd_format_needs_new ( &doc->img ) ) {
        /* R-E: nový naformátovaný obraz stejného formátu se standardní délkou a hlavičkou (jako Create) */
        if ( doc->img.format == QD_FORMAT_MZQ ) {
            err = qd_mzq_new_formatted ( &work );
        } else {
            err = qd_qdf_new_formatted ( &work );
        };
    } else {
        en_MZDSK_QD_RES res = mzdsk_qd_work_copy ( doc, &work );
        if ( res != MZDSK_QD_OK ) return res;
        err = qd_dir_format ( &work );
    };
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        return mzdsk_qd_lib_fail ( doc, err );
    };

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = doc->img.format;
    exp.clean = true;
    exp.n_entries = 0;
    return mzdsk_qd_commit ( doc, &work, &exp, doc->revision + 1 );
}


en_MZDSK_QD_RES mzdsk_qd_create ( st_MZDSK_QD_DOC *doc, en_QD_FORMAT format, bool blank ) {
    mzdsk_qd_test_hook_take ();
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    st_QD_IMAGE work;
    memset ( &work, 0, sizeof ( work ) );
    en_QD_ERROR err;
    if ( format == QD_FORMAT_QDF ) {
        err = blank ? qd_qdf_new_blank ( &work ) : qd_qdf_new_formatted ( &work );
    } else if ( format == QD_FORMAT_MZQ ) {
        err = blank ? qd_mzq_new_blank ( &work, QD_MZQ_FORMATTED_SIZE ) : qd_mzq_new_formatted ( &work );
    } else {
        err = QD_ERROR_ARG;
    };
    if ( err != QD_OK ) {
        qd_image_free ( &work );
        doc->lib_err = err;
        return MZDSK_QD_ERR_LIB;
    };

    st_MZDSK_QD_EXPECT exp;
    memset ( &exp, 0, sizeof ( exp ) );
    exp.format = format;
    exp.clean = !blank;
    exp.n_entries = 0;
    uint32_t revision = doc->img.data ? doc->revision + 1 : 0;
    return mzdsk_qd_commit ( doc, &work, &exp, revision );
}
