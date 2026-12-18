/**
 * @file   mzdsk_qd_recover.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: Recover se záchranným rozborem stopy.
 *
 * Popis rozhraní je v mzdsk_qd.h. Běžný rozbor qd_layout_scan() bere první
 * blok vždy jako blok s počtem a bloky přeskakuje podle jejich délky, takže
 * při chybějícím bloku s počtem ztratí první soubor a po vadné délce
 * všechno, co délka překryje. Záchranný rozbor (rozhodnutí RB4
 * v `devdocs/quick-disk/plan-etapa-b.md`) proto zkouší hlavičku souboru za
 * každou synchronizací a po neúspěchu pokračuje hned za značkou.
 *
 * Složitost: řada 16h se prochází jednou a za hlavičkou se přeskakují jen
 * synchronizace bez bloku, mezi kterými jiná hlavička být nemůže. CRC těla
 * se počítá, až když jeho délka souhlasí s hlavičkou; ve vymyšleném obrazu
 * proto stojí jedna hlavička nejvýš jeden výpočet nad 64 KB. Čitelné hlavičky
 * bez těla (ztracené soubory) se sbírají při témže průchodu a s nalezenými
 * soubory se porovnávají půlením seřazeného seznamu, mezi sebou po seřazení.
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

#include "mzdsk_qd.h"
#include "mzdsk_qd_internal.h"
#include "../qd/qd_mzq.h"


/** @brief Bajty bloku před daty: značka, příznak a délka. */
#define MZDSK_QD_BLOCK_PREFIX 4u

/** @brief Kolik nul za synchronizací znamená synchronizaci bez bloku (stejně jako QD_SYNC_STUB_ZEROS v qd.c). */
#define MZDSK_QD_STUB_ZEROS 6u


/**
 * @brief Stopa, kterou záchranný rozbor prochází.
 *
 * `t` ukazuje do obrazu dokumentu a platí do jeho změny.
 */
typedef struct st_MZDSK_QD_TRACK {
    const uint8_t *t;       /**< bajty stopy */
    uint32_t size;          /**< délka stopy */
    en_QD_FORMAT format;    /**< formát (určuje konec bloku) */
    uint32_t tail;          /**< délka konce bloku: 2 B CRC (QDF) nebo 3 B textu (MZQ) */
} st_MZDSK_QD_TRACK;


/** @brief Čitelná hlavička, ke které se tělo nenašlo (offsety ve stopě). */
typedef struct st_MZDSK_QD_LOOSE {
    uint32_t sync;          /**< první bajt synchronizace */
    uint32_t marker;        /**< značka bloku hlavičky */
    bool nested;            /**< leží v datech, která délkou patří dřívější hlavičce ze seznamu */
    bool repeated;          /**< bajtově stejná hlavička leží na stopě už dřív a mezi ztracené se počítá (mzdsk_qd_mark_repeated()) */
} st_MZDSK_QD_LOOSE;


/** @brief Odkaz na hlavičku pro hledání shody (mzdsk_qd_find_same(), mzdsk_qd_mark_repeated()). */
typedef struct st_MZDSK_QD_HDR_REF {
    const uint8_t *raw;     /**< 64 B hlavičky ve stopě */
    uint32_t index;         /**< index v `cand` (nalezený soubor), nebo v `loose` (hlavička bez těla) */
} st_MZDSK_QD_HDR_REF;


/**
 * @brief Pracovní stav sestavení seznamu přeskočených bloků.
 *
 * Vlastnictví: `loose` a `same` vlastní mzdsk_qd_recover_scan(), ostatní
 * ukazatele jsou vypůjčené.
 *
 * Invariant: `loose` je seřazené podle `marker` a žádná značka neleží
 * v nalezeném souboru; `same` je seřazené podle bajtů hlavičky a `index`.
 */
typedef struct st_MZDSK_QD_SKIP_CTX {
    const st_MZDSK_QD_TRACK *tr;    /**< stopa */
    const st_QD_LAYOUT *lay;        /**< běžný rozbor */
    uint32_t base;                  /**< offset stopy v souboru obrazu */
    st_MZDSK_QD_RECOVER *rec;       /**< výsledek, do kterého se přidávají řádky */
    uint32_t alloc;                 /**< velikost pole `rec->skip` */
    st_MZDSK_QD_LOOSE *loose;       /**< čitelné hlavičky bez těla */
    uint32_t n_loose;               /**< jejich počet */
    uint32_t alloc_loose;           /**< velikost pole `loose` */
    st_MZDSK_QD_HDR_REF *same;      /**< hlavičky nalezených souborů; NULL = žádná shoda možná není */
    uint32_t last_header;           /**< značka hlavičky na posledním řádku, UINT32_MAX = na něm čitelná hlavička není */
} st_MZDSK_QD_SKIP_CTX;


/**
 * @brief Připraví stopu dokumentu.
 * @param doc Dokument s daty.
 * @param tr Výstup; u obrazu bez stopy (QDF kratší než hlavička) má délku 0.
 */
static void mzdsk_qd_track_open ( const st_MZDSK_QD_DOC *doc, st_MZDSK_QD_TRACK *tr ) {
    uint32_t size = 0;
    const uint8_t *t = qd_image_track ( &doc->img, &size );
    tr->t = t;
    tr->size = t ? size : 0;
    tr->format = doc->img.format;
    tr->tail = ( tr->format == QD_FORMAT_QDF ) ? QD_QDF_TAIL_SIZE : QD_MZQ_TAIL_SIZE;
}


/**
 * @brief Najde od pozice `p` synchronizaci (aspoň dva bajty 16h) a za ní značku.
 * @param tr Stopa.
 * @param p Začátek hledání.
 * @return Offset značky (první bajt za řadou 16h), nebo délka stopy, když další značka není.
 */
