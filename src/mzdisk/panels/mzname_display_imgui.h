/**
 * @file mzname_display_imgui.h
 * @brief Zobrazení jména v Sharp MZ ASCII v ImGui: převod podle kódování a kreslení (CG-ROM glyfy nebo neproporcionální text).
 *
 * Jedna sdílená kopie dřívějších statických funkcí `convert_mzname_display`
 * a `render_cg_text` z panel_info_imgui.cpp (dávka D5, úkol 2). Používá ji
 * karta BOOTSTRAP panelu Info; Boot Sector ji převezme v úkolu 5.
 *
 * Kódování je en_MZDSK_NAME_CHARSET (config.h): UTF-8 a ASCII režimy dávají
 * běžný text, CG režimy (MZ-CG1, MZ-CG2) řetězec PUA glyfů písma
 * mzglyphs.ttf (Sharp MZ ASCII -> video kód mz_vcode -> glyf mzglyphs),
 * které má neproporcionální písmo uikit (ui_font_mono()).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_MZNAME_DISPLAY_IMGUI_H
#define MZDISK_MZNAME_DISPLAY_IMGUI_H

#include <stdint.h>


/**
 * @brief Převede jméno v Sharp MZ ASCII na zobrazitelný řetězec podle kódování.
 *
 * - EU/JP UTF-8: sharpmz_str_to_utf8() se znakovou sadou EU nebo JP;
 * - EU/JP ASCII: po bajtu sharpmz_cnv_from() / sharpmz_jp_cnv_from();
 * - CG režimy: po bajtu video kód mz_vcode_from_ascii_dump() a glyf
 *   mzglyphs_to_utf8_buf() (EU1, EU2, JP1, JP2); znak, který se do
 *   výstupu celý nevejde, se vynechá.
 * Neznámé kódování dá prázdný řetězec.
 *
 * @param mz_src   Zdrojové bajty v Sharp MZ ASCII (smí být NULL jen při mz_len == 0).
 * @param mz_len   Počet platných bajtů (0 = prázdný výsledek).
 * @param dst      Výstupní buffer (vždy ukončený nulou při dst_size >= 1).
 * @param dst_size Velikost výstupu v bajtech.
 * @param charset  Kódování (en_MZDSK_NAME_CHARSET).
 * @pre dst != NULL, dst_size >= 1.
 * @note Bez vedlejších efektů a bez ImGui (volatelné i mimo snímek).
 */
void mzname_display_convert ( const uint8_t *mz_src, int mz_len, char *dst, int dst_size, int charset );


/**
 * @brief Nakreslí jméno na pozici kurzoru: CG režimy jako glyfy v buňkách pevné šířky, ostatní neproporcionálním písmem.
 *
 * CG glyfy se kreslí po jednom znaku přes seznam kreslení okna, vystředěné
 * v buňce šířky znaku "W" neproporcionálního písma; text ostatních režimů
 * ImGui::TextUnformatted() v neproporcionálním písmu. Barva je aktuální
 * ImGuiCol_Text, velikost aktuální velikost písma.
 *
 * @param mz_src  Zdrojové bajty v Sharp MZ ASCII.
 * @param mz_len  Počet platných bajtů.
 * @param charset Kódování (en_MZDSK_NAME_CHARSET).
 * @pre Uvnitř okna ImGui.
 * @post Kurzor je za jménem jako po jedné položce (Dummy nebo Text) šířky
 *       mzname_display_width(); písmo je obnovené.
 */
void mzname_display_text ( const uint8_t *mz_src, int mz_len, int charset );


/**
 * @brief Šířka jména v px, jak ho nakreslí mzname_display_text() aktuální velikostí písma.
 *
 * @param mz_src  Zdrojové bajty v Sharp MZ ASCII.
 * @param mz_len  Počet platných bajtů.
 * @param charset Kódování (en_MZDSK_NAME_CHARSET).
 * @return Šířka v px (0 pro prázdné jméno).
 * @pre Uvnitř snímku ImGui (měří se písmem).
 */
float mzname_display_width ( const uint8_t *mz_src, int mz_len, int charset );

#endif /* MZDISK_MZNAME_DISPLAY_IMGUI_H */
