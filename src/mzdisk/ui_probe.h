/**
 * @file ui_probe.h
 * @brief Sonda UI pro externí harness GUI (jen ve zvláštním buildu `MZDSK_UI_PROBE`).
 *
 * Sonda implementuje háčky Dear ImGui pro Test Engine (`IMGUI_ENABLE_TEST_ENGINE`:
 * ImGuiTestEngineHook_ItemAdd/_ItemInfo/_Log a ImGuiTestEngine_FindItemDebugLabel)
 * bez knihovny Test Engine. V každém snímku sbírá prvky UI (ID, popisek, okno,
 * obdélník, příznaky) a vykreslené texty (ui_probe_text(), volané z ImDrawList::AddText
 * jako odchylka mzdisku v `libs/imgui/imgui_draw.cpp`). Na vyžádání (soubor `<cesta>.req`)
 * je na konci snímku zapíše jako JSON do souboru z proměnné prostředí
 * `MZDISK_UI_PROBE_FILE`. Harness (`devtools/gui-harness/`) podle nich najde prvek
 * podle popisku nebo textu a klikne na něj skutečným vstupem systému (Windows, nebo X11
 * pod virtuálním X serverem).
 *
 * Produkční build sondu neobsahuje (makra a soubory se přidávají jen s CMake volbou
 * `MZDSK_UI_PROBE`, výstup `build-gui-probe/` přes `make gui-probe`).
 *
 * Vlákna: vše se volá z UI vlákna (stejného jako ImGui), bez zámků; výjimka je
 * ui_probe_job_delay(), kterou volají i pracovní vlákna úloh.
 */

#ifndef MZDISK_UI_PROBE_H
#define MZDISK_UI_PROBE_H

#ifdef MZDSK_UI_PROBE

/**
 * @brief Připraví sondu: převezme cílový soubor z proměnné `MZDISK_UI_PROBE_FILE`.
 *
 * Bez proměnné (nebo s prázdnou) nedělá nic a sonda zůstane vypnutá. Háčky prvků
 * (`TestEngineHookItems`) zapíná až požadavek harnessu, viz ui_probe_frame_end().
 * Převezme i `MZDISK_UI_PROBE_JOB_DELAY_MS` (zdržení úloh na pozadí, viz ui_probe_job_delay())
 * a zapamatuje si volající vlákno jako hlavní.
 *
 * @pre Existuje aktuální kontext ImGui (po ImGui::CreateContext()).
 * @post Při zadaném souboru je sonda připravená, sběr je vypnutý.
 */
void ui_probe_init ( void );

/**
 * @brief Na konci snímku obslouží požadavek harnessu: zapne sběr, nebo zapíše sebraný snímek.
 *
 * Volá se jednou za snímek po ImGui::Render() a po UpdatePlatformWindows(), aby
 * odpovídaly i pozice a HWND oken mimo hlavní okno. Bez sběru jen zkontroluje soubor
 * `<cesta>.req` (vytvoří ho harness); když existuje, zapne sběr pro následující snímek
 * (háčky prvků a textů do té doby nic nedělají). Na konci sebraného snímku `.req` smaže
 * a stav zapíše do dočasného souboru, který nahradí cílový (MoveFileEx / rename), čtenář
 * tak nikdy nevidí půlku zápisu. Když zápis selže (soubor má otevřený čtenář), sběr
 * zůstane zapnutý a zápis se zopakuje v dalším snímku. Soubor `<cesta>.drop` převede na
 * události puštění souborů ze systému.
 *
 * @pre ui_probe_init() proběhlo v tomtéž kontextu.
 * @post Data snímku jsou prázdná; sběr je zapnutý jen do zápisu vyžádaného stavu.
 */
void ui_probe_frame_end ( void );

/**
 * @brief Zdrží pracovní vlákno úlohy o `MZDISK_UI_PROBE_JOB_DELAY_MS` milisekund.
 *
 * Volá se po každém odemčení mutexu úlohy (tedy i po každé zprávě logu). Defragmentace
 * nad obrazem v paměti skončí za zlomek sekundy a harness by zaneprázdněné okno nestihl
 * vyzkoušet. Z hlavního vlákna a bez proměnné nedělá nic.
 *
 * @pre ui_probe_init() proběhlo před spuštěním první úlohy; mutex úlohy není držený.
 */
void ui_probe_job_delay ( void );

#endif /* MZDSK_UI_PROBE */

#endif /* MZDISK_UI_PROBE_H */
