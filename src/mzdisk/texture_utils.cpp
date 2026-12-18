/**
 * @file texture_utils.cpp
 * @brief Implementace načítání PNG do OpenGL textur.
 *
 * Definuje STB_IMAGE_IMPLEMENTATION pro stb_image.h (IGFD ho nedefinuje
 * bez USE_THUMBNAILS). Používá OpenGL 3.3 core profile API.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#define STB_IMAGE_IMPLEMENTATION
#include "libs/igfd/stb/stb_image.h"

#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_video.h>
#include <cstdio>

#include "libs/imgui/imgui.h"
#include "libs/imgui/backends/imgui_impl_opengl3.h"

/**
 * @brief Posun úrovně mipmapy (GL_TEXTURE_LOD_BIAS) pro textury s mipmapami.
 *
 * Záporná hodnota volí ostřejší (větší) úroveň; ověřeno snímky loga na tomto
 * stroji, chování jiných ovladačů [neověřeno].
 */
#define MZDISK_TEXTURE_LOD_BIAS ( -0.75f )

/** @brief Typ ukazatele na glGenerateMipmap (OpenGL 3.0+, na Windows mimo opengl32.dll). */
typedef void ( APIENTRY *mzdisk_gl_generate_mipmap_fn ) ( GLenum target );

/** @brief Typ ukazatele na glBindSampler (OpenGL 3.3+, na Windows mimo opengl32.dll). */
typedef void ( APIENTRY *mzdisk_gl_bind_sampler_fn ) ( GLuint unit, GLuint sampler );

extern "C" {
#include "texture_utils.h"
}


