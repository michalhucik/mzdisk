# Původ kopie ImGuiFileDialog (IGFD)

Adresář `src/mzdisk/libs/igfd/` obsahuje ImGuiFileDialog v0.6.8 (upstream `aiekick/ImGuiFileDialog`)
ve variantě převzaté z emulátoru mz800new.

## Zdroj

- Cesta: `~/projects/mz800new/src/libs/igfd/` (emulátor je jen ke čtení, mzdisk v něm nic nemění).
- Commit emulátoru: `b67381d5f` (poslední převzatý; `9d7b0ad59`, zápis záložek se znaky `##`, převzat není, viz Rozdíly proti emulátoru; `src/libs/igfd`; základ kopie je `cd3709557`).
  Navíc převzat `bd88c85a8` (2026-12-15): funkce `OpenCurrentPath()` a `m_RemoveFileNameInSelection()`
  jsou shodné s emulátorem (ověřeno 2026-12-15 porovnáním textu funkcí).
  Navíc převzat `6eaef1527` (2026-12-17, původně opravy mzdisku): od té doby se `ImGuiFileDialog.cpp` liší od
  emulátoru jen místy `mzdisk:` a `ImGuiFileDialog.h` je shodný (ověřeno `diff` proti `dbd73f9a2`).
  Navíc převzat `cd1cebda1` (2026-12-18), rozdíly proti emulátoru tím nepřibyly (ověřeno `diff` proti `feb77ab79`).
  Navíc převzat `5cb801cf0` (2026-12-19), liší se dál jen místa `mzdisk:` (ověřeno `diff` proti `1899c3ead`).
  Navíc převzat `b67381d5f` (2026-12-29): obě volání `Begin()` clipperu jsou shodná s emulátorem (ověřeno `diff`).
- Převzaté soubory: `ImGuiFileDialog.cpp`, `ImGuiFileDialog.h`, `dirent/dirent.h` beze změny, pak se
  v `ImGuiFileDialog.cpp` znovu aplikovaly opravy mzdisku (tabulka níže).
- Beze změny zůstaly: `ImGuiFileDialogConfig.h` (vlastní konfigurace mzdisku: ImWidgets, `N_()`, vzhled),
  `CustomFont.cpp/.h`, `stb/`, `LICENSE`. Soubory `stb/` a `LICENSE` jsou shodné s emulátorem.
- Přehled místních zásahů emulátoru: `~/projects/mz800new/devdoc/igfd-patches/prehled_zmen.md`.

## Opravy převzaté z emulátoru

