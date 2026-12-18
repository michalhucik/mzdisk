/**
 * @file   test_mzdsk_qd.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Unit testy modelu Quick Disku mzdsk_qd: rozpoznání, dokument, nálezy, operace, převod a uložení.
 *
 * Obrazy skládá test sám: qd_mzq_new_formatted(), qd_qdf_new_formatted(),
 * prázdné obrazy, zapisovač qd_writer_*, přidání souboru qd_dir_add_mzf()
 * a poškození známého bajtu. Soubory na disku vznikají jen v dočasném
 * adresáři z test_make_tmpdir() a test je po sobě smaže.
 *
 * Pravidlo čistého obrazu: `devdocs/quick-disk/design.md` (Bezpečnost úprav),
 * rozhodnutí R3, R-C a R-D v `devdocs/quick-disk/plan.md`.
 *
 * Uložení a Get s cestou v UTF-8 (mzdsk_qd_save_image(), mzdsk_qd_get_to_file(),
 * mzdsk_qd_fs.h) se zkouší v podadresáři s diakritikou; test uložení nastaví
 * locale CRT jako GUI s jazykem "auto" (setlocale ( LC_ALL, "" )) a pak vrátí
 * původní.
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "test_framework.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <locale.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <wchar.h>
#else
#include <sys/stat.h>
#endif

#include "libs/qd/qd.h"
#include "libs/qd/qd_mzq.h"
#include "libs/qd/qd_qdf.h"
#include "libs/qd/qd_dir.h"
#include "libs/mzf/mzf.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"


/* ========================================================================
 * Pomocné funkce
 * ======================================================================== */


#ifdef _WIN32
/**
 * @brief Převede řetězec z kódové stránky `cp` do nově alokovaného UTF-16.
 * @param s Řetězec.
 * @param cp Kódová stránka (CP_UTF8, CP_ACP).
 * @return Alokovaný řetězec (uvolní volající free()), nebo NULL.
 */
static wchar_t* test_to_wide ( const char *s, UINT cp ) {
    int n = MultiByteToWideChar ( cp, 0, s, -1, NULL, 0 );
    if ( n <= 0 ) return NULL;
    wchar_t *w = malloc ( ( size_t ) n * sizeof ( wchar_t ) );
    if ( !w ) return NULL;
    if ( MultiByteToWideChar ( cp, 0, s, -1, w, n ) <= 0 ) {
        free ( w );
        return NULL;
    };
    return w;
}
#endif


/**
 * @brief Převede cestu dočasného adresáře (z prostředí, na Windows v kódové stránce ANSI) do UTF-8.
 * @param src Cesta z test_make_tmpdir().
 * @param dst Výstup.
 * @param size Velikost výstupu.
 * @return 0 = OK, 1 = chyba.
 */
static int test_tmpdir_utf8 ( const char *src, char *dst, size_t size ) {
#ifdef _WIN32
    wchar_t *w = test_to_wide ( src, CP_ACP );
    if ( !w ) return 1;
    int n = WideCharToMultiByte ( CP_UTF8, 0, w, -1, dst, ( int ) size, NULL, NULL );
    free ( w );
    return ( n > 0 ) ? 0 : 1;
#else
    if ( strlen ( src ) >= size ) return 1;
    strcpy ( dst, src );
    return 0;
#endif
}


/**
 * @brief Vytvoří adresář s cestou v UTF-8 (na Windows přes UTF-16).
 * @param path Cesta v UTF-8.
 * @return 0 = OK.
 */
static int test_mkdir_utf8 ( const char *path ) {
#ifdef _WIN32
    wchar_t *w = test_to_wide ( path, CP_UTF8 );
    if ( !w ) return 1;
    int rc = _wmkdir ( w );
    free ( w );
    return rc;
#else
    return mkdir ( path, 0755 );
#endif
}


/**
 * @brief Smaže soubor nebo prázdný adresář s cestou v UTF-8.
 * @param path Cesta v UTF-8.
 * @param is_dir 1 = adresář.
 */
static void test_remove_utf8 ( const char *path, int is_dir ) {
#ifdef _WIN32
    wchar_t *w = test_to_wide ( path, CP_UTF8 );
    if ( !w ) return;
    if ( is_dir ) _wrmdir ( w );
    else _wremove ( w );
    free ( w );
#else
    if ( is_dir ) rmdir ( path );
    else remove ( path );
#endif
}


/**
 * @brief Otevře soubor s cestou v UTF-8 (na Windows přes UTF-16).
 * @param path Cesta v UTF-8.
 * @param mode Režim ("wb").
 * @return FILE* nebo NULL.
 */
static FILE* test_fopen_utf8 ( const char *path, const char *mode ) {
#ifdef _WIN32
    wchar_t *w = test_to_wide ( path, CP_UTF8 );
    wchar_t *wm = test_to_wide ( mode, CP_UTF8 );
    FILE *fh = ( w && wm ) ? _wfopen ( w, wm ) : NULL;
    free ( w );
    free ( wm );
    return fh;
#else
    return fopen ( path, mode );
#endif
}


/**
 * @brief Zapíše data do souboru s cestou v UTF-8.
 * @param path Cesta v UTF-8.
 * @param data Data.
 * @param size Délka.
 * @return 0 = OK.
 */
static int test_write_file_utf8 ( const char *path, const uint8_t *data, size_t size ) {
    FILE *fh = test_fopen_utf8 ( path, "wb" );
    if ( !fh ) return 1;
    size_t w = size ? fwrite ( data, 1, size, fh ) : 0;
    int rc = fclose ( fh );
    return ( ( w == size ) && ( rc == 0 ) ) ? 0 : 1;
}


/**
 * @brief Přidá do obrazu soubor z MZF (typ OBJ, tělo vyplněné hodnotou `fill`).
 * @param img Obraz.
 * @param name Jméno v ASCII (nejvýš 16 znaků).
 * @param len Délka těla.
 * @param fill Bajt těla.
 * @return Výsledek qd_dir_add_mzf().
 */
static en_QD_ERROR test_add_file ( st_QD_IMAGE *img, const char *name, uint32_t len, uint8_t fill ) {
    st_MZF mzf;
    memset ( &mzf, 0, sizeof ( mzf ) );
    mzf.header.ftype = 0x01;
    memset ( mzf.header.fname.name, MZF_FNAME_TERMINATOR, sizeof ( mzf.header.fname.name ) );
    memcpy ( mzf.header.fname.name, name, strlen ( name ) );
    mzf.header.fname.terminator = MZF_FNAME_TERMINATOR;
    mzf.header.fsize = ( uint16_t ) len;
    mzf.header.fstrt = 0x1200;
    mzf.header.fexec = 0x1200;
    uint8_t *body = malloc ( len ? len : 1 );
    if ( !body ) return QD_ERROR_ALLOC;
    memset ( body, fill, len ? len : 1 );
    mzf.body = body;
    mzf.body_size = len;
    en_QD_ERROR err = qd_dir_add_mzf ( img, &mzf, QD_CONV_PLAIN, 0, 0 );
    free ( body );
    return err;
}


/**
 * @brief Vytvoří dokument z obrazu (kopie bajtů) a obraz uvolní.
 * @param doc Výstupní dokument (vynulovaný).
 * @param img Obraz; po volání uvolněný.
 * @return Výsledek mzdsk_qd_doc_from_buffer().
 */
static en_MZDSK_QD_RES test_doc_from_image ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *img ) {
    en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, img->format, img->data, img->size );
    qd_image_free ( img );
    return res;
}


/**
 * @brief Rozebere stopu a spočítá neznámé bajty (zkratka pro testy pravidel R3, R-C a R-D).
 * @param t Stopa.
 * @param size Délka stopy.
 * @param format Formát rozboru.
 * @param first Výstup: první neznámý bajt.
 * @return Počet neznámých bajtů, UINT32_MAX při chybě rozboru.
 */
static uint32_t test_unknown ( const uint8_t *t, uint32_t size, en_QD_FORMAT format, uint32_t *first ) {
    st_QD_LAYOUT lay;
    if ( QD_OK != qd_layout_scan ( t, size, format, &lay ) ) return UINT32_MAX;
    uint32_t n = mzdsk_qd_unknown_bytes ( t, size, &lay, first );
    qd_layout_free ( &lay );
    return n;
}


/** @brief Blok s počtem 0 v MZQ: 00h, 16h 16h, značka, počet, text `CRC`. */
static const uint8_t g_mzq_count0[8] = { 0x00, 0x16, 0x16, 0xA5, 0x00, 'C', 'R', 'C' };


/* ========================================================================
 * Rozpoznání
 * ======================================================================== */


/** @brief Hlavička QDF rozhoduje i pod příponou .mzq; QDF kratší než hlavička je UNKNOWN. */
static int test_qd_probe_qdf_signature ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "disk.qdf" ), MZDSK_QD_PROBE_QDF );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "disk.mzq" ), MZDSK_QD_PROBE_QDF );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, NULL ), MZDSK_QD_PROBE_QDF );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, 15, "disk.qdf" ), MZDSK_QD_PROBE_UNKNOWN );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, 12, NULL ), MZDSK_QD_PROBE_UNKNOWN );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, 16, NULL ), MZDSK_QD_PROBE_QDF );
    qd_image_free ( &img );
    return 0;
}


/** @brief Obraz DSK přejmenovaný na .mzq nebo .qdf není Quick Disk. */
static int test_qd_probe_dsk_renamed ( void ) {
    uint8_t buf[512];
    memset ( buf, 0, sizeof ( buf ) );
    memcpy ( buf, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( buf, sizeof ( buf ), "disk.mzq" ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( buf, sizeof ( buf ), "disk.qdf" ), MZDSK_QD_PROBE_NONE );
    memset ( buf, 0, sizeof ( buf ) );
    memcpy ( buf, "MV - CPCEMU Disk-File\r\nDisk-Info\r\n", 34 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( buf, sizeof ( buf ), "DISK.MZQ" ), MZDSK_QD_PROBE_NONE );
    return 0;
}


/** @brief MZQ bez přípony se pozná jen s blokem počtu a koncem `CRC`. */
static int test_qd_probe_mzq_evidence ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, NULL ), MZDSK_QD_PROBE_MZQ );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "image.bin" ), MZDSK_QD_PROBE_MZQ );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "image.qdf" ), MZDSK_QD_PROBE_MZQ );
    qd_image_free ( &img );

    /* blok s počtem bez textu CRC není důkaz */
    uint8_t bad[64];
    memset ( bad, 0, sizeof ( bad ) );
    memcpy ( bad, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    bad[5] = 'X';
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( bad, sizeof ( bad ), NULL ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( bad, sizeof ( bad ), "a.mzq" ), MZDSK_QD_PROBE_UNKNOWN );

    /* samotný blok s počtem s textem CRC důkaz je */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( g_mzq_count0, sizeof ( g_mzq_count0 ), NULL ), MZDSK_QD_PROBE_MZQ );
    return 0;
}


/** @brief Samé nuly jsou MZQ jen pod příponou .mzq (bez ohledu na velikost písmen). */
static int test_qd_probe_zero_mzq ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_blank ( &img, 4096 ), QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "blank.mzq" ), MZDSK_QD_PROBE_MZQ );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "dir.x/BLANK.MzQ" ), MZDSK_QD_PROBE_MZQ );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "blank.bin" ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, NULL ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "blank.qdf" ), MZDSK_QD_PROBE_UNKNOWN );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( img.data, img.size, "x.mzq\\blank" ), MZDSK_QD_PROBE_NONE );
    qd_image_free ( &img );
    return 0;
}


/** @brief Pseudonáhodná data se synchronizací 16h 16h A5h pod .mzq nejsou MZQ. */
static int test_qd_probe_random_mzq ( void ) {
    uint8_t buf[4096];
    uint32_t seed = 0x12345678u;
    for ( uint32_t i = 0; i < sizeof ( buf ); i++ ) {
        seed = seed * 1103515245u + 12345u;
        buf[i] = ( uint8_t ) ( seed >> 16 );
        if ( buf[i] == QD_SYNC ) buf[i] = 0x17;
    };
    /* jediná synchronizace; za počtem není text CRC */
    buf[100] = QD_SYNC;
    buf[101] = QD_SYNC;
    buf[102] = QD_MARKER;
    buf[104] = 'X';
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( buf, sizeof ( buf ), "random.mzq" ), MZDSK_QD_PROBE_UNKNOWN );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( buf, sizeof ( buf ), NULL ), MZDSK_QD_PROBE_NONE );
    return 0;
}


/** @brief Prázdný soubor: pod .mzq / .qdf UNKNOWN, jinak NONE. */
static int test_qd_probe_empty ( void ) {
    uint8_t b = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( NULL, 0, NULL ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( &b, 0, "empty.bin" ), MZDSK_QD_PROBE_NONE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( NULL, 0, "empty.mzq" ), MZDSK_QD_PROBE_UNKNOWN );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_probe ( NULL, 0, "empty.QDF" ), MZDSK_QD_PROBE_UNKNOWN );
    return 0;
}


/* ========================================================================
 * Pravidlo čistého obrazu
 * ======================================================================== */


/** @brief Naformátovaný QDF i MZQ je čistý. */
static int test_qd_clean_formatted ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ), QD_OK );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT ( doc.dir_ok, "dir_ok" );
        TEST_ASSERT ( doc.space_ok, "space_ok" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
        TEST_ASSERT_EQ_UINT ( doc.revision, 0 );
        TEST_ASSERT_EQ_UINT ( doc.findings.unknown_first, UINT32_MAX );
        TEST_ASSERT ( mzdsk_qd_findings_clean ( &doc.findings ), "findings clean" );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "doc clean" );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Po přidání souborů do naformátovaného QDF i MZQ zůstane obraz čistý (zbytek vzoru a jeho konec). */
static int test_qd_clean_after_put ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_add_file ( &img, "FIRST", 100, 0x12 ), QD_OK );

        /* konec bloku vzoru zůstal mimo bloky: R3 sám by ho vzal za neznámá data */
        st_QD_LAYOUT lay;
        TEST_ASSERT_EQ_INT ( qd_image_scan ( &img, &lay ), QD_OK );
        uint32_t tsize;
        const uint8_t *t = qd_image_track ( &img, &tsize );
        TEST_ASSERT ( qd_layout_stray_bytes ( t, &lay ) > 1000, "pattern remnant outside blocks" );
        TEST_ASSERT_EQ_UINT ( mzdsk_qd_unknown_bytes ( t, tsize, &lay, NULL ), 0 );
        qd_layout_free ( &lay );

        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, img.format, img.data, img.size ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after first put" );
        mzdsk_qd_doc_free ( &doc );

        TEST_ASSERT_EQ_INT ( test_add_file ( &img, "SECOND", 3000, 0x34 ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 2 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after second put" );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Soubor končící 1 bajt před koncem vzoru (řada délky 1) i přesně na něm
 *        (řada délky 0) nechá obraz čistý (MZQ, konec vzoru `CRC` na 61 451).
 */
static int test_qd_clean_put_to_pattern_end ( void ) {
    /* hlavička 74 B a tělo 10 + len B za blokem s počtem (8 B): konec souboru = 92 + len */
    static const uint32_t lens[2] = { 61358, 61359 };
    for ( int i = 0; i < 2; i++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_add_file ( &img, "LONG", lens[i], 0x00 ), QD_OK );
        TEST_ASSERT_EQ_UINT ( img.size, QD_MZQ_FORMATTED_SIZE );
        TEST_ASSERT_EQ_MEM ( img.data + 61451, "CRC", 3 );
        if ( i == 0 ) TEST_ASSERT_BYTE ( img.data, 61450, 0x55 );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.space.used, 92 + lens[i] );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 0 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean" );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Prázdný (nenaformátovaný) obraz není čistý: chybí blok s počtem. */
static int test_qd_not_clean_blank ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_blank ( &img ) : qd_mzq_new_blank ( &img, 1000 ), QD_OK );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_NO_COUNT], 1 );
        TEST_ASSERT ( !doc.space_ok, "no space without count" );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "blank not clean" );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Platný blok za počtem (zapsaný qd_writer_raw()) je chráněný: obraz není čistý. */
static int test_qd_not_clean_protected ( void ) {
    st_QD_WRITER w;
    TEST_ASSERT_EQ_INT ( qd_writer_begin ( &w, QD_FORMAT_MZQ, 0 ), QD_OK );
    qd_writer_count ( &w, QD_MARKER, 0 );
    /* příznak 07h, délka 3, data: blok s platným koncem, který není vzor */
    static const uint8_t body[6] = { 0x07, 0x03, 0x00, 0x01, 0x02, 0x03 };
    qd_writer_raw ( &w, QD_MARKER, body, sizeof ( body ) );
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_writer_finish ( &w, 2000, &img ), QD_OK );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.dir_ok, "dir_ok" );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_PROTECTED], 1 );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_NONSTD_MARKERS], 0 );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 0 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "protected not clean" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Blok vzoru s poškozeným koncem za počtem (vadný konec za rozsahem počtu) dělá obraz nečistým. */
static int test_qd_not_clean_extra_bad_tail ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_BYTE ( img.data, QD_MZQ_FORMATTED_SIZE - 3, 'C' );
    img.data[QD_MZQ_FORMATTED_SIZE - 3] = 'X';
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS], 1 );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_PROTECTED], 0 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "extra bad tail not clean" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Bajt 12h za posledním souborem je neznámý; unknown_first je jeho offset ve stopě (MZQ i QDF). */
static int test_qd_not_clean_unknown_data ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_add_file ( &img, "FILE", 200, 0x00 ), QD_OK );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean before damage" );

        uint32_t at = doc.space.used + 100;
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        TEST_ASSERT ( ( track[at] == 0x55 ) || ( track[at] == 0xAA ), "pattern remnant" );
        track[at] = 0x12;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 1 );
        TEST_ASSERT_EQ_UINT ( doc.findings.unknown_first, at );
        TEST_ASSERT ( doc.dir_ok, "dir_ok" );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "unknown data not clean" );
        TEST_ASSERT_EQ_UINT ( doc.revision, 0 );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief R3: dvojice 55h, 0AAh je vzor; osamělý 55h mezi nulami je známý (R-K 2), 55h vedle 55h neznámý. */
static int test_qd_pattern_rule ( void ) {
    uint8_t t[64];
    uint32_t first;
    memset ( t, 0, sizeof ( t ) );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );
    TEST_ASSERT_EQ_UINT ( first, UINT32_MAX );

    t[10] = 0x55;
    t[11] = 0xAA;
    t[20] = 0xAA;
    t[21] = 0x55;
    t[22] = 0xAA;
    t[40] = QD_SYNC;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );

    /* R-K (2): osamělý 55h mezi nulami */
    t[30] = 0x55;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );
    TEST_ASSERT_EQ_UINT ( first, UINT32_MAX );

    /* 55h vedle 55h není střídání ani osamělý bajt */
    t[31] = 0x55;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 30 );

    /* NULL argumenty */
    TEST_ASSERT_EQ_UINT ( mzdsk_qd_unknown_bytes ( NULL, 0, NULL, &first ), 0 );
    TEST_ASSERT_EQ_UINT ( first, UINT32_MAX );
    return 0;
}


/** @brief R-C: konec bloku vzoru za řadou 55h (i délky 1) nebo hned za blokem je známý (MZQ i QDF). */
static int test_qd_pattern_tail_known ( void ) {
    uint8_t t[64];
    uint32_t first;

    /* MZQ: řada vzoru končící 55h a text CRC */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\x55\xAA\x55" "CRC", 6 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );

    /* MZQ: řada délky 1 (osamělý 55h hned před CRC) */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\x55" "CRC", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );

    /* MZQ: řada délky 0, CRC hned za blokem s počtem */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    memcpy ( t + 8, "CRC", 3 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );

    /* QDF: řada vzoru a CRC-16 bloku vzoru nižším bajtem napřed, za ním synchronizace */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xAA\x55\xAD\xC4\x16\x16\x16\x16\x16\x16", 12 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 0 );
    return 0;
}


/** @brief R-C: konec vzoru s jiným bajtem je neznámý (CRD, AD C5). */
static int test_qd_pattern_tail_wrong_byte ( void ) {
    uint8_t t[64];
    uint32_t first;

    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55" "CRD", 5 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 12 );

    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xAD\xC5", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 12 );

    /* konec jiného formátu se nebere: v MZQ bajty AD C4, v QDF text CRC */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xAD\xC4", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 2 );
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55" "CRC", 5 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 3 );
    return 0;
}


/** @brief R-C: kanonický konec vzoru mimo řadu vzoru a mimo konec bloku je neznámý. */
static int test_qd_pattern_tail_not_adjacent ( void ) {
    uint8_t t[64];
    uint32_t first;

    /* uprostřed nul */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 20, "CRC", 3 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 20 );

    /* na začátku stopy (před ním žádný blok) */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, "CRC", 3 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 0 );

    /* řada končící 0AAh (vzor liché délky končí 55h) */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\x55\xAA" "CRC", 5 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 12 );

    /* za blokem s počtem, ale ne hned (mezi nimi nula) */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    memcpy ( t + 9, "CRC", 3 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 9 );

    /* QDF: CRC vzoru uprostřed nul */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 20, "\xAD\xC4", 2 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 20 );
    return 0;
}


/**
 * @brief R-D: soubor, jehož blok přepíše začátek konce vzoru, nechá obraz čistý pro každou délku v okolí.
 *
 * QDF s tělem 61 088 B nechá za blokem `C4`, MZQ s tělem 61 360 B `RC` a 61 361 B `C`
 * (nález z review); okolí +-4 B pokrývá i řady délky 1 a 0 (R-C) a přepsaný celý konec.
 */
static int test_qd_clean_put_partial_tail ( void ) {
    static const struct {
        int qdf;
        uint32_t len;
    } cases[2] = { { 1, 61088 }, { 0, 61360 } };
    for ( int c = 0; c < 2; c++ ) {
        uint32_t from = cases[c].len - 4;
        uint32_t to = cases[c].len + ( cases[c].qdf ? 4 : 5 );
        for ( uint32_t len = from; len <= to; len++ ) {
            st_QD_IMAGE img;
            TEST_ASSERT_EQ_INT ( cases[c].qdf ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ), QD_OK );
            TEST_ASSERT_EQ_INT ( test_add_file ( &img, "LONG", len, 0x00 ), QD_OK );
            st_MZDSK_QD_DOC doc;
            memset ( &doc, 0, sizeof ( doc ) );
            TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
            if ( !mzdsk_qd_doc_is_clean ( &doc ) ) {
                fprintf ( stderr, "    %s body %u: unknown %u first %u\n", cases[c].qdf ? "QDF" : "MZQ", len,
                          doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA], doc.findings.unknown_first );
                mzdsk_qd_doc_free ( &doc );
                TEST_FAIL ( "image not clean after put" );
            };
            mzdsk_qd_doc_free ( &doc );
        };
    };
    return 0;
}


/** @brief R-D: část konce vzoru je známá jen na začátku úseku hned za blokem. */
static int test_qd_partial_tail_rule ( void ) {
    uint8_t t[64];
    uint32_t first;

    /* hned za blokem s počtem: RC a C známé */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    memcpy ( t + 8, "RC", 2 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );
    memset ( t + 8, 0, 2 );
    t[8] = 'C';
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 0 );

    /* začátek konce (CR) není koncová část */
    memset ( t + 8, 0, 2 );
    memcpy ( t + 8, "CR", 2 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 1 );
    TEST_ASSERT_EQ_UINT ( first, 9 );

    /* o bajt dál za blokem */
    memset ( t + 8, 0, 3 );
    memcpy ( t + 9, "RC", 2 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 9 );

    /* za řadou vzoru ani mezi nulami část konce neplatí */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55" "RC", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 12 );
    memset ( t, 0, sizeof ( t ) );
    t[0] = 'C';
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_MZQ, &first ), 1 );
    TEST_ASSERT_EQ_UINT ( first, 0 );

    /* QDF: C4 za řadou vzoru a mezi nulami je neznámé */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xC4", 3 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 1 );
    TEST_ASSERT_EQ_UINT ( first, 12 );
    memset ( t, 0, sizeof ( t ) );
    t[20] = 0xC4;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, sizeof ( t ), QD_FORMAT_QDF, &first ), 1 );
    TEST_ASSERT_EQ_UINT ( first, 20 );
    return 0;
}


/**
 * @brief Maska neznámých bajtů pro stopu: rozbor, mzdsk_qd_unknown_mask() a shoda s mzdsk_qd_unknown_bytes().
 * @param t Stopa.
 * @param size Délka stopy.
 * @param format Formát rozboru.
 * @param mask Výstup masky, nejméně @p size bajtů.
 * @return Počet neznámých bajtů z masky; UINT32_MAX při chybě rozboru nebo nesouhlasu s mzdsk_qd_unknown_bytes().
 */
static uint32_t test_unknown_mask ( const uint8_t *t, uint32_t size, en_QD_FORMAT format, uint8_t *mask ) {
    st_QD_LAYOUT lay;
    if ( QD_OK != qd_layout_scan ( t, size, format, &lay ) ) return UINT32_MAX;
    memset ( mask, 0xEE, size );
    uint32_t n = mzdsk_qd_unknown_mask ( t, size, &lay, mask );
    uint32_t first = UINT32_MAX;
    uint32_t n2 = mzdsk_qd_unknown_bytes ( t, size, &lay, &first );
    qd_layout_free ( &lay );
    uint32_t ones = 0, mfirst = UINT32_MAX;
    for ( uint32_t k = 0; k < size; k++ ) {
        if ( mask[k] > 1 ) return UINT32_MAX;
        if ( mask[k] ) {
            if ( mfirst == UINT32_MAX ) mfirst = k;
            ones++;
        };
    };
    if ( ( ones != n ) || ( n2 != n ) || ( mfirst != first ) ) return UINT32_MAX;
    return n;
}


/** @brief Ověří, že maska má 1 právě na offsetech @p want (seznam ukončený UINT32_MAX). */
static int test_mask_exact ( const uint8_t *mask, uint32_t size, const uint32_t *want ) {
    for ( uint32_t k = 0; k < size; k++ ) {
        int expect = 0;
        for ( const uint32_t *w = want; *w != UINT32_MAX; w++ ) {
            if ( *w == k ) expect = 1;
        };
        if ( mask[k] != expect ) {
            fprintf ( stderr, "    mask[%u] = %u, expected %d\n", k, mask[k], expect );
            return 1;
        };
    };
    return 0;
}


/**
 * @brief mzdsk_qd_unknown_mask(): maska po bajtech pro konec vzoru (R-C, R-D), mezeru a úsek za rozsahem počtu.
 *
 * Součet a první jednička masky souhlasí s mzdsk_qd_unknown_bytes() (jedna implementace pravidel).
 */
static int test_qd_unknown_mask_bytes ( void ) {
    uint8_t t[64];
    uint8_t mask[64];

    /* MZQ: blok s počtem 0 (0-7), RC hned za ním (R-D), řada vzoru, osamělý 55h mezi nulami (R-K 2),
       CRC uprostřed nul, osamělý 55h před CRC (R-C) */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    memcpy ( t + 8, "RC", 2 );
    t[20] = 0x55;
    t[21] = 0xAA;
    t[30] = 0x55;
    memcpy ( t + 40, "CRC", 3 );
    memcpy ( t + 50, "\x55" "CRC", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown_mask ( t, sizeof ( t ), QD_FORMAT_MZQ, mask ), 3 );
    static const uint32_t want_mzq[] = { 40, 41, 42, UINT32_MAX };
    TEST_ASSERT ( 0 == test_mask_exact ( mask, sizeof ( t ), want_mzq ), "MZQ mask" );

    /* QDF: kanonický konec vzoru za řadou známý, jiný bajt konce neznámý */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xAD\xC4", 4 );
    memcpy ( t + 30, "\xAA\x55\xAD\xC5", 4 );
    TEST_ASSERT_EQ_UINT ( test_unknown_mask ( t, sizeof ( t ), QD_FORMAT_QDF, mask ), 2 );
    static const uint32_t want_qdf[] = { 32, 33, UINT32_MAX };
    TEST_ASSERT ( 0 == test_mask_exact ( mask, sizeof ( t ), want_qdf ), "QDF mask" );

    /* MZQ s počtem 0 a platným blokem za rozsahem počtu: neznámý bajt v mezeře mezi bloky a za posledním
       blokem, bajty bloků v masce nejsou */
    st_QD_WRITER w;
    TEST_ASSERT_EQ_INT ( qd_writer_begin ( &w, QD_FORMAT_MZQ, 0 ), QD_OK );
    qd_writer_count ( &w, QD_MARKER, 0 );
    static const uint8_t body[6] = { 0x07, 0x03, 0x00, 0x01, 0x02, 0x03 };
    qd_writer_raw ( &w, QD_MARKER, body, sizeof ( body ) );
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_writer_finish ( &w, 2000, &img ), QD_OK );
    uint32_t size = 0;
    uint8_t *trk = qd_image_track ( &img, &size );
    TEST_ASSERT_NOT_NULL ( trk );
    st_QD_LAYOUT lay;
    TEST_ASSERT_EQ_INT ( qd_layout_scan ( trk, size, QD_FORMAT_MZQ, &lay ), QD_OK );
    TEST_ASSERT_EQ_UINT ( lay.n_blocks, 2 );
    const uint32_t gap_a = lay.blocks[0].end + lay.blocks[0].post_sync;
    const uint32_t gap_b = lay.blocks[1].sync_offset;
    const uint32_t after = lay.blocks[1].end + lay.blocks[1].post_sync;
    qd_layout_free ( &lay );
    /* zapisovač dává mezi bloky jen úvodní 00h před synchronizací */
    TEST_ASSERT ( gap_b > gap_a, "gap between the blocks" );
    TEST_ASSERT ( size > after + 20, "room after the last block" );
    const uint32_t u1 = gap_a;
    const uint32_t u2 = after + 10;
    trk[u1] = 0x33;
    trk[u2] = 0x77;
    uint8_t *m = (uint8_t *) malloc ( size );
    TEST_ASSERT_NOT_NULL ( m );
    const uint32_t n = test_unknown_mask ( trk, size, QD_FORMAT_MZQ, m );
    const uint32_t want_after[] = { u1, u2, UINT32_MAX };
    const int bad = test_mask_exact ( m, size, want_after );
    free ( m );
    qd_image_free ( &img );
    TEST_ASSERT_EQ_UINT ( n, 2 );
    TEST_ASSERT ( 0 == bad, "mask around the block after the count" );

    /* NULL argumenty: 0 a maska beze změny; NULL maska jen spočítá */
    memset ( mask, 0xEE, sizeof ( mask ) );
    TEST_ASSERT_EQ_UINT ( mzdsk_qd_unknown_mask ( NULL, sizeof ( mask ), NULL, mask ), 0 );
    TEST_ASSERT_EQ_UINT ( mask[0], 0xEE );
    memset ( t, 0, sizeof ( t ) );
    t[5] = 0x99;
    TEST_ASSERT_EQ_INT ( qd_layout_scan ( t, sizeof ( t ), QD_FORMAT_MZQ, &lay ), QD_OK );
    TEST_ASSERT_EQ_UINT ( mzdsk_qd_unknown_mask ( t, sizeof ( t ), &lay, NULL ), 1 );
    qd_layout_free ( &lay );
    return 0;
}


/* ========================================================================
 * Pravidla R-K a R-L (zbytky zápisu ROM v emulátoru a konec MZQ v atlasu)
 * ======================================================================== */


/** @brief Offset synchronizace bloku počtu, který zapisuje ROM MZ-800 v emulátoru (QF i QS). */
#define TEST_ROM_COUNT_SYNC 4807u


/**
 * @brief Zapíše do stopy QDF blok počtu tak, jak ho přepisuje ROM při QS (pozorováno v emulátoru).
 *
 * Od TEST_ROM_COUNT_SYNC: 10 x 16h, značka A5h, počet, CRC-16 nižším bajtem
 * napřed, 15 x 16h (konec na 4835). Starý blok počtu z `create` (synchronizace
 * od QD_GAP_FIRST = 4826) tím zůstane od 4836 jako `A5 počet CRC` a 6 x 16h.
 *
 * @param t Stopa QDF (aspoň QD_QDF_TRACK_SIZE bajtů).
 * @param count Nový počet bloků.
 */
static void test_rom_count_block ( uint8_t *t, uint8_t count ) {
    uint32_t k = TEST_ROM_COUNT_SYNC;
    memset ( t + k, QD_SYNC, 10 );
    k += 10;
    t[k] = QD_MARKER;
    t[k + 1] = count;
    uint16_t crc = qd_crc16 ( t + k, 2 );
    t[k + 2] = ( uint8_t ) ( crc & 0xFF );
    t[k + 3] = ( uint8_t ) ( crc >> 8 );
    k += 4;
    memset ( t + k, QD_SYNC, 15 );
}


/**
 * @brief Třídy bajtů (mzdsk_qd_outside_classes()) nad stopou; zkratka pro testy R-K a R-L.
 * @param t Stopa.
 * @param size Délka.
 * @param format Formát rozboru.
 * @param cls Výstup tříd (aspoň @p size bajtů).
 * @return Počet neznámých bajtů; UINT32_MAX při chybě rozboru nebo nesouhlasu s mzdsk_qd_unknown_bytes().
 */
static uint32_t test_classes ( const uint8_t *t, uint32_t size, en_QD_FORMAT format, uint8_t *cls ) {
    st_QD_LAYOUT lay;
    if ( QD_OK != qd_layout_scan ( t, size, format, &lay ) ) return UINT32_MAX;
    uint32_t n = mzdsk_qd_outside_classes ( t, size, &lay, cls );
    uint32_t n2 = mzdsk_qd_unknown_bytes ( t, size, &lay, NULL );
    qd_layout_free ( &lay );
    uint32_t cnt = 0;
    for ( uint32_t k = 0; k < size; k++ ) {
        if ( cls[k] == MZDSK_QD_OUTSIDE_UNKNOWN ) cnt++;
    };
    if ( ( cnt != n ) || ( n2 != n ) ) return UINT32_MAX;
    return n;
}


/**
 * @brief R-K (1): zbytek starého bloku počtu za blokem počtu zapsaným ROM (scénář A-QDF z emulátoru).
 *
 * Stopa podle pozorovaných bajtů: nový blok počtu od 4807 (`A5 06 FB 52`,
 * 15 x 16h do 4835), od 4836 zbytek `A5 04 7A 93` a 6 x 16h. Zbytek je
 * známý (třída REMNANT); se špatným CRC, bez řady 16h za CRC, bez značky
 * (neúplný) nebo uprostřed nul (ne hned za blokem počtu) jsou jeho bajty neznámé.
 * Stráže pravidla: blok počtu bez 16h za koncem (`post_sync == 0`), úsek za
 * blokem jiného druhu (za blokem vzoru naformátovaného QDF) a formát MZQ
 * (za blokem počtu MZQ) - ve všech třech případech jsou 4 bajty zbytku neznámé.
 */
