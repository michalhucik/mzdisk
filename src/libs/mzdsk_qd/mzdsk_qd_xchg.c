/**
 * @file   mzdsk_qd_xchg.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: import a export souborů MZT a Put surových dat.
 *
 * Popis rozhraní je v mzdsk_qd.h, rozhodnutí RB5 a RB6
 * v `devdocs/quick-disk/plan-etapa-b.md`.
 *
 * Import MZT skládá ověřené úpravy mzdsk_qd_put_mzf() a
 * mzdsk_qd_replace_mzf() nad kopií dokumentu (mzdsk_qd_doc_clone())
 * a originál nahradí jednou až na konci, takže selhání kteréhokoli záznamu
 * nechá dokument beze změny.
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


/* ------------------------------------------------------------------------
 * Rozdělení MZT na záznamy
 * ------------------------------------------------------------------------ */


/**
 * @brief Délka těla záznamu podle jeho hlavičky (bajty 12h a 13h, little-endian).
 * @param rec Hlavička záznamu, MZF_HEADER_SIZE bajtů.
 * @return Délka, nejvýš 65 535.
 */
static uint32_t mzdsk_qd_mzt_body_len ( const uint8_t *rec ) {
    return rec[18] | ( ( uint32_t ) rec[19] << 8 );
}


/**
 * @brief Zjistí, zda je záznam hlavička rychlosti UniCMT (typ 00h, jméno CMTSPEED a 0Dh, bez těla).
 *
 * Stejné pravidlo má emulátor mz800new (tmz_mzt_is_cmtspeed()). Typ odlišuje
 * obyčejný prázdný soubor téhož jména.
 *
 * @param rec Hlavička záznamu, MZF_HEADER_SIZE bajtů.
 * @return true = hlavička rychlosti.
 */
static bool mzdsk_qd_mzt_is_speed ( const uint8_t *rec ) {
    static const uint8_t name[9] = { 'C', 'M', 'T', 'S', 'P', 'E', 'E', 'D', MZDSK_QD_NAME_TERMINATOR };
    return ( rec[0] == 0x00 ) && ( 0 == memcmp ( rec + 1, name, sizeof ( name ) ) )
           && ( mzdsk_qd_mzt_body_len ( rec ) == 0 );
}


/**
 * @brief Zjistí, zda je celá hlavička záznamu nulová (výplň, ne soubor).
 * @param rec Hlavička záznamu, MZF_HEADER_SIZE bajtů.
 * @return true = samé nuly.
 */
static bool mzdsk_qd_mzt_is_zero ( const uint8_t *rec ) {
    for ( uint32_t i = 0; i < MZF_HEADER_SIZE; i++ ) {
        if ( rec[i] ) return false;
    };
    return true;
}


/**
 * @brief Projde všechny záznamy, spočítá je a případně zapíše offsety přenášených.
 * @param data Data.
 * @param size Délka.
 * @param offset Výstup offsetů (dost dlouhý), nebo NULL = jen spočítat.
 * @param mzt Výstup: `n` a `skipped_speed` (`offset` se nemění).
 * @return true = data jdou rozdělit beze zbytku a žádný záznam nemá hlavičku ze samých nul.
 */
static bool mzdsk_qd_mzt_walk ( const uint8_t *data, uint32_t size, uint32_t *offset, st_MZDSK_QD_MZT *mzt ) {
    mzt->n = 0;
    mzt->skipped_speed = 0;
    uint32_t len;
    for ( uint32_t p = 0; p < size; p += len ) {
        /* porovnává se se zbytkem dat, takže součet offsetů nepřeteče */
        if ( size - p < MZF_HEADER_SIZE ) return false;
        if ( mzdsk_qd_mzt_is_zero ( data + p ) ) return false;
        len = MZF_HEADER_SIZE + mzdsk_qd_mzt_body_len ( data + p );
        if ( size - p < len ) return false;
        if ( mzdsk_qd_mzt_is_speed ( data + p ) ) {
            mzt->skipped_speed++;
            continue;
        };
        if ( offset ) offset[mzt->n] = p;
        mzt->n++;
    };
    return true;
}


