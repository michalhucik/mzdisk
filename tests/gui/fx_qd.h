/**
 * @file fx_qd.h
 * @brief Pomocné funkce GUI testů: dokumenty a soubory obrazů Quick Disku vytvořené v testu.
 *
 * Obrazy vznikají knihovnou mzdsk_qd (mzdsk_qd_create(), mzdsk_qd_put_mzf())
 * nebo zapisovačem knihovny qd (chráněný blok za rozsahem počtu, jako
 * `test_qd_not_clean_protected` v tests/libs/test_mzdsk_qd.c); na disk je
 * zapíše mzdsk_qd_save_image(). Žádná externí data.
 *
 * Funkce jsou `static inline`, aby hlavičku šlo vložit do více testů
 * bez varování o nepoužitých funkcích.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_TEST_FX_QD_H
#define MZDISK_TEST_FX_QD_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libs/qd/qd.h"
#include "libs/mzf/mzf.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "libs/generic_driver/generic_driver.h"


/**
 * @brief Přidá do dokumentu soubor typu 01h s ASCII jménem a tělem podle semínka.
 *
 * @param doc  Dokument (čistý obraz).
 * @param name Jméno (ASCII, nejvýš 16 znaků).
 * @param len  Délka těla.
 * @param seed Semínko obsahu těla.
 * @return Výsledek mzdsk_qd_put_mzf(); MZDSK_QD_ERR_LIB při selhání alokace.
 */
static inline en_MZDSK_QD_RES fx_qd_put ( st_MZDSK_QD_DOC *doc, const char *name, uint32_t len, uint8_t seed )
{
    st_MZF mzf;
    memset ( &mzf, 0, sizeof ( mzf ) );
    mzf.header.ftype = 0x01;
    memset ( mzf.header.fname.name, MZF_FNAME_TERMINATOR, sizeof ( mzf.header.fname.name ) );
    memcpy ( mzf.header.fname.name, name, strlen ( name ) );
    mzf.header.fname.terminator = MZF_FNAME_TERMINATOR;
    mzf.header.fsize = (uint16_t) len;
    mzf.header.fstrt = 0x1200;
    mzf.header.fexec = 0x1200;
    mzf.body = (uint8_t *) malloc ( len ? len : 1 );
    if ( !mzf.body ) return MZDSK_QD_ERR_LIB;
    for ( uint32_t i = 0; i < len; i++ ) mzf.body[i] = (uint8_t) ( i * 7 + seed );
    mzf.body_size = len;
    const en_MZDSK_QD_RES res = mzdsk_qd_put_mzf ( doc, &mzf, QD_CONV_PLAIN, NULL );
    free ( mzf.body );
    return res;
}


/**
 * @brief Vytvoří naformátovaný dokument se zadaným počtem souborů ("FILE0", "FILE1", ...; tělo 100 B).
 *
 * @param doc     Výstup; vynulovaný nebo uvolněný dokument.
 * @param qdf     true = QDF, false = MZQ.
 * @param n_files Počet souborů (0 až 9).
 * @return true = dokument je čistý a má @p n_files souborů.
 * @post Při false může být dokument částečně naplněný; uvolní ho mzdsk_qd_doc_free().
 */
static inline bool fx_qd_make_doc ( st_MZDSK_QD_DOC *doc, bool qdf, int n_files )
{
    memset ( doc, 0, sizeof ( *doc ) );
    if ( mzdsk_qd_create ( doc, qdf ? QD_FORMAT_QDF : QD_FORMAT_MZQ, false ) != MZDSK_QD_OK ) return false;
    for ( int i = 0; i < n_files; i++ ) {
        char name[16];
        snprintf ( name, sizeof ( name ), "FILE%d", i );
        if ( fx_qd_put ( doc, name, 100, (uint8_t) i ) != MZDSK_QD_OK ) return false;
    }
    return mzdsk_qd_doc_is_clean ( doc ) && doc->dir.n_entries == (uint32_t) n_files;
}