static int test_qd_count_remnant_rule ( void ) {
    uint8_t *t = calloc ( QD_QDF_TRACK_SIZE, 1 );
    uint8_t *cls = malloc ( QD_QDF_TRACK_SIZE );
    TEST_ASSERT_NOT_NULL ( t );
    TEST_ASSERT_NOT_NULL ( cls );
    static const uint8_t old_tail[10] = { 0xA5, 0x04, 0x7A, 0x93, 0x16, 0x16, 0x16, 0x16, 0x16, 0x16 };
    uint32_t first;

    test_rom_count_block ( t, 0x06 );
    TEST_ASSERT_EQ_UINT ( t[4819], 0xFB );
    TEST_ASSERT_EQ_UINT ( t[4820], 0x52 );
    memcpy ( t + 4836, old_tail, sizeof ( old_tail ) );
    TEST_ASSERT_EQ_UINT ( qd_crc16 ( old_tail, 2 ), 0x937A );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 0 );
    TEST_ASSERT_EQ_UINT ( test_classes ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, cls ), 0 );
    for ( uint32_t k = 4836; k < 4840; k++ ) TEST_ASSERT_EQ_UINT ( cls[k], MZDSK_QD_OUTSIDE_REMNANT );
    TEST_ASSERT_EQ_UINT ( cls[4840], MZDSK_QD_OUTSIDE_NONE );

    /* za CRC 00h místo řady 16h (a úsek nekončí): zbytek se neuznává */
    memset ( t + 4840, 0x00, 6 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 4 );
    memcpy ( t + 4836, old_tail, sizeof ( old_tail ) );

    /* špatné CRC: všechny 4 bajty neznámé */
    t[4839] = 0x94;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 4 );
    TEST_ASSERT_EQ_UINT ( first, 4836 );
    t[4839] = 0x93;

    /* za CRC jiný bajt než 16h: neuznává se */
    t[4840] = 0x12;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 5 );
    t[4840] = QD_SYNC;

    /* neúplný zbytek (značku přepsal nový blok): CRC nejde ověřit, 3 neznámé */
    memset ( t + 4807, 0x00, 60 );
    test_rom_count_block ( t, 0x06 );
    t[4836] = QD_SYNC;
    memcpy ( t + 4837, old_tail + 1, 3 );
    memset ( t + 4840, QD_SYNC, 6 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 3 );
    TEST_ASSERT_EQ_UINT ( first, 4837 );

    /* zbytek uprostřed nul (ne hned za blokem počtu): neznámý */
    memset ( t + 4807, 0x00, 60 );
    test_rom_count_block ( t, 0x06 );
    memcpy ( t + 4900, old_tail, sizeof ( old_tail ) );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 4 );
    TEST_ASSERT_EQ_UINT ( first, 4900 );

    /* blok počtu bez 16h za koncem (post_sync == 0): zbytek hned za CRC se neuznává */
    memset ( t, 0x00, QD_QDF_TRACK_SIZE );
    test_rom_count_block ( t, 0x06 );
    memcpy ( t + 4821, old_tail, sizeof ( old_tail ) );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 4 );
    TEST_ASSERT_EQ_UINT ( first, 4821 );

    /* za blokem jiného druhu (vzor naformátovaného QDF, konec 69093 + 6 x 16h) */
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    uint32_t ts = 0;
    uint8_t *tr = ( uint8_t * ) qd_image_track ( &img, &ts );
    TEST_ASSERT_NOT_NULL ( tr );
    TEST_ASSERT ( ts >= 69099 + sizeof ( old_tail ), "track long enough" );
    memcpy ( tr + 69099, old_tail, sizeof ( old_tail ) );
    TEST_ASSERT_EQ_UINT ( test_unknown ( tr, ts, QD_FORMAT_QDF, &first ), 4 );
    TEST_ASSERT_EQ_UINT ( first, 69099 );
    qd_image_free ( &img );

    /* MZQ: blok počtu (00 16 16 A5 00 `CRC`), jeden 16h a čtveřice s platným CRC: neznámá */
    uint8_t m[400];
    static const uint8_t mzq_count[8] = { 0x00, QD_SYNC, QD_SYNC, QD_MARKER, 0x00, 'C', 'R', 'C' };
    memset ( m, 0x00, sizeof ( m ) );
    memcpy ( m, mzq_count, sizeof ( mzq_count ) );
    m[8] = QD_SYNC;
    memcpy ( m + 9, old_tail, sizeof ( old_tail ) );
    TEST_ASSERT_EQ_UINT ( test_unknown ( m, sizeof ( m ), QD_FORMAT_MZQ, &first ), 4 );
    TEST_ASSERT_EQ_UINT ( first, 9 );

    free ( cls );
    free ( t );
    return 0;
}


/**
 * @brief R-K (2): osamělý 55h nebo 0AAh mezi 00h a 16h nebo na hranici úseku je známý (scénáře A-QDF a C-QDF).
 *
 * C-QDF: za blokem a jeho 16h zůstal jeden `AA` ze vzoru QF, pak nuly. Jiný
 * osamělý bajt i 55h vedle nenulového bajtu jsou neznámé.
 */
static int test_qd_lone_pattern_byte_rule ( void ) {
    uint8_t *t = calloc ( QD_QDF_TRACK_SIZE, 1 );
    uint8_t *cls = malloc ( QD_QDF_TRACK_SIZE );
    TEST_ASSERT_NOT_NULL ( t );
    TEST_ASSERT_NOT_NULL ( cls );
    uint32_t first;

    /* AA hned za 16h bloku počtu (hranice úseku), za ním nuly */
    test_rom_count_block ( t, 0x00 );
    t[4836] = 0xAA;
    TEST_ASSERT_EQ_UINT ( test_classes ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, cls ), 0 );
    TEST_ASSERT_EQ_UINT ( cls[4836], MZDSK_QD_OUTSIDE_PATTERN );

    /* 55h mezi 16h a 00h uprostřed mezery, 0AAh mezi nulami, 55h na konci stopy */
    t[6000] = QD_SYNC;
    t[6001] = 0x55;
    t[7000] = 0xAA;
    t[QD_QDF_TRACK_SIZE - 1] = 0x55;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 0 );

    /* jiný osamělý bajt je neznámý */
    t[7000] = 0x54;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 1 );
    TEST_ASSERT_EQ_UINT ( first, 7000 );

    /* 55h vedle nenulového bajtu, který není 0AAh ani 16h: oba neznámé */
    t[7000] = 0x55;
    t[7001] = 0x12;
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &first ), 2 );
    TEST_ASSERT_EQ_UINT ( first, 7000 );

    free ( cls );
    free ( t );
    return 0;
}


/**
 * @brief R-L: 0FFh za koncem vzoru až do konce MZQ jsou známé (6 MZQ z atlasu: konec `CRC` a 17 x 0FFh).
 *
 * Známé jsou za blokem i za kanonickým koncem podle R-C; řada, která konce
 * souboru nedosáhne, nebo nezačíná za blokem či koncem vzoru, je neznámá,
 * stejně jako táž řada v QDF.
 */
static int test_qd_mzq_ff_tail_rule ( void ) {
    uint8_t t[96];
    uint8_t cls[96];
    uint32_t first;

    /* blok s počtem 0, řada vzoru končící 55h a `CRC`, pak 0FFh do konce */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    for ( uint32_t k = 20; k < 60; k++ ) t[k] = ( k & 1 ) ? 0x55 : 0xAA;
    memcpy ( t + 60, "CRC", 3 );
    memset ( t + 63, 0xFF, 17 );
    const uint32_t size = 63 + 17;
    TEST_ASSERT_EQ_UINT ( test_classes ( t, size, QD_FORMAT_MZQ, cls ), 0 );
    for ( uint32_t k = 63; k < size; k++ ) TEST_ASSERT_EQ_UINT ( cls[k], MZDSK_QD_OUTSIDE_REMNANT );
    TEST_ASSERT_EQ_UINT ( cls[60], MZDSK_QD_OUTSIDE_PATTERN );

    /* 0FFh hned za blokem s počtem až do konce */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t, g_mzq_count0, sizeof ( g_mzq_count0 ) );
    memset ( t + 8, 0xFF, 17 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, 25, QD_FORMAT_MZQ, &first ), 0 );

    /* 0FFh, které nesahají na konec souboru, jsou neznámé */
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, 26, QD_FORMAT_MZQ, &first ), 17 );
    TEST_ASSERT_EQ_UINT ( first, 8 );

    /* 0FFh na konci za nulami (ne za blokem ani koncem vzoru) jsou neznámé */
    memset ( t + 8, 0x00, 17 );
    memset ( t + 30, 0xFF, 10 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, 40, QD_FORMAT_MZQ, &first ), 10 );
    TEST_ASSERT_EQ_UINT ( first, 30 );

    /* v QDF pravidlo neplatí: konec vzoru QDF a 0FFh do konce stopy jsou neznámé */
    memset ( t, 0, sizeof ( t ) );
    memcpy ( t + 10, "\xAA\x55\xAD\xC4", 4 );
    memset ( t + 14, 0xFF, 6 );
    TEST_ASSERT_EQ_UINT ( test_unknown ( t, 20, QD_FORMAT_QDF, &first ), 6 );
    TEST_ASSERT_EQ_UINT ( first, 14 );
    return 0;
}


/** @brief MZDSK_QD_PATTERN_QDF_CRC = CRC-16 značky 0A5h a vzoru 0EFFFh B; v naformátovaném QDF leží za vzorem. */
static int test_qd_pattern_crc_constant ( void ) {
    uint8_t *b = malloc ( 1 + QD_FORMAT_PATTERN_SIZE );
    TEST_ASSERT_NOT_NULL ( b );
    b[0] = QD_MARKER;
    uint8_t v = QD_FORMAT_PATTERN_FIRST;
    for ( uint32_t i = 0; i < QD_FORMAT_PATTERN_SIZE; i++ ) {
        b[1 + i] = v;
        v = ( uint8_t ) ~v;
    };
    uint16_t crc = qd_crc16 ( b, 1 + QD_FORMAT_PATTERN_SIZE );
    free ( b );
    TEST_ASSERT_EQ_UINT ( crc, MZDSK_QD_PATTERN_QDF_CRC );

    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    st_QD_LAYOUT lay;
    TEST_ASSERT_EQ_INT ( qd_image_scan ( &img, &lay ), QD_OK );
    TEST_ASSERT_EQ_UINT ( lay.n_blocks, 2 );
    TEST_ASSERT_EQ_INT ( lay.blocks[1].kind, QD_BLOCK_PATTERN );
    const uint8_t *t = qd_image_track ( &img, NULL );
    TEST_ASSERT_BYTE ( t, lay.blocks[1].tail_offset, MZDSK_QD_PATTERN_QDF_CRC & 0xFF );
    TEST_ASSERT_BYTE ( t, lay.blocks[1].tail_offset + 1, MZDSK_QD_PATTERN_QDF_CRC >> 8 );
    qd_layout_free ( &lay );
    qd_image_free ( &img );
    return 0;
}


/** @brief QDF nestandardní délky nebo s jinou rezervou hlavičky a MZQ nad mezí nejsou čisté. */
static int test_qd_not_clean_qdf_size ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    uint8_t *buf = calloc ( 1, QD_QDF_FILE_SIZE + 1 );
    TEST_ASSERT_NOT_NULL ( buf );
    memcpy ( buf, img.data, QD_QDF_FILE_SIZE );
    qd_image_free ( &img );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, buf, QD_QDF_FILE_SIZE + 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "longer QDF not clean" );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, buf, QD_QDF_FILE_SIZE ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "standard QDF clean" );
    mzdsk_qd_doc_free ( &doc );

    buf[12] = 0x00;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, buf, QD_QDF_FILE_SIZE ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "QDF header reserve not clean" );
    mzdsk_qd_doc_free ( &doc );

    /* QDF kratší než hlavička nemá stopu */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, buf, 12 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_NO_COUNT], 1 );
    TEST_ASSERT ( !doc.dir_ok, "no dir without track" );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "short QDF not clean" );
    mzdsk_qd_doc_free ( &doc );
    free ( buf );

    /* MZQ delší než QD_MZQ_MAX_SIZE */
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
    buf = calloc ( 1, QD_MZQ_MAX_SIZE + 1 );
    TEST_ASSERT_NOT_NULL ( buf );
    memcpy ( buf, img.data, img.size );
    qd_image_free ( &img );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_MZQ, buf, QD_MZQ_MAX_SIZE ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "MZQ at max clean" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_MZQ, buf, QD_MZQ_MAX_SIZE + 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "MZQ over max not clean" );
    mzdsk_qd_doc_free ( &doc );
    free ( buf );
    return 0;
}


/* ========================================================================
 * Dokument
 * ======================================================================== */


/** @brief doc_free je bezpečné na vynulovaném dokumentu, opakovaně i s NULL; chyba nechá dokument beze změny. */
static int test_qd_doc_lifecycle ( void ) {
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    mzdsk_qd_doc_free ( &doc );
    mzdsk_qd_doc_free ( &doc );
    mzdsk_qd_doc_free ( NULL );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "empty doc not clean" );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( NULL ), "NULL not clean" );
    TEST_ASSERT ( !mzdsk_qd_findings_clean ( NULL ), "NULL findings not clean" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_ERR_LIB );

    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
    uint8_t *data = doc.img.data;

    /* vynucený QDF bez hlavičky selže a dokument zůstane */
    static const uint8_t junk[32] = { 0 };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, junk, sizeof ( junk ) ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT ( doc.img.data == data, "doc unchanged after failure" );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "doc still clean" );

    /* úspěch nahradí obsah */
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_QDF );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "replaced doc clean" );

    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT_NULL ( doc.img.data );
    TEST_ASSERT_NULL ( doc.dir.entries );
    TEST_ASSERT ( !doc.dir_ok, "freed doc has no dir" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Texty výsledků a nálezů: anglické, nikdy NULL, neplatný kód dá obecný text. */
static int test_qd_strings ( void ) {
    for ( int r = MZDSK_QD_OK; r <= MZDSK_QD_ERR_UNSUPPORTED; r++ ) {
        const char *s = mzdsk_qd_res_string ( ( en_MZDSK_QD_RES ) r );
        TEST_ASSERT ( s && s[0], "res string" );
        TEST_ASSERT_NEQ_STR ( s, "Unknown error" );
    };
    TEST_ASSERT_EQ_STR ( mzdsk_qd_res_string ( ( en_MZDSK_QD_RES ) 999 ), "Unknown error" );
    for ( int f = 0; f < MZDSK_QD_F_COUNT; f++ ) {
        const char *s = mzdsk_qd_finding_msgid ( ( en_MZDSK_QD_FINDING ) f );
        TEST_ASSERT ( s && s[0], "finding msgid" );
        TEST_ASSERT_NEQ_STR ( s, "Unknown finding" );
    };
    TEST_ASSERT_EQ_STR ( mzdsk_qd_finding_msgid ( MZDSK_QD_F_COUNT ), "Unknown finding" );
    return 0;
}


/** @brief Soubor nad MZDSK_QD_LOAD_MAX se odmítne MZDSK_QD_ERR_LIMIT; neexistující soubor dá ERR_IO. */
static int test_qd_load_limit ( void ) {
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2], path[TEST_TMP_PATH_MAX * 3];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_limit" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( path, sizeof ( path ), "%s/big.mzq", tmp );

    size_t size = ( size_t ) MZDSK_QD_LOAD_MAX + 1;
    uint8_t *big = calloc ( 1, size );
    TEST_ASSERT_NOT_NULL ( big );
    int wrc = test_write_file_utf8 ( path, big, size );
    free ( big );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    en_MZDSK_QD_RES res = ( wrc == 0 ) ? mzdsk_qd_doc_load ( &doc, path ) : MZDSK_QD_OK;
    test_remove_utf8 ( path, 0 );

    snprintf ( path, sizeof ( path ), "%s/missing.mzq", tmp );
    en_MZDSK_QD_RES res_missing = mzdsk_qd_doc_load ( &doc, path );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( wrc, 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_QD_ERR_LIMIT );
    TEST_ASSERT_NULL ( doc.img.data );
    TEST_ASSERT_EQ_INT ( res_missing, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &doc, NULL ), MZDSK_QD_ERR_IO );
    return 0;
}


/** @brief Načtení z cesty s diakritikou (`<tmp>/Jiří/žluť.qdf`); soubor, který není QD, dá NOT_QD. */
static int test_qd_load_utf8_path ( void ) {
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2];
    char dir[TEST_TMP_PATH_MAX * 3], path[TEST_TMP_PATH_MAX * 4], path_bad[TEST_TMP_PATH_MAX * 4];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_utf8" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( dir, sizeof ( dir ), "%s/Jiří", tmp );
    snprintf ( path, sizeof ( path ), "%s/žluť.qdf", dir );
    snprintf ( path_bad, sizeof ( path_bad ), "%s/žluť.mzq", dir );

    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    int mrc = test_mkdir_utf8 ( dir );
    int wrc = ( mrc == 0 ) ? test_write_file_utf8 ( path, img.data, img.size ) : 1;
    static const uint8_t bad[16] = { 'n', 'o', 't', ' ', 'q', 'd' };
    int wrc_bad = ( mrc == 0 ) ? test_write_file_utf8 ( path_bad, bad, sizeof ( bad ) ) : 1;
    qd_image_free ( &img );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    en_MZDSK_QD_RES res = ( wrc == 0 ) ? mzdsk_qd_doc_load ( &doc, path ) : MZDSK_QD_ERR_IO;
    en_MZDSK_QD_RES res_bad = ( wrc_bad == 0 ) ? mzdsk_qd_doc_load ( &doc, path_bad ) : MZDSK_QD_ERR_IO;
    bool clean = mzdsk_qd_doc_is_clean ( &doc );
    en_QD_FORMAT format = doc.img.format;
    uint32_t size = doc.img.size;
    mzdsk_qd_doc_free ( &doc );

    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( path_bad, 0 );
    test_remove_utf8 ( dir, 1 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( mrc, 0 );
    TEST_ASSERT_EQ_INT ( wrc, 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_QD_OK );
    /* NOT_QD nechá předchozí dokument */
    TEST_ASSERT_EQ_INT ( res_bad, MZDSK_QD_ERR_NOT_QD );
    TEST_ASSERT_EQ_INT ( format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_UINT ( size, QD_QDF_FILE_SIZE );
    TEST_ASSERT ( clean, "loaded QDF clean" );
    return 0;
}


/* ========================================================================
 * Operace se soubory (mzdsk_qd_ops.c)
 * ======================================================================== */


/**
 * @brief Snímek dokumentu pro kontrolu "beze změny": kopie bajtů obrazu, revize a počet nálezů.
 *
 * Vlastnictví: `data` alokuje test_snap_take(), uvolní test_snap_free().
 */
typedef struct st_TEST_SNAP {
    uint8_t *data;                  /**< kopie img.data */
    uint32_t size;                  /**< img.size */
    uint32_t revision;              /**< revize */
    st_MZDSK_QD_FINDINGS findings;  /**< nálezy */
    uint32_t n_entries;             /**< soubory ve výpisu */
} st_TEST_SNAP;


/**
 * @brief Uloží snímek dokumentu.
 * @param s Výstup.
 * @param doc Dokument.
 * @return 0 = OK, 1 = alokace selhala.
 */
static int test_snap_take ( st_TEST_SNAP *s, const st_MZDSK_QD_DOC *doc ) {
    memset ( s, 0, sizeof ( *s ) );
    s->data = malloc ( doc->img.size ? doc->img.size : 1 );
    if ( !s->data ) return 1;
    if ( doc->img.size ) memcpy ( s->data, doc->img.data, doc->img.size );
    s->size = doc->img.size;
    s->revision = doc->revision;
    s->findings = doc->findings;
    s->n_entries = doc->dir.n_entries;
    return 0;
}


/**
 * @brief Zjistí, zda dokument odpovídá snímku (bajty, revize, nálezy, počet souborů).
 * @param s Snímek.
 * @param doc Dokument.
 * @return true = beze změny.
 */
static bool test_snap_same ( const st_TEST_SNAP *s, const st_MZDSK_QD_DOC *doc ) {
    if ( ( doc->img.size != s->size ) || ( doc->revision != s->revision ) ) return false;
    if ( doc->dir.n_entries != s->n_entries ) return false;
    if ( 0 != memcmp ( &doc->findings, &s->findings, sizeof ( s->findings ) ) ) return false;
    return ( s->size == 0 ) || ( 0 == memcmp ( doc->img.data, s->data, s->size ) );
}


/**
 * @brief Uvolní snímek.
 * @param s Snímek.
 */
static void test_snap_free ( st_TEST_SNAP *s ) {
    free ( s->data );
    memset ( s, 0, sizeof ( *s ) );
}


/**
 * @brief Sestaví MZF v paměti (typ OBJ, jméno ASCII, tělo podle semínka, komentář s nenulovými bajty).
 * @param mzf Výstup; tělo uvolní volající free ( mzf->body ).
 * @param name Jméno v ASCII (nejvýš 16 znaků).
 * @param len Délka těla.
 * @param seed Semínko obsahu těla.
 * @return 0 = OK, 1 = alokace selhala.
 */
static int test_make_mzf ( st_MZF *mzf, const char *name, uint32_t len, uint8_t seed ) {
    memset ( mzf, 0, sizeof ( *mzf ) );
    mzf->header.ftype = 0x01;
    memset ( mzf->header.fname.name, MZF_FNAME_TERMINATOR, sizeof ( mzf->header.fname.name ) );
    memcpy ( mzf->header.fname.name, name, strlen ( name ) );
    mzf->header.fname.terminator = MZF_FNAME_TERMINATOR;
    mzf->header.fsize = ( uint16_t ) len;
    mzf->header.fstrt = 0x1234;
    mzf->header.fexec = 0x5678;
    for ( uint32_t i = 0; i < sizeof ( mzf->header.cmnt ); i++ ) mzf->header.cmnt[i] = ( uint8_t ) ( 0x40 + i );
    mzf->body = malloc ( len ? len : 1 );
    if ( !mzf->body ) return 1;
    for ( uint32_t i = 0; i < len; i++ ) mzf->body[i] = ( uint8_t ) ( i * 7 + seed );
    mzf->body_size = len;
    return 0;
}


/**
 * @brief Přidá soubor do dokumentu přes mzdsk_qd_put_mzf() (jméno ASCII, tělo podle semínka).
 * @param doc Dokument.
 * @param name Jméno.
 * @param len Délka těla.
 * @param seed Semínko těla.
 * @return Výsledek mzdsk_qd_put_mzf(); MZDSK_QD_ERR_LIB při selhání alokace v testu.
 */
static en_MZDSK_QD_RES test_put ( st_MZDSK_QD_DOC *doc, const char *name, uint32_t len, uint8_t seed ) {
    st_MZF mzf;
    if ( test_make_mzf ( &mzf, name, len, seed ) ) return MZDSK_QD_ERR_LIB;
    en_MZDSK_QD_RES res = mzdsk_qd_put_mzf ( doc, &mzf, QD_CONV_PLAIN, NULL );
    free ( mzf.body );
    return res;
}


/**
 * @brief Vytvoří naformátovaný dokument z obrazu knihovny qd (nezávisle na mzdsk_qd_create()).
 * @param doc Výstup (vynulovaný).
 * @param qdf 1 = QDF, 0 = MZQ.
 * @return Výsledek mzdsk_qd_doc_from_buffer(); MZDSK_QD_ERR_LIB při chybě knihovny.
 */
static en_MZDSK_QD_RES test_new_doc ( st_MZDSK_QD_DOC *doc, int qdf ) {
    st_QD_IMAGE img;
    memset ( doc, 0, sizeof ( *doc ) );
    if ( QD_OK != ( qdf ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ) ) ) return MZDSK_QD_ERR_LIB;
    return test_doc_from_image ( doc, &img );
}


/**
 * @brief Jméno QD (17 B) z ASCII textu pro testy (EU).
 * @param text Jméno.
 * @param name Výstup.
 * @return Výsledek mzdsk_qd_name_from_utf8().
 */
static en_MZDSK_QD_RES test_name ( const char *text, uint8_t name[MZDSK_QD_NAME_SIZE] ) {
    return mzdsk_qd_name_from_utf8 ( text, false, name );
}


/** @brief Put MZF 300 B do QDF i MZQ a Get vrátí bajtově totéž tělo a stejná pole hlavičky. */
static int test_qd_put_get_roundtrip ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        st_MZF mzf;
        TEST_ASSERT_EQ_INT ( test_make_mzf ( &mzf, "ROUNDTRIP", 300, 0x11 ), 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzf ( &doc, &mzf, QD_CONV_PLAIN, NULL ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after put" );

        st_MZF *out = NULL;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( &doc, 0, &out ), MZDSK_QD_OK );
        TEST_ASSERT_NOT_NULL ( out );
        TEST_ASSERT_EQ_UINT ( out->header.ftype, mzf.header.ftype );
        TEST_ASSERT_EQ_MEM ( &out->header.fname, &mzf.header.fname, sizeof ( mzf.header.fname ) );
        TEST_ASSERT_EQ_UINT ( out->header.fsize, 300 );
        TEST_ASSERT_EQ_UINT ( out->header.fstrt, 0x1234 );
        TEST_ASSERT_EQ_UINT ( out->header.fexec, 0x5678 );
        TEST_ASSERT_EQ_MEM ( out->header.cmnt, mzf.header.cmnt, QD_HEADER_CMNT_SIZE );
        TEST_ASSERT ( out->body_size >= 300, "body size" );
        TEST_ASSERT_EQ_MEM ( out->body, mzf.body, 300 );
        mzf_free ( out );

        st_QD_FILE_HEADER hdr;
        uint8_t *body = NULL;
        uint32_t len = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &hdr, &body, &len ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( len, 300 );
        TEST_ASSERT_EQ_MEM ( body, mzf.body, 300 );
        TEST_ASSERT_EQ_UINT ( hdr.fsize, 300 );
        TEST_ASSERT_EQ_UINT ( hdr.fstrt, 0x1234 );
        TEST_ASSERT_EQ_UINT ( hdr.fexec, 0x5678 );
        TEST_ASSERT_EQ_MEM ( hdr.fname, &mzf.header.fname, MZDSK_QD_NAME_SIZE );
        free ( body );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( &doc, 1, &out ), MZDSK_QD_ERR_INDEX );
        free ( mzf.body );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Dva Put po sobě nechají obraz čistý (QDF i MZQ), revize 2, oba soubory v pořadí. */
static int test_qd_put_twice_stays_clean ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "FIRST", 1000, 0x01 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "SECOND", 5000, 0x02 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 2 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 2 );
        TEST_ASSERT_EQ_UINT ( doc.dir.entries[0].body_size, 1000 );
        TEST_ASSERT_EQ_UINT ( doc.dir.entries[1].body_size, 5000 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after two puts" );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Put, po kterém by MZQ přesáhl QD_MZQ_MAX_SIZE: ERR_LIB s NO_SPACE, bajty a revize beze změny. */
static int test_qd_put_mzq_limit ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "BIG", 0xFFFF, 0x05 ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.img.size > QD_MZQ_FORMATTED_SIZE, "MZQ grew" );
    TEST_ASSERT ( doc.img.size <= QD_MZQ_MAX_SIZE, "MZQ within limit" );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after big put" );

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "MORE", 20000, 0x06 ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_NO_SPACE );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "doc unchanged" );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Put se jménem, které na disku už je (z MZF i přes name_override): ERR_EXISTS, dokument beze změny. */
static int test_qd_put_exists ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "GAME", 100, 0x01 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "OTHER", 100, 0x02 ), MZDSK_QD_OK );

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "GAME", 50, 0x03 ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after EXISTS" );

    st_MZF mzf;
    uint8_t name[MZDSK_QD_NAME_SIZE];
    TEST_ASSERT_EQ_INT ( test_make_mzf ( &mzf, "FREE", 50, 0x04 ), 0 );
    TEST_ASSERT_EQ_INT ( test_name ( "OTHER", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzf ( &doc, &mzf, QD_CONV_PLAIN, name ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after override EXISTS" );

    /* name_override s volným jménem: soubor dostane jméno z override */
    TEST_ASSERT_EQ_INT ( test_name ( "RENAMED", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzf ( &doc, &mzf, QD_CONV_PLAIN, name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
    TEST_ASSERT_EQ_MEM ( doc.dir.entries[2].hdr.fname, name, MZDSK_QD_NAME_SIZE );

    free ( mzf.body );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Úpravy nad nečistým obrazem odmítne NOT_CLEAN; bajty, revize a nálezy beze změny. */
static int test_qd_put_not_clean_refused ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FILE", 200, 0x01 ), MZDSK_QD_OK );
    uint8_t *track = qd_image_track ( &doc.img, NULL );
    track[doc.space.used + 100] = 0x12;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "not clean" );

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "NEW", 10, 0x02 ), MZDSK_QD_ERR_NOT_CLEAN );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after put" );

    uint8_t name[MZDSK_QD_NAME_SIZE];
    TEST_ASSERT_EQ_INT ( test_name ( "NEWNAME", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 0, name ), MZDSK_QD_ERR_NOT_CLEAN );
    st_QD_FILE_HEADER hdr = doc.dir.entries[0].hdr;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &hdr ), MZDSK_QD_ERR_NOT_CLEAN );
    uint32_t idx = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &idx, 1 ), MZDSK_QD_ERR_NOT_CLEAN );
    static const uint8_t body[4] = { 1, 2, 3, 4 };
    hdr.fsize = 4;
    memcpy ( hdr.fname, name, MZDSK_QD_NAME_SIZE );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &hdr, body, 4 ), MZDSK_QD_ERR_NOT_CLEAN );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after all edits" );

    /* čtení nad nečistým obrazem jde */
    st_MZF *out = NULL;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( &doc, 0, &out ), MZDSK_QD_OK );
    mzf_free ( out );

    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Put QD na QD zachová bajty 12h a 13h (`extra`) i celých 38 B komentáře (QDF -> MZQ a QDF -> QDF). */
static int test_qd_put_entry_keeps_extra ( void ) {
    st_QD_FILE_HEADER src;
    memset ( &src, 0, sizeof ( src ) );
    src.ftype = 0x02;
    TEST_ASSERT_EQ_INT ( test_name ( "EXTRA", src.fname ), MZDSK_QD_OK );
    src.extra[0] = 0x12;
    src.extra[1] = 0x34;
    src.fsize = 123;
    src.fstrt = 0x2000;
    src.fexec = 0x2010;
    for ( uint32_t i = 0; i < QD_HEADER_CMNT_SIZE; i++ ) src.cmnt[i] = ( uint8_t ) ( 0xC0 + i );
    uint8_t body[123];
    for ( uint32_t i = 0; i < sizeof ( body ); i++ ) body[i] = ( uint8_t ) ( 0xFF - i );

    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &src, body, sizeof ( body ) ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdr;
        uint8_t *got = NULL;
        uint32_t len = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &hdr, &got, &len ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_MEM ( &hdr, &src, sizeof ( src ) );
        TEST_ASSERT_EQ_UINT ( len, sizeof ( body ) );
        TEST_ASSERT_EQ_MEM ( got, body, sizeof ( body ) );
        free ( got );

        /* nesouhlas fsize a délky těla knihovna odmítne */
        st_QD_FILE_HEADER bad = src;
        TEST_ASSERT_EQ_INT ( test_name ( "BAD", bad.fname ), MZDSK_QD_OK );
        bad.fsize = 10;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &bad, body, sizeof ( body ) ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_ARG );
        TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Rename změní jen jméno: ostatní bajty obrazu stejné (mimo blok hlavičky), u QDF sedí CRC. */
static int test_qd_rename_only_name ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "ALPHA", 300, 0x01 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "BETA", 400, 0x02 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "GAMMA", 500, 0x03 ), MZDSK_QD_OK );

        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        st_QD_FILE_HEADER old = doc.dir.entries[1].hdr;
        const st_QD_BLOCK *hb = &doc.dir.layout.blocks[doc.dir.entries[1].header_block];
        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        uint32_t ra = base + hb->payload_offset;
        uint32_t rb = base + hb->end;

        uint8_t name[MZDSK_QD_NAME_SIZE];
        TEST_ASSERT_EQ_INT ( test_name ( "ALPHA", name ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 1, name ), MZDSK_QD_ERR_EXISTS );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after EXISTS" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 3, name ), MZDSK_QD_ERR_INDEX );

        TEST_ASSERT_EQ_INT ( test_name ( "RENAMED BETA", name ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 1, name ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, snap.revision + 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after rename" );
        TEST_ASSERT_EQ_UINT ( doc.img.size, snap.size );
        for ( uint32_t i = 0; i < snap.size; i++ ) {
            if ( ( i >= ra ) && ( i < rb ) ) continue;
            if ( doc.img.data[i] != snap.data[i] ) TEST_FAIL ( "byte outside the header block changed" );
        };
        st_QD_FILE_HEADER now = doc.dir.entries[1].hdr;
        TEST_ASSERT_EQ_MEM ( now.fname, name, MZDSK_QD_NAME_SIZE );
        memcpy ( now.fname, old.fname, MZDSK_QD_NAME_SIZE );
        TEST_ASSERT_EQ_MEM ( &now, &old, sizeof ( old ) );
        if ( f ) {
            hb = &doc.dir.layout.blocks[doc.dir.entries[1].header_block];
            TEST_ASSERT_EQ_INT ( hb->tail, QD_TAIL_CRC_OK );
        };

        /* vlastní jméno znovu smí */
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 1, name ), MZDSK_QD_OK );
        /* neplatné jméno (bez znaku před 0Dh) */
        memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 0, name ), MZDSK_QD_ERR_NAME );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief set_header se změněnou velikostí vrátí ERR_VERIFY a nic nezapíše; změna adresy projde. */
static int test_qd_set_header_fsize_refused ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "PROG", 256, 0x01 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "DATA", 128, 0x02 ), MZDSK_QD_OK );

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    st_QD_FILE_HEADER hdr = doc.dir.entries[0].hdr;
    hdr.fsize = 257;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &hdr ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after fsize change" );

    hdr = doc.dir.entries[0].hdr;
    hdr.fstrt = 0x3000;
    hdr.fexec = 0x3003;
    hdr.extra[0] = 0x55;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &hdr ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.revision, snap.revision + 1 );
    TEST_ASSERT_EQ_MEM ( &doc.dir.entries[0].hdr, &hdr, sizeof ( hdr ) );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after set_header" );

    /* jméno jiného souboru */
    TEST_ASSERT_EQ_INT ( test_name ( "DATA", hdr.fname ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &hdr ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 2, &hdr ), MZDSK_QD_ERR_INDEX );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Delete prostředního souboru a pak dvou najednou: zbylé hlavičky a těla stejné a ve stejném pořadí. */
static int test_qd_delete_middle_and_multi ( void ) {
    static const char *names[4] = { "AAA", "BBB", "CCC", "DDD" };
    static const uint32_t lens[4] = { 100, 2000, 300, 4000 };
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdrs[4];
        uint8_t *bodies[4];
        uint32_t blens[4];
        for ( int i = 0; i < 4; i++ ) {
            TEST_ASSERT_EQ_INT ( test_put ( &doc, names[i], lens[i], ( uint8_t ) ( 0x10 * i ) ), MZDSK_QD_OK );
        };
        for ( uint32_t i = 0; i < 4; i++ ) {
            TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, i, &hdrs[i], &bodies[i], &blens[i] ), MZDSK_QD_OK );
        };
        uint32_t size = doc.img.size;

        /* chybné indexy: dokument beze změny */
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        uint32_t dup[2] = { 1, 1 };
        uint32_t out_of_range[1] = { 4 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, dup, 2 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, out_of_range, 1 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, dup, 0 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, NULL, 1 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after bad indexes" );
        test_snap_free ( &snap );

        uint32_t middle = 1;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &middle, 1 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        TEST_ASSERT_EQ_UINT ( doc.img.size, size );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after delete" );
        static const uint32_t left1[3] = { 0, 2, 3 };
        for ( uint32_t i = 0; i < 3; i++ ) {
            st_QD_FILE_HEADER h;
            uint8_t *b = NULL;
            uint32_t l = 0;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, i, &h, &b, &l ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_MEM ( &h, &hdrs[left1[i]], sizeof ( h ) );
            TEST_ASSERT_EQ_UINT ( l, blens[left1[i]] );
            TEST_ASSERT_EQ_MEM ( b, bodies[left1[i]], l );
            free ( b );
        };

        /* dva najednou v libovolném pořadí: DDD (2) a AAA (0), zbude CCC */
        uint32_t two[2] = { 2, 0 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, two, 2 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 6 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after multi delete" );
        st_QD_FILE_HEADER h;
        uint8_t *b = NULL;
        uint32_t l = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &h, &b, &l ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_MEM ( &h, &hdrs[2], sizeof ( h ) );
        TEST_ASSERT_EQ_MEM ( b, bodies[2], l );
        free ( b );

        for ( int i = 0; i < 4; i++ ) free ( bodies[i] );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Format nad nečistým, nenaformátovaným i plným obrazem: čistý, 0 souborů, revize + 1. */
static int test_qd_format_any_image ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        /* nečistý obraz se soubory */
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "FILE", 200, 0x01 ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        track[doc.space.used + 100] = 0x12;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "not clean before format" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
        TEST_ASSERT_EQ_UINT ( doc.revision, 2 );
        mzdsk_qd_doc_free ( &doc );

        /* nenaformátovaný obraz */
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_blank ( &img ) : qd_mzq_new_blank ( &img, QD_MZQ_FORMATTED_SIZE ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "blank not clean" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format of blank" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
        TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
        TEST_ASSERT_EQ_UINT ( doc.img.size, f ? QD_QDF_FILE_SIZE : QD_MZQ_FORMATTED_SIZE );
        mzdsk_qd_doc_free ( &doc );
    };

    /* dokument bez dat */
    st_MZDSK_QD_DOC empty;
    memset ( &empty, 0, sizeof ( empty ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &empty ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( empty.lib_err, QD_ERROR_ARG );
    TEST_ASSERT_NULL ( empty.img.data );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( NULL ), MZDSK_QD_ERR_LIB );
    return 0;
}


/** @brief Create: QDF 81 936 B a MZQ QD_MZQ_FORMATTED_SIZE čisté bez souborů, blank nečistý; chyba nechá obsah. */
static int test_qd_create_variants ( void ) {
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, false ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_UINT ( doc.img.size, 81936 );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "QDF clean" );
    TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
    TEST_ASSERT_EQ_UINT ( doc.revision, 0 );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_MZQ, false ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_UINT ( doc.img.size, QD_MZQ_FORMATTED_SIZE );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "MZQ clean" );
    TEST_ASSERT_EQ_UINT ( doc.revision, 1 );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.img.size, 81936 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "QDF blank not clean" );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_NO_COUNT], 1 );
    TEST_ASSERT_EQ_UINT ( doc.revision, 2 );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_UINT ( doc.img.size, QD_MZQ_FORMATTED_SIZE );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "MZQ blank not clean" );
    TEST_ASSERT_EQ_UINT ( doc.revision, 3 );

    /* neplatný formát: chyba, obsah zůstane */
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_UNKNOWN, false ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_ARG );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after bad format" );
    test_snap_free ( &snap );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( NULL, QD_FORMAT_QDF, false ), MZDSK_QD_ERR_LIB );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief name_from_utf8 odmítne 17 znaků, znak mimo Sharp MZ ASCII, řídicí znak a prázdné jméno. */