en_MZDSK_QD_RES mzdsk_qd_mzt_parse ( const uint8_t *data, uint32_t size, st_MZDSK_QD_MZT *mzt ) {
    if ( !mzt ) return MZDSK_QD_ERR_LIB;
    memset ( mzt, 0, sizeof ( *mzt ) );
    if ( !data && size ) return MZDSK_QD_ERR_LIB;

    st_MZDSK_QD_MZT tmp;
    memset ( &tmp, 0, sizeof ( tmp ) );
    if ( !mzdsk_qd_mzt_walk ( data, size, NULL, &tmp ) || !tmp.n ) return MZDSK_QD_ERR_FORMAT;
    tmp.offset = malloc ( tmp.n * sizeof ( *tmp.offset ) );
    if ( !tmp.offset ) return MZDSK_QD_ERR_LIB;
    mzdsk_qd_mzt_walk ( data, size, tmp.offset, &tmp );
    *mzt = tmp;
    return MZDSK_QD_OK;
}


void mzdsk_qd_mzt_free ( st_MZDSK_QD_MZT *mzt ) {
    if ( !mzt ) return;
    free ( mzt->offset );
    memset ( mzt, 0, sizeof ( *mzt ) );
}


/* ------------------------------------------------------------------------
 * Import MZT
 * ------------------------------------------------------------------------ */


/**
 * @brief Rozpracovaný import MZT.
 *
 * Invariant: soubory kopie od indexu `base` přidal import. Pořadí dřívějších
 * souborů se importem nemění, takže indexy v `replaced` platí do konce.
 */
typedef struct st_MZDSK_QD_IMPORT {
    st_MZDSK_QD_DOC work;               /**< kopie dokumentu, vlastní ji import */
    uint32_t base;                      /**< počet souborů před importem */
    bool replaced[QD_DIR_FILES_MAX];    /**< původní soubory, které import už nahradil */
    en_QD_CONV conv;                    /**< převod typu */
} st_MZDSK_QD_IMPORT;


/**
 * @brief Nahradí soubor stejného jména, pokud je jediný a nezapsal ho tento import.
 * @param im Import.
 * @param found První soubor toho jména v kopii.
 * @param mzf Záznam.
 * @return Jako mzdsk_qd_replace_mzf(); MZDSK_QD_ERR_EXISTS, když nahradit nejde.
 */
static en_MZDSK_QD_RES mzdsk_qd_import_replace ( st_MZDSK_QD_IMPORT *im, uint32_t found, const st_MZF *mzf ) {
    if ( ( found >= im->base ) || im->replaced[found] ) return MZDSK_QD_ERR_EXISTS;
    /* další soubor téhož jména: hledá se stejným pravidlem ve zbytku výpisu */
    st_QD_DIR rest = im->work.dir;
    rest.entries += found + 1;
    rest.n_entries -= found + 1;
    if ( qd_dir_find ( &rest, ( const uint8_t* ) &mzf->header.fname ) >= 0 ) return MZDSK_QD_ERR_EXISTS;
    en_MZDSK_QD_RES res = mzdsk_qd_replace_mzf ( &im->work, found, mzf, im->conv );
    if ( res == MZDSK_QD_OK ) im->replaced[found] = true;
    return res;
}


/**
 * @brief Provede jeden záznam nad kopií podle jeho akce (ne MZDSK_QD_ITEM_SKIP) a zapíše ho do zprávy.
 * @param im Import.
 * @param mzf Záznam.
 * @param act Akce.
 * @param rep Zpráva.
 * @return Jako mzdsk_qd_put_mzt(), `lib_err` nese kopie.
 */
