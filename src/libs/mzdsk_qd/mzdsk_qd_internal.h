/**
 * @file   mzdsk_qd_internal.h
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Interní rozhraní modelu Quick Disku: úprava na kopii obrazu a ověření výsledku.
 *
 * Sdílejí ho jen zdroje knihovny mzdsk_qd (`mzdsk_qd_ops.c`,
 * `mzdsk_qd_rebuild.c`, `mzdsk_qd_recover.c`, `mzdsk_qd_xchg.c`,
 * `mzdsk_qd_expert.c`); CLI, GUI ani testy ho nepoužívají. Implementace je
 * v `mzdsk_qd_ops.c`, postup úpravy popisuje hlavička tamtéž.
 *
 * @par Changelog:
 * - 2026-12-16: první verze (mzdsk_qd 1.6.0), vyčleněno z mzdsk_qd_ops.c
 * - 2026-12-16: mzdsk_qd 1.7.0: mzdsk_qd_name_valid(), mzdsk_qd_mzf_header_encode()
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

#ifndef MZDSK_QD_INTERNAL_H
#define MZDSK_QD_INTERNAL_H

#include "mzdsk_qd.h"


/** @brief Hodnota v st_MZDSK_QD_EXPECT::map pro cílový soubor (nová nebo změněná hlavička). */
#define MZDSK_QD_MAP_TARGET UINT32_MAX

/** @brief Konec oblasti v st_MZDSK_QD_EXPECT, který znamená "do konce obrazu" (i prodlouženého). */
#define MZDSK_QD_RANGE_END UINT32_MAX

/** @brief Nejvíc oblastí, ve kterých se bajty smějí změnit. */
#define MZDSK_QD_RANGES_MAX 2


/**
 * @brief Očekávaný výsledek úpravy pro ověření v mzdsk_qd_commit().
 *
 * Invarianty: `map` má `n_entries` položek (smí být NULL jen při 0);
 * nejvýš jedna položka je MZDSK_QD_MAP_TARGET a pak `target_hdr` ukazuje na
 * 64 B; `n_ranges` <= MZDSK_QD_RANGES_MAX. Ukazatele patří volajícímu
 * a platí po dobu ověření.
 */
typedef struct st_MZDSK_QD_EXPECT {
    en_QD_FORMAT format;                    /**< očekávaný formát obrazu */
    bool clean;                             /**< true = výsledek musí být čistý; false = nenaformátovaný obraz (stopa samé nuly, nečistý) */
    uint32_t n_entries;                     /**< očekávaný počet souborů */
    const uint32_t *map;                    /**< pro každý nový soubor index souboru v původním dokumentu, nebo MZDSK_QD_MAP_TARGET */
    const uint8_t *target_hdr;              /**< očekávaných 64 B hlavičky cíle */
    const uint8_t *target_body;             /**< očekávané tělo cíle (smí být NULL jen při délce 0) */
    uint32_t target_len;                    /**< délka těla cíle */
    uint16_t target_flags;                  /**< očekávané příznaky QD_DIR_F_* cíle */
    bool cmp_bytes;                         /**< true = bajty mimo `range_*` musí zůstat stejné */
    bool size_may_grow;                     /**< true = obraz se smí prodloužit (jen v oblasti do konce); zkrátit se s `cmp_bytes` nesmí nikdy */
    uint32_t n_ranges;                      /**< počet oblastí, ve kterých se bajty smějí změnit */
    uint32_t range_a[MZDSK_QD_RANGES_MAX];  /**< začátek oblasti (offset v obrazu) */
    uint32_t range_b[MZDSK_QD_RANGES_MAX];  /**< první bajt za oblastí, nebo MZDSK_QD_RANGE_END */
} st_MZDSK_QD_EXPECT;


/**
 * @brief Převezme nastavený testovací háček pro právě začínající úpravu a háček vypne.
 *
 * Volá se na začátku každé veřejné úpravy, ještě před kontrolami. Háček tak
 * vydrží nejvýš do příští úpravy, i když skončí dřív než volání knihovny
 * (NOT_CLEAN, chybný argument), a nemůže zasáhnout pozdější test
 * (mzdsk_qd_test_corrupt_after_op()).
 */
extern void mzdsk_qd_test_hook_take ( void );


/**
 * @brief Uplatní háček převzatý úpravou na pracovní kopii (jen když nějaký je) a zahodí ho.
 * @param work Pracovní kopie po úspěšném volání knihovny qd, před rozborem a ověřením.
 */
extern void mzdsk_qd_test_hook_apply ( st_QD_IMAGE *work );


/**
 * @brief Zjistí, zda jde jméno zapsat jako nové jméno souboru: aspoň jeden znak a zakončení 0Dh.
 * @param name Jméno, MZDSK_QD_NAME_SIZE bajtů; NULL = neplatné.
 * @return true = platné.
 */
