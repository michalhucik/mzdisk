/**
 * @file texture_utils.h
 * @brief API pro načítání PNG obrazků do OpenGL textur.
 *
 * Slouží primárně pro zobrazení malých ikon (vlajky apod.) v ImGui.
 * Textury jsou načítány lazy - při prvním požadavku.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_TEXTURE_UTILS_H
#define MZDISK_TEXTURE_UTILS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/** @brief Neprůhledný typ pro OpenGL texturu (interně GLuint). */
typedef unsigned int mzdisk_texture_t;

/** @brief Neplatná hodnota textury. */
#define MZDISK_TEXTURE_INVALID 0


/**
 * @brief Načte PNG soubor do OpenGL textury.
 *
 * Používá stb_image pro dekódování a glGenTextures/glTexImage2D
 * pro upload do GPU. Zvětšení filtruje LINEAR; pro zmenšení se vygenerují
 * mipmapy (glGenerateMipmap přes SDL_GL_GetProcAddress) a filtr
 * LINEAR_MIPMAP_LINEAR s posunem LOD -0,75 (ostřejší úroveň), takže silně
 * zmenšený obrázek (logo) nemá zubaté okraje. Backend OpenGL3 ale kreslí přes
 * vlastní sampler s LINEAR; mipmapy se uplatní jen při kreslení přes
 * mzdisk_texture_image_mipmapped(). Když glGenerateMipmap není
 * k dispozici, zůstane LINEAR. Wrapping CLAMP_TO_EDGE.
 *
 * @param filepath Cesta k PNG souboru.
 * @param[out] out_width Šířka obrazku v pixelech (může být NULL).
 * @param[out] out_height Výška obrazku v pixelech (může být NULL).
 * @return ID OpenGL textury, nebo MZDISK_TEXTURE_INVALID při chybě.
 *
 * @pre filepath != NULL; aktuální je OpenGL kontext (3.0+ pro mipmapy).
 * @post Vrácená textura je platný OpenGL objekt (volající ji musí uvolnit).
 */
extern mzdisk_texture_t mzdisk_texture_load_png ( const char *filepath, int *out_width, int *out_height );


/**
 * @brief Uvolní OpenGL texturu.
 *
 * @param tex ID textury k uvolnění. MZDISK_TEXTURE_INVALID je bezpečně ignorováno.
 */
extern void mzdisk_texture_free ( mzdisk_texture_t tex );


#ifdef __cplusplus
}

/**
 * @brief Vykreslí texturu jako ImGui::Image s filtrem textury (mipmapy) místo sampleru backendu.
 *
 * Pro obrázky kreslené výrazně menší, než je zdroj (logo). Backend OpenGL3
 * jinak kreslí přes sampler s GL_LINEAR bez mipmap a filtr textury přebije,
 * takže zmenšený obrázek má zubaté okraje. Před obrázek vloží do draw listu
 * okna callback, který sampler odpojí, a za něj standardní callback
 * platform_io.DrawCallback_SetSamplerLinear (jen když backend váže samplery),
 * který vrátí výchozí sampler pro další kreslení. Když backend
 * DrawCallback_SetSamplerLinear nenabízí, kreslí obyčejný ImGui::Image bez
 * callbacků. Linkage C (deklarace je v hlavičce s extern "C", kterou
 * app_imgui.cpp i texture_utils.cpp vkládají uvnitř extern "C" bloku).
 *
 * @param tex Textura z mzdisk_texture_load_png() (s mipmapami).
 * @param w Šířka obrázku v px obrazovky.
 * @param h Výška obrázku v px obrazovky.
 *
 * @pre Uvnitř ImGui okna mezi NewFrame a Render; tex != MZDISK_TEXTURE_INVALID.
 * @post Obrázek je položka ImGui (jako ImGui::Image), kurzor je za ní.
 */
extern "C" void mzdisk_texture_image_mipmapped ( mzdisk_texture_t tex, float w, float h );
#endif

#endif /* MZDISK_TEXTURE_UTILS_H */
