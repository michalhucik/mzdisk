/**
 * @file dnd_plan.c
 * @brief Implementace přesunu souborů s Quick Diskem: plán, dotazy a provedení s návratem.
 *
 * Kontrakty veřejných funkcí viz dnd_plan.h. Soubory se mezi médii čtou
 * a zapisují pomocníky z dragdrop_internal.h (stejná cesta jako kopírování
 * a přesun mezi disketami), Quick Disk na Quick Disk jde celou hlavičkou.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "dnd_plan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "dialogs.h"
#include "i18n.h"
#include "panels/cpm_names.h"
#include "panels/panel_cpm.h"
#include "panels/panel_dir.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_mrs.h"
#include "panels/panel_qd.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/mzf/mzf.h"
#include "libs/generic_driver/generic_driver.h"


/** @brief Věta chybového modálu po neúspěšném přenosu (obě okna se vrátila). */
#define PLAN_UNCHANGED_NOTE N_ ( "No file was transferred. Both disks are unchanged." )

/** @brief Důvod chyby: zapsaný soubor se po přečtení liší od zdroje. */
#define PLAN_VERIFY_REASON N_ ( "The written file does not match the source." )

/** @brief Důvod chyby: ze zdroje nezmizely právě přenesené soubory. */
#define PLAN_DELETE_REASON N_ ( "The files could not be removed from the source." )

/** @brief Důvod, proč ze zdroje nejde mazat: Quick Disk s nálezy. */
#define PLAN_COPY_ONLY_QD N_ ( "The source Quick Disk has findings, so its files cannot be removed." )

/** @brief Důvod, proč ze zdroje nejde mazat: zamčený soubor FSMZ. */
#define PLAN_COPY_ONLY_LOCKED N_ ( "The source contains a locked file, so the files cannot be removed." )

/**
 * @name Meze cílů
 * Zapsaný soubor se čte zpět přes MZF, jehož tělo má nejvýš MZF_MAX_BODY_SIZE
 * bajtů; CP/M a MRS přitom délku zaokrouhlí nahoru na záznam, resp. blok.
 * Mez platí jen pro přesun: kopie se zpět nečte a delší soubor uloží.
 * @{
 */
#define PLAN_CPM_BODY_MAX ( MZF_MAX_BODY_SIZE / MZDSK_CPM_RECORD_SIZE * MZDSK_CPM_RECORD_SIZE )  /**< Nejdelší přesunutelné tělo na CP/M. */
#define PLAN_MRS_BODY_MAX ( MZF_MAX_BODY_SIZE / FSMRS_SECTOR_SIZE * FSMRS_SECTOR_SIZE )          /**< Nejdelší přesunutelné tělo na MRS. */
/** @} */
_Static_assert ( PLAN_CPM_BODY_MAX == 65408 && PLAN_MRS_BODY_MAX == 65024 && MZF_MAX_BODY_SIZE == 65535
                 && FSMZ_RECORD_SIZE == 32, "čísla v textech PLAN_REFUSE_*" );

/**
 * @name Proč plán soubor odmítne (st_DND_PLAN_ITEM::refuse)
 * @{
 */
#define PLAN_REFUSE_CPM_EMPTY N_ ( "An empty file cannot be written to a CP/M disk." )                              /**< mzdsk_cpm_write_file() bez dat. */
#define PLAN_REFUSE_CPM_LONG N_ ( "The file is too long to be moved to this disk (at most 65408 bytes). Copy it instead." ) /**< Nad PLAN_CPM_BODY_MAX, kopie projde. */
#define PLAN_REFUSE_MRS_LONG N_ ( "The file is too long to be moved to this disk (at most 65024 bytes). Copy it instead." ) /**< Nad PLAN_MRS_BODY_MAX, kopie projde. */
#define PLAN_REFUSE_FSMZ_TYPE_00 N_ ( "A file of type 00h cannot be stored on an MZ-BASIC disk." )                  /**< Typ 00h = volná položka adresáře. */
#define PLAN_REFUSE_FSMZ_TYPE_04 N_ ( "The length of a type 04h file must be a multiple of 32 bytes on an MZ-BASIC disk." ) /**< Záznamy BRD. */
/** @} */


/** @brief Testovací háček provedení (dnd_plan_test_hook()); v aplikaci NULL. */
static dnd_plan_test_cb_t g_plan_test_cb = NULL;


/**
 * @brief Údaje souboru mimo jméno a tělo, jak je vrátí export z jeho média.
 *
 * `has` je maska en_DND_LOSS údajů, které médium u souboru opravdu drží;
 * u ostatních mají členy hodnoty, které export doplní (nuly nebo konstanty).
 */
typedef struct st_PLAN_FACTS {
    uint32_t has;                       /**< Údaje, které médium drží. */
    uint8_t extra[2];                   /**< Bajty 12h a 13h hlavičky Quick Disku. */
    uint8_t cmnt[QD_HEADER_CMNT_SIZE];  /**< Prvních 38 B komentáře. */
    uint8_t ftype;                      /**< Typ. */
    uint16_t start;                     /**< Adresa uložení. */
    uint16_t exec;                      /**< Adresa spuštění. */
    bool locked;                        /**< Zámek FSMZ. */
    uint8_t attrs;                      /**< Atributy CP/M (MZDSK_CPM_ATTR_*). */
    uint8_t user;                       /**< CP/M user. */
    uint16_t size;                      /**< Délka těla podle hlavičky exportu (nikdy se nepočítá mezi ztráty). */
} st_PLAN_FACTS;


/**
 * @brief Čerstvě přečtený výpis adresáře jedné session, nezávislý na datech panelu.
 *
 * Nejvýš jeden výpis je platný (podle FS); u Quick Disku jsou všechny NULL
 * a čte se dokument session. U MRS drží `mrs_fs` adresář a FAT přečtené znovu
 * z obrazu disku, ne stav FS v paměti session: výpis i těla souborů tak
 * ukazují, co je opravdu na disku. Vlastnictví: data uvolní plan_list_free().
 */
typedef struct st_PLAN_LIST {
    int count;                  /**< Počet souborů. */
    st_PANEL_FSMZ_DATA *fsmz;   /**< Výpis FSMZ, nebo NULL. */
    st_PANEL_CPM_DATA *cpm;     /**< Výpis CP/M (jména bez sanitizace panelu), nebo NULL. */
    st_PANEL_MRS_DATA *mrs;     /**< Výpis MRS, nebo NULL. */
    st_MZDSK_DETECT_RESULT *mrs_fs; /**< Konfigurace MRS z fsmrs_init() nad diskem session; platná právě s `mrs`. */
} st_PLAN_LIST;


/**
 * @brief Záloha jedné strany na dobu provedení.
 *
 * Quick Disk: původní dokument i se svými buffery leží v `doc` a session
 * pracuje s jeho klonem, návrat proto vrátí přesně původní dokument včetně
 * revize. Disketa: kopie paměťového obrazu a stavu MRS (dnd_backup_take()).
 */
typedef struct st_PLAN_SIDE {
    bool taken;             /**< Záloha existuje. */
    bool qd;                /**< true = platí `doc`, jinak `dsk`. */
    st_MZDSK_QD_DOC doc;    /**< Původní dokument Quick Disku. */
    st_DND_BACKUP dsk;      /**< Záloha diskety. */
} st_PLAN_SIDE;


/* ===================================================================
 *  Údaje souboru a ztráty
 * =================================================================== */


/**
 * @brief Vyplní údaje souboru z exportované hlavičky MZF a z dat média.
 *
 * @param s      Session, ze které export je.
 * @param raw    Hlavička MZF v pořadí bajtů souboru (dnd_mzf_read_header()).
 * @param qd_hdr Hlavička Quick Disku, nebo NULL (disketa).
 * @param locked Zámek FSMZ.
 * @param user   CP/M user.
 * @param[out] f Údaje.
 */
