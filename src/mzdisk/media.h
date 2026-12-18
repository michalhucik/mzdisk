/**
 * @file media.h
 * @brief Druh média okna (session) mzdisk GUI: žádné, disketa DSK nebo Quick Disk.
 *
 * Vedle druhu média i výsledek kontroly cílové cesty výstupu (en_MZDISK_TARGET),
 * který potřebují session, dialogy i panely Quick Disku.
 *
 * Samostatná hlavička bez závislostí, aby ji šlo vložit do čisté logiky
 * rámu (app_frame.h, test linkovaný jen s app_frame.c) i do modelu session
 * (disk_session.h) bez vkládání knihoven disku.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_MEDIA_H
#define MZDISK_MEDIA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Druh média načteného v okně.
 *
 * Hodnotu drží st_MZDISK_SESSION::media. Invarianty session:
 * `has_disk == ( media == MZDISK_MEDIA_DSK )` a `qd != NULL` právě když
 * `media == MZDISK_MEDIA_QD`.
 */
typedef enum en_MZDISK_MEDIA {
    MZDISK_MEDIA_EMPTY = 0,     /**< Okno bez média (prázdný stav s logem a nedávnými soubory). */
    MZDISK_MEDIA_DSK,           /**< Disketa v kontejneru Extended CPC DSK (st_MZDSK_DISC, panely FSMZ, CP/M, MRS). */
    MZDISK_MEDIA_QD             /**< Obraz Quick Disku QDF nebo MZQ (st_MZDSK_QD_DOC). */
} en_MZDISK_MEDIA;


/**
 * @brief Výsledek kontroly cíle zápisu proti otevřeným oknům (mzdisk_session_check_target()).
 *
 * Žádný výstup (Save Copy As, Convert copy, Get, export MZT) nesmí přepsat
 * soubor, se kterým některé okno pracuje (rozhodnutí RB7 v
 * devdocs/quick-disk/plan-etapa-b.md). Save As a New Disk smějí přepsat jen
 * soubor vlastního okna (bug 2026-12-16-007), New Disk navíc jen tehdy, když
 * okno nemá neuložené změny (bug 2026-12-17-001). Důvod pro uživatele dává
 * mzdisk_dlg_target_reason().
 */
typedef enum en_MZDISK_TARGET {
    MZDISK_TARGET_OK = 0,           /**< Cíl není soubor žádného okna (nebo zatím neexistuje); smí se zapsat. */
    MZDISK_TARGET_IS_SOURCE,        /**< Cíl je soubor okna, ze kterého se zapisuje; Save As ho povolí. */
    MZDISK_TARGET_OPEN_ELSEWHERE,   /**< Cíl je soubor otevřený v jiném okně (DSK nebo Quick Disk). */
    MZDISK_TARGET_UNSAVED           /**< Jen New Disk: cíl je soubor okna, které nový disk nahradí, a to okno má neuložené změny. */
} en_MZDISK_TARGET;


/**
 * @brief Kontrola cíle zápisu pro panely disket (dodává ji rám aplikace).
 *
 * Panel tak nepotřebuje správce session. Volá se těsně před každým zápisem
 * do souboru v počítači.
 *
 * @param session_id Okno, ze kterého se zapisuje.
 * @param path       Cílová cesta (UTF-8).
 * @return Výsledek mzdisk_session_check_target().
 */
typedef en_MZDISK_TARGET ( *mzdisk_target_check_cb ) ( uint64_t session_id, const char *path );



#ifdef __cplusplus
}
#endif

#endif /* MZDISK_MEDIA_H */