static uint32_t mzdsk_qd_next_marker ( const st_MZDSK_QD_TRACK *tr, uint32_t p ) {
    while ( ( p < tr->size ) && ( tr->size - p >= 2 ) ) {
        if ( ( tr->t[p] != QD_SYNC ) || ( tr->t[p + 1] != QD_SYNC ) ) {
            p++;
            continue;
        };
        p += 2;
        while ( ( p < tr->size ) && ( tr->t[p] == QD_SYNC ) ) p++;
        return p;
    };
    return tr->size;
}


/**
 * @brief Zjistí, zda za místem značky leží daný příznak a délka bloku.
 *
 * Hodnota značky, data ani konec bloku se nekontrolují.
 *
 * @param tr Stopa.
 * @param m Offset značky (i mimo stopu).
 * @param flag Očekávaný příznak.
 * @param len Očekávaná délka dat (nejvýš 65 535).
 * @return true = značka, příznak i délka jsou ve stopě celé a příznak s délkou sedí.
 */
static bool mzdsk_qd_prefix_at ( const st_MZDSK_QD_TRACK *tr, uint32_t m, uint8_t flag, uint32_t len ) {
    if ( ( m >= tr->size ) || ( tr->size - m < MZDSK_QD_BLOCK_PREFIX ) ) return false;
    const uint8_t *b = tr->t + m;
    return ( b[1] == flag ) && ( ( b[2] | ( ( uint32_t ) b[3] << 8 ) ) == len );
}


/**
 * @brief Zjistí, zda na místě značky začíná blok s daným příznakem, délkou a platným koncem.
 *
 * Značka smí být libovolná. Délka se porovná před čtením konce, takže se
 * nečte mimo stopu a CRC se nepočítá zbytečně.
 *
 * @param tr Stopa.
 * @param m Offset značky (i mimo stopu).
 * @param flag Očekávaný příznak.
 * @param len Očekávaná délka dat (nejvýš 65 535).
 * @return true = blok je ve stopě celý a jeho konec platí.
 */
static bool mzdsk_qd_block_at ( const st_MZDSK_QD_TRACK *tr, uint32_t m, uint8_t flag, uint32_t len ) {
    if ( !mzdsk_qd_prefix_at ( tr, m, flag, len ) ) return false;
    if ( tr->size - m < MZDSK_QD_BLOCK_PREFIX + len + tr->tail ) return false;
    const uint8_t *b = tr->t + m;
    const uint8_t *e = b + MZDSK_QD_BLOCK_PREFIX + len;
    if ( tr->format != QD_FORMAT_QDF ) return 0 == memcmp ( e, QD_MZQ_CRC_TEXT, QD_MZQ_TAIL_SIZE );
    uint16_t crc = qd_crc16 ( b, MZDSK_QD_BLOCK_PREFIX + len );
    return ( e[0] == ( uint8_t ) crc ) && ( e[1] == ( uint8_t ) ( crc >> 8 ) );
}


/**
 * @brief Zjistí, zda za synchronizací blok nezačal (nuly místo značky, stejné pravidlo jako qd_layout_scan()).
 * @param tr Stopa.
 * @param m Offset místa značky (menší než délka stopy).
 * @return true = synchronizace bez bloku.
 */
static bool mzdsk_qd_is_stub ( const st_MZDSK_QD_TRACK *tr, uint32_t m ) {
    uint32_t i;
    for ( i = 0; ( i < MZDSK_QD_STUB_ZEROS ) && ( i < tr->size - m ); i++ ) {
        if ( tr->t[m + i] != 0x00 ) return false;
    };
    return ( i >= tr->size - m ) || ( tr->t[m + i] != QD_SYNC );
}


/**
 * @brief Najde tělo souboru za koncem bloku hlavičky.
 *
 * Rozhoduje první další synchronizace s blokem: není-li to tělo, soubor
 * celý není. Jiný blok se nikdy nepřeskočí, jinak by hlavička dostala tělo
 * cizího souboru stejné délky. Přeskočí se jen synchronizace bez bloku
 * a řada aspoň dvou 16h hned za koncem hlavičky (QDF tam má 6 bajtů 16h
 * patřících k hlavičce), když za ní blok nezačíná: není tam značka
 * QD_MARKER, ani za jinou značkou příznak s délkou těla nebo hlavičky (i když
 * má blok vadný konec).
 *
 * @param tr Stopa.
 * @param end První bajt za koncem bloku hlavičky.
 * @param len Délka těla podle hlavičky.
 * @return Offset značky těla, nebo délka stopy, když další blok tělem není.
 */
static uint32_t mzdsk_qd_find_body ( const st_MZDSK_QD_TRACK *tr, uint32_t end, uint32_t len ) {
    uint32_t p = end;
    for ( ;; ) {
        /* osamělý bajt 16h synchronizace není, mzdsk_qd_next_marker() za ním hledá dál */
        bool post_sync = ( p == end ) && ( end < tr->size ) && ( tr->size - end >= 2 )
            && ( tr->t[end] == QD_SYNC ) && ( tr->t[end + 1] == QD_SYNC );
        uint32_t m = mzdsk_qd_next_marker ( tr, p );
        if ( m >= tr->size ) return tr->size;
        if ( mzdsk_qd_block_at ( tr, m, QD_FLAG_BODY, len ) ) return m;
        bool block = ( tr->t[m] == QD_MARKER ) || mzdsk_qd_prefix_at ( tr, m, QD_FLAG_BODY, len )
            || mzdsk_qd_prefix_at ( tr, m, QD_FLAG_HEADER, QD_HEADER_SIZE );
        if ( !mzdsk_qd_is_stub ( tr, m ) && ( block || !post_sync ) ) return tr->size;
        p = m;
    };
}


