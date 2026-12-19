/**
 * @file panel_dir_imgui.h
 * @brief Sdílený render vzoru adresáře (klávesy, klik do řádku, sloupec detailu, souhrnný řádek, pruh zaneprázdnění).
 *
 * Tenká zobrazovací vrstva nad modelem panel_dir.h, kterou sdílejí panely
 * adresáře souborových systémů (od dávky D3 CP/M, FSMZ a MRS následují).
 * Rozměry se zadávají v logických px přes ui_px(), barvy jen z tokenů uikit.
 * Funkce se volají uvnitř okna (nebo dětského okna) panelu mezi
 * ImGui::NewFrame() a ImGui::Render().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_DIR_IMGUI_H
#define MZDISK_PANEL_DIR_IMGUI_H

#include "libs/imgui/imgui.h"
#include "panels/panel_dir.h"
#include "libs/uikit/ui_tokens.h"
#include "i18n.h"


/** @brief Výška souhrnného řádku pod tabulkou adresáře (logické px). */
#define PANEL_DIR_SUMMARY_H 24.0f


/**
 * @brief Svislá mezera mezi spodní hranou lišty panelu a jeho tělem (logické px).
 *
 * Jedna hodnota pro všechny panely s lištou: Hexdump, Boot Sector,
 * Geometry (ruling závěrečné opravné vlny D5) i adresáře CP/M, FSMZ a MRS
 * (rozhodnutí D6 "16 px všude", dříve 8 px z ItemSpacing); 16 px =
 * UI_GROUP_GAP uikit. Pruh zaneprázdnění adresáře stojí až pod mezerou.
 * Volá se jako ui_gap ( PANEL_TOOLBAR_BODY_GAP ) hned po ui_toolbar_end():
 * ui_gap() měří od spodní hrany posledního řádku, takže mezera nezávisí
 * na ItemSpacing okna.
 */
#define PANEL_TOOLBAR_BODY_GAP UI_GROUP_GAP


/**
 * @brief Výsledek klávesové zkratky adresáře v jednom snímku.
 */
typedef enum en_PANEL_DIR_KEY {
    PANEL_DIR_KEY_NONE = 0,     /**< Žádná zkratka (nebo jsou zkratky v tomto stavu zakázané). */
    PANEL_DIR_KEY_DELETE,       /**< Delete: smazat vybrané soubory (s potvrzením). */
    PANEL_DIR_KEY_RENAME,       /**< F2: přejmenovat jediný vybraný soubor. */
    PANEL_DIR_KEY_SELECT_ALL    /**< Ctrl+A: vybrat všechny zobrazené soubory. */
} en_PANEL_DIR_KEY;


/**
 * @brief Společná brána klávesových zkratek panelů (adresář, Block Map, tabulka stop Geometry).
 *
 * Zkratky panelu smí reagovat, jen když není aktivní žádný prvek
 * (ImGui::IsAnyItemActive(), např. pole filtru), ImGui nechce textový vstup
 * (io.WantTextInput), nečeká ani není otevřený modál vrstvy dialogů
 * (mzdisk_dlg_modal_busy()), není otevřený žádný popup (kontextové menu,
 * combo) a aktuální okno má fokus podle `focus_flags`. Jediná kopie
 * pravidel D3 (nález M2 finálního review D4).
 *
 * @param focus_flags Rozsah fokusu pro ImGui::IsWindowFocused(): adresář
 *                    a Block Map ImGuiFocusedFlags_RootAndChildWindows
 *                    (volá se v okně panelu, fokus smí mít i dětské okno nebo
 *                    kořen), tabulka stop Geometry ImGuiFocusedFlags_ChildWindows
 *                    (volá se v dětském okně tabulky, fokus musí být v něm).
 * @return true = zkratky smí reagovat; false = ne.
 * @pre Volá se uvnitř okna (mezi Begin a End) po NewFrame.
 * @post Nemění stav ImGui (jen čte fokus, aktivní prvek a popupy).
 */
bool panel_keys_allowed ( ImGuiFocusedFlags focus_flags );


