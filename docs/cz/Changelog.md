# Changelog

## 2026-12-28

### Opravy GUI z prvních ohlasů z macOS, licence v balících

Opravné vydání. Mění se jen GUI, nástroje CLI jsou stejné jako v 0.9.0
a nové jsou jen v balíku (přibyla licence). Část oprav už obsahovala
náhradní sestavení GUI 0.9.0 `-r2` a `-r3`.

**GUI**

- **Přetažení souboru delšího než 64 KB** mezi disketami CP/M a MRS
  dřív skončilo chybou "Invalid parameter". Takový soubor se teď
  přenese přímo, se jménem, atributy CP/M a adresami MRS. Na FSMZ
  a Quick Disk se nevejde, chybové okno to řekne. Put souboru
  z počítače na CP/M a MRS přijme i soubory nad 64 KB.
- **macOS:** nabídky, přehled zkratek a tipy tlačítek ukazují ⌘ místo
  Ctrl. Souborové dialogy po spuštění z Finderu nezačínají v "/", ale
  ve složce Dokumenty (nebo v naposledy použité složce).
- **macOS:** ostrý text na Retině. Nové okno disku je hned samostatné
  okno stejné velikosti jako hlavní a adresáře FSMZ a MRS v něm
  ukazují jména souborů.
- Spuštění ve složce jiného programu s vlastní `ui_resources/` (např.
  emulátoru) už neukáže okno bez loga a písem: zdroje se hledají
  nejdřív vedle programu.
- Minimalizované hlavní okno nezastaví okna ostatních disků.
- Souborový dialog: složka se souborem, který má ve jméně `%s`, už
  program neshodí; opravený výběr se Shift a Ctrl+A.
- Neúplně zapsaný soubor nastavení (plný disk) nenahradí dosavadní.
- Linux a macOS: druhé spuštění předá dlouhý seznam souborů i na
  pomalém stroji.
- Nová volba `mzdisk --version` vypíše verzi a skončí bez okna.

**Balíky**

- Balík GUI, `mzdisk.app` i balík CLI obsahují `LICENSE` projektu. GUI
  navíc složku `licenses/` s licencemi vloženého kódu, písem, obrázků
  a každé přibalené knihovny.
- `make help` vypíše cíle sestavení, `make clean` uklidí vše, co build
  vyrábí (zipy v `portable/` nechá).

**Release:**

- **mzdisk GUI v0.9.1**
- **mzdisk CLI v0.9.1** (nástroje beze změny proti 0.9.0)

**Změněné verze v tomto release:**

Verze nástrojů ani knihoven se nezměnily.

## 2026-12-18

### Quick Disk, nové uživatelské rozhraní a bezpečnější práce se soubory

Velké vydání. mzdisk nově umí obrazy Quick Disku, GUI dostalo novou
podobu a řada oprav chrání data při ukládání, exportu i přenosu mezi
disky.

**Na co si dát pozor při přechodu z 0.8.3**

- **`mzdsk-raw get`, `put` a `dump`** v automatickém režimu nově
  invertují data podle souborového systému (FSMZ, MRS, P-CP/M80
  10x512). Dříve je četly a psaly tak, jak leží na médiu. Surová data
  dá volba `--noinv`. `--inv` a `--noinv` na stopách 16x256 B dříve
  fungovaly obráceně.
- **`mzdsk-fsmz boot get`** nepřepíše existující soubor bez
  `--overwrite`, stejně jako `get`. `boot --ftype` přijme jen typ `03`,
  jiný bootstrap ROM nezavede.
- **`mzdsk-dsk repair`** soubor vůbec nezmění, když obraz obsahuje
  neopravitelnou chybu.
- **`Free:` u FSMZ** v `mzdsk-fsmz` a `mzdsk-info` (i `free_blocks`
  v JSON a CSV) ukazuje totéž co `DIR` v disketovém BASICu, dříve
  o blok víc.
- **Nastavení GUI** je nově v uživatelském adresáři místo pracovního.
  Při prvním startu se převezme ze starých souborů, ty zůstanou beze
  změny.

**Quick Disk (QDF a MZQ)**

- **Nový nástroj `mzdsk-qd`:** výpis souborů a bloků, kontrola, přenos
  souborů ve formátu MZF, MZT i surových dat, přejmenování, náhrada,
  změna pořadí a mazání souborů, nový obraz, formátování, setřesení
  (`compact`), převod mezi QDF a MZQ, záchrana souborů z poškozeného
  obrazu (`recover`) a expertní zásahy do bajtů.