static int test_qd_name_from_utf8_rejects ( void ) {
    uint8_t name[MZDSK_QD_NAME_SIZE];
    uint8_t keep[MZDSK_QD_NAME_SIZE];
    memset ( name, 0xA5, sizeof ( name ) );
    memcpy ( keep, name, sizeof ( keep ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "ABCDEFGHIJKLMNOPQ", false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "GAME\xC5\x98", false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "A\rB", false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "", false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "AB\xC3", false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( NULL, false, name ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_MEM ( name, keep, sizeof ( name ) );

    /* 16 znaků projde, 0Dh je na konci */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "ABCDEFGHIJKLMNOP", false, name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_MEM ( name, "ABCDEFGHIJKLMNOP", 16 );
    TEST_ASSERT_BYTE ( name, 16, 0x0D );

    /* krátké jméno: zbytek vyplněný 0Dh; ü je v EU 0ADh; zpět do UTF-8 */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_from_utf8 ( "M\xC3\xBC" "LL", false, name ), MZDSK_QD_OK );
    static const uint8_t exp[MZDSK_QD_NAME_SIZE] = { 'M', 0xAD, 'L', 'L', 0x0D, 0x0D, 0x0D, 0x0D, 0x0D,
                                                     0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D };
    TEST_ASSERT_EQ_MEM ( name, exp, sizeof ( exp ) );
    char utf8[64];
    mzdsk_qd_name_to_utf8 ( name, false, utf8, sizeof ( utf8 ) );
    TEST_ASSERT_EQ_STR ( utf8, "M\xC3\xBC" "LL" );
    mzdsk_qd_name_to_utf8 ( name, false, utf8, 3 );
    TEST_ASSERT_EQ_STR ( utf8, "M" );
    mzdsk_qd_name_to_utf8 ( NULL, false, utf8, sizeof ( utf8 ) );
    TEST_ASSERT_EQ_STR ( utf8, "" );
    return 0;
}


/** @brief Auto rename: GAME -> GAME~1, 16 znaků -> 14 + ~1, obsazené ~1 -> ~2. */
static int test_qd_name_auto_rename ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "GAME", 10, 0x01 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "ABCDEFGHIJKLMNOP", 10, 0x02 ), MZDSK_QD_OK );

    uint8_t name[MZDSK_QD_NAME_SIZE], out[MZDSK_QD_NAME_SIZE], exp[MZDSK_QD_NAME_SIZE];
    TEST_ASSERT_EQ_INT ( test_name ( "GAME", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_auto_rename ( &doc, name, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_name ( "GAME~1", exp ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_MEM ( out, exp, sizeof ( exp ) );
    TEST_ASSERT_BYTE ( out, 4, 0x94 );

    TEST_ASSERT_EQ_INT ( test_name ( "ABCDEFGHIJKLMNOP", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_auto_rename ( &doc, name, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_name ( "ABCDEFGHIJKLMN~1", exp ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_MEM ( out, exp, sizeof ( exp ) );

    /* obsazené GAME~1 -> GAME~2 */
    TEST_ASSERT_EQ_INT ( test_name ( "GAME~1", exp ), MZDSK_QD_OK );
    st_MZF mzf;
    TEST_ASSERT_EQ_INT ( test_make_mzf ( &mzf, "X", 10, 0x03 ), 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzf ( &doc, &mzf, QD_CONV_PLAIN, exp ), MZDSK_QD_OK );
    free ( mzf.body );
    TEST_ASSERT_EQ_INT ( test_name ( "GAME", name ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_auto_rename ( &doc, name, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_name ( "GAME~2", exp ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_MEM ( out, exp, sizeof ( exp ) );

    memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_name_auto_rename ( &doc, name, out ), MZDSK_QD_ERR_NAME );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Testovací háček poruší bajt těla jiného souboru po volání knihovny: ERR_VERIFY, dokument beze změny.
 *
 * MZQ nemá CRC, takže změnu nepozná rozbor ani nálezy, jen porovnání ostatních souborů.
 * Pokrývá Put MZF, Put entry, Rename, Set header, Delete a Format; QDF zvlášť
 * test_qd_verify_catches_change_qdf().
 */
static int test_qd_verify_catches_change ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FIRST", 500, 0x01 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "SECOND", 500, 0x02 ), MZDSK_QD_OK );
    uint32_t body0 = doc.dir.layout.blocks[doc.dir.entries[0].body_block].payload_offset + 10;

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );

    /* Put */
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "THIRD", 100, 0x03 ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (put)" );

    /* Rename druhého souboru */
    uint8_t name[MZDSK_QD_NAME_SIZE];
    TEST_ASSERT_EQ_INT ( test_name ( "NEWNAME", name ), MZDSK_QD_OK );
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 1, name ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (rename)" );

    /* Delete druhého souboru */
    uint32_t idx = 1;
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &idx, 1 ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (delete)" );

    /* Set header druhého souboru (jiná adresa) */
    st_QD_FILE_HEADER hdr = doc.dir.entries[1].hdr;
    hdr.fstrt = 0x4000;
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 1, &hdr ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (set_header)" );

    /* Put entry (celá hlavička QD) */
    static const uint8_t ebody[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    TEST_ASSERT_EQ_INT ( test_name ( "ENTRY", hdr.fname ), MZDSK_QD_OK );
    hdr.fsize = sizeof ( ebody );
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &hdr, ebody, sizeof ( ebody ) ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (put_entry)" );

    /* Format: nula před blokem s počtem změněná na 0FFh = neznámá data, výsledek není čistý */
    mzdsk_qd_test_corrupt_after_op ( 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (format)" );

    /* háček je jednorázový: další úprava projde */
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "THIRD", 100, 0x03 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.revision, snap.revision + 1 );
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Testovací háček v QDF: Put, Set header a Create s porušeným bajtem vrátí ERR_VERIFY, dokument beze změny.
 *
 * U Put a Set header poruší tělo prvního souboru (vadné CRC i jiné tělo), u Create
 * nulu v mezeře před blokem s počtem.
 */
static int test_qd_verify_catches_change_qdf ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FIRST", 700, 0x01 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "SECOND", 300, 0x02 ), MZDSK_QD_OK );
    uint32_t body0 = doc.dir.layout.blocks[doc.dir.entries[0].body_block].payload_offset + 5;

    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );

    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "THIRD", 100, 0x03 ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (QDF put)" );

    st_QD_FILE_HEADER hdr = doc.dir.entries[1].hdr;
    hdr.fexec = 0x4321;
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 1, &hdr ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (QDF set_header)" );

    mzdsk_qd_test_corrupt_after_op ( 100 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, false ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after verify failure (QDF create)" );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 1, &hdr ), MZDSK_QD_OK );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Háček převezme každá úprava na svém začátku: úprava, která skončí dřív, ho zahodí a další projde. */
static int test_qd_verify_hook_consumed_by_early_exit ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FIRST", 500, 0x01 ), MZDSK_QD_OK );
    uint32_t body0 = doc.dir.layout.blocks[doc.dir.entries[0].body_block].payload_offset + 10;

    /* Delete s neplatným indexem skončí před voláním knihovny */
    uint32_t bad = 7;
    mzdsk_qd_test_corrupt_after_op ( body0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &bad, 1 ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "SECOND", 100, 0x02 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.revision, 2 );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Prázdné jméno (0Dh na prvním místě) z hlavičky MZF i z hlavičky QD: ERR_NAME, dokument beze změny. */
static int test_qd_put_empty_name_refused ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FILE", 10, 0x01 ), MZDSK_QD_OK );
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );

    st_MZF mzf;
    TEST_ASSERT_EQ_INT ( test_make_mzf ( &mzf, "", 10, 0x02 ), 0 );
    TEST_ASSERT_BYTE ( mzf.header.fname.name, 0, 0x0D );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzf ( &doc, &mzf, QD_CONV_PLAIN, NULL ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after empty MZF name" );

    st_QD_FILE_HEADER hdr;
    memset ( &hdr, 0, sizeof ( hdr ) );
    memset ( hdr.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( hdr.fname ) );
    hdr.ftype = 0x01;
    hdr.fsize = 10;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &hdr, mzf.body, 10 ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after empty entry name" );

    free ( mzf.body );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief R-E: MZQ delší než QD_MZQ_MAX_SIZE po Format čistý, bez souborů, délka QD_MZQ_FORMATTED_SIZE. */
static int test_qd_format_oversize_mzq ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &img, "FILE", 300, 0x11 ), QD_OK );
    uint32_t big = QD_MZQ_MAX_SIZE + 100;
    uint8_t *buf = calloc ( 1, big );
    TEST_ASSERT_NOT_NULL ( buf );
    memcpy ( buf, img.data, img.size );
    qd_image_free ( &img );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_MZQ, buf, big ), MZDSK_QD_OK );
    free ( buf );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "oversize not clean" );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format" );
    TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
    TEST_ASSERT_EQ_UINT ( doc.img.size, QD_MZQ_FORMATTED_SIZE );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief R-E: QDF s nestandardní rezervou hlavičky po Format čistý, bez souborů, rezerva 5 x 0FFh. */
static int test_qd_format_qdf_nonstd_header ( void ) {
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &img, "FILE", 300, 0x11 ), QD_OK );
    img.data[12] = 0x00;
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &doc, &img ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_SIZE_NONSTD], 1 );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "nonstd header not clean" );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format" );
    TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
    TEST_ASSERT_EQ_UINT ( doc.img.size, QD_QDF_FILE_SIZE );
    TEST_ASSERT_EQ_MEM ( doc.img.data, QD_QDF_SIGNATURE, QD_QDF_SIGNATURE_SIZE );
    for ( uint32_t i = QD_QDF_SIGNATURE_SIZE; i < QD_QDF_HEADER_SIZE; i++ ) {
        TEST_ASSERT_BYTE ( doc.img.data, i, QD_QDF_RESERVED_BYTE );
    };
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Standardní obrazy formátuje dál qd_dir_format(): MZQ delší než naformátovaný, ale v mezi, si délku
 *        ponechá; výsledek je shodný s qd_dir_format() nad týmž obrazem (MZQ i QDF).
 */
static int test_qd_format_standard_unchanged ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img ), QD_OK );
        TEST_ASSERT_EQ_INT ( test_add_file ( &img, "BIG", f ? 30000 : 0xFFFF, 0x22 ), QD_OK );
        if ( !f ) TEST_ASSERT ( img.size > QD_MZQ_FORMATTED_SIZE, "MZQ grew" );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, img.format, img.data, img.size ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean before format" );

        TEST_ASSERT_EQ_INT ( qd_dir_format ( &img ), QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.img.size, img.size );
        TEST_ASSERT_EQ_MEM ( doc.img.data, img.data, img.size );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format" );
        qd_image_free ( &img );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Get u poškozené položky (tělo bez příznaku 05h) vrátí ERR_ENTRY_DAMAGED; NULL argumenty ERR_LIB. */
static int test_qd_get_damaged_entry ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "FILE", 50, 0x01 ), MZDSK_QD_OK );
    const st_QD_BLOCK *bb = &doc.dir.layout.blocks[doc.dir.entries[0].body_block];
    uint8_t *track = qd_image_track ( &doc.img, NULL );
    track[bb->payload_offset - 3] = 0x01;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.dir.n_entries == 1, "entry listed" );
    TEST_ASSERT ( doc.dir.entries[0].flags != 0, "entry flagged" );
    st_MZF *out = NULL;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( &doc, 0, &out ), MZDSK_QD_ERR_ENTRY_DAMAGED );
    TEST_ASSERT_NULL ( out );
    st_QD_FILE_HEADER hdr;
    uint8_t *body = NULL;
    uint32_t len = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &hdr, &body, &len ), MZDSK_QD_ERR_ENTRY_DAMAGED );
    TEST_ASSERT_NULL ( body );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( NULL, 0, &out ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, NULL, &body, &len ), MZDSK_QD_ERR_LIB );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/* ========================================================================
 * Převod a uložení (mzdsk_qd_io.c)
 * ======================================================================== */


/**
 * @brief Zjistí, zda dva dokumenty nesou stejné soubory ve stejném pořadí (celé hlavičky a těla).
 * @param a První dokument s platným výpisem.
 * @param b Druhý dokument s platným výpisem.
 * @return 0 = shoda; 1 = liší se nebo Get selhal.
 */
static int test_same_files ( const st_MZDSK_QD_DOC *a, const st_MZDSK_QD_DOC *b ) {
    if ( !a->dir_ok || !b->dir_ok || ( a->dir.n_entries != b->dir.n_entries ) ) return 1;
    for ( uint32_t i = 0; i < a->dir.n_entries; i++ ) {
        st_QD_FILE_HEADER ha, hb;
        uint8_t *ba = NULL, *bb = NULL;
        uint32_t la = 0, lb = 0;
        int differ = 1;
        if ( ( MZDSK_QD_OK == mzdsk_qd_get_entry ( a, i, &ha, &ba, &la ) )
             && ( MZDSK_QD_OK == mzdsk_qd_get_entry ( b, i, &hb, &bb, &lb ) ) ) {
            differ = ( ha.ftype != hb.ftype ) || memcmp ( ha.fname, hb.fname, sizeof ( ha.fname ) )
                     || memcmp ( ha.extra, hb.extra, sizeof ( ha.extra ) ) || ( ha.fsize != hb.fsize )
                     || ( ha.fstrt != hb.fstrt ) || ( ha.fexec != hb.fexec )
                     || memcmp ( ha.cmnt, hb.cmnt, sizeof ( ha.cmnt ) ) || ( la != lb )
                     || ( la && memcmp ( ba, bb, la ) );
        };
        free ( ba );
        free ( bb );
        if ( differ ) return 1;
    };
    return 0;
}


/**
 * @brief Přečte celý soubor s cestou v UTF-8.
 * @param path Cesta.
 * @param data Výstup: obsah (malloc, aspoň 1 B); uvolní volající free().
 * @param size Výstup: délka.
 * @return 0 = OK, 1 = soubor nejde otevřít nebo přečíst.
 */
static int test_read_file_utf8 ( const char *path, uint8_t **data, size_t *size ) {
    *data = NULL;
    *size = 0;
    FILE *fh = test_fopen_utf8 ( path, "rb" );
    if ( !fh ) return 1;
    size_t cap = 4096, len = 0;
    uint8_t *buf = malloc ( cap );
    while ( buf ) {
        if ( len == cap ) {
            uint8_t *nb = realloc ( buf, cap * 2 );
            if ( !nb ) {
                free ( buf );
                buf = NULL;
                break;
            };
            buf = nb;
            cap *= 2;
        };
        size_t r = fread ( buf + len, 1, cap - len, fh );
        len += r;
        if ( r == 0 ) break;
    };
    int bad = ferror ( fh );
    fclose ( fh );
    if ( !buf || bad ) {
        free ( buf );
        return 1;
    };
    *data = buf;
    *size = len;
    return 0;
}


/**
 * @brief Zjistí, zda soubor obsahuje přesně bajty obrazu.
 * @param path Cesta v UTF-8.
 * @param img Obraz.
 * @return true = stejná délka i bajty.
 */
static bool test_file_equals_image ( const char *path, const st_QD_IMAGE *img ) {
    uint8_t *data = NULL;
    size_t size = 0;
    if ( test_read_file_utf8 ( path, &data, &size ) ) return false;
    bool same = ( size == img->size ) && ( 0 == memcmp ( data, img->data, size ) );
    free ( data );
    return same;
}


/**
 * @brief Zjistí, zda soubor existuje (jde otevřít pro čtení).
 * @param path Cesta v UTF-8.
 * @return true = existuje.
 */
static bool test_file_exists ( const char *path ) {
    FILE *fh = test_fopen_utf8 ( path, "rb" );
    if ( !fh ) return false;
    fclose ( fh );
    return true;
}


/**
 * @brief Dokument se zbytkem bloku počtu po QS v ROM je čistý, přijme Put a převod nepotřebuje souhlas.
 *
 * QDF z knihovny se 2 soubory (blok počtu od QD_GAP_FIRST); blok počtu se
 * stejným počtem se přepíše od 4807 jako v ROM, takže od 4836 zůstane zbytek
 * starého bloku. Dokument je čistý, Put uspěje a výsledek je opět čistý;
 * mzdsk_qd_convert() hlásí `unknown_dropped` 0 a `needs_accept` false.
 */
static int test_qd_rom_count_rewrite_clean ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "PRGA", 32, 0x11 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "PRGB", 300, 0x22 ), MZDSK_QD_OK );
    uint8_t *t = qd_image_track ( &doc.img, NULL );
    TEST_ASSERT_EQ_UINT ( t[QD_GAP_FIRST + 10], QD_MARKER );
    const uint8_t count = t[QD_GAP_FIRST + 11];
    test_rom_count_block ( t, count );
    TEST_ASSERT_EQ_UINT ( t[4836], QD_MARKER );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 0 );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after the ROM count rewrite" );

    st_QD_IMAGE out;
    st_MZDSK_QD_CONV info;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &doc, QD_FORMAT_MZQ, &out, &info ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 0 );
    TEST_ASSERT ( !info.needs_accept, "no accept needed" );
    qd_image_free ( &out );

    /* osamělý AA za blokem a jeho 16h (scénář C-QDF) */
    const uint32_t hdr_end = doc.dir.layout.blocks[1].end + doc.dir.layout.blocks[1].post_sync;
    TEST_ASSERT_EQ_UINT ( t[hdr_end], 0x00 );
    t[hdr_end] = 0xAA;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean with a lone pattern byte" );

    TEST_ASSERT_EQ_INT ( test_put ( &doc, "PRGC", 40, 0x33 ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after Put" );
    TEST_ASSERT ( doc.dir_ok && doc.dir.n_entries == 3, "three files" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Čistý QDF se dvěma soubory -> MZQ -> QDF: bez souhlasu, výsledek čistý se stejnými soubory, zdroj beze změny.
 *
 * Zbytek vzoru po Put je mimo bloky (`rep.stray_bytes` > 0), ale je známý,
 * takže `unknown_dropped` je 0. Převod do téhož formátu je ERR_LIB
 * s QD_ERROR_ARG a výstup zůstane vynulovaný.
 */
static int test_qd_convert_clean_no_accept ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    st_MZDSK_QD_DOC src;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &src, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &src, "FIRST", 300, 0x11 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &src, "SECOND", 1000, 0x22 ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &src ), "source clean" );
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &src ), 0 );

    /* QDF -> MZQ */
    st_QD_IMAGE out;
    st_MZDSK_QD_CONV info;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_MZQ, &out, &info ), MZDSK_QD_OK );
    TEST_ASSERT ( test_snap_same ( &snap, &src ), "source unchanged" );
    TEST_ASSERT ( !info.needs_accept, "clean conversion needs no accept" );
    TEST_ASSERT_EQ_INT ( qd_conv_report_lossy ( &info.rep ), 0 );
    TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 0 );
    TEST_ASSERT ( info.rep.stray_bytes > 0, "pattern remnant outside blocks" );
    TEST_ASSERT_EQ_INT ( info.lib_err, QD_OK );
    TEST_ASSERT_EQ_UINT ( info.rep.blocks_in, 5 );
    TEST_ASSERT_EQ_UINT ( info.rep.blocks_out, 5 );
    TEST_ASSERT_EQ_INT ( out.format, QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_UINT ( out.size, MZDSK_QD_CONVERT_MZQ_PAD );

    st_MZDSK_QD_DOC mzq;
    memset ( &mzq, 0, sizeof ( mzq ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &mzq, &out ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &mzq ), "MZQ result clean" );
    TEST_ASSERT_EQ_INT ( test_same_files ( &src, &mzq ), 0 );

    /* MZQ -> QDF (info smí být NULL) */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &mzq, QD_FORMAT_QDF, &out, &info ), MZDSK_QD_OK );
    TEST_ASSERT ( !info.needs_accept, "clean back conversion needs no accept" );
    TEST_ASSERT_EQ_INT ( out.format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_UINT ( out.size, QD_QDF_FILE_SIZE );
    qd_image_free ( &out );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &mzq, QD_FORMAT_QDF, &out, NULL ), MZDSK_QD_OK );
    st_MZDSK_QD_DOC back;
    memset ( &back, 0, sizeof ( back ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &back, &out ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &back ), "QDF result clean" );
    TEST_ASSERT_EQ_INT ( test_same_files ( &src, &back ), 0 );

    /* stejný formát a neplatné argumenty */
    out.data = ( uint8_t* ) &snap;
    out.size = 1;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_QDF, &out, &info ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( info.lib_err, QD_ERROR_ARG );
    TEST_ASSERT_NULL ( out.data );
    TEST_ASSERT_EQ_UINT ( out.size, 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_UNKNOWN, &out, &info ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( info.lib_err, QD_ERROR_ARG );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( NULL, QD_FORMAT_MZQ, &out, &info ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_MZQ, NULL, &info ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( info.lib_err, QD_ERROR_ARG );
    TEST_ASSERT ( test_snap_same ( &snap, &src ), "source unchanged after refusals" );

    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &back );
    mzdsk_qd_doc_free ( &mzq );
    mzdsk_qd_doc_free ( &src );
    return 0;
}


/**
 * @brief Blok za počtem s vadným CRC: převod projde, ale chce souhlas (knihovna ho za ztrátový nebere).
 *
 * Neznámý bajt mimo bloky chce souhlas také (`unknown_dropped`), i když
 * knihovna sama ztrátu nehlásí.
 */
static int test_qd_convert_lossy_needs_accept ( void ) {
    /* naformátovaný QDF: blok vzoru za rozsahem počtu 0 s poškozeným CRC */
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &img ), QD_OK );
    st_QD_LAYOUT lay;
    TEST_ASSERT_EQ_INT ( qd_image_scan ( &img, &lay ), QD_OK );
    TEST_ASSERT_EQ_UINT ( lay.n_blocks, 2 );
    TEST_ASSERT_EQ_INT ( lay.blocks[1].kind, QD_BLOCK_PATTERN );
    uint32_t crc_at = lay.blocks[1].tail_offset;
    qd_layout_free ( &lay );
    qd_image_track ( &img, NULL )[crc_at] ^= 0xFF;

    st_MZDSK_QD_DOC src;
    memset ( &src, 0, sizeof ( src ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &src, &img ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( src.findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS], 1 );

    st_QD_IMAGE out;
    st_MZDSK_QD_CONV info;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_MZQ, &out, &info ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( info.rep.extra_bad_tails, 1 );
    TEST_ASSERT_EQ_INT ( qd_conv_report_lossy ( &info.rep ), 0 );
    TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 0 );
    TEST_ASSERT ( info.needs_accept, "extra bad tail needs accept" );
    TEST_ASSERT_EQ_INT ( out.format, QD_FORMAT_MZQ );
    TEST_ASSERT_NOT_NULL ( out.data );
    qd_image_free ( &out );
    mzdsk_qd_doc_free ( &src );

    /* čistý QDF se souborem a jedním neznámým bajtem mimo bloky */
    TEST_ASSERT_EQ_INT ( test_new_doc ( &src, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &src, "FILE", 200, 0x33 ), MZDSK_QD_OK );
    uint32_t at = src.space.used + 100;
    uint8_t *track = qd_image_track ( &src.img, NULL );
    TEST_ASSERT ( ( track[at] == 0x55 ) || ( track[at] == 0xAA ), "pattern remnant" );
    track[at] = 0x12;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &src ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( src.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 1 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, QD_FORMAT_MZQ, &out, &info ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 1 );
    TEST_ASSERT_EQ_INT ( qd_conv_report_lossy ( &info.rep ), 0 );
    TEST_ASSERT ( info.rep.stray_bytes > 1, "stray counts the remnant too" );
    TEST_ASSERT ( info.needs_accept, "unknown data needs accept" );
    qd_image_free ( &out );
    mzdsk_qd_doc_free ( &src );
    return 0;
}


/** @brief Zdroj bez jediného bloku (QDF 81 936 B nul za hlavičkou, MZQ samé nuly): ERR_NO_BLOCKS, výstup prázdný. */
static int test_qd_convert_no_blocks ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_QD_IMAGE img;
        TEST_ASSERT_EQ_INT ( f ? qd_qdf_new_blank ( &img ) : qd_mzq_new_blank ( &img, QD_MZQ_FORMATTED_SIZE ), QD_OK );
        if ( f ) TEST_ASSERT_EQ_UINT ( img.size, QD_QDF_FILE_SIZE );
        st_MZDSK_QD_DOC src;
        memset ( &src, 0, sizeof ( src ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &src, &img ), MZDSK_QD_OK );

        st_QD_IMAGE out;
        st_MZDSK_QD_CONV info;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &src, f ? QD_FORMAT_MZQ : QD_FORMAT_QDF, &out, &info ),
                             MZDSK_QD_ERR_NO_BLOCKS );
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_UINT ( out.size, 0 );
        TEST_ASSERT_EQ_UINT ( info.rep.blocks_in, 0 );
        TEST_ASSERT_EQ_UINT ( info.rep.blocks_out, 0 );
        TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 0 );
        TEST_ASSERT_EQ_INT ( info.lib_err, QD_OK );
        mzdsk_qd_doc_free ( &src );
    };
    return 0;
}


/**
 * @brief Uložení do nového souboru (CREATE_MISSING) a přes existující delší soubor: přesně `img.size` B a stejné bajty.
 *
 * Bez CREATE_MISSING chybějící cíl selže ve fázi ORIG_OPEN a nechá úplnou
 * obnovovací kopii; neplatné argumenty dají ERR_IO s fází NONE.
 */