/**
 * @brief Zjistí, zda na místě značky začíná soubor (hlavička a tělo s platným koncem), a přečte ho.
 * @param tr Stopa.
 * @param m Offset značky hlavičky.
 * @param c Výstup: polohy a hlavička (příznaky vynulované); při neúspěchu nedefinovaný.
 * @return true = soubor je celý.
 */
static bool mzdsk_qd_file_at ( const st_MZDSK_QD_TRACK *tr, uint32_t m, st_MZDSK_QD_CANDIDATE *c ) {
    if ( !mzdsk_qd_block_at ( tr, m, QD_FLAG_HEADER, QD_HEADER_SIZE ) ) return false;
    memset ( c, 0, sizeof ( *c ) );
    c->header_offset = m;
    qd_file_header_decode ( tr->t + m + MZDSK_QD_BLOCK_PREFIX, &c->hdr );
    c->body_offset = mzdsk_qd_find_body ( tr, m + MZDSK_QD_BLOCK_PREFIX + QD_HEADER_SIZE + tr->tail, c->hdr.fsize );
    return c->body_offset < tr->size;
}


/**
 * @brief První bajt za koncem těla kandidáta.
 * @param tr Stopa.
 * @param c Kandidát.
 * @return Offset ve stopě.
 */
static uint32_t mzdsk_qd_file_end ( const st_MZDSK_QD_TRACK *tr, const st_MZDSK_QD_CANDIDATE *c ) {
    return c->body_offset + MZDSK_QD_BLOCK_PREFIX + c->hdr.fsize + tr->tail;
}


/**
 * @brief Najde začátek řady 16h před značkou.
 * @param tr Stopa.
 * @param m Offset značky.
 * @param low Nejnižší možný začátek (konec předchozího nalezeného souboru).
 * @return Offset prvního bajtu řady, nebo `m`, když před značkou 16h není.
 */
static uint32_t mzdsk_qd_sync_start ( const st_MZDSK_QD_TRACK *tr, uint32_t m, uint32_t low ) {
    while ( ( m > low ) && ( tr->t[m - 1] == QD_SYNC ) ) m--;
    return m;
}


/**
 * @brief Projde stopu a sestaví seznam nalezených souborů a čitelných hlaviček bez těla.
 *
 * `sync_offset` je začátek celé řady 16h před značkou, nejdřív za předchozím
 * nalezeným souborem; blok běžného rozboru ho v mzdsk_qd_mark_files() přepíše.
 * Vnitřek nalezeného souboru se neprohledává, hlavička v jeho datech se proto
 * mezi ztracené nedostane.
 *
 * @param ctx Stav s `tr` a `rec`; výstup `rec->cand` a `rec->n_cand`
 *            (příznaky zatím vynulované), `loose` a `n_loose`.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_find_files ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const st_MZDSK_QD_TRACK *tr = ctx->tr;
    st_MZDSK_QD_RECOVER *rec = ctx->rec;
    uint32_t alloc = 0;
    uint32_t low = 0;
    uint32_t m = mzdsk_qd_next_marker ( tr, 0 );
    while ( m < tr->size ) {
        st_MZDSK_QD_CANDIDATE c;
        if ( !mzdsk_qd_file_at ( tr, m, &c ) ) {
            if ( mzdsk_qd_block_at ( tr, m, QD_FLAG_HEADER, QD_HEADER_SIZE ) ) {
                if ( ctx->n_loose == ctx->alloc_loose ) {
                    ctx->alloc_loose = ctx->alloc_loose ? 2 * ctx->alloc_loose : 16;
                    st_MZDSK_QD_LOOSE *n = realloc ( ctx->loose, ctx->alloc_loose * sizeof ( *n ) );
                    if ( !n ) return false;
                    ctx->loose = n;
                };
                st_MZDSK_QD_LOOSE *h = &ctx->loose[ctx->n_loose++];
                h->sync = mzdsk_qd_sync_start ( tr, m, low );
                h->marker = m;
                h->nested = false;
                h->repeated = false;
            };
            m = mzdsk_qd_next_marker ( tr, m + 1 );
            continue;
        };
        if ( rec->n_cand == alloc ) {
            alloc = alloc ? 2 * alloc : 16;
            st_MZDSK_QD_CANDIDATE *n = realloc ( rec->cand, alloc * sizeof ( *n ) );
            if ( !n ) return false;
            rec->cand = n;
        };
        c.sync_offset = mzdsk_qd_sync_start ( tr, m, low );
        rec->cand[rec->n_cand++] = c;
        low = mzdsk_qd_file_end ( tr, &c );
        m = mzdsk_qd_next_marker ( tr, low );
    };
    return true;
}


/**
 * @brief Porovná dvě hlavičky podle bajtů, stejné podle indexu (pro qsort()).
 * @param a První st_MZDSK_QD_HDR_REF.
 * @param b Druhá.
 * @return Záporné, 0 nebo kladné jako memcmp().
 */
static int mzdsk_qd_cmp_hdr ( const void *a, const void *b ) {
    const st_MZDSK_QD_HDR_REF *x = a, *y = b;
    int c = memcmp ( x->raw, y->raw, QD_HEADER_SIZE );
    if ( c ) return c;
    return ( x->index > y->index ) - ( x->index < y->index );
}