static void plan_facts ( const st_MZDISK_SESSION *s, const st_MZF_HEADER *raw, const st_QD_FILE_HEADER *qd_hdr,
                         bool locked, uint8_t user, st_PLAN_FACTS *f )
{
    st_MZF_HEADER hdr = *raw;
    mzf_header_items_correction ( &hdr );
    memset ( f, 0, sizeof ( *f ) );
    f->ftype = hdr.ftype;
    f->size = hdr.fsize;
    f->start = hdr.fstrt;
    f->exec = hdr.fexec;
    memcpy ( f->cmnt, hdr.cmnt, sizeof ( f->cmnt ) );
    f->locked = locked;
    f->user = user;
    if ( hdr.ftype == MZDSK_CPM_MZF_FTYPE ) {
        /* CPM-IC: atributy jsou v bitu 7 přípony (mzdsk_cpm_mzf_decode()) */
        const uint8_t *name = MZF_UINT8_FNAME ( raw->fname );
        if ( name[9] & 0x80 ) f->attrs |= MZDSK_CPM_ATTR_READ_ONLY;
        if ( name[10] & 0x80 ) f->attrs |= MZDSK_CPM_ATTR_SYSTEM;
        if ( name[11] & 0x80 ) f->attrs |= MZDSK_CPM_ATTR_ARCHIVED;
    }
    const uint32_t mz = DND_LOSS_TYPE | DND_LOSS_START | DND_LOSS_EXEC | DND_LOSS_ATTRS;
    if ( dnd_session_is_qd ( s ) ) {
        f->has = DND_LOSS_EXTRA | DND_LOSS_COMMENT | mz;
        if ( qd_hdr ) memcpy ( f->extra, qd_hdr->extra, sizeof ( f->extra ) );
    } else if ( s->detect_result.type == MZDSK_FS_FSMZ ) {
        f->has = DND_LOSS_LOCK | mz;
    } else if ( s->detect_result.type == MZDSK_FS_CPM ) {
        f->has = DND_LOSS_ATTRS | DND_LOSS_USER;
    } else if ( s->detect_result.type == MZDSK_FS_MRS ) {
        f->has = DND_LOSS_START | DND_LOSS_EXEC;
    }
}


/**
 * @brief Porovná údaje zdroje s údaji, které vrátí cíl.
 * @param src  Údaje zdroje.
 * @param back Údaje přečtené (nebo předpovězené) z cíle.
 * @return Maska en_DND_LOSS údajů, které zdroj drží a cíl je vrátí jiné.
 */
static uint32_t plan_facts_diff ( const st_PLAN_FACTS *src, const st_PLAN_FACTS *back )
{
    uint32_t d = 0;
    if ( memcmp ( src->extra, back->extra, sizeof ( src->extra ) ) != 0 ) d |= DND_LOSS_EXTRA;
    if ( memcmp ( src->cmnt, back->cmnt, sizeof ( src->cmnt ) ) != 0 ) d |= DND_LOSS_COMMENT;
    if ( src->ftype != back->ftype ) d |= DND_LOSS_TYPE;
    if ( src->start != back->start ) d |= DND_LOSS_START;
    if ( src->exec != back->exec ) d |= DND_LOSS_EXEC;
    if ( src->locked != back->locked ) d |= DND_LOSS_LOCK;
    if ( src->attrs != back->attrs ) d |= DND_LOSS_ATTRS;
    if ( src->user != back->user ) d |= DND_LOSS_USER;
    return d & src->has;
}


/**
 * @brief Předpoví, které údaje zdroje cíl nevrátí.
 *
 * Pravidla ověřuje zpětným čtením test_dnd_loss_matches_roundtrip a při
 * každém přenosu i plan_verify_item().
 *
 * @param f   Údaje zdroje.
 * @param dst Cílová session.
 * @return Maska en_DND_LOSS.
 */
static uint32_t plan_facts_loss ( const st_PLAN_FACTS *f, const st_MZDISK_SESSION *dst )
{
    st_PLAN_FACTS back = *f;
    back.locked = false;
    back.user = 0;
    if ( !dnd_session_is_qd ( dst ) ) {
        memset ( back.extra, 0, sizeof ( back.extra ) );
        memset ( back.cmnt, 0, sizeof ( back.cmnt ) );
        if ( dst->detect_result.type == MZDSK_FS_CPM ) {
            /* export CP/M je vždy typ 22h s adresami 0100h; atributy zůstanou */
            back.ftype = MZDSK_CPM_MZF_FTYPE;
            back.start = MZDSK_CPM_MZF_DEFAULT_ADDR;
            back.exec = MZDSK_CPM_MZF_DEFAULT_ADDR;
        } else if ( dst->detect_result.type == MZDSK_FS_MRS ) {
            /* MRS typ nedrží, export je vždy 01h a atributy v něm nejsou */
            back.ftype = MZF_FTYPE_OBJ;
            back.attrs = 0;
        }
    }
    return plan_facts_diff ( f, &back );
}


/**
 * @brief Přečte hlavičku a tělo souboru MZF.
 * @param path      Cesta k MZF.
 * @param[out] hdr  Hlavička v pořadí bajtů souboru.
 * @param[out] body Tělo (malloc, uvolní volající); NULL = tělo se nečte.
 * @param[out] len  Délka těla; s @p body NULL se nepoužije.
 * @return false při chybě čtení nebo alokace (@p body a @p len se nemění).
 */
static bool plan_read_mzf ( const char *path, st_MZF_HEADER *hdr, uint8_t **body, uint32_t *len )
{
    FILE *f = fopen ( path, "rb" );
    if ( !f ) return false;
    bool ok = fread ( hdr, sizeof ( *hdr ), 1, f ) == 1;
    if ( ok && body ) {
        st_MZF_HEADER h = *hdr;
        mzf_header_items_correction ( &h );
        uint8_t *data = (uint8_t *) malloc ( h.fsize ? h.fsize : 1 );
        ok = data && fread ( data, 1, h.fsize, f ) == h.fsize;
        if ( ok ) {
            *body = data;
            *len = h.fsize;
        } else {
            free ( data );
        }
    }
    fclose ( f );
    return ok;
}


/**
 * @brief Vyexportuje soubor zdroje do MZF a přečte jeho údaje.
 *
 * @param src       Zdrojová session.
 * @param idx       Index souboru v datech panelu zdroje.
 * @param path      Dočasný MZF (přepíše se).
 * @param[out] f    Údaje souboru.
 * @param[out] body Tělo (malloc), smí být NULL.
 * @param[out] len  Délka těla.
 * @return MZDSK_RES_OK; chyba exportu (dnd_get_to_mzf(), i index mimo rozsah);
 *         MZDSK_RES_DSK_ERROR při chybě čtení MZF.
 */
static en_MZDSK_RES plan_read_source ( st_MZDISK_SESSION *src, int idx, const char *path, st_PLAN_FACTS *f,
                                       uint8_t **body, uint32_t *len )
{
    const en_MZDSK_RES r = dnd_get_to_mzf ( src, idx, path );
    if ( r != MZDSK_RES_OK ) return r;
    st_MZF_HEADER hdr;
    if ( !plan_read_mzf ( path, &hdr, body, len ) ) return MZDSK_RES_DSK_ERROR;
    const bool qd = dnd_session_is_qd ( src );
    const bool locked = !qd && src->detect_result.type == MZDSK_FS_FSMZ && src->fsmz_data.files[idx].locked;
    const uint8_t user = ( !qd && src->detect_result.type == MZDSK_FS_CPM ) ? src->cpm_data.files[idx].user : 0;
    plan_facts ( src, &hdr, qd ? &src->qd->dir.entries[idx].hdr : NULL, locked, user, f );
    return MZDSK_RES_OK;
}


uint32_t dnd_item_loss ( st_MZDISK_SESSION *src, int src_index, st_MZDISK_SESSION *dst )
{
    char tmp[512];
    if ( !src || !dst || !dnd_make_temp_mzf ( tmp, sizeof ( tmp ) ) ) return 0;
    st_PLAN_FACTS f;
    const en_MZDSK_RES r = plan_read_source ( src, src_index, tmp, &f, NULL, NULL );
    remove ( tmp );
    return r == MZDSK_RES_OK ? plan_facts_loss ( &f, dst ) : 0;
}


void dnd_loss_text ( uint32_t loss, char *buf, size_t size )
{
    /* pořadí = bity en_DND_LOSS */
    static const char *const names[DND_LOSS_COUNT] = {
        N_ ( "bytes 12h and 13h" ), N_ ( "comment" ), N_ ( "type" ), N_ ( "start address" ),
        N_ ( "exec address" ), N_ ( "lock" ), N_ ( "CP/M attributes" ), N_ ( "CP/M user" )
    };
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    size_t pos = 0;
    for ( int i = 0; i < DND_LOSS_COUNT; i++ ) {
        if ( !( loss & ( 1u << i ) ) ) continue;
        const int n = snprintf ( buf + pos, size - pos, "%s%s", pos ? ", " : "", _ ( names[i] ) );
        if ( n < 0 || (size_t) n >= size - pos ) return;
        pos += (size_t) n;
    }
}