static int test_qd_save_new_and_existing ( void ) {
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2];
    char path[TEST_TMP_PATH_MAX * 3], missing[TEST_TMP_PATH_MAX * 3];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_save" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( path, sizeof ( path ), "%s/out.qdf", tmp );
    snprintf ( missing, sizeof ( missing ), "%s/missing.mzq", tmp );

    st_QD_IMAGE big, small;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &big ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &big, "FILE", 500, 0x5A ), QD_OK );
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &small ), QD_OK );
    TEST_ASSERT ( small.size < big.size, "second image shorter" );

    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    en_MZDSK_QD_RES r_new = mzdsk_qd_save_image ( &big, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    bool new_ok = test_file_equals_image ( path, &big );
    bool new_no_rescue = ( rescue.path == NULL ) && ( rescue.fail_phase == GENERIC_DRIVER_SAVE_PHASE_NONE );
    en_MZDSK_QD_RES r_over = mzdsk_qd_save_image ( &small, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    bool over_ok = test_file_equals_image ( path, &small );
    bool over_no_rescue = ( rescue.path == NULL );

    en_MZDSK_QD_RES r_missing = mzdsk_qd_save_image ( &small, missing, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    en_GENERIC_DRIVER_SAVE_PHASE ph_missing = rescue.fail_phase;
    bool missing_absent = !test_file_exists ( missing );
    bool missing_rescue = ( rescue.path != NULL ) && test_file_equals_image ( rescue.path, &small );
    if ( rescue.path ) test_remove_utf8 ( rescue.path, 0 );
    generic_driver_rescue_forget ( &rescue );

    en_MZDSK_QD_RES r_null_path = mzdsk_qd_save_image ( &small, NULL, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    en_GENERIC_DRIVER_SAVE_PHASE ph_null = rescue.fail_phase;
    int errno_null = rescue.fail_errno;
    st_QD_IMAGE empty;
    memset ( &empty, 0, sizeof ( empty ) );
    en_MZDSK_QD_RES r_empty = mzdsk_qd_save_image ( &empty, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    en_MZDSK_QD_RES r_null_rescue = mzdsk_qd_save_image ( &small, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, NULL );
    bool still_small = test_file_equals_image ( path, &small );
    generic_driver_rescue_forget ( &rescue );

    qd_image_free ( &big );
    qd_image_free ( &small );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( r_new, MZDSK_QD_OK );
    TEST_ASSERT ( new_ok, "new file has exactly the image bytes" );
    TEST_ASSERT ( new_no_rescue, "no rescue after success" );
    TEST_ASSERT_EQ_INT ( r_over, MZDSK_QD_OK );
    TEST_ASSERT ( over_ok, "existing longer file truncated to the image" );
    TEST_ASSERT ( over_no_rescue, "no rescue after overwrite" );
    TEST_ASSERT_EQ_INT ( r_missing, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( ph_missing, GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN );
    TEST_ASSERT ( missing_absent, "missing target not created without CREATE_MISSING" );
    TEST_ASSERT ( missing_rescue, "complete rescue copy kept" );
    TEST_ASSERT_EQ_INT ( r_null_path, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( ph_null, GENERIC_DRIVER_SAVE_PHASE_NONE );
    TEST_ASSERT_EQ_INT ( errno_null, EINVAL );
    TEST_ASSERT_EQ_INT ( r_empty, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( r_null_rescue, MZDSK_QD_ERR_IO );
    TEST_ASSERT ( still_small, "refused saves do not touch the file" );
    return 0;
}


/**
 * @brief Chyba zápisu originálu (ORIG_WRITE): ERR_IO, úplná obnovovací kopie, originál hlášený jako neúplný.
 *
 * Opakované uložení se stejnou strukturou `rescue` (chyba se už nevloží)
 * uspěje, kopii smaže a cíl obsahuje celý obraz.
 */
static int test_qd_save_fault_reports_rescue ( void ) {
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2], path[TEST_TMP_PATH_MAX * 3];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_fault" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( path, sizeof ( path ), "%s/fault.mzq", tmp );

    st_QD_IMAGE old_img, new_img;
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &old_img ), QD_OK );
    TEST_ASSERT_EQ_INT ( qd_mzq_new_formatted ( &new_img ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &new_img, "NEWFILE", 4000, 0x77 ), QD_OK );

    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    en_MZDSK_QD_RES r_old = mzdsk_qd_save_image ( &old_img, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );

    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, 1 );
    en_MZDSK_QD_RES r_fault = mzdsk_qd_save_image ( &new_img, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    en_GENERIC_DRIVER_SAVE_PHASE ph = rescue.fail_phase;
    int fail_errno = rescue.fail_errno;
    char *rescue_path = rescue.path ? strdup ( rescue.path ) : NULL;
    bool rescue_full = rescue_path && test_file_equals_image ( rescue_path, &new_img );
    bool orig_complete = test_file_equals_image ( path, &new_img );
    /* neúplný originál se smí načíst jen bez pádu; výsledek se nehodnotí */
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    ( void ) mzdsk_qd_doc_load ( &doc, path );
    mzdsk_qd_doc_free ( &doc );

    en_MZDSK_QD_RES r_retry = mzdsk_qd_save_image ( &new_img, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    bool retry_ok = test_file_equals_image ( path, &new_img );
    bool retry_no_rescue = ( rescue.path == NULL );
    bool rescue_deleted = rescue_path && !test_file_exists ( rescue_path );
    if ( rescue_path && !rescue_deleted ) test_remove_utf8 ( rescue_path, 0 );
    free ( rescue_path );
    generic_driver_rescue_forget ( &rescue );

    qd_image_free ( &old_img );
    qd_image_free ( &new_img );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( r_old, MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( r_fault, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( ph, GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE );
    TEST_ASSERT ( fail_errno != 0, "errno reported" );
    TEST_ASSERT ( rescue_full, "rescue copy holds the whole image" );
    /* originál je buď celý, nebo ho fáze ORIG_* hlásí jako možná neúplný */
    TEST_ASSERT ( orig_complete || ( ph >= GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN ), "original reported as incomplete" );
    TEST_ASSERT_EQ_INT ( r_retry, MZDSK_QD_OK );
    TEST_ASSERT ( retry_ok, "retry writes the whole image" );
    TEST_ASSERT ( retry_no_rescue, "retry clears the rescue" );
    TEST_ASSERT ( rescue_deleted, "retry deletes the rescue copy" );
    return 0;
}


/**
 * @brief Uložení do cesty s diakritikou při locale CRT jako v GUI s jazykem "auto" (finální review C1).
 *
 * `<tmp>/Jiří/žabka.qdf`: Save As (CREATE_MISSING) a pak Save existujícího
 * souboru (bez příznaku); po každém kroku mzdsk_qd_doc_load() téže cesty
 * v UTF-8 načte přesně uložený obraz. Na Windows se navíc ověří, že úzká
 * cesta (bajty UTF-8 vyložené podle kódové stránky CRT) žádný soubor
 * nenajde, tj. nevznikl soubor se zkomoleným jménem; při kódové stránce
 * ANSI 65001 (UTF-8) je úzká cesta totožná a kontrola se přeskočí.
 */
static int test_qd_save_utf8_path ( void ) {
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2];
    char dir[TEST_TMP_PATH_MAX * 3], path[TEST_TMP_PATH_MAX * 4];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_save_utf8" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( dir, sizeof ( dir ), "%s/Jiří", tmp );
    snprintf ( path, sizeof ( path ), "%s/žabka.qdf", dir );
    int mrc = test_mkdir_utf8 ( dir );

    st_QD_IMAGE first, second;
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &first ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &first, "FIRST", 300, 0x11 ), QD_OK );
    TEST_ASSERT_EQ_INT ( qd_qdf_new_formatted ( &second ), QD_OK );
    TEST_ASSERT_EQ_INT ( test_add_file ( &second, "SECOND", 700, 0x22 ), QD_OK );

    /* locale CRT jako GUI s jazykem "auto" (i18n.h); původní se po testu vrátí */
    char old_locale[256] = "C";
    const char *cur = setlocale ( LC_ALL, NULL );
    if ( cur ) snprintf ( old_locale, sizeof ( old_locale ), "%s", cur );
    ( void ) setlocale ( LC_ALL, "" );

    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    en_MZDSK_QD_RES r_new = ( mrc == 0 ) ? mzdsk_qd_save_image ( &first, path, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue )
                                         : MZDSK_QD_ERR_IO;
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    en_MZDSK_QD_RES r_load1 = mzdsk_qd_doc_load ( &doc, path );
    bool same1 = ( r_load1 == MZDSK_QD_OK ) && ( doc.img.size == first.size )
                 && ( 0 == memcmp ( doc.img.data, first.data, first.size ) );
    mzdsk_qd_doc_free ( &doc );

    en_MZDSK_QD_RES r_save = mzdsk_qd_save_image ( &second, path, GENERIC_DRIVER_SAVE_FLAGS_NONE, &rescue );
    en_MZDSK_QD_RES r_load2 = mzdsk_qd_doc_load ( &doc, path );
    bool same2 = ( r_load2 == MZDSK_QD_OK ) && ( doc.img.size == second.size )
                 && ( 0 == memcmp ( doc.img.data, second.data, second.size ) );
    mzdsk_qd_doc_free ( &doc );
    bool no_rescue = ( rescue.path == NULL );
    generic_driver_rescue_forget ( &rescue );

    bool garbled = false;
#ifdef _WIN32
    if ( GetACP () != CP_UTF8 ) {
        /* úzká cesta = bajty UTF-8 v kódové stránce CRT: soubor tohoto jména nesmí vzniknout */
        FILE *g = fopen ( path, "rb" );
        if ( g ) {
            garbled = true;
            fclose ( g );
            remove ( path );
        };
    };
#endif
    ( void ) setlocale ( LC_ALL, old_locale );

    qd_image_free ( &first );
    qd_image_free ( &second );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( dir, 1 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( mrc, 0 );
    TEST_ASSERT_EQ_INT ( r_new, MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( r_load1, MZDSK_QD_OK );
    TEST_ASSERT ( same1, "the new file under the UTF-8 name holds the image" );
    TEST_ASSERT_EQ_INT ( r_save, MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( r_load2, MZDSK_QD_OK );
    TEST_ASSERT ( same2, "save of the existing UTF-8 file overwrote it" );
    TEST_ASSERT ( no_rescue, "no rescue copy after success" );
    TEST_ASSERT ( !garbled, "no file with a garbled narrow name" );
    return 0;
}


/**
 * @brief Get do souboru: cizí `<cíl>.qdtmp` zůstane beze změny při úspěchu i při chybě (finální review I2).
 *
 * Úspěch: cíl `<tmp>/výstup.mzf` má hlavičku 128 B a tělo, cizí soubor
 * `výstup.mzf.qdtmp` má dál svůj obsah a po zápisu nezůstane `.qdtmp-1`.
 * Chyba (cíl je adresář): MZDSK_QD_ERR_IO, adresář i cizí `.qdtmp`
 * zůstanou, `.qdtmp-1` nezůstane. Index mimo výpis nic nevytvoří.
 */
static int test_qd_get_to_file_keeps_foreign_tmp ( void ) {
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2];
    char out[TEST_TMP_PATH_MAX * 3], foreign[TEST_TMP_PATH_MAX * 3 + 16], seq1[TEST_TMP_PATH_MAX * 3 + 16];
    char dout[TEST_TMP_PATH_MAX * 3], dforeign[TEST_TMP_PATH_MAX * 3 + 16], dseq1[TEST_TMP_PATH_MAX * 3 + 16];
    char bad[TEST_TMP_PATH_MAX * 3];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_get_tmp" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( out, sizeof ( out ), "%s/výstup.mzf", tmp );
    snprintf ( foreign, sizeof ( foreign ), "%s.qdtmp", out );
    snprintf ( seq1, sizeof ( seq1 ), "%s.qdtmp-1", out );
    snprintf ( dout, sizeof ( dout ), "%s/adresář.mzf", tmp );
    snprintf ( dforeign, sizeof ( dforeign ), "%s.qdtmp", dout );
    snprintf ( dseq1, sizeof ( dseq1 ), "%s.qdtmp-1", dout );
    snprintf ( bad, sizeof ( bad ), "%s/bad.mzf", tmp );

    static const uint8_t mine[] = "FOREIGN FILE";
    int w1 = test_write_file_utf8 ( foreign, mine, sizeof ( mine ) );
    int w2 = test_write_file_utf8 ( dforeign, mine, sizeof ( mine ) );
    int md = test_mkdir_utf8 ( dout );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &doc, "GETME", 333, 9 ), MZDSK_QD_OK );

    en_MZDSK_QD_RES r_ok = mzdsk_qd_get_to_file ( &doc, 0, out );
    uint8_t *data = NULL;
    size_t size = 0;
    int rd = test_read_file_utf8 ( out, &data, &size );
    bool shape_ok = ( rd == 0 ) && ( size == MZF_HEADER_SIZE + 333 ) && ( data[0] == 0x01 )
                    && ( data[18] == ( 333 & 0xFF ) ) && ( data[19] == ( 333 >> 8 ) );
    free ( data );
    data = NULL;
    int rf = test_read_file_utf8 ( foreign, &data, &size );
    bool foreign_ok = ( rf == 0 ) && ( size == sizeof ( mine ) ) && ( 0 == memcmp ( data, mine, size ) );
    free ( data );
    data = NULL;
    bool no_seq1 = !test_file_exists ( seq1 );

    en_MZDSK_QD_RES r_dir = mzdsk_qd_get_to_file ( &doc, 0, dout );
    bool dir_kept = false;
    bool dir_is_regular = true;
    dir_kept = ( mzdsk_qd_fs_stat ( dout, &dir_is_regular ) == 0 ) && !dir_is_regular;
    int rdf = test_read_file_utf8 ( dforeign, &data, &size );
    bool dforeign_ok = ( rdf == 0 ) && ( size == sizeof ( mine ) ) && ( 0 == memcmp ( data, mine, size ) );
    free ( data );
    bool no_dseq1 = !test_file_exists ( dseq1 );

    en_MZDSK_QD_RES r_index = mzdsk_qd_get_to_file ( &doc, 5, bad );
    bool bad_absent = !test_file_exists ( bad );
    en_MZDSK_QD_RES r_null = mzdsk_qd_get_to_file ( &doc, 0, NULL );
    mzdsk_qd_doc_free ( &doc );

    test_remove_utf8 ( out, 0 );
    test_remove_utf8 ( foreign, 0 );
    test_remove_utf8 ( seq1, 0 );
    test_remove_utf8 ( dforeign, 0 );
    test_remove_utf8 ( dseq1, 0 );
    test_remove_utf8 ( dout, 1 );
    test_remove_utf8 ( bad, 0 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( w1, 0 );
    TEST_ASSERT_EQ_INT ( w2, 0 );
    TEST_ASSERT_EQ_INT ( md, 0 );
    TEST_ASSERT_EQ_INT ( r_ok, MZDSK_QD_OK );
    TEST_ASSERT ( shape_ok, "target holds a 128 B header and the body" );
    TEST_ASSERT ( foreign_ok, "foreign .qdtmp unchanged after success" );
    TEST_ASSERT ( no_seq1, "own temporary file renamed away" );
    TEST_ASSERT_EQ_INT ( r_dir, MZDSK_QD_ERR_IO );
    TEST_ASSERT ( dir_kept, "directory target kept" );
    TEST_ASSERT ( dforeign_ok, "foreign .qdtmp unchanged after failure" );
    TEST_ASSERT ( no_dseq1, "own temporary file removed after failure" );
    TEST_ASSERT_EQ_INT ( r_index, MZDSK_QD_ERR_INDEX );
    TEST_ASSERT ( bad_absent, "bad index creates nothing" );
    TEST_ASSERT_EQ_INT ( r_null, MZDSK_QD_ERR_IO );
    return 0;
}


/**
 * @brief Pomocné funkce mzdsk_qd_fs: stav souboru, strop čtení, adresář, shoda cest, zápis přes dočasný soubor.
 */
static int test_qd_fs_helpers ( void ) {
    char tmp_raw[TEST_TMP_PATH_MAX], tmp[TEST_TMP_PATH_MAX * 2];
    char f[TEST_TMP_PATH_MAX * 3], f_alt[TEST_TMP_PATH_MAX * 3 + 8], other[TEST_TMP_PATH_MAX * 3];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_fs" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    snprintf ( f, sizeof ( f ), "%s/čtení.bin", tmp );
    snprintf ( f_alt, sizeof ( f_alt ), "%s/./čtení.bin", tmp );
    snprintf ( other, sizeof ( other ), "%s/jiný.bin", tmp );

    static const uint8_t a[] = { 1, 2, 3 }, b[] = { 4, 5 };
    int wr = mzdsk_qd_fs_write_replace ( f, a, sizeof ( a ), b, sizeof ( b ) );
    bool reg = false;
    int st = mzdsk_qd_fs_stat ( f, &reg );
    bool dir_reg = true;
    int st_dir = mzdsk_qd_fs_stat ( tmp, &dir_reg );
    int st_missing = mzdsk_qd_fs_stat ( other, NULL );
    int e_missing = errno;

    uint8_t *data = NULL;
    uint32_t size = 0;
    int rd = mzdsk_qd_fs_read_file ( f, 16, &data, &size );
    bool content = ( rd == 0 ) && ( size == 5 ) && ( data[0] == 1 ) && ( data[3] == 4 ) && ( data[4] == 5 );
    free ( data );
    int rd_big = mzdsk_qd_fs_read_file ( f, 4, &data, &size );
    int e_big = errno;
    bool big_null = ( data == NULL ) && ( size == 0 );
    int rd_dir = mzdsk_qd_fs_read_file ( tmp, 16, &data, &size );

    bool same = mzdsk_qd_fs_paths_same ( f, f_alt );
    bool differ = !mzdsk_qd_fs_paths_same ( f, other );
    bool null_differ = !mzdsk_qd_fs_paths_same ( f, NULL );

    int wr2 = mzdsk_qd_fs_write_replace ( f, b, sizeof ( b ), NULL, 0 );
    rd = mzdsk_qd_fs_read_file ( f, 16, &data, &size );
    bool replaced = ( rd == 0 ) && ( size == 2 ) && ( data[0] == 4 );
    free ( data );

    test_remove_utf8 ( f, 0 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( wr, 0 );
    TEST_ASSERT_EQ_INT ( st, 0 );
    TEST_ASSERT ( reg, "written file is regular" );
    TEST_ASSERT_EQ_INT ( st_dir, 0 );
    TEST_ASSERT ( !dir_reg, "directory is not regular" );
    TEST_ASSERT_EQ_INT ( st_missing, -1 );
    TEST_ASSERT_EQ_INT ( e_missing, ENOENT );
    TEST_ASSERT ( content, "both blocks written in order" );
    TEST_ASSERT_EQ_INT ( rd_big, -1 );
    TEST_ASSERT_EQ_INT ( e_big, EFBIG );
    TEST_ASSERT ( big_null, "outputs cleared on error" );
    TEST_ASSERT_EQ_INT ( rd_dir, -1 );
    TEST_ASSERT ( same, "same file through a different path form" );
    TEST_ASSERT ( differ, "different files differ" );
    TEST_ASSERT ( null_differ, "NULL path never matches" );
    TEST_ASSERT_EQ_INT ( wr2, 0 );
    TEST_ASSERT ( replaced, "existing target replaced" );
    return 0;
}


/* ========================================================================
 * Změna pořadí, Replace a Compact (mzdsk_qd_rebuild.c)
 * ======================================================================== */


/**
 * @brief Porovná soubor `i` dokumentu `a` se souborem `j` dokumentu `b` (64 B hlavičky a tělo).
 * @param a První dokument s platným výpisem.
 * @param i Pořadí souboru v `a`.
 * @param b Druhý dokument s platným výpisem.
 * @param j Pořadí souboru v `b`.
 * @return true = oba soubory jdou přečíst a jsou bajtově stejné.
 */
static bool test_same_entry ( const st_MZDSK_QD_DOC *a, uint32_t i, const st_MZDSK_QD_DOC *b, uint32_t j ) {
    st_QD_FILE_HEADER ha, hb;
    uint8_t *ba = NULL, *bb = NULL;
    uint32_t la = 0, lb = 0;
    bool same = false;
    if ( ( MZDSK_QD_OK == mzdsk_qd_get_entry ( a, i, &ha, &ba, &la ) )
         && ( MZDSK_QD_OK == mzdsk_qd_get_entry ( b, j, &hb, &bb, &lb ) ) ) {
        uint8_t ra[QD_HEADER_SIZE], rb[QD_HEADER_SIZE];
        qd_file_header_encode ( &ha, ra );
        qd_file_header_encode ( &hb, rb );
        same = ( 0 == memcmp ( ra, rb, sizeof ( ra ) ) ) && ( la == lb ) && ( 0 == memcmp ( ba, bb, la ) );
    };
    free ( ba );
    free ( bb );
    return same;
}


/**
 * @brief Zapíše do bufferu obrazu jeden blok s volitelnou mezerou a synchronizací a platným koncem.
 *
 * Na rozdíl od zapisovače knihovny umí nekanonické mezery i kratší synchronizaci.
 *
 * @param buf Buffer obrazu (dost dlouhý).
 * @param p Pozice zápisu v bufferu; posune se za blok (u QDF i za 6 x 16h).
 * @param qdf 1 = konec CRC-16 a 6 x 16h, 0 = konec text `CRC`.
 * @param gap Počet nul před blokem.
 * @param sync Počet bajtů 16h před značkou.
 * @param marker Značka.
 * @param pre Začátek těla (příznak a délka, počet).
 * @param pre_len Délka `pre`.
 * @param data Data bloku (smí být NULL při len 0).
 * @param len Délka dat.
 * @return Offset synchronizace bloku v bufferu.
 */
static uint32_t test_emit ( uint8_t *buf, uint32_t *p, int qdf, uint32_t gap, uint32_t sync, uint8_t marker,
                            const uint8_t *pre, uint32_t pre_len, const uint8_t *data, uint32_t len ) {
    uint32_t k = *p;
    memset ( buf + k, 0x00, gap );
    k += gap;
    uint32_t at = k;
    memset ( buf + k, QD_SYNC, sync );
    k += sync;
    uint32_t m = k;
    buf[k++] = marker;
    memcpy ( buf + k, pre, pre_len );
    k += pre_len;
    if ( len ) memcpy ( buf + k, data, len );
    k += len;
    if ( qdf ) {
        uint16_t crc = qd_crc16 ( buf + m, k - m );
        buf[k++] = ( uint8_t ) crc;
        buf[k++] = ( uint8_t ) ( crc >> 8 );
        memset ( buf + k, QD_SYNC, QD_SYNC_AFTER );
        k += QD_SYNC_AFTER;
    } else {
        memcpy ( buf + k, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE );
        k += QD_MZQ_TAIL_SIZE;
    };
    *p = k;
    return at;
}


/**
 * @brief Zapíše do bufferu dvojici hlavička a tělo souboru (jméno `F<číslo>`, nenulové bajty 12h a 13h).
 * @param buf Buffer obrazu.
 * @param p Pozice zápisu; posune se za soubor.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @param gap Mezera před každým blokem.
 * @param sync Počet bajtů 16h před značkou.
 * @param no Číslo do jména, hlavičky a obsahu těla.
 * @param len Délka těla.
 */
static void test_emit_file ( uint8_t *buf, uint32_t *p, int qdf, uint32_t gap, uint32_t sync, uint32_t no, uint32_t len ) {
    st_QD_FILE_HEADER h;
    memset ( &h, 0, sizeof ( h ) );
    h.ftype = ( uint8_t ) ( 1 + no );
    memset ( h.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( h.fname ) );
    h.fname[0] = 'F';
    h.fname[1] = ( uint8_t ) ( '0' + no );
    h.extra[0] = ( uint8_t ) ( 0x30 + no );
    h.extra[1] = 0x77;
    h.fsize = ( uint16_t ) len;
    h.fstrt = ( uint16_t ) ( 0x1200 + no );
    h.fexec = ( uint16_t ) ( 0x1300 + no );
    for ( uint32_t i = 0; i < sizeof ( h.cmnt ); i++ ) h.cmnt[i] = ( uint8_t ) ( no * 16 + i );
    uint8_t raw[QD_HEADER_SIZE];
    qd_file_header_encode ( &h, raw );
    static const uint8_t hpre[3] = { QD_FLAG_HEADER, QD_HEADER_SIZE, 0 };
    test_emit ( buf, p, qdf, gap, sync, QD_MARKER, hpre, 3, raw, sizeof ( raw ) );

    uint8_t *body = malloc ( len ? len : 1 );
    if ( !body ) abort ();
    for ( uint32_t i = 0; i < len; i++ ) body[i] = ( uint8_t ) ( i * 5 + no * 31 + 1 );
    uint8_t bpre[3] = { QD_FLAG_BODY, ( uint8_t ) len, ( uint8_t ) ( len >> 8 ) };
    test_emit ( buf, p, qdf, gap, sync, QD_MARKER, bpre, 3, body, len );
    free ( body );
}


/**
 * @brief Začne obraz v bufferu: u QDF 16 B hlavičky, pak blok počtu (mezera 200 nul, 4 x 16h).
 * @param size Výstup: délka obrazu (QD_QDF_FILE_SIZE nebo QD_MZQ_MAX_SIZE).
 * @param p Výstup: pozice za blokem počtu.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @param count Hodnota počtu.
 * @return Vynulovaný buffer délky `size`; uvolní volající free().
 */
static uint8_t* test_image_begin ( uint32_t *size, uint32_t *p, int qdf, uint8_t count ) {
    *size = qdf ? QD_QDF_FILE_SIZE : QD_MZQ_MAX_SIZE;
    *p = 0;
    uint8_t *buf = calloc ( *size, 1 );
    if ( !buf ) abort ();
    if ( qdf ) {
        memcpy ( buf, QD_QDF_SIGNATURE, QD_QDF_SIGNATURE_SIZE );
        memset ( buf + QD_QDF_SIGNATURE_SIZE, QD_QDF_RESERVED_BYTE, QD_QDF_HEADER_SIZE - QD_QDF_SIGNATURE_SIZE );
        *p = QD_QDF_HEADER_SIZE;
    };
    test_emit ( buf, p, qdf, 200, 4, QD_MARKER, &count, 1, NULL, 0 );
    return buf;
}


/**
 * @brief Vytvoří dokument se `n` soubory F0, F1, ... v nekanonickém tvaru (mezery `gap` nul, 4 x 16h).
 * @param doc Výstup (přepíše se).
 * @param qdf 1 = QDF, 0 = MZQ.
 * @param gap Mezera před bloky souborů.
 * @param n Počet souborů.
 * @param lens Délky těl.
 * @return Výsledek mzdsk_qd_doc_from_buffer().
 */
static en_MZDSK_QD_RES test_doc_tight ( st_MZDSK_QD_DOC *doc, int qdf, uint32_t gap, uint32_t n, const uint32_t *lens ) {
    uint32_t size, p;
    uint8_t *buf = test_image_begin ( &size, &p, qdf, ( uint8_t ) ( 2 * n ) );
    for ( uint32_t i = 0; i < n; i++ ) test_emit_file ( buf, &p, qdf, gap, 4, i, lens[i] );
    memset ( doc, 0, sizeof ( *doc ) );
    en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, qdf ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size );
    free ( buf );
    return res;
}


/**
 * @brief Přepočítá CRC bloku po změně jeho bajtů (u MZQ nic).
 * @param doc Dokument (bajty se mění, výpis ne).
 * @param block Číslo bloku ve výpisu dokumentu.
 */
static void test_fix_crc ( st_MZDSK_QD_DOC *doc, uint32_t block ) {
    if ( doc->img.format != QD_FORMAT_QDF ) return;
    const st_QD_BLOCK *b = &doc->dir.layout.blocks[block];
    uint8_t *track = qd_image_track ( &doc->img, NULL );
    uint16_t crc = qd_crc16 ( track + b->marker_offset, b->tail_offset - b->marker_offset );
    track[b->tail_offset] = ( uint8_t ) crc;
    track[b->tail_offset + 1] = ( uint8_t ) ( crc >> 8 );
}


/**
 * @brief Přepíše hodnotu bloku počtu (s platným koncem) a dokument znovu rozebere.
 * @param doc Dokument s blokem počtu.
 * @param count Nová hodnota.
 * @return Výsledek mzdsk_qd_doc_refresh().
 */
static en_MZDSK_QD_RES test_set_count ( st_MZDSK_QD_DOC *doc, uint8_t count ) {
    qd_image_track ( &doc->img, NULL )[doc->dir.layout.blocks[0].payload_offset] = count;
    test_fix_crc ( doc, 0 );
    return mzdsk_qd_doc_refresh ( doc );
}


/** @brief Délky těl tří souborů pro testy změny pořadí, Replace, Compact a Recover. */
static const uint32_t g_len3[3] = { 100, 2000, 300 };


/** @brief mzdsk_qd_doc_clone(): stejné bajty, revize a výpis, nezávislá paměť; prázdný zdroj ERR_LIB. */
static int test_qd_doc_clone ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, c;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "ONE", 100, 1 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "TWO", 200, 2 ), MZDSK_QD_OK );
        memset ( &c, 0, sizeof ( c ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &c ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( c.revision, 2 );
        TEST_ASSERT_EQ_INT ( c.img.format, doc.img.format );
        TEST_ASSERT_EQ_UINT ( c.img.size, doc.img.size );
        TEST_ASSERT ( c.img.data != doc.img.data, "own copy of bytes" );
        TEST_ASSERT_EQ_MEM ( c.img.data, doc.img.data, doc.img.size );
        TEST_ASSERT_EQ_INT ( test_same_files ( &doc, &c ), 0 );

        /* úprava klonu nemění zdroj; klonování do platného dokumentu ho nahradí */
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        uint32_t zero = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &c, &zero, 1 ), MZDSK_QD_OK );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "source unchanged" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &c ), MZDSK_QD_OK );
        TEST_ASSERT ( test_snap_same ( &snap, &c ), "target replaced" );

        st_MZDSK_QD_DOC empty;
        memset ( &empty, 0, sizeof ( empty ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &empty, &c ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( NULL, &c ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, NULL ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT ( test_snap_same ( &snap, &c ), "target kept after error" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "clone onto itself" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &c );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Pořadí 2, 0, 1: hlavičky (64 B) a těla stejné v novém pořadí, revize + 1, obraz čistý. */
static int test_qd_reorder_swap ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "fixture clean" );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        static const uint32_t order[3] = { 2, 0, 1 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after reorder" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        for ( uint32_t i = 0; i < 3; i++ ) TEST_ASSERT ( test_same_entry ( &doc, i, &old, order[i] ), "file moved intact" );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Pořadí 0, 2, 1: bajty od začátku po konec souboru 0 stejné (kromě bloku počtu). */
static int test_qd_reorder_tail_only ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        static const uint32_t order[3] = { 0, 2, 1 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_OK );
        for ( uint32_t i = 0; i < 3; i++ ) TEST_ASSERT ( test_same_entry ( &doc, i, &old, order[i] ), "file moved intact" );

        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        const st_QD_BLOCK *cb = &old.dir.layout.blocks[0];
        const st_QD_BLOCK *b0 = &old.dir.layout.blocks[2];
        uint32_t end0 = base + b0->end + b0->post_sync;
        for ( uint32_t k = 0; k < end0; k++ ) {
            if ( ( k >= base + cb->payload_offset ) && ( k < base + cb->end ) ) continue;
            if ( doc.img.data[k] != old.img.data[k] ) TEST_FAIL ( "byte before the first moved file changed" );
        };
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Identická permutace (i nad diskem bez souborů): OK, bajty a revize beze změny. */
static int test_qd_reorder_identity_no_revision ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        static const uint32_t order[3] = { 0, 1, 2 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_OK );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );

        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 0 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 0 );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Vytvoří dokument se třemi soubory, z nichž první a třetí mají stejné jméno a jiný obsah.
 * @param doc Výstup.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @return Výsledek mzdsk_qd_doc_from_buffer(); MZDSK_QD_ERR_LIB při chybě knihovny.
 */
static en_MZDSK_QD_RES test_doc_duplicates ( st_MZDSK_QD_DOC *doc, int qdf ) {
    st_MZDSK_QD_DOC src;
    if ( MZDSK_QD_OK != test_doc_tight ( &src, qdf, 50, 3, g_len3 ) ) return MZDSK_QD_ERR_LIB;
    st_QD_IMAGE img;
    memset ( doc, 0, sizeof ( *doc ) );
    en_QD_ERROR err = qd_image_from_buffer ( &img, src.img.format, src.img.data, src.img.size );
    if ( err == QD_OK ) err = qd_dir_rename ( &img, 2, src.dir.entries[0].hdr.fname, QD_DIR_OPT_ALLOW_DUP );
    mzdsk_qd_doc_free ( &src );
    if ( err != QD_OK ) {
        qd_image_free ( &img );
        return MZDSK_QD_ERR_LIB;
    };
    return test_doc_from_image ( doc, &img );
}


/** @brief Dva soubory stejného jména: změna pořadí uspěje a oba zachová. */
static int test_qd_reorder_duplicate_names ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_duplicates ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_MEM ( doc.dir.entries[0].hdr.fname, doc.dir.entries[2].hdr.fname, MZDSK_QD_NAME_SIZE );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "duplicate names are clean" );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        static const uint32_t order[3] = { 2, 1, 0 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_OK );
        for ( uint32_t i = 0; i < 3; i++ ) TEST_ASSERT ( test_same_entry ( &doc, i, &old, order[i] ), "file moved intact" );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Ne-permutace, jiné `n`, NULL a nečistý obraz se odmítnou a dokument zůstane beze změny. */
static int test_qd_reorder_rejects ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        static const uint32_t twice[3] = { 0, 2, 2 }, high[3] = { 0, 1, 3 }, good[4] = { 2, 1, 0, 3 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, twice, 3 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, high, 3 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, good, 2 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, good, 4 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, NULL, 3 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( NULL, good, 3 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after bad permutations" );
        test_snap_free ( &snap );

        doc.img.data[doc.img.size - 10] = 0x12;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, good, 3 ), MZDSK_QD_ERR_NOT_CLEAN );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "image with findings unchanged" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Plný QDF s mezerami kratšími než kanonické: změna pořadí skončí NO_SPACE a nic nezmění. */
static int test_qd_reorder_no_space_qdf ( void ) {
    static const uint32_t lens[2] = { 40000, 40000 };
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 1, 50, 2, lens ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "fixture clean" );
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    static const uint32_t order[2] = { 1, 0 };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 2 ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_NO_SPACE );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged" );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Sestaví novou hlavičku a tělo pro Replace (jméno NEW, bajty 12h a 13h 0ABh 0CDh).
 * @param hdr Výstup: hlavička.
 * @param len Délka těla.
 * @return Tělo (malloc), uvolní volající free().
 */
static uint8_t* test_new_content ( st_QD_FILE_HEADER *hdr, uint32_t len ) {
    memset ( hdr, 0, sizeof ( *hdr ) );
    hdr->ftype = 0x05;
    memset ( hdr->fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( hdr->fname ) );
    memcpy ( hdr->fname, "NEW", 3 );
    hdr->extra[0] = 0xAB;
    hdr->extra[1] = 0xCD;
    hdr->fsize = ( uint16_t ) len;
    hdr->fstrt = 0x4000;
    hdr->fexec = 0x4001;
    memset ( hdr->cmnt, 0x5A, sizeof ( hdr->cmnt ) );
    uint8_t *body = malloc ( len ? len : 1 );
    if ( !body ) abort ();
    for ( uint32_t i = 0; i < len; i++ ) body[i] = ( uint8_t ) ( 0xC3 ^ ( i * 3 ) );
    return body;
}


/**
 * @brief Ověří soubor po Replace: hlavička z nového obsahu se jménem cíle, tělo nové, ostatní soubory stejné.
 * @param doc Dokument po Replace.
 * @param old Dokument před Replace.
 * @param index Nahrazený soubor.
 * @param hdr Hlavička předaná do Replace.
 * @param body Nové tělo.
 * @param len Jeho délka.
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_check_replaced ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_DOC *old, uint32_t index,
                                 const st_QD_FILE_HEADER *hdr, const uint8_t *body, uint32_t len ) {
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( doc ), "clean after replace" );
    TEST_ASSERT_EQ_UINT ( doc->revision, old->revision + 1 );
    TEST_ASSERT_EQ_UINT ( doc->dir.n_entries, old->dir.n_entries );
    for ( uint32_t i = 0; i < doc->dir.n_entries; i++ ) {
        if ( i != index ) TEST_ASSERT ( test_same_entry ( doc, i, old, i ), "other file unchanged" );
    };
    st_QD_FILE_HEADER want = *hdr, got;
    memcpy ( want.fname, old->dir.entries[index].hdr.fname, MZDSK_QD_NAME_SIZE );
    uint8_t *gb = NULL;
    uint32_t gl = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( doc, index, &got, &gb, &gl ), MZDSK_QD_OK );
    uint8_t rw[QD_HEADER_SIZE], rg[QD_HEADER_SIZE];
    qd_file_header_encode ( &want, rw );
    qd_file_header_encode ( &got, rg );
    TEST_ASSERT_EQ_MEM ( rg, rw, sizeof ( rw ) );
    TEST_ASSERT_EQ_UINT ( gl, len );
    TEST_ASSERT_EQ_MEM ( gb, body, len );
    free ( gb );
    return 0;
}


/** @brief Replace se stejnou délkou nad nekanonickými mezerami mění jen data a konec dvou bloků cíle. */
static int test_qd_replace_same_length_in_place ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdr;
        uint8_t *body = test_new_content ( &hdr, g_len3[1] );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, g_len3[1] ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_check_replaced ( &doc, &old, 1, &hdr, body, g_len3[1] ), 0 );
        TEST_ASSERT_BYTE ( doc.dir.entries[1].hdr.extra, 0, 0xAB );
        TEST_ASSERT_BYTE ( doc.dir.entries[1].hdr.extra, 1, 0xCD );

        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        const st_QD_BLOCK *hb = &old.dir.layout.blocks[3], *bb = &old.dir.layout.blocks[4];
        TEST_ASSERT_EQ_UINT ( doc.img.size, old.img.size );
        for ( uint32_t k = 0; k < doc.img.size; k++ ) {
            if ( ( k >= base + hb->payload_offset ) && ( k < base + hb->end ) ) continue;
            if ( ( k >= base + bb->payload_offset ) && ( k < base + bb->end ) ) continue;
            if ( doc.img.data[k] != old.img.data[k] ) TEST_FAIL ( "byte outside the two blocks changed" );
        };
        free ( body );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Replace prostředního souboru s jinou délkou: přes hlavičku QD i přes MZF s jiným jménem.
 * @param len Nová délka těla.
 * @return 0 = OK, 1 = selhání.
 */
static int test_replace_length ( uint32_t len ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdr;
        uint8_t *body = test_new_content ( &hdr, len );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, len ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_check_replaced ( &doc, &old, 1, &hdr, body, len ), 0 );
        /* soubor před cílem leží na stejném místě */
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.blocks[2].end, old.dir.layout.blocks[2].end );
        free ( body );

        /* z MZF: jméno cíle zůstane, bajty 12h a 13h nulové, typ podle převodu */
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        st_MZF mzf;
        TEST_ASSERT_EQ_INT ( test_make_mzf ( &mzf, "OTHER", len + 7, 0x21 ), 0 );
        mzf.header.ftype = 0x05;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_mzf ( &doc, 1, &mzf, QD_CONV_ROM_TYPES ), MZDSK_QD_OK );
        qd_file_header_from_mzf ( &mzf.header, QD_CONV_ROM_TYPES, &hdr );
        TEST_ASSERT_EQ_UINT ( hdr.ftype, 0x02 );
        TEST_ASSERT_EQ_INT ( test_check_replaced ( &doc, &old, 1, &hdr, mzf.body, len + 7 ), 0 );
        free ( mzf.body );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Replace delším obsahem: ostatní soubory stejné, jméno cíle zachované. */
static int test_qd_replace_bigger ( void ) {
    return test_replace_length ( 5000 );
}


/** @brief Replace kratším obsahem (i prázdným): ostatní soubory stejné, jméno cíle zachované. */
static int test_qd_replace_smaller ( void ) {
    return test_replace_length ( 20 ) || test_replace_length ( 0 );
}


/** @brief Replace, který se nevejde (mez MZQ, konec stopy QDF), a chybné argumenty: dokument beze změny. */
static int test_qd_replace_no_space_keeps_doc ( void ) {
    static const uint32_t lens[3] = { 100, 30000, 25000 };
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, lens ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        st_QD_FILE_HEADER hdr;
        uint8_t *body = test_new_content ( &hdr, 60000 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, 60000 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_NO_SPACE );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after NO_SPACE" );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 3, &hdr, body, 60000 ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, 100 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_ARG );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, NULL, body, 100 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( NULL, 1, &hdr, body, 60000 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_mzf ( &doc, 1, NULL, QD_CONV_PLAIN ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after bad arguments" );
        test_snap_free ( &snap );

        doc.img.data[doc.img.size - 10] = 0x12;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, 60000 ), MZDSK_QD_ERR_NOT_CLEAN );
        free ( body );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Ověření odhalí bajt porušený po volání knihovny: změna pořadí, Replace na místě i s přepisem konce, Compact. */
static int test_qd_rebuild_verify_catches_change ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 0, 50, 3, g_len3 ), MZDSK_QD_OK );
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    st_QD_FILE_HEADER hdr;
    uint8_t *body = test_new_content ( &hdr, g_len3[1] );
    /* bajt těla souboru 0: MZQ nemá CRC, takže ho odhalí jen porovnání obsahu */
    uint32_t at = doc.dir.layout.blocks[2].payload_offset + 5;
    static const uint32_t order[3] = { 0, 2, 1 };

    mzdsk_qd_test_corrupt_after_op ( at );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_ERR_VERIFY );
    mzdsk_qd_test_corrupt_after_op ( at );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, g_len3[1] ), MZDSK_QD_ERR_VERIFY );
    hdr.fsize = 10;
    mzdsk_qd_test_corrupt_after_op ( at );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, 10 ), MZDSK_QD_ERR_VERIFY );
    /* po Compact leží tělo souboru 0 na kanonickém místě: 8 B počtu, 74 B hlavičky, 7 B před daty */
    mzdsk_qd_test_corrupt_after_op ( 8 + 74 + 7 + 5 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_compact ( &doc, NULL ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged" );
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    free ( body );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Compact čistého obrazu po Delete prostředního souboru: soubory stejné a posunuté, zpráva o délkách. */
static int test_qd_compact_clean ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 9000, 3, g_len3 ), MZDSK_QD_OK );
        uint32_t middle = 1;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &middle, 1 ), MZDSK_QD_OK );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
        uint32_t block = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( &doc, &block ), MZDSK_QD_COMPACT_OK );
        TEST_ASSERT_EQ_UINT ( block, UINT32_MAX );

        st_MZDSK_QD_COMPACT rep;
        memset ( &rep, 0xEE, sizeof ( rep ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact ( &doc, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 2 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after compact" );
        TEST_ASSERT_EQ_INT ( test_same_files ( &old, &doc ), 0 );
        TEST_ASSERT ( doc.space.used < old.space.used, "files moved to the start" );
        TEST_ASSERT_EQ_UINT ( rep.old_size, old.img.size );
        TEST_ASSERT_EQ_UINT ( rep.new_size, doc.img.size );
        TEST_ASSERT_EQ_UINT ( rep.dropped_outside, 0 );
        TEST_ASSERT_EQ_UINT ( rep.dropped_blocks, 0 );
        TEST_ASSERT_EQ_UINT ( rep.kept_protected, 0 );
        TEST_ASSERT_EQ_UINT ( rep.protected_old_offset, 0 );
        TEST_ASSERT_EQ_UINT ( rep.protected_new_offset, 0 );
        TEST_ASSERT_EQ_INT ( rep.lib_err, QD_OK );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );

        /* blok vzoru po formátování se zahodí a ohlásí */
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact ( &doc, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.dropped_blocks, 1 );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "A", 10, 1 ), MZDSK_QD_OK );

        doc.img.data[doc.img.size - 10] = 0x12;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact ( &doc, &rep ), MZDSK_QD_ERR_NOT_CLEAN );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "image with findings unchanged" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Ověří stav Compact a výsledek mzdsk_qd_compact_to() se zachováním chráněných bloků.
 * @param doc Dokument.
 * @param state Očekávaný stav.
 * @param block Očekávané číslo bloku (UINT32_MAX = žádný).
 * @param res Očekávaný výsledek mzdsk_qd_compact_to().
 * @param lib Očekávaný kód knihovny ve zprávě.
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_compact_state ( const st_MZDSK_QD_DOC *doc, en_MZDSK_QD_COMPACT_STATE state, uint32_t block,
                                en_MZDSK_QD_RES res, en_QD_ERROR lib ) {
    uint32_t b = 12345;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( doc, &b ), state );
    TEST_ASSERT_EQ_UINT ( b, block );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( doc, NULL ), state );
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, doc ), 0 );
    st_QD_IMAGE out;
    memset ( &out, 0xEE, sizeof ( out ) );
    st_MZDSK_QD_COMPACT rep;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( doc, true, &out, &rep ), res );
    TEST_ASSERT_EQ_INT ( rep.lib_err, lib );
    if ( res != MZDSK_QD_OK ) {
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_UINT ( out.size, 0 );
    };
    qd_image_free ( &out );
    TEST_ASSERT ( test_snap_same ( &snap, doc ), "document unchanged" );
    test_snap_free ( &snap );
    return 0;
}


