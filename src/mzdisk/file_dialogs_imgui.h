/**
 * @file file_dialogs_imgui.h
 * @brief Správa souborových dialogů ImGuiFileDialog (IGFD) na úrovni rámu okna (C++).
 *
 * IGFD je singleton: najednou je otevřený nejvýš jeden dialog a kreslí ho
 * jen kód, který volá Display() se shodným klíčem. Dialogy panelů (Get
 * a Put v Boot Sector, CP/M, FSMZ a MRS) kreslí jen jejich panel, takže
 * po přepnutí panelu by otevřený dialog osiřel a blokoval otevření
 * jiného (M7 dávky D6). Rozpoznání klíče je čistá logika v app_frame.c
 * (mzdisk_frame_dialog_key_is_panel()), tady je jen volání IGFD.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_FILE_DIALOGS_IMGUI_H
#define MZDISK_FILE_DIALOGS_IMGUI_H

#include <stdbool.h>
#include <stdint.h>


/**
 * @brief Zavře otevřený souborový dialog panelu session (po přepnutí panelu, M7 D6).
 *
 * Vezme klíč otevřeného dialogu (ImGuiFileDialog::GetOpenedKey()) a zavře
 * ho (Close()), jen když patří panelu session @p session_id
 * (mzdisk_frame_dialog_key_is_panel()). Dialogy rámu (Open, Save As)
 * a okna Raw I/O ani dialogy jiné session nezavírá.
 *
 * @param session_id Id session, jejíž panel se přepnul.
 * @return true = dialog panelu session byl otevřený a zavřel se; false = nic.
 * @pre UI vlákno.
 * @post Při true: ImGuiFileDialog::Instance()->IsOpened() == false.
 * @note Vedlejší efekt: zavření dialogu bez výsledku (jako Cancel); panel
 *       ho otevře znovu jen novou akcí uživatele.
 */
bool mzdisk_file_dialogs_close_panel ( uint64_t session_id );


#ifdef __cplusplus
#include <map>
#include <string>

extern "C" {
#include "config.h"
}

/**
 * @brief Výsledný výběr dialogu Put z vybraných řádků a jména v poli File Name (čistá logika).
 *
 * IGFD vrací ve výběru (GetSelection()) jen řádky vybrané v seznamu; jméno
 * napsané do pole File Name do něj nepřidá (bug 2026-12-15-002). Pravidla:
 * - prázdné pole: výběr beze změny;
 * - žádný vybraný řádek: napsané jméno;
 * - v poli text "N files Selected" s N rovným počtu vybraných řádků (IGFD ho tam dá
 *   při výběru víc řádků): výběr beze změny; "0 files Selected" po odznačení posledního
 *   řádku dávala starší kopie IGFD, dnešní pole vymaže, kontrola zůstává jako pojistka;
 * - jeden vybraný řádek a v poli jeho jméno: výběr beze změny;
 * - jinak (uživatel jméno přepsal, i přes výběr víc řádků): napsané jméno.
 *
 * Pravidlo "jiné jméno = přepsané" platí díky opravám v kopii IGFD (z emulátoru
 * mz800new bd88c85a8, původně mzdisk a4cf69c): po odznačení řádku nese pole jméno
 * zbylého řádku, bez výběru je prázdné (m_RemoveFileNameInSelection()), a změna složky
 * výběr smaže (OpenCurrentPath()), viz IGFD_ORIGIN.md.
 *
 * @param selection  Výběr z GetSelection() (jméno souboru -> úplná cesta).
 * @param typed_name Obsah pole File Name (GetCurrentFileName()); smí obsahovat cestu.
 * @param typed_path Úplná cesta napsaného jména (GetFilePathName()).
 * @return Mapa jméno souboru -> úplná cesta; jméno napsané s cestou má jako klíč
 *         jen část za posledním '/' nebo '\'. Existenci souboru neověřuje
 *         (nečitelný soubor ohlásí až Put).
 */
std::map<std::string, std::string> mzdisk_file_dialog_pick ( const std::map<std::string, std::string> &selection,
                                                             const std::string &typed_name,
                                                             const std::string &typed_path );


/**
 * @brief Výběr právě potvrzeného dialogu IGFD pro Put včetně napsaného jména.
 *
 * mzdisk_file_dialog_pick() nad GetSelection(), GetCurrentFileName()
 * a GetFilePathName() singletonu IGFD.
 *
 * @return Mapa jméno souboru -> úplná cesta; prázdná, když není nic vybráno ani napsáno.
 * @pre UI vlákno, volat po IsOk() a před Close() dialogu.
 */
std::map<std::string, std::string> mzdisk_file_dialog_selection ( void );


/**
 * @brief Vykreslí souborový dialog IGFD nad oknem, ke kterému patří.
 *
 * Při každém otevření ho postaví na střed okna hostitele (bug 2026-12-17-017): dřív se poprvé otevřel uprostřed
 * hlavního okna, i když patřil odpojenému oknu s jiným diskem. Zavřený dialog nedělá nic, zadaná poloha
 * tak nepřipadne jinému oknu. Dál smí uživatel dialog přesunout; velikost se pamatuje v rozvržení ImGui.
 *
 * @param key  Klíč dialogu z OpenDialog().
 * @param host Jméno okna ImGui hostitele pro dialog kreslený mimo okna; NULL = kořen okna, ve kterém se kreslí.
 *             Okno, které není (nebo se tento snímek nekreslilo), nahradí hlavní okno.
 * @return true = uživatel dialog uzavřel, volající si přečte IsOk() a zavolá Close().
 * @pre UI vlákno, uvnitř snímku ImGui; dialog s vlastním oknem systému jen nad tím oknem, které ho kreslí, nebo
 *      nad hostitelem (jinak ho okno hostitele zakryje, bug 2026-12-17-016).
 */
bool mzdisk_file_dialog_display ( const std::string &key, const char *host );


/**
 * @brief Otevře souborový dialog uložení jednoho souboru (potvrzení přepisu, adresář z konfigurace).
 * @param key     Klíč dialogu ("<Předpona>Dlg-<id>", předpona v app_frame.c).
 * @param title   Přeložený titulek.
 * @param filters Filtr IGFD (".qdf", ".bin,((.*))").
 * @param name    Navržené jméno souboru (UTF-8).
 * @param cfg     Konfigurace (`last_open_dir`).
 * @pre UI vlákno; jiný dialog IGFD není otevřený (jinak se nový neotevře).
 */
void mzdisk_file_dialog_open_save ( const std::string &key, const char *title, const char *filters, const char *name,
                                    const st_MZDISK_CONFIG *cfg );


/**
 * @brief Vykreslí dialog otevřený mzdisk_file_dialog_open_save() a převezme jeho výsledek.
 *
 * Po potvrzení zapamatuje adresář dialogu (`last_open_dir`) a uloží
 * konfiguraci; po potvrzení i zrušení dialog zavře.
 *
 * @param key  Klíč dialogu.
 * @param cfg  Konfigurace.
 * @param path Výstup: cesta (UTF-8) při návratu 1.
 * @return 1 = potvrzeno, 0 = zrušeno, -1 = čeká nebo dialog s klíčem není otevřený.
 * @pre UI vlákno, uvnitř okna.
 */
int mzdisk_file_dialog_poll_save ( const std::string &key, st_MZDISK_CONFIG *cfg, std::string *path );
#endif


#endif /* MZDISK_FILE_DIALOGS_IMGUI_H */