int dnd_plan_loss_count ( const st_DND_PLAN *plan, int *total )
{
    int lossy = 0;
    *total = 0;
    for ( int i = 0; plan && i < plan->count; i++ ) {
        if ( plan->items[i].action == DND_PLAN_ACT_SKIP ) continue;
        ( *total )++;
        if ( plan->items[i].loss ) lossy++;
    }
    return lossy;
}


/* ===================================================================
 *  Výpis adresáře
 * =================================================================== */


/**
 * @brief Uvolní výpis z plan_list_load() (opakované volání je bezpečné).
 * @param l Výpis.
 */
static void plan_list_free ( st_PLAN_LIST *l )
{
    free ( l->fsmz );
    free ( l->cpm );
    free ( l->mrs );
    free ( l->mrs_fs );
    memset ( l, 0, sizeof ( *l ) );
}


/**
 * @brief Přečte adresář session do vlastních dat; data panelu se nemění.
 * @param s      Session s FSMZ, CP/M, MRS nebo Quick Diskem.
 * @param[out] l Výpis; při neúspěchu prázdný.
 * @return false při jiném FS, nečitelném adresáři nebo selhání alokace.
 */
static bool plan_list_load ( st_MZDISK_SESSION *s, st_PLAN_LIST *l )
{
    memset ( l, 0, sizeof ( *l ) );
    if ( dnd_session_is_qd ( s ) ) {
        if ( !s->qd->dir_ok ) return false;
        l->count = (int) s->qd->dir.n_entries;
        return true;
    }
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            l->fsmz = (st_PANEL_FSMZ_DATA *) calloc ( 1, sizeof ( *l->fsmz ) );
            if ( !l->fsmz ) return false;
            panel_fsmz_load ( l->fsmz, &s->disc );
            if ( !l->fsmz->is_loaded ) break;
            l->count = l->fsmz->file_count;
            return true;
        case MZDSK_FS_CPM:
            l->cpm = (st_PANEL_CPM_DATA *) calloc ( 1, sizeof ( *l->cpm ) );
            if ( !l->cpm ) return false;
            panel_cpm_load ( l->cpm, &s->disc, &s->detect_result );
            /* panel netisknutelné znaky jmen nahrazuje mezerou, klíč potřebuje skutečná jména */
            l->count = mzdsk_cpm_read_directory_ex ( &s->disc, &l->cpm->dpb, l->cpm->files, PANEL_CPM_MAX_FILES );
            if ( l->count < 0 ) break;
            return true;
        case MZDSK_FS_MRS:
            l->mrs = (st_PANEL_MRS_DATA *) calloc ( 1, sizeof ( *l->mrs ) );
            l->mrs_fs = (st_MZDSK_DETECT_RESULT *) malloc ( sizeof ( *l->mrs_fs ) );
            if ( !l->mrs || !l->mrs_fs ) break;
            *l->mrs_fs = s->detect_result;
            if ( fsmrs_init ( &s->disc, s->detect_result.mrs_config.fat_block, &l->mrs_fs->mrs_config ) != MZDSK_RES_OK ) break;
            panel_mrs_load ( l->mrs, l->mrs_fs );
            l->count = l->mrs->file_count;
            return true;
        default:
            break;
    }
    plan_list_free ( l );
    return false;
}


/**
 * @brief Klíč jména z pole jména v Sharp MZ ASCII (cíl FSMZ nebo Quick Disk), jako dnd_item_name_key().
 * @param qd       true = pravidla Quick Disku (do 0Dh), false = FSMZ (do prvního kódu pod 20h).
 * @param name     Jméno, MZF_FILE_NAME_LENGTH bajtů.
 * @param[out] key Klíč.
 */
static void plan_mz_key ( bool qd, const uint8_t *name, st_DND_NAME_KEY *key )
{
    if ( qd ) {
        dnd_qd_name_key ( name, key );
        return;
    }
    memset ( key, 0, sizeof ( *key ) );
    for ( int i = 0; i < MZF_FILE_NAME_LENGTH && name[i] >= 0x20; i++ ) key->name[i] = name[i];
}


/**
 * @brief Klíč jména i-tého souboru výpisu.
 * @param s        Session, ze které výpis je.
 * @param l        Výpis.
 * @param i        Pořadí (0 až count - 1).
 * @param[out] key Klíč podle pravidel FS session.
 */
static void plan_list_key ( st_MZDISK_SESSION *s, const st_PLAN_LIST *l, int i, st_DND_NAME_KEY *key )
{
    memset ( key, 0, sizeof ( *key ) );
    if ( l->fsmz ) {
        plan_mz_key ( false, (const uint8_t *) l->fsmz->files[i].mz_fname, key );
    } else if ( l->cpm ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &l->cpm->files[i];
        dnd_name83_key ( MZDSK_FS_CPM, f->filename, f->extension, f->user, key );
    } else if ( l->mrs ) {
        const st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( &l->mrs_fs->mrs_config, l->mrs->files[i].index );
        if ( item ) memcpy ( key->name, item->fname, sizeof ( item->fname ) );
    } else {
        plan_mz_key ( true, s->qd->dir.entries[i].hdr.fname, key );
    }
}


/**
 * @brief Najde soubor výpisu podle klíče jména.
 * @param s   Session, ze které výpis je.
 * @param l   Výpis.
 * @param key Klíč.
 * @return Pořadí prvního takového souboru, nebo -1.
 */
static int plan_list_find ( st_MZDISK_SESSION *s, const st_PLAN_LIST *l, const st_DND_NAME_KEY *key )
{
    for ( int i = 0; i < l->count; i++ ) {
        st_DND_NAME_KEY k;
        plan_list_key ( s, l, i, &k );
        if ( memcmp ( &k, key, sizeof ( k ) ) == 0 ) return i;
    }
    return -1;
}


/* ===================================================================
 *  Plán
 * =================================================================== */


/**
 * @brief Spočítá otisk obsahu session (Quick Disk i paměťový obraz diskety).
 * @param s      Session.
 * @param[out] p Otisk.
 * @return false, když session obraz v paměti nemá.
 */
static bool plan_print ( const st_MZDISK_SESSION *s, st_DND_PLAN_PRINT *p )
{
    memset ( p, 0, sizeof ( *p ) );
    if ( dnd_session_is_qd ( s ) ) {
        p->qd = true;
        p->revision = s->qd->revision;
    }
    return mzdisk_session_print_image ( s, &p->content );
}


/**
 * @brief Zjistí, zda session má pořád obsah z otisku.
 * @param s Session.
 * @param p Otisk z plan_print().
 * @return true = beze změny.
 */
static bool plan_print_matches ( const st_MZDISK_SESSION *s, const st_DND_PLAN_PRINT *p )
{
    st_DND_PLAN_PRINT now;
    return plan_print ( s, &now ) && now.qd == p->qd && now.revision == p->revision
           && mzdisk_fs_print_equal ( &now.content, &p->content );
}


/**
 * @brief Ohlásí neúspěch přenosu: chybový modál cíle, stavový řádek FAILED a anglická hláška.
 * @param dst          Cílová session.
 * @param plan         Plán (počet položek, druh operace).
 * @param item         Položka, u které chyba nastala, nebo NULL.
 * @param res          Kód chyby.
 * @param reason       Důvod (msgid); NULL = dnd_qd_reason(), jinak text podle @p res.
 * @param err_msg      Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return @p res.
 * @pre Obě okna už jsou ve stavu před přenosem.
 */
static en_MZDSK_RES plan_report_failure ( st_MZDISK_SESSION *dst, const st_DND_PLAN *plan, const st_DND_PLAN_ITEM *item,
                                          en_MZDSK_RES res, const char *reason, char *err_msg, size_t err_msg_size )
{
    if ( !reason ) reason = dnd_qd_reason ();
    if ( !reason ) reason = mzdisk_dlg_res_reason ( res );
    mzdisk_dlg_error_set_reason ( &dst->error_dialog, N_ ( "Drag and drop failed" ), item ? item->source_name : NULL,
                                  reason, PLAN_UNCHANGED_NOTE );
    const bool one = ( plan->count == 1 );
    mzdisk_session_set_last_op_count ( dst, LAST_OP_FAILED, plan->copy ? N_ ( "DnD Copy" ) : N_ ( "DnD Move" ), -1,
                                       one ? -1 : 0, one ? -1 : plan->count );
    if ( err_msg ) snprintf ( err_msg, err_msg_size, "Transfer failed, both disks are unchanged: %s", reason );
    return res;
}