/** @brief Každá překážka Compact dá svůj stav, texty stavů nejsou prázdné a vadný blok za počtem nevadí. */
static int test_qd_compact_check_states ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( &doc, NULL ), MZDSK_QD_COMPACT_NO_COUNT );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( NULL, NULL ), MZDSK_QD_COMPACT_NO_COUNT );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_NO_COUNT, UINT32_MAX, MZDSK_QD_ERR_LIB, QD_ERROR_NO_COUNT ), 0 );
        mzdsk_qd_doc_free ( &doc );

        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_COUNT_INVALID, UINT32_MAX, MZDSK_QD_ERR_LIB, QD_ERROR_DAMAGED ), 0 );
        TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 0xFF ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( &doc, NULL ), MZDSK_QD_COMPACT_COUNT_INVALID );
        TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 8 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_BLOCKS_MISSING, UINT32_MAX, MZDSK_QD_ERR_LIB, QD_ERROR_DAMAGED ), 0 );
        mzdsk_qd_doc_free ( &doc );

        /* zkrácená stopa uprostřed posledního těla */
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 3, g_len3 ), MZDSK_QD_OK );
        doc.img.size = ( f ? QD_QDF_HEADER_SIZE : 0 ) + doc.dir.layout.blocks[6].payload_offset + 10;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_TRUNCATED, UINT32_MAX, MZDSK_QD_ERR_LIB, QD_ERROR_DAMAGED ), 0 );
        mzdsk_qd_doc_free ( &doc );

        /* za soubory vadný a pak chráněný blok: vadný blok za počtem Compact zahodí, rozhoduje chráněný */
        uint32_t size, p;
        static const uint8_t ppre[3] = { 0x07, 4, 0 }, pdata[4] = { 1, 2, 3, 4 };
        uint8_t *buf = test_image_begin ( &size, &p, f, 4 );
        test_emit_file ( buf, &p, f, 50, 4, 0, 100 );
        test_emit_file ( buf, &p, f, 50, 4, 1, 200 );
        uint32_t bad_at = test_emit ( buf, &p, f, 50, 4, QD_MARKER, ppre, 3, pdata, 4 );
        buf[bad_at + 4 + 1 + 3 + 4] ^= 0xFF;
        test_emit ( buf, &p, f, 50, 4, QD_MARKER, ppre, 3, pdata, 4 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
        free ( buf );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_EXTRA_BAD_TAILS], 1 );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_PROTECTED, 6, MZDSK_QD_OK, QD_OK ), 0 );

        /* vadný konec těla druhého souboru má před chráněným blokem přednost */
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        track[doc.dir.layout.blocks[4].tail_offset] ^= 0xFF;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_BAD_TAIL, 4, MZDSK_QD_ERR_ENTRY_DAMAGED, QD_OK ), 0 );

        /* vadný konec bloku počtu je také BAD_TAIL (blok 0) */
        track[doc.dir.layout.blocks[0].tail_offset] ^= 0xFF;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_compact_state ( &doc, MZDSK_QD_COMPACT_BAD_TAIL, 0, MZDSK_QD_ERR_ENTRY_DAMAGED, QD_OK ), 0 );
        mzdsk_qd_doc_free ( &doc );
    };

    for ( int s = MZDSK_QD_COMPACT_OK; s <= MZDSK_QD_COMPACT_PROTECTED; s++ ) {
        const char *t = mzdsk_qd_compact_state_string ( ( en_MZDSK_QD_COMPACT_STATE ) s );
        TEST_ASSERT_NOT_NULL ( t );
        TEST_ASSERT ( t[0] != '\0', "state text" );
        TEST_ASSERT_NEQ_STR ( t, "Unknown state" );
    };
    TEST_ASSERT_EQ_STR ( mzdsk_qd_compact_state_string ( ( en_MZDSK_QD_COMPACT_STATE ) 99 ), "Unknown state" );
    return 0;
}


/**
 * @brief Compact do nového obrazu s chráněnými bloky: bez souhlasu PROTECTED, s ním bloky bajtově stejné.
 *
 * Za dvěma soubory leží 5 neznámých bajtů, blok s vadným koncem a dva
 * chráněné bloky (příznak 07h se značkou 0A5h a surový blok se značkou 01h).
 */
static int test_qd_compact_to_protected ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        uint32_t size, p;
        static const uint8_t ppre[3] = { 0x07, 4, 0 }, pdata[4] = { 1, 2, 3, 4 }, raw[3] = { 0x44, 0x99, 0x88 };
        uint8_t *buf = test_image_begin ( &size, &p, f, 4 );
        test_emit_file ( buf, &p, f, 50, 4, 0, 100 );
        test_emit_file ( buf, &p, f, 50, 4, 1, 200 );
        p += 10;
        memset ( buf + p, 0x12, 5 );
        p += 5;
        uint32_t bad_at = test_emit ( buf, &p, f, 50, 4, QD_MARKER, ppre, 3, pdata, 4 );
        buf[bad_at + 4 + 1 + 3 + 4] ^= 0xFF;
        test_emit ( buf, &p, f, 9000, 4, QD_MARKER, ppre, 3, pdata, 4 );
        test_emit ( buf, &p, f, 700, 4, 0x01, raw, 3, pdata, 4 );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
        free ( buf );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_PROTECTED], 2 );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 8 );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );

        st_QD_IMAGE out;
        st_MZDSK_QD_COMPACT rep;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, false, &out, &rep ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( rep.lib_err, QD_ERROR_PROTECTED );
        TEST_ASSERT_NULL ( out.data );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, true, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( rep.lib_err, QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.dropped_outside, 5 );
        TEST_ASSERT_EQ_UINT ( rep.dropped_blocks, 1 );
        TEST_ASSERT_EQ_UINT ( rep.kept_protected, 2 );
        TEST_ASSERT_EQ_UINT ( rep.old_size, size );
        TEST_ASSERT_EQ_UINT ( rep.new_size, out.size );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "document unchanged" );

        st_MZDSK_QD_DOC res;
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_same_files ( &doc, &res ), 0 );
        TEST_ASSERT_EQ_UINT ( res.dir.layout.n_blocks, 7 );
        TEST_ASSERT_EQ_UINT ( res.findings.n[MZDSK_QD_F_PROTECTED], 2 );
        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        for ( uint32_t k = 0; k < 2; k++ ) {
            const st_QD_BLOCK *a = &doc.dir.layout.blocks[6 + k], *b = &res.dir.layout.blocks[5 + k];
            TEST_ASSERT_EQ_UINT ( b->end - b->marker_offset, a->end - a->marker_offset );
            TEST_ASSERT_EQ_MEM ( res.img.data + base + b->marker_offset, doc.img.data + base + a->marker_offset,
                                 a->end - a->marker_offset );
        };
        TEST_ASSERT_EQ_UINT ( rep.protected_old_offset, base + doc.dir.layout.blocks[6].sync_offset );
        TEST_ASSERT_EQ_UINT ( rep.protected_new_offset, base + res.dir.layout.blocks[5].sync_offset );
        TEST_ASSERT ( rep.protected_new_offset < rep.protected_old_offset, "protected block moved" );
        mzdsk_qd_doc_free ( &res );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, true, NULL, &rep ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( rep.lib_err, QD_ERROR_ARG );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( NULL, true, &out, NULL ), MZDSK_QD_ERR_LIB );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Compact, kde rozbor blok hned za řadou 16h přeskočí: zpráva započte jeho bajty mezi zahozené (RB3).
 *
 * Blok začíná bez mezery za 10 x 16h za hlavičkou F0, má jinou značku než 0A5h
 * a vadný konec, takže ho qd_layout_scan() za blok nebere (zdravý blok bez
 * mezery najde, viz test_qd_block_without_gap_ops()). Za ním je 6 x 16h (QDF)
 * a nuly, tedy synchronizace bez bloku. Počet 2 pak tvoří hlavička F0 a tělo.
 */
static int test_qd_compact_reports_skipped_block ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        uint32_t size, p;
        uint8_t *buf = test_image_begin ( &size, &p, f, 2 );
        uint32_t start = p;
        test_emit_file ( buf, &p, f, 50, 4, 0, 0 );
        /* z dvojice zůstane jen hlavička, prázdné tělo přepíšou další bloky */
        p = start + 50 + 4 + 1 + 3 + QD_HEADER_SIZE + ( f ? QD_QDF_TAIL_SIZE + QD_SYNC_AFTER : QD_MZQ_TAIL_SIZE );
        memset ( buf + p, 0x00, 100 );
        uint8_t body[100];
        for ( uint32_t i = 0; i < sizeof ( body ); i++ ) body[i] = ( uint8_t ) ( 0x40 + i );
        static const uint8_t bpre[3] = { QD_FLAG_BODY, sizeof ( body ), 0 };
        uint32_t sync = f ? 10 - QD_SYNC_AFTER : 10;
        uint32_t skipped = sync + test_emit ( buf, &p, f, 0, sync, 0x01, bpre, 3, body, sizeof ( body ) );
        buf[skipped + 1 + sizeof ( bpre ) + sizeof ( body )] ^= 0x01;
        uint32_t want = 0;
        for ( uint32_t k = skipped; k < p; k++ ) want += ( buf[k] != 0 );
        test_emit ( buf, &p, f, 20, 4, QD_MARKER, bpre, 3, body, sizeof ( body ) );

        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
        free ( buf );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 3 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_check ( &doc, NULL ), MZDSK_QD_COMPACT_OK );
        st_QD_IMAGE out;
        st_MZDSK_QD_COMPACT rep;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, false, &out, &rep ), MZDSK_QD_OK );
        qd_image_free ( &out );
        TEST_ASSERT ( want > sizeof ( body ), "the skipped block has non-zero bytes" );
        TEST_ASSERT_EQ_UINT ( rep.dropped_outside, want );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Tvar obrazu test_doc_spacing(): mezery a synchronizace mezi bloky, volitelný chráněný blok. */
typedef struct st_TEST_SPACING {
    uint32_t header_gap;    /**< nuly před hlavičkami (i před první, hned za blokem počtu) */
    uint32_t body_gap;      /**< nuly před těly */
    uint32_t sync;          /**< počet 16h před značkou; při mezeře 0 všechny bajty mezi bloky */
    bool prot;              /**< za posledním souborem bez mezery chráněný blok (příznak 07h) */
} st_TEST_SPACING;


/**
 * @brief Vytvoří dokument se `n` soubory F0, F1, ... a přesně danými bajty mezi bloky.
 *
 * Při mezeře 0 leží mezi bloky jen `sync` bajtů 16h (v QDF nahradí 6 x 16h za
 * předchozím blokem), jinak v QDF i těch 6 x 16h. Konec obrazu: QDF standardní
 * délka, MZQ hned za posledním blokem.
 *
 * @param doc Výstup (přepíše se).
 * @param qdf 1 = QDF, 0 = MZQ.
 * @param sp Tvar.
 * @param n Počet souborů.
 * @param lens Délky těl; NULL = všechna 1 B.
 * @return Výsledek mzdsk_qd_doc_from_buffer().
 */
static en_MZDSK_QD_RES test_doc_spacing ( st_MZDSK_QD_DOC *doc, int qdf, const st_TEST_SPACING *sp, uint32_t n,
                                          const uint32_t *lens ) {
    static const uint8_t ppre[3] = { 0x07, 4, 0 }, pdata[4] = { 1, 2, 3, 4 };
    uint32_t size, p, at;
    uint8_t *buf = test_image_begin ( &size, &p, qdf, ( uint8_t ) ( 2 * n ) );
    uint32_t after = qdf ? QD_SYNC_AFTER : 0;
    uint8_t *pair = calloc ( 70000, 1 );
    if ( !pair ) abort ();
    for ( uint32_t i = 0; i < n; i++ ) {
        uint32_t len = lens ? lens[i] : 1, end = 0;
        /* dvojice bloků bez mezer vedle, odtud se bloky od značky po konec zkopírují na místo */
        test_emit_file ( pair, &end, qdf, 0, 0, i, len );
        uint32_t hlen = 1 + 3 + QD_HEADER_SIZE + ( qdf ? QD_QDF_TAIL_SIZE : QD_MZQ_TAIL_SIZE );
        for ( uint32_t k = 0; k < 2; k++ ) {
            uint32_t gap = k ? sp->body_gap : sp->header_gap;
            at = k ? hlen + after : 0;
            uint32_t blen = k ? end - after - at : hlen;
            if ( !gap ) p -= after;
            memset ( buf + p, 0x00, gap + after );
            p += gap;
            memset ( buf + p, QD_SYNC, sp->sync );
            p += sp->sync;
            memcpy ( buf + p, pair + at, blen );
            p += blen;
            memset ( buf + p, QD_SYNC, after );
            p += after;
        };
    };
    free ( pair );
    if ( sp->prot ) {
        p -= after;
        test_emit ( buf, &p, qdf, 0, sp->sync, QD_MARKER, ppre, 3, pdata, 4 );
    };
    memset ( doc, 0, sizeof ( *doc ) );
    en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, qdf ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, qdf ? size : p );
    free ( buf );
    return res;
}


/**
 * @brief Obraz s bloky bez mezery: je čistý a všechny operace zachovají obsah.
 *
 * Tvary: bez mezery jen těla, bez mezery i hlavičky včetně první hned za
 * blokem počtu, a mezi všemi bloky jen 2 x 16h. Rozbor knihovny qd takové
 * bloky vidí od verze 0.4.1; dřív je přeskočil a obraz upravit nešlo.
 */
static int test_qd_block_without_gap_ops ( void ) {
    static const st_TEST_SPACING shapes[3] = { { 50, 0, 10, false }, { 0, 0, 4, false }, { 0, 0, 2, false } };
    for ( int t = 0; t < 6; t++ ) {
        int f = t & 1;
        const st_TEST_SPACING *sp = &shapes[t / 2];
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc_spacing ( &doc, f, sp, 3, g_len3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 7 );
        for ( uint32_t i = 1; i < 7; i++ ) {
            const st_QD_BLOCK *b = &doc.dir.layout.blocks[i];
            if ( ( i & 1 ) && sp->header_gap ) continue;
            TEST_ASSERT_EQ_UINT ( b->sync_offset, b->gap_start );
            TEST_ASSERT_EQ_UINT ( b->marker_offset - doc.dir.layout.blocks[i - 1].end, sp->sync );
        };
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "image without gaps is clean" );

        /* očekávané pořadí původních souborů po každé operaci (3 = nový soubor) */
        static const struct {
            uint32_t n;
            uint32_t from[4];
        } want[6] = {
            { 4, { 0, 1, 2, 3 } },  /* Put */
            { 2, { 0, 2 } },        /* Delete 1 */
            { 3, { 2, 0, 1 } },     /* změna pořadí */
            { 3, { 0, 3, 2 } },     /* Replace 1 */
            { 3, { 0, 1, 2 } },     /* Compact */
            { 3, { 0, 3, 2 } },     /* Rename 1 */
        };
        for ( uint32_t op = 0; op < 6; op++ ) {
            st_MZDSK_QD_DOC c;
            memset ( &c, 0, sizeof ( c ) );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &c ), MZDSK_QD_OK );
            en_MZDSK_QD_RES res = MZDSK_QD_ERR_LIB;
            static const uint32_t one = 1, order[3] = { 2, 0, 1 };
            if ( op == 0 ) res = test_put ( &c, "NEW", 500, 9 );
            if ( op == 1 ) res = mzdsk_qd_delete ( &c, &one, 1 );
            if ( op == 2 ) res = mzdsk_qd_reorder ( &c, order, 3 );
            if ( op == 3 ) {
                st_QD_FILE_HEADER h;
                uint8_t *body;
                uint32_t len;
                TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &h, &body, &len ), MZDSK_QD_OK );
                h.fname[0] = 'R';
                res = mzdsk_qd_replace_entry ( &c, 1, &h, body, len );
                free ( body );
            };
            if ( op == 4 ) res = mzdsk_qd_compact ( &c, NULL );
            if ( op == 5 ) {
                uint8_t name[17];
                memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
                name[0] = 'Z';
                res = mzdsk_qd_rename ( &c, 1, name );
            };
            TEST_ASSERT_EQ_INT ( res, MZDSK_QD_OK );
            TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &c ), "result is clean" );
            TEST_ASSERT_EQ_UINT ( c.dir.n_entries, want[op].n );
            for ( uint32_t i = 0; i < want[op].n; i++ ) {
                if ( want[op].from[i] < 3 ) TEST_ASSERT ( test_same_entry ( &c, i, &doc, want[op].from[i] ), "file content kept" );
            };
            mzdsk_qd_doc_free ( &c );
        };

        /* Recover najde tytéž soubory */
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 3 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Chráněný blok bez mezery za posledním souborem (mezi všemi bloky jen 2 x 16h).
 *
 * Takový obraz není čistý, úpravy ho odmítnou a dokument se nezmění. Dovolené
 * jsou Get, Compact do kopie s chráněnými bloky, Recover, převod a Format.
 */
static int test_qd_protected_without_gap ( void ) {
    static const st_TEST_SPACING with = { 0, 0, 2, true }, without = { 0, 0, 2, false };
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, ref;
        TEST_ASSERT_EQ_INT ( test_doc_spacing ( &doc, f, &with, 3, g_len3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_doc_spacing ( &ref, f, &without, 3, g_len3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 8 );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.blocks[7].sync_offset, doc.dir.layout.blocks[7].gap_start );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_PROTECTED], 1 );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "image with a protected block is not clean" );
        TEST_ASSERT_EQ_INT ( test_same_files ( &doc, &ref ), 0 );

        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        static const uint32_t one = 1, order[3] = { 2, 0, 1 };
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "NEW", 10, 9 ), MZDSK_QD_ERR_NOT_CLEAN );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &one, 1 ), MZDSK_QD_ERR_NOT_CLEAN );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_ERR_NOT_CLEAN );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact ( &doc, NULL ), MZDSK_QD_ERR_NOT_CLEAN );

        st_QD_IMAGE out;
        st_MZDSK_QD_COMPACT rep;
        st_MZDSK_QD_DOC res;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, true, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.kept_protected, 1 );
        TEST_ASSERT_EQ_UINT ( rep.dropped_blocks, 0 );
        TEST_ASSERT_EQ_UINT ( rep.dropped_outside, 0 );
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_same_files ( &res, &ref ), 0 );
        TEST_ASSERT_EQ_UINT ( res.findings.n[MZDSK_QD_F_PROTECTED], 1 );
        mzdsk_qd_doc_free ( &res );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &doc, f ? QD_FORMAT_MZQ : QD_FORMAT_QDF, &out, NULL ), MZDSK_QD_OK );
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_same_files ( &res, &ref ), 0 );
        TEST_ASSERT_EQ_UINT ( res.findings.n[MZDSK_QD_F_PROTECTED], 1 );
        mzdsk_qd_doc_free ( &res );

        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 3 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, rec.n_cand, doc.img.format, &out ), MZDSK_QD_OK );
        mzdsk_qd_recover_free ( &rec );
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_same_files ( &res, &ref ), 0 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &res ), "recovered image is clean" );
        mzdsk_qd_doc_free ( &res );

        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "document unchanged" );
        test_snap_free ( &snap );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "formatted image is clean" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
        mzdsk_qd_doc_free ( &doc );
        mzdsk_qd_doc_free ( &ref );
    };
    return 0;
}


/**
 * @brief Bloky, které rozbor vidí až od qd 0.4.2, převod i Recover neztratí.
 *
 * MZQ: surový blok (značka 01h) s vadným koncem a délkou sahající přes soubor
 * za ním skončí před hlavičkou jako QD_BLOCK_RAW s QD_TAIL_TEXT_BAD; dřív
 * soubor pohltil. QDF: chráněný blok bez mezery, za jehož CRC jsou hned nuly;
 * dřív byl jen v neznámých bajtech a převod ho zahodil.
 */
static int test_qd_blocks_hidden_before_042 ( void ) {
    static const uint8_t rpre[3] = { 0x07, 0x00, 0x40 }, ppre[3] = { 0x07, 4, 0 }, data[4] = { 1, 2, 3, 4 };
    for ( int f = 0; f < 2; f++ ) {
        uint32_t size, p;
        uint8_t *buf = test_image_begin ( &size, &p, f, 2 );
        if ( !f ) {
            test_emit ( buf, &p, f, 50, 10, 0x01, rpre, 3, data, 4 );
            buf[p - 1] ^= 0x01;
        };
        test_emit_file ( buf, &p, f, 50, 10, 0, 300 );
        if ( f ) {
            test_emit ( buf, &p, f, 0, 10, QD_MARKER, ppre, 3, data, 4 );
            memset ( buf + p - QD_SYNC_AFTER, 0x00, QD_SYNC_AFTER );
        };
        st_MZDSK_QD_DOC doc, res;
        memset ( &doc, 0, sizeof ( doc ) );
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
        free ( buf );
        const st_QD_LAYOUT *lay = &doc.dir.layout;
        TEST_ASSERT_EQ_UINT ( lay->n_blocks, 4 );
        TEST_ASSERT_EQ_INT ( lay->blocks[f ? 3 : 1].kind, f ? QD_BLOCK_DATA : QD_BLOCK_RAW );
        TEST_ASSERT_EQ_INT ( lay->blocks[f ? 3 : 1].tail, f ? QD_TAIL_CRC_OK : QD_TAIL_TEXT_BAD );
        TEST_ASSERT_EQ_UINT ( doc.findings.n[MZDSK_QD_F_PROTECTED], 1 );
        TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "image is not clean" );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "NEW", 10, 9 ), MZDSK_QD_ERR_NOT_CLEAN );

        /* převod: všechny bloky, souhlas jen u surového bloku s vadným koncem */
        st_QD_IMAGE out;
        st_MZDSK_QD_CONV info;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_convert ( &doc, f ? QD_FORMAT_MZQ : QD_FORMAT_QDF, &out, &info ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( info.rep.blocks_out, 4 );
        TEST_ASSERT_EQ_UINT ( info.rep.raw_blocks, f ? 0 : 1 );
        TEST_ASSERT_EQ_UINT ( info.rep.bad_tails, f ? 0 : 1 );
        TEST_ASSERT_EQ_UINT ( info.unknown_dropped, 0 );
        TEST_ASSERT_EQ_INT ( info.needs_accept, !f );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( res.dir.layout.n_blocks, 4 );
        mzdsk_qd_doc_free ( &res );

        /* Recover: soubor najde, druhý blok uvede jako přeskočený */
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 1 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 1 );
        TEST_ASSERT_EQ_UINT ( rec.skip[0].block, f ? 3 : 1 );
        TEST_ASSERT_EQ_INT ( rec.skip[0].reason, f ? MZDSK_QD_SKIP_OTHER : MZDSK_QD_SKIP_BAD_TAIL );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Delete nad MZQ s 60 soubory po 1 B bez mezer, který končí za posledním blokem, obraz prodlouží.
 *
 * Knihovna zapíše zbylé bloky kanonicky, každý o 1 B delší (00h před 2 x 16h).
 * Součet přesáhne místo po smazaném souboru, takže se obraz musí smět
 * prodloužit. Druhý průchod maže prostřední soubor, před kterým se bajty
 * nesmějí změnit.
 */
static int test_qd_delete_without_gaps_grows ( void ) {
    static const st_TEST_SPACING tight = { 0, 0, 2, false };
    const uint32_t n = 60;
    for ( uint32_t del = 0; del < 6; del += 5 ) {
        st_MZDSK_QD_DOC doc, old;
        TEST_ASSERT_EQ_INT ( test_doc_spacing ( &doc, 0, &tight, n, NULL ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "image is clean" );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.blocks[2 * n].end, doc.img.size );
        memset ( &old, 0, sizeof ( old ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &del, 1 ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "result is clean" );
        TEST_ASSERT_EQ_UINT ( doc.revision, old.revision + 1 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, n - 1 );
        const st_QD_BLOCK *b = old.dir.layout.blocks;
        uint32_t removed = b[2 * del + 2].end - b[2 * del].end;
        TEST_ASSERT_EQ_UINT ( doc.img.size, old.img.size + 2 * ( n - 1 - del ) - removed );
        for ( uint32_t i = 0; i < n - 1; i++ ) {
            TEST_ASSERT ( test_same_entry ( &doc, i, &old, ( i < del ) ? i : i + 1 ), "file content kept" );
        };
        /* před smazaným souborem se mění jen hodnota počtu */
        TEST_ASSERT_EQ_MEM ( doc.img.data + b[0].end, old.img.data + b[0].end, b[2 * del].end - b[0].end );
        mzdsk_qd_doc_free ( &old );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief MZQ, jehož soubory sahají k řadě 0FFh do konce souboru (pravidlo R-L): změna pořadí i Replace projdou.
 *
 * Mazání v knihovně posune 0FFh dolů a za ně doplní nuly, čímž by řada
 * přestala sahat na konec souboru a výsledek by nebyl čistý.
 */
static int test_qd_rewrite_tail_ff_tail ( void ) {
    st_MZDSK_QD_DOC doc, old;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 0, 50, 3, g_len3 ), MZDSK_QD_OK );
    uint32_t end = doc.dir.layout.blocks[6].end;
    memset ( doc.img.data + end, 0xFF, doc.img.size - end );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "0FFh tail is clean" );
    memset ( &old, 0, sizeof ( old ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );

    static const uint32_t order[3] = { 1, 0, 2 };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &doc, order, 3 ), MZDSK_QD_OK );
    for ( uint32_t i = 0; i < 3; i++ ) TEST_ASSERT ( test_same_entry ( &doc, i, &old, order[i] ), "file moved intact" );

    static const uint32_t lens[2] = { 10, 4000 };
    for ( uint32_t k = 0; k < 2; k++ ) {
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &old, &doc ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdr;
        uint8_t *body = test_new_content ( &hdr, lens[k] );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_replace_entry ( &doc, 1, &hdr, body, lens[k] ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_check_replaced ( &doc, &old, 1, &hdr, body, lens[k] ), 0 );
        free ( body );
    };
    mzdsk_qd_doc_free ( &old );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/* ========================================================================
 * Recover (mzdsk_qd_recover.c)
 * ======================================================================== */


/**
 * @brief Projde dokument, ověří nalezené soubory a z všech sestaví nový obraz v obou formátech.
 *
 * Každý nalezený soubor (hlavička a tělo) se porovná se souborem `map[i]`
 * dokumentu `src`, výsledek sestavení musí být čistý a stejný v obou
 * formátech a zdroj se nesmí změnit.
 *
 * @param doc Poškozený dokument.
 * @param src Dokument před poškozením.
 * @param n Očekávaný počet nalezených souborů.
 * @param map Pro každý nalezený soubor jeho pořadí v `src`.
 * @param resynced Bitová maska nálezů s `resynced` (bit i = kandidát i).
 * @param rec Výstup: výsledek průchodu, uvolní volající mzdsk_qd_recover_free().
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_recover ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_DOC *src, uint32_t n, const uint32_t *map,
                          uint32_t resynced, st_MZDSK_QD_RECOVER *rec ) {
    st_TEST_SNAP snap;
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, doc ), 0 );
    memset ( rec, 0xEE, sizeof ( *rec ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( doc, rec ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( rec->n_cand, n );
    for ( uint32_t i = 0; i < n; i++ ) {
        const st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
        const st_QD_DIR_ENTRY *e = &src->dir.entries[map[i]];
        TEST_ASSERT_EQ_UINT ( c->header_offset, src->dir.layout.blocks[e->header_block].marker_offset );
        TEST_ASSERT_EQ_UINT ( c->body_offset, src->dir.layout.blocks[e->body_block].marker_offset );
        /* začátek bloku hlavičky i u souboru, který našlo jen hledání */
        TEST_ASSERT_EQ_UINT ( c->sync_offset, src->dir.layout.blocks[e->header_block].sync_offset );
        TEST_ASSERT_EQ_INT ( c->resynced, ( resynced >> i ) & 1 );
    };
    static const en_QD_FORMAT formats[2] = { QD_FORMAT_MZQ, QD_FORMAT_QDF };
    for ( int k = 0; k < 2; k++ ) {
        st_QD_IMAGE out;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( doc, rec->cand, rec->n_cand, formats[k], &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( out.format, formats[k] );
        st_MZDSK_QD_DOC res;
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &res ), "recovered image is clean" );
        TEST_ASSERT_EQ_UINT ( res.dir.n_entries, n );
        for ( uint32_t i = 0; i < n; i++ ) TEST_ASSERT ( test_same_entry ( &res, i, src, map[i] ), "file recovered intact" );
        mzdsk_qd_doc_free ( &res );
    };
    TEST_ASSERT ( test_snap_same ( &snap, doc ), "source unchanged" );
    test_snap_free ( &snap );
    return 0;
}


/**
 * @brief Vytvoří dokument se třemi soubory a jeho kopii pro porovnání.
 * @param doc Výstup: dokument k poškození.
 * @param src Výstup: kopie.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @return Výsledek modelu.
 */
static en_MZDSK_QD_RES test_recover_fixture ( st_MZDSK_QD_DOC *doc, st_MZDSK_QD_DOC *src, int qdf ) {
    memset ( src, 0, sizeof ( *src ) );
    en_MZDSK_QD_RES res = test_doc_tight ( doc, qdf, 50, 3, g_len3 );
    return ( res == MZDSK_QD_OK ) ? mzdsk_qd_doc_clone ( doc, src ) : res;
}


/** @brief Identické pořadí nalezených souborů. */
static const uint32_t g_map3[3] = { 0, 1, 2 };


/**
 * @brief Ověří řádek seznamu přeskočených bloků proti bloku běžného rozboru.
 * @param doc Procházený dokument.
 * @param s Řádek.
 * @param block Očekávané číslo bloku.
 * @param reason Očekávaný důvod.
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_skipped ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_SKIPPED *s, uint32_t block, en_MZDSK_QD_SKIP reason ) {
    uint32_t base = ( doc->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
    const st_QD_BLOCK *b = &doc->dir.layout.blocks[block];
    TEST_ASSERT_EQ_UINT ( s->block, block );
    TEST_ASSERT_EQ_INT ( s->reason, reason );
    TEST_ASSERT_EQ_INT ( s->tail, b->tail );
    TEST_ASSERT_EQ_UINT ( s->offset, base + b->sync_offset );
    TEST_ASSERT_EQ_UINT ( s->offset + s->size, base + b->end );
    return 0;
}


/** @brief Chybná hodnota počtu: všechny soubory, v rozsahu počtu jen první. */
static int test_qd_recover_count_value ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 2 ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 3, g_map3, 0, &rec ), 0 );
        TEST_ASSERT ( rec.cand[0].in_count && !rec.cand[1].in_count && !rec.cand[2].in_count, "in_count" );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 0 );
        TEST_ASSERT_NULL ( rec.skip );
        mzdsk_qd_recover_free ( &rec );
        TEST_ASSERT_NULL ( rec.cand );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    mzdsk_qd_recover_free ( NULL );
    return 0;
}


/** @brief Blok počtu s vadným koncem: všechny soubory, blok počtu v seznamu přeskočených. */
static int test_qd_recover_count_bad_tail ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        qd_image_track ( &doc.img, NULL )[doc.dir.layout.blocks[0].tail_offset] ^= 0xFF;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 3, g_map3, 0, &rec ), 0 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 1 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[0], 0, MZDSK_QD_SKIP_BAD_TAIL ), 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Společná část testů chybějícího bloku počtu: vynuluje jeho bajty a ověří nález všech souborů.
 *
 * Běžný rozbor pak bere hlavičku prvního souboru jako blok počtu a soubor ztratí.
 *
 * @param whole true = celý blok včetně konce, false = jen synchronizace.
 * @return 0 = OK, 1 = selhání.
 */
static int test_recover_without_count ( bool whole ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        const st_QD_BLOCK *cb = &src.dir.layout.blocks[0];
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        memset ( track + cb->sync_offset, 0x00, ( whole ? cb->end + cb->post_sync : cb->marker_offset ) - cb->sync_offset );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 3, g_map3, 0x01, &rec ), 0 );
        TEST_ASSERT ( !rec.cand[0].in_count && !rec.cand[1].in_count && !rec.cand[2].in_count, "in_count" );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Blok počtu bez synchronizace: najdou se všechny soubory včetně prvního. */
static int test_qd_recover_count_no_sync ( void ) {
    return test_recover_without_count ( false );
}


/** @brief Blok počtu celý vynulovaný: najdou se všechny soubory včetně prvního. */
static int test_qd_recover_count_missing ( void ) {
    return test_recover_without_count ( true );
}


/** @brief Délka hlavičky prvního souboru FFFFh: soubory 2 a 3 se najdou hledáním (`resynced`). */
static int test_qd_recover_bad_length ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        memset ( track + doc.dir.layout.blocks[1].marker_offset + 2, 0xFF, 2 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 2 );
        static const uint32_t map[2] = { 1, 2 };
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 2, map, 0x03, &rec ), 0 );
        TEST_ASSERT ( !rec.cand[0].in_count && !rec.cand[1].in_count, "in_count" );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 1 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[0], 1, MZDSK_QD_SKIP_BAD_TAIL ), 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Délka těla prvního souboru + 512 (spolkne začátek druhého): soubory 2 a 3 se najdou. */
static int test_qd_recover_body_length ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        /* délka je nižším bajtem napřed za značkou a příznakem: vyšší bajt + 2 = + 512 */
        track[doc.dir.layout.blocks[2].marker_offset + 3] += 2;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        static const uint32_t map[2] = { 1, 2 };
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 2, map, 0x01, &rec ), 0 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 2 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[0], 1, MZDSK_QD_SKIP_NO_BODY ), 0 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[1], 2, MZDSK_QD_SKIP_BAD_TAIL ), 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Dva soubory stejného jména: oba se najdou a oba jsou ve výsledku; výběr a pořadí určuje volající. */
static int test_qd_recover_duplicates ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        memset ( &src, 0, sizeof ( src ) );
        TEST_ASSERT_EQ_INT ( test_doc_duplicates ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &src ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 1 ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 3, g_map3, 0, &rec ), 0 );

        st_MZDSK_QD_CANDIDATE pick[2] = { rec.cand[2], rec.cand[0] };
        st_QD_IMAGE out;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, pick, 2, doc.img.format, &out ), MZDSK_QD_OK );
        st_MZDSK_QD_DOC res;
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( res.dir.n_entries, 2 );
        TEST_ASSERT ( test_same_entry ( &res, 0, &src, 2 ) && test_same_entry ( &res, 1, &src, 0 ), "picked order" );
        mzdsk_qd_doc_free ( &res );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Vadný konec těla: soubor se nenajde, seznam přeskočených vymezí bajty hlavičky i těla. */
static int test_qd_recover_skipped_list ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        qd_image_track ( &doc.img, NULL )[doc.dir.layout.blocks[4].tail_offset] ^= 0xFF;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        static const uint32_t map[2] = { 0, 2 };
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 2, map, 0, &rec ), 0 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 2 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[0], 3, MZDSK_QD_SKIP_NO_BODY ), 0 );
        TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[1], 4, MZDSK_QD_SKIP_BAD_TAIL ), 0 );

        /* za synchronizací (4 x 16h), značkou, příznakem a délkou leží v souboru obrazu data těla */
        uint8_t *body = NULL;
        uint32_t len = 0;
        st_QD_FILE_HEADER h;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &src, 1, &h, &body, &len ), MZDSK_QD_OK );
        TEST_ASSERT ( rec.skip[1].size > 8 + len, "range holds the whole body" );
        TEST_ASSERT_EQ_MEM ( doc.img.data + rec.skip[1].offset + 8, body, len );
        free ( body );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Důvody přeskočení: jiná délka v hlavičce, tělo bez hlavičky, chráněný blok a useknutá stopa. */