static en_MZDSK_QD_RES mzdsk_qd_import_item ( st_MZDSK_QD_IMPORT *im, const st_MZF *mzf, en_MZDSK_QD_ITEM act,
                                              st_MZDSK_QD_MZT_REPORT *rep ) {
    const uint8_t *name = ( const uint8_t* ) &mzf->header.fname;
    int found = qd_dir_find ( &im->work.dir, name );
    bool replace = ( act == MZDSK_QD_ITEM_REPLACE ) && ( found >= 0 );
    en_MZDSK_QD_RES res;
    if ( replace ) {
        res = mzdsk_qd_import_replace ( im, ( uint32_t ) found, mzf );
    } else if ( ( act == MZDSK_QD_ITEM_RENAME ) && ( found >= 0 ) ) {
        uint8_t free_name[MZDSK_QD_NAME_SIZE];
        res = mzdsk_qd_name_auto_rename ( &im->work, name, free_name );
        if ( res == MZDSK_QD_OK ) res = mzdsk_qd_put_mzf ( &im->work, mzf, im->conv, free_name );
    } else {
        res = mzdsk_qd_put_mzf ( &im->work, mzf, im->conv, NULL );
    };
    if ( res != MZDSK_QD_OK ) return res;

    if ( replace ) {
        rep->replaced++;
    } else {
        rep->added++;
    };
    for ( uint32_t i = QD_HEADER_CMNT_SIZE; i < MZF_CMNT_LENGTH; i++ ) {
        if ( !mzf->header.cmnt[i] ) continue;
        rep->lost_comment++;
        break;
    };
    return MZDSK_QD_OK;
}


/**
 * @brief Provede všechny záznamy MZT nad kopií.
 * @param im Import s připravenou kopií.
 * @param data Data MZT (jen se čtou).
 * @param mzt Záznamy z mzdsk_qd_mzt_parse() nad týmiž daty.
 * @param act Akce (smí být NULL = samé PUT).
 * @param rep Zpráva; při chybě je v `failed_record` záznam, který selhal.
 * @return Jako mzdsk_qd_put_mzt(), `lib_err` nese kopie.
 */
static en_MZDSK_QD_RES mzdsk_qd_import_all ( st_MZDSK_QD_IMPORT *im, const uint8_t *data, const st_MZDSK_QD_MZT *mzt,
                                             const en_MZDSK_QD_ITEM *act, st_MZDSK_QD_MZT_REPORT *rep ) {
    for ( uint32_t i = 0; i < mzt->n; i++ ) {
        en_MZDSK_QD_ITEM a = act ? act[i] : MZDSK_QD_ITEM_PUT;
        en_MZDSK_QD_RES res;
        switch ( a ) {
            case MZDSK_QD_ITEM_SKIP:
                rep->skipped++;
                continue;
            case MZDSK_QD_ITEM_PUT:
            case MZDSK_QD_ITEM_RENAME:
            case MZDSK_QD_ITEM_REPLACE: {
                const uint8_t *rec = data + mzt->offset[i];
                st_MZF mzf;
                memcpy ( &mzf.header, rec, MZF_HEADER_SIZE );
                mzf_header_items_correction ( &mzf.header );
                /* úpravy berou const st_MZF a tělo jen čtou */
                mzf.body = ( uint8_t* ) rec + MZF_HEADER_SIZE;
                mzf.body_size = mzf.header.fsize;
                res = mzdsk_qd_import_item ( im, &mzf, a, rep );
                break;
            }
            default:
                res = mzdsk_qd_lib_fail ( &im->work, QD_ERROR_ARG );
                break;
        };
        if ( res != MZDSK_QD_OK ) {
            rep->failed_record = i;
            return res;
        };
    };
    return MZDSK_QD_OK;
}


/**
 * @brief Vlastní import bez obsluhy testovacího háčku.
 * @param doc Dokument (ne NULL).
 * @param data Data MZT.
 * @param size Délka.
 * @param conv Převod typu.
 * @param act Akce (smí být NULL).
 * @param rep Zpráva s nulovými počty a `failed_record` UINT32_MAX; při chybě mohou být počty nenulové.
 * @return Jako mzdsk_qd_put_mzt().
 */