/**
 * @brief Část brány panel_keys_allowed() bez aktivního prvku a textového vstupu: modál, popup a fokus okna.
 *
 * Vrací true, když nečeká ani není otevřený modál vrstvy dialogů
 * (mzdisk_dlg_modal_busy()), není otevřený žádný popup a aktuální okno má
 * fokus podle `focus_flags`. Panel podle ní pozná přerušení (jiné okno,
 * modál, nabídka), které na rozdíl od krátce aktivního prvku (stisk tlačítka
 * lišty klávesou) ruší záměr uživatele s kurzorem navigace.
 *
 * @param focus_flags Rozsah fokusu pro ImGui::IsWindowFocused(), jako u panel_keys_allowed().
 * @return true = okno má fokus a nic ho nepřekrývá; false = ne.
 * @pre Volá se uvnitř okna (mezi Begin a End) po NewFrame.
 * @post Nemění stav ImGui.
 */
bool panel_keys_focus_ok ( ImGuiFocusedFlags focus_flags );


/**
 * @brief Přivlastní panelu klávesy, které obsluhuje sám, aby je nevzala klávesová navigace ImGui.
 *
 * Prvky panelu s vlastní obsluhou kláves mají ImGuiItemFlags_NoNav. Bez položky
 * navigace (po přepnutí panelu, bez kliknutí) by šipka spustila pohyb navigace
 * ImGui a ta jako náhradu vezme první navigovatelný prvek okna, tlačítko lišty
 * (uikit uw_drop_nav_fallback() zahazuje náhradu jen u výchozího fokusu, ne
 * u pohybu); Enter by pak patřil navigaci, ne panelu (bug 2026-12-16-003).
 * Navigace ImGui čte šipky a Enter jen bez vlastníka (ImGuiKeyOwner_NoOwner),
 * proto stačí klávesy každý snímek přivlastnit (ImGui::SetKeyOwner()).
 * Vlastnictví platí od dalšího snímku a samo zaniká, když se volání přestane
 * opakovat (imgui.cpp UpdateKeyboardInputs()).
 *
 * Nic nepřivlastní, když je vidět kurzor navigace (io.NavVisible, např. po Tab
 * na prvek lišty): tam klávesy dál patří navigaci. Volající proto přivlastní
 * všechny klávesy, kterými navigace hýbe (i ty, které sám nepoužívá), a při
 * objevení panelu schová kurzor, který zůstal z jiného panelu
 * (ImGui::SetNavCursorVisible()); jinak by se do tohoto stavu dostal bez Tabu.
 * NavUpdate běží v NewFrame před kreslením panelu: klávesa stisknutá ve
 * snímku prvního volání patří ještě navigaci.
 *
 * @param owner_id Vlastník (ID z ImGui::GetID() v okně panelu, nenulové).
 * @param keys     Klávesy, které panel obsluhuje.
 * @param n        Počet kláves.
 * @pre Volá se uvnitř okna panelu po NewFrame, jen když panel_keys_allowed() vrátil true.
 * @post Panel čte klávesy dál přes ImGui::IsKeyPressed() (vlastník Any projde, zámek se nenastavuje).
 */
void panel_keys_claim ( ImGuiID owner_id, const ImGuiKey *keys, int n );


/**
 * @brief Vezme navigaci ImGui všechny klávesy, kterými hýbe prvky, dokud má panel fokus (bugy 2026-12-16-003 a 2026-12-17-024).
 *
 * Bez toho by šipka po přepnutí panelu klávesou přenesla navigaci na tlačítko lišty a Enter by ho stiskl.
 * Přivlastní šipky, PgUp, PgDn, Home a End, s @p confirm i Tab, Enter a Esc (panel_keys_claim()). Když se panel
 * k fokusu právě vrátil (objevení, zavření modálu nebo nabídky), schová kurzor navigace, který zůstal odjinud;
 * kurzor zobrazený Tabem uvnitř panelu zůstane a klávesy pak patří navigaci.
 *
 * @param str_id  Identifikátor panelu, jedinečný v aktuálním okně (nese vlastnictví i číslo posledního snímku s fokusem).
 * @param confirm true = i Tab, Enter a Esc.
 * @return Totéž co panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ).
 * @pre Uvnitř okna panelu, jednou za snímek.
 */
bool panel_keys_claim_nav ( const char *str_id, bool confirm );


/**
 * @brief Příznaky Selectable, který kryje celý řádek tabulky.
 *
 * Bez NoPadWithHalfSpacing by plocha řádku přesahovala o polovinu ItemSpacing do sousedního a klik u spodní hrany
 * by vybral řádek pod ním (bug 2026-12-17-025). Vyžaduje imgui_internal.h.
 */