static int test_qd_recover_skip_reasons ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        static const uint8_t ppre[3] = { 0x07, 4, 0 }, pdata[4] = { 1, 2, 3, 4 };
        uint32_t size, p;
        uint8_t *buf = test_image_begin ( &size, &p, f, 4 );
        test_emit_file ( buf, &p, f, 50, 4, 0, 100 );
        test_emit_file ( buf, &p, f, 50, 4, 1, 200 );
        test_emit ( buf, &p, f, 50, 4, QD_MARKER, ppre, 3, pdata, 4 );
        test_emit_file ( buf, &p, f, 50, 4, 2, 300 );
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
        free ( buf );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 8 );

        /* soubor 0: fsize v hlavičce 101 s platným koncem; soubor 1: hlavička vynulovaná; soubor 2: useknuté tělo */
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        const st_QD_BLOCK *b = doc.dir.layout.blocks;
        track[b[1].payload_offset + 20] = 101;
        test_fix_crc ( &doc, 1 );
        memset ( track + b[3].sync_offset, 0x00, b[3].end + b[3].post_sync - b[3].sync_offset );
        doc.img.size = ( f ? QD_QDF_HEADER_SIZE : 0 ) + b[7].tail_offset + 1;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 7 );

        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 0 );
        TEST_ASSERT_NULL ( rec.cand );
        static const en_MZDSK_QD_SKIP want[6] = { MZDSK_QD_SKIP_SIZE_MISMATCH, MZDSK_QD_SKIP_SIZE_MISMATCH,
                                                  MZDSK_QD_SKIP_NO_HEADER, MZDSK_QD_SKIP_OTHER,
                                                  MZDSK_QD_SKIP_NO_BODY, MZDSK_QD_SKIP_TRUNCATED };
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 6 );
        for ( uint32_t i = 0; i < 6; i++ ) TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[i], i + 1, want[i] ), 0 );
        /* tělo s jinou délkou než hlavička je nejisté, tělo bez hlavičky a chráněný blok soubor nemají, useknuté tělo ano */
        static const en_MZDSK_QD_LOST lost[6] = { MZDSK_QD_LOST_KNOWN, MZDSK_QD_LOST_UNCERTAIN, MZDSK_QD_LOST_NONE,
                                                  MZDSK_QD_LOST_NONE, MZDSK_QD_LOST_KNOWN, MZDSK_QD_LOST_KNOWN };
        for ( uint32_t i = 0; i < 6; i++ ) TEST_ASSERT_EQ_INT ( rec.skip[i].lost, lost[i] );
        TEST_ASSERT_EQ_MEM ( rec.skip[4].fname, rec.skip[5].fname, MZDSK_QD_NAME_SIZE );
        TEST_ASSERT_EQ_UINT ( rec.n_lost, 2 );
        TEST_ASSERT_EQ_UINT ( rec.n_unsure, 3 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Ověří vlastníka přeskočeného bloku.
 * @param s Řádek.
 * @param lost Očekávaný stav.
 * @param src Dokument před poškozením.
 * @param file Soubor, jehož jméno se čeká (jen s KNOWN).
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_skip_owner ( const st_MZDSK_QD_SKIPPED *s, en_MZDSK_QD_LOST lost, const st_MZDSK_QD_DOC *src, uint32_t file ) {
    static const uint8_t none[MZDSK_QD_NAME_SIZE] = { 0 };
    TEST_ASSERT_EQ_INT ( s->lost, lost );
    TEST_ASSERT_EQ_MEM ( s->fname, ( lost == MZDSK_QD_LOST_KNOWN ) ? src->dir.entries[file].hdr.fname : none, MZDSK_QD_NAME_SIZE );
    return 0;
}


/**
 * @brief Jména souborů, které Recover nezachrání: hlavička a její tělo mají totéž jméno a počítají se jednou.
 *
 * Vadné CRC těla: oba bloky jméno z hlavičky, jeden ztracený soubor. Vadné
 * CRC hlavičky: jméno se nečte ("-"), tělo za ní nemá vlastníka a ztráta je jen možná. Změněná
 * délka těla: patřit hlavičce nemusí, jméno se nehádá.
 */
static int test_qd_recover_lost_names ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        st_MZDSK_QD_RECOVER rec;
        for ( int v = 0; v < 3; v++ ) {
            TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
            const st_QD_BLOCK *b = doc.dir.layout.blocks;
            uint8_t *track = qd_image_track ( &doc.img, NULL );
            if ( v == 0 ) {
                track[b[2].tail_offset] ^= 0xFF;
                track[b[4].tail_offset] ^= 0xFF;
            } else if ( v == 1 ) {
                track[b[3].tail_offset] ^= 0xFF;
            } else {
                track[b[6].marker_offset + 2] ^= 0x01;
            };
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            if ( v == 0 ) {
                TEST_ASSERT_EQ_UINT ( rec.n_skip, 4 );
                for ( uint32_t i = 0; i < 4; i++ ) {
                    TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[i], MZDSK_QD_LOST_KNOWN, &src, i / 2 ), 0 );
                };
                TEST_ASSERT_EQ_UINT ( rec.n_cand, 1 );
                TEST_ASSERT_EQ_UINT ( rec.n_lost, 2 );
                TEST_ASSERT_EQ_UINT ( rec.n_unsure, 0 );
            } else if ( v == 1 ) {
                TEST_ASSERT_EQ_UINT ( rec.n_skip, 2 );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[0], MZDSK_QD_LOST_NONE, &src, 0 ), 0 );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[1], MZDSK_QD_LOST_NONE, &src, 0 ), 0 );
                TEST_ASSERT_EQ_UINT ( rec.n_lost, 0 );
                TEST_ASSERT_EQ_UINT ( rec.n_unsure, 2 );
            } else {
                TEST_ASSERT_EQ_UINT ( rec.n_skip, 2 );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[0], MZDSK_QD_LOST_KNOWN, &src, 2 ), 0 );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[1], MZDSK_QD_LOST_UNCERTAIN, &src, 0 ), 0 );
                TEST_ASSERT_EQ_UINT ( rec.n_lost, 1 );
                TEST_ASSERT_EQ_UINT ( rec.n_unsure, 1 );
            };
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &src );
            mzdsk_qd_doc_free ( &doc );
        };
    };
    return 0;
}


/** @brief Délky těl čtyř souborů pro testy souhrnu ztrát. */
static const uint32_t g_len4[4] = { 300, 500, 400, 200 };


/**
 * @brief Vytvoří dokument se čtyřmi soubory a jeho kopii pro porovnání.
 * @param doc Výstup: dokument k poškození.
 * @param src Výstup: kopie.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @return Výsledek modelu.
 */
static en_MZDSK_QD_RES test_recover_four ( st_MZDSK_QD_DOC *doc, st_MZDSK_QD_DOC *src, int qdf ) {
    memset ( src, 0, sizeof ( *src ) );
    en_MZDSK_QD_RES res = test_doc_tight ( doc, qdf, 50, 4, g_len4 );
    return ( res == MZDSK_QD_OK ) ? mzdsk_qd_doc_clone ( doc, src ) : res;
}


/**
 * @brief Najde řádek hlavičky souboru zdroje v seznamu přeskočených a ověří její polohu.
 * @param rec Výsledek.
 * @param src Dokument před poškozením.
 * @param file Soubor.
 * @return Řádek, nebo NULL, když v seznamu právě jednou není.
 */
static const st_MZDSK_QD_SKIPPED* test_skip_header ( const st_MZDSK_QD_RECOVER *rec, const st_MZDSK_QD_DOC *src, uint32_t file ) {
    const st_QD_BLOCK *b = &src->dir.layout.blocks[src->dir.entries[file].header_block];
    uint32_t base = ( src->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
    const st_MZDSK_QD_SKIPPED *hit = NULL;
    for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
        if ( i && ( rec->skip[i].offset < rec->skip[i - 1].offset ) ) return NULL;
        if ( ( rec->skip[i].offset != base + b->sync_offset ) || ( rec->skip[i].size != b->end - b->sync_offset ) ) continue;
        if ( hit ) return NULL;
        hit = &rec->skip[i];
    };
    return hit;
}


/**
 * @brief Souhrn ztrát Recover nepopírá ztrátu a nepočítá soubor navíc (posudek N01 a review úkolu 9, Minor 1).
 *
 * Varianty: 0 vadná délka hlavičky 1; 1 porušená synchronizace hlavičky 1
 * a vadné tělo 2; 2 vadná délka těla 1 překryje soubor 2 s vadným tělem;
 * 3 totéž u prvního souboru; 4 místo těla 0 druhý exemplář hlavičky 1;
 * 5 totéž, ale exemplář se liší adresou spuštění (shoda jen ve jméně);
 * 6 místo těla 0 druhý exemplář hlavičky 0: ztracený soubor je jeden, ne dva.
 */
static int test_qd_recover_loss_summary ( void ) {
    static const struct {
        uint32_t cand, lost;        /* zachráněné a prokazatelně ztracené soubory */
        int hidden;                 /* soubor, jehož hlavička leží v jiném bloku, nebo -1 */
    } want[7] = { { 3, 0, -1 }, { 3, 1, 2 }, { 2, 2, 2 }, { 2, 2, 1 }, { 3, 1, -1 }, { 3, 2, -1 }, { 3, 1, -1 } };
    for ( int f = 0; f < 2; f++ ) {
        for ( int v = 0; v < 7; v++ ) {
            st_MZDSK_QD_DOC doc, src;
            TEST_ASSERT_EQ_INT ( test_recover_four ( &doc, &src, f ), MZDSK_QD_OK );
            const st_QD_BLOCK *b = src.dir.layout.blocks;
            uint8_t *track = qd_image_track ( &doc.img, NULL );
            if ( v == 0 ) {
                track[b[3].marker_offset + 2] = 0x00;
                track[b[3].marker_offset + 3] = 0x05;
            } else if ( v == 1 ) {
                /* 16h 16h 11h před zbytkem synchronizace: značka 11h s délkou 1616h */
                memset ( track + b[3].sync_offset - 3, QD_SYNC, 2 );
                track[b[3].sync_offset - 1] = 0x11;
                track[b[6].tail_offset] ^= 0xFF;
            } else if ( v < 4 ) {
                uint32_t i = ( v == 2 ) ? 4 : 2;
                track[b[i].marker_offset + 3] += 2;
                track[b[i + 2].tail_offset] ^= 0xFF;
            } else {
                const st_QD_BLOCK *h = &b[( v == 6 ) ? 1 : 3];
                uint32_t len = h->end + h->post_sync - h->sync_offset;
                memset ( track + b[2].sync_offset, 0x00, b[2].end + b[2].post_sync - b[2].sync_offset );
                memcpy ( track + b[2].sync_offset, track + h->sync_offset, len );
                if ( v == 5 ) {
                    track[b[2].sync_offset + 4 + 4 + 24] ^= 0x01;
                    uint32_t m = b[2].sync_offset + 4;
                    uint16_t crc = qd_crc16 ( track + m, 4 + QD_HEADER_SIZE );
                    if ( f ) track[m + 4 + QD_HEADER_SIZE] = ( uint8_t ) crc;
                    if ( f ) track[m + 5 + QD_HEADER_SIZE] = ( uint8_t ) ( crc >> 8 );
                };
            };
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, want[v].cand );
            TEST_ASSERT_EQ_UINT ( rec.n_lost, want[v].lost );
            uint32_t unsure = 0, repeated = 0;
            for ( uint32_t i = 0; i < rec.n_skip; i++ ) {
                const st_MZDSK_QD_SKIPPED *s = &rec.skip[i];
                if ( s->unsure ) unsure++;
                TEST_ASSERT_EQ_INT ( s->block == MZDSK_QD_BLOCK_NONE, s->reason == MZDSK_QD_SKIP_HIDDEN_HEADER );
                if ( s->lost != MZDSK_QD_LOST_REPEATED ) {
                    TEST_ASSERT_EQ_UINT ( s->same_as, 0 );
                    continue;
                };
                repeated++;
                /* exemplář hlavičky ztraceného souboru číslo nalezeného souboru nemá */
                TEST_ASSERT_EQ_UINT ( s->same_as, ( v == 6 ) ? 0 : 1 );
                TEST_ASSERT_EQ_MEM ( s->fname, src.dir.entries[( v == 6 ) ? 0 : 1].hdr.fname, MZDSK_QD_NAME_SIZE );
            };
            TEST_ASSERT_EQ_UINT ( rec.n_unsure, unsure );
            TEST_ASSERT_EQ_UINT ( repeated, ( v == 4 || v == 6 ) ? 1 : 0 );
            if ( v != 5 ) TEST_ASSERT ( unsure > 0, "unknown content is announced" );
            if ( want[v].hidden >= 0 ) {
                const st_MZDSK_QD_SKIPPED *s = test_skip_header ( &rec, &src, ( uint32_t ) want[v].hidden );
                TEST_ASSERT_NOT_NULL ( s );
                /* v MZQ najde běžný rozbor konec bloku se značkou 11h podle textu CRC, hlavička 2 je pak běžný blok */
                TEST_ASSERT_EQ_INT ( s->reason, ( !f && ( v == 1 ) ) ? MZDSK_QD_SKIP_NO_BODY : MZDSK_QD_SKIP_HIDDEN_HEADER );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( s, MZDSK_QD_LOST_KNOWN, &src, ( uint32_t ) want[v].hidden ), 0 );
                TEST_ASSERT ( !s->unsure, "lost file is certain" );
            };
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &src );
            mzdsk_qd_doc_free ( &doc );
        };
    };
    return 0;
}


/**
 * @brief Nula ztracených bez nejistoty: vše zachráněné, vadný blok počtu i hlavička uvnitř dat zachráněného souboru.
 *
 * Chybí-li blok počtu, bere běžný rozbor jako blok počtu hlavičku prvního
 * souboru: s vadným tělem je to ztracený soubor se jménem, nečitelná je nejistá.
 */
static int test_qd_recover_loss_count_block ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        for ( int v = 0; v < 4; v++ ) {
            st_MZDSK_QD_DOC doc, src;
            TEST_ASSERT_EQ_INT ( test_recover_four ( &doc, &src, f ), MZDSK_QD_OK );
            const st_QD_BLOCK *b = src.dir.layout.blocks;
            uint8_t *track = qd_image_track ( &doc.img, NULL );
            if ( v == 1 ) track[b[0].tail_offset] ^= 0xFF;
            if ( v >= 2 ) memset ( track + b[0].sync_offset, 0x00, b[0].end + b[0].post_sync - b[0].sync_offset );
            if ( v == 2 ) track[b[2].tail_offset] ^= 0xFF;
            if ( v == 3 ) track[b[1].tail_offset] ^= 0xFF;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, ( v < 2 ) ? 4 : 3 );
            TEST_ASSERT_EQ_UINT ( rec.n_lost, ( v == 2 ) ? 1 : 0 );
            TEST_ASSERT_EQ_INT ( rec.n_unsure != 0, v == 3 );
            if ( v == 1 ) TEST_ASSERT_EQ_UINT ( rec.n_skip, 1 );
            if ( v == 2 ) {
                const st_MZDSK_QD_SKIPPED *s = test_skip_header ( &rec, &src, 0 );
                TEST_ASSERT_NOT_NULL ( s );
                TEST_ASSERT_EQ_UINT ( s->block, 0 );
                TEST_ASSERT_EQ_INT ( s->reason, MZDSK_QD_SKIP_NO_BODY );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( s, MZDSK_QD_LOST_KNOWN, &src, 0 ), 0 );
                TEST_ASSERT_EQ_UINT ( rec.n_skip, 2 );
                TEST_ASSERT_EQ_INT ( test_skip_owner ( &rec.skip[1], MZDSK_QD_LOST_KNOWN, &src, 0 ), 0 );
            };
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &src );
            mzdsk_qd_doc_free ( &doc );
        };

        /* tělo zachráněného souboru obsahuje celý blok hlavičky i se synchronizací */
        st_MZDSK_QD_DOC doc;
        static const uint32_t len = 400;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 50, 1, &len ), MZDSK_QD_OK );
        const st_QD_BLOCK *b = doc.dir.layout.blocks;
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        memcpy ( track + b[2].payload_offset + 100, track + b[1].sync_offset, b[1].end - b[1].sync_offset );
        test_fix_crc ( &doc, 2 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 1 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip + rec.n_lost + rec.n_unsure, 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Souhrn ztrát Recover pozná, že soubor chybí, i když po něm nezůstal blok ani čitelná hlavička.
 *
 * Dokument má čtyři soubory, bloky 0 (počet) až 8. Varianty 0 až 6 ztrátu
 * přiznat musí: 0 soubor 1 vynulovaný; 1 stopa useknutá před souborem 2;
 * 2 useknutá v těle souboru 1; 3 přepsané jen synchronizace a značky souboru 1;
 * 4 počet o 2 vyšší; 5 počet 2 a poškozené synchronizace souboru 2 za ním;
 * 6 jen nuly a jeden blok počtu. Varianty 7 až 10 se ozvat nesmí: nepoškozený
 * obraz, počet 0FFh, vynulovaný blok počtu a blok počtu s vadným koncem.
 */
static int test_qd_recover_missing_files ( void ) {
    static const struct {
        uint32_t cand, lost, missing;
        int unknown;                /* 1 = zbyly neznámé bajty */
    } want[11] = { { 3, 0, 2, 0 }, { 2, 0, 4, 0 }, { 1, 1, 4, 0 }, { 3, 0, 2, 1 }, { 4, 0, 2, 0 }, { 3, 0, 0, 1 },
                   { 0, 0, 8, 0 }, { 4, 0, 0, 0 }, { 4, 0, 0, 0 }, { 4, 0, 0, 0 }, { 4, 0, 0, 0 } };
    for ( int f = 0; f < 2; f++ ) {
        for ( int v = 0; v < 11; v++ ) {
            st_MZDSK_QD_DOC doc, src;
            TEST_ASSERT_EQ_INT ( test_recover_four ( &doc, &src, f ), MZDSK_QD_OK );
            const st_QD_BLOCK *b = src.dir.layout.blocks;
            uint32_t size;
            uint8_t *track = qd_image_track ( &doc.img, &size );
            const uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
            const uint32_t count_end = b[0].end + b[0].post_sync;
            if ( v == 0 ) memset ( track + b[3].sync_offset, 0x00, b[5].sync_offset - b[3].sync_offset );
            if ( v == 1 ) doc.img.size = base + b[5].sync_offset;
            if ( v == 2 ) doc.img.size = base + b[4].payload_offset + 100;
            if ( ( v == 3 ) || ( v == 5 ) ) {
                const uint32_t i = ( v == 3 ) ? 3 : 5;
                memset ( track + b[i].gap_start, 0x00, b[i].marker_offset + 1 - b[i].gap_start );
                memset ( track + b[i + 1].gap_start, 0x00, b[i + 1].marker_offset + 1 - b[i + 1].gap_start );
                /* řady 16h za koncem bloku by rozbor vzal jako synchronizaci */
                memset ( track + b[i].end, 0x00, b[i].post_sync );
                memset ( track + b[i + 1].end, 0x00, b[i + 1].post_sync );
            };
            if ( v == 6 ) memset ( track + count_end, 0x00, size - count_end );
            if ( v == 9 ) memset ( track + b[0].sync_offset, 0x00, count_end - b[0].sync_offset );
            if ( v == 10 ) track[b[0].tail_offset] ^= 0xFF;
            if ( ( v == 4 ) || ( v == 5 ) || ( v == 8 ) ) {
                TEST_ASSERT_EQ_INT ( test_set_count ( &doc, ( v == 4 ) ? 10 : ( v == 5 ) ? 2 : 0xFF ), MZDSK_QD_OK );
            };
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, want[v].cand );
            TEST_ASSERT_EQ_UINT ( rec.n_lost, want[v].lost );
            TEST_ASSERT_EQ_UINT ( rec.n_unsure, 0 );
            TEST_ASSERT_EQ_UINT ( rec.n_missing, want[v].missing );
            TEST_ASSERT_EQ_INT ( rec.n_unknown != 0, want[v].unknown );
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &src );
            mzdsk_qd_doc_free ( &doc );
        };

        /* naformátovaný disk, i s jedním souborem zapsaným do vzoru, a chráněný blok za počtem */
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        for ( uint32_t i = 0; i < 2; i++ ) {
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, i );
            TEST_ASSERT_EQ_UINT ( rec.n_lost + rec.n_unsure + rec.n_missing + rec.n_unknown, 0 );
            mzdsk_qd_recover_free ( &rec );
            if ( !i ) TEST_ASSERT_EQ_INT ( test_put ( &doc, "ONE", 300, 7 ), MZDSK_QD_OK );
        };
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Hlavička v datech, která délkou patří čitelné hlavičce ztraceného souboru, je nejistá, ne ztracená.
 *
 * Soubor 1 má v datech blok hlavičky cizího souboru a vadný konec těla:
 * varianta 0 = tělo má délku podle hlavičky (ztracený je jen soubor 1);
 * varianta 1 = délka těla nesouhlasí, hlavička uvnitř smí patřit souboru,
 * který delší blok překryl, a počítá se.
 */
static int test_qd_recover_header_in_lost_data ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        for ( int v = 0; v < 2; v++ ) {
            st_MZDSK_QD_DOC doc, src;
            TEST_ASSERT_EQ_INT ( test_recover_four ( &doc, &src, f ), MZDSK_QD_OK );
            const st_QD_BLOCK *b = src.dir.layout.blocks;
            uint8_t *track = qd_image_track ( &doc.img, NULL );
            const uint32_t at = b[4].payload_offset + 100;
            memcpy ( track + at, track + b[5].sync_offset, b[5].end - b[5].sync_offset );
            const uint32_t m = at + ( b[5].marker_offset - b[5].sync_offset );
            track[m + 4 + 1] = 'X';
            if ( f ) {
                uint16_t crc = qd_crc16 ( track + m, 4 + QD_HEADER_SIZE );
                track[m + 4 + QD_HEADER_SIZE] = ( uint8_t ) crc;
                track[m + 5 + QD_HEADER_SIZE] = ( uint8_t ) ( crc >> 8 );
            };
            track[b[4].tail_offset] ^= 0xFF;
            if ( v == 1 ) track[b[4].marker_offset + 2] ^= 0x01;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, 3 );
            TEST_ASSERT_EQ_UINT ( rec.n_lost, v ? 2 : 1 );
            const st_MZDSK_QD_SKIPPED *in = NULL;
            uint32_t unsure = 0;
            for ( uint32_t i = 0; i < rec.n_skip; i++ ) {
                if ( rec.skip[i].offset == ( f ? QD_QDF_HEADER_SIZE : 0 ) + at ) in = &rec.skip[i];
                if ( rec.skip[i].unsure ) unsure++;
            };
            TEST_ASSERT_NOT_NULL ( in );
            TEST_ASSERT_EQ_INT ( in->fname[0], 'X' );
            TEST_ASSERT_EQ_INT ( in->lost, MZDSK_QD_LOST_KNOWN );
            TEST_ASSERT_EQ_INT ( in->reason, MZDSK_QD_SKIP_HIDDEN_HEADER );
            TEST_ASSERT_EQ_INT ( in->unsure, v == 0 );
            TEST_ASSERT_EQ_UINT ( rec.n_unsure, unsure );
            const st_MZDSK_QD_SKIPPED *own = test_skip_header ( &rec, &src, 1 );
            TEST_ASSERT_NOT_NULL ( own );
            TEST_ASSERT ( !own->unsure, "the damaged file itself is certain" );
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &src );
            mzdsk_qd_doc_free ( &doc );
        };
    };
    return 0;
}


/**
 * @brief Offset pátého bajtu těla prvního souboru ve stopě obrazu.
 * @param img Obraz aspoň s jedním souborem.
 * @return Offset; 0 = rozbor selhal nebo tělo chybí.
 */
static uint32_t test_first_body_byte ( const st_QD_IMAGE *img ) {
    st_QD_LAYOUT lay;
    if ( QD_OK != qd_image_scan ( img, &lay ) ) return 0;
    uint32_t at = ( lay.n_blocks > 2 ) ? lay.blocks[2].payload_offset + 4 : 0;
    qd_layout_free ( &lay );
    return at;
}


/**
 * @brief Operace do nového obrazu odhalí porušenou kopii: ERR_VERIFY, výstup vynulovaný, zdroj beze změny.
 *
 * Háček poruší bajt těla prvního souboru (Compact, Recover) nebo bajt mimo
 * přepsaný úsek (patch, přes něj i Fix CRC a Set count). Háček platí pro
 * jedno volání, další projde.
 */
static int test_qd_new_image_verify ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_four ( &doc, &src, f ), MZDSK_QD_OK );
        const uint32_t at = doc.dir.layout.blocks[2].payload_offset + 5;
        st_QD_IMAGE out;

        /* v novém obrazu leží data jinde: offset pro háček se bere z výsledku bez poškození */
        st_MZDSK_QD_COMPACT rep;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, false, &out, &rep ), MZDSK_QD_OK );
        uint32_t built = test_first_body_byte ( &out );
        qd_image_free ( &out );
        TEST_ASSERT ( built != 0, "the first body of the compacted image" );
        mzdsk_qd_test_corrupt_after_op ( built );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, false, &out, &rep ), MZDSK_QD_ERR_VERIFY );
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_compact_to ( &doc, false, &out, &rep ), MZDSK_QD_OK );
        qd_image_free ( &out );

        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 4 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, rec.n_cand, doc.img.format, &out ), MZDSK_QD_OK );
        built = test_first_body_byte ( &out );
        qd_image_free ( &out );
        TEST_ASSERT ( built != 0, "the first body of the recovered image" );
        mzdsk_qd_test_corrupt_after_op ( built );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, rec.n_cand, doc.img.format, &out ), MZDSK_QD_ERR_VERIFY );
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, rec.n_cand, doc.img.format, &out ), MZDSK_QD_OK );
        qd_image_free ( &out );
        mzdsk_qd_recover_free ( &rec );

        /* patch: porušený bajt před úsekem, v něm a za ním */
        const uint8_t bytes[2] = { 0x12, 0x34 };
        const uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        for ( int d = -1; d <= 2; d++ ) {
            mzdsk_qd_test_corrupt_after_op ( at + ( uint32_t ) d );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, base + at, bytes, 2, &out ), MZDSK_QD_ERR_VERIFY );
            TEST_ASSERT_NULL ( out.data );
        };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, base + at, bytes, 2, &out ), MZDSK_QD_OK );
        qd_image_free ( &out );
        mzdsk_qd_test_corrupt_after_op ( at );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 2, &out, NULL ), MZDSK_QD_ERR_VERIFY );
        TEST_ASSERT_NULL ( out.data );

        TEST_ASSERT_EQ_UINT ( doc.img.size, src.img.size );
        TEST_ASSERT_EQ_MEM ( doc.img.data, src.img.data, src.img.size );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Texty důvodů přeskočení: neprázdné, navzájem různé a neznámá hodnota jako OTHER. */
static int test_qd_recover_skip_strings ( void ) {
    for ( int a = MZDSK_QD_SKIP_BAD_TAIL; a <= MZDSK_QD_SKIP_OTHER; a++ ) {
        const char *t = mzdsk_qd_skip_string ( ( en_MZDSK_QD_SKIP ) a );
        TEST_ASSERT_NOT_NULL ( t );
        TEST_ASSERT ( t[0] != '\0', "reason text" );
        for ( int b = MZDSK_QD_SKIP_BAD_TAIL; b < a; b++ ) {
            TEST_ASSERT_NEQ_STR ( t, mzdsk_qd_skip_string ( ( en_MZDSK_QD_SKIP ) b ) );
        };
    };
    TEST_ASSERT_EQ_STR ( mzdsk_qd_skip_string ( ( en_MZDSK_QD_SKIP ) 99 ), mzdsk_qd_skip_string ( MZDSK_QD_SKIP_OTHER ) );
    return 0;
}


/** @brief Nic k obnovení: prázdný obraz dá prázdné seznamy a sestavení se odmítne s prázdným výstupem. */
static int test_qd_recover_nothing_refused ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 0 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 0 );
        st_QD_IMAGE out;
        memset ( &out, 0xEE, sizeof ( out ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, rec.n_cand, doc.img.format, &out ), MZDSK_QD_ERR_NO_BLOCKS );
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_UINT ( out.size, 0 );
        mzdsk_qd_doc_free ( &doc );

        /* naformátovaný disk bez souborů: vzor ani platný blok počtu v seznamu nejsou */
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand + rec.n_skip, 0 );
        mzdsk_qd_doc_free ( &doc );
    };

    /* QDF kratší než hlavička nemá stopu; dokument bez dat a NULL jsou chyba */
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    st_MZDSK_QD_RECOVER rec;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( NULL, &rec ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, NULL ), MZDSK_QD_ERR_LIB );
    static const uint8_t stub[12] = "-QD format-";
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, stub, sizeof ( stub ) ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( rec.n_cand + rec.n_skip, 0 );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Sestavení odmítne kandidáta, který dokumentu neodpovídá, neznámý formát a soubory, které se nevejdou. */
static int test_qd_recover_build_rejects ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        static const uint32_t lens[2] = { 40000, 40000 };
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, f, 3, 2, lens ), MZDSK_QD_OK );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rec.n_cand, 2 );
        en_QD_FORMAT fmt = doc.img.format;
        st_QD_IMAGE out;

        st_MZDSK_QD_CANDIDATE c = rec.cand[0];
        c.hdr.fstrt ^= 1;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, &c, 1, fmt, &out ), MZDSK_QD_ERR_INDEX );
        c = rec.cand[0];
        c.header_offset++;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, &c, 1, fmt, &out ), MZDSK_QD_ERR_INDEX );
        c = rec.cand[0];
        c.body_offset = UINT32_MAX - 1;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, &c, 1, fmt, &out ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, 2, QD_FORMAT_UNKNOWN, &out ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( NULL, rec.cand, 2, fmt, &out ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, rec.cand, 2, fmt, NULL ), MZDSK_QD_ERR_LIB );

        /* tři soubory po 40 000 B se nevejdou do žádného formátu */
        st_MZDSK_QD_CANDIDATE three[3] = { rec.cand[0], rec.cand[1], rec.cand[0] };
        memset ( &out, 0xEE, sizeof ( out ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_build ( &doc, three, 3, fmt, &out ), MZDSK_QD_ERR_LIMIT );
        TEST_ASSERT_NULL ( out.data );
        TEST_ASSERT_EQ_UINT ( out.size, 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Synchronizace bez bloku (stub) mezi hlavičkou a tělem soubor neschová. */
static int test_qd_recover_stub_between ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, src;
        TEST_ASSERT_EQ_INT ( test_recover_fixture ( &doc, &src, f ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        memset ( track + doc.dir.layout.blocks[4].gap_start + 10, QD_SYNC, 3 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        st_MZDSK_QD_RECOVER rec;
        TEST_ASSERT_EQ_INT ( test_recover ( &doc, &src, 3, g_map3, 0, &rec ), 0 );
        TEST_ASSERT_EQ_UINT ( rec.n_skip, 0 );
        mzdsk_qd_recover_free ( &rec );
        mzdsk_qd_doc_free ( &src );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Délky u konce stopy: stopa useknutá na každém místě od hlavičky posledního souboru.
 *
 * Soubor se smí najít, jen když je ve stopě celý. Buffer dokumentu má přesně
 * délku obrazu, takže čtení za něj zachytí kontrola paměti, pokud test běží
 * pod ní.
 */
static int test_qd_recover_bounds ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        static const uint32_t lens[2] = { 10, 40 };
        st_MZDSK_QD_DOC full, doc;
        TEST_ASSERT_EQ_INT ( test_doc_tight ( &full, f, 20, 2, lens ), MZDSK_QD_OK );
        memset ( &doc, 0, sizeof ( doc ) );
        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        uint32_t from = base + full.dir.layout.blocks[3].sync_offset, end = base + full.dir.layout.blocks[4].end;
        for ( uint32_t size = from; size <= end + 2; size++ ) {
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, full.img.format, full.img.data, size ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, ( size >= end ) ? 2 : 1 );
            mzdsk_qd_recover_free ( &rec );
        };
        mzdsk_qd_doc_free ( &doc );
        mzdsk_qd_doc_free ( &full );
    };
    return 0;
}


/**
 * @brief Obraz 4 MiB plný 16h a plný synchronizací bez bloku za hlavičkou: průchod skončí v čase úměrném délce.
 *
 * Průchod, který by řadu 16h nebo synchronizace za hlavičkou bral od každého
 * bajtu znovu, by udělal řádově 10^12 kroků a test by nedoběhl.
 */
static int test_qd_recover_large_sync_run ( void ) {
    uint8_t *buf = malloc ( MZDSK_QD_LOAD_MAX );
    TEST_ASSERT_NOT_NULL ( buf );
    for ( int f = 0; f < 2; f++ ) {
        for ( int kind = 0; kind < 2; kind++ ) {
            memset ( buf, kind ? 0x00 : QD_SYNC, MZDSK_QD_LOAD_MAX );
            uint32_t p = 0;
            if ( f ) {
                memcpy ( buf, QD_QDF_SIGNATURE, QD_QDF_SIGNATURE_SIZE );
                memset ( buf + QD_QDF_SIGNATURE_SIZE, QD_QDF_RESERVED_BYTE, QD_QDF_HEADER_SIZE - QD_QDF_SIGNATURE_SIZE );
                p = QD_QDF_HEADER_SIZE;
            };
            uint32_t head = p;
            if ( kind ) {
                /* hlavičky s platným koncem, za nimi synchronizace se sedmi nulami až do konce */
                for ( uint32_t i = 0; i < 3; i++ ) {
                    test_emit_file ( buf, &head, f, 20, 4, i, 10 );
                };
                static const uint8_t hpre[3] = { QD_FLAG_HEADER, QD_HEADER_SIZE, 0 };
                static const uint8_t raw[QD_HEADER_SIZE] = { 1, 'X', 0x0D };
                test_emit ( buf, &head, f, 20, 4, QD_MARKER, hpre, 3, raw, sizeof ( raw ) );
                for ( uint32_t k = head + 7; k + 2 < MZDSK_QD_LOAD_MAX; k += 9 ) memset ( buf + k, QD_SYNC, 2 );
            };
            st_MZDSK_QD_DOC doc;
            memset ( &doc, 0, sizeof ( doc ) );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, MZDSK_QD_LOAD_MAX ), MZDSK_QD_OK );
            st_MZDSK_QD_RECOVER rec;
            TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_UINT ( rec.n_cand, kind ? 3 : 0 );
            mzdsk_qd_recover_free ( &rec );
            mzdsk_qd_doc_free ( &doc );
        };
    };
    free ( buf );
    return 0;
}


/**
 * @brief Vytvoří pevný odkaz na soubor (na Windows přes UTF-16).
 * @param path Existující soubor v UTF-8.
 * @param link_path Cesta odkazu v UTF-8.
 * @return 0 = OK.
 */
static int test_hardlink_utf8 ( const char *path, const char *link_path ) {
#ifdef _WIN32
    wchar_t *w = test_to_wide ( path, CP_UTF8 );
    wchar_t *l = test_to_wide ( link_path, CP_UTF8 );
    int rc = ( w && l && CreateHardLinkW ( l, w, NULL ) ) ? 0 : 1;
    free ( w );
    free ( l );
    return rc;
#else
    return link ( path, link_path );
#endif
}


/** @brief Tentýž cíl: cesta přes `..`, pevný odkaz, jiná velikost písmen (Windows) a diakritika; jiný a chybějící soubor ne. */
static int test_qd_fs_same_target ( void ) {
    char tmp_raw[256], tmp[1024];
    TEST_ASSERT_NOT_NULL ( test_make_tmpdir ( tmp_raw, sizeof ( tmp_raw ), "qd_target" ) );
    TEST_ASSERT_EQ_INT ( test_tmpdir_utf8 ( tmp_raw, tmp, sizeof ( tmp ) ), 0 );
    /* a/, a/b/, a/x.qdf, a/b/../x.qdf, a/y.qdf (stejný obsah), a/žluť.qdf (pevný odkaz na x.qdf) */
    char dir_a[1100], dir_b[1100], x[1100], x_up[1100], y[1100], hard[1100], hard_up[1100], missing[1100], upper[1100];
    snprintf ( dir_a, sizeof ( dir_a ), "%s/a", tmp );
    snprintf ( dir_b, sizeof ( dir_b ), "%s/a/b", tmp );
    snprintf ( x, sizeof ( x ), "%s/a/x.qdf", tmp );
    snprintf ( x_up, sizeof ( x_up ), "%s/a/b/../x.qdf", tmp );
    snprintf ( y, sizeof ( y ), "%s/a/y.qdf", tmp );
    snprintf ( hard, sizeof ( hard ), "%s/a/žluť.qdf", tmp );
    snprintf ( hard_up, sizeof ( hard_up ), "%s/a/b/../žluť.qdf", tmp );
    snprintf ( missing, sizeof ( missing ), "%s/a/missing.qdf", tmp );
    snprintf ( upper, sizeof ( upper ), "%s/A/X.QDF", tmp );

    static const uint8_t data[4] = { 1, 2, 3, 4 };
    int setup = test_mkdir_utf8 ( dir_a ) || test_mkdir_utf8 ( dir_b ) || test_write_file_utf8 ( x, data, sizeof ( data ) )
        || test_write_file_utf8 ( y, data, sizeof ( data ) ) || test_hardlink_utf8 ( x, hard );
    bool self = mzdsk_qd_fs_same_target ( x, x );
    bool up = mzdsk_qd_fs_same_target ( x, x_up );
    bool link_same = mzdsk_qd_fs_same_target ( x, hard );
    bool diacritics = mzdsk_qd_fs_same_target ( hard, hard_up );
    bool other_case = mzdsk_qd_fs_same_target ( x, upper );
    bool other = mzdsk_qd_fs_same_target ( x, y );
    bool none = mzdsk_qd_fs_same_target ( x, missing );
    bool none_rev = mzdsk_qd_fs_same_target ( missing, x );
    /* porovnání soubory jen otevře: obsah zůstane a jdou hned smazat */
    uint8_t *got = NULL;
    uint32_t got_size = 0;
    int rrc = mzdsk_qd_fs_read_file ( x, 100, &got, &got_size );
    bool kept = ( rrc == 0 ) && ( got_size == sizeof ( data ) ) && ( 0 == memcmp ( got, data, sizeof ( data ) ) );
    free ( got );

    test_remove_utf8 ( hard, 0 );
    test_remove_utf8 ( y, 0 );
    test_remove_utf8 ( x, 0 );
    bool removed = !test_file_exists ( x ) && !test_file_exists ( hard );
    test_remove_utf8 ( dir_b, 1 );
    test_remove_utf8 ( dir_a, 1 );
    test_remove_utf8 ( tmp, 1 );

    TEST_ASSERT_EQ_INT ( setup, 0 );
    TEST_ASSERT ( self, "same path" );
    TEST_ASSERT ( up, "path through .." );
    TEST_ASSERT ( link_same, "hard link" );
    TEST_ASSERT ( diacritics, "path with diacritics" );
#ifdef _WIN32
    TEST_ASSERT ( other_case, "different case" );
#else
    ( void ) other_case;
#endif
    TEST_ASSERT ( !other, "another file with the same content" );
    TEST_ASSERT ( !none && !none_rev, "missing target" );
    TEST_ASSERT ( !mzdsk_qd_fs_same_target ( NULL, "x" ) && !mzdsk_qd_fs_same_target ( "x", NULL ), "NULL path" );
    TEST_ASSERT ( kept, "content untouched" );
    TEST_ASSERT ( removed, "no open handle left" );
    return 0;
}