| Commit emulátoru | Co dělá |
|------------------|---------|
| `3efbe6935` | cesty v UTF-8 nezávisle na locale (dirent převádí přes `CP_UTF8`, `_wstati64`, `_wfopen`) |
| `7669842ea` | dotaz na přepsání se kreslí nad dialogem (vnořený modál), ne pod ním |
| `b4e5950c3` | Esc v dotazu na přepsání zavře jen dotaz, ne dialog |
| `aa789ef31` | clipper bere aktuální kontext ImGui, ne uložený |
| `2fe53a5d1` | child okno skupiny míst má vlastní ID, ne ID hlavičky |
| `c6e407f04` | rozbalení skupiny `GroupStruct::opened` sdílené všemi dialogy (persistuje aplikace) |
| `0e2517270` | Ctrl+A v dialogu pro jeden soubor nic neoznačí |
| `f6515eec1` | výběr více souborů vrací i pořadí přidání (`GetSelectionOrdered`) |
| `bd88c85a8` | `OpenCurrentPath()` smaže výběr (`m_ClearSelection()`; kotva Shift+kliku `m_LastSelectedFileName` zůstávala, od `5cb801cf0` se maže také): po změně složky nebo filtru by jinak řádky staré složky dostaly cestu nové. Původně oprava mzdisku `a4cf69c` (bug 2026-12-15-002) |
| `bd88c85a8` | `m_RemoveFileNameInSelection()`: po odznačení řádku Ctrl+klikem, když zbude jeden, dá do pole File Name jméno zbylého řádku (původně odebrané jméno), bez výběru pole vymaže (původně "0 files Selected"). Na tom stojí `mzdisk_file_dialog_pick()`. Původně oprava mzdisku `a4cf69c`, emulátor přidal vymazání pole |
| `6eaef1527` | `m_SelectableItem()`: druhý klik dvojkliku se zahodí, když první otevřel složku (`m_DirOpenedByLastClick` v `ImGuiFileDialog.h`); jinak by otevřel řádek nového výpisu pod kurzorem. Původně oprava mzdisku (bug 2026-12-17-014) |
| `6eaef1527` | `GetResultingPath()` (výběr složky), `GetResultingFilePathName()`, `GetResultingSelection()` a `GetResultingSelectionOrdered()` nepřidají oddělovač za adresář, který jím už končí (Windows po ".." nebo kliku v cestě). Původně oprava mzdisku (bug 2026-12-17-029) |
| `cd1cebda1` | `m_DrawPlacesPane()`: odebrání upravované záložky úpravu ukončí (původně přešla na sousední záložku, pole ale drželo jméno odebrané). Nahrazuje obcházení v `file_places_imgui.cpp` (bug 2026-12-17-015) |
| `b67381d5f` | výšku řádku výpisu souborů i výpisu cesty změří clipper (`Begin(count)` bez výšky); s pevnou `FontSize + ItemSpacing.y` a stylem uikit nešly poslední řádky dlouhého výpisu doscrollovat. Příčinu našel mzdisk (bug 2026-12-29-001), varianta s náhledy (`USE_THUMBNAILS`) se nepřekládá a je neověřená |
| `5cb801cf0` | jméno souboru není formát `vsnprintf()` (`%s` shodilo program), jména s `##` se zobrazí celá a mají vlastní ID, Shift+klik bez začátku rozsahu v seznamu vybere jen kliknutý řádek (`OpenCurrentPath()` začátek maže), Ctrl+A v textovém poli patří textu a jinde označí jen soubory (bug 2026-12-19-004) |

Další commity emulátoru v `src/libs/igfd` (`2c7b07632`, `d00281a8f` oprava `PushFont()` pro ImGui 1.92,
`6b9939e2d` lokalizace, `006c03e67` šířky panelů) jsou v kopii obsažené také.

## Opravy mzdisku

Označené v kódu komentářem `mzdisk:`.

| Commit mzdisku | Co dělá | Stav |
|----------------|---------|------|
| `9864154` | při kliknutí na zavírací křížek se okno před `Close()` ukončí párovým `End` / `EndPopup` (jinak pád) | znovu aplikováno (`Display()`: `dlg_open`; `End` u běžného okna volá vždy, `EndPopup` jen když `BeginPopupModal` vrátil true) |
| `e9ccfd7` | zavírací křížek v titulku (`&dlg_open` v `BeginPopupModal` a `Begin`) a `Close()` po kliknutí | znovu aplikováno |
| `e70b089` | `m_CurrentDisplayedFlags = vFlags` místo `None`, aby se `NoCollapse` předal do `BeginPopupModal` (trojúhelník sbalení) | znovu aplikováno (emulátor `None` nastavuje každý snímek) |

Vzhled dialogu (rámeček, titulek) z `e9ccfd7` je v `src/mzdisk/app_imgui.cpp`, ne v IGFD.

## Rozdíly proti emulátoru

- `ImGuiFileDialogConfig.h` je vlastní konfigurace mzdisku; navíc `#define USE_PLACES_BOOKMARKS`
  (skupina Bookmarks je editovatelná, ve výchozím stavu sbalená).
- `IMGUI_TOGGLE_BUTTON` mzdisk nedefinuje: používá se vestavěný `inToggleButton` z `ImGuiFileDialog.cpp`
  nad `IMGUI_BUTTON` (v mzdisku `ImGui::ContrastedButton_For_Dialogs`). Emulátor má vlastní `igfd_ToggleButton`.
- Zápis záložek se znaky `##` z emulátoru (`9d7b0ad59`, `s_EscapePlaceText()`) mzdisk nemá.
- Místa označená `mzdisk:` v `ImGuiFileDialog.cpp` (viz tabulka výše). Místa z `bd88c85a8`, `6eaef1527`, `cd1cebda1` a `5cb801cf0` nesou
  značku emulátoru `mz800emu:`.