/**
 * @brief Jméno souboru ve zdroji, jak ho ukazuje adresář zdroje.
 *
 * CP/M s nenulovým userem jako "5:NAME.EXT", Quick Disk a FSMZ v sadě okna
 * s Quick Diskem (st_PANEL_QD_DATA::name_jp).
 *
 * Bere se z výpisu, ne z exportu, takže ho má i soubor, který nejde přečíst.
 *
 * @param src      Zdrojová session.
 * @param dst      Cílová session.
 * @param idx      Index souboru; mimo výpis = prázdné jméno.
 * @param[out] out Výstup v UTF-8.
 * @param size     Velikost @p out.
 */
static void plan_source_name ( const st_MZDISK_SESSION *src, const st_MZDISK_SESSION *dst, int idx,
                               char *out, size_t size )
{
    const bool src_qd = dnd_session_is_qd ( src );
    int count = 0;
    if ( src_qd ) count = src->qd->dir_ok ? (int) src->qd->dir.n_entries : 0;
    else if ( src->detect_result.type == MZDSK_FS_FSMZ ) count = (int) src->fsmz_data.file_count;
    else if ( src->detect_result.type == MZDSK_FS_CPM ) count = src->cpm_data.file_count;
    else if ( src->detect_result.type == MZDSK_FS_MRS ) count = src->mrs_data.file_count;
    out[0] = '\0';
    if ( idx < 0 || idx >= count ) return;
    if ( !src_qd && src->detect_result.type == MZDSK_FS_CPM ) {
        char name[16];
        cpm_names_key_name ( &src->cpm_data.files[idx], name, sizeof ( name ) );
        if ( src->cpm_data.files[idx].user == 0 ) snprintf ( out, size, "%s", name );
        else snprintf ( out, size, "%u:%s", (unsigned) src->cpm_data.files[idx].user, name );
    } else if ( !src_qd && src->detect_result.type == MZDSK_FS_MRS ) {
        const st_PANEL_MRS_FILE *f = &src->mrs_data.files[idx];
        snprintf ( out, size, "%s%s%s", f->name, f->ext[0] ? "." : "", f->ext );
    } else {
        uint8_t name[MZDSK_QD_NAME_SIZE];
        memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
        memcpy ( name, src_qd ? src->qd->dir.entries[idx].hdr.fname : (const uint8_t *) src->fsmz_data.files[idx].mz_fname,
                 MZF_FILE_NAME_LENGTH );
        mzdsk_qd_name_to_utf8 ( name, src_qd ? src->qd_dir.name_jp : dst->qd_dir.name_jp, out, size );
    }
}


/**
 * @brief Zjistí, zda soubor cíl (nebo zpětné čtení z něj) vůbec zvládne.
 *
 * Hranice hlídá test_dnd_qd_move_refused_by_plan, který je porovnává se
 * skutečným zápisem. Volné místo se tu neposuzuje.
 *
 * @param dst Cílová session.
 * @param f   Údaje zdroje.
 * @return Důvod odmítnutí (msgid, statická životnost), nebo NULL.
 */
static const char* plan_refuse_reason ( const st_MZDISK_SESSION *dst, const st_PLAN_FACTS *f )
{
    if ( dnd_session_is_qd ( dst ) ) return NULL;
    switch ( dst->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            if ( f->ftype == 0x00 ) return PLAN_REFUSE_FSMZ_TYPE_00;
            if ( f->ftype == FSMZ_FTYPE_BRD && f->size % FSMZ_RECORD_SIZE ) return PLAN_REFUSE_FSMZ_TYPE_04;
            break;
        case MZDSK_FS_CPM:
            if ( f->size == 0 ) return PLAN_REFUSE_CPM_EMPTY;
            if ( f->size > PLAN_CPM_BODY_MAX ) return PLAN_REFUSE_CPM_LONG;
            break;
        case MZDSK_FS_MRS:
            if ( f->size > PLAN_MRS_BODY_MAX ) return PLAN_REFUSE_MRS_LONG;
            break;
        default:
            break;
    }
    return NULL;
}


/**
 * @brief Zjistí, zda je soubor diskety delší než tělo MZF.
 * @param src Zdrojová session.
 * @param idx Platný index souboru.
 * @return true = export do MZF selže kvůli délce.
 */
static bool plan_source_too_long ( const st_MZDISK_SESSION *src, int idx )
{
    if ( dnd_session_is_qd ( src ) || idx < 0 ) return false;
    if ( src->detect_result.type == MZDSK_FS_CPM ) {
        return idx < src->cpm_data.file_count && src->cpm_data.files[idx].size > MZF_MAX_BODY_SIZE;
    }
    if ( src->detect_result.type == MZDSK_FS_MRS ) {
        return idx < src->mrs_data.file_count && src->mrs_data.files[idx].size_bytes > MZF_MAX_BODY_SIZE;
    }
    return false;
}


/**
 * @brief Připraví položku plánu: přečte soubor, jeho cílové jméno a ztráty.
 * @param it              Položka s vyplněným `src_index`.
 * @param src             Zdrojová session.
 * @param dst             Cílová session.
 * @param target_cpm_user Cílový CP/M user, nebo -1 = auto.
 * @return MZDSK_RES_OK, nebo chyba čtení zdroje či odvození jména; `source_name`
 *         je vyplněné i při chybě (kromě indexu mimo výpis) a `refuse` smí
 *         nést přesnější důvod.
 * @post Sessions se nemění.
 */
static en_MZDSK_RES plan_item_init ( st_DND_PLAN_ITEM *it, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
                                     int target_cpm_user )
{
    plan_source_name ( src, dst, it->src_index, it->source_name, sizeof ( it->source_name ) );
    char tmp[512];
    if ( !dnd_make_temp_mzf ( tmp, sizeof ( tmp ) ) ) return MZDSK_RES_DSK_ERROR;
    st_PLAN_FACTS f;
    st_MZF_HEADER hdr;
    en_MZDSK_RES r = plan_read_source ( src, it->src_index, tmp, &f, NULL, NULL );
    if ( r == MZDSK_RES_OK ) {
        it->cpm_user = dnd_resolve_cpm_user ( target_cpm_user, src, it->src_index );
        it->loss = plan_facts_loss ( &f, dst );
        it->locked = f.locked;
        it->refuse = plan_refuse_reason ( dst, &f );
        if ( dnd_mzf_read_header ( tmp, &hdr ) && dnd_item_name_key ( dst, NULL, tmp, it->cpm_user, &it->key ) ) {
            memcpy ( it->mz_name, MZF_UINT8_FNAME ( hdr.fname ), sizeof ( it->mz_name ) );
            dnd_conflict_name ( dst, tmp, NULL, it->conflict_name, sizeof ( it->conflict_name ) );
            if ( !dnd_session_is_qd ( dst ) && dst->detect_result.type != MZDSK_FS_FSMZ ) {
                r = dnd_target_name83 ( dst, tmp, &it->name83 );
            }
        } else {
            r = MZDSK_RES_DSK_ERROR;
        }
    } else if ( plan_source_too_long ( src, it->src_index ) ) {
        it->refuse = PANEL_QD_TOO_LONG_REASON;
    }
    remove ( tmp );
    return r;
}