/**
 * @brief Sestaví disk, kde za osamělou hlavičkou A následuje jiný blok stejné délky těla, a ověří Recover.
 *
 * Varianty: 0 = za hlavičkou A jeden bajt 16h, mezera a soubor B; 1 = soubor B
 * hned za hlavičkou A bez mezery; 2 = poškozené tělo A bez mezery a za ním
 * tělo B bez hlavičky; 3 = jako 2, ale poškozené tělo má značku 5Ah; 4 = jako
 * 3, ale poškozený blok je hlavička (příznak 00h, délka 64). Tělo B nesmí
 * nikdy skončit pod hlavičkou A.
 *
 * @param qdf 1 = QDF, 0 = MZQ.
 * @param variant Varianta.
 * @return 0 = OK, 1 = selhání.
 */
static int test_recover_foreign_body ( int qdf, int variant ) {
    uint32_t size, p, q;
    uint8_t *buf = test_image_begin ( &size, &p, qdf, 4 );
    /* hlavička souboru 0 (délka 100) bez těla: celý soubor, tělo se přepíše */
    q = p;
    test_emit_file ( buf, &q, qdf, 50, 4, 0, 100 );
    uint32_t tail = qdf ? QD_QDF_TAIL_SIZE : QD_MZQ_TAIL_SIZE;
    uint32_t end = p + 50 + 4 + 4 + QD_HEADER_SIZE + tail;
    memset ( buf + end, 0x00, q - end );
    uint32_t gap = 0, at;
    if ( variant == 0 ) {
        p = end;
        buf[p++] = QD_SYNC;
        gap = 50;
    } else {
        p = end + ( qdf ? QD_SYNC_AFTER : 0 );
        memset ( buf + end, QD_SYNC, p - end );
    };
    if ( variant >= 2 ) {
        uint8_t body[100];
        static const uint8_t bpre[3] = { QD_FLAG_BODY, 100, 0 };
        static const uint8_t hpre[3] = { QD_FLAG_HEADER, QD_HEADER_SIZE, 0 };
        uint32_t bad = ( variant == 4 ) ? QD_HEADER_SIZE : sizeof ( body );
        memset ( body, 0x41, sizeof ( body ) );
        at = test_emit ( buf, &p, qdf, 0, 4, ( variant == 2 ) ? QD_MARKER : 0x5A, ( variant == 4 ) ? hpre : bpre, 3, body, bad );
        buf[at + 4 + 4 + bad] ^= 0xFF;
        test_emit ( buf, &p, qdf, 50, 4, QD_MARKER, bpre, 3, body, sizeof ( body ) );
    } else {
        test_emit_file ( buf, &p, qdf, gap, 4, 1, 100 );
    };
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, qdf ? QD_FORMAT_QDF : QD_FORMAT_MZQ, buf, size ), MZDSK_QD_OK );
    free ( buf );

    st_MZDSK_QD_RECOVER rec;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_recover_scan ( &doc, &rec ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( rec.n_cand, ( variant >= 2 ) ? 0 : 1 );
    if ( rec.n_cand ) TEST_ASSERT_EQ_INT ( rec.cand[0].hdr.fname[1], '1' );
    TEST_ASSERT ( rec.n_skip >= 1, "header without a body is listed" );
    TEST_ASSERT_EQ_INT ( test_skipped ( &doc, &rec.skip[0], 1, MZDSK_QD_SKIP_NO_BODY ), 0 );
    mzdsk_qd_recover_free ( &rec );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Hlavička bez těla a hned za ní jeden bajt 16h: další soubor zůstane svůj, hlavička je v přeskočených. */
static int test_qd_recover_foreign_body_lone_sync ( void ) {
    return test_recover_foreign_body ( 0, 0 ) || test_recover_foreign_body ( 1, 0 );
}


/** @brief Hlavička bez těla a další soubor bez mezery: nalezený je jen další soubor s vlastní hlavičkou. */
static int test_qd_recover_foreign_body_no_gap ( void ) {
    return test_recover_foreign_body ( 0, 1 ) || test_recover_foreign_body ( 1, 1 );
}


/** @brief Poškozené tělo hned za hlavičkou a za ním tělo bez hlavičky stejné délky: nic se nespojí. */
static int test_qd_recover_foreign_body_damaged ( void ) {
    return test_recover_foreign_body ( 0, 2 ) || test_recover_foreign_body ( 1, 2 );
}


/** @brief Totéž, když má poškozený blok hned za hlavičkou jinou značku než 0A5h (tělo i hlavička). */
static int test_qd_recover_foreign_body_damaged_marker ( void ) {
    return test_recover_foreign_body ( 0, 3 ) || test_recover_foreign_body ( 1, 3 )
        || test_recover_foreign_body ( 0, 4 ) || test_recover_foreign_body ( 1, 4 );
}


/**
 * @brief Vytvoří čistý MZQ se třemi soubory a řadou 0FFh do konce souboru (pravidlo R-L).
 * @param doc Výstup.
 * @param pattern 0 = 0FFh hned za posledním souborem, 1 = mezi nimi zbytek vzoru 55h, 0AAh, ..., 55h a text `CRC`
 *                (tvar MZQ z atlasu).
 * @return Výsledek modelu.
 */
static en_MZDSK_QD_RES test_doc_ff_tail ( st_MZDSK_QD_DOC *doc, int pattern ) {
    en_MZDSK_QD_RES res = test_doc_tight ( doc, 0, 50, 3, g_len3 );
    if ( res != MZDSK_QD_OK ) return res;
    uint32_t p = doc->dir.layout.blocks[6].end;
    if ( pattern ) {
        for ( uint32_t i = 0; i < 41; i++ ) doc->img.data[p++] = ( i & 1 ) ? 0xAA : 0x55;
        memcpy ( doc->img.data + p, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE );
        p += QD_MZQ_TAIL_SIZE;
    };
    memset ( doc->img.data + p, 0xFF, doc->img.size - p );
    return mzdsk_qd_doc_refresh ( doc );
}


/** @brief Delete nad MZQ s řadou 0FFh do konce souboru: první, prostřední, poslední i všechny soubory. */
static int test_qd_delete_ff_tail ( void ) {
    for ( int pattern = 0; pattern < 2; pattern++ ) {
        for ( uint32_t x = 0; x < 4; x++ ) {
            st_MZDSK_QD_DOC doc, old;
            TEST_ASSERT_EQ_INT ( test_doc_ff_tail ( &doc, pattern ), MZDSK_QD_OK );
            TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "0FFh tail is clean" );
            memset ( &old, 0, sizeof ( old ) );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &old ), MZDSK_QD_OK );
            /* x 3 = všechny tři najednou */
            TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, ( x == 3 ) ? g_map3 : &x, ( x == 3 ) ? 3 : 1 ), MZDSK_QD_OK );
            TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after delete" );
            TEST_ASSERT_EQ_UINT ( doc.img.size, old.img.size );
            TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, ( x == 3 ) ? 0 : 2 );
            for ( uint32_t i = 0; i < doc.dir.n_entries; i++ ) {
                TEST_ASSERT ( test_same_entry ( &doc, i, &old, ( i < x ) ? i : i + 1 ), "other file unchanged" );
            };
            mzdsk_qd_doc_free ( &old );
            mzdsk_qd_doc_free ( &doc );
        };
    };
    return 0;
}


/** @brief Put, Rename, Set header a Format nad MZQ s řadou 0FFh: projdou a obraz zůstane čistý. */
static int test_qd_edits_ff_tail ( void ) {
    for ( int pattern = 0; pattern < 2; pattern++ ) {
        st_MZDSK_QD_DOC src, doc;
        TEST_ASSERT_EQ_INT ( test_doc_ff_tail ( &src, pattern ), MZDSK_QD_OK );
        memset ( &doc, 0, sizeof ( doc ) );
        /* Put: konec souboru projde všemi místy zbytku vzoru, textu CRC i začátkem 0FFh (režie dvou bloků je 84 B) */
        uint32_t tail = src.dir.layout.blocks[6].end;
        src.img.size = tail + 300;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &src ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &src ), "short image is clean" );
        if ( pattern ) {
            /* delší vzor, aby v něm konec nového souboru mohl skončit */
            for ( uint32_t i = 0; i < 141; i++ ) src.img.data[tail + i] = ( i & 1 ) ? 0xAA : 0x55;
            memcpy ( src.img.data + tail + 141, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &src ), MZDSK_QD_OK );
            TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &src ), "long pattern is clean" );
        };
        for ( uint32_t len = 0; len < 260; len++ ) {
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &src, &doc ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_INT ( test_put ( &doc, "NEW", len, 9 ), MZDSK_QD_OK );
            TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after put" );
            TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 4 );
        };

        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &src, &doc ), MZDSK_QD_OK );
        uint8_t name[MZDSK_QD_NAME_SIZE];
        test_name ( "RENAMED", name );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_rename ( &doc, 2, name ), MZDSK_QD_OK );
        st_QD_FILE_HEADER hdr = doc.dir.entries[0].hdr;
        hdr.fstrt = 0x4321;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &hdr ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after header edits" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_format ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean after format" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 0 );
        mzdsk_qd_doc_free ( &doc );
        mzdsk_qd_doc_free ( &src );
    };
    return 0;
}


/* ========================================================================
 * MZT a Put surových dat (mzdsk_qd_xchg.c)
 * ======================================================================== */


/** @brief Délka bufferu pro soubory MZT v testech (tři záznamy největší délky). */
#define TEST_MZT_MAX ( 3 * ( 128 + 65535 ) )


/**
 * @brief Připojí do bufferu záznam MZF: hlavička 128 B (little-endian) a tělo podle semínka.
 *
 * Komentář má nenulových prvních 38 B (ty se na QD vejdou), zbytek nulový.
 *
 * @param buf Buffer délky TEST_MZT_MAX.
 * @param p Pozice zápisu; posune se za záznam.
 * @param name Jméno v ASCII.
 * @param len Délka těla.
 * @param seed Semínko těla.
 * @param cmnt39 Hodnota 39. bajtu komentáře (první, který se na QD nevejde).
 * @return Offset záznamu.
 */
static uint32_t test_mzt_add ( uint8_t *buf, uint32_t *p, const char *name, uint32_t len, uint8_t seed, uint8_t cmnt39 ) {
    st_MZF mzf;
    if ( test_make_mzf ( &mzf, name, len, seed ) ) abort ();
    uint32_t at = *p;
    uint8_t *h = buf + at;
    memset ( h, 0, MZF_HEADER_SIZE );
    h[0] = mzf.header.ftype;
    memcpy ( h + 1, &mzf.header.fname, 17 );
    h[18] = ( uint8_t ) len;
    h[19] = ( uint8_t ) ( len >> 8 );
    h[20] = 0x34;
    h[21] = 0x12;
    h[22] = 0x78;
    h[23] = 0x56;
    memcpy ( h + 24, mzf.header.cmnt, 38 );
    h[24 + 38] = cmnt39;
    if ( len ) memcpy ( h + MZF_HEADER_SIZE, mzf.body, len );
    free ( mzf.body );
    *p = at + MZF_HEADER_SIZE + len;
    return at;
}


/**
 * @brief Připojí do bufferu hlavičku rychlosti UniCMT (2xspeed.mzf: typ 00h, jméno CMTSPEED, bez těla).
 * @param buf Buffer.
 * @param p Pozice zápisu; posune se o 128 B.
 */
static void test_mzt_speed ( uint8_t *buf, uint32_t *p ) {
    static const uint8_t pulses[8] = { 235, 0, 247, 0, 120, 0, 139, 0 };
    memset ( buf + *p, 0, MZF_HEADER_SIZE );
    memcpy ( buf + *p + 1, "CMTSPEED\r", 9 );
    buf[*p + 0x20] = 0x01;
    memcpy ( buf + *p + 0x30, pulses, sizeof ( pulses ) );
    *p += MZF_HEADER_SIZE;
}


/**
 * @brief Alokuje buffer pro MZT (TEST_MZT_MAX bajtů).
 * @return Buffer; uvolní volající free().
 */
static uint8_t* test_mzt_buf ( void ) {
    uint8_t *buf = malloc ( TEST_MZT_MAX );
    if ( !buf ) abort ();
    return buf;
}


/**
 * @brief Zjistí, zda soubor dokumentu má dané jméno a tělo podle semínka.
 * @param doc Dokument.
 * @param index Pořadí souboru.
 * @param name Jméno v UTF-8 (EU).
 * @param len Délka těla.
 * @param seed Semínko těla (test_make_mzf()).
 * @return true = odpovídá.
 */
static bool test_file_is ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *name, uint32_t len, uint8_t seed ) {
    st_QD_FILE_HEADER hdr;
    uint8_t *body = NULL;
    uint32_t blen = 0;
    if ( MZDSK_QD_OK != mzdsk_qd_get_entry ( doc, index, &hdr, &body, &blen ) ) return false;
    char text[64];
    mzdsk_qd_name_to_utf8 ( hdr.fname, false, text, sizeof ( text ) );
    bool ok = ( 0 == strcmp ( text, name ) ) && ( blen == len ) && ( hdr.fsize == len );
    for ( uint32_t i = 0; ok && ( i < len ); i++ ) ok = ( body[i] == ( uint8_t ) ( i * 7 + seed ) );
    free ( body );
    return ok;
}


/** @brief Dva MZF a mezi nimi CMTSPEED: 2 přenášené záznamy, 1 přeskočený; jiné záznamy bez těla a soubor jménem CMTSPEED (typ 01h) se přenášejí. */
static int test_qd_mzt_parse_ok ( void ) {
    uint8_t *buf = test_mzt_buf ();
    uint32_t p = 0;
    uint32_t a = test_mzt_add ( buf, &p, "ALPHA", 300, 1, 0 );
    test_mzt_speed ( buf, &p );
    uint32_t b = test_mzt_add ( buf, &p, "BETA", 65535, 2, 0 );
    st_MZDSK_QD_MZT mzt;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p, &mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( mzt.n, 2 );
    TEST_ASSERT_EQ_UINT ( mzt.skipped_speed, 1 );
    TEST_ASSERT_EQ_UINT ( mzt.offset[0], a );
    TEST_ASSERT_EQ_UINT ( mzt.offset[1], b );
    mzdsk_qd_mzt_free ( &mzt );
    TEST_ASSERT ( !mzt.offset && !mzt.n && !mzt.skipped_speed, "free clears" );
    mzdsk_qd_mzt_free ( &mzt );
    mzdsk_qd_mzt_free ( NULL );

    /* prázdný soubor, soubor CMTSPEED typu 01h bez těla, jméno CMTSPEED s tělem (i typu 00h)
       a delší jméno nejsou hlavička rychlosti */
    p = 0;
    test_mzt_add ( buf, &p, "EMPTY", 0, 1, 0 );
    uint32_t file = test_mzt_add ( buf, &p, "CMTSPEED", 0, 1, 0 );
    TEST_ASSERT_EQ_UINT ( buf[file], 0x01 );
    uint32_t body = test_mzt_add ( buf, &p, "CMTSPEED", 5, 1, 0 );
    buf[body] = 0x00;
    test_mzt_add ( buf, &p, "CMTSPEED", 5, 1, 0 );
    test_mzt_add ( buf, &p, "CMTSPEEDX", 0, 1, 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p, &mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( mzt.n, 5 );
    TEST_ASSERT_EQ_UINT ( mzt.skipped_speed, 0 );
    mzdsk_qd_mzt_free ( &mzt );
    free ( buf );
    return 0;
}


/** @brief Výplň za posledním záznamem, zkrácené tělo i hlavička, prázdná data a jen CMTSPEED: ERR_FORMAT. */
static int test_qd_mzt_parse_rejects ( void ) {
    uint8_t *buf = test_mzt_buf ();
    uint32_t p = 0;
    st_MZDSK_QD_MZT mzt;
    test_mzt_add ( buf, &p, "ALPHA", 300, 1, 0 );
    uint32_t b = test_mzt_add ( buf, &p, "BETA", 50, 2, 0 );
    memset ( buf + p, 0x1A, 128 );
    for ( uint32_t pad = 0; pad < 128; pad++ ) {
        TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p + pad, &mzt ), pad ? MZDSK_QD_ERR_FORMAT : MZDSK_QD_OK );
        TEST_ASSERT ( pad ? ( !mzt.offset && !mzt.n ) : ( mzt.n == 2 ), "result matches the padding" );
        mzdsk_qd_mzt_free ( &mzt );
    };
    /* každé zkrácení uvnitř posledního záznamu */
    for ( uint32_t size = b + 1; size < p; size++ ) {
        TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, size, &mzt ), MZDSK_QD_ERR_FORMAT );
    };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, 0, &mzt ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( NULL, 0, &mzt ), MZDSK_QD_ERR_FORMAT );

    p = 0;
    test_mzt_speed ( buf, &p );
    test_mzt_speed ( buf, &p );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p, &mzt ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT ( !mzt.offset && !mzt.n && !mzt.skipped_speed, "empty result after an error" );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( NULL, 10, &mzt ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p, NULL ), MZDSK_QD_ERR_LIB );
    free ( buf );
    return 0;
}


/** @brief Záznam s celou hlavičkou nulovou (výplň v násobku 128 B) není soubor: ERR_FORMAT; stačí jeden nenulový bajt. */
static int test_qd_mzt_parse_zero_header ( void ) {
    uint8_t *buf = test_mzt_buf ();
    st_MZDSK_QD_MZT mzt;
    memset ( buf, 0, 256 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, 128, &mzt ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, 256, &mzt ), MZDSK_QD_ERR_FORMAT );

    uint32_t p = 0;
    test_mzt_add ( buf, &p, "ALPHA", 300, 1, 0 );
    memset ( buf + p, 0, 128 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p + 128, &mzt ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT ( !mzt.offset && !mzt.n, "empty result after an error" );

    /* nulová je jen celá hlavička; poslední bajt komentáře stačí, aby to záznam byl */
    buf[p + 127] = 0x01;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( buf, p + 128, &mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( mzt.n, 2 );
    mzdsk_qd_mzt_free ( &mzt );
    free ( buf );
    return 0;
}


/** @brief Import MZT: kolize s akcí PUT nezmění nic; RENAME, REPLACE a SKIP projdou s jedinou změnou revize. */
static int test_qd_put_mzt_all_or_nothing ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        uint8_t *buf = test_mzt_buf ();
        uint32_t p = 0;
        test_mzt_add ( buf, &p, "ALPHA", 300, 1, 0 );
        test_mzt_speed ( buf, &p );
        test_mzt_add ( buf, &p, "BETA", 500, 2, 0 );
        st_MZDSK_QD_DOC base, doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &base, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &base, "BETA", 100, 9 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &base, "LAST", 70, 8 ), MZDSK_QD_OK );
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &base, &doc ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        st_MZDSK_QD_MZT_REPORT rep;

        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_EXISTS );
        TEST_ASSERT_EQ_UINT ( rep.failed_record, 1 );
        TEST_ASSERT ( !rep.added && !rep.replaced && !rep.skipped && !rep.lost_comment, "nothing done is reported" );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after a collision" );

        /* RENAME bez kolize přidá pod vlastním jménem */
        static const en_MZDSK_QD_ITEM ren[2] = { MZDSK_QD_ITEM_RENAME, MZDSK_QD_ITEM_RENAME };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, ren, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.added, 2 );
        TEST_ASSERT_EQ_UINT ( rep.replaced + rep.skipped + rep.lost_comment, 0 );
        TEST_ASSERT_EQ_UINT ( rep.failed_record, UINT32_MAX );
        TEST_ASSERT_EQ_UINT ( doc.revision, base.revision + 1 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean" );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 4 );
        TEST_ASSERT ( test_same_entry ( &doc, 0, &base, 0 ) && test_same_entry ( &doc, 1, &base, 1 ), "old files kept" );
        TEST_ASSERT ( test_file_is ( &doc, 2, "ALPHA", 300, 1 ), "ALPHA" );
        TEST_ASSERT ( test_file_is ( &doc, 3, "BETA~1", 500, 2 ), "BETA~1" );
        TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.fstrt, 0x1234 );
        TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.fexec, 0x5678 );
        TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.cmnt[37], 0x40 + 37 );

        /* REPLACE bez kolize přidá, s kolizí nahradí na místě */
        static const en_MZDSK_QD_ITEM repl[2] = { MZDSK_QD_ITEM_REPLACE, MZDSK_QD_ITEM_REPLACE };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &base, &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, repl, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.added, 1 );
        TEST_ASSERT_EQ_UINT ( rep.replaced, 1 );
        TEST_ASSERT_EQ_UINT ( doc.revision, base.revision + 1 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        TEST_ASSERT ( test_file_is ( &doc, 0, "BETA", 500, 2 ), "BETA replaced in place" );
        TEST_ASSERT ( test_same_entry ( &doc, 1, &base, 1 ), "LAST kept" );
        TEST_ASSERT ( test_file_is ( &doc, 2, "ALPHA", 300, 1 ), "ALPHA added" );

        static const en_MZDSK_QD_ITEM skip[2] = { MZDSK_QD_ITEM_PUT, MZDSK_QD_ITEM_SKIP };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &base, &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, skip, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.added, 1 );
        TEST_ASSERT_EQ_UINT ( rep.skipped, 1 );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        TEST_ASSERT ( test_same_entry ( &doc, 0, &base, 0 ), "skipped record left BETA alone" );
        TEST_ASSERT ( test_file_is ( &doc, 2, "ALPHA", 300, 1 ), "ALPHA added" );

        /* vše vynechané: beze změny i revize */
        static const en_MZDSK_QD_ITEM none[2] = { MZDSK_QD_ITEM_SKIP, MZDSK_QD_ITEM_SKIP };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &base, &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, none, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.skipped, 2 );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged when all records are skipped" );

        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
        mzdsk_qd_doc_free ( &base );
        free ( buf );
    };
    return 0;
}


/** @brief Poslední ze tří záznamů se nevejde (QDF i MZQ): NO_SPACE, dokument beze změny. */
static int test_qd_put_mzt_no_space_last ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        uint8_t *buf = test_mzt_buf ();
        uint32_t p = 0;
        test_mzt_add ( buf, &p, "ONE", 30000, 1, 0 );
        test_mzt_add ( buf, &p, "TWO", 30000, 2, 0 );
        uint32_t two = p;
        test_mzt_add ( buf, &p, "THREE", 30000, 3, 0 );
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_put ( &doc, "OLD", 100, 9 ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        st_MZDSK_QD_MZT_REPORT rep;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_NO_SPACE );
        TEST_ASSERT_EQ_UINT ( rep.failed_record, 2 );
        TEST_ASSERT_EQ_UINT ( rep.added, 0 );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after no space" );
        TEST_ASSERT ( test_file_is ( &doc, 0, "OLD", 100, 9 ), "OLD kept" );
        /* první dva se vejdou */
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, two, QD_CONV_PLAIN, NULL, NULL ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 3 );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
        free ( buf );
    };
    return 0;
}


/** @brief Dva záznamy stejného jména: REPLACE nepřepíše soubor, který zapsal nebo nahradil tentýž import. */
static int test_qd_put_mzt_same_name_inside ( void ) {
    uint8_t *buf = test_mzt_buf ();
    uint32_t p = 0;
    test_mzt_add ( buf, &p, "SAME", 300, 1, 0 );
    test_mzt_add ( buf, &p, "SAME", 400, 2, 0 );
    static const en_MZDSK_QD_ITEM repl[2] = { MZDSK_QD_ITEM_REPLACE, MZDSK_QD_ITEM_REPLACE };
    static const en_MZDSK_QD_ITEM ren[2] = { MZDSK_QD_ITEM_REPLACE, MZDSK_QD_ITEM_RENAME };
    /* 0 = jméno na disku není (první záznam ho přidá), 1 = je (první záznam ho nahradí) */
    for ( int exists = 0; exists < 2; exists++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
        if ( exists ) TEST_ASSERT_EQ_INT ( test_put ( &doc, "SAME", 50, 9 ), MZDSK_QD_OK );
        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        st_MZDSK_QD_MZT_REPORT rep;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, repl, &rep ), MZDSK_QD_ERR_EXISTS );
        TEST_ASSERT_EQ_UINT ( rep.failed_record, 1 );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged" );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, ren, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.replaced, ( uint32_t ) exists );
        TEST_ASSERT_EQ_UINT ( rep.added, 2 - ( uint32_t ) exists );
        TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 2 );
        TEST_ASSERT ( test_file_is ( &doc, 0, "SAME", 300, 1 ), "first record" );
        TEST_ASSERT ( test_file_is ( &doc, 1, "SAME~1", 400, 2 ), "second record" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    free ( buf );
    return 0;
}


/** @brief Import MZT odmítne: neplatné MZT, nečistý obraz, víc cílů Replace, prázdné jméno, chybu ověření, neznámou akci. */
static int test_qd_put_mzt_rejects ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    uint8_t *buf = test_mzt_buf ();
    uint32_t p = 0;
    st_MZDSK_QD_DOC doc;
    st_TEST_SNAP snap;
    st_MZDSK_QD_MZT_REPORT rep;

    /* dva soubory F0 na disku: Replace neví, který nahradit */
    test_mzt_add ( buf, &p, "NEW", 10, 1, 0 );
    uint32_t one = p;
    test_mzt_add ( buf, &p, "F0", 10, 2, 0 );
    TEST_ASSERT_EQ_INT ( test_doc_duplicates ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "duplicate names are clean" );
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    en_MZDSK_QD_ITEM act[2] = { MZDSK_QD_ITEM_PUT, MZDSK_QD_ITEM_REPLACE };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, act, &rep ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, 1 );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after ambiguous replace" );

    act[1] = ( en_MZDSK_QD_ITEM ) 99;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, act, &rep ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( doc.lib_err, QD_ERROR_ARG );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, 1 );

    /* neplatné MZT; nevyužitý testovací háček nepřežije do další úpravy */
    uint32_t hdr0 = doc.dir.layout.blocks[1].payload_offset;
    mzdsk_qd_test_corrupt_after_op ( hdr0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p - 1, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, UINT32_MAX );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after bad data" );
    st_MZDSK_QD_DOC other;
    memset ( &other, 0, sizeof ( other ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &other ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_put ( &other, "OTHER", 10, 1 ), MZDSK_QD_OK );
    mzdsk_qd_doc_free ( &other );

    /* ověření odhalí poškození hlavičky souboru 0, dokument zůstane */
    mzdsk_qd_test_corrupt_after_op ( hdr0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, one, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, 0 );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after a failed verification" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, one, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_OK );
    test_snap_free ( &snap );

    p = 0;
    test_mzt_add ( buf, &p, "", 10, 1, 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, 0 );
    mzdsk_qd_doc_free ( &doc );

    /* převod typu jako monitor QX; konec jména 11h se zapíše jako 0Dh jako u MZF z mzf_load() */
    p = 0;
    test_mzt_add ( buf, &p, "DATA567890123456", 10, 1, 0 );
    buf[0] = 0x05;
    buf[17] = 0x00;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_ROM_TYPES, NULL, &rep ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[0].hdr.ftype, 0x02 );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[0].hdr.fname[16], 0x0D );
    mzdsk_qd_doc_free ( &doc );

    /* nečistý obraz */
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_NOT_CLEAN );
    TEST_ASSERT_EQ_UINT ( rep.failed_record, UINT32_MAX );
    TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged image with findings" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( NULL, buf, p, QD_CONV_PLAIN, NULL, &rep ), MZDSK_QD_ERR_LIB );
    test_snap_free ( &snap );
    mzdsk_qd_doc_free ( &doc );
    free ( buf );
    return 0;
}


/**
 * @brief Připraví dočasný adresář s podadresářem "Jiří" a cestu k souboru v něm.
 * @param tmp Výstup: dočasný adresář v UTF-8 (TEST_TMP_PATH_MAX * 2).
 * @param dir Výstup: podadresář (TEST_TMP_PATH_MAX * 3).
 * @param path Výstup: cesta souboru `out.mzt` v podadresáři (TEST_TMP_PATH_MAX * 4).
 * @return 0 = OK, 1 = chyba.
 */
static int test_jiri_dir ( char *tmp, char *dir, char *path ) {
    char raw[TEST_TMP_PATH_MAX];
    if ( !test_make_tmpdir ( raw, sizeof ( raw ), "qd_mzt" ) ) return 1;
    if ( test_tmpdir_utf8 ( raw, tmp, TEST_TMP_PATH_MAX * 2 ) ) return 1;
    snprintf ( dir, TEST_TMP_PATH_MAX * 3, "%s/Jiří", tmp );
    snprintf ( path, TEST_TMP_PATH_MAX * 4, "%s/out.mzt", dir );
    return test_mkdir_utf8 ( dir ) ? 1 : 0;
}


/** @brief Zpráva počítá soubory se ztraceným komentářem (import) a s nenulovými bajty 12h a 13h (export). */
static int test_qd_mzt_loss_report ( void ) {
    uint8_t *buf = test_mzt_buf ();
    uint32_t p = 0;
    test_mzt_add ( buf, &p, "ALPHA", 30, 1, 0x00 );
    test_mzt_add ( buf, &p, "BETA", 40, 2, 0x01 );
    uint32_t at = test_mzt_add ( buf, &p, "GAMMA", 50, 3, 0x00 );
    buf[at + 127] = 0x01;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, 1 ), MZDSK_QD_OK );
    st_MZDSK_QD_MZT_REPORT rep;
    /* vynechaný záznam nic neztratil */
    static const en_MZDSK_QD_ITEM act[3] = { MZDSK_QD_ITEM_PUT, MZDSK_QD_ITEM_PUT, MZDSK_QD_ITEM_SKIP };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, act, &rep ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( rep.lost_comment, 1 );
    /* poslední bajt komentáře a ztráta při náhradě */
    static const en_MZDSK_QD_ITEM act2[3] = { MZDSK_QD_ITEM_SKIP, MZDSK_QD_ITEM_REPLACE, MZDSK_QD_ITEM_PUT };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &doc, buf, p, QD_CONV_PLAIN, act2, &rep ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( rep.lost_comment, 2 );
    free ( buf );

    char tmp[TEST_TMP_PATH_MAX * 2], dir[TEST_TMP_PATH_MAX * 3], path[TEST_TMP_PATH_MAX * 4];
    TEST_ASSERT_EQ_INT ( test_jiri_dir ( tmp, dir, path ), 0 );
    static const uint32_t all[3] = { 0, 1, 2 };
    uint32_t lost[4] = { 9, 9, 9, 9 };
    en_MZDSK_QD_RES r[6];
    r[0] = mzdsk_qd_export_mzt ( &doc, all, 3, path, &lost[0] );
    st_QD_FILE_HEADER hdr = doc.dir.entries[1].hdr;
    hdr.extra[0] = 0x80;
    r[1] = mzdsk_qd_set_header ( &doc, 1, &hdr );
    r[2] = mzdsk_qd_export_mzt ( &doc, all, 3, path, &lost[1] );
    hdr = doc.dir.entries[2].hdr;
    hdr.extra[1] = 0x01;
    r[3] = mzdsk_qd_set_header ( &doc, 2, &hdr );
    r[4] = mzdsk_qd_export_mzt ( &doc, all, 3, path, &lost[2] );
    /* nevybraný soubor se nepočítá */
    r[5] = mzdsk_qd_export_mzt ( &doc, all, 1, path, &lost[3] );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( dir, 1 );
    test_remove_utf8 ( tmp, 1 );
    mzdsk_qd_doc_free ( &doc );
    for ( int i = 0; i < 6; i++ ) TEST_ASSERT_EQ_INT ( r[i], MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( lost[0], 0 );
    TEST_ASSERT_EQ_UINT ( lost[1], 1 );
    TEST_ASSERT_EQ_UINT ( lost[2], 2 );
    TEST_ASSERT_EQ_UINT ( lost[3], 0 );
    return 0;
}