/**
 * @brief Připraví seřazené hlavičky nalezených souborů, je-li s čím je porovnávat.
 * @param ctx Stav po mzdsk_qd_find_files(); výstup `same`.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_index_headers ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const uint32_t n = ctx->rec->n_cand;
    if ( !n || !ctx->n_loose ) return true;
    ctx->same = malloc ( n * sizeof ( *ctx->same ) );
    if ( !ctx->same ) return false;
    for ( uint32_t i = 0; i < n; i++ ) {
        ctx->same[i].raw = ctx->tr->t + ctx->rec->cand[i].header_offset + MZDSK_QD_BLOCK_PREFIX;
        ctx->same[i].index = i;
    };
    qsort ( ctx->same, n, sizeof ( *ctx->same ), mzdsk_qd_cmp_hdr );
    return true;
}


/**
 * @brief Najde první nalezený soubor s bajtově stejnou hlavičkou.
 * @param ctx Stav po mzdsk_qd_index_headers().
 * @param raw 64 B hlavičky.
 * @return Pořadí souboru od 1, 0 = žádný.
 */
static uint32_t mzdsk_qd_find_same ( const st_MZDSK_QD_SKIP_CTX *ctx, const uint8_t *raw ) {
    if ( !ctx->same ) return 0;
    uint32_t lo = 0, hi = ctx->rec->n_cand;
    while ( lo < hi ) {
        uint32_t mid = lo + ( hi - lo ) / 2;
        if ( memcmp ( ctx->same[mid].raw, raw, QD_HEADER_SIZE ) < 0 ) lo = mid + 1;
        else hi = mid;
    };
    if ( ( lo == ctx->rec->n_cand ) || memcmp ( ctx->same[lo].raw, raw, QD_HEADER_SIZE ) ) return 0;
    return ctx->same[lo].index + 1;
}


/**
 * @brief Zjistí, zda má blok běžného rozboru platný konec.
 * @param b Blok.
 * @return true = platný.
 */
static bool mzdsk_qd_scan_tail_ok ( const st_QD_BLOCK *b ) {
    return ( b->tail == QD_TAIL_CRC_OK ) || ( b->tail == QD_TAIL_TEXT );
}


/**
 * @brief Nastaví kandidátům `resynced` a `in_count` podle běžného rozboru.
 *
 * Hlavičce, kterou má i běžný rozbor, dá jeho začátek bloku, aby offset byl
 * stejný jako ve výpisu bloků.
 *
 * Kandidáti i bloky jsou seřazené podle polohy, projdou se jednou.
 *
 * @param rec Kandidáti.
 * @param lay Běžný rozbor téže stopy.
 */
static void mzdsk_qd_mark_files ( st_MZDSK_QD_RECOVER *rec, const st_QD_LAYOUT *lay ) {
    uint32_t k = 0;
    for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
        st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
        while ( ( k < lay->n_blocks ) && ( lay->blocks[k].marker_offset < c->header_offset ) ) k++;
        const st_QD_BLOCK *b = &lay->blocks[k];
        if ( ( k < lay->n_blocks ) && ( b->marker_offset == c->header_offset ) ) c->sync_offset = b->sync_offset;
        bool found = ( k + 1 < lay->n_blocks ) && ( b[0].marker_offset == c->header_offset )
            && ( b[0].kind == QD_BLOCK_HEADER ) && ( b[1].marker_offset == c->body_offset ) && ( b[1].kind == QD_BLOCK_BODY );
        c->resynced = !found;
        c->in_count = found && lay->has_count && ( k + 1 <= lay->count );
    };
}


/**
 * @brief Určí, proč blok běžného rozboru v žádném nalezeném souboru není.
 * @param tr Stopa.
 * @param lay Běžný rozbor.
 * @param i Číslo bloku.
 * @return Důvod.
 */
static en_MZDSK_QD_SKIP mzdsk_qd_skip_reason ( const st_MZDSK_QD_TRACK *tr, const st_QD_LAYOUT *lay, uint32_t i ) {
    const st_QD_BLOCK *b = &lay->blocks[i];
    if ( b->tail == QD_TAIL_MISSING ) return MZDSK_QD_SKIP_TRUNCATED;
    if ( !mzdsk_qd_scan_tail_ok ( b ) ) return MZDSK_QD_SKIP_BAD_TAIL;
    if ( b->kind == QD_BLOCK_HEADER ) {
        const st_QD_BLOCK *n = ( i + 1 < lay->n_blocks ) ? b + 1 : NULL;
        st_QD_FILE_HEADER h;
        qd_file_header_decode ( tr->t + b->payload_offset, &h );
        if ( n && ( n->kind == QD_BLOCK_BODY ) && mzdsk_qd_scan_tail_ok ( n ) && ( n->payload_size != h.fsize ) ) {
            return MZDSK_QD_SKIP_SIZE_MISMATCH;
        };
        return MZDSK_QD_SKIP_NO_BODY;
    };
    if ( b->kind == QD_BLOCK_BODY ) {
        const st_QD_BLOCK *p = i ? b - 1 : NULL;
        if ( !p || ( p->kind != QD_BLOCK_HEADER ) || !mzdsk_qd_scan_tail_ok ( p ) ) return MZDSK_QD_SKIP_NO_HEADER;
        st_QD_FILE_HEADER h;
        qd_file_header_decode ( tr->t + p->payload_offset, &h );
        if ( b->payload_size != h.fsize ) return MZDSK_QD_SKIP_SIZE_MISMATCH;
    };
    return MZDSK_QD_SKIP_OTHER;
}


/**
 * @brief Přidá do seznamu přeskočených vynulovaný řádek.
 * @param ctx Stav.
 * @return Řádek (platí do dalšího přidání), nebo NULL při nedostatku paměti.
 */
static st_MZDSK_QD_SKIPPED* mzdsk_qd_add_row ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    st_MZDSK_QD_RECOVER *rec = ctx->rec;
    if ( rec->n_skip == ctx->alloc ) {
        ctx->alloc = ctx->alloc ? 2 * ctx->alloc : 16;
        st_MZDSK_QD_SKIPPED *n = realloc ( rec->skip, ctx->alloc * sizeof ( *n ) );
        if ( !n ) return NULL;
        rec->skip = n;
    };
    st_MZDSK_QD_SKIPPED *s = &rec->skip[rec->n_skip++];
    memset ( s, 0, sizeof ( *s ) );
    return s;
}


