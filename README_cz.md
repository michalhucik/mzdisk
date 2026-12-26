<div align="right">
<a href="README.md">English</a> | <b>Čeština</b>
</div>

<p align="center">
  <img src="screenshot/mzdisk-logo.png" alt="mzdisk logo" width="320">
</p>

<h1 align="center">mzdisk</h1>

<p align="center">
  <b>Nástroje a GUI pro správu diskových obrazů počítačů Sharp MZ</b><br>
  <sub>MZ-700 &middot; MZ-800 &middot; MZ-1500</sub>
</p>

<p align="center">
  <a href="docs/cz/Changelog.md"><img src="https://img.shields.io/badge/GUI%20ver.-0.9.0-brightgreen" alt="GUI 0.9.0"></a>
  <a href="docs/cz/Changelog.md"><img src="https://img.shields.io/badge/CLI%20ver.-0.9.0-brightgreen" alt="CLI 0.9.0"></a>
  <a href="https://github.com/michalhucik/mzdisk/actions/workflows/ci.yml"><img src="https://github.com/michalhucik/mzdisk/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <img src="https://img.shields.io/badge/licence-GPLv3-blue" alt="GPLv3">
  <img src="https://img.shields.io/badge/platformy-Linux%20%7C%20Windows%20%7C%20macOS-lightgrey" alt="platformy">
  <img src="https://img.shields.io/badge/Sharp%20MZ-700%20%7C%20800%20%7C%201500-orange" alt="Sharp MZ">
  <img src="https://img.shields.io/badge/jazyk-C11%20%2F%20C%2B%2B17-purple" alt="C11 / C++17">
</p>

---

## Co je mzdisk

**mzdisk** je sada nástrojů pro práci s obrazy disket (DSK) a Quick Disků (QDF, MZQ)
počítačů Sharp MZ.
Projekt poskytuje:

- **GUI aplikaci** (`mzdisk`) pro pohodlnou interaktivní správu disků,
- **sadu osmi CLI nástrojů** (`mzdsk-*`) pro skriptování a dávkové operace,
- **sdílené C knihovny** pro integraci do vlastních projektů.

Podporované souborové systémy:

- **FSMZ** - původní MZ-BASIC formát s invertovanými daty a IPLPRO bootstrapem,
- **CP/M 2.x** - presety SD Jiří Lamač - LEC (1988, 89), HD LuckySoft (1993), SD2S, HD2S i vlastní DPB
  a existující diskety Sharp P-CP/M80 (sektory 8x512 i 10x512 B),
- **MRS** - FAT-based systém Vlastimila Veselého - TRIPS (1993).

Podporované jsou i obrazy Quick Disku ve formátech QDF a MZQ (GUI a `mzdsk-qd`): výpis
souborů, pohled na stopu, import a export souborů MZF a MZT, náhrada souborů a změna jejich
pořadí, setřesení, formátování a převod mezi oběma formáty. Soubory se upravují jen v obrazech
bez nálezů; soubory z poškozeného obrazu jde zachránit do nového obrazu.

> **Proč je Quick Disk zrovna tady?**
>
> Jsem si vědom toho, že Quick Disk je spíš páska než disk: data leží v jediné spirální stopě
> a čtou se pěkně popořadě, jako z kazety. Jeho obrazy by tedy patřily spíš do mého dalšího projektu
> [TapeMZ](https://github.com/michalhucik/TapeMZ) než do nástroje na obrazy médií blokových
> zařízení. Nakonec ale zvítězilo to, že má v názvu "Disk" a skutečně vypadá jako disketa :)

> **Historická poznámka**
>
> mzdisk je pokračovatel a plný nástupce mého staršího projektu **FSTOOLS**,
> který byl více než deset let nevyvíjený. Pokud jste dosud používali FSTOOLS,
> mzdisk jej ve všech ohledech nahrazuje - přináší podporu dalších filesystemů,
> grafické rozhraní i moderní kódovou základnu.