extern bool mzdsk_qd_name_valid ( const uint8_t *name );


/**
 * @brief Převede hlavičku MZF na 128 B souboru (pole uint16 little-endian nezávisle na endianitě hostitele).
 * @param hdr Hlavička s poli v pořadí hostitele.
 * @param out Výstup, MZF_HEADER_SIZE bajtů.
 */
extern void mzdsk_qd_mzf_header_encode ( const st_MZF_HEADER *hdr, uint8_t *out );


/**
 * @brief Offset stopy v obrazu (QDF: za 16 B hlavičkou, MZQ: 0).
 * @param img Obraz.
 * @return Offset.
 */
extern uint32_t mzdsk_qd_track_base ( const st_QD_IMAGE *img );


/**
 * @brief Najde v dokumentu surové bajty hlavičky a těla souboru.
 *
 * @param doc Dokument s platným výpisem.
 * @param i Pořadí souboru.
 * @param hdr Výstup: 64 B hlavičky v obrazu.
 * @param body Výstup: data těla v obrazu.
 * @param blen Výstup: délka těla.
 * @return true = soubor má hlavičku i tělo; false = index mimo výpis, blok
 *         hlavičky není hlavička nebo tělo chybí.
 * @note Ukazatele míří do `doc->img.data` a platí do jeho změny.
 */
extern bool mzdsk_qd_entry_raw ( const st_MZDSK_QD_DOC *doc, uint32_t i, const uint8_t **hdr,
                                 const uint8_t **body, uint32_t *blen );


/**
 * @brief Převede chybu knihovny qd z úpravy na výsledek modelu.
 *
 * QD_ERROR_EXISTS = MZDSK_QD_ERR_EXISTS, QD_ERROR_NOT_FOUND =
 * MZDSK_QD_ERR_INDEX; ostatní = MZDSK_QD_ERR_LIB a kód se uloží do `lib_err`.
 *
 * @param doc Dokument (jen `lib_err` se smí změnit).
 * @param err Chyba knihovny (ne QD_OK).
 * @return Výsledek modelu.
 */
extern en_MZDSK_QD_RES mzdsk_qd_lib_fail ( st_MZDSK_QD_DOC *doc, en_QD_ERROR err );


/**
 * @brief Vytvoří pracovní kopii obrazu dokumentu.
 * @param doc Dokument s daty.
 * @param work Výstup; při chybě vynulovaný.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_LIB s `lib_err` (alokace).
 */
extern en_MZDSK_QD_RES mzdsk_qd_work_copy ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work );


/**
 * @brief Vynuluje na pracovní kopii MZQ řadu 0FFh, která sahá do konce souboru (pravidlo R-L).
 *
 * Volá se před qd_dir_delete(): ta zbytek proudu za soubory posune dolů
 * a doplní za něj nuly, takže by řada přestala sahat na konec a výsledek by
 * nebyl čistý. Bajty bloků ani jiné bajty mimo ně se nemění; QDF a MZQ bez
 * řady zůstanou beze změny.
 *
 * @param doc Čistý dokument.
 * @param work Dosud neupravená kopie jeho obrazu (mzdsk_qd_work_copy()).
 */
extern void mzdsk_qd_clear_ff_tail ( const st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work );


/**
 * @brief Nastaví v očekávání oblast bloku s počtem (jeho hodnota a u QDF CRC se při změně počtu mění).
 * @param exp Očekávání s volným místem v `range_*`.
 * @param doc Původní dokument s platným výpisem.
 */
extern void mzdsk_qd_expect_count_range ( st_MZDSK_QD_EXPECT *exp, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Dokončí úpravu: rozebere kopii, ověří ji a při úspěchu jí nahradí obsah dokumentu.
 *
 * Před rozborem uplatní testovací háček (mzdsk_qd_test_corrupt_after_op()).
 *
 * @param doc Dokument.
 * @param work Upravená kopie; funkce ji vždy převezme (při chybě uvolní).
 * @param exp Očekávání.
 * @param revision Revize dokumentu po úspěchu.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_VERIFY; MZDSK_QD_ERR_LIB s `lib_err`
 *         (rozbor kopie selhal, nedostatek paměti).
 * @post Při chybě je dokument beze změny (kromě `lib_err` při MZDSK_QD_ERR_LIB)
 *       a `work` je uvolněná; při úspěchu je `work` prázdná.
 */
extern en_MZDSK_QD_RES mzdsk_qd_commit ( st_MZDSK_QD_DOC *doc, st_QD_IMAGE *work, const st_MZDSK_QD_EXPECT *exp,
                                         uint32_t revision );


#endif /* MZDSK_QD_INTERNAL_H */
