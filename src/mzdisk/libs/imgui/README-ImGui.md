# Dear ImGui

https://github.com/ocornut/imgui

Verze: **1.92.9b-docking** (upgrade 2026-12-13)

Zdroj: soubory převzaté bajtově z emulátoru mz800new, commit `cd3709557` (`src/libs/imgui/`).
Výjimka: `imgui_draw.cpp` nese odchylku mzdisku popsanou níže.

mzdisk používá docking branch:

```
git clone -b docking https://github.com/ocornut/imgui.git
```

## Soubory

- Jádro: `imgui.h`, `imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`, `imgui_internal.h`, `imgui_demo.cpp`, `imstb_*.h`
- Backendy: `backends/imgui_impl_sdl3.*`, `backends/imgui_impl_sdlrenderer3.*`, `backends/imgui_impl_opengl3*`
- `imconfig.h`: kopie šablony upstreamu z emulátoru; mzdisk ho neupravuje, při upgradu se kopíruje s ostatními soubory (případná budoucí úprava se zapíše jako odchylka)

## Odchylky mzdisku

- `imgui_draw.cpp`, `ImDrawList::AddText()`: volání `ui_probe_text()` pod `#ifdef MZDSK_UI_PROBE`
  (označené `mzdisk:`), sonda UI pro harness GUI `devtools/gui-harness/`. Makro definuje jen build
  `make gui-probe`; v produkčním buildu se chování nemění (vložené řádky posouvají jen čísla řádků
  v `IM_ASSERT`). Při upgradu ImGui odchylku
  přenést (2026-12-14).

## Historie

| Datum      | Verze                                  |
|------------|----------------------------------------|
| 2026-12-13 | 1.92.9b-docking (emulátor `cd3709557`) |
| 2026-03-13 | 1.92.6-docking                         |
| předchozí  | 1.91.9 WIP                             |