mzdisk_texture_t mzdisk_texture_load_png ( const char *filepath, int *out_width, int *out_height )
{
    int w = 0, h = 0, channels = 0;
    unsigned char *data = stbi_load ( filepath, &w, &h, &channels, 4 );
    if ( !data ) {
        fprintf ( stderr, "Warning: Cannot load image '%s': %s\n", filepath, stbi_failure_reason () );
        return MZDISK_TEXTURE_INVALID;
    }

    GLuint tex = 0;
    glGenTextures ( 1, &tex );
    glBindTexture ( GL_TEXTURE_2D, tex );

    glTexParameteri ( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
    glTexParameteri ( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
    glTexParameteri ( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );

    glTexImage2D ( GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data );

    /* Zmenšování: obrázky se kreslí mnohem menší než zdroj (logo 829 x 864 px
       do čtverce 48 logických px). Samotné LINEAR bere jen 4 sousední texely
       a zbytek přeskočí, okraje jsou pak zubaté; mipmapy (trilineárně) dávají
       předem zprůměrované menší úrovně. glGenerateMipmap je z OpenGL 3.0
       (kontext je 3.3 core), na Windows ho opengl32.dll neexportuje, proto
       přes SDL_GL_GetProcAddress; bez něj zůstane LINEAR. */
    static mzdisk_gl_generate_mipmap_fn gen_mipmap = nullptr;
    static bool gen_mipmap_looked_up = false;
    if ( !gen_mipmap_looked_up ) {
        gen_mipmap = (mzdisk_gl_generate_mipmap_fn) SDL_GL_GetProcAddress ( "glGenerateMipmap" );
        gen_mipmap_looked_up = true;
    }
    if ( gen_mipmap ) {
        gen_mipmap ( GL_TEXTURE_2D );
        glTexParameteri ( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR );
        /* posun LOD k ostřejší úrovni: bez něj trilineární filtr míchá i menší
           úroveň a logo je rozmazané; -0,75 vybráno porovnáním snímků loga
           (0, -0,5, -0,75, -1) při měřítku 150 %, -1 už zrní okraje */
        glTexParameterf ( GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, MZDISK_TEXTURE_LOD_BIAS );
    } else {
        glTexParameteri ( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
    }

    stbi_image_free ( data );

    if ( out_width ) *out_width = w;
    if ( out_height ) *out_height = h;

    return (mzdisk_texture_t) tex;
}


void mzdisk_texture_free ( mzdisk_texture_t tex )
{
    if ( tex != MZDISK_TEXTURE_INVALID ) {
        GLuint gl_tex = (GLuint) tex;
        glDeleteTextures ( 1, &gl_tex );
    }
}


/**
 * @brief Callback vykreslení: odpojí sampler backendu, aby platil filtr textury.
 *
 * Backend OpenGL3 (ImGui 1.92.8+) kreslí přes vlastní sampler objekt s filtrem
 * GL_LINEAR, který přebíjí filtr nastavený na textuře (GL_LINEAR_MIPMAP_LINEAR
 * z mzdisk_texture_load_png()). glBindSampler ( 0, 0 ) vrátí platnost parametrům
 * textury; v ImGui_ImplOpenGL3_RenderState se zapíše CurrentSampler = 0, aby
 * backend na konci snímku obnovil správný stav. Bez podpory samplerů
 * (UseBindSampler == false) nedělá nic: platí parametry textury.
 *
 * @param list Seznam příkazů (nepoužito).
 * @param cmd Příkaz callbacku (nepoužito).
 *
 * @pre Volá ho backend OpenGL3 během ImGui_ImplOpenGL3_RenderDrawData()
 *      (platform_io.Renderer_RenderState je platný), aktuální je GL kontext.
 * @post Na texturovací jednotce 0 není svázaný sampler, nebo stav beze změny.
 */
static void mzdisk_texture_cb_texture_filter ( const ImDrawList *list, const ImDrawCmd *cmd )
{
    (void) list;
    (void) cmd;
    ImGui_ImplOpenGL3_RenderState *rs = ImGui_ImplOpenGL3_GetRenderState ();
    if ( rs == nullptr || !rs->UseBindSampler ) return;
    static mzdisk_gl_bind_sampler_fn bind_sampler = nullptr;
    static bool looked_up = false;
    if ( !looked_up ) {
        bind_sampler = (mzdisk_gl_bind_sampler_fn) SDL_GL_GetProcAddress ( "glBindSampler" );
        looked_up = true;
    }
    if ( bind_sampler == nullptr ) return;
    rs->CurrentSampler = 0;
    rs->UseTexParameterFilter = false;
    bind_sampler ( 0, 0 );
}


/**
 * @brief Callback vykreslení: vrátí výchozí sampler backendu po obrázku s mipmapami.
 *
 * Volá platform_io.DrawCallback_SetSamplerLinear jen tehdy, když backend váže
 * samplery (UseBindSampler). Bez samplerů by ten callback zapnul emulaci přes
 * glTexParameter (UseTexParameterFilter) a backend by pak přepisoval filtr
 * každé další textury, včetně mipmap loga; mzdisk_texture_cb_texture_filter()
 * v tom případě nic neměnil, takže ani obnova není potřeba.
 *
 * @param list Seznam příkazů (předává se dál).
 * @param cmd Příkaz callbacku (předává se dál).
 *
 * @pre Volá ho backend OpenGL3 během ImGui_ImplOpenGL3_RenderDrawData().
 * @post Na jednotce 0 je výchozí sampler backendu, nebo stav beze změny.
 */
static void mzdisk_texture_cb_restore_sampler ( const ImDrawList *list, const ImDrawCmd *cmd )
{
    ImGui_ImplOpenGL3_RenderState *rs = ImGui_ImplOpenGL3_GetRenderState ();
    if ( rs == nullptr || !rs->UseBindSampler ) return;
    const ImDrawCallback restore = ImGui::GetPlatformIO ().DrawCallback_SetSamplerLinear;
    if ( restore != nullptr ) restore ( list, cmd );
}


extern "C" void mzdisk_texture_image_mipmapped ( mzdisk_texture_t tex, float w, float h )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const bool can_restore = ImGui::GetPlatformIO ().DrawCallback_SetSamplerLinear != nullptr;
    if ( can_restore ) dl->AddCallback ( mzdisk_texture_cb_texture_filter, nullptr );
    ImGui::Image ( (ImTextureID)(intptr_t) tex, ImVec2 ( w, h ) );
    if ( can_restore ) dl->AddCallback ( mzdisk_texture_cb_restore_sampler, nullptr );
}
