/**
 * @file   ui_helpers.h
 * @brief  ImGui pomocné funkce sdílené napříč panely (C++ only).
 */

#ifndef MZDISK_UI_HELPERS_H
#define MZDISK_UI_HELPERS_H

#include <cstdio>
#include "libs/imgui/imgui.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_scale.h"

/**
 * @brief Vykreslí tab item s explicitním tooltipem obsahujícím label.
 *
 * `ImGui::BeginTabItem` samo od sebe zobrazuje tooltip pouze když je
 * viditelný text oříznutý (clipped) - kratší taby tak tooltip nemají.
 * Ve vícejazyčné aplikaci to vytváří viditelnou nekonzistenci: některé
 * překlady se vejdou, jiné ne, a uživatel dostává tooltip jen na části
 * tabů.
 *
 * Tato obálka zařídí, aby tooltip měl KAŽDÝ tab - hovered tab vždy
 * ukáže svůj plný label bez ohledu na to, jestli je oříznutý.
 *
 * Rozhraní je identické s `ImGui::BeginTabItem`.
 *
 * @param[in]     label  Textový label tabu (už lokalizovaný přes `_()`).
 * @param[in,out] p_open Volitelný přepínač viditelnosti (klasický close button).
 * @param[in]     flags  ImGuiTabItemFlags.
 * @return true pokud je tab aktivní (kreslí se jeho obsah), jinak false.
 *
 * @note Stejně jako `BeginTabItem` je parný s `EndTabItem` jen když
 *       vrátí true.
 */
static inline bool TabItemWithTooltip ( const char *label, bool *p_open = nullptr,
                                         ImGuiTabItemFlags flags = 0 )
{
    bool active = ImGui::BeginTabItem ( label, p_open, flags );
    if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip ) ) {
        ImGui::SetTooltip ( "%s", label );
    }
    return active;
}


/**
 * @brief Tlačítko s pevnou minimální šířkou, které se ale umí rozrůst,
 *        pokud lokalizovaný text nevjde do minima.
 *
 * Standardní `ImGui::Button(label, ImVec2(120, 0))` zafixuje šířku 120 px
 * bez ohledu na text. V angličtině se krátké labely ("OK", "Cancel",
 * "Skip") vejdou, ale v češtině/němčině se dlouhé varianty
 * ("Přejmenovat", "Alles abbrechen") můžou oříznout. Tato obálka vezme
 * větší z `min_width` a reálné šířky textu + padding, takže tlačítko
 * se vždy vejde kolem svého textu a zároveň drží minimum pro konzistenci
 * s krátkými sousedy.
 *
 * @param[in] label      Text tlačítka (už lokalizovaný).
 * @param[in] min_width  Minimální šířka ve skutečných pixelech; záporná hodnota (výchozí)
 *                       znamená ui_px ( 69 ) (dřívějších 120 px při písmu 28 px).
 * @return true pokud bylo tlačítko stisknuto.
 */
static inline bool ButtonMinWidth ( const char *label, float min_width = -1.0f )
{
    if ( min_width < 0.0f ) min_width = ui_px ( 69 );
    ImGuiStyle &style = ImGui::GetStyle ();
    float text_w = ImGui::CalcTextSize ( label, nullptr, true ).x;
    float w = text_w + style.FramePadding.x * 2.0f;
    if ( w < min_width ) w = min_width;
    return ImGui::Button ( label, ImVec2 ( w, 0 ) );
}

/**
 * @brief Převede uloženou šířku v "starých" pixelech (písmo 28 px = měřítko 1,75)
 *        na skutečné pixely při aktuálním měřítku UI.
 *
 * Šířky splitterů se ukládají do mzdisk.ini jako pixely z doby, kdy bylo
 * základní písmo 28 px (výchozí hodnoty 220 a 200 v config.c). Jednotka
 * v souboru se tím nemění; zobrazení ji přepočítává přes ui_px().
 *
 * @param[in] legacy_px Hodnota z konfigurace (pixely při písmu 28 px).
 * @return Skutečná šířka v pixelech při aktuálním měřítku UI.
 */
static inline float LegacyPxToPx ( float legacy_px )
{
    return ui_px ( legacy_px / 1.75f );
}