- **GUI** otevře obraz Quick Disku stejně jako disketu. Má pro něj
  panely Info, Track (mapa stopy s bloky a mezerami), Hexdump, Directory
  a Maintenance. Nový obraz se zakládá v okně New Disk.
- **Přetahování** funguje i mezi Quick Diskem a disketami. Přesun
  (Ctrl) smaže zdroj, až když jsou všechny soubory v cíli zapsané
  a ověřené, a předem řekne, co by se převodem ztratilo.
- Měnit soubory jde jen v obrazu bez nálezů. Převod, záchrana a expertní
  zásahy zapisují vždy do nového souboru, nikdy do zdroje.
- `mzdsk-info` obraz Quick Disku pozná a vypíše jeho souhrn.

**GUI - nové rozhraní**

- **Nový vzhled:** jedno tmavé téma, nová písma a ikony. V Settings se
  volí jen měřítko 75-150 %, volby tématu a písma zanikly.
- **Levá navigace místo záložek:** Info, Geometry, Boot Sector, Block
  Map, Hexdump, Directory a Maintenance, také přes Ctrl+1 až Ctrl+7.
- **Adresáře CP/M, FSMZ a MRS** mají stejné ovládání: výběr jako
  v průzkumníku, filtr jména, kontextové menu, klávesy Delete a F2
  a sloupec s detailem souboru.
- **Block Map** nahrazuje Alloc Map a FAT Map a obarví bloky podle
  souborů. **Geometry** spojuje přehled stop s jejich úpravou.
- **Hexdump** má inspektor kurzoru a automatickou inverzi. Neuložená
  editace se neztratí, před zavřením, uložením i přechodem jinam se
  program zeptá.
- **Dialogy** jsou jednotné. Nevratnou akci nepotvrdí Enter a chyby
  ukazují soubor a důvod v jazyce programu.
- **Příručka** je součástí balíku a otevře ji F1. Nabídka Help má také
  přehled klávesových zkratek.

**GUI - soubory a okna**

- **Otevírání souborů zvenku:** obraz jde zadat jako parametr, otevřít
  přes "Otevřít v programu" nebo pustit do okna. MZF puštěný do
  adresáře se uloží na disk. Druhé spuštění předá soubor už běžícímu
  programu, samostatný proces spustí `--new-process`.
- **Souborový dialog** si pamatuje poslední složky a umí záložky.
- **Save se zeptá,** když soubor na disku mezitím změnil jiný program
  nebo jiné okno. Save As, New Disk a Get nepřepíšou soubor otevřený
  v jiném okně.
- **Put a Get se při shodě jmen zeptají,** zda soubor přeskočit,
  přejmenovat, nebo přepsat. Když se při přepisu nový soubor na disk
  nevejde, starý na něm zůstane.
- **Během defragmentace** nejde okno zavřít ani uložit a ukončení
  programu umí počkat, až doběhne.
- **Linux:** samostatná okna fungují i v relaci Wayland (přes XWayland).
- **macOS:** GUI jde nově sestavit. Automatické testy prochází, ručně
  zatím vyzkoušené není. Místo Ctrl se tam ve zkratkách používá Cmd.

**CLI, formáty a knihovny**

- **Bezpečné ukládání DSK** (CLI i GUI): než se přepíše originál,
  vznikne vedle něj úplná kopie `<jméno>.rescue-<datum>-<čas>.<přípona>`
  a po úspěchu se smaže. Při selhání nástroj vypíše, kde kopie zůstala.
  Svazek proto potřebuje místo i na kopii.
- **Soubory BASICu 03h (BSD) a 04h (BRD) na FSMZ:** `mzdsk-fsmz` i GUI
  respektují jejich skutečné rozložení na disku. Dříve `era` a `repair`
  mohly uvolnit bloky cizích souborů a `defrag` tyto soubory poškodil.
- **Sharp P-CP/M80:** existující diskety 8x512 a 10x512 se rozpoznají
  a jdou číst i zapisovat (`--format pcpm80` a `pcpm80-10`). Nové se
  nevytváří.
- **Useknuté a nestandardní DSK:** `mzdsk-dsk check` pozná chybějící
  konec obrazu a `repair` ho doplní. Obrazy se sektory různých velikostí
  se čtou a zapisují správně a `repair` je už nezkrátí.