en_MZDSK_RES dnd_plan_begin ( st_DND_PLAN *plan, const st_DND_FILE_PAYLOAD *payload, uint64_t dst_session_id,
                              int dup_mode, int target_cpm_user, char *err_msg, size_t err_msg_size )
{
    if ( !plan ) return MZDSK_RES_INVALID_PARAM;
    memset ( plan, 0, sizeof ( *plan ) );
    st_MZDISK_SESSION *src = payload ? dnd_session_by_id ( payload->source_session_id ) : NULL;
    st_MZDISK_SESSION *dst = dnd_session_by_id ( dst_session_id );
    if ( !src || !dst || src == dst || payload->count <= 0 || payload->count > DND_MAX_FILES ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Invalid source, target or file count" );
        return MZDSK_RES_INVALID_PARAM;
    }
    plan->src_id = src->id;
    plan->dst_id = dst->id;
    plan->dst_type = dnd_session_is_qd ( dst ) ? MZDSK_FS_UNKNOWN : dst->detect_result.type;
    plan->dup_mode = dup_mode;
    plan->src_findings = dnd_session_is_qd ( src ) && !mzdsk_qd_doc_is_clean ( src->qd );
    plan->count = payload->count;

    dnd_qd_reason_reset ();
    const st_DND_PLAN_ITEM *bad = NULL;
    en_MZDSK_RES r = MZDSK_RES_OK;
    if ( !plan_print ( src, &plan->src_print ) || !plan_print ( dst, &plan->dst_print ) ) r = MZDSK_RES_DSK_ERROR;

    st_PLAN_LIST list;
    memset ( &list, 0, sizeof ( list ) );
    if ( r == MZDSK_RES_OK && !plan_list_load ( dst, &list ) ) r = MZDSK_RES_DSK_ERROR;
    if ( r == MZDSK_RES_OK && list.count > 0 ) {
        plan->taken = (st_DND_NAME_KEY *) malloc ( sizeof ( *plan->taken ) * (size_t) list.count );
        if ( plan->taken ) {
            for ( int i = 0; i < list.count; i++ ) plan_list_key ( dst, &list, i, &plan->taken[i] );
            plan->taken_count = list.count;
        } else {
            r = MZDSK_RES_UNKNOWN_ERROR;
        }
    }
    plan_list_free ( &list );

    for ( int k = 0; k < plan->count && r == MZDSK_RES_OK; k++ ) {
        st_DND_PLAN_ITEM *it = &plan->items[k];
        it->src_index = payload->file_indices[k];
        r = plan_item_init ( it, src, dst, target_cpm_user );
        if ( r != MZDSK_RES_OK ) bad = it;
    }
    if ( r != MZDSK_RES_OK ) {
        plan_report_failure ( dst, plan, bad, r, bad ? bad->refuse : NULL, err_msg, err_msg_size );
        dnd_plan_cancel ( plan );
        return r;
    }
    plan->active = true;
    return MZDSK_RES_OK;
}


/**
 * @brief Spočítá soubory daného jména, které v cíli byly na začátku plánu.
 * @param plan Plán.
 * @param key  Klíč jména.
 * @return Počet souborů.
 */
static int plan_taken_matches ( const st_DND_PLAN *plan, const st_DND_NAME_KEY *key )
{
    int n = 0;
    for ( int i = 0; i < plan->taken_count; i++ ) {
        if ( memcmp ( &plan->taken[i], key, sizeof ( *key ) ) == 0 ) n++;
    }
    return n;
}


/**
 * @brief Zjistí, zda jméno zapíše některá dřívější položka plánu (pravidlo dávky, bug 2026-12-16-004).
 * @param plan Plán; rozhodnuté jsou položky před `next`.
 * @param key  Klíč jména.
 * @return true = jméno patří souboru téže dávky.
 */
static bool plan_batch_has ( const st_DND_PLAN *plan, const st_DND_NAME_KEY *key )
{
    for ( int i = 0; i < plan->next; i++ ) {
        if ( plan->items[i].action != DND_PLAN_ACT_SKIP && memcmp ( &plan->items[i].key, key, sizeof ( *key ) ) == 0 ) {
            return true;
        }
    }
    return false;
}


/**
 * @brief Dá položce první volné jméno s příponou ~N.
 *
 * Tvar jména je stejný jako u Rename při kopírování: CP/M a MRS před příponou
 * (dnd_name83_suffix()), FSMZ a Quick Disk za jménem (dnd_mzf_name_suffix()).
 * Volné je jméno, které nemá soubor cíle ani dřívější položka plánu.
 *
 * @param plan Plán.
 * @param it   Položka `next`.
 * @return false, když jsou všechna jména obsazená; položka se pak nemění.
 */
static bool plan_rename ( const st_DND_PLAN *plan, st_DND_PLAN_ITEM *it )
{
    const bool is83 = ( plan->dst_type == MZDSK_FS_CPM || plan->dst_type == MZDSK_FS_MRS );
    const int max = plan->dst_print.qd ? (int) QD_DIR_FILES_MAX : DND_RENAME_MAX;
    for ( int n = 1; n <= max; n++ ) {
        st_DND_NAME_KEY key;
        st_DND_NAME83 n83 = it->name83;
        st_MZF_HEADER hdr;
        memset ( &hdr, 0, sizeof ( hdr ) );
        if ( is83 ) {
            if ( !dnd_name83_suffix ( it->name83.name, n, n83.name, sizeof ( n83.name ) ) ) return false;
            dnd_name83_key ( plan->dst_type, n83.name, n83.ext, it->cpm_user, &key );
        } else {
            memcpy ( MZF_UINT8_FNAME ( hdr.fname ), it->mz_name, sizeof ( it->mz_name ) );
            if ( !dnd_mzf_name_suffix ( &hdr, n ) ) return false;
            plan_mz_key ( plan->dst_print.qd, MZF_UINT8_FNAME ( hdr.fname ), &key );
        }
        if ( plan_taken_matches ( plan, &key ) > 0 || plan_batch_has ( plan, &key ) ) continue;
        it->key = key;
        it->name83 = n83;
        if ( !is83 ) memcpy ( it->mz_name, MZF_UINT8_FNAME ( hdr.fname ), sizeof ( it->mz_name ) );
        it->action = DND_PLAN_ACT_RENAME;
        return true;
    }
    return false;
}


/**
 * @brief Rozhodne kolizi položky `next` podle režimu a posune plán.
 * @param plan Plán.
 * @param mode MZDSK_EXPORT_DUP_SKIP, MZDSK_EXPORT_DUP_OVERWRITE, jinak Rename.
 * @post Nenajde-li Rename volné jméno, položka zůstane DND_PLAN_ACT_UNRESOLVED
 *       a dnd_plan_execute() plán odmítne.
 */
static void plan_resolve ( st_DND_PLAN *plan, int mode )
{
    st_DND_PLAN_ITEM *it = &plan->items[plan->next];
    if ( mode == MZDSK_EXPORT_DUP_SKIP ) {
        it->action = DND_PLAN_ACT_SKIP;
    } else if ( mode == MZDSK_EXPORT_DUP_OVERWRITE && !plan_batch_has ( plan, &it->key ) && dnd_plan_can_replace ( plan ) ) {
        it->action = DND_PLAN_ACT_REPLACE;
    } else {
        (void) plan_rename ( plan, it );
    }
    plan->next++;
}


bool dnd_plan_can_replace ( const st_DND_PLAN *plan )
{
    if ( !plan || !plan->active || plan->next >= plan->count ) return true;
    return !plan->dst_print.qd || plan_taken_matches ( plan, &plan->items[plan->next].key ) <= 1;
}


/**
 * @brief Najde soubor, který se musí zapsat, ale cíl ho nezvládne (`refuse`).
 *
 * Nerozhodnutá položka se počítá, jen když její jméno s ničím nekoliduje;
 * kolidující může uživatel ještě přeskočit.
 *
 * @param plan Plán.
 * @return Položka, nebo NULL.
 */
static const st_DND_PLAN_ITEM* plan_refused ( const st_DND_PLAN *plan )
{
    for ( int i = 0; i < plan->count; i++ ) {
        const st_DND_PLAN_ITEM *it = &plan->items[i];
        if ( !it->refuse || it->action == DND_PLAN_ACT_SKIP ) continue;
        bool may_skip = false;
        if ( i >= plan->next ) {
            may_skip = plan_taken_matches ( plan, &it->key ) > 0;
            for ( int j = 0; j < i && !may_skip; j++ ) {
                may_skip = memcmp ( &plan->items[j].key, &it->key, sizeof ( it->key ) ) == 0;
            }
        }
        if ( !may_skip ) return it;
    }
    return NULL;
}


en_DND_PLAN_QUESTION dnd_plan_next_question ( st_DND_PLAN *plan )
{
    if ( !plan || !plan->active ) return DND_PLAN_Q_NONE;
    while ( plan->next < plan->count ) {
        if ( plan_refused ( plan ) ) return DND_PLAN_Q_NONE;
        st_DND_PLAN_ITEM *it = &plan->items[plan->next];
        if ( plan_taken_matches ( plan, &it->key ) == 0 && !plan_batch_has ( plan, &it->key ) ) {
            it->action = DND_PLAN_ACT_WRITE;
            plan->next++;
            continue;
        }
        if ( plan->dup_mode == MZDSK_EXPORT_DUP_ASK
             || ( plan->dup_mode == MZDSK_EXPORT_DUP_OVERWRITE && !dnd_plan_can_replace ( plan ) ) ) {
            return DND_PLAN_Q_CONFLICT;
        }
        plan_resolve ( plan, plan->dup_mode );
    }
    if ( plan->loss_answered || plan_refused ( plan ) ) return DND_PLAN_Q_NONE;

    uint32_t loss = 0;
    bool any = false, locked = false;
    for ( int k = 0; k < plan->count; k++ ) {
        if ( plan->items[k].action == DND_PLAN_ACT_SKIP ) continue;
        any = true;
        loss |= plan->items[k].loss;
        locked = locked || plan->items[k].locked;
    }
    if ( !any ) return DND_PLAN_Q_NONE;
    if ( locked ) plan->copy_only_reason = PLAN_COPY_ONLY_LOCKED;
    if ( plan->src_findings ) plan->copy_only_reason = PLAN_COPY_ONLY_QD;
    return ( loss || plan->copy_only_reason ) ? DND_PLAN_Q_LOSS : DND_PLAN_Q_NONE;
}