/** @brief Export dvou souborů do `<tmp>/Jiří/out.mzt` a zpět: záznamy v pořadí disku, shodné s Get. */
static int test_qd_export_mzt_roundtrip ( void ) {
    st_MZDSK_QD_DOC doc, back;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 1, 50, 3, g_len3 ), MZDSK_QD_OK );
    char tmp[TEST_TMP_PATH_MAX * 2], dir[TEST_TMP_PATH_MAX * 3], path[TEST_TMP_PATH_MAX * 4];
    TEST_ASSERT_EQ_INT ( test_jiri_dir ( tmp, dir, path ), 0 );
    /* pořadí indexů nerozhoduje */
    static const uint32_t pick[2] = { 2, 0 };
    uint32_t lost = 9;
    en_MZDSK_QD_RES res = mzdsk_qd_export_mzt ( &doc, pick, 2, path, &lost );
    uint8_t *data = NULL;
    uint32_t size = 0;
    int rrc = mzdsk_qd_fs_read_file ( path, MZDSK_QD_LOAD_MAX, &data, &size );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( dir, 1 );
    test_remove_utf8 ( tmp, 1 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( rrc, 0 );
    TEST_ASSERT_EQ_UINT ( lost, 2 );
    TEST_ASSERT_EQ_UINT ( size, 2 * MZF_HEADER_SIZE + g_len3[0] + g_len3[2] );

    st_MZDSK_QD_MZT mzt;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_mzt_parse ( data, size, &mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( mzt.n, 2 );
    for ( uint32_t i = 0; i < 2; i++ ) {
        st_MZF *mzf = NULL;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_mzf ( &doc, 2 * i, &mzf ), MZDSK_QD_OK );
        const uint8_t *r = data + mzt.offset[i];
        TEST_ASSERT_EQ_INT ( r[0], mzf->header.ftype );
        TEST_ASSERT_EQ_MEM ( r + 1, &mzf->header.fname, 17 );
        TEST_ASSERT_EQ_INT ( r[18] | ( r[19] << 8 ), mzf->header.fsize );
        TEST_ASSERT_EQ_INT ( r[20] | ( r[21] << 8 ), mzf->header.fstrt );
        TEST_ASSERT_EQ_INT ( r[22] | ( r[23] << 8 ), mzf->header.fexec );
        TEST_ASSERT_EQ_MEM ( r + 24, mzf->header.cmnt, MZF_CMNT_LENGTH );
        TEST_ASSERT_EQ_MEM ( r + MZF_HEADER_SIZE, mzf->body, mzf->body_size );
        mzf_free ( mzf );
    };
    mzdsk_qd_mzt_free ( &mzt );

    /* zpětný import na prázdný disk */
    TEST_ASSERT_EQ_INT ( test_new_doc ( &back, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_mzt ( &back, data, size, QD_CONV_PLAIN, NULL, NULL ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( back.dir.n_entries, 2 );
    TEST_ASSERT_EQ_MEM ( back.dir.entries[1].hdr.fname, doc.dir.entries[2].hdr.fname, 17 );
    TEST_ASSERT_EQ_INT ( back.dir.entries[1].hdr.ftype, doc.dir.entries[2].hdr.ftype );
    free ( data );
    mzdsk_qd_doc_free ( &back );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Export odmítne prázdný výběr, neplatný nebo opakovaný index, poškozený soubor i prázdnou cestu; soubor nevznikne. */
static int test_qd_export_mzt_rejects ( void ) {
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 1, 50, 3, g_len3 ), MZDSK_QD_OK );
    /* poškozené CRC těla souboru 1 */
    uint8_t *track = qd_image_track ( &doc.img, NULL );
    track[doc.dir.layout.blocks[doc.dir.entries[1].body_block].payload_offset] ^= 0xFF;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    char tmp[TEST_TMP_PATH_MAX * 2], dir[TEST_TMP_PATH_MAX * 3], path[TEST_TMP_PATH_MAX * 4];
    TEST_ASSERT_EQ_INT ( test_jiri_dir ( tmp, dir, path ), 0 );
    static const uint32_t dup[2] = { 0, 0 }, out[2] = { 0, 3 }, bad[2] = { 0, 1 }, good[2] = { 0, 2 };
    uint32_t lost = 9;
    en_MZDSK_QD_RES r_none = mzdsk_qd_export_mzt ( &doc, good, 0, path, &lost );
    en_MZDSK_QD_RES r_null = mzdsk_qd_export_mzt ( &doc, NULL, 2, path, NULL );
    en_MZDSK_QD_RES r_dup = mzdsk_qd_export_mzt ( &doc, dup, 2, path, NULL );
    en_MZDSK_QD_RES r_out = mzdsk_qd_export_mzt ( &doc, out, 2, path, NULL );
    en_MZDSK_QD_RES r_bad = mzdsk_qd_export_mzt ( &doc, bad, 2, path, NULL );
    en_MZDSK_QD_RES r_doc = mzdsk_qd_export_mzt ( NULL, good, 2, path, NULL );
    errno = 0;
    en_MZDSK_QD_RES r_path = mzdsk_qd_export_mzt ( &doc, good, 2, "", NULL );
    int e_path = errno;
    /* cíl je adresář */
    en_MZDSK_QD_RES r_dir = mzdsk_qd_export_mzt ( &doc, good, 2, dir, NULL );
    bool created = test_file_exists ( path );
    /* zdravé soubory obrazu s nálezy exportovat jde */
    en_MZDSK_QD_RES r_good = mzdsk_qd_export_mzt ( &doc, good, 2, path, NULL );
    bool written = test_file_exists ( path );
    test_remove_utf8 ( path, 0 );
    test_remove_utf8 ( dir, 1 );
    /* dočasný adresář jde smazat, jen když v něm nic nezůstalo */
    test_remove_utf8 ( tmp, 1 );
    bool empty = ( 0 != mzdsk_qd_fs_stat ( tmp, NULL ) );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT_EQ_INT ( r_none, MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_UINT ( lost, 0 );
    TEST_ASSERT_EQ_INT ( r_null, MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( r_dup, MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( r_out, MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( r_bad, MZDSK_QD_ERR_ENTRY_DAMAGED );
    TEST_ASSERT_EQ_INT ( r_doc, MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( r_path, MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( e_path, EINVAL );
    TEST_ASSERT_EQ_INT ( r_dir, MZDSK_QD_ERR_IO );
    TEST_ASSERT ( !created, "no file after a refused export" );
    TEST_ASSERT_EQ_INT ( r_good, MZDSK_QD_OK );
    TEST_ASSERT ( written, "healthy files exported" );
    TEST_ASSERT ( empty, "no temporary file left behind" );

    /* neplatný počet 0FFh dá výpis se 128 položkami, poslední bez těla v rozsahu počtu */
    uint32_t lens[128];
    for ( uint32_t i = 0; i < 128; i++ ) lens[i] = 1;
    TEST_ASSERT_EQ_INT ( test_doc_tight ( &doc, 1, 10, 128, lens ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_set_count ( &doc, 0xFF ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_UINT ( doc.dir.n_entries, 128 );
    static const uint32_t last = 127;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_export_mzt ( &doc, &last, 1, path, NULL ), MZDSK_QD_ERR_ENTRY_DAMAGED );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Put surových dat: hlavička podle zadání, tělo beze změny, nejvýš 65 535 B. */
static int test_qd_put_raw ( void ) {
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        uint8_t name[MZDSK_QD_NAME_SIZE];
        static const uint8_t data[3] = { 0x11, 0x22, 0x33 };
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_name ( "RAW", name ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, name, 0x22, 0xC000, 0xFFFF, data, 3 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.revision, 1 );
        st_QD_FILE_HEADER hdr;
        uint8_t *body = NULL;
        uint32_t len = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &hdr, &body, &len ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( hdr.ftype, 0x22 );
        TEST_ASSERT_EQ_MEM ( hdr.fname, name, sizeof ( name ) );
        TEST_ASSERT_EQ_INT ( hdr.fstrt, 0xC000 );
        TEST_ASSERT_EQ_INT ( hdr.fexec, 0xFFFF );
        TEST_ASSERT_EQ_INT ( hdr.fsize, 3 );
        TEST_ASSERT_EQ_INT ( hdr.extra[0] | hdr.extra[1], 0 );
        for ( uint32_t i = 0; i < sizeof ( hdr.cmnt ); i++ ) TEST_ASSERT_EQ_INT ( hdr.cmnt[i], 0 );
        TEST_ASSERT_EQ_UINT ( len, 3 );
        TEST_ASSERT_EQ_MEM ( body, data, 3 );
        free ( body );

        st_TEST_SNAP snap;
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        uint8_t *big = calloc ( 65536, 1 );
        TEST_ASSERT_NOT_NULL ( big );
        uint8_t big_name[MZDSK_QD_NAME_SIZE], bad_name[MZDSK_QD_NAME_SIZE];
        TEST_ASSERT_EQ_INT ( test_name ( "BIG", big_name ), MZDSK_QD_OK );
        memset ( bad_name, 'A', sizeof ( bad_name ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, name, 0x01, 0, 0, data, 3 ), MZDSK_QD_ERR_EXISTS );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, bad_name, 0x01, 0, 0, data, 3 ), MZDSK_QD_ERR_NAME );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, NULL, 0x01, 0, 0, data, 3 ), MZDSK_QD_ERR_NAME );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, big_name, 0x01, 0, 0, NULL, 3 ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( NULL, big_name, 0x01, 0, 0, data, 3 ), MZDSK_QD_ERR_LIB );
        /* odmítnutá úprava testovací háček spotřebuje, další úprava projde */
        mzdsk_qd_test_corrupt_after_op ( doc.dir.layout.blocks[1].payload_offset );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, big_name, 0x01, 0, 0, big, 65536 ), MZDSK_QD_ERR_LIMIT );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "unchanged after refused puts" );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, big_name, 0x00, 0, 0, big, 65535 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( doc.dir.entries[1].hdr.fsize, 65535 );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );

        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_put_raw ( &doc, big_name, 0x01, 0, 0, data, 3 ), MZDSK_QD_ERR_NOT_CLEAN );
        mzdsk_qd_doc_free ( &doc );
        free ( big );
    };
    return 0;
}


/* ========================================================================
 * Expertní zásahy do nového obrazu (mzdsk_qd_expert.c)
 * ======================================================================== */


/**
 * @brief Vytvoří dokument se 4 soubory (8 bloků za blokem počtu).
 * @param doc Výstup.
 * @param qdf 1 = QDF, 0 = MZQ.
 * @return Výsledek první neúspěšné operace, jinak MZDSK_QD_OK.
 */
static en_MZDSK_QD_RES test_doc4 ( st_MZDSK_QD_DOC *doc, int qdf ) {
    static const char *const names[4] = { "ONE", "TWO", "THREE", "FOUR" };
    en_MZDSK_QD_RES res = test_new_doc ( doc, qdf );
    for ( uint32_t i = 0; ( res == MZDSK_QD_OK ) && ( i < 4 ); i++ ) {
        res = test_put ( doc, names[i], 100 + 50 * i, ( uint8_t ) ( i + 1 ) );
    };
    return res;
}


/**
 * @brief Zjistí, zda má obraz délku a formát dokumentu a liší se od něj jen v úseku [a, b).
 * @param doc Dokument.
 * @param out Obraz.
 * @param a Začátek úseku (offset v obrazu).
 * @param b První bajt za úsekem.
 * @return true = mimo úsek shodné.
 */
static bool test_same_outside ( const st_MZDSK_QD_DOC *doc, const st_QD_IMAGE *out, uint32_t a, uint32_t b ) {
    if ( !out->data || ( out->format != doc->img.format ) || ( out->size != doc->img.size ) ) return false;
    for ( uint32_t i = 0; i < out->size; i++ ) {
        if ( ( ( i < a ) || ( i >= b ) ) && ( out->data[i] != doc->img.data[i] ) ) return false;
    };
    return true;
}


/** @brief Patch posledního bajtu, začátku a celého obrazu: výstup se liší jen v zadaných bajtech, dokument vůbec. */
static int test_qd_patch_last_byte ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        st_TEST_SNAP snap;
        st_QD_IMAGE out;
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        uint32_t last = doc.img.size - 1;
        uint8_t v = ( uint8_t ) ~doc.img.data[last];
        TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, last, &v, 1, &out ), MZDSK_QD_OK );
        TEST_ASSERT ( test_same_outside ( &doc, &out, last, last + 1 ), "only the last byte differs" );
        TEST_ASSERT_EQ_INT ( out.data[last], v );
        TEST_ASSERT ( out.data != doc.img.data, "own memory" );
        qd_image_free ( &out );

        /* offset je v souboru obrazu: u QDF 0 = první bajt hlavičky, 16 = první bajt stopy */
        static const uint8_t two[2] = { 0x12, 0x34 };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, 15, two, 2, &out ), MZDSK_QD_OK );
        TEST_ASSERT ( test_same_outside ( &doc, &out, 15, 17 ), "two bytes differ" );
        TEST_ASSERT_EQ_MEM ( out.data + 15, two, 2 );
        qd_image_free ( &out );

        uint8_t *all = malloc ( doc.img.size );
        TEST_ASSERT_NOT_NULL ( all );
        for ( uint32_t i = 0; i < doc.img.size; i++ ) all[i] = ( uint8_t ) ~doc.img.data[i];
        TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, 0, all, doc.img.size, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( out.size, doc.img.size );
        TEST_ASSERT_EQ_MEM ( out.data, all, doc.img.size );
        qd_image_free ( &out );
        free ( all );

        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "document unchanged" );
        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief Patch mimo obraz (i s přetečením součtu), nulové délky a NULL argumenty: chyba a vynulovaný výstup. */
static int test_qd_patch_out_of_range ( void ) {
    static const uint8_t two[2] = { 1, 2 };
    st_MZDSK_QD_DOC doc, empty;
    TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, 1 ), MZDSK_QD_OK );
    uint32_t size = doc.img.size;
    const struct { uint32_t off, n; } bad[] = {
        { 0, 0 }, { size, 0 }, { size, 1 }, { size - 1, 2 }, { size + 1, 1 },
        { UINT32_MAX, 1 }, { UINT32_MAX, 2 }, { UINT32_MAX - 1, 2 }, { 0, size + 1 }, { 1, UINT32_MAX }, { 2, UINT32_MAX - 1 },
    };
    st_QD_IMAGE out;
    for ( uint32_t i = 0; i < sizeof ( bad ) / sizeof ( bad[0] ); i++ ) {
        memset ( &out, 0xFF, sizeof ( out ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, bad[i].off, two, bad[i].n, &out ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT ( !out.data && !out.size, "empty output" );
    };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, 0, NULL, 1, &out ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( NULL, 0, two, 1, &out ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &doc, 0, two, 1, NULL ), MZDSK_QD_ERR_LIB );
    memset ( &empty, 0, sizeof ( empty ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_patch ( &empty, 0, two, 1, &out ), MZDSK_QD_ERR_INDEX );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief fix_crc: poškozené CRC těla vrátí zdravý obraz; po změně dat těla změní jen 2 B; blok se správným CRC beze změny. */
static int test_qd_fix_crc_restores ( void ) {
    st_MZDSK_QD_DOC doc;
    st_TEST_SNAP good, snap;
    st_QD_IMAGE out;
    uint16_t stored = 0, computed = 0;
    TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( test_snap_take ( &good, &doc ), 0 );

    /* blok se správným CRC */
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 2, &out, &stored, &computed ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( stored, computed );
    TEST_ASSERT ( test_same_outside ( &doc, &out, 0, 0 ), "identical copy" );
    qd_image_free ( &out );

    /* uložené CRC těla (2) i bloku počtu (0) */
    static const uint32_t blocks[2] = { 2, 0 };
    for ( int i = 0; i < 2; i++ ) {
        uint8_t *tail = qd_image_track ( &doc.img, NULL ) + doc.dir.layout.blocks[blocks[i]].tail_offset;
        uint16_t right = ( uint16_t ) ( tail[0] | ( tail[1] << 8 ) );
        tail[0] ^= 0x01;
        tail[1] ^= 0x80;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( doc.dir.layout.blocks[blocks[i]].tail, QD_TAIL_CRC_BAD );
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, blocks[i], &out, &stored, &computed ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( stored, right ^ 0x8001 );
        TEST_ASSERT_EQ_INT ( computed, right );
        TEST_ASSERT_EQ_UINT ( out.size, good.size );
        TEST_ASSERT_EQ_MEM ( out.data, good.data, good.size );
        qd_image_free ( &out );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, blocks[i], &out, NULL, NULL ), MZDSK_QD_OK );
        qd_image_free ( &out );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "document unchanged" );
        test_snap_free ( &snap );
        memcpy ( doc.img.data, good.data, good.size );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    };

    /* změněná data těla: data zůstanou, CRC se přepočítá a konec sedí */
    qd_image_track ( &doc.img, NULL )[doc.dir.layout.blocks[2].payload_offset] ^= 0xFF;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 2, &out, &stored, &computed ), MZDSK_QD_OK );
    TEST_ASSERT ( stored != computed, "CRC differs" );
    uint32_t at = QD_QDF_HEADER_SIZE + doc.dir.layout.blocks[2].tail_offset;
    TEST_ASSERT ( test_same_outside ( &doc, &out, at, at + 2 ), "only the CRC differs" );
    st_MZDSK_QD_DOC fixed;
    memset ( &fixed, 0, sizeof ( fixed ) );
    TEST_ASSERT_EQ_INT ( test_doc_from_image ( &fixed, &out ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &fixed ), "clean after the fix" );
    mzdsk_qd_doc_free ( &fixed );

    test_snap_free ( &good );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief fix_crc: blok mimo rozbor, blok useknutý koncem stopy, obraz bez bloků a NULL argumenty. */
static int test_qd_fix_crc_rejects ( void ) {
    st_MZDSK_QD_DOC doc, cut;
    st_QD_IMAGE out;
    uint16_t stored = 1, computed = 1;
    TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, 1 ), MZDSK_QD_OK );
    uint32_t n = doc.dir.layout.n_blocks;
    memset ( &out, 0xFF, sizeof ( out ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, n, &out, &stored, &computed ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT ( !out.data && !out.size && !stored && !computed, "empty output" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, UINT32_MAX, &out, NULL, NULL ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( NULL, 0, &out, NULL, NULL ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 0, NULL, NULL, NULL ), MZDSK_QD_ERR_LIB );

    /* konec obrazu po prvním bajtu CRC těla 4. souboru: na CRC není místo */
    memset ( &cut, 0, sizeof ( cut ) );
    uint32_t size = QD_QDF_HEADER_SIZE + doc.dir.layout.blocks[8].tail_offset + 1;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &cut, QD_FORMAT_QDF, doc.img.data, size ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( cut.dir.layout.blocks[8].tail, QD_TAIL_MISSING );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &cut, 8, &out, NULL, NULL ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &cut, 7, &out, NULL, NULL ), MZDSK_QD_OK );
    qd_image_free ( &out );
    mzdsk_qd_doc_free ( &cut );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 0, &out, NULL, NULL ), MZDSK_QD_ERR_INDEX );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief fix_crc nad MZQ: ERR_UNSUPPORTED i pro platný blok, výstup prázdný. */
static int test_qd_fix_crc_mzq_unsupported ( void ) {
    st_MZDSK_QD_DOC doc;
    st_QD_IMAGE out;
    TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, 0 ), MZDSK_QD_OK );
    memset ( &out, 0xFF, sizeof ( out ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 2, &out, NULL, NULL ), MZDSK_QD_ERR_UNSUPPORTED );
    TEST_ASSERT ( !out.data && !out.size, "empty output" );
    TEST_ASSERT_EQ_STR ( mzdsk_qd_res_string ( MZDSK_QD_ERR_UNSUPPORTED ), "Not available for this image format" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief set_count 8 -> 4 a zpět: mění se jen blok počtu (MZQ 1 B, QDF i CRC), výsledek 2 soubory a 4 bloky za počtem. */
static int test_qd_set_count_down ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, down;
        st_TEST_SNAP snap;
        st_QD_IMAGE out;
        st_MZDSK_QD_COUNT_FIX rep;
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_snap_take ( &snap, &doc ), 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 4, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( rep.old_count, 8 );
        TEST_ASSERT_EQ_INT ( rep.new_count, 4 );
        TEST_ASSERT_EQ_UINT ( rep.added_from, 0 );
        TEST_ASSERT_EQ_UINT ( rep.added_to, 0 );
        TEST_ASSERT_EQ_UINT ( rep.removed_from, 5 );
        TEST_ASSERT_EQ_UINT ( rep.removed_to, 8 );
        uint32_t at = ( f ? QD_QDF_HEADER_SIZE : 0 ) + doc.dir.layout.blocks[0].payload_offset;
        TEST_ASSERT ( test_same_outside ( &doc, &out, at, at + ( f ? 3 : 1 ) ), "only the count block differs" );
        TEST_ASSERT ( test_snap_same ( &snap, &doc ), "document unchanged" );

        memset ( &down, 0, sizeof ( down ) );
        TEST_ASSERT_EQ_INT ( test_doc_from_image ( &down, &out ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( down.dir.n_entries, 2 );
        TEST_ASSERT_EQ_UINT ( down.findings.n[MZDSK_QD_F_PROTECTED], 4 );
        TEST_ASSERT_EQ_INT ( down.dir.layout.blocks[0].tail, f ? QD_TAIL_CRC_OK : QD_TAIL_TEXT );
        for ( uint32_t i = 5; i <= 8; i++ ) {
            TEST_ASSERT_EQ_INT ( down.dir.layout.blocks[i].kind, ( i & 1 ) ? QD_BLOCK_HEADER : QD_BLOCK_BODY );
        };

        /* zpět na 8: obraz bajtově stejný jako původní */
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &down, 8, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.added_from, 5 );
        TEST_ASSERT_EQ_UINT ( rep.added_to, 8 );
        TEST_ASSERT_EQ_UINT ( rep.removed_from, 0 );
        TEST_ASSERT_EQ_UINT ( rep.removed_to, 0 );
        TEST_ASSERT_EQ_MEM ( out.data, snap.data, snap.size );
        qd_image_free ( &out );

        /* nula a stejná hodnota, zpráva nepovinná */
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 0, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.removed_from, 1 );
        TEST_ASSERT_EQ_UINT ( rep.removed_to, 8 );
        qd_image_free ( &out );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 8, &out, NULL ), MZDSK_QD_OK );
        TEST_ASSERT ( test_same_outside ( &doc, &out, 0, 0 ), "identical copy" );
        qd_image_free ( &out );

        test_snap_free ( &snap );
        mzdsk_qd_doc_free ( &down );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief set_count: lichý počet, víc než bloků za počtem a NULL argumenty; výstup i zpráva prázdné. */
static int test_qd_set_count_odd_or_too_high ( void ) {
    static const uint8_t bad[] = { 1, 3, 7, 9, 10, 0xFE, 0xFF };
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        st_QD_IMAGE out;
        st_MZDSK_QD_COUNT_FIX rep, zero;
        memset ( &zero, 0, sizeof ( zero ) );
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.dir.layout.n_blocks, 9 );
        for ( uint32_t i = 0; i < sizeof ( bad ); i++ ) {
            memset ( &out, 0xFF, sizeof ( out ) );
            memset ( &rep, 0xFF, sizeof ( rep ) );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, bad[i], &out, &rep ), MZDSK_QD_ERR_INDEX );
            TEST_ASSERT ( !out.data && !out.size, "empty output" );
            TEST_ASSERT_EQ_INT ( rep.old_count | rep.new_count, 0 );
            TEST_ASSERT_EQ_UINT ( rep.added_from | rep.added_to | rep.removed_from | rep.removed_to, 0 );
        };
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( NULL, 2, &out, &rep ), MZDSK_QD_ERR_LIB );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 2, NULL, &rep ), MZDSK_QD_ERR_LIB );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/** @brief set_count nad poškozeným počtem: 0FFh s vadným koncem, vadný text konce MZQ, chybějící a useknutý blok počtu. */
static int test_qd_set_count_damaged ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc, res;
        st_TEST_SNAP good;
        st_QD_IMAGE out;
        st_MZDSK_QD_COUNT_FIX rep;
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( test_snap_take ( &good, &doc ), 0 );

        /* hodnota 0FFh bez opravy konce: v QDF tím nesedí i CRC, set_count opraví obojí */
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        const uint32_t value = doc.dir.layout.blocks[0].payload_offset;
        track[value] = 0xFF;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( doc.dir.layout.blocks[0].tail, f ? QD_TAIL_CRC_BAD : QD_TAIL_TEXT );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 8, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_MEM ( out.data, good.data, good.size );
        qd_image_free ( &out );
        /* bloky 9 až 255 na stopě nejsou, z rozsahu počtu tedy nic nevypadlo */
        TEST_ASSERT_EQ_INT ( rep.old_count, 0xFF );
        TEST_ASSERT_EQ_UINT ( rep.removed_from, 0 );
        TEST_ASSERT_EQ_UINT ( rep.removed_to, 0 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 4, &out, &rep ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( rep.removed_from, 5 );
        TEST_ASSERT_EQ_UINT ( rep.removed_to, 8 );
        qd_image_free ( &out );

        if ( !f ) {
            /* vadný text konce MZQ zůstane, mění se jen hodnota */
            track[value + 1] = 'X';
            TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 8, &out, NULL ), MZDSK_QD_OK );
            TEST_ASSERT ( test_same_outside ( &doc, &out, value, value + 1 ), "only the value differs" );
            memset ( &res, 0, sizeof ( res ) );
            TEST_ASSERT_EQ_INT ( test_doc_from_image ( &res, &out ), MZDSK_QD_OK );
            TEST_ASSERT_EQ_INT ( res.dir.layout.blocks[0].tail, QD_TAIL_TEXT_BAD );
            mzdsk_qd_doc_free ( &res );
        };

        /* stopa končí hodnotou počtu: na konec bloku není místo */
        uint32_t base = f ? QD_QDF_HEADER_SIZE : 0;
        memset ( &res, 0, sizeof ( res ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &res, doc.img.format, good.data, base + value + 1 ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( res.dir.layout.blocks[0].tail, QD_TAIL_MISSING );
        memset ( &out, 0xFF, sizeof ( out ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &res, 0, &out, &rep ), MZDSK_QD_ERR_NO_BLOCKS );
        TEST_ASSERT ( !out.data && !out.size, "empty output" );
        mzdsk_qd_doc_free ( &res );

        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &res, f ? QD_FORMAT_QDF : QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &res, 0, &out, &rep ), MZDSK_QD_ERR_NO_BLOCKS );
        mzdsk_qd_doc_free ( &res );
        test_snap_free ( &good );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Vynuluje na stopě dokumentu blok od synchronizace po konec bajtů 16h za ním (výpis se nemění).
 * @param doc Dokument.
 * @param b Blok (kopie z rozboru).
 */
static void test_wipe_block ( st_MZDSK_QD_DOC *doc, const st_QD_BLOCK *b ) {
    memset ( qd_image_track ( &doc->img, NULL ) + b->sync_offset, 0x00, b->end + b->post_sync - b->sync_offset );
}


/**
 * @brief Ověří, že první blok dokumentu není blokem počtu: set_count ERR_NO_BLOCKS, u QDF fix_crc 0 ERR_INDEX.
 * @param doc Dokument (výpis se nejdřív obnoví).
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int test_count_refused ( st_MZDSK_QD_DOC *doc ) {
    st_QD_IMAGE out;
    st_MZDSK_QD_COUNT_FIX rep;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc->dir.layout.has_count, 1 );
    memset ( &out, 0xFF, sizeof ( out ) );
    memset ( &rep, 0xFF, sizeof ( rep ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( doc, 6, &out, &rep ), MZDSK_QD_ERR_NO_BLOCKS );
    TEST_ASSERT ( !out.data && !out.size && !rep.new_count, "empty output" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( doc, 0, &out, NULL ), MZDSK_QD_ERR_NO_BLOCKS );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( doc, 0, &out, NULL, NULL ),
                         ( doc->img.format == QD_FORMAT_QDF ) ? MZDSK_QD_ERR_INDEX : MZDSK_QD_ERR_UNSUPPORTED );
    TEST_ASSERT ( !out.data && !out.size, "empty output" );
    return 0;
}


/**
 * @brief Ztracený blok počtu: první blok stopy je hlavička, tělo (i s vadným koncem) nebo vzor, ne počet.
 */
static int test_qd_set_count_lost_count ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        const st_QD_BLOCK count = doc.dir.layout.blocks[0], hdr = doc.dir.layout.blocks[1], body = doc.dir.layout.blocks[2];

        /* první je zdravá hlavička, pak hlavička s vadným koncem */
        test_wipe_block ( &doc, &count );
        TEST_ASSERT_EQ_INT ( test_count_refused ( &doc ), 0 );
        track[hdr.tail_offset] ^= 0x01;
        TEST_ASSERT_EQ_INT ( test_count_refused ( &doc ), 0 );

        /* první je zdravé tělo, pak tělo s vadným koncem */
        test_wipe_block ( &doc, &hdr );
        TEST_ASSERT_EQ_INT ( test_count_refused ( &doc ), 0 );
        track[body.tail_offset] ^= 0x01;
        TEST_ASSERT_EQ_INT ( test_count_refused ( &doc ), 0 );
        mzdsk_qd_doc_free ( &doc );

        /* naformátovaný disk: první je blok vzoru */
        TEST_ASSERT_EQ_INT ( test_new_doc ( &doc, f ), MZDSK_QD_OK );
        const st_QD_BLOCK fcount = doc.dir.layout.blocks[0];
        test_wipe_block ( &doc, &fcount );
        TEST_ASSERT_EQ_INT ( test_count_refused ( &doc ), 0 );
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


/**
 * @brief Skutečný blok počtu s vadným koncem projde pro každou hodnotu počtu a různou mezeru za ním.
 *
 * Mezera jsou nuly, 16h, zbytek vzoru nebo cizí bajty. Vynechaná je jen
 * hodnota 05h s cizími bajty v mezeře, kterou od těla s vadným koncem
 * odlišit nejde vždy (Doxygen mzdsk_qd_set_count()).
 */
static int test_qd_set_count_bad_tail_any_gap ( void ) {
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT_EQ_INT ( test_doc4 ( &doc, f ), MZDSK_QD_OK );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        const st_QD_BLOCK c = doc.dir.layout.blocks[0];
        const uint32_t gap_end = doc.dir.layout.blocks[1].sync_offset;
        for ( int fill = 0; fill < 4; fill++ ) {
            for ( uint32_t k = c.end; k < gap_end; k++ ) {
                static const uint8_t even[4] = { 0x00, QD_SYNC, 0x55, 0x42 }, odd[4] = { 0x00, QD_SYNC, 0xAA, 0x99 };
                track[k] = ( ( k - c.end ) & 1 ) ? odd[fill] : even[fill];
            };
            for ( uint32_t v = 0; v < 256 * 3; v++ ) {
                uint8_t value = ( uint8_t ) v;
                if ( ( fill == 3 ) && ( value == QD_FLAG_BODY ) ) continue;
                track[c.payload_offset] = value;
                if ( f ) {
                    const uint8_t two[2] = { c.marker, value };
                    uint16_t crc = ( v < 256 ) ? qd_crc16 ( two, 2 ) ^ 0x0101 : ( v < 512 ) ? 0x0000 : 0xFFFF;
                    track[c.tail_offset] = ( uint8_t ) crc;
                    track[c.tail_offset + 1] = ( uint8_t ) ( crc >> 8 );
                } else {
                    memcpy ( track + c.tail_offset, ( v < 256 ) ? "XRC" : ( v < 512 ) ? "\0\0C" : "\x05\0C", 3 );
                };
                TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
                uint8_t want = ( uint8_t ) ( ( doc.dir.layout.n_blocks > 4 ) ? 4 : 0 );
                st_QD_IMAGE out;
                TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, want, &out, NULL ), MZDSK_QD_OK );
                TEST_ASSERT_EQ_INT ( qd_image_track ( &out, NULL )[c.payload_offset], want );
                qd_image_free ( &out );
                if ( f ) {
                    TEST_ASSERT_EQ_INT ( mzdsk_qd_fix_crc ( &doc, 0, &out, NULL, NULL ), MZDSK_QD_OK );
                    qd_image_free ( &out );
                };
            };
        };
        mzdsk_qd_doc_free ( &doc );
    };
    return 0;
}


int main ( void ) {
    TEST_INIT ();

    RUN_TEST ( test_qd_probe_qdf_signature );
    RUN_TEST ( test_qd_probe_dsk_renamed );
    RUN_TEST ( test_qd_probe_mzq_evidence );
    RUN_TEST ( test_qd_probe_zero_mzq );
    RUN_TEST ( test_qd_probe_random_mzq );
    RUN_TEST ( test_qd_probe_empty );

    RUN_TEST ( test_qd_clean_formatted );
    RUN_TEST ( test_qd_clean_after_put );
    RUN_TEST ( test_qd_clean_put_to_pattern_end );
    RUN_TEST ( test_qd_not_clean_blank );
    RUN_TEST ( test_qd_not_clean_protected );
    RUN_TEST ( test_qd_not_clean_extra_bad_tail );
    RUN_TEST ( test_qd_not_clean_unknown_data );
    RUN_TEST ( test_qd_pattern_rule );
    RUN_TEST ( test_qd_pattern_tail_known );
    RUN_TEST ( test_qd_pattern_tail_wrong_byte );
    RUN_TEST ( test_qd_pattern_tail_not_adjacent );
    RUN_TEST ( test_qd_clean_put_partial_tail );
    RUN_TEST ( test_qd_partial_tail_rule );
    RUN_TEST ( test_qd_unknown_mask_bytes );
    RUN_TEST ( test_qd_count_remnant_rule );
    RUN_TEST ( test_qd_lone_pattern_byte_rule );
    RUN_TEST ( test_qd_mzq_ff_tail_rule );
    RUN_TEST ( test_qd_rom_count_rewrite_clean );
    RUN_TEST ( test_qd_pattern_crc_constant );
    RUN_TEST ( test_qd_not_clean_qdf_size );

    RUN_TEST ( test_qd_doc_lifecycle );
    RUN_TEST ( test_qd_strings );
    RUN_TEST ( test_qd_load_limit );
    RUN_TEST ( test_qd_load_utf8_path );

    RUN_TEST ( test_qd_put_get_roundtrip );
    RUN_TEST ( test_qd_put_twice_stays_clean );
    RUN_TEST ( test_qd_put_mzq_limit );
    RUN_TEST ( test_qd_put_exists );
    RUN_TEST ( test_qd_put_not_clean_refused );
    RUN_TEST ( test_qd_put_entry_keeps_extra );
    RUN_TEST ( test_qd_rename_only_name );
    RUN_TEST ( test_qd_set_header_fsize_refused );
    RUN_TEST ( test_qd_delete_middle_and_multi );
    RUN_TEST ( test_qd_format_any_image );
    RUN_TEST ( test_qd_create_variants );
    RUN_TEST ( test_qd_name_from_utf8_rejects );
    RUN_TEST ( test_qd_name_auto_rename );
    RUN_TEST ( test_qd_verify_catches_change );
    RUN_TEST ( test_qd_verify_catches_change_qdf );
    RUN_TEST ( test_qd_verify_hook_consumed_by_early_exit );
    RUN_TEST ( test_qd_put_empty_name_refused );
    RUN_TEST ( test_qd_format_oversize_mzq );
    RUN_TEST ( test_qd_format_qdf_nonstd_header );
    RUN_TEST ( test_qd_format_standard_unchanged );
    RUN_TEST ( test_qd_get_damaged_entry );

    RUN_TEST ( test_qd_convert_clean_no_accept );
    RUN_TEST ( test_qd_convert_lossy_needs_accept );
    RUN_TEST ( test_qd_convert_no_blocks );
    RUN_TEST ( test_qd_save_new_and_existing );
    RUN_TEST ( test_qd_save_fault_reports_rescue );
    RUN_TEST ( test_qd_save_utf8_path );
    RUN_TEST ( test_qd_get_to_file_keeps_foreign_tmp );
    RUN_TEST ( test_qd_fs_helpers );

    RUN_TEST ( test_qd_doc_clone );
    RUN_TEST ( test_qd_reorder_swap );
    RUN_TEST ( test_qd_reorder_tail_only );
    RUN_TEST ( test_qd_reorder_identity_no_revision );
    RUN_TEST ( test_qd_reorder_duplicate_names );
    RUN_TEST ( test_qd_reorder_rejects );
    RUN_TEST ( test_qd_reorder_no_space_qdf );
    RUN_TEST ( test_qd_replace_same_length_in_place );
    RUN_TEST ( test_qd_replace_bigger );
    RUN_TEST ( test_qd_replace_smaller );
    RUN_TEST ( test_qd_replace_no_space_keeps_doc );
    RUN_TEST ( test_qd_rebuild_verify_catches_change );
    RUN_TEST ( test_qd_compact_clean );
    RUN_TEST ( test_qd_compact_check_states );
    RUN_TEST ( test_qd_compact_to_protected );
    RUN_TEST ( test_qd_compact_reports_skipped_block );
    RUN_TEST ( test_qd_block_without_gap_ops );
    RUN_TEST ( test_qd_protected_without_gap );
    RUN_TEST ( test_qd_blocks_hidden_before_042 );
    RUN_TEST ( test_qd_delete_without_gaps_grows );

    RUN_TEST ( test_qd_rewrite_tail_ff_tail );

    RUN_TEST ( test_qd_recover_count_value );
    RUN_TEST ( test_qd_recover_count_bad_tail );
    RUN_TEST ( test_qd_recover_count_no_sync );
    RUN_TEST ( test_qd_recover_count_missing );
    RUN_TEST ( test_qd_recover_bad_length );
    RUN_TEST ( test_qd_recover_body_length );
    RUN_TEST ( test_qd_recover_duplicates );
    RUN_TEST ( test_qd_recover_skipped_list );
    RUN_TEST ( test_qd_recover_skip_reasons );
    RUN_TEST ( test_qd_recover_lost_names );
    RUN_TEST ( test_qd_recover_loss_summary );
    RUN_TEST ( test_qd_recover_loss_count_block );
    RUN_TEST ( test_qd_recover_missing_files );
    RUN_TEST ( test_qd_recover_header_in_lost_data );
    RUN_TEST ( test_qd_new_image_verify );
    RUN_TEST ( test_qd_recover_skip_strings );
    RUN_TEST ( test_qd_recover_nothing_refused );
    RUN_TEST ( test_qd_recover_build_rejects );
    RUN_TEST ( test_qd_recover_stub_between );
    RUN_TEST ( test_qd_recover_bounds );
    RUN_TEST ( test_qd_recover_large_sync_run );

    RUN_TEST ( test_qd_fs_same_target );

    RUN_TEST ( test_qd_recover_foreign_body_lone_sync );
    RUN_TEST ( test_qd_recover_foreign_body_no_gap );
    RUN_TEST ( test_qd_recover_foreign_body_damaged );
    RUN_TEST ( test_qd_recover_foreign_body_damaged_marker );

    RUN_TEST ( test_qd_delete_ff_tail );
    RUN_TEST ( test_qd_edits_ff_tail );

    RUN_TEST ( test_qd_mzt_parse_ok );
    RUN_TEST ( test_qd_mzt_parse_rejects );
    RUN_TEST ( test_qd_mzt_parse_zero_header );
    RUN_TEST ( test_qd_put_mzt_all_or_nothing );
    RUN_TEST ( test_qd_put_mzt_no_space_last );
    RUN_TEST ( test_qd_put_mzt_same_name_inside );
    RUN_TEST ( test_qd_put_mzt_rejects );
    RUN_TEST ( test_qd_mzt_loss_report );
    RUN_TEST ( test_qd_export_mzt_roundtrip );
    RUN_TEST ( test_qd_export_mzt_rejects );
    RUN_TEST ( test_qd_put_raw );

    RUN_TEST ( test_qd_patch_last_byte );
    RUN_TEST ( test_qd_patch_out_of_range );
    RUN_TEST ( test_qd_fix_crc_restores );
    RUN_TEST ( test_qd_fix_crc_rejects );
    RUN_TEST ( test_qd_fix_crc_mzq_unsupported );
    RUN_TEST ( test_qd_set_count_down );
    RUN_TEST ( test_qd_set_count_odd_or_too_high );
    RUN_TEST ( test_qd_set_count_damaged );
    RUN_TEST ( test_qd_set_count_lost_count );
    RUN_TEST ( test_qd_set_count_bad_tail_any_gap );

    TEST_SUMMARY ();
}