- **Plný svazek:** export souboru i vytvoření disku skončí chybou. Dříve
  ohlásily úspěch a nechaly useknutý soubor.
- **Get do existujícího delšího souboru** nahradí celý jeho obsah
  a nepřepíše obraz, ze kterého se čte.
- **Přejmenování na CP/M a MRS** odmítne zástupné a řídicí znaky.
- **JSON** vypisuje jména v UTF-8 správně (`--charset utf8-*`).

**Sestavení**

- Balíky GUI i CLI obsahují HTML dokumentaci vždy, sestavení proto
  potřebuje Python 3 s modulem `markdown`.
- CI sestavuje a testuje i GUI, a to na Linuxu, macOS i Windows.

**Release:**

- **mzdisk GUI v0.9.0**
- **mzdisk CLI v0.9.0**

**Změněné verze v tomto release:**

| Komponenta             | Verze            |
|------------------------|------------------|
| `mzdsk-cpm`            | 1.19.1 -> 1.21.1 |
| `mzdsk-create`         | 1.2.5 -> 1.2.7   |
| `mzdsk-dsk`            | 1.6.0 -> 1.7.1   |
| `mzdsk-fsmz`           | 1.14.3 -> 1.15.3 |
| `mzdsk-info`           | 1.4.6 -> 1.6.1   |
| `mzdsk-mrs`            | 2.12.1 -> 2.12.3 |
| `mzdsk-qd`             | nový, 1.3.2      |
| `mzdsk-raw`            | 2.2.10 -> 2.3.2  |
| `dsk` (lib)            | 2.1.0 -> 2.3.0   |
| `dsk_tools` (lib)      | 3.4.0 -> 3.7.0   |
| `generic_driver` (lib) | 2.1.5 -> 2.2.1   |
| `mzdsk_cpm` (lib)      | 2.6.0 -> 2.9.0   |
| `mzdsk_detect` (lib)   | 1.0.0 -> 1.3.0   |
| `mzdsk_global` (lib)   | 1.3.0 -> 2.1.0   |
| `mzdsk_ipldisk` (lib)  | 1.5.1 -> 1.7.3   |
| `mzdsk_mrs` (lib)      | 2.6.0 -> 2.7.0   |
| `mzdsk_qd` (lib)       | nová, 1.13.2     |
| `mzdsk_tools` (lib)    | 1.2.0 -> 1.2.1   |
| `mzf` (lib)            | 2.0.2 -> 2.1.2   |
| `output_format` (lib)  | 1.1.1 -> 1.1.2   |
| `qd` (lib)             | nová, 0.4.2      |

Ostatní knihovny beze změny.

## 2026-11-14

### Délka dat sektoru v DSK obrazech, make install

Opravné vydání.

- **DSK obrazy mají vyplněnou délku dat sektoru.** Formát Extended CPC
  DSK ukládá u každého sektoru v Sector Info skutečnou délku dat
  (offset 6-7). Nástroje mzdisk toto pole dosud nechávaly nulové, takže
  každý vytvořený obraz deklaroval sektory nulové délky. Nástroje
  mzdisk takové obrazy čtou bez potíží, programy, které se polem
  řídí, ale mohou sektory vidět jako prázdné. Nově se délka zapisuje
  při tvorbě obrazu i při změnách geometrie (CLI i GUI).
- **Oprava starších obrazů:** `mzdsk-dsk <obraz.dsk> repair` doplní
  chybějící délky. Sektorová data, ID sektorů ani FDC statusy se
  nemění.
- **`mzdsk-dsk check`** hlásí nulovou délku jako opravitelnou chybu
  `ZERO_DATALEN`. **Změna chování:** nad obrazem vytvořeným starší
  verzí proto `check` vrací 1, dokud se neprovede `repair`.
- **`mzdsk-dsk tracks`** vypisuje u sektorů nový sloupec `DataLen`.
- **`make install` a `make uninstall`:** souhrnné cíle pro instalaci
  CLI nástrojů a jejich dokumentace (`install-cli` +
  `install-cli-docs`). GUI se neinstaluje, distribuuje se jako
  adresář z `make portable-gui`.
- **Testy:** dočasné adresáře se berou z prostředí (`TMPDIR`, `TEMP`,
  `TMP`) místo natvrdo `/tmp`; na Windows už testy nevyžadují adresář
  `\tmp` na aktuálním disku.

