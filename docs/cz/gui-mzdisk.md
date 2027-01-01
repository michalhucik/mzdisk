# mzdisk - Příručka GUI

Verze aplikace: 0.9.1. Součást projektu [mzdisk](https://github.com/michalhucik/mzdisk/).

> **Upozornění:** Vždy pracujte s kopií DSK obrazu, ne s originálem.
> Autor projektu neposkytuje žádné záruky a neodpovídá za ztráty ani
> poškození dat způsobené používáním nástrojů projektu mzdisk. Projekt
> je distribuován pod licencí GPLv3 bez záruky.

mzdisk je grafický správce diskových obrazů počítačů Sharp MZ (MZ-700, MZ-800, MZ-1500)
ve formátu Extended CPC DSK. Ukazuje geometrii disku, boot sektor, mapu bloků a hexdump
sektorů a spravuje soubory na třech souborových systémech:

- **FSMZ** - diskový formát MZ-BASIC (jména v Sharp MZ ASCII, soubory MZF),
- **CP/M** - Sharp LEC CP/M 2.2 (formáty SD a HD) a existující diskety Sharp P-CP/M80
  (8x512B i 10x512B s invertovanými daty),
- **MRS** - souborový systém MRS.

Otevírá i obrazy Quick Disku (QDF a MZQ) a spravuje jejich soubory, viz oddíl Quick Disk
v kapitole 3.

Tytéž operace nabízejí na příkazové řádce nástroje `mzdsk-*` (viz
kapitolu 7 Kam dál).

Snímky v této příručce ukazují malé ukázkové disky s neutrálním obsahem, vytvořené pro tuto
příručku nástroji CLI (`mzdsk-create`, `mzdsk-fsmz`, `mzdsk-cpm`, `mzdsk-mrs`, `mzdsk-qd`).
Soubory disků (`sample-fsmz.dsk`, `sample-cpm.dsk`, `sample-mrs.dsk`, `sample-lemmings.dsk`,
`sample-qd.qdf`) nejsou součástí distribuce.

Příručka uvádí názvy prvků tak, jak je GUI zobrazuje v češtině.

## 1. Spuštění

Spusťte `mzdisk` (na Windows `mzdisk.exe`). Aplikace hledá písma a ikony (`ui_resources/`)
a překlady (`locale/`) nejdřív v adresáři programu a když tam nejsou, v aktuálním pracovním
adresáři. Portable balík proto jde spustit i zástupcem nebo z jiného adresáře. mzdisk se do
systému neinstaluje.

Disky se otevírají z menu, z úvodní obrazovky, puštěním souboru do okna nebo jako parametr:

```
mzdisk [volby] [soubor...]
```

První soubor se otevře v hlavním okně, každý další v novém. Totéž udělá puštění obrazů na ikonu
programu nebo jeho zástupce a příkaz systému Otevřít v programu.

**Druhé spuštění.** Když už mzdisk běží, další spuštění mu soubory předá a skončí. Soubor se
otevře v prázdném okně, jinak v novém; je-li už otevřený, jeho okno se jen zvedne. Spuštění bez
souboru otevře nové prázdné okno. Samostatný program spustí volba `--new-process` nebo Soubor >
Nová instance aplikace. Když volbu přidáte do zástupce, platí i pro soubory puštěné na jeho ikonu.
Programy s různým adresářem nastavení (`MZDISK_CONFIG_DIR`) o sobě nevědí.

**Puštění souborů do okna.** Obraz disku se otevře v okně, do kterého jste ho pustili, pokud je
prázdné, jinak v novém. Soubory MZF puštěné do okna s otevřeným panelem Adresář se uloží na disk
v tomto okně, při shodě jmen se mzdisk zeptá. Jinde MZF otevřít nejde.

| Volba | Popis |
|-------|-------|
| `--new-process` | Spustí samostatný program i tehdy, když už mzdisk běží. |
| `--version` | Jen vypíše verzi (`mzdisk 0.9.1`) a skončí, okno neotevře. Platí, jen když je jediným parametrem. |
| `--` | Konec voleb: vše za ním jsou soubory, i když začínají pomlčkou. |
| `--console` | Jen Windows: otevře konzolové okno pro diagnostický výstup (chyby a varování jdou na stderr). |
| `--ui-dpi-scale X` | Nastaví měřítko displeje 0.5 až 4.0 místo hodnoty, kterou hlásí monitor. Měřítko UI z Nastavení se uplatní navíc. |
| `--video-driver D` | Ovladač videa SDL. `auto` (výchozí): v Linuxu a BSD `x11` (přes XWayland) se zálohou `wayland`, jinde výchozí ovladač SDL. Jiná hodnota jde do SDL tak, jak je (jeden ovladač nebo seznam oddělený čárkami), a přebije proměnnou prostředí `SDL_VIDEO_DRIVER`; když ovladač nejde použít, mzdisk skončí chybou. Viz oddíl Linux: samostatná okna a Wayland. |

Volby začínající `--shot-` pořizují snímky pro dokumentaci a k běžné práci nejsou potřeba.

### macOS: aplikace mzdisk.app

`make portable-mac` vyrobí ZIP s aplikací `mzdisk.app`. Má v sobě všechny knihovny, písma, překlady i tuto příručku.
Přesuňte ji do složky Aplikace a spusťte jako jiné programy.

**První spuštění.** Aplikace není podepsaná certifikátem vývojáře Apple, proto ji macOS po stažení zablokuje. Pokuste se ji
otevřít, potom v Nastavení systému > Soukromí a zabezpečení klikněte u mzdisku na tlačítko pro otevření i přesto a potvrďte.
Stačí to jednou. V Terminálu totéž udělá `xattr -dr com.apple.quarantine /Applications/mzdisk.app`.

**Soubory.** Obrazy DSK, QDF a MZQ jde pustit na ikonu ve Finderu i v Docku nebo je otevřít přes Otevřít v aplikaci. Běžící
mzdisk je otevře v prázdném okně, jinak v novém; je-li otevřený nějaký dotaz, počkají, až na něj odpovíte.

Program sestavený jen přes `make gui` takhle soubory z Finderu nepřevezme a potřebuje knihovny z Homebrew.

### Linux: samostatná okna a Wayland

Další okna disků (File > New Window) a dialogy mimo hlavní okno jsou samostatná okna systému
jen s ovladačem videa SDL `x11`. Pod Waylandem je knihovna ImGui jako samostatná okna
nepodporuje, protože Wayland programu nedovolí okna umisťovat ani zjistit polohu myši mimo
vlastní okna; zůstanou pak uvnitř hlavního okna.

mzdisk si proto v Linuxu (a BSD) sám řekne o `x11`; v relaci Wayland běží přes XWayland.
Když X11 nejde (není XWayland, proměnná `DISPLAY` není nastavená), použije `wayland`. Zvolený
ovladač vypíše při startu na stderr (`SDL video driver: x11`). Volba `--video-driver` nebo
proměnná prostředí `SDL_VIDEO_DRIVER` toto pravidlo přebijí; s `--video-driver wayland`
zůstanou okna uvnitř hlavního okna. Pod X11 mzdisk při tahu okna čte polohu myši a puštění
tlačítka z globálního stavu myši, protože SDL je po vyjetí kurzoru z okna přestane hlásit a okno
by se zaseklo.

Nastavení mzdisk ukládá do `mzdisk.ini` a rozložení oken do `mzdisk-imgui.ini`, oba soubory
v uživatelském adresáři nastavení, který nezávisí na pracovním adresáři:

| Systém | Adresář nastavení |
|--------|-------------------|
| Windows | `%APPDATA%\mzdisk\` |
| macOS | `~/Library/Application Support/mzdisk/` |
| Linux | `~/.local/share/mzdisk/` (zohlednění `$XDG_DATA_HOME`, je-li nastavená, je [neověřeno]) |

Jiný adresář lze zadat proměnnou prostředí `MZDISK_CONFIG_DIR`; použije se tak, jak je zadán,
a chybějící adresář se založí. Pokud ho nejde založit nebo do něj zapsat, mzdisk vypíše
varování na stderr a použije výchozí adresář. Nejde-li použít ani ten, použije se nouzově
pracovní adresář (s varováním), aby se aplikace kvůli nastavení nikdy nezastavila. Skutečnou
cestu ukazuje Nastavení v oddílu **Adresář nastavení**.

Po spuštění z příkazového řádku se okno mzdisku jednou vynese nad konzoli, aby nezůstalo pod
ní. Proměnná prostředí `MZDISK_NO_WINDOW_RAISE` s hodnotou jinou než prázdnou a `0` to vypne
(okno pak zůstane za aplikací, ze které se spustilo).

Při prvním startu, kdy v adresáři nastavení ještě `mzdisk.ini` není, mzdisk převezme dosavadní
`mzdisk.ini` (a `mzdisk-imgui.ini`) z pracovního adresáře, případně z adresáře programu.
Soubory se zkopírují a staré zůstanou beze změny; používá je už jen mzdisk 0.8.3 a starší.
Další starty už nic nepřebírají. Když běží několik instancí mzdisk se stejným adresářem
nastavení, změna jazyka nebo měřítka UI v jedné z nich se projeví i v ostatních.

**Změny se dělají v paměti.** Otevřený disk se načte do paměti a každá operace (kopírování
souborů, editace sektorů, formátování) mění jen tuto kopii. Soubor DSK na disku se změní až
příkazem **Uložit** nebo **Uložit jako...**. Do té doby vrátí **Znovu načíst DSK obraz** disk
do naposledy uloženého stavu.

## 2. Okno

![Úvodní obrazovka](img/gui-empty.png)

Okno bez disku ukazuje úvodní obrazovku: tlačítka **Otevřít disk...** a **Nový disk...**,
seznam **NEDÁVNÉ** (nejvýš 6 naposledy otevřených disků; Shift+klik otevře disk v novém okně)
a upozornění. Stavový řádek hlásí "Žádný disk není načten". V nízkém okně se úvodní obrazovka
nejdřív posune výš; když se seznam NEDÁVNÉ ani pak nevejde, dostane svislý posuvník (kolečko
myši nad seznamem ho posouvá). V extrémně nízkém okně může být konec upozornění oříznutý.

### Menu

| Menu | Položka | Zkratka | Popis |
|------|---------|---------|-------|
| Soubor | Nové okno | Ctrl+N | Otevře nové prázdné okno v téže aplikaci (nejvýš 16 oken). |
| Soubor | Nový disk... | | Otevře okno Vytvořit nový disk. |
| Soubor | Otevřít disk... | Ctrl+O | Otevře DSK obraz nebo obraz Quick Disku (QDF, MZQ) v tomto okně. |
| Soubor | Otevřít nedávné | | Nejvýš 10 posledních disků; Shift+klik otevře v novém okně; **Vymazat nedávné** seznam vyprázdní. |
| Soubor | Uložit | Ctrl+S | Zapíše změny do souboru DSK. Povolené jen s neuloženými změnami. Když se soubor mezitím změnil, nejdřív se zeptá, viz níže. |
| Soubor | Uložit jako... | Ctrl+Shift+S | Uloží disk do nového souboru; okno pak pracuje s novým souborem. Soubor otevřený v jiném okně nepřepíše ("Soubor je otevřený v jiném okně."). |
| Soubor | Uložit kopii jako... | | Uloží kopii disku do jiného souboru; okno dál pracuje se svým souborem a neuložené změny zůstanou. Soubor otevřený v jiném okně nepřepíše. |
| Soubor | Zavřít disk | Ctrl+W | Zavře disk. Hlavní okno se vrátí na úvodní obrazovku, jiné okno se zavře. |
| Soubor | Nastavení... | | Otevře okno Nastavení. |
| Soubor | Nová instance aplikace | Ctrl+Shift+N | Spustí další, nezávislý proces mzdisk. |
| Soubor | Ukončit | Ctrl+Q | Ukončí aplikaci. |
| Zobrazení | (seznam panelů) | Ctrl+1 až Ctrl+7 | Přepne panel, viz níže. |
| Nápověda | Uživatelská příručka | F1 | Otevře tuto příručku ve webovém prohlížeči nebo v programu přiřazeném k souboru, viz oddíl Uživatelská příručka v kapitole 4. |
| Nápověda | Klávesové zkratky... | | Okno se všemi klávesovými zkratkami, viz oddíl Klávesové zkratky v kapitole 4. |
| Nápověda | Web projektu | | Otevře https://github.com/michalhucik/mzdisk ve webovém prohlížeči. |
| Nápověda | Nahlásit chybu | | Otevře https://github.com/michalhucik/mzdisk/issues ve webovém prohlížeči. |
| Nápověda | O programu mzdisk... | | Verze, seznam verzí knihoven a externích závislostí. |

Každé okno má vlastní menu, takže Soubor > Otevřít, Uložit nebo Zavřít disk pracují s diskem
právě tohoto okna. Zkratky platí v okně, které mělo naposledy fokus. Neplatí, dokud je otevřený
dialog nebo dokud píšete do textového pole (týká se to i F1).

Když se pro Web projektu nebo Nahlásit chybu nepodaří spustit webový prohlížeč, chybové okno
ukáže adresu, abyste ji mohli otevřít ručně.

Má-li disk neuložené změny, mzdisk se nejdřív zeptá:

- Otevřít, Otevřít nedávné a Zavřít disk nabídnou **Uložit**, **Neukládat** nebo **Zrušit**,
- Znovu načíst se zeptá, zda disk znovu načíst ze souboru; všechny neuložené změny se
  zahodí (červené tlačítko **Znovu načíst**),
- Ukončit vypíše všechny disky s neuloženými změnami a nabídne **Uložit vše**, **Zahodit vše**
  nebo **Zrušit**.

Když uložení selže, disk zůstane otevřený s neuloženými změnami.

Tentýž soubor jde otevřít ve více oknech; každé okno má vlastní kopii disku. Když se soubor od načtení
nebo posledního uložení v tomto okně změnil (uložilo ho jiné okno nebo jiný program), mzdisk ho při
ukládání nepřepíše a zeptá se oknem **Soubor se na disku změnil**:

- **Zrušit** (také Enter a Esc) nic neuloží. Zavření, otevření jiného disku nebo ukončení, před kterým se
  ukládalo, se neprovede a okno zůstane s neuloženými změnami,
- **Uložit jako...** otevře výběr jiného souboru, původní soubor zůstane, jak je. Čekající zavření,
  otevření nebo ukončení se zruší,
- **Přepsat** uloží disk tohoto okna přes změněný soubor a čekající akce pokračuje. Změny, které v souboru
  udělal někdo jiný, se zahodí. Tlačítko je první půlsekundu po otevření okna neaktivní, aby ho nestiskl
  dvojklik.

Při **Uložit vše** se nezměněné soubory uloží rovnou a na změněné se mzdisk ptá postupně, okno po okně.
Když uložení některého disku selže a ukončení se pak v dotazu zruší, jeho okno chybu ukáže i s cestou
obnovovací kopie. Porovnává se obsah souboru; přepsání stejným obsahem nevadí. Změny dvou oken mzdisk
neslučuje.

Na změněný soubor se mzdisk může zeptat i po vlastním nezdařeném uložení: když zápis do souboru selže
uprostřed, soubor už není takový, jaký se načetl, i když ho nikdo jiný nezměnil.

### Lišta

| Tlačítko | Popis |
|----------|-------|
| **Otevřít** | Totéž jako Soubor > Otevřít disk... (Ctrl+O). |
| **Uložit** | Totéž jako Soubor > Uložit (Ctrl+S). |
| Znovu načíst (ikona kruhové šipky, bublina "Znovu načíst DSK obraz", u Quick Disku "Znovu načíst obraz Quick Disku") | Znovu načte soubor a zahodí všechny změny v paměti. |
| **Nový disk** | Totéž jako Soubor > Nový disk.... |
| Nové okno (ikona okna) | Totéž jako Soubor > Nové okno (Ctrl+N). |

### Karta disku a navigace

Vlevo je karta se jménem souboru, rozpoznaným souborovým systémem (například `FSMZ`,
`CP/M SD`, `Jen boot`) a velikostí disku. Pod ní navigace nabízí sedm panelů ve třech
skupinách:

| Skupina | Panel | Zkratka |
|---------|-------|---------|
| Disk | Info | Ctrl+1 |
| Disk | Geometrie | Ctrl+2 |
| Disk | Boot sector | Ctrl+3 |
| Data | Mapa bloků | Ctrl+4 |
| Data | Hexdump | Ctrl+5 |
| Souborový systém | Adresář | Ctrl+6 |
| Souborový systém | Údržba | Ctrl+7 |

Adresář a Údržba existují jen na disku s rozpoznaným souborovým systémem (FSMZ, CP/M nebo
MRS). Na ostatních discích skupina Souborový systém hlásí "Souborový systém nerozpoznán".
Quick Disk má jiné panely, viz oddíl Quick Disk v kapitole 3.

Přepnutí na jiný panel zavře souborový dialog, který má otevřený panel tohoto okna (například
cíl Exportu). Dialogy Otevřít disk, Uložit jako a Raw I/O zůstanou otevřené.

### Stavový řádek

Levá část ukazuje výsledek poslední operace:

- zeleně "*operace* - OK" - operace proběhla,
- jantarově "*operace* - N souborů s chybami" - operace proběhla a našla problémy (například
  Kontrola extentů),
- červeně "*operace* - CHYBA" - operace se nedokončila; důvod ukáže chybové okno,
- jantarově "Defragmentace N / M" - běží defragmentace.

Pravá část ukazuje počet stop disku.

### Chyby při otevírání disku

Když disk nejde otevřít, chybové okno ukáže soubor a důvod. Jde-li soubor přečíst, ale
kontejner DSK není platný, okno doporučí zkontrolovat obraz příkazem `mzdsk-dsk check`
a opravit ho příkazem `mzdsk-dsk repair` (viz `tools-mzdsk-dsk.md`). Disk, který byl v okně
otevřený předtím, zůstane beze změny.

## 3. Panely

### Info

![Info](img/gui-info.png)

Souhrn disku: souborový systém, počet a velikost bloků a pruh s obsazeným a volným místem.
Karty pod ním ukazují:

- **GEOMETRIE** - celkový počet stop, strany, celkovou velikost a tabulku skupin stop (počet
  sektorů, velikost sektoru, normální nebo invertovaná data),
- **SOUBOROVÝ SYSTÉM** - rozdělení místa podle druhu bloků (například systémová oblast,
  obsazené, volné), rozložení disku (souborová oblast, adresář) a položky adresáře; u CP/M
  i blok parametrů disku,
- **BOOTSTRAP** - jméno, typ a velikost zaváděcího programu, pokud ho disk má. **Zobrazit
  v panelu Boot sector** přepne na panel Boot sector.

Čísla pocházejí ze stejného výpočtu jako Mapa bloků, takže oba panely souhlasí. Liší-li se
na FSMZ čítač obsazených bloků v DINFO od alokační bitmapy, Info ukáže upozornění; opraví ho
tlačítko **Opravit** v Údržbě.

Některé programy ukládají obrazy, jejichž hlavička uvádí víc stop, než kolik jich soubor
obsahuje, a přebývající stopy označuje jako neformátované. Takový disk se otevře se stopami,
které v souboru jsou. Stavový řádek po otevření jantarově hlásí "Otevřít - 1 nález" a karta
GEOMETRIE ukáže upozornění s počty stop. Soubor se tím nemění; hlavičku srovná příkaz
`mzdsk-dsk repair` (viz `tools-mzdsk-dsk.md`).

### Geometrie

![Geometrie](img/gui-geometry.png)

Tabulka vypisuje všechny stopy se stranou, počtem a velikostí sektorů a náčrtem rozložení
sektorů (invertované stopy jsou zvýrazněné, "inv"). Po sobě jdoucí stopy se stejným
rozložením jsou sloučené do skupiny, kterou jde rozbalit (například "2-15 x 14"). Stopa se
sektory různých velikostí se ukáže jako "N sektorů, smíšené".

Pravý sloupec upravuje vybranou stopu:

- **GEOMETRIE** - Sektory, Velikost sektoru, Pořadí sektorů (Normální, S prokládáním (LEC),
  S prokládáním (LEC HD), Vlastní) a Výplň. **Změna stopy** stopu znovu sestaví; stávající
  data na stopě se ztratí.
- **ID SEKTORŮ** - ID sektorů v pořadí na stopě. **Preset** s tlačítkem **Vyplnit** je doplní,
  nebo můžete napsat každé ID. **Zapsat ID sektorů** mění jen hlavičku stopy, data sektorů
  zůstanou.

Když je **Změna stopy** nebo **Zapsat ID sektorů** zakázaná, důvod je hned pod tlačítkem
(například že hodnoty odpovídají hlavičce stopy nebo že mapa sektorů nemá jedno ID pro každý
sektor).

Nad tabulkou:

- **Přidat stopy...** přidá stopy na konec obrazu se zvolenou geometrií,
- **Zmenšit obraz...** odebere stopy z konce. Data na odebraných stopách se ztratí.
  U oboustranného disku musí počet stop zůstat sudý.

### Boot sector

![Boot sector](img/gui-boot.png)

Panel ukazuje IPLPRO hlavičku v bloku 0 (jméno, typ souboru, velikost, počáteční a exec
adresu, počáteční blok, počet a rozsah bloků, typ bootstrapu) a na FSMZ blok DINFO (svazek
Master nebo Slave, začátek souborové oblasti, obsazené bloky, poslední blok). Na disku CP/M
karta **SYSTÉMOVÉ STOPY** vypisuje rezervované stopy s CCP, BDOS a BIOS. **Kódování názvů**
volí zobrazení jména v Sharp MZ ASCII (viz kapitolu 6).

Lišta:

| Tlačítko | Popis |
|----------|-------|
| **Export** | Vyexportuje bootstrap do souboru MZF. Vyžaduje platnou IPLPRO hlavičku. |
| **Import** | Naimportuje soubor MZF jako bootstrap: **Bottom...** (bloky za blokem 0 až po limit z karty BOTTOM BOOTSTRAP, libovolný souborový systém), **Normální...** (v souborové oblasti) nebo **Over...** (za oblastí bitmapy DINFO). Normální a Over vyžadují plný disk FSMZ. Import funguje jen na disku bez platného bootstrapu; nejdřív použijte Smazat. |
| **Přejmenovat** | Změní jméno bootstrapu. |
| **Nastavit** | Změní počáteční a exec adresu v hlavičce. Typ se nemění, ROM zavádí jen typ 03. |
| **Smazat** | Odstraní bootstrap z disku (červené potvrzení). |

Export, Přejmenovat, Nastavit a Smazat vyžadují platnou IPLPRO hlavičku.

Karta **BOTTOM BOOTSTRAP** ukazuje, kolik bloků smí bootstrap Bottom zabrat. Volba **Zachovat
FSMZ kompatibilitu (Mini režim)** platí pro Import > Bottom; bez ní disk přestane být
kompatibilní s FSMZ.

### Mapa bloků

![Mapa bloků](img/gui-map.png)

Mřížka všech alokačních bloků souborového systému (CP/M, FSMZ i MRS vypadají stejně). Barvy
označují systémové bloky, adresář, volné bloky a soubory; každý soubor má vlastní barvu
z palety 8 barev. Řádek **BOOT STOPA** ukazuje boot stopu disků, které ji mají. **VYUŽITÍ**
vypisuje počty bloků podle druhu, **SOUBORY** soubory s počtem bloků.

Klik na blok nebo soubor soubor vybere: jeho bloky se zvýrazní a **VYBRÁNO** ukáže jméno
souboru, uživatele CP/M, počet bloků, počet fragmentů, blok pod kurzorem a jeho stopu
a sektor. Klávesy: šipky nahoru a dolů posouvají výběr v seznamu souborů, Enter provede
**Zobrazit v adresáři** (přepne na Adresář s vybraným souborem), Esc výběr zruší. Najetí na
blok ukáže jeho číslo, stopu a sektor.

### Hexdump

![Hexdump](img/gui-hexdump.png)

Prohlížeč a editor dat sektorů, 16 bajtů na řádek se sloupcem ASCII.

**Pozice.** Režim **Stopa / Sektor** ukazuje jeden sektor zvolený poli **Stopa** a **Sektor**
(pole sektoru pracuje s ID sektorů). Režim **Blok** ukazuje jeden blok; jak se bloky mapují na
sektory, nastaví oddíl **POČÁTEK** v inspektoru (Stopa počátku, Sektor počátku, První blok,
Sektorů na blok, Pořadí sektorů ID nebo Phys) nebo předvolby **Celý disk** a **CP/M bloky**
(CP/M bloky jen na discích CP/M). Na disketě P-CP/M80 předvolba CP/M bloky počítá polohu bloku
v pořadí stop P-CP/M80 (strana 0, pak strana 1 pozpátku), na disketě P-CP/M80 10x512B po cylindrech
(strana 1 sektory 1-10, pak strana 0 sektory 11-20, blok tak může přecházet ze strany na stranu);
ruční změna pole v oddílu POČÁTEK přepne na obyčejné postupné adresování od počátku.

| Klávesa | Akce |
|---------|------|
| PgUp, PgDn | Předchozí nebo další sektor (v režimu Blok blok). |
| Ctrl+PgUp, Ctrl+PgDn | Předchozí nebo další stopa (režim Stopa / Sektor). |
| Šipky, Home, End | Pohyb kurzoru; Ctrl+Home a Ctrl+End skočí na začátek a konec dat. |
| Tab | V editaci přepíná mezi sloupcem hex a ASCII. |
| Esc | Ukončí editaci. |
| Ctrl+Enter | Zapsat (v editaci se změnou). |

**Inspektor.** Sloupec vpravo (přepínač na pravém konci lišty) ukazuje pozici **KURZOR**,
**HODNOTA** bajtu pod kurzorem (hex, desítkově, binárně, znak, 16bitové slovo little endian,
bajt tak, jak je uložený na disku), **ZOBRAZENÍ** a **POČÁTEK**. V úzkém okně se inspektor
skryje. Když se nevejde ani sloupec ASCII, objeví se pod řádky vodorovný posuvník. Posouvá ho i Shift
s kolečkem myši a pohled jde sám za kurzorem, v editaci za sloupcem, do kterého píšete. Klik myší pohledem nehne.

**Kódování a inverze.** Roletka **ZOBRAZENÍ** volí jedno z 9 kódování sloupce ASCII: Raw,
SharpMZ-EU nebo SharpMZ-JP do UTF-8, do ASCII, do MZ-CG1 nebo MZ-CG2 (viz
kapitolu 6). FSMZ, MRS a P-CP/M80 10x512B ukládají data na disketu invertovaná (XOR 0xFF):
FSMZ na stopách 16x256B (i boot stopa ostatních disků), MRS a P-CP/M80 10x512B na celém disku.
**Inverze (XOR 0xFF)** ukáže data tak, jak je vidí počítač. Se zapnutým **Auto** se inverze
nastavuje sama podle invertovaných stop rozpoznaného souborového systému; klik na Inverze ji
nastaví ručně, klik na Auto vrátí automatický režim. Podle stejného pravidla ukazuje Info
ve sloupci DATA a Geometrie značkou "inv", které stopy jsou invertované.

**Editace.** **Editace** zapne režim úprav. Pište hex číslice ve sloupci hex nebo znaky ve
sloupci ASCII (v režimu Raw jen znaky do 0x7E). Změněné bajty jsou zvýrazněné a v liště se
objeví "Změněno". **Zapsat** (Ctrl+Enter) zapíše změněné bajty na disk v paměti, **Vrátit**
(kruhová šipka) vrátí původní data.

Neuloženou editaci chrání okno **Neuložené změny**:

- přechod na jiný sektor, stopu nebo režim, ukončení editace a uložení disku (i Uložit kopii
  jako) nabídnou **Zrušit** nebo **Zahodit**; chcete-li editaci zachovat, zrušte a nejdřív
  stiskněte Zapsat,
- **Otevřít** nebo **Otevřít nedávné** jiného disku, **Zavřít disk**, zavření okna a **Ukončit**
  nabídnou **Zrušit**, **Zahodit** nebo **Zapsat**; při ukončení se postupně zeptá každé okno
  s neuloženou editací,
- **Znovu načíst** nabídne jen **Zrušit** nebo **Zahodit**, protože opětovné načtení stejně
  zahodí všechny změny v paměti.

Když se disk během editace změní jinde (Geometrie, drag and drop, konec defragmentace),
editace zůstane a pruh hlásí "Disk se změnil jinde. Pohled se obnoví, až změny zapíšete nebo
vrátíte." Zapsat pak zapíše jen změněné bajty do čerstvých dat.

Dvě tlačítka s ikonami stažení a nahrání ("Exportovat sektory do souboru", "Importovat sektory
ze souboru") otevřou okno Raw I/O pro aktuální pozici (viz [kapitolu 4](#raw-io)).

### Adresář

![Adresář](img/gui-dir-cpm.png)

Seznam souborů souborového systému. Lišta se liší podle souborového systému:

| Tlačítko | CP/M | FSMZ | MRS | Popis |
|----------|------|------|-----|-------|
| **Export** | ano | | ano | Vyexportuje vybrané soubory jako běžné soubory. |
| **Import** | ano | | ano | Naimportuje běžné soubory na disk. |
| **Export MZF** | ano | ano | ano | Vyexportuje vybrané soubory jako MZF. |
| **Import MZF** | ano | ano | ano | Naimportuje soubory MZF. |
| **Smazat** | ano | ano | ano | Smaže vybrané soubory (červené potvrzení se seznamem). |
| **Přejmenovat** | ano | ano | ano | Přejmenuje jeden vybraný soubor. |
| **Atributy...** | ano | ano | | Změní atributy 2 a více vybraných souborů. |

Vpravo na liště:

- **Uživatel** (CP/M) - filtruje seznam podle uživatelské oblasti 0 až 15 nebo **Vše**.
  Vybraný uživatel je i cílovým uživatelem pro Import, Import MZF a drag and drop; při Vše jdou
  importy do uživatele 0 a soubory přetažené z disku CP/M si uživatele ponechají.
- **Kódování** (FSMZ) - zobrazení jmen v Sharp MZ ASCII, viz
  kapitolu 6.
- **Filtr** - ukáže jen soubory, jejichž jméno obsahuje zadaný text (u písmen ASCII nezáleží
  na velikosti). Počítadlo ukazuje zobrazené / všechny soubory.
- **Podrobnosti** - zobrazí nebo skryje sloupec detailu.

V úzkém okně se tlačítka zkrátí na ikony; jejich bubliny názvy zachovají. Tabulka pak skryje méně důležité sloupce, aby
zůstalo vidět jméno souboru; skryté údaje ukazují Podrobnosti.

**Výběr.**

| Akce | Výsledek |
|------|----------|
| Klik | Vybere jeden soubor. |
| Ctrl+klik | Přidá soubor do výběru nebo ho z výběru odebere. |
| Shift+klik | Vybere rozsah souborů. |
| Ctrl+A | Vybere všechny zobrazené soubory. |
| Sloupec zaškrtávátek | Vybírá soubory; zaškrtávátko v záhlaví vybere všechny. |
| Dvojklik | Export souboru (FSMZ: Export MZF, Quick Disk: Export jako MZF). |
| Pravé tlačítko | Kontextové menu se stejnými akcemi jako lišta. |
| Delete | Smazat. |
| F2 | Přejmenovat. |

Export jednoho souboru se ptá na jméno cílového souboru, Export více souborů na cílový adresář.
Co se stane, když cílový soubor existuje, určuje Nastavení (Export). Soubor otevřený v některém
okně Export nikdy nepřepíše a ohlásí to; ostatní vybrané soubory zapíše. Totéž platí pro Export
v panelu Boot sector a v okně Raw I/O. Dva soubory stejného jména z jednoho exportu (CP/M v různých
uživatelích) se nepřepíší navzájem: druhý dostane `~N`, při volbě Přeskočit se vynechá. Znaky, které
jméno souboru v počítači nesmí mít (například dvojtečka), nahradí podtržítko.

**Sloupec detailu.** S jedním vybraným souborem ukazuje jméno a velikost a umožní změnit:

- CP/M: **Uživatel** a atributy **R/O**, **SYS** a **ARC**,
- FSMZ: **Typ**, **Začátek** a **Exec** hlavičky MZF a **Zamčený**,
- MRS: **Začátek** a **Exec**.

Změna se zapíše na disk v paměti, jakmile pole opustíte. S více vybranými soubory sloupec ukáže
jejich počet a celkovou velikost; **Atributy...** pak změní uživatele a atributy (CP/M) nebo
zámek (FSMZ) všech najednou. Každý atribut jde ponechat (**Ponechat**), nastavit (**Nastavit**)
nebo zrušit (**Smazat**).

**Drag and drop.** Přetažením souborů z adresáře jednoho okna do adresáře jiného okna je
zkopírujete. Podržením Ctrl při puštění je přesunete (ze zdrojového disku se smažou). Soubory
jde přenášet i mezi různými souborovými systémy; převádějí se přes formát MZF. Co se stane,
když na cílovém disku existuje soubor stejného jména, určuje Nastavení (Drag&Drop). Přejmenování
uloží kopii pod prvním volným jménem s ~1 až ~99; na CP/M a MRS se ~N vloží před příponu
souboru a jméno se zkrátí, aby se vešlo do 8 znaků (z HELLO.TXT je HELLO~1.TXT, z LONGNAME.COM
je LONGNA~1.COM). Na MRS smí být jméno jen jednou bez ohledu na příponu, takže HELLO.TXT koliduje
i s HELLO.BIN. Přepsání smaže starý soubor až tehdy, když se nový vejde; jinak přenos skončí chybou
a starý soubor zůstane beze změny. Přepsání se týká jen souborů, které na cílovém disku byly před
přenosem: když dva přenášené soubory dostanou v cíli stejné jméno (například LONGNAME1 a LONGNAME2 na
CP/M), druhý se uloží s ~N. Totéž platí pro Import více souborů. Puštění souborů zpět do okna, ze kterého pocházejí, nic neudělá.

### Údržba

![Údržba](img/gui-maint.png)

Karty s operacemi nad celým souborovým systémem:

| Karta | Tlačítko | Souborový systém | Popis |
|-------|----------|------------------|-------|
| Kontrola extentů | **Kontrola** | CP/M | Ověří konzistenci extentů všech souborů. Operace jen čte. |
| Oprava DINFO | **Opravit** | FSMZ | Přepočítá alokační bitmapu z adresáře a bootstrapu. |
| Defragmentace | **Defragmentovat** | všechny | Načte všechny soubory do paměti, naformátuje adresář a zapíše soubory za sebou bez mezer. |
| Formátování (souborová oblast) | **Formátování souborové oblasti** | všechny | Vymaže adresář (CP/M), adresář a bitmapu (FSMZ) nebo FAT a adresář (MRS). Všechny soubory se stanou nedostupnými. |

Systémové stopy (CP/M), bootstrap (FSMZ) a systémová oblast s ovladačem MRS (MRS) zůstanou
zachované. Destruktivní operace se nejdřív ptají na potvrzení.

Výsledek se ukáže v kartě a ve stavovém řádku. Když Kontrola extentů najde problémy, karta
i stavový řádek jsou jantarové s textem "N souborů s chybami"; "CHYBA" znamená, že se operace
nedokončila.

**Defragmentace** běží na pozadí. Během ní:

- stavový řádek ukazuje "Defragmentace N / M",
- Otevřít, Uložit a Znovu načíst jsou v tomto okně zakázané, panely, které čtou disk, ukážou
  místo obsahu pruh, Adresář dovolí jen filtrování a výběr,
- okno nejde zavřít; **Ukončit** nabídne **Ukončit po dokončení**, které mzdisk ukončí po
  skončení defragmentace.

Když defragmentace selže, obraz disku v paměti mohl být částečně změněn; **Znovu načíst DSK
obraz** obnoví naposledy uložený stav.

### Quick Disk

mzdisk otevírá i obrazy Quick Disku ve formátech QDF a MZQ. Dialog Otevřít disk nabízí filtry
"Obrazy disků (*.dsk *.mzq *.qdf)" (výchozí), "Obrazy DSK (*.dsk)", "Obrazy Quick Disku
(*.mzq *.qdf)" a "Všechny soubory". Formát se pozná podle obsahu: obraz QDF podle hlavičky
`-QD format-`, obraz MZQ podle počtu bloků na začátku; soubor MZQ ze samých nulových bajtů se
otevře jako nenaformátovaný disk. Obraz DSK se otevře jako DSK i s příponou `.mzq` nebo `.qdf`.
Soubory větší než 4 MiB se neotevřou. Když soubor `.mzq` nebo `.qdf` není použitelný obraz,
chybové okno doplní "Zkontrolujte, že soubor existuje a je platný obraz Quick Disku." Nástroj
příkazové řádky pro obrazy Quick Disku je `mzdsk-qd` (`tools-mzdsk-qd.md`).

> **Proč je Quick Disk zrovna tady?**
>
> Jsem si vědom toho, že Quick Disk je spíš páska než disk: data leží v jediné spirální stopě
> a čtou se pěkně popořadě, jako z kazety. Jeho obrazy by tedy patřily spíš do mého dalšího projektu
> [TapeMZ](https://github.com/michalhucik/TapeMZ) než do nástroje na obrazy médií blokových
> zařízení. Nakonec ale zvítězilo to, že má v názvu "Disk" a skutečně vypadá jako disketa :)

Všechny změny se stejně jako u DSK obrazu dělají v paměti. Karta disku ukazuje čip
"Quick Disk QDF" nebo "Quick Disk MZQ" a velikost souboru, pravá část stavového řádku formát
a délku souboru (například "QDF, 81936 B") a tlačítko znovunačtení na liště má bublinu
"Znovu načíst obraz Quick Disku". Quick Disk má pět panelů:

| Skupina | Panel | Zkratka |
|---------|-------|---------|
| Disk | Info | Ctrl+1 |
| Data | Stopa | Ctrl+4 |
| Data | Hexdump | Ctrl+5 |
| Soubory | Adresář | Ctrl+6 |
| Soubory | Údržba | Ctrl+7 |

Geometrie, Boot sector, Raw I/O ani defragmentace pro Quick Disk nejsou a Ctrl+2 a Ctrl+3
nedělají nic. Po načtení okno ukáže Adresář, jde-li přečíst výpis souborů, jinak Stopu.

**Čistý obraz.** mzdisk každý obraz Quick Disku zkontroluje při načtení a po každé změně.
Nálezy jsou například bloky se špatným CRC, počet bloků, který nesouhlasí s bloky na stopě,
platné bloky za rozsahem počtu (chráněné bloky některých programů) nebo neznámé bajty mimo
bloky. Úpravy v Adresáři (Import, Přejmenovat, Smazat, Vlastnosti, Nahradit, Změnit pořadí,
Importovat surová data a Importovat MZT) a Setřást na místě jsou povolené jen nad obrazem bez
nálezů (čistým obrazem). Nad obrazem s nálezy Adresář hlásí "Tento obraz má nálezy; povoleno je
jen čtení a kopírování.", Info ukazuje **Úpravy: Nepovolené (nálezy)** a samotné nálezy. Dostupné
zůstávají Formátovat a vše, co píše do jiného souboru: Export a Exportovat MZT nepoškozených
souborů, Export bloku, Upravit kopii a Export rozsahu v Hexdumpu, Uložit kopii jako a v Údržbě
Převést kopii, Setřesená kopie (když jde obraz setřást), Zachránit a karta Pro znalce. mzdisk obraz
nikdy sám neopravuje.

**Info** má karty **Obraz** (formát, velikost souboru, obvyklá velikost, hlavička, soubory,
nalezené bloky, povolení úprav), **Volné místo** (volné bajty, největší další soubor, kolik
souborů se ještě vejde a co je omezuje) a **Nálezy**.

![Stopa Quick Disku](img/gui-qd-track.png)

**Stopa** ukazuje celou stopu jako mapu a jako tabulku bloků (číslo, druh, offset ve stopě, velikost
těla, koncovka a soubor, kterému blok patří). Bloky za rozsahem počtu jsou v seznamu pod
oddělovačem. Legenda mapy rozlišuje mezery, synchronizaci, počet bloků, hlavičky souborů, data
souborů, vzor formátování, konec stopy a, jsou-li na stopě, další data a neznámé bajty.
**Vypsat mezery a oblasti mimo bloky** přidá do tabulky i oblasti mezi bloky. Ctrl+kolečko myši
přibližuje mapu kolem ukazatele myši, přiblíženou mapu jde posouvat tažením, **Přiblížit výběr**
a **Celá stopa** nastaví přiblížení (v úzkém okně jsou to tlačítka jen s ikonou). Všechny offsety panelu včetně
osy mapy a upozornění na nález jsou offsety ve stopě, u QDF o 16 bajtů menší než offsety v souboru; Info, Údržba
a výstup `mzdsk-qd` uvádějí offsety v souboru, stejně jako okno **Export bloku**. Klik na blok ho vybere; detail **Vybraný blok** ukazuje
jeho značku, příznak, mezeru před ním a (u QDF) uložené a vypočtené CRC, s tlačítky **Zobrazit
bajty** (otevře Hexdump na bloku), **Export bloku...** a **Zobrazit v adresáři** (u bloku souboru). V úzkém
okně je detail řádek pod tabulkou s tlačítky jen s ikonou; v nízkém okně kvůli němu ustoupí legenda a tabulka. Export
bloku uloží bajty bloku do souboru: **Celý blok** (synchronizace, značka, data a kontrolní součet), nebo
**Jen data**. Funguje i na obrazu s nálezy. Výběr mění i šipky
nahoru a dolů, PgUp a PgDn (o tolik bloků, kolik je v tabulce vidět řádků) a Home a End (první
a poslední blok), Enter otevře Hexdump na vybraném bloku a Esc výběr zruší. Obraz bez bloků
hlásí "Nenalezeny žádné bloky. Před přidáním souborů disk naformátujte." s tlačítkem **Otevřít
údržbu**.

**Hexdump** ukazuje bajty obrazu a otevřený obraz nikdy nemění. **Offsety** přepínají mezi offsety **Soubor**
(výchozí, offsety v souboru obrazu) a **Stopa** (u QDF offset v souboru minus 16 bajtů hlavičky
QDF). **Přejít** přijme offset desítkově nebo šestnáctkově s `0x` nebo `h`. Inspektor ukazuje
polohu kurzoru jako offset v souboru a ve stopě (v hlavičce QDF "Hlavička QDF") a hodnotu
šestnáctkově, desítkově a jako znak. Znaky používají variantu Sharp MZ ASCII zvolenou
v **Kódování** v Adresáři. **Zobrazit bajty** ze Stopy přepne na offsety ve stopě.
V úzkém okně se řádky posouvají do strany stejně jako v Hexdumpu diskety.

- **Hledat** (Ctrl+F) otevře řádek hledání. Vzor jsou hex bajty (`A5 16`, `0xA5`) nebo text v uvozovkách
  (`"HELLO"`), obojí jde spojit. Text se hledá v Sharp MZ ASCII podle zvoleného Kódování. Enter nebo F3 najde
  další nález, Shift+F3 předchozí. Na konci obrazu hledání pokračuje od druhého konce a řádek to oznámí. Esc
  řádek zavře, vzor zůstane pro F3.
- **Export rozsahu...** uloží zvolený úsek bajtů do souboru. **Od** je offset v právě zvolených Offsetech,
  **Délka** je v bajtech. V editaci se ukládají upravené bajty.
- **Upravit kopii** zapne editaci kopie obrazu. Pište hex číslice, nebo znaky po Tab či kliku do sloupce znaků.
  Změněné bajty jsou zvýrazněné a v liště se objeví "Změněno". **Uložit kopii...** (Ctrl+Enter) uloží kopii do jiného souboru stejného
  formátu a editaci ukončí. Kopie se ukládá přesně tak, jak jste ji upravili, kontrolní součty bloků se
  nepřepočítají (viz **Opravit CRC** v Údržbě).
- Soubor > **Uložit kopii jako...** je něco jiného: ukládá otevřený obraz bez rozpracované editace. Upravené bajty
  uloží jen **Uložit kopii...** v liště Hexdumpu (dialog s titulkem "Uložit upravenou kopii jako").
- S neuloženou kopií se mzdisk zeptá před přepnutím panelu, otevřením jiného disku, Novým diskem, zavřením disku
  nebo okna a ukončením: **Uložit kopii...**, **Zahodit**, nebo **Zrušit**. Znovu načíst nabídne jen Zahodit
  a Zrušit. Když se kopie neuloží, akce se neprovede a editace zůstane. Uložit, Uložit jako
  a Uložit kopii jako se neptají, protože ukládají otevřený obraz, ne kopii.
- Když se otevřený obraz po zahájení úprav změnil, pruh pod lištou upozorní, že kopie obsahuje jeho dřívější stav.

![Adresář Quick Disku](img/gui-qd-dir.png)

**Adresář** vypisuje soubory se sloupci #, Název, Typ, Bajty, Začátek, Exec, Bloky a Stav.
Lišta má **Import**, **Export**, **Přejmenovat**, **Smazat**, **Vlastnosti**, **Další** (když na
liště není místo, jen ikona tří teček), **Kódování** (stejných 8 voleb jako Adresář FSMZ, nastavení je
společné), filtr a **Podrobnosti**. Klik, Ctrl+klik, Shift+klik, Ctrl+A, Delete a F2 fungují jako v Adresáři diskety, dvojklik soubor
exportuje a pravé tlačítko otevře kontextové menu. Soubory se číslují od 1 jako v `mzdsk-qd`.

- **Import** bere jen soubory MZF. Když soubor stejného jména existuje, mzdisk se zeptá
  **Přeskočit**, **Automaticky přejmenovat**, **Nahradit** nebo **Zrušit**. Automatické
  přejmenování přidá ke jménu `~N`. Nahrazení vymění obsah, typ, adresy a komentář, jméno a pořadí
  souboru na disku zůstanou. Když je souborů toho jména víc, Nahradit se nenabízí. Soubor, který
  zapsala tatáž akce, se nikdy nenahradí, uloží se s `~N`.
- **Export** uloží soubor jako MZF; více souborů jde do zvoleného adresáře podle pravidla
  z Nastavení (Export).
- **Vlastnosti** upraví jméno, typ, adresy začátku a exec a komentář hlavičky (komentář má
  nejvýš 38 znaků); **Použít** změnu zapíše. Když zápis selže, dialog zůstane otevřený s chybou.

Nabídka **Další** (Nahradit... je i v kontextovém menu):

- **Nahradit...** vymění obsah jednoho vybraného souboru za soubor MZF. Potvrzení ukáže číslo,
  jméno, původní a novou velikost; jméno a pořadí na disku zůstanou.
- **Změnit pořadí...** ukáže všechny soubory disku (bez ohledu na filtr) s novým a starým číslem.
  Vybraný soubor posouvají **Nahoru** a **Dolů** nebo Alt+šipky, šipky samy mění výběr. Zavaděč
  v ROM čte soubory v tomto pořadí. **Použít** je povolené, jen když se pořadí změnilo.
- **Importovat surová data...** přidá za poslední soubor libovolný soubor (nejvýš 65535 bajtů)
  s hlavičkou podle formuláře: název, typ (výchozí `01h`), začátek a exec (výchozí `1200h`).
  Čísla jsou desítková, nebo šestnáctková s `0x` či `h`.
- **Importovat MZT...** přidá všechny soubory z obrazu pásky MZT jako jednu změnu: buď všechny,
  nebo žádný. Na kolize jmen se mzdisk ptá předem, **Zrušit** zahodí celý import. Stavový řádek
  ukáže, kolik souborů z kolika se zapsalo. Přeskočené hlavičky rychlosti pásky (CMTSPEED)
  a zkrácené komentáře ohlásí zpráva.
- **Exportovat MZT...** uloží vybrané soubory v pořadí na disku do jednoho souboru MZT. Zpráva
  upozorní na soubory s nenulovými bajty hlavičky 12h a 13h, které MZT neumí uložit.

Sloupec detailu ukazuje jméno (i šestnáctkově), typ, velikost hlavičky a těla, začátek, exec,
další bajty hlavičky, komentář, čísla bloku hlavičky a těla a stav. Když stopa nezačíná počtem
bloků, Adresář hlásí "Chybí počet bloků" a **Zobrazit stopu** otevře Stopu.

![Převod kopie Quick Disku](img/gui-qd-convert.png)

**Údržba** má šest karet:

| Karta | Tlačítko | Popis |
|-------|----------|-------|
| Kontrola | **Kontrola** | Spočítá bloky a soubory a vypíše nálezy. Obraz se nemění. S nálezy je stavový řádek jantarový ("Kontrola - N nálezů") a **Ukázat na stopě** otevře Stopu. |
| Převést kopii | **Převést kopii...** | Uloží kopii v druhém formátu (QDF na MZQ, MZQ na QDF) do jiného souboru. Otevřený obraz se nemění. |
| Setřást | **Setřást...** nebo **Setřesená kopie...** | Přesune soubory těsně za sebe a zahodí všechno mezi nimi a za nimi. Čistý obraz se změní na místě, obraz s nálezy se uloží do jiného souboru. |
| Zachránit | **Zachránit...** | Najde čitelné soubory i při poškozeném počtu bloků nebo délce bloku a vybrané uloží do nového obrazu. |
| Pro znalce | **Opravit CRC...**, **Nastavit počet...** | Přímé opravy struktury obrazu. Výsledek se vždy uloží do jiného souboru. |
| Formátovat | **Formátovat...** | Smaže vše a zapíše prázdný adresář. Funguje nad každým obrazem, i s nálezy. |

**Převést kopii...** nejdřív ukáže zprávu: převod, bloky na vstupu a výstupu, velikost
výsledku, co by se ztratilo (například zahozené useknuté bloky nebo neznámé bajty) a **Ztráta
dat**. Když by se něco ztratilo, **Uložit jako...** se povolí až po zaškrtnutí **Souhlasím, že
kopie přijde o výše uvedená data**. Kopie musí mít příponu cílového formátu a nesmí přepsat
soubor tohoto ani jiného okna; existující soubor se přepíše až po potvrzení. Po uložení otevře kopii **Otevřít
v novém okně**.

**Setřást...** nejdřív ukáže, co se změní: velikost obrazu, volné místo, zahozené bajty mimo bloky
a bloky za počtem; když se volné místo nezvětší, dialog to řekne. Čistý obraz se změní v okně a soubor až po
Uložit. Obraz zapsaný programem má mimo bloky tisíce nenulových bajtů, u čistého obrazu jsou to jen zbytky po
formátování; podstatný je řádek **Z toho neznámé bajty**. Neznámé bajty mohou být celý chráněný blok, který se nepodařilo
rozpoznat, proto se nejdřív podívejte do Hexdumpu. Má-li obraz chráněné bloky, **Setřesená kopie...** je
zkopíruje bajt po bajtu za soubory, ale jen po zaškrtnutí **Souhlasím, že se chráněné bloky mohou přesunout**:
jejich poloha se může změnit a software, který je používá, může přestat fungovat. Obraz s poškozenými započítanými bloky
setřást nejde; karta uvede důvod a odkaz na Zachránit. Když stopa nemá žádné bloky, karta místo toho odkáže na Formátovat.

**Zachránit...** ukáže nalezené soubory. Když se nenajde žádný, dialog to oznámí, vypíše případné přeskočené bloky a má jen tlačítko **Zavřít**. Nechtěné odškrtněte, pořadí změňte tlačítky **Nahoru** a **Dolů**
a zvolte **Formát obrazu** (QDF nebo MZQ). Sloupec **Poznámka** označuje soubory "nalezeno hledáním" (mimo
řetěz bloků), "za počtem" a soubory se stejným jménem jako jiný; soubory se stejným jménem se uloží všechny
a přejmenovat je můžete v novém obrazu. **Přeskočené bloky** vypisují bloky, které se nepoužily, a důvod.
Sloupec **Název** říká, kterému souboru blok patřil. Jméno je vždy přečtené z hlavičky: "-" znamená, že hlavičku
přečíst nejde nebo blok k žádnému souboru nepatří, "není jisté" data, jejichž délka hlavičce před nimi neodpovídá.
Řádek bez čísla bloku s důvodem "hlavička uvnitř jiných dat" je čitelná hlavička ztraceného souboru, kterou překryl
jiný blok. "Stejná hlavička jako soubor N" je shodná s hlavičkou nalezeného souboru N, může jít jen o její druhý
exemplář. "Stejná hlavička jako jiný přeskočený blok" je další exemplář hlavičky, která už v seznamu je; ztracený
soubor se počítá jednou. Řádek nad tlačítky shrnuje, kolik souborů zachránit jde a kolik jmenovaných ne; hlavička a data téhož
souboru se počítají jednou. Když o některém bloku nejde říct, komu patřil, souhrn místo nuly upozorní, že
v přeskočených blocích mohou být další soubory. Když je na stopě méně bloků, než udává počet, nebo mimo nalezené soubory
zbyly neznámé bajty, upozorní, že další soubory mohou chybět; podrobnosti jsou v Kontrole a na Stopě. Známý počet
ztracených je pak uvedený jako "nejméně". Souhrn není záruka: po ztraceném souboru nemusí na stopě zůstat nic, proto
nalezené soubory porovnejte s tím, co na disku mělo být.
**Ukázat v Hexdumpu** okno zavře a otevře Hexdump na vybraném bloku; výběr souborů zůstane, dokud se obraz
nezmění, takže Zachránit... pokračuje tam, kde jste skončili. Offsety jsou polohy v souboru obrazu a Hexdump
je po otevření ukazuje také tak. **Offset v souboru** je v obou tabulkách začátek bloku i se synchronizací
před ním (u nalezeného souboru blok jeho hlavičky), stejně jako v Exportu bloku a ve výpisu `mzdsk-qd blocks`;
u přeskočeného bloku spolu se sloupcem Bajty vymezuje celý blok, třeba pro Export rozsahu. Stejné hodnoty
vypisuje `mzdsk-qd recover`.

**Pro znalce** je určeno pro obrazy, které dobře znáte:

- **Opravit CRC...** přepočítá CRC bloku vybraného v panelu Stopa; není-li žádný vybraný, vede tam odkaz **Vybrat ve
  Stopě**. Změní se jen dva bajty CRC; poškozená
  data zůstanou poškozená, jen se blok bude hlásit jako CRC OK; dialog na to upozorní. Obrazy MZQ CRC nemají.
- **Nastavit počet...** změní, kolik bloků patří do adresáře, a ukáže, které bloky přibudou nebo ubudou, nebo
  že se změní jen počet či CRC jeho bloku. Uložit jde až po změně počtu nebo při vadném CRC bloku počtu.
  Počet musí být sudý (hlavička a tělo každého souboru) a nejvyšší povolený uvádí dialog pod polem. Bloky se nemažou ani nepřidávají. Nemá-li stopa
  použitelný počet bloků, použijte Zachránit; stopu bez bloků naformátujte.

Kopie ze Setřesené kopie, Zachránit a karty Pro znalce musí mít příponu svého formátu; po uložení kopii
otevře **Otevřít v novém okně**. Otevřený obraz se nemění.

Potvrzení **Formátovat** vypíše, co se ztratí: soubory, chráněné a další bloky za počtem,
neznámé bajty a změnu délky souboru nebo hlavičky QDF. Obraz MZQ delší než standardní velikost
a obraz QDF s nestandardní hlavičkou se stanou novým standardním obrazem.

**Uložit jako...** uloží Quick Disk jen v jeho vlastním formátu; jinou příponu (i `.dsk`)
odmítne větou "Přípona souboru neodpovídá formátu obrazu. Pro uložení v jiném formátu použijte
Převést kopii." **Uložit kopii jako...** uloží kopii a okno dál pracuje se svým souborem.
Uložit kopii jako, Převést kopii, Setřesená kopie, Zachránit, Opravit CRC, Nastavit počet, Export, Export MZT,
Export bloku a v Hexdumpu Uložit kopii a Export rozsahu na Quick Disku nikdy nepřepíší soubor otevřený v některém okně. U souboru jiného okna ohlásí "Soubor je
otevřený v jiném okně.", u souboru, se kterým pracuje toto okno, "Zdroj a cíl jsou tentýž soubor".

## 4. Okna a dialogy

### Vytvořit nový disk

![Vytvořit nový disk](img/gui-create.png)

Otevírá se přes Soubor > Nový disk..., tlačítko lišty **Nový disk** nebo **Nový disk...** na
úvodní obrazovce.

- **Preset** - Sharp MZ-BASIC, Sharp LEC CP/M SD, Sharp LEC CP/M HD, Sharp MRS,
  Sharp Lemmings nebo Vlastní formát,
- **Strany** a **Stopy**,
- **GEOMETRIE** - pravidla od zadané stopy: Sektory, Velikost sektoru, Pořadí sektorů
  (Normální, LEC, LEC HD, Vlastní s tlačítkem **Mapa**) a Výplň; **+ Přidat pravidlo** přidá
  pravidlo pro pozdější stopu,
- **Formátovat souborový systém (inicializovat adresářové struktury)** - vytvoří prázdný
  souborový systém presetu,
- **Název souboru** (přípona `.dsk` se doplní) a **Adresář** s tlačítkem **Procházet...**.

**Médium** přepíná mezi **Disketa** (výchozí) a **Quick Disk**. U Quick Disku má okno místo
presetu, stran, stop, geometrie a formátování souborového systému: **Formát obrazu** QDF
(výchozí) nebo MZQ, **Obsah** **Naformátovaný** (výchozí, prázdný adresář) nebo **Prázdný** (bez
bloků; okno upozorní "Před přidáním souborů disk naformátujte.") a výslednou **Velikost souboru**
pro informaci (QDF 81936 bajtů, MZQ 61454 bajtů). Přípona `.qdf` nebo `.mzq` se doplní. Nový
naformátovaný Quick Disk se otevře jako jiné obrazy, prázdný na panelu Stopa. Když vytvoření
selže, okno ponechá dosavadní obraz.

**Vytvořit** zapíše nový soubor DSK a otevře ho v okně, ze kterého bylo okno Vytvořit nový disk
otevřené. Pokud soubor existuje, mzdisk se před přepsáním zeptá. Soubor otevřený v jiném okně odmítne
("Soubor je otevřený v jiném okně."); soubor okna, jehož disk nový disk nahradí, přepsat jde. Má-li
ale toto okno neuložené změny nebo neuloženou editaci Hexdumpu, odmítne i jeho soubor ("Soubor je
otevřený s neuloženými změnami. Nejdřív je uložte nebo zahoďte, nebo zvolte jiné jméno souboru.").

### Raw I/O

![Raw I/O](img/gui-rawio.png)

Kopíruje sektory mezi diskem a souborem bez ohledu na souborový systém. Otevírá se tlačítky
Hexdumpu "Exportovat sektory do souboru" (okno **Raw I/O - Export**) a "Importovat sektory ze
souboru" (okno **Raw I/O - Import**) a začíná na pozici Hexdumpu.

- **Režim** Stopa / Sektor (Počáteční track, Počáteční sector, Počet) nebo Blok,
- **Pořadí sektorů** ID nebo Phys (podle ID sektoru, nebo podle fyzického pořadí v obrazu),
- **Inverze (XOR 0xFF)**, **Bajtový offset** a **Počet bajtů** (0 = vše);
  offset se počítá od začátku prvního sektoru nebo bloku a smí přesáhnout do dalších,
- **Cesta** s tlačítkem **Procházet...** a **Offset v souboru**; Import má navíc **Celý
  soubor (auto počet)**.

Export s offsetem v souboru 0 existující soubor nahradí celý a předtím se na to zeptá. S větším
offsetem do souboru data jen vloží.

Import se před zápisem zeptá "Toto přepíše sektory na disku. Pokračovat?".

### Souborový dialog

Dialog začne ve složce, kterou si pamatuje (zvlášť pro Otevřít, Get, Put a Vytvořit). Dialog, který
jste ještě nepoužili, začne ve složce posledního Otevřít, a když ani ta není, v pracovním adresáři,
nebo je-li jím kořen disku (aplikace spuštěná z Finderu na macOS), ve složce Dokumenty.

Dialogy Otevřít disk, Uložit jako, Raw I/O a výběr souborů v panelech mají vlevo seznam míst se
třemi skupinami:

- **Bookmarks** - vlastní záložky na adresáře. Tlačítko **+** přidá aktuální adresář, záložku
  jde přejmenovat a odebrat. Uloží se nejvýš 32 záložek, jméno se ořízne na 127 bajtů.
  Záložka, kterou nejde uložit (prázdná cesta, příliš dlouhá cesta nebo víc než 32 záložek),
  zůstane v dialogu jen do restartu nebo do příští změny záložek z jiné běžící instance; na
  konzoli (stderr) je varování.
- **Recent** - posledních 10 adresářů z libovolného dialogu potvrzeného tlačítkem OK
  (Otevřít, Uložit jako, Vytvořit, Get, Put, Raw I/O ...), nejnovější nahoře, bez duplicit.
  Je nezávislý na seznamu Soubor > Nedávné soubory i na čtyřech zapamatovaných adresářích.
- **Devices** - jednotky (zařízení) systému.

Rozbalení skupin se pamatuje; výchozí je Bookmarks a Recent sbalené, Devices rozbalené.
Změny se ukládají do `mzdisk.ini` hned a změny z jiné běžící instance se převezmou (záložky
a Recent při zavřeném dialogu). Názvy skupin Bookmarks a Devices se nepřekládají, Recent se
překládá při startu programu.

### Nastavení

![Nastavení](img/gui-settings.png)

| Oddíl | Volba | Popis |
|-------|-------|-------|
| | Jazyk | Auto (system default) nebo jeden z 11 jazyků. |
| | Měřítko UI | 75 až 150 %. |
| Export | Pokud soubor existuje | Co udělá Export, když cílový soubor existuje: Dotázat se, Přepsat, Automaticky přejmenovat (~N), Přeskočit. |
| Drag&Drop | Pokud soubor existuje | Totéž pro soubory přetažené z jiného okna. |
| Okna | Otevírat disky v novém okně | Soubor > Otevřít disk a nedávné disky se otevřou v novém okně místo náhrady disku v aktuálním okně. |
| Adresář nastavení | Cesta | Adresář, ve kterém jsou `mzdisk.ini` a `mzdisk-imgui.ini`. |
| | Otevřít adresář | Otevře adresář ve správci souborů. Když to selže, pod tlačítky se objeví hláška "Adresář nelze otevřít.". |
| | Obnovit výchozí... | Po potvrzení vrátí volby na výchozí hodnoty (viz níže). |

Jazyk a měřítko se projeví hned jako náhled. **Uložit** změny ponechá, **Zrušit**, Esc nebo
zavírací křížek vrátí předchozí hodnoty.

**Obnovit výchozí...** (Reset Settings) vrátí všechny volby na výchozí hodnoty, ale zachová
seznam nedávných souborů, zapamatované adresáře (poslední adresář pro Otevřít, Get, Put
a Vytvořit) a záložky a Recent souborového dialogu (rozbalení skupin Places se vrátí na
výchozí). Výchozí nastavení se uloží hned a soubor `mzdisk-imgui.ini` se smaže. Otevřená okna
zůstanou, kde jsou; výchozí rozložení oken platí až od příštího spuštění. Otevřené disky
a neuložené změny reset nemění. Po resetu se staré nastavení z pracovního adresáře znovu
nepřevezme.

### O programu

Nápověda > O programu mzdisk... ukáže verzi, licenci a rozbalovací seznamy **Verze knihoven**
a **Externí závislosti**. Okno se zavře tlačítkem **Zavřít**, klávesou Esc nebo křížkem
v titulku.

### Klávesové zkratky

> **macOS:** místo Ctrl se ve zkratkách i u klikání používá Cmd (např. Cmd+S, Cmd+klik). Nabídky,
> přehled zkratek a tipy tlačítek ho ukazují jako ⌘ (⌘+S, ⌘+klik), tato příručka uvádí Ctrl.

Nápověda > Klávesové zkratky... vypíše klávesové a myšové zkratky po skupinách: Soubor a okna,
Panely, Adresář, Hexdump, Mapa bloků, Geometrie, Boot sector, Stopa (Quick Disk), Hexdump (Quick
Disk), Dialogy a Nápověda. Skupina Panely navíc uvádí, že Ctrl+2 a Ctrl+3 nad obrazem Quick Disku
nedělají nic (Stopu tam otevře Ctrl+4). Klávesy panelů platí jen ve chvíli, kdy má panel fokus a
needituje se žádné pole. Když se seznam do okna nevejde, posouvá se. Okno se zavře tlačítkem
**Zavřít**, klávesou Esc nebo křížkem v titulku.

### Uživatelská příručka

Nápověda > Uživatelská příručka (F1) otevře tuto příručku v jazyce rozhraní: pro češtinu
českou, pro každý jiný jazyk anglickou (jiné příručky nejsou). mzdisk hledá tyto soubory,
nejdřív v adresáři programu a pak relativně k pracovnímu adresáři:

1. `docs/cz/gui-mzdisk.html` nebo `docs/en/gui-mzdisk.html`,
2. `docs-html/cz/gui-mzdisk.html` nebo `docs-html/en/gui-mzdisk.html`,
3. `docs/cz/gui-mzdisk.md` nebo `docs/en/gui-mzdisk.md`.

První nalezený soubor otevře systém (HTML ve webovém prohlížeči; soubor `.md` otevře program, který k němu systém přiřazuje; podle systému
může nabídnout výběr programu, nebo otevření selže). Když se žádný soubor nenajde nebo ho systém
neotevře, ukáže to chybové okno s cestou k příručce, kterou můžete otevřít ručně. Portable balík obsahuje příručku ve složce `docs`, jako HTML i `.md`.

### Potvrzovací okna

Potvrzení destruktivních operací (Smazat, Formátovat, Zahodit) mají tlačítko akce červené.
Enter ho nepotvrdí: Enter i Esc potvrzení zruší, destruktivní akce tedy vyžaduje klik na
červené tlačítko.

## 5. Více oken a drag and drop

Jeden proces mzdisk umí ukázat až 16 disků najednou. Soubor > Nové okno (Ctrl+N) otevře nové
samostatné okno s vlastním menu, lištou, panely a stavovým řádkem, stejně velké jako hlavní. Každé okno pracuje se svým diskem
a pamatuje si svůj panel. S volbou Nastavení > Okna > **Otevírat disky v novém okně** dostane
každý otevřený disk vlastní okno.

Soubory se mezi okny kopírují přetažením z jednoho Adresáře do druhého (viz
oddíl Adresář): prosté puštění kopíruje, Ctrl+puštění přesouvá. Více vybraných souborů se
přetáhne najednou. Mezi různými souborovými systémy (například FSMZ do CP/M) se soubory
převádějí přes formát MZF. Soubor delší než 65535 bajtů se do MZF nevejde: mezi disky CP/M a MRS
se proto kopíruje i přesouvá přímo, se jménem ze zdroje, z MRS s počáteční a exec adresou a z CP/M
s atributy. Na disk MZ-BASIC ani na Quick Disk ho uložit nejde, chybové okno to řekne. Když v jednom
z obou oken běží defragmentace, drag and drop se odmítne.

Drag and drop funguje i s obrazy Quick Disku, oběma směry:

- Mezi dvěma Quick Disky se kopíruje celá hlavička souboru; mezi Quick Diskem a disketou jde
  soubor přes MZF (do CP/M a MRS s převedeným jménem 8.3, do Quick Disku se jménem z hlavičky
  MZF).
- Ctrl+puštění přesouvá i s Quick Diskem. Přenese se všechno, nebo nic: mzdisk nejdřív zodpoví všechny
  dotazy, pak soubory zapíše, přečte je zpět a porovná a teprve potom je smaže ze zdroje. Když se
  některý nevejde nebo cokoli selže, zůstanou obě okna beze změny a chybové okno řekne důvod.
  Přeskočený soubor ve zdroji zůstane.
- CP/M a MRS neukládají přesnou délku souboru: tělo se na CP/M prodlouží na násobek 128 bajtů a na MRS na násobek
  512 bajtů (prázdný soubor má na MRS 512 bajtů). Data souboru zůstanou, původní délka se ztratí.
- Soubor, který cíl uložit neumí, odmítne mzdisk ještě před dotazem na ztracené údaje a jmenuje ho:
  prázdný soubor na CP/M, na disku MZ-BASIC typ 00h a typ 04h s délkou, která není násobkem 32 bajtů. Takový soubor
  odznačte a přesuňte ostatní.
- Soubor nad 65408 bajtů na CP/M a nad 65024 bajtů na MRS nejde jen přesunout: po zaokrouhlení délky by ho mzdisk
  nepřečetl zpět přes MZF a nemohl by zápis ověřit. Zkopírovat ho jde (puštění bez Ctrl).
- Nedokáže-li cíl uložit některé údaje souborů (bajty 12h a 13h a komentář hlavičky Quick Disku,
  typ, počáteční a exec adresu, zámek FSMZ, atributy nebo uživatele CP/M), mzdisk před přesunem
  uvede, kolik přesouvaných souborů údaje ztratí, vypíše je a nabídne **Zrušit**, **Kopírovat** (soubory ve zdroji
  zůstanou) a **Přesto přesunout**. Zkrácení jména na 8.3 dotaz nevyvolá. U prostého kopírování se
  mzdisk neptá.
- Ze zdrojového Quick Disku s nálezy a ze zdroje se zamčeným souborem FSMZ přesouvat nejde; dotaz pak
  nabídne jen **Kopírovat** a **Zrušit**.
- Přesun mění jen obrazy otevřené v oknech. Uložte obě okna, cíl nejdřív.
- Cílový Quick Disk s nálezy puštění odmítne s chybovým oknem; nic se nezmění.
- Když se zdroj po zahájení tažení změnil, puštění se odmítne větou "Zdroj se po zahájení
  tažení změnil. Přetáhněte soubory znovu." Když se během dotazu při přesunu změnil cíl, zní věta
  "Cíl se po zahájení tažení změnil. Přetáhněte soubory znovu." a nic se nepřenese.
- Když na cílovém Quick Disku soubor stejného jména existuje, mzdisk se zeptá **Přeskočit**,
  **Automaticky přejmenovat**, **Nahradit** nebo **Zrušit**. Nastavení Přepsat rovnou nahradí
  obsah souboru, jméno a pořadí zůstanou; když je souborů toho jména víc, mzdisk se zeptá bez volby
  Nahradit. Automatické přejmenování přidá ke jménu `~N`.

Soubor > Nová instance aplikace (Ctrl+Shift+N) naopak spustí úplně samostatný proces mzdisk,
stejně jako volba `--new-process` (viz [Spuštění](#1-spuštění)).

## 6. Znakové sady Sharp MZ

Počítače Sharp MZ používají vlastní znakovou sadu (Sharp MZ ASCII) v evropské (EU)
a japonské (JP) variantě. Se standardní ASCII se shoduje jen v rozsahu 0x20 až 0x5D. Jména
FSMZ a jména bootstrapu používají Sharp MZ ASCII; CP/M a MRS používají standardní ASCII.

mzdisk nabízí tyto převody:

| Volba | Výsledek |
|-------|----------|
| SharpMZ-EU -> UTF-8, SharpMZ-JP -> UTF-8 | Čitelné znaky Unicode. |
| SharpMZ-EU -> ASCII, SharpMZ-JP -> ASCII | Jen čisté ASCII. |
| SharpMZ-EU -> MZ-CG1 / MZ-CG2, SharpMZ-JP -> MZ-CG1 / MZ-CG2 | Znaky kreslené jako glyfy znakového generátoru Sharp MZ (CG-ROM). |
| Raw (jen Hexdump) | Bajty bez převodu. |

Kde se používají:

- Adresář FSMZ: **Kódování** (8 voleb, ukládá se do nastavení); odpovídá volbě `--charset`
  nástrojů `mzdsk-fsmz` a `mzdsk-info`,
- Boot sector: **Kódování názvů** jména bootstrapu (8 voleb, ukládá se do nastavení),
- Hexdump: **ZOBRAZENÍ** sloupce ASCII (9 voleb včetně Raw); odpovídá volbě `--dump-charset`
  nástrojů CLI.

Režimy s glyfy CG-ROM (MZ-CG1, MZ-CG2) má jen GUI; volby CLI `--charset` a `--dump-charset`
je nemají.

Psaní do sloupce ASCII v Hexdumpu používá zpětný převod zvoleného kódování.

## 7. Kam dál

- Nástroje příkazové řádky popisují `tools-mzdsk-info.md`, `tools-mzdsk-create.md`,
  `tools-mzdsk-dsk.md`, `tools-mzdsk-fsmz.md`, `tools-mzdsk-cpm.md`, `tools-mzdsk-mrs.md`,
  `tools-mzdsk-raw.md` a `tools-mzdsk-qd.md` (obrazy Quick Disku) (balík `mzdisk-cli`, adresář `docs/cz/`).
- DSK obraz, který mzdisk neumí otevřít, jde zkontrolovat příkazem `mzdsk-dsk check` a opravit
  příkazem `mzdsk-dsk repair` (`tools-mzdsk-dsk.md`). Opravujte kopii, nikdy originál.
