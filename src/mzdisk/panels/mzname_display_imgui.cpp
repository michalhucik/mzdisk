/**
 * @file mzname_display_imgui.cpp
 * @brief Převod a kreslení jména v Sharp MZ ASCII podle kódování (sdílené pro Info a Boot Sector).
 *
 * Převzato z panel_info_imgui.cpp (`convert_mzname_display`,
 * `render_cg_text`) jako jedna kopie (dávka D5, úkol 2). CG režimy kreslí
 * glyfy písma mzglyphs.ttf, které obsahuje neproporcionální písmo uikit.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cstring>

#include "libs/imgui/imgui.h"
#include "ui_helpers.h"
#include "panels/mzname_display_imgui.h"

extern "C" {
#include "config.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "libs/mzglyphs/mzglyphs.h"
#include "libs/mz_vcode/mz_vcode.h"
}


/** @brief Velikost bufferu převedeného jména (17 znaků x až 4 bajty UTF-8 + nula). */
#define MZNAME_DISPLAY_MAX 96


/**
 * @brief Zjistí, zda kódování kreslí CG-ROM glyfy.
 * @param charset Kódování (en_MZDSK_NAME_CHARSET).
 * @return true pro MZ-CG1 a MZ-CG2 (EU i JP).
 */
static bool is_cg ( int charset )
{
    return charset >= MZDSK_NAME_CHARSET_EU_CG1 && charset <= MZDSK_NAME_CHARSET_JP_CG2;
}


void mzname_display_convert ( const uint8_t *mz_src, int mz_len, char *dst, int dst_size, int charset )
{
    if ( !dst || dst_size < 1 ) return;
    if ( !mz_src || mz_len <= 0 || dst_size < 2 ) {
        dst[0] = '\0';
        return;
    }

    int pos = 0;

    switch ( charset ) {
        case MZDSK_NAME_CHARSET_EU_UTF8:
        case MZDSK_NAME_CHARSET_JP_UTF8: {
            sharpmz_charset_t cs = ( charset == MZDSK_NAME_CHARSET_EU_UTF8 )
                                   ? SHARPMZ_CHARSET_EU : SHARPMZ_CHARSET_JP;
            sharpmz_str_to_utf8 ( mz_src, (size_t) mz_len, dst, (size_t) dst_size, cs );
            return;
        }
        case MZDSK_NAME_CHARSET_EU_ASCII:
        case MZDSK_NAME_CHARSET_JP_ASCII:
            for ( int i = 0; i < mz_len && pos < dst_size - 1; i++ ) {
                dst[pos++] = (char) ( ( charset == MZDSK_NAME_CHARSET_JP_ASCII )
                                      ? sharpmz_jp_cnv_from ( mz_src[i] )
                                      : sharpmz_cnv_from ( mz_src[i] ) );
            }
            break;
        case MZDSK_NAME_CHARSET_EU_CG1:
        case MZDSK_NAME_CHARSET_EU_CG2:
        case MZDSK_NAME_CHARSET_JP_CG1:
        case MZDSK_NAME_CHARSET_JP_CG2: {
            en_MZ_VCODE_CHARSET vvar = ( charset <= MZDSK_NAME_CHARSET_EU_CG2 )
                                       ? MZ_VCODE_EU : MZ_VCODE_JP;
            en_MZGLYPHS_CHARSET gset;
            if ( charset == MZDSK_NAME_CHARSET_EU_CG1 )      gset = MZGLYPHS_EU1;
            else if ( charset == MZDSK_NAME_CHARSET_EU_CG2 ) gset = MZGLYPHS_EU2;
            else if ( charset == MZDSK_NAME_CHARSET_JP_CG1 ) gset = MZGLYPHS_JP1;
            else                                              gset = MZGLYPHS_JP2;

            for ( int i = 0; i < mz_len && pos < dst_size - 5; i++ ) {
                uint8_t vcode = mz_vcode_from_ascii_dump ( mz_src[i], vvar );
                char gbuf[8];
                mzglyphs_to_utf8_buf ( vcode, gset, gbuf );
                int glen = (int) strlen ( gbuf );
                if ( pos + glen < dst_size - 1 ) {
                    memcpy ( dst + pos, gbuf, (size_t) glen );
                    pos += glen;
                }
            }
            break;
        }
        default:
            break;
    }
    dst[pos] = '\0';
}


/**
 * @brief Délka znaku UTF-8 podle prvního bajtu (1 až 4).
 * @param c První bajt.
 * @return Počet bajtů znaku.
 */
static int utf8_len ( char c )
{
    if ( ( c & 0xF0 ) == 0xF0 ) return 4;
    if ( ( c & 0xE0 ) == 0xE0 ) return 3;
    if ( ( c & 0xC0 ) == 0xC0 ) return 2;
    return 1;
}


/**
 * @brief Počet znaků UTF-8 v řetězci.
 * @param text Řetězec (ukončený nulou).
 * @return Počet znaků.
 */
static int utf8_count ( const char *text )
{
    int n = 0;
    for ( const char *p = text; *p; ) {
        const int clen = utf8_len ( *p );
        for ( int i = 0; i < clen && *p; i++ ) p++;
        n++;
    }
    return n;
}


float mzname_display_width ( const uint8_t *mz_src, int mz_len, int charset )
{
    char text[MZNAME_DISPLAY_MAX];
    mzname_display_convert ( mz_src, mz_len, text, (int) sizeof ( text ), charset );
    const bool mono = UiPushMono ();
    const float w = is_cg ( charset ) ? (float) utf8_count ( text ) * ImGui::CalcTextSize ( "W" ).x
                                      : ImGui::CalcTextSize ( text ).x;
    UiPopMono ( mono );
    return w;
}


void mzname_display_text ( const uint8_t *mz_src, int mz_len, int charset )
{
    char text[MZNAME_DISPLAY_MAX];
    mzname_display_convert ( mz_src, mz_len, text, (int) sizeof ( text ), charset );

    const bool mono = UiPushMono ();
    if ( !is_cg ( charset ) ) {
        ImGui::TextUnformatted ( text );
        UiPopMono ( mono );
        return;
    }

    /* CG glyfy po znaku, vystředěné v buňce šířky "W" (stejná šířka všech znaků) */
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 pos = ImGui::GetCursorScreenPos ();
    const ImU32 color = ImGui::GetColorU32 ( ImGuiCol_Text );
    const float char_w = ImGui::CalcTextSize ( "W" ).x;
    const float line_h = ImGui::GetTextLineHeight ();
    float x = pos.x;

    const char *p = text;
    while ( *p ) {
        const int clen = utf8_len ( *p );
        char buf[8];
        int i = 0;
        for ( ; i < clen && p[i]; i++ ) buf[i] = p[i];
        buf[i] = '\0';

        const ImVec2 tsz = ImGui::CalcTextSize ( buf );
        dl->AddText ( ImVec2 ( x + ( char_w - tsz.x ) * 0.5f, pos.y ), color, buf );
        x += char_w;
        p += i;
    }

    UiPopMono ( mono );
    ImGui::Dummy ( ImVec2 ( x - pos.x, line_h ) );
}