**Release:**

- **mzdisk GUI v0.8.3**
- **mzdisk CLI v0.8.3**

**Změněné verze v tomto release:**

| Komponenta        | Verze          |
|-------------------|----------------|
| `mzdsk-dsk`       | 1.5.7 -> 1.6.0 |
| `dsk` (lib)       | 2.0.7 -> 2.1.0 |
| `dsk_tools` (lib) | 3.3.0 -> 3.4.0 |

Ostatní CLI nástroje a knihovny beze změny.

## 2026-11-10

### Opravy typů souborů FSMZ, sestavení na macOS a CI

Opravné vydání.

- **`mzdsk-fsmz chtype`** odmítne typ `00`. Dříve prošel a položku
  označil jako smazanou: soubor zmizel z adresáře, ale jeho bloky
  zůstaly obsazené. Platný rozsah je `01`-`FF`, stejně jako u
  `set --ftype`.
- **GUI, FSMZ adresář:** typ souboru `05` se zobrazoval jako "BRD"
  (stejně jako `04`), správně je "RB".
- **Dokumentace CLI:** opraveny zkratky typů souborů a příklad výstupu
  `dir` u `mzdsk-fsmz`, ID sektoru v příkladu Lemmings u `mzdsk-raw`
  a příklad `--format-basic`; doplněny volby `--overwrite` a
  `--yes` / `-y` u `mzdsk-fsmz`, `mzdsk-cpm` a `mzdsk-mrs`. README
  uvádělo `--format json|csv` místo správného `--output json|csv`.
- **macOS:** knihovny, CLI nástroje a testy jdou sestavit i na macOS.
  GUI se tam zatím nesestavuje.
- **CI:** každý push do `main` na GitHubu sestaví projekt a spustí
  testy na Linuxu, macOS a Windows (GitHub Actions).
- Knihovna `sharpmz_ascii` povýšena na 2.2.1 (nové znakové sady
  KOI8-CS a display kódy; mzdisk je zatím nepoužívá, chování nástrojů
  se nemění).

**Release:**

- **mzdisk GUI v0.8.2**
- **mzdisk CLI v0.8.2**

**Změněné verze v tomto release:**

| Komponenta            | Verze            |
|-----------------------|------------------|
| `mzdsk-fsmz`          | 1.14.2 -> 1.14.3 |
| `sharpmz_ascii` (lib) | 2.1.1 -> 2.2.1   |

Ostatní CLI nástroje a knihovny beze změny.

## 2026-05-27

### Oprava čtení MRS disků s originálním layoutem (Veselý 1993)

Bugfix release - opravuje čtení disků naformátovaných originálním
MRS driverem (typicky 720 KB DSK obrazy s 54+ soubory). Před opravou
se v adresáři objevovaly nesmyslné záznamy poskládané z FAT bajtů
a soubory s datovými bloky >= 1024 byly nečitelné ("Format error"
v GUI při exportu).

**Release:**

- **mzdisk GUI v0.8.1**
- **mzdisk CLI v0.8.1**

**Změněné verze v tomto release:**

| Komponenta         | Verze            |
|--------------------|------------------|
| `mzdsk-mrs`        | 2.12.0 -> 2.12.1 |
| `mzdsk_mrs` (lib)  | 2.5.0 -> 2.6.0   |

Ostatní CLI nástroje a knihovny beze změny.

## 2026-04-22

### Zveřejnění projektu na GitHubu

První veřejné vydání projektu **mzdisk** - sady nástrojů a GUI
aplikace pro správu diskových obrazů počítačů Sharp MZ-700,
Sharp MZ-800 a Sharp MZ-1500. Projekt navazuje na starší
**FSTOOLS** a nahrazuje jej.

**Release:**

- **mzdisk GUI v0.8.0**
- **mzdisk CLI v0.8.0**

**Verze jednotlivých CLI nástrojů v tomto release:**

| Nástroj        | Verze   |
|----------------|---------|
| `mzdsk-info`   | 1.4.6   |
| `mzdsk-create` | 1.2.5   |
| `mzdsk-dsk`    | 1.5.7   |
| `mzdsk-fsmz`   | 1.14.2  |
| `mzdsk-cpm`    | 1.19.1  |
| `mzdsk-mrs`    | 2.12.0  |
| `mzdsk-raw`    | 2.2.10  |