/**
 * @brief Přidá řádek čitelné hlavičky bez těla a započte ji do ztrát.
 *
 * Hlavička bajtově shodná s hlavičkou nalezeného souboru může být jen její
 * druhý exemplář a hlavička v datech jiného ztraceného souboru jeho obsah, za
 * ztracený soubor se proto nepočítají. Totéž platí pro další exemplář hlavičky
 * souboru, který už mezi ztracenými je (`repeated`).
 *
 * @param ctx Stav; nastaví `last_header`.
 * @param h Hlavička.
 * @param block Blok běžného rozboru se stejnou značkou, nebo MZDSK_QD_BLOCK_NONE.
 * @param reason Důvod.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_add_header ( st_MZDSK_QD_SKIP_CTX *ctx, const st_MZDSK_QD_LOOSE *h, uint32_t block, en_MZDSK_QD_SKIP reason ) {
    st_MZDSK_QD_SKIPPED *s = mzdsk_qd_add_row ( ctx );
    if ( !s ) return false;
    const uint8_t *raw = ctx->tr->t + h->marker + MZDSK_QD_BLOCK_PREFIX;
    const uint32_t sync = ( block == MZDSK_QD_BLOCK_NONE ) ? h->sync : ctx->lay->blocks[block].sync_offset;
    s->block = block;
    s->offset = ctx->base + sync;
    s->size = h->marker + MZDSK_QD_BLOCK_PREFIX + QD_HEADER_SIZE + ctx->tr->tail - sync;
    s->tail = ( ctx->tr->format == QD_FORMAT_QDF ) ? QD_TAIL_CRC_OK : QD_TAIL_TEXT;
    s->reason = reason;
    st_QD_FILE_HEADER hdr;
    qd_file_header_decode ( raw, &hdr );
    memcpy ( s->fname, hdr.fname, sizeof ( s->fname ) );
    s->same_as = mzdsk_qd_find_same ( ctx, raw );
    s->lost = ( s->same_as || h->repeated ) ? MZDSK_QD_LOST_REPEATED : MZDSK_QD_LOST_KNOWN;
    s->unsure = ( s->lost == MZDSK_QD_LOST_REPEATED ) || h->nested;
    if ( !s->unsure ) ctx->rec->n_lost++;
    ctx->last_header = h->marker;
    return true;
}


/**
 * @brief Najde první blok za koncem hlavičky (synchronizace bez bloku přeskočí).
 * @param tr Stopa.
 * @param end První bajt za koncem bloku hlavičky.
 * @return Offset značky, nebo délka stopy.
 */
static uint32_t mzdsk_qd_first_block ( const st_MZDSK_QD_TRACK *tr, uint32_t end ) {
    uint32_t m = mzdsk_qd_next_marker ( tr, end );
    while ( ( m < tr->size ) && mzdsk_qd_is_stub ( tr, m ) ) m = mzdsk_qd_next_marker ( tr, m );
    return m;
}


/**
 * @brief Označí hlavičky, které leží v datech patřících délkou dřívější hlavičce bez těla.
 *
 * Data patří hlavičce, když první blok za ní má příznak těla a délku podle
 * ní (konec bloku platit nemusí, jinak by šlo o nalezený soubor). S jinou
 * délkou mohl blok překrýt skutečné soubory za ním, hlavičky v něm se proto
 * neoznačí.
 *
 * @param ctx Stav po mzdsk_qd_find_files(); mění `loose`.
 */
static void mzdsk_qd_mark_nested ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const st_MZDSK_QD_TRACK *tr = ctx->tr;
    uint32_t end = 0;       /* konec dat poslední hlavičky, které data patří */
    for ( uint32_t i = 0; i < ctx->n_loose; i++ ) {
        st_MZDSK_QD_LOOSE *h = &ctx->loose[i];
        h->nested = ( h->marker < end );
        if ( h->nested ) continue;
        st_QD_FILE_HEADER hdr;
        qd_file_header_decode ( tr->t + h->marker + MZDSK_QD_BLOCK_PREFIX, &hdr );
        const uint32_t m = mzdsk_qd_first_block ( tr, h->marker + MZDSK_QD_BLOCK_PREFIX + QD_HEADER_SIZE + tr->tail );
        if ( mzdsk_qd_prefix_at ( tr, m, QD_FLAG_BODY, hdr.fsize ) ) end = m + MZDSK_QD_BLOCK_PREFIX + hdr.fsize;
    };
}


/**
 * @brief Označí další exempláře hlavičky, která už mezi ztracenými soubory je.
 *
 * Ze skupiny bajtově stejných hlaviček se mezi ztracené počítá první, která
 * neleží v datech jiné hlavičky (`nested`); všechny za ní jsou opakované.
 * Hlavičku shodnou s nalezeným souborem vede mzdsk_qd_add_header() jako
 * opakovanou vždy, označení na ní nic nemění.
 *
 * @param ctx Stav po mzdsk_qd_mark_nested(); mění `loose`.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_mark_repeated ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const uint32_t n = ctx->n_loose;
    if ( n < 2 ) return true;
    st_MZDSK_QD_HDR_REF *ref = malloc ( n * sizeof ( *ref ) );
    if ( !ref ) return false;
    for ( uint32_t i = 0; i < n; i++ ) {
        ref[i].raw = ctx->tr->t + ctx->loose[i].marker + MZDSK_QD_BLOCK_PREFIX;
        ref[i].index = i;
    };
    qsort ( ref, n, sizeof ( *ref ), mzdsk_qd_cmp_hdr );
    bool counted = false;       /* skupina stejných hlaviček už započtenou má */
    for ( uint32_t i = 0; i < n; i++ ) {
        if ( i && memcmp ( ref[i - 1].raw, ref[i].raw, QD_HEADER_SIZE ) ) counted = false;
        st_MZDSK_QD_LOOSE *h = &ctx->loose[ref[i].index];
        h->repeated = counted;
        if ( !h->nested ) counted = true;
    };
    free ( ref );
    return true;
}