/**
 * @brief Opačný přepočet k LegacyPxToPx(): skutečné pixely na jednotku konfigurace.
 *
 * @param[in] px Šířka ve skutečných pixelech při aktuálním měřítku UI.
 * @return Hodnota v "starých" pixelech (písmo 28 px) pro uložení do konfigurace.
 */
static inline float PxToLegacyPx ( float px )
{
    return px / ui_scale_get () * 1.75f;
}

/**
 * @brief Přepne na neproporcionální písmo uikit (ui_font_mono()) v aktuální velikosti.
 *
 * Používá se tam, kde rozvržení stojí na stejné šířce znaků (hexdump, jména
 * souborů v adresářích, glyfy CG-ROM). Písmo má sloučené i glyfy mzglyphs.
 * Chybí-li neproporcionální písmo (soubor nenalezen), nedělá nic.
 *
 * @return true pokud bylo písmo vloženo na zásobník (pak je nutné volat
 *         UiPopMono(true)), false pokud nebylo.
 */
static inline bool UiPushMono ( void )
{
    ImFont *mono = ui_font_mono ();
    if ( !mono ) return false;
    ImGui::PushFont ( mono, 0.0f );
    return true;
}

/**
 * @brief Vrátí písmo zpět po UiPushMono().
 *
 * @param[in] pushed Návratová hodnota odpovídajícího UiPushMono().
 */
static inline void UiPopMono ( bool pushed )
{
    if ( pushed ) ImGui::PopFont ();
}

/**
 * @brief Šířka sloupce popisků, do kterého se vejdou všechny dané texty (s dvojtečkou).
 *
 * Popisky formulářů se zarovnávají přes ImGui::SameLine ( label_w ). Pevná
 * šířka v px by u delších překladů (např. němčina) oříznula popisek nebo ho
 * slepila s polem, proto se šířka odvozuje z reálné velikosti textu.
 *
 * @param[in] labels Lokalizované popisky bez dvojtečky (pole délky n).
 * @param[in] n      Počet popisků.
 * @param[in] min_w  Minimální šířka ve skutečných pixelech (dříve pevná hodnota).
 * @return Větší z min_w a (nejširší popisek + dvojtečka + ItemSpacing.x).
 *
 * @pre Voláno uvnitř rámce ImGui s nastaveným písmem.
 */
static inline float LabelColumnWidth ( const char *const *labels, int n, float min_w )
{
    float w = min_w;
    for ( int i = 0; i < n; i++ ) {
        char buf[160];
        snprintf ( buf, sizeof ( buf ), "%s:", labels[i] );
        float lw = ImGui::CalcTextSize ( buf ).x + ImGui::GetStyle ().ItemSpacing.x;
        if ( lw > w ) w = lw;
    }
    return w;
}

/**
 * @brief Šířka rozbalovacího pole (combo), do kterého se vejde nejširší z dané nabídky.
 *
 * @param[in] items Texty položek (pole délky n).
 * @param[in] n     Počet položek.
 * @return Nejširší položka + vodorovné odsazení rámečku + šipka (GetFrameHeight ()).
 *
 * @pre Voláno uvnitř rámce ImGui s nastaveným písmem.
 */
static inline float ComboWidthForItems ( const char *const *items, int n )
{
    float w = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        float iw = ImGui::CalcTextSize ( items[i] ).x;
        if ( iw > w ) w = iw;
    }
    return w + ImGui::GetStyle ().FramePadding.x * 2.0f + ImGui::GetFrameHeight ();
}

/**
 * @brief Šířka pevného sloupce tabulky tak, aby se do ní vešlo záhlaví.
 *
 * @param[in] header Lokalizovaný text záhlaví sloupce.
 * @param[in] min_w  Minimální šířka ve skutečných pixelech (dříve pevná hodnota).
 * @return Větší z min_w a (šířka záhlaví + 2 x CellPadding.x).
 *
 * @pre Voláno uvnitř rámce ImGui s nastaveným písmem.
 */
static inline float HeaderColumnWidth ( const char *header, float min_w )
{
    float w = ImGui::CalcTextSize ( header ).x + ImGui::GetStyle ().CellPadding.x * 2.0f;
    return ( w > min_w ) ? w : min_w;
}

#endif /* MZDISK_UI_HELPERS_H */