bool dnd_plan_answer ( st_DND_PLAN *plan, en_DND_PLAN_ANSWER answer, bool apply_all )
{
    switch ( dnd_plan_next_question ( plan ) ) {
        case DND_PLAN_Q_CONFLICT: {
            int mode;
            if ( answer == DND_PLAN_ANS_SKIP ) mode = MZDSK_EXPORT_DUP_SKIP;
            else if ( answer == DND_PLAN_ANS_RENAME ) mode = MZDSK_EXPORT_DUP_RENAME;
            else if ( answer == DND_PLAN_ANS_REPLACE ) mode = MZDSK_EXPORT_DUP_OVERWRITE;
            else return false;
            plan_resolve ( plan, mode );
            if ( apply_all ) plan->dup_mode = mode;
            return true;
        }
        case DND_PLAN_Q_LOSS:
            if ( answer == DND_PLAN_ANS_MOVE && plan->copy_only_reason ) return false;
            if ( answer != DND_PLAN_ANS_MOVE && answer != DND_PLAN_ANS_COPY ) return false;
            plan->copy = ( answer == DND_PLAN_ANS_COPY );
            plan->loss_answered = true;
            return true;
        default:
            break;
    }
    return false;
}


void dnd_plan_cancel ( st_DND_PLAN *plan )
{
    if ( !plan ) return;
    free ( plan->taken );
    memset ( plan, 0, sizeof ( *plan ) );
}


/* ===================================================================
 *  Provedení
 * =================================================================== */


/**
 * @brief Zazálohuje jednu stranu; Quick Disk dál pracuje s klonem dokumentu.
 * @param s      Session.
 * @param[out] b Záloha; při chybě prázdná a session beze změny.
 * @return MZDSK_RES_OK, nebo chyba zálohy.
 */