#define PANEL_ROW_SELECTABLE_FLAGS \
    ( ImGuiSelectableFlags_SpanAllColumns | (ImGuiSelectableFlags) ImGuiSelectableFlags_NoPadWithHalfSpacing )


/**
 * @brief Vyhodnotí klávesové zkratky adresáře (Delete, F2, Ctrl+A) v aktuálním okně.
 *
 * Vrátí PANEL_DIR_KEY_NONE, pokud je okno zaneprázdněné (`busy`) nebo
 * zkratky nepovolí panel_keys_allowed() s ImGuiFocusedFlags_RootAndChildWindows
 * (aktivní prvek, textový vstup, modál vrstvy dialogů, popup, okno volajícího
 * ani jeho dětská okna nemají fokus).
 * Tím Delete v poli filtru maže znaky, ne soubory, a Ctrl+A tam označí text.
 * Ctrl+A se rozpozná přes mzdisk_frame_is_shortcut_chord() (Ctrl bez Alt,
 * AltGr na Windows není zkratka).
 *
 * @param busy true = disk okna je zaneprázdněný (defragmentace), zkratky nefungují.
 * @return Zkratka stisknutá v tomto snímku, nebo PANEL_DIR_KEY_NONE.
 * @pre Volá se uvnitř okna panelu (mezi Begin a End) jednou za snímek.
 * @post Nemění stav ImGui (jen čte klávesy, fokus a popupy).
 */
en_PANEL_DIR_KEY panel_dir_imgui_key ( bool busy );


/**
 * @brief Zpracuje klik do řádku: druh kliku (PLAIN, CTRL, SHIFT) určí z modifikátorů ImGui io.
 *
 * Shift má přednost před Ctrl (Ctrl+Shift = rozsah). Volá panel_dir_click().
 *
 * @param st       Stav adresáře.
 * @param selected Pole výběru panelu.
 * @param row      Index řádku (soubor), na který se kliklo.
 * @pre Platný kontext ImGui; `row` je zobrazený řádek modelu.
 * @post Výběr a kotva podle pravidel panel_dir_click().
 */
void panel_dir_imgui_row_click ( st_PANEL_DIR_STATE *st, bool *selected, int row );


/**
 * @brief Posune řádek kotvy do pohledu tabulky, pokud o to požádal panel_X_reveal() ("Show in Directory").
 *
 * Volá se pro každý kreslený řádek hned po ui_tool_table_row(). Je-li
 * `st->scroll_to_selected` a `row` je kotva výběru, posune okno tabulky
 * tak, aby byl řádek uprostřed (ImGui::SetScrollHereY(0.5f)), a příznak
 * shodí. Ostatní řádky nechá beze změny.
 *
 * @param st  Stav adresáře.
 * @param row Index právě kresleného řádku.
 * @pre Uvnitř řádku otevřené tabulky nástroje s vlastním posuvem.
 * @post Po řádku kotvy je `st->scroll_to_selected == false`.
 */
void panel_dir_imgui_scroll_row ( st_PANEL_DIR_STATE *st, int row );


/**
 * @brief Otevře sloupec detailu: dětské okno šířky PANEL_DIR_DETAIL_W od kurzoru dolů až nad souhrnný řádek.
 *
 * Podklad UI_COL_CARD, okraj UI_COL_BORDER, vnitřní odsazení UI_WINDOW_PAD.
 * Výška je zbývající výška obsahu minus PANEL_DIR_SUMMARY_H (tabulka
 * a detail končí na téže hraně nad souhrnným řádkem), nejméně UI_CONTROL_H.
 * Sloupec se kreslí od aktuální pozice kurzoru. Vždy je nutné zavolat
 * panel_dir_imgui_detail_end() (i když vrátí false), stejně jako u
 * ImGui::BeginChild().
 *
 * @param id ID dětského okna (unikátní v okně panelu).
 * @return true, pokud je obsah viditelný a má se kreslit.
 */
bool panel_dir_imgui_detail_begin ( const char *id );


/**
 * @brief Zavře sloupec detailu otevřený panel_dir_imgui_detail_begin().
 */
void panel_dir_imgui_detail_end ( void );