static en_MZDSK_QD_RES mzdsk_qd_import ( st_MZDSK_QD_DOC *doc, const uint8_t *data, uint32_t size, en_QD_CONV conv,
                                         const en_MZDSK_QD_ITEM *act, st_MZDSK_QD_MZT_REPORT *rep ) {
    if ( !mzdsk_qd_doc_is_clean ( doc ) ) return MZDSK_QD_ERR_NOT_CLEAN;
    if ( !data && size ) return mzdsk_qd_lib_fail ( doc, QD_ERROR_ARG );
    st_MZDSK_QD_MZT mzt;
    en_MZDSK_QD_RES res = mzdsk_qd_mzt_parse ( data, size, &mzt );
    if ( res == MZDSK_QD_ERR_LIB ) return mzdsk_qd_lib_fail ( doc, QD_ERROR_ALLOC );
    if ( res != MZDSK_QD_OK ) return res;

    st_MZDSK_QD_IMPORT im;
    memset ( &im, 0, sizeof ( im ) );
    im.base = doc->dir.n_entries;
    im.conv = conv;
    if ( MZDSK_QD_OK != mzdsk_qd_doc_clone ( doc, &im.work ) ) {
        mzdsk_qd_mzt_free ( &mzt );
        return mzdsk_qd_lib_fail ( doc, QD_ERROR_ALLOC );
    };
    res = mzdsk_qd_import_all ( &im, data, &mzt, act, rep );
    mzdsk_qd_mzt_free ( &mzt );
    if ( res != MZDSK_QD_OK ) {
        if ( res == MZDSK_QD_ERR_LIB ) doc->lib_err = im.work.lib_err;
        mzdsk_qd_doc_free ( &im.work );
        return res;
    };
    if ( !rep->added && !rep->replaced ) {
        mzdsk_qd_doc_free ( &im.work );
        return MZDSK_QD_OK;
    };
    im.work.revision = doc->revision + 1;
    mzdsk_qd_doc_free ( doc );
    *doc = im.work;
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_put_mzt ( st_MZDSK_QD_DOC *doc, const uint8_t *data, uint32_t size, en_QD_CONV conv,
                                   const en_MZDSK_QD_ITEM *act, st_MZDSK_QD_MZT_REPORT *rep ) {
    st_MZDSK_QD_MZT_REPORT r;
    memset ( &r, 0, sizeof ( r ) );
    r.failed_record = UINT32_MAX;
    en_MZDSK_QD_RES res = doc ? mzdsk_qd_import ( doc, data, size, conv, act, &r ) : MZDSK_QD_ERR_LIB;
    /* háček převzala první úprava kopie; když k žádné nedošlo, zahodí se tady */
    mzdsk_qd_test_hook_take ();
    if ( res != MZDSK_QD_OK ) {
        uint32_t failed = r.failed_record;
        memset ( &r, 0, sizeof ( r ) );
        r.failed_record = failed;
    };
    if ( rep ) *rep = r;
    return res;
}


/* ------------------------------------------------------------------------
 * Export MZT
 * ------------------------------------------------------------------------ */


/**
 * @brief Ověří výběr souborů pro export a spočítá délku výstupu.
 *
 * Poškozené soubory neodmítá, to dělá až mzdsk_qd_get_mzf().
 *
 * @param doc Dokument.
 * @param indexes Vybrané soubory.
 * @param n Jejich počet.
 * @param sel Výstup: příznak výběru pro každý soubor výpisu (na vstupu samé false).
 * @param size Výstup: délka souboru MZT.
 * @param extra Výstup: počet vybraných souborů s nenulovým bajtem 12h nebo 13h.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX (mimo výpis nebo opakovaný).
 */
static en_MZDSK_QD_RES mzdsk_qd_export_select ( const st_MZDSK_QD_DOC *doc, const uint32_t *indexes, uint32_t n,
                                                bool *sel, size_t *size, uint32_t *extra ) {
    *size = 0;
    *extra = 0;
    for ( uint32_t i = 0; i < n; i++ ) {
        if ( ( indexes[i] >= doc->dir.n_entries ) || sel[indexes[i]] ) return MZDSK_QD_ERR_INDEX;
        sel[indexes[i]] = true;
    };
    for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) {
        if ( !sel[i] ) continue;
        const st_QD_DIR_ENTRY *e = &doc->dir.entries[i];
        *size += MZF_HEADER_SIZE + ( size_t ) e->hdr.fsize;
        if ( e->hdr.extra[0] || e->hdr.extra[1] ) ( *extra )++;
    };
    return MZDSK_QD_OK;
}