/**
 * @brief Určí, kterému souboru patřilo přeskočené tělo.
 *
 * Patří hlavičce na předchozím řádku, jen když leží hned za ní a má délku
 * podle ní (stejná dvojice, jakou by záchranný rozbor vzal za soubor).
 * Jinak se vlastník nehádá.
 *
 * @param ctx Stav; `last_header` patří předchozímu řádku.
 * @param s Řádek těla s vyplněným `block`; doplní `lost`, `fname`, `same_as` a `unsure`.
 */
static void mzdsk_qd_body_owner ( const st_MZDSK_QD_SKIP_CTX *ctx, st_MZDSK_QD_SKIPPED *s ) {
    const st_MZDSK_QD_TRACK *tr = ctx->tr;
    const uint32_t m = ctx->lay->blocks[s->block].marker_offset;
    if ( ctx->last_header == UINT32_MAX ) return;
    const uint8_t *raw = tr->t + ctx->last_header + MZDSK_QD_BLOCK_PREFIX;
    const bool next = ( ctx->lay->blocks[s->block - 1].marker_offset == ctx->last_header );
    if ( !next && ( mzdsk_qd_first_block ( tr, ctx->last_header + MZDSK_QD_BLOCK_PREFIX + QD_HEADER_SIZE + tr->tail ) != m ) ) return;
    st_QD_FILE_HEADER h;
    qd_file_header_decode ( raw, &h );
    if ( !mzdsk_qd_prefix_at ( tr, m, QD_FLAG_BODY, h.fsize ) ) {
        s->lost = MZDSK_QD_LOST_UNCERTAIN;
        return;
    };
    const st_MZDSK_QD_SKIPPED *p = s - 1;
    memcpy ( s->fname, p->fname, sizeof ( s->fname ) );
    s->lost = p->lost;
    s->same_as = p->same_as;
    s->unsure = p->unsure;
}


/**
 * @brief Zjistí, zda blok počtu s vadným koncem prokazatelně žádný soubor nenese.
 *
 * Běžný rozbor bere první blok stopy vždy jako blok počtu, i když je to
 * hlavička nebo tělo. Pak za čtyřmi bajty bloku leží jeho data; za skutečným
 * blokem počtu je až k další synchronizaci prázdno.
 *
 * @param tr Stopa.
 * @param lay Běžný rozbor s aspoň jedním blokem.
 * @return true = za blokem 0 jsou až k dalšímu bloku (nebo do konce stopy) jen nuly.
 */
static bool mzdsk_qd_count_alone ( const st_MZDSK_QD_TRACK *tr, const st_QD_LAYOUT *lay ) {
    if ( lay->n_blocks > 1 ) return lay->blocks[1].gap_clean != 0;
    for ( uint32_t k = lay->blocks[0].end + lay->blocks[0].post_sync; k < tr->size; k++ ) {
        if ( tr->t[k] != 0x00 ) return false;
    };
    return true;
}


/**
 * @brief Sestaví seznam bloků běžného rozboru a čitelných hlaviček, které v žádném nalezeném souboru nejsou.
 *
 * Vynechá blok s počtem s platným koncem a blok vzoru po formátování.
 * Hlavičky i bloky jsou seřazené podle značky, projdou se jednou.
 *
 * @param ctx Stav po mzdsk_qd_index_headers() s `lay` a `base`; výstup v `rec`:
 *            `skip`, `n_skip`, `n_lost` a `n_unsure`.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_list_skipped ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const st_MZDSK_QD_TRACK *tr = ctx->tr;
    const st_QD_LAYOUT *lay = ctx->lay;
    st_MZDSK_QD_RECOVER *rec = ctx->rec;
    uint32_t k = 0;
    uint32_t h = 0;
    ctx->last_header = UINT32_MAX;
    for ( uint32_t i = 0; i < lay->n_blocks; i++ ) {
        const st_QD_BLOCK *b = &lay->blocks[i];
        for ( ; ( h < ctx->n_loose ) && ( ctx->loose[h].marker < b->marker_offset ); h++ ) {
            if ( !mzdsk_qd_add_header ( ctx, &ctx->loose[h], MZDSK_QD_BLOCK_NONE, MZDSK_QD_SKIP_HIDDEN_HEADER ) ) return false;
        };
        while ( ( k < rec->n_cand ) && ( mzdsk_qd_file_end ( tr, &rec->cand[k] ) <= b->marker_offset ) ) k++;
        if ( ( k < rec->n_cand ) && ( b->marker_offset >= rec->cand[k].header_offset ) ) continue;
        if ( ( h < ctx->n_loose ) && ( ctx->loose[h].marker == b->marker_offset ) ) {
            /* bez bloku počtu je první hlavička v běžném rozboru "blokem počtu" */
            en_MZDSK_QD_SKIP reason = ( b->kind == QD_BLOCK_HEADER ) ? mzdsk_qd_skip_reason ( tr, lay, i ) : MZDSK_QD_SKIP_NO_BODY;
            if ( !mzdsk_qd_add_header ( ctx, &ctx->loose[h++], i, reason ) ) return false;
            continue;
        };
        if ( b->kind == QD_BLOCK_PATTERN ) continue;
        if ( ( b->kind == QD_BLOCK_COUNT ) && mzdsk_qd_scan_tail_ok ( b ) ) continue;
        st_MZDSK_QD_SKIPPED *s = mzdsk_qd_add_row ( ctx );
        if ( !s ) return false;
        s->block = i;
        s->offset = ctx->base + b->sync_offset;
        s->size = b->end - b->sync_offset;
        s->tail = b->tail;
        s->reason = mzdsk_qd_skip_reason ( tr, lay, i );
        s->lost = MZDSK_QD_LOST_NONE;
        s->unsure = ( b->kind != QD_BLOCK_COUNT ) || !mzdsk_qd_count_alone ( tr, lay );
        if ( b->kind == QD_BLOCK_BODY ) mzdsk_qd_body_owner ( ctx, s );
        ctx->last_header = UINT32_MAX;
    };
    for ( ; h < ctx->n_loose; h++ ) {
        if ( !mzdsk_qd_add_header ( ctx, &ctx->loose[h], MZDSK_QD_BLOCK_NONE, MZDSK_QD_SKIP_HIDDEN_HEADER ) ) return false;
    };
    for ( uint32_t i = 0; i < rec->n_skip; i++ ) {
        if ( rec->skip[i].unsure ) rec->n_unsure++;
    };
    return true;
}