/**
 * @brief Obsah detailu bez výběru: ikona souboru a pod ní text "No file selected" nahoře ve sloupci.
 *
 * @pre Volá se mezi panel_dir_imgui_detail_begin() a _end().
 */
void panel_dir_imgui_detail_empty ( void );


/**
 * @brief Souhrnný řádek pod tabulkou: vlevo počet vybraných, vpravo informace o souborovém systému.
 *
 * Řádek je vysoký 24 logických px, písmo UI_FONT_SMALL, vedlejší barva
 * textu. Bez výběru je levá část prázdná.
 *
 * @param selected_count Počet vybraných souborů (0 = levá část prázdná).
 * @param fs_info        Pravý text (např. "Preset SD"); NULL nebo "" = bez pravého textu.
 * @post Kurzor je pod řádkem.
 */
void panel_dir_imgui_summary ( int selected_count, const char *fs_info );


/**
 * @brief Pruh zaneprázdnění pod lištou adresáře (ui_notice_bar s textem o defragmentaci).
 *
 * Text (msgid) je stejný jako u pruhu, který app_imgui.cpp (busy_notice_bar) ukáže místo
 * panelů čtoucích disk.
 *
 * @param id ID pruhu (unikátní v okně panelu).
 * @post Kurzor je pod pruhem (mezeru k dalšímu prvku určuje ItemSpacing volajícího).
 */
void panel_dir_imgui_busy_notice ( const char *id );


/**
 * @brief Hex pole hlavičky souboru v detailu (FSMZ Type, Start, Exec; MRS Start, Exec) s okamžitým zápisem.
 *
 * Kreslí ui_hex_field() nad `e->value[field]` (Esc vrátí hodnotu sám, Enter
 * pole deaktivuje). Hodnota k zápisu se převezme (panel_dir_hdr_take()) až
 * po opuštění pole se změnou (ImGui::IsItemDeactivatedAfterEdit()).
 *
 * Ochrana proti zápisu při kliku do tabulky: stisk řádku (nebo jeho
 * zaškrtávátka) pole deaktivuje ve stejném snímku, kdy ještě platí starý
 * výběr, a po uvolnění tlačítka se výběr změní; pole při deaktivaci navíc
 * zapíše text psaný u předchozího souboru do hodnot, které jsou zrovna
 * v `e`. Volající proto předá `discard` = v tomto snímku byl stisknut řádek
 * tabulky, nebo rozpracovaná pole patří jinému souboru než před
 * panel_dir_hdr_sync(); pak se hodnota vrátí na `orig` a nezapíše se nic,
 * ani do starého, ani do nového souboru.
 *
 * Když zápis po true selže, volající nastaví `e->file_idx = -1`: další
 * panel_dir_hdr_sync() načte hodnoty souboru z disku znovu (panel_dir_hdr_revert()
 * by po panel_dir_hdr_take() vrátil zamítnutou hodnotu).
 *
 * @param id       ID pole (unikátní v okně).
 * @param e        Rozpracovaná pole (po panel_dir_hdr_sync() pro `file_idx`).
 * @param file_idx Index souboru, kterému pole patří.
 * @param field    Index pole 0 až 2.
 * @param digits   Počet hex číslic (2 nebo 4).
 * @param discard  true = úpravu zahodit (stisk řádku tabulky nebo přepnutí na jiný soubor v tomto snímku).
 * @return true = volající má zapsat `e->value[field]` do souboru `file_idx`.
 * @pre Uvnitř okna (typicky řádek formuláře detailu).
 */
bool panel_dir_imgui_hdr_field ( const char *id, st_PANEL_DIR_HDR_EDIT *e, int file_idx, int field, int digits,
                                 bool discard );


/**
 * @brief Příznaky pevného sloupce tabulky adresáře: sloupec z masky @p hidden je vypnutý.
 * @param hidden Maska z panel_dir_hidden_columns().
 * @param col    Index sloupce.
 * @return ImGuiTableColumnFlags_WidthFixed, u skrytého navíc ImGuiTableColumnFlags_Disabled.
 */
static inline ImGuiTableColumnFlags panel_dir_column_flags ( unsigned hidden, int col )
{
    return ImGuiTableColumnFlags_WidthFixed
           | ( ( hidden & ( 1u << col ) ) ? ImGuiTableColumnFlags_Disabled : ImGuiTableColumnFlags_None );
}


#endif /* MZDISK_PANEL_DIR_IMGUI_H */
