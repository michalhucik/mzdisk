/**
 * @file app.h
 * @brief Hlavní aplikační stav a životní cyklus mzdisk GUI.
 *
 * Definuje strukturu aplikačního stavu a poskytuje C API pro inicializaci,
 * spuštění hlavní smyčky a ukončení aplikace. Implementace je v app_imgui.cpp
 * (SDL3 + OpenGL + ImGui backend).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_APP_H
#define MZDISK_APP_H

#ifdef __cplusplus
extern "C" {
#endif


/** @brief Verze mzdisk GUI. */
#define MZDISK_VERSION "0.9.0"

/** @brief Název aplikace. */
#define MZDISK_APP_NAME "mzdisk"

/** @brief Výchozí šířka hlavního okna v logických px (krát měřítko, mzdisk_frame_initial_window_size()). */
#define MZDISK_DEFAULT_WINDOW_WIDTH 1280

/** @brief Výchozí výška hlavního okna v logických px (násobí se měřítkem displeje). */
#define MZDISK_DEFAULT_WINDOW_HEIGHT 800


/**
 * @brief Spustí mzdisk GUI aplikaci.
 *
 * Inicializuje SDL3, OpenGL, ImGui (docking + multi-viewport),
 * načte fonty, spustí hlavní smyčku a po jejím ukončení uvolní zdroje.
 *
 * Mimo režim snímků zvolí adresář nastavení (MZDISK_CONFIG_DIR, uživatelský
 * adresář SDL_GetPrefPath(), nouzově pracovní adresář), převezme do něj starý
 * mzdisk.ini a mzdisk-imgui.ini z pracovního adresáře nebo adresáře programu
 * a odtud nastavení čte a ukládá. Režim snímků uživatelský adresář nečte, nezakládá
 * ani nemění. Písma, logo a vlajky hledá v pracovním adresáři, jinak vedle
 * programu (mzdisk_app_resource_root()).
 *
 * @param argc Počet argumentů z příkazové řádky.
 * @param argv Pole argumentů z příkazové řádky.
 * @return EXIT_SUCCESS při normálním ukončení, EXIT_FAILURE při chybě.
 *
 * @pre SDL3 a OpenGL musí být dostupné v systému.
 * @post Všechny SDL/OpenGL/ImGui zdroje jsou uvolněny.
 */
extern int mzdisk_app_run ( int argc, char *argv[] );


/**
 * @brief Vrátí kořen zdrojů aplikace (adresář, ve kterém leží ui_resources).
 *
 * Hodnotu určí mzdisk_app_run() při startu přes mzdisk_paths_resource_root():
 * "" = pracovní adresář (relativní cesty), jinak adresář programu
 * (SDL_GetBasePath(), končí oddělovačem). Render kód k ní připojí relativní
 * cestu zdroje ("ui_resources/imgui/...") přes mzdisk_fs_path_join().
 *
 * @return Řetězec v UTF-8 vlastněný aplikací, platný po celý běh; před
 *         startem mzdisk_app_run() prázdný řetězec. Nikdy NULL.
 * @pre UI vlákno (hodnota se zapisuje jen při startu).
 */
extern const char *mzdisk_app_resource_root ( void );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_APP_H */