/**
 * @brief Zjistí stopy po souborech, které nejsou v žádném řádku: chybějící bloky a neznámé bajty.
 *
 * Počet bloků je týž jako v nálezu MZDSK_QD_F_MISSING_BLOCKS
 * (qd_layout_check()); bloku počtu s vadným koncem a počtu nad QD_COUNT_MAX
 * (chráněné disky) se nevěří. Z neznámých bajtů se vynechají nalezené soubory
 * (bez bloku počtu jsou bajty první hlavičky mimo bloky běžného rozboru)
 * a hlavičky, které svůj řádek mají.
 *
 * @param ctx Stav po mzdsk_qd_mark_files(); výstup `rec->n_missing` a `rec->n_unknown`.
 * @return true; false = nedostatek paměti.
 */
static bool mzdsk_qd_find_traces ( st_MZDSK_QD_SKIP_CTX *ctx ) {
    const st_MZDSK_QD_TRACK *tr = ctx->tr;
    const st_QD_LAYOUT *lay = ctx->lay;
    st_MZDSK_QD_RECOVER *rec = ctx->rec;
    st_QD_CHECK chk;
    qd_layout_check ( lay, &chk );
    if ( lay->n_blocks && mzdsk_qd_scan_tail_ok ( &lay->blocks[0] ) && ( chk.count <= QD_COUNT_MAX ) ) {
        rec->n_missing = chk.missing_blocks;
    };

    uint8_t *mask = malloc ( tr->size );
    if ( !mask ) return false;
    if ( mzdsk_qd_unknown_mask ( tr->t, tr->size, lay, mask ) ) {
        for ( uint32_t i = 0; i < rec->n_cand; i++ ) {
            const st_MZDSK_QD_CANDIDATE *c = &rec->cand[i];
            memset ( mask + c->sync_offset, 0, mzdsk_qd_file_end ( tr, c ) - c->sync_offset );
        };
        for ( uint32_t i = 0; i < ctx->n_loose; i++ ) {
            const st_MZDSK_QD_LOOSE *h = &ctx->loose[i];
            memset ( mask + h->sync, 0, h->marker + MZDSK_QD_BLOCK_PREFIX + QD_HEADER_SIZE + tr->tail - h->sync );
        };
        for ( uint32_t k = 0; k < tr->size; k++ ) rec->n_unknown += mask[k];
    };
    free ( mask );
    return true;
}


en_MZDSK_QD_RES mzdsk_qd_recover_scan ( const st_MZDSK_QD_DOC *doc, st_MZDSK_QD_RECOVER *rec ) {
    if ( !rec ) return MZDSK_QD_ERR_LIB;
    memset ( rec, 0, sizeof ( *rec ) );
    if ( !doc || !doc->img.data ) return MZDSK_QD_ERR_LIB;

    st_MZDSK_QD_TRACK tr;
    mzdsk_qd_track_open ( doc, &tr );
    if ( !tr.size ) return MZDSK_QD_OK;

    st_QD_LAYOUT lay;
    if ( QD_OK != qd_image_scan ( &doc->img, &lay ) ) return MZDSK_QD_ERR_LIB;
    st_MZDSK_QD_SKIP_CTX ctx;
    memset ( &ctx, 0, sizeof ( ctx ) );
    ctx.tr = &tr;
    ctx.lay = &lay;
    ctx.base = mzdsk_qd_track_base ( &doc->img );
    ctx.rec = rec;
    bool ok = mzdsk_qd_find_files ( &ctx ) && mzdsk_qd_index_headers ( &ctx );
    if ( ok ) {
        mzdsk_qd_mark_files ( rec, &lay );
        mzdsk_qd_mark_nested ( &ctx );
        ok = mzdsk_qd_mark_repeated ( &ctx ) && mzdsk_qd_list_skipped ( &ctx ) && mzdsk_qd_find_traces ( &ctx );
    };
    free ( ctx.loose );
    free ( ctx.same );
    qd_layout_free ( &lay );
    if ( !ok ) {
        mzdsk_qd_recover_free ( rec );
        return MZDSK_QD_ERR_LIB;
    };
    return MZDSK_QD_OK;
}


void mzdsk_qd_recover_free ( st_MZDSK_QD_RECOVER *rec ) {
    if ( !rec ) return;
    free ( rec->cand );
    free ( rec->skip );
    memset ( rec, 0, sizeof ( *rec ) );
}