/**
 * @brief Vytvoří čisté MZQ se soubory "FILE0", "FILE0" a "FILE2" (dva stejného jména; tělo 100 B, semínka 0 až 2).
 *
 * Model stejné jméno podruhé nezapíše, proto se přepíše znak jména přímo v obrazu (MZQ nemá CRC).
 *
 * @param doc Výstup; vynulovaný nebo uvolněný dokument.
 * @return true = dokument je čistý a má tři soubory.
 */
static inline bool fx_qd_make_dup_names ( st_MZDSK_QD_DOC *doc )
{
    st_MZDSK_QD_DOC tmp;
    if ( !fx_qd_make_doc ( &tmp, false, 3 ) ) return false;
    for ( uint32_t i = 0; i + 5 < tmp.img.size; i++ ) {
        if ( memcmp ( tmp.img.data + i, "FILE1", 5 ) == 0 ) tmp.img.data[i + 4] = '0';
    }
    memset ( doc, 0, sizeof ( *doc ) );
    const en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, QD_FORMAT_MZQ, tmp.img.data, tmp.img.size );
    mzdsk_qd_doc_free ( &tmp );
    return res == MZDSK_QD_OK && mzdsk_qd_doc_is_clean ( doc ) && doc->dir.n_entries == 3
           && memcmp ( doc->dir.entries[1].hdr.fname, "FILE0", 5 ) == 0;
}


/**
 * @brief Vytvoří MZQ s počtem 0 a jedním chráněným blokem za ním (výpis platný, nález PROTECTED, místo omezené blokem 1).
 *
 * @param doc Výstup; vynulovaný nebo uvolněný dokument.
 * @return true = dokument vznikl (dir_ok, 0 souborů, nález MZDSK_QD_F_PROTECTED).
 */
static inline bool fx_qd_make_protected ( st_MZDSK_QD_DOC *doc )
{
    memset ( doc, 0, sizeof ( *doc ) );
    st_QD_WRITER w;
    if ( qd_writer_begin ( &w, QD_FORMAT_MZQ, 0 ) != QD_OK ) return false;
    qd_writer_count ( &w, QD_MARKER, 0 );
    /* příznak 07h, délka 3, data: blok s platným koncem, který není vzor */
    static const uint8_t body[6] = { 0x07, 0x03, 0x00, 0x01, 0x02, 0x03 };
    qd_writer_raw ( &w, QD_MARKER, body, sizeof ( body ) );
    st_QD_IMAGE img;
    if ( qd_writer_finish ( &w, 2000, &img ) != QD_OK ) return false;
    const en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, QD_FORMAT_MZQ, img.data, img.size );
    qd_image_free ( &img );
    return res == MZDSK_QD_OK && doc->dir_ok && doc->dir.n_entries == 0
           && doc->findings.n[MZDSK_QD_F_PROTECTED] > 0;
}


/**
 * @brief Zapíše obraz dokumentu do souboru (nový i existující).
 *
 * @param doc  Dokument s daty.
 * @param path Cílová cesta (UTF-8).
 * @return true = zapsáno.
 * @note Obnovovací kopii po selhání nechá na disku (generic_driver_rescue_forget()).
 */
static inline bool fx_qd_write ( const st_MZDSK_QD_DOC *doc, const char *path )
{
    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    const en_MZDSK_QD_RES res = mzdsk_qd_save_image ( &doc->img, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    generic_driver_rescue_forget ( &rescue );
    return res == MZDSK_QD_OK;
}


/**
 * @brief Načte celý soubor do paměti.
 *
 * @param path Cesta (UTF-8, i mimo ASCII na Windows).
 * @param[out] size Délka.
 * @return Alokovaná data (uvolní volající free()), nebo NULL.
 */
static inline uint8_t *fx_qd_read_file ( const char *path, uint32_t *size )
{
    uint8_t *data = NULL;
    return mzdsk_qd_fs_read_file ( path, UINT32_MAX, &data, size ) == 0 ? data : NULL;
}

#endif /* MZDISK_TEST_FX_QD_H */