en_MZDSK_QD_RES mzdsk_qd_export_mzt ( const st_MZDSK_QD_DOC *doc, const uint32_t *indexes, uint32_t n,
                                      const char *path_utf8, uint32_t *lost_extra ) {
    if ( lost_extra ) *lost_extra = 0;
    if ( !doc ) return MZDSK_QD_ERR_LIB;
    if ( !path_utf8 || !path_utf8[0] ) {
        errno = EINVAL;
        return MZDSK_QD_ERR_IO;
    };
    if ( !indexes || !n || !doc->dir_ok ) return MZDSK_QD_ERR_INDEX;

    /* obraz s neplatným počtem 0FFh má 128 položek, víc než QD_DIR_FILES_MAX */
    bool *sel = calloc ( ( size_t ) doc->dir.n_entries + 1, sizeof ( *sel ) );
    if ( !sel ) return MZDSK_QD_ERR_LIB;
    size_t size;
    uint32_t extra;
    uint8_t *buf = NULL;
    en_MZDSK_QD_RES res = mzdsk_qd_export_select ( doc, indexes, n, sel, &size, &extra );
    if ( res == MZDSK_QD_OK ) {
        buf = malloc ( size );
        if ( !buf ) res = MZDSK_QD_ERR_LIB;
    };
    uint8_t *p = buf;
    for ( uint32_t i = 0; ( res == MZDSK_QD_OK ) && ( i < doc->dir.n_entries ); i++ ) {
        if ( !sel[i] ) continue;
        st_MZF *mzf = NULL;
        res = mzdsk_qd_get_mzf ( doc, i, &mzf );
        if ( res != MZDSK_QD_OK ) break;
        mzdsk_qd_mzf_header_encode ( &mzf->header, p );
        p += MZF_HEADER_SIZE;
        /* u nepoškozeného souboru je délka těla rovná fsize (QD_DIR_F_SIZE_MISMATCH) */
        memcpy ( p, mzf->body, mzf->header.fsize );
        p += mzf->header.fsize;
        mzf_free ( mzf );
    };
    free ( sel );
    if ( res == MZDSK_QD_OK ) {
        if ( 0 != mzdsk_qd_fs_write_replace ( path_utf8, buf, size, NULL, 0 ) ) {
            res = MZDSK_QD_ERR_IO;
        } else if ( lost_extra ) {
            *lost_extra = extra;
        };
    };
    int e = errno;
    free ( buf );
    errno = e;
    return res;
}


/* ------------------------------------------------------------------------
 * Put surových dat
 * ------------------------------------------------------------------------ */


en_MZDSK_QD_RES mzdsk_qd_put_raw ( st_MZDSK_QD_DOC *doc, const uint8_t name[17], uint8_t type, uint16_t start,
                                   uint16_t exec, const uint8_t *data, uint32_t len ) {
    en_MZDSK_QD_RES res = MZDSK_QD_OK;
    if ( !doc ) {
        res = MZDSK_QD_ERR_LIB;
    } else if ( !mzdsk_qd_doc_is_clean ( doc ) ) {
        res = MZDSK_QD_ERR_NOT_CLEAN;
    } else if ( !mzdsk_qd_name_valid ( name ) ) {
        res = MZDSK_QD_ERR_NAME;
    } else if ( len > MZF_MAX_BODY_SIZE ) {
        res = MZDSK_QD_ERR_LIMIT;
    };
    if ( res != MZDSK_QD_OK ) {
        /* háček jinak převezme mzdsk_qd_put_entry() */
        mzdsk_qd_test_hook_take ();
        return res;
    };
    st_QD_FILE_HEADER hdr;
    memset ( &hdr, 0, sizeof ( hdr ) );
    hdr.ftype = type;
    memcpy ( hdr.fname, name, MZDSK_QD_NAME_SIZE );
    hdr.fsize = ( uint16_t ) len;
    hdr.fstrt = start;
    hdr.fexec = exec;
    return mzdsk_qd_put_entry ( doc, &hdr, data, len );
}