---

## GUI ve zkratce

<p align="center">
  <img src="screenshot/mzdisk-collage.png" alt="mzdisk: adresář FSMZ, hexdump, mapa bloků CP/M a stopa Quick Disku" width="100%">
</p>

Každý obraz má vlastní okno. Detailní snímky jednotlivých panelů jsou
v kapitole [GUI aplikace mzdisk](#gui-aplikace-mzdisk).

---

## Hlavní funkce

### Podporované formáty a disky
- DSK kontejner: Extended CPC DSK formát
- Filesystemy: FSMZ, CP/M 2.x (SD/HD/SD2S/HD2S + custom DPB), MRS
- Automatická detekce FS z geometrie a obsahu
- Automatická detekce a zpracování inverze dat (FSMZ, MRS)
- Obrazy Quick Disku: QDF a MZQ

### Práce se soubory
- Procházení obsahu všech podporovaných FS
- Import a export souborů, MZF kontejnery
- Mazání, přejmenování, uzamčení (attributy u CP/M)
- Drag &amp; drop souborů **mezi okny** (včetně cross-FS konverze přes MZF)
- Formátování, defragmentace a repair nástroje

### Nízkoúrovňové operace
- Editace DSK kontejneru (tracks, sector IDs, gap, filler, FDC status)
- Úpravy geometrie disku, úpravy bootstrapu (IPLPRO)
- Surový přístup k sektorům a blokům
- Hex editor s volitelnou inverzí a devíti kódováními (Raw, Sharp MZ EU/JP
  do UTF-8 a ASCII, CG-ROM glyfy CG1/CG2)

### Sharp MZ znakové sady
- Konverze mezi Sharp MZ ASCII a UTF-8 (varianty EU a JP)
- Zobrazení pixel-art glyfů z CG-ROM (font `mzglyphs.ttf`,
  čtyři znakové sady EU1/EU2/JP1/JP2)
- Editace textu v Sharp MZ kódování přímo v hex editoru

### GUI specifika
- Multi-window: až **16 disků otevřených současně** v jedné instanci
- Každé okno má vlastní menubar, toolbar a stavový řádek
- Samostatné OS okno pro každou session (multi-viewport)
- Nezávislé Open/Save/Close operace na úrovni okna
- Soubory jdou otevřít i jako parametry programu, puštěním na jeho ikonu nebo do okna;
  když už mzdisk běží, otevřou se v něm (samostatný program spustí `--new-process`)

---

## GUI aplikace mzdisk

Snímky ukazují ukázkové disky s neutrálním obsahem vyrobené skriptem. Úplný popis
je v [příručce GUI](docs/cz/gui-mzdisk.md).

### Adresář

Soubory na disku CP/M s user oblastmi, atributy a sloupcem detailu. Stejný panel mají
FSMZ, MRS i Quick Disk.

<p align="center">
  <img src="screenshot/mzdisk-dir-cpm.png" alt="Adresář CP/M" width="100%">
</p>

### Block Map

Které bloky disku patří kterému souboru.

<p align="center">
  <img src="screenshot/mzdisk-map-cpm.png" alt="Block Map CP/M" width="100%">
</p>

### Hexdump

Editor sektorů a bloků s automatickou inverzí a inspektorem kurzoru.

<p align="center">
  <img src="screenshot/mzdisk-hexdump.png" alt="Hexdump v editaci" width="100%">
</p>

### Quick Disk

Adresář souborů a pohled na stopu s bloky, kontrolními součty a vlastníky.

<p align="center">
  <img src="screenshot/mzdisk-qd-dir.png" alt="Panel Directory Quick Disku" width="100%">
</p>

<p align="center">
  <img src="screenshot/mzdisk-qd-track.png" alt="Panel Track Quick Disku" width="100%">
</p>

<details>
<summary><b>Další okna: diskety</b></summary>

Úvodní obrazovka s nedávnými soubory:

<p align="center">
  <img src="screenshot/mzdisk-start.png" alt="Úvodní obrazovka" width="100%">
</p>

Nový disk (disketa nebo Quick Disk):

<p align="center">
  <img src="screenshot/mzdisk-new-disk.png" alt="Okno Create New Disk" width="100%">
</p>

Adresář FSMZ se jmény v CG-ROM glyfech:

<p align="center">
  <img src="screenshot/mzdisk-dir-fsmz.png" alt="Adresář FSMZ s CG-ROM glyfy" width="100%">
</p>

Adresář MRS s hlavičkou souboru:

<p align="center">
  <img src="screenshot/mzdisk-dir-mrs.png" alt="Adresář MRS" width="100%">
</p>

Info - geometrie, obsazenost a bootstrap:

<p align="center">
  <img src="screenshot/mzdisk-info.png" alt="Panel Info" width="100%">
</p>

Geometry - tabulka stop a úpravy vybrané stopy:

<p align="center">
  <img src="screenshot/mzdisk-geometry.png" alt="Panel Geometry" width="100%">
</p>

Boot Sector s bootstrapem IPLPRO:

<p align="center">
  <img src="screenshot/mzdisk-boot.png" alt="Panel Boot Sector" width="100%">
</p>

Údržba - kontrola, defragmentace a formátování:

<p align="center">
  <img src="screenshot/mzdisk-maint.png" alt="Panel Maintenance" width="100%">
</p>

Raw I/O - export a import sektorů nebo bloků:

<p align="center">
  <img src="screenshot/mzdisk-raw-io.png" alt="Okno Raw I/O" width="100%">
</p>

Nastavení:

<p align="center">
  <img src="screenshot/mzdisk-settings.png" alt="Okno Settings" width="100%">
</p>

</details>

<details>
<summary><b>Další okna: Quick Disk</b></summary>

Info - volné místo a nálezy:

<p align="center">
  <img src="screenshot/mzdisk-qd-info.png" alt="Panel Info Quick Disku" width="100%">
</p>

Hexdump celého obrazu:

<p align="center">
  <img src="screenshot/mzdisk-qd-hexdump.png" alt="Panel Hexdump Quick Disku" width="100%">
</p>

Údržba - kontrola, převod, setřesení, expertní opravy a záchrana souborů:

<p align="center">
  <img src="screenshot/mzdisk-qd-maint.png" alt="Panel Maintenance Quick Disku s dialogem Recover files" width="100%">
</p>

</details>

### Technologie GUI
- **SDL3** pro okna a vstup
- **Dear ImGui** s multi-viewport a docking větví
- **OpenGL** backend
- Plně lokalizovatelné rozhraní (locales)

---

## CLI nástroje

Osm specializovaných binárek, každá zaměřená na jednu vrstvu
nebo jeden filesystem. Všechny jsou součástí portable distribuce.

| Nástroj | Popis | Dokumentace |
|---|---|---|
| `mzdsk-info` | Read-only inspekce DSK - geometrie, mapa, boot sektor, hexdump | [docs/cz/tools-mzdsk-info.md](docs/cz/tools-mzdsk-info.md) |
| `mzdsk-create` | Tvorba nových DSK obrazů (presety basic / cpm-sd / cpm-hd / mrs / lemmings + custom geometrie) | [docs/cz/tools-mzdsk-create.md](docs/cz/tools-mzdsk-create.md) |
| `mzdsk-dsk` | Diagnostika a editace DSK kontejneru (info, tracks, check, repair, edit-header, edit-track) | [docs/cz/tools-mzdsk-dsk.md](docs/cz/tools-mzdsk-dsk.md) |
| `mzdsk-fsmz` | Kompletní správa FSMZ (dir, get/put, bootstrap, format, repair, defrag) | [docs/cz/tools-mzdsk-fsmz.md](docs/cz/tools-mzdsk-fsmz.md) |
| `mzdsk-cpm` | Kompletní správa CP/M (dir, get/put/era/ren, attr, map, dpb, format) | [docs/cz/tools-mzdsk-cpm.md](docs/cz/tools-mzdsk-cpm.md) |
| `mzdsk-mrs` | Operace s MRS (info, dir, fat, init, defrag) | [docs/cz/tools-mzdsk-mrs.md](docs/cz/tools-mzdsk-mrs.md) |
| `mzdsk-raw` | Surový přístup k sektorům a blokům, modifikace geometrie | [docs/cz/tools-mzdsk-raw.md](docs/cz/tools-mzdsk-raw.md) |
| `mzdsk-qd` | Obrazy Quick Disku (QDF, MZQ): info, dir, blocks, check, get/put (MZF, MZT, surová data), rename, replace, reorder, delete, create, format, compact, convert, recover, expertní opravy (patch, fix-crc, set-count, export-range) | [docs/cz/tools-mzdsk-qd.md](docs/cz/tools-mzdsk-qd.md) |

Podporované volby napříč nástroji:

- `--output json|csv` (`-o`) - strojově čitelný výstup (pro skriptování)
- `--charset eu|jp|utf8-eu|utf8-jp` - konverze jmen souborů
- `--dump-charset raw|eu|jp|utf8-eu|utf8-jp` - znakový režim v hexdumpu

---

## Rychlý start

```bash
# Vytvoření nového CP/M SD disku
mzdsk-create --preset cpm-sd moje.dsk

# Inspekce obsahu s auto-detekcí FS
mzdsk-info moje.dsk --map

# Import MZF souboru do FSMZ disku
mzdsk-fsmz basic.dsk put program.mzf

# Spuštění GUI (každý další soubor dostane vlastní okno)
mzdisk basic.dsk games.qdf
```

---

## Instalace a build

### Binárky (Windows)

Předkompilované portable ZIP archivy pro Windows jsou k dispozici
v [GitHub Releases](https://github.com/michalhucik/mzdisk/releases).

Portable distribuce obsahuje dvě samostatné složky:

- `mzdisk-gui-<verze>/` - GUI aplikace + všechna potřebná DLL a UI resources + příručka GUI
  (`docs/cz`, `docs/en`, `gui-mzdisk.md` se snímky)
- `mzdisk-cli-<verze>/` - CLI nástroje + dokumentace (`.md`, volitelně i `.html`)

### Build ze zdrojových kódů

Předpoklady:

- CMake 3.16+
- C kompilátor s podporou C11 (GCC 10+ nebo Clang 12+)
- Pro GUI navíc: SDL3 a OpenGL
- V Linuxu si GUI řekne SDL o ovladač videa `x11` (samostatná okna fungují jen s ním), proto
  v relaci Wayland ponechte nainstalovaný `xwayland` a SDL3 sestavené ze zdrojů potřebuje
  vývojové balíčky X11; viz "Linux: samostatná okna a Wayland" v `docs/cz/gui-mzdisk.md`
- Linux, Windows (MSYS2 / MinGW-w64) nebo macOS
- Na macOS: z Homebrew nainstalujte `sdl3`, `gettext` a GNU `coreutils`
  a nastavte `CMAKE_PREFIX_PATH="$(brew --prefix gettext)"`. Pro `make test` přidejte na začátek `PATH`
  i `$(brew --prefix coreutils)/libexec/gnubin`, se systémovými `stat`, `wc` a `od` část testů CLI selže. Aplikaci `mzdisk.app`, která
  jde spustit z Finderu a Homebrew nepotřebuje, vyrobí `make portable-mac`

```bash
# Sdílené knihovny
make libs

# CLI nástroje
make cli

# GUI aplikace
make gui

# Portable distribuce (GUI + CLI, dokumentace v Markdownu i HTML;
# vyžaduje python3 a Python modul `markdown`)
make portable

# Aplikace mzdisk.app v ZIPu (jen macOS)
make portable-mac

# Samostatná HTML dokumentace (generovaná z docs/*/*.md)
make docs-html

# Testy (1818 testů - knihovny, GUI logika, CLI integrační)
make test

# Instalace CLI nástrojů a jejich dokumentace (výchozí /usr/local;
# lze změnit přes PREFIX=, BINDIR=, DOCDIR=, DESTDIR=)
make install
make uninstall
```

> **Poznámka:** `make install` instaluje jen CLI nástroje a jejich
> dokumentaci. GUI aplikace se neinstaluje - je to samostatný adresář
> (`make portable-gui`), který si zkopírujete, kam chcete.

> **Poznámka:** Cíle portable a release vždy vygenerují HTML dokumentaci
> (`docs-html`) a přibalí ji, proto potřebují python3 s modulem `markdown`
> (MSYS2: `mingw-w64-ucrt-x86_64-python-markdown`); bez něj build skončí
> chybou. `make portable-full` zůstává jako alias `make portable`.

Build výstupy:

- `build-libs/` - statické knihovny `.a`
- `build-cli/` - osm CLI binárek
- `build-gui/mzdisk` (Linux, macOS) nebo `build-gui/mzdisk.exe` (Windows)
- `build-tests/` - testovací binárky
- `portable/` - distribuční složky

### Průběžná integrace (CI)

Každý push a pull request do větve `main` na GitHubu spouští workflow
[`.github/workflows/ci.yml`](.github/workflows/ci.yml) (GitHub Actions):

- **Linux (Ubuntu)** - `make libs`, `make cli`, `make gui`, `make test`, potom se GUI spustí pod
  virtuálním X serverem a uloží tři snímky (SDL3 se staví ze zdrojů a ukládá do cache)
- **macOS** - `make libs`, `make cli`, `make gui`, `make test`, `make portable-mac`; `mzdisk.app` se potom spustí,
  uloží tři snímky a otevře soubory stejnou cestou jako z Finderu
- **Windows (MSYS2 UCRT64)** - `make libs`, `make cli`, `make gui`, `make test`,
  `make portable-gui` (kontrola, že balík obsahuje příručku GUI včetně HTML se snímky)

CI používá stejné cíle Makefile jako lokální build. Na macOS bere SDL3,
`gettext` (libintl) a GNU `coreutils` z Homebrew. Aktuální stav ukazuje odznak CI v záhlaví tohoto
souboru; výsledky jednotlivých běhů jsou na záložce
[Actions](https://github.com/michalhucik/mzdisk/actions).

---

## Dokumentace

- [Příručka GUI (cz)](docs/cz/gui-mzdisk.md) &middot; [Příručka GUI (en)](docs/en/gui-mzdisk.md)
- [Dokumentace CLI nástrojů (cz)](docs/cz/) - `tools-mzdsk-*.md`
- [Dokumentace CLI nástrojů (en)](docs/en/)
- [Changelog (cz)](docs/cz/Changelog.md) &middot; [Changelog (en)](docs/en/Changelog.md)

---

## Licence a upozornění

Projekt je distribuován pod licencí **GPLv3** bez jakékoliv záruky.
Balíky GUI obsahují i cizí kód, knihovny a písma s vlastními licencemi;
soupis a texty licencí jsou v balíku v `licenses/README.txt`.

> ⚠️ **Vždy pracujte s kopií DSK obrazu, ne s originálem.**
> Autor projektu neposkytuje žádné záruky a neodpovídá za ztráty
> ani poškození dat způsobené používáním nástrojů projektu mzdisk.

---

## Autor

**Michal Hučík** - [github.com/michalhucik](https://github.com/michalhucik)

Poděkování patří všem autorům historických filesystem specifikací
počítačů Sharp MZ a komunitě retro nadšenců, kteří tyto stroje
udržují při životě.