static en_MZDSK_RES plan_side_begin ( st_MZDISK_SESSION *s, st_PLAN_SIDE *b )
{
    memset ( b, 0, sizeof ( *b ) );
    if ( !dnd_session_is_qd ( s ) ) {
        const en_MZDSK_RES r = dnd_backup_take ( s, &b->dsk );
        b->taken = ( r == MZDSK_RES_OK );
        return r;
    }
    st_MZDSK_QD_DOC work;
    memset ( &work, 0, sizeof ( work ) );
    if ( mzdsk_qd_doc_clone ( s->qd, &work ) != MZDSK_QD_OK ) {
        mzdsk_qd_doc_free ( &work );
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    b->doc = *s->qd;
    *s->qd = work;
    b->qd = true;
    b->taken = true;
    return MZDSK_RES_OK;
}


/**
 * @brief Ukončí zálohu: ponechá změny, nebo vrátí stav před přenosem.
 * @param s    Session, ze které záloha vznikla.
 * @param b    Záloha; prázdná = no-op.
 * @param keep true = změny platí; false = vrátit původní obsah (u Quick Disku přesně původní dokument).
 * @post Záloha je uvolněná.
 */
static void plan_side_end ( st_MZDISK_SESSION *s, st_PLAN_SIDE *b, bool keep )
{
    if ( !b->taken ) return;
    if ( b->qd ) {
        if ( keep ) {
            mzdsk_qd_doc_free ( &b->doc );
        } else {
            mzdsk_qd_doc_free ( s->qd );
            *s->qd = b->doc;
        }
    } else {
        /* zápis ani mazání souboru velikost obrazu nemění, návrat proto nemá jak selhat */
        if ( !keep && !dnd_backup_restore ( s, &b->dsk ) ) {
            fprintf ( stderr, "DnD move: image size changed, rollback skipped\n" );
        }
        dnd_backup_free ( &b->dsk );
    }
    memset ( b, 0, sizeof ( *b ) );
}


/**
 * @brief Pořadí jediného souboru na Quick Disku se jménem položky (cíl Replace).
 * @param doc        Cílový dokument.
 * @param it         Položka REPLACE.
 * @param[out] index Pořadí souboru od 0.
 * @return false, když takový soubor není právě jeden.
 */
static bool plan_qd_replace_index ( const st_MZDSK_QD_DOC *doc, const st_DND_PLAN_ITEM *it, uint32_t *index )
{
    uint8_t name[MZDSK_QD_NAME_SIZE];
    memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
    memcpy ( name, it->mz_name, sizeof ( it->mz_name ) );
    return panel_qd_name_matches ( doc, name, index ) == 1;
}


/**
 * @brief Zapíše položku z Quick Disku na Quick Disk s celou hlavičkou (64 B).
 * @param it  Položka (WRITE, RENAME nebo REPLACE).
 * @param src Zdrojová session.
 * @param dst Cílová session.
 * @return MZDSK_QD_OK, nebo chyba modelu.
 */
static en_MZDSK_QD_RES plan_write_qd_pair ( const st_DND_PLAN_ITEM *it, const st_MZDISK_SESSION *src,
                                            st_MZDISK_SESSION *dst )
{
    st_QD_FILE_HEADER hdr;
    uint8_t *body = NULL;
    uint32_t len = 0;
    en_MZDSK_QD_RES q = mzdsk_qd_get_entry ( src->qd, (uint32_t) it->src_index, &hdr, &body, &len );
    if ( q != MZDSK_QD_OK ) return q;
    if ( it->action == DND_PLAN_ACT_REPLACE ) {
        uint32_t index = 0;
        q = plan_qd_replace_index ( dst->qd, it, &index ) ? mzdsk_qd_replace_entry ( dst->qd, index, &hdr, body, len )
                                                          : MZDSK_QD_ERR_EXISTS;
    } else {
        if ( it->action == DND_PLAN_ACT_RENAME ) {
            memset ( hdr.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( hdr.fname ) );
            memcpy ( hdr.fname, it->mz_name, sizeof ( it->mz_name ) );
        }
        q = mzdsk_qd_put_entry ( dst->qd, &hdr, body, len );
    }
    free ( body );
    return q;
}


/**
 * @brief Zapíše jednu položku plánu do cíle podle jejího rozhodnutí.
 *
 * Jméno je přesně to z plánu; kdyby v cíli přesto existovalo, zápis selže
 * (MZDSK_RES_FILE_EXISTS) a nic se potichu nepřejmenuje ani nepřepíše.
 *
 * @param it          Položka (WRITE, RENAME nebo REPLACE).
 * @param src         Zdrojová session.
 * @param dst         Cílová session.
 * @param tmp         Cesta dočasného MZF (přepíše se).
 * @param[out] reason Důvod chyby modelu Quick Disku (msgid), jinak beze změny.
 * @return MZDSK_RES_OK, nebo chyba (cíl může být změněný, vrátí ho záloha).
 */
static en_MZDSK_RES plan_write_item ( const st_DND_PLAN_ITEM *it, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
                                      const char *tmp, const char **reason )
{
    const bool dst_qd = dnd_session_is_qd ( dst );
    if ( dst_qd && dnd_session_is_qd ( src ) ) {
        const en_MZDSK_QD_RES q = plan_write_qd_pair ( it, src, dst );
        if ( q == MZDSK_QD_OK ) return MZDSK_RES_OK;
        *reason = panel_qd_res_reason ( q, dst->qd->lib_err );
        return MZDSK_RES_DSK_ERROR;
    }
    en_MZDSK_RES r = dnd_get_to_mzf ( src, it->src_index, tmp );
    if ( r != MZDSK_RES_OK ) return r;

    if ( it->action == DND_PLAN_ACT_REPLACE ) {
        if ( dst_qd ) {
            uint32_t index = 0;
            const en_MZDSK_QD_RES q = plan_qd_replace_index ( dst->qd, it, &index )
                                      ? panel_qd_replace_mzf ( dst->qd, index, tmp ) : MZDSK_QD_ERR_EXISTS;
            if ( q == MZDSK_QD_OK ) return MZDSK_RES_OK;
            *reason = panel_qd_res_reason ( q, dst->qd->lib_err );
            return MZDSK_RES_DSK_ERROR;
        }
        r = dnd_delete_conflict ( dst, tmp, it->cpm_user, NULL );
        return r == MZDSK_RES_OK ? dnd_put_mzf ( dst, tmp, it->cpm_user ) : r;
    }
    if ( it->action == DND_PLAN_ACT_RENAME ) {
        if ( !dst_qd && dst->detect_result.type != MZDSK_FS_FSMZ ) {
            return dnd_put_item_as ( dst, NULL, tmp, it->cpm_user, it->name83.name, it->name83.ext );
        }
        st_MZF_HEADER hdr;
        if ( !dnd_mzf_read_header ( tmp, &hdr ) ) return MZDSK_RES_DSK_ERROR;
        memcpy ( MZF_UINT8_FNAME ( hdr.fname ), it->mz_name, sizeof ( it->mz_name ) );
        if ( !dnd_mzf_write_header ( tmp, &hdr ) ) return MZDSK_RES_DSK_ERROR;
    }
    return dnd_put_mzf ( dst, tmp, it->cpm_user );
}


/**
 * @brief Přečte zapsanou položku z cíle zpět (tělo a údaje).
 * @param it        Položka.
 * @param dst       Cílová session.
 * @param list      Čerstvý výpis cíle.
 * @param tmp       Dočasný MZF (přepíše se).
 * @param[out] f    Údaje souboru v cíli.
 * @param[out] body Tělo (malloc); při neúspěchu beze změny.
 * @param[out] len  Délka těla.
 * @return false, když soubor v cíli není nebo nejde přečíst.
 */
static bool plan_read_back ( const st_DND_PLAN_ITEM *it, st_MZDISK_SESSION *dst, const st_PLAN_LIST *list,
                             const char *tmp, st_PLAN_FACTS *f, uint8_t **body, uint32_t *len )
{
    const int i = plan_list_find ( dst, list, &it->key );
    if ( i < 0 ) return false;
    const st_QD_FILE_HEADER *qd_hdr = NULL;
    bool locked = false;
    uint8_t user = 0;
    en_MZDSK_RES r;
    if ( list->fsmz ) {
        locked = list->fsmz->files[i].locked;
        r = panel_fsmz_get_file ( &dst->disc, &list->fsmz->files[i], tmp );
    } else if ( list->cpm ) {
        user = list->cpm->files[i].user;
        r = panel_cpm_get_file_mzf ( &dst->disc, &list->cpm->dpb, &list->cpm->files[i], tmp );
    } else if ( list->mrs ) {
        r = panel_mrs_get_file_mzf ( &list->mrs_fs->mrs_config, &list->mrs->files[i], tmp );
    } else {
        qd_hdr = &dst->qd->dir.entries[i].hdr;
        r = dnd_get_to_mzf ( dst, i, tmp );
    }
    st_MZF_HEADER hdr;
    if ( r != MZDSK_RES_OK || !plan_read_mzf ( tmp, &hdr, body, len ) ) return false;
    plan_facts ( dst, &hdr, qd_hdr, locked, user, f );
    return true;
}


/**
 * @brief Porovná zapsanou položku se zdrojem.
 *
 * Tělo musí souhlasit na celou délku zdroje; cíl smí být delší jen
 * o zaokrouhlení na záznam CP/M (128 B) nebo blok MRS (512 B); prázdný soubor
 * má na MRS celý jeden blok (fsmrs_write_file()). Údaje musí
 * souhlasit kromě těch, které plán označil za ztracené. Atributy v bitu 7
 * jména se u přejmenované položky v cíli FSMZ a Quick Disk neporovnávají:
 * jsou součástí jména a to hlídá klíč, podle kterého se soubor hledal.
 *
 * @param it   Položka.
 * @param src  Zdrojová session.
 * @param dst  Cílová session.
 * @param list Čerstvý výpis cíle.
 * @param tmp  Dočasný MZF (přepíše se).
 * @return true = soubor v cíli odpovídá zdroji.
 */
static bool plan_verify_item ( const st_DND_PLAN_ITEM *it, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
                               const st_PLAN_LIST *list, const char *tmp )
{
    st_PLAN_FACTS fs, fd;
    uint8_t *bs = NULL, *bd = NULL;
    uint32_t ls = 0, ld = 0;
    uint32_t unit = 1;
    if ( list->cpm ) unit = MZDSK_CPM_RECORD_SIZE;
    if ( list->mrs ) unit = FSMRS_SECTOR_SIZE;
    uint32_t allowed = it->loss;
    if ( it->action == DND_PLAN_ACT_RENAME && !list->cpm ) allowed |= DND_LOSS_ATTRS;
    const bool ok = plan_read_source ( src, it->src_index, tmp, &fs, &bs, &ls ) == MZDSK_RES_OK
                    && plan_read_back ( it, dst, list, tmp, &fd, &bd, &ld )
                    && ld >= ls && ( ld - ls < unit || ( list->mrs && ls == 0 && ld == unit ) ) && memcmp ( bs, bd, ls ) == 0
                    && ( plan_facts_diff ( &fs, &fd ) & ~allowed ) == 0;
    free ( bs );
    free ( bd );
    return ok;
}


/**
 * @brief Zjistí, zda plán přesouvá (a maže) soubor zdroje s daným indexem.
 * @param plan Plán.
 * @param idx  Index souboru ve zdroji.
 * @return true = nepřeskočená položka.
 */
static bool plan_moves_index ( const st_DND_PLAN *plan, int idx )
{
    for ( int k = 0; k < plan->count; k++ ) {
        if ( plan->items[k].src_index == idx ) return plan->items[k].action != DND_PLAN_ACT_SKIP;
    }
    return false;
}


/**
 * @brief Ověří, že z adresáře diskety zmizely právě přesunuté soubory.
 *
 * Porovnává data panelu (stav před mazáním) s čerstvým výpisem. FSMZ maže
 * podle jména: u dvou souborů stejného jména by jinak mohl zmizet ten
 * druhý, nepřenesený.
 *
 * @param plan Plán.
 * @param src  Zdrojová session s disketou, data panelu ještě nepřenačtená.
 * @return true = zůstaly všechny nepřesunuté soubory a žádný přesunutý.
 */
static bool plan_source_gone ( const st_DND_PLAN *plan, st_MZDISK_SESSION *src )
{
    st_PLAN_LIST now;
    if ( !plan_list_load ( src, &now ) ) return false;
    int before = 0;
    if ( now.fsmz ) before = src->fsmz_data.file_count;
    else if ( now.cpm ) before = src->cpm_data.file_count;
    else if ( now.mrs ) before = src->mrs_data.file_count;
    bool ok = true;
    for ( int i = 0; i < before && ok; i++ ) {
        bool found = false;
        for ( int j = 0; j < now.count && !found; j++ ) {
            if ( now.fsmz ) {
                found = now.fsmz->files[j].index == src->fsmz_data.files[i].index;
            } else if ( now.mrs ) {
                found = now.mrs->files[j].index == src->mrs_data.files[i].index;
            } else {
                const st_MZDSK_CPM_FILE_INFO_EX *b = &src->cpm_data.files[i];
                st_MZDSK_CPM_FILE_INFO_EX a = now.cpm->files[j];
                cpm_names_sanitize ( &a );
                found = a.user == b->user && strcmp ( a.filename, b->filename ) == 0
                        && strcmp ( a.extension, b->extension ) == 0;
            }
        }
        ok = ( found != plan_moves_index ( plan, i ) );
    }
    plan_list_free ( &now );
    return ok;
}


/**
 * @brief Smaže přesunuté soubory ze zdroje.
 * @param plan        Plán.
 * @param src         Zdrojová session.
 * @param dst         Cílová session (jen pro testovací háček).
 * @param[out] bad    Položka, u které mazání selhalo; jinak beze změny.
 * @param[out] reason Důvod chyby (msgid), jinak beze změny.
 * @return MZDSK_RES_OK, nebo chyba (zdroj může být změněný, vrátí ho záloha).
 */
static en_MZDSK_RES plan_delete_source ( const st_DND_PLAN *plan, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
                                         const st_DND_PLAN_ITEM **bad, const char **reason )
{
    if ( dnd_session_is_qd ( src ) ) {
        /* všechny soubory jednou úpravou, jejíž výsledek ověří model */
        uint32_t idx[DND_MAX_FILES];
        uint32_t n = 0;
        for ( int k = 0; k < plan->count; k++ ) {
            if ( plan->items[k].action != DND_PLAN_ACT_SKIP ) idx[n++] = (uint32_t) plan->items[k].src_index;
        }
        const en_MZDSK_QD_RES q = mzdsk_qd_delete ( src->qd, idx, n );
        if ( q == MZDSK_QD_OK ) return MZDSK_RES_OK;
        *reason = panel_qd_res_reason ( q, src->qd->lib_err );
        return MZDSK_RES_DSK_ERROR;
    }
    int n = 0;
    for ( int k = 0; k < plan->count; k++ ) {
        const st_DND_PLAN_ITEM *it = &plan->items[k];
        if ( it->action == DND_PLAN_ACT_SKIP ) continue;
        const bool hook_ok = !g_plan_test_cb || g_plan_test_cb ( DND_PLAN_TEST_DELETE, n, src, dst );
        n++;
        const en_MZDSK_RES r = hook_ok ? dnd_delete_file ( src, it->src_index ) : MZDSK_RES_DSK_ERROR;
        if ( r != MZDSK_RES_OK ) {
            *bad = it;
            return r;
        }
    }
    if ( !plan_source_gone ( plan, src ) ) {
        *reason = PLAN_DELETE_REASON;
        return MZDSK_RES_DSK_ERROR;
    }
    return MZDSK_RES_OK;
}


/**
 * @brief Zápis všech položek, zpětné čtení a smazání zdroje; zálohy obou stran drží volající.
 * @param plan        Plán.
 * @param src         Zdrojová session.
 * @param dst         Cílová session.
 * @param[out] bad    Položka s chybou, jinak beze změny.
 * @param[out] reason Důvod chyby (msgid), jinak beze změny.
 * @return MZDSK_RES_OK, nebo chyba (obě okna musí vrátit volající).
 */
static en_MZDSK_RES plan_run ( const st_DND_PLAN *plan, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
                               const st_DND_PLAN_ITEM **bad, const char **reason )
{
    char tmp[512];
    if ( !dnd_make_temp_mzf ( tmp, sizeof ( tmp ) ) ) return MZDSK_RES_DSK_ERROR;
    en_MZDSK_RES r = MZDSK_RES_OK;
    for ( int k = 0; k < plan->count && r == MZDSK_RES_OK; k++ ) {
        if ( plan->items[k].action == DND_PLAN_ACT_SKIP ) continue;
        r = plan_write_item ( &plan->items[k], src, dst, tmp, reason );
        if ( r != MZDSK_RES_OK ) *bad = &plan->items[k];
    }
    if ( r == MZDSK_RES_OK && g_plan_test_cb && !g_plan_test_cb ( DND_PLAN_TEST_WRITTEN, 0, src, dst ) ) {
        r = MZDSK_RES_DSK_ERROR;
    }
    /* zpětné čtení až po všech zápisech: pozdější zápis nesmí poškodit dřívější soubor */
    if ( r == MZDSK_RES_OK ) {
        st_PLAN_LIST list;
        if ( !plan_list_load ( dst, &list ) ) r = MZDSK_RES_DSK_ERROR;
        for ( int k = 0; k < plan->count && r == MZDSK_RES_OK; k++ ) {
            if ( plan->items[k].action == DND_PLAN_ACT_SKIP ) continue;
            if ( !plan_verify_item ( &plan->items[k], src, dst, &list, tmp ) ) {
                r = MZDSK_RES_DSK_ERROR;
                *bad = &plan->items[k];
                *reason = PLAN_VERIFY_REASON;
            }
        }
        plan_list_free ( &list );
    }
    remove ( tmp );
    if ( r == MZDSK_RES_OK && !plan->copy ) r = plan_delete_source ( plan, src, dst, bad, reason );
    return r;
}


/**
 * @brief Tělo dnd_plan_execute() nad připraveným plánem, bez uvolnění plánu.
 * @param plan         Plán bez nezodpovězeného dotazu.
 * @param err_msg      Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return Viz dnd_plan_execute().
 */
static en_MZDSK_RES plan_execute ( const st_DND_PLAN *plan, char *err_msg, size_t err_msg_size )
{
    st_MZDISK_SESSION *src = dnd_session_by_id ( plan->src_id );
    st_MZDISK_SESSION *dst = dnd_session_by_id ( plan->dst_id );
    if ( !dst ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Target session is no longer available" );
        return MZDSK_RES_INVALID_PARAM;
    }
    if ( !src ) return dnd_refuse_drop ( dst, DND_SOURCE_CHANGED_REASON, err_msg, err_msg_size );
    if ( mzdisk_session_is_busy ( src ) || mzdisk_session_is_busy ( dst ) ) {
        return dnd_refuse_drop ( dst, PANEL_DIR_BUSY_ACTION_TIP, err_msg, err_msg_size );
    }
    if ( !plan_print_matches ( src, &plan->src_print ) ) {
        return dnd_refuse_drop ( dst, DND_SOURCE_CHANGED_REASON, err_msg, err_msg_size );
    }
    if ( !plan_print_matches ( dst, &plan->dst_print ) ) {
        return dnd_refuse_drop ( dst, DND_TARGET_CHANGED_REASON, err_msg, err_msg_size );
    }

    dnd_qd_reason_reset ();
    const st_DND_PLAN_ITEM *refused = plan_refused ( plan );
    if ( refused ) {
        return plan_report_failure ( dst, plan, refused, MZDSK_RES_INVALID_PARAM, refused->refuse, err_msg, err_msg_size );
    }
    int written = 0;
    for ( int k = 0; k < plan->count; k++ ) {
        if ( plan->items[k].action == DND_PLAN_ACT_UNRESOLVED ) {
            /* Rename nenašel volné jméno */
            return plan_report_failure ( dst, plan, &plan->items[k], MZDSK_RES_FILE_EXISTS, NULL, err_msg, err_msg_size );
        }
        if ( plan->items[k].action != DND_PLAN_ACT_SKIP ) written++;
    }

    if ( written > 0 ) {
        const st_DND_PLAN_ITEM *bad = NULL;
        const char *reason = NULL;
        st_PLAN_SIDE bs, bd;
        memset ( &bd, 0, sizeof ( bd ) );
        en_MZDSK_RES r = plan_side_begin ( src, &bs );
        if ( r == MZDSK_RES_OK ) r = plan_side_begin ( dst, &bd );
        if ( r == MZDSK_RES_OK ) r = plan_run ( plan, src, dst, &bad, &reason );
        const bool ok = ( r == MZDSK_RES_OK );
        plan_side_end ( dst, &bd, ok );
        plan_side_end ( src, &bs, ok && !plan->copy );
        if ( !ok ) return plan_report_failure ( dst, plan, bad, r, reason, err_msg, err_msg_size );
        mzdisk_session_note_write ( dst );
        mzdisk_session_reload_panels ( dst );
        if ( !plan->copy ) {
            mzdisk_session_note_write ( src );
            mzdisk_session_reload_panels ( src );
        }
    }

    const char *action = plan->copy ? N_ ( "DnD Copy" ) : N_ ( "DnD Move" );
    const int n = ( plan->count == 1 ) ? -1 : plan->count;
    mzdisk_session_set_last_op_count ( dst, LAST_OP_OK, action, -1, n, n );
    if ( written > 0 && !plan->copy ) mzdisk_session_set_last_op_count ( src, LAST_OP_OK, action, -1, n, n );
    return MZDSK_RES_OK;
}


en_MZDSK_RES dnd_plan_execute ( st_DND_PLAN *plan, char *err_msg, size_t err_msg_size )
{
    if ( err_msg && err_msg_size > 0 ) err_msg[0] = '\0';
    en_MZDSK_RES r = MZDSK_RES_INVALID_PARAM;
    if ( plan && plan->active && dnd_plan_next_question ( plan ) == DND_PLAN_Q_NONE ) {
        r = plan_execute ( plan, err_msg, err_msg_size );
    } else if ( err_msg ) {
        snprintf ( err_msg, err_msg_size, "The move is not ready" );
    }
    dnd_plan_cancel ( plan );
    return r;
}


void dnd_plan_test_hook ( dnd_plan_test_cb_t cb )
{
    g_plan_test_cb = cb;
}