/**
 * @brief Zjistí, zda kandidát odpovídá stopě: stejné polohy a stejných 64 B hlavičky.
 * @param tr Stopa.
 * @param c Kandidát od volajícího.
 * @return true = odpovídá, jeho hlavička i tělo leží celé ve stopě.
 */
static bool mzdsk_qd_candidate_valid ( const st_MZDSK_QD_TRACK *tr, const st_MZDSK_QD_CANDIDATE *c ) {
    st_MZDSK_QD_CANDIDATE real;
    if ( !mzdsk_qd_file_at ( tr, c->header_offset, &real ) || ( real.body_offset != c->body_offset ) ) return false;
    uint8_t raw[QD_HEADER_SIZE];
    qd_file_header_encode ( &c->hdr, raw );
    return 0 == memcmp ( raw, tr->t + c->header_offset + MZDSK_QD_BLOCK_PREFIX, QD_HEADER_SIZE );
}


/**
 * @brief Ověří obnovený obraz: je čistý a má přesně vybrané soubory v jejich pořadí.
 * @param tr Stopa zdroje.
 * @param pick Vybraní kandidáti.
 * @param n Počet.
 * @param img Obnovený obraz.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB (nedostatek paměti).
 */
static en_MZDSK_QD_RES mzdsk_qd_recover_verify ( const st_MZDSK_QD_TRACK *tr, const st_MZDSK_QD_CANDIDATE *pick,
                                                 uint32_t n, const st_QD_IMAGE *img ) {
    st_MZDSK_QD_DOC res;
    memset ( &res, 0, sizeof ( res ) );
    if ( MZDSK_QD_OK != mzdsk_qd_doc_from_buffer ( &res, img->format, img->data, img->size ) ) return MZDSK_QD_ERR_LIB;
    bool ok = mzdsk_qd_doc_is_clean ( &res ) && ( res.dir.n_entries == n );
    for ( uint32_t i = 0; ok && ( i < n ); i++ ) {
        const uint8_t *hdr, *body;
        uint32_t len;
        ok = mzdsk_qd_entry_raw ( &res, i, &hdr, &body, &len ) && ( len == pick[i].hdr.fsize )
            && ( 0 == memcmp ( hdr, tr->t + pick[i].header_offset + MZDSK_QD_BLOCK_PREFIX, QD_HEADER_SIZE ) )
            && ( 0 == memcmp ( body, tr->t + pick[i].body_offset + MZDSK_QD_BLOCK_PREFIX, len ) );
    };
    mzdsk_qd_doc_free ( &res );
    return ok ? MZDSK_QD_OK : MZDSK_QD_ERR_VERIFY;
}


en_MZDSK_QD_RES mzdsk_qd_recover_build ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_CANDIDATE *pick, uint32_t n,
                                         en_QD_FORMAT format, st_QD_IMAGE *out ) {
    mzdsk_qd_test_hook_take ();
    if ( !out ) return MZDSK_QD_ERR_LIB;
    memset ( out, 0, sizeof ( *out ) );
    if ( !doc || !doc->img.data || ( ( format != QD_FORMAT_MZQ ) && ( format != QD_FORMAT_QDF ) ) ) return MZDSK_QD_ERR_LIB;
    if ( !pick || !n ) return MZDSK_QD_ERR_NO_BLOCKS;

    st_MZDSK_QD_TRACK tr;
    mzdsk_qd_track_open ( doc, &tr );
    for ( uint32_t i = 0; i < n; i++ ) {
        if ( !mzdsk_qd_candidate_valid ( &tr, &pick[i] ) ) return MZDSK_QD_ERR_INDEX;
    };

    st_QD_IMAGE img;
    en_QD_ERROR err = ( format == QD_FORMAT_QDF ) ? qd_qdf_new_formatted ( &img ) : qd_mzq_new_formatted ( &img );
    if ( err != QD_OK ) return MZDSK_QD_ERR_LIB;
    for ( uint32_t i = 0; ( err == QD_OK ) && ( i < n ); i++ ) {
        err = qd_dir_add ( &img, &pick[i].hdr, tr.t + pick[i].body_offset + MZDSK_QD_BLOCK_PREFIX, pick[i].hdr.fsize, 0,
                           QD_DIR_OPT_ALLOW_DUP );
    };
    en_MZDSK_QD_RES res = MZDSK_QD_OK;
    if ( ( err == QD_ERROR_NO_SPACE ) || ( err == QD_ERROR_LIMIT ) ) {
        res = MZDSK_QD_ERR_LIMIT;
    } else if ( err != QD_OK ) {
        res = MZDSK_QD_ERR_LIB;
    } else {
        mzdsk_qd_test_hook_apply ( &img );
        res = mzdsk_qd_recover_verify ( &tr, pick, n, &img );
    };
    if ( res != MZDSK_QD_OK ) {
        qd_image_free ( &img );
        return res;
    };
    *out = img;
    return MZDSK_QD_OK;
}


const char* mzdsk_qd_skip_string ( en_MZDSK_QD_SKIP reason ) {
    switch ( reason ) {
        case MZDSK_QD_SKIP_BAD_TAIL: return "bad tail (CRC does not match)";
        case MZDSK_QD_SKIP_NO_BODY: return "header without a usable body";
        case MZDSK_QD_SKIP_NO_HEADER: return "body without a usable header";
        case MZDSK_QD_SKIP_SIZE_MISMATCH: return "header and body sizes differ";
        case MZDSK_QD_SKIP_TRUNCATED: return "runs past the end of the track";
        case MZDSK_QD_SKIP_HIDDEN_HEADER: return "header inside other data";
        case MZDSK_QD_SKIP_OTHER: break;
    };
    return "not a file block (protected, raw or unknown)";
}
