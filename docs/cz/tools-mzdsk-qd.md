# mzdsk-qd - Obrazy Quick Disku (QDF, MZQ)

Verze nástroje: 1.3.2. Součást projektu [mzdisk](https://github.com/michalhucik/mzdisk/).

> **Upozornění:** Vždy pracujte s kopií obrazu, ne s originálem.
> Autor projektu neposkytuje žádné záruky a neodpovídá za ztráty ani
> poškození dat způsobené používáním nástrojů projektu mzdisk. Projekt
> je distribuován pod licencí GPLv3 bez záruky.

Nástroj pro obrazy Quick Disku (QD) počítačů Sharp MZ: výpis souborů, kontrola obrazu,
přenos souborů v MZF a MZT, vytvoření nového obrazu, formátování, převod mezi formáty QDF a MZQ,
záchrana souborů z poškozeného obrazu a expertní zásahy do bajtů obrazu.
Quick Disk nemá souborový systém s FAT, ale jednu stopu s posloupností bloků (blok s počtem
bloků, potom dvojice hlavička + tělo pro každý soubor). Nástroj je tenká vrstva nad modelem
`mzdsk_qd` (společný s GUI), který nese všechna pravidla a každou úpravu ověřuje.

> **Proč je Quick Disk zrovna tady?**
>
> Jsem si vědom toho, že Quick Disk je spíš páska než disk: data leží v jediné spirální stopě
> a čtou se pěkně popořadě, jako z kazety. Jeho obrazy by tedy patřily spíš do mého dalšího projektu
> [TapeMZ](https://github.com/michalhucik/TapeMZ) než do nástroje na obrazy médií blokových
> zařízení. Nakonec ale zvítězilo to, že má v názvu "Disk" a skutečně vypadá jako disketa :)

## Podporované formáty

| Formát | Přípona | Popis | Standardní délka |
|--------|---------|-------|------------------|
| QDF | `.qdf` | Záznam celé stopy po bajtech: 16 B hlavička `-QD format-` a stopa 81 920 B (skutečné mezery, synchronizace a CRC-16) | 81 936 B |
| MZQ | `.mzq` | Proud bloků, konec každého bloku je text `CRC`; kompaktnější | nový naformátovaný 61 454 B, nejvýš 82 958 B |

Obraz DSK není Quick Disk a tento nástroj ho odmítne (`mzdsk-info` ho otevře jako DSK).
QDF se pozná podle hlavičky, MZQ jen s důkazem v obsahu (první blok s počtem bloků s koncem
`CRC`) nebo jako samé nuly pod příponou `.mzq` (nenaformátovaný disk).

Soubor, který se takto nepozná, otevřou jen některé příkazy a vypíšou přitom poznámku:

- `.mzq` (například s poškozeným blokem počtu) otevřou `recover`, `compact`, `patch`, `fix-crc`, `set-count`
  a `export-range`. Čtou ho jako surovou stopu MZQ.
- `.qdf` bez textu `-QD format-` na začátku otevřou jen `patch` a `export-range`. Ostatní ho odmítnou
  a vypíšou příkaz, kterým se text opraví, viz [recover](#recover). Je-li v souboru ve skutečnosti MZQ,
  neopravujte ho, stačí ho přejmenovat na `.mzq`.

## Použití

```
mzdsk-qd [volby] <obraz> <příkaz> [argumenty...]
mzdsk-qd --version
mzdsk-qd --lib-versions
```

Volby smějí stát kdekoli (před obrazem, mezi obrazem a příkazem i za příkazem).

## Příkazy

| Příkaz | Popis |
|--------|-------|
| `info` | Souhrn obrazu: formát, velikost, počet souborů, volné místo, stav |
| `dir` | Výpis souborů (číslováno od 1) |
| `blocks [--all]` | Výpis bloků stopy (číslováno od 0); `--all` vypíše i bloky za rozsahem počtu |
| `check` | Výpis nálezů; návratový kód 1, když obraz není čistý |
| `get <#\|NAME> [--out SOUBOR] [--overwrite]` | Vyčte soubor jako MZF |
| `put <SOUBOR.mzf> [--name JMÉNO] [--rom-types] [--auto-rename]` | Přidá MZF za poslední soubor |
| `rename <#\|NAME> <JMÉNO>` | Přejmenuje soubor |
| `delete <#\|NAME>...` | Smaže jeden nebo víc souborů |
| `create --format qdf\|mzq [--blank] [--overwrite]` | Vytvoří nový obraz |
| `format` | Naformátuje obraz (smaže vše) |
| `convert --to mzq\|qdf --out SOUBOR [--dry-run] [--accept-loss] [--overwrite]` | Převede do druhého formátu do nového souboru |
| `reorder <#\|NAME>...` | Seřadí soubory podle zadaného pořadí |
| `replace <#\|NAME> <SOUBOR.mzf> [--rom-types]` | Nahradí obsah souboru, jméno a pozice zůstanou |
| `compact [--out SOUBOR] [--force-protected] [--dry-run] [--overwrite]` | Setřese soubory k sobě a zahodí vše mezi nimi a za nimi |
| `recover --out SOUBOR [--format qdf\|mzq] [--pick N,...] [--overwrite]`, `recover --dry-run` | Zachrání čitelné soubory do nového obrazu, nebo je jen vypíše |
| `put-mzt <SOUBOR.mzt> [--auto-rename] [--rom-types]` | Přidá všechny soubory z MZT, nebo žádný |
| `get-mzt --out SOUBOR [<#\|NAME>...] [--overwrite]` | Vyčte soubory (výchozí všechny) do jednoho MZT |
| `put-raw <SOUBOR> --name JMÉNO [--type T] [--start A] [--exec A] [--auto-rename]` | Přidá libovolný soubor s hlavičkou podle voleb |
| `patch --out SOUBOR --offset A (--hex "A5 16" \| --from SOUBOR) [--overwrite]` | Expertní: přepíše bajty v kopii obrazu |
| `fix-crc --out SOUBOR <BLOK> [--overwrite]` | Expertní: přepočítá CRC bloku v kopii obrazu (QDF) |
| `set-count --out SOUBOR <POČET> [--overwrite]` | Expertní: změní počet bloků v kopii obrazu |
| `export-range --out SOUBOR --offset A --length N [--overwrite]` | Expertní: zapíše úsek souboru obrazu do souboru |

## Volby

| Volba | Hodnoty | Výchozí | Popis |
|-------|---------|---------|-------|
| `-o`, `--output FMT` | text\|json\|csv | text | Výstupní formát; jen pro `info`, `dir`, `blocks`, `check`, `compact --dry-run` a `recover --dry-run` (jinak chyba) |
| `--charset MODE` | eu\|jp\|utf8-eu\|utf8-jp | eu | Převod jmen souborů, viz níže |
| `-y`, `--yes` | - | - | Bez potvrzení u `delete`, `replace`, `compact` a `format` |
| `--overwrite` | - | - | Povolí přepsat existující výstupní soubor, nikdy ne zdrojový obraz ani soubor z `--from` |
| `--out SOUBOR` | cesta | - | Výstupní soubor (`get`, `convert`, `compact`, `recover`, `get-mzt`, expertní příkazy); u ostatních příkazů chyba |
| `--name JMÉNO` | text | z MZF | Jméno souboru na disku (`put`, `put-raw`; u `put-raw` povinné) |
| `--rom-types` | - | - | `put`, `replace` a `put-mzt` převedou typy 04h a 05h jako monitor QX (na 03h a 02h) |
| `--auto-rename` | - | - | `put`, `put-mzt` a `put-raw` při kolizi jmen přidají `~N` |
| `--format qdf\|mzq` | qdf\|mzq | qdf, u `recover` jako zdroj | Formát nového obrazu (`create`, `recover`) |
| `--blank` | - | - | `create` vyrobí nenaformátovaný obraz (jen nuly) |
| `--to mzq\|qdf` | mzq\|qdf | - | Cílový formát převodu (`convert`) |
| `--dry-run` | - | - | `convert`, `compact` a `recover` vypíšou zprávu a nic nezapíšou; u ostatních příkazů chyba |
| `--accept-loss` | - | - | `convert` smí ztratit data |
| `--all` | - | - | `blocks` vypíše všechny bloky |
| `--force-protected` | - | - | `compact --out` přenese i chráněné bloky za počtem |
| `--pick N,...` | čísla od 1 | všechny | Které nalezené soubory `recover` uloží a v jakém pořadí |
| `--type T` | 0-255 | 01h | Typ souboru (`put-raw`) |
| `--start A`, `--exec A` | 0-65535 | 1200h | Adresa uložení a spuštění (`put-raw`) |
| `--offset A` | číslo | - | Offset v souboru obrazu (`patch`, `export-range`) |
| `--length N` | číslo | - | Délka úseku v bajtech (`export-range`) |
| `--hex BAJTY` | dvojice číslic | - | Nové bajty hexadecimálně, například `"A5 16"` nebo `A516` (`patch`) |
| `--from SOUBOR` | cesta | - | Nové bajty ze souboru (`patch`) |
| `--version`, `--lib-versions`, `-h`, `--help` | - | - | Verze nástroje, verze knihoven, nápověda |

Volby `--force-protected`, `--pick`, `--type`, `--start`, `--exec`, `--offset`, `--length`, `--hex`
a `--from` u příkazu, který je nezná, jsou chyba a nic se nezapíše.

Čísla se zadávají dekadicky (`4608`), jako `0x1200`, nebo `1200h`. Záporná čísla, mezery a hodnoty mimo
rozsah nástroj odmítne.

### Číslování a jména

Soubory se číslují od **1** (jako řádky výpisu `dir`), bloky od **0** (jako ve výpisu `blocks`).

Offsety příkazů `patch`, `export-range`, `recover` a `compact` jsou **v souboru obrazu**. Výpis `blocks` uvádí oba:
`Offset` ve stopě a `File offset` v souboru obrazu (u QDF o 16 B hlavičky větší, u MZQ stejný). Do `patch`
a `export-range` patří `File offset`.

Argument `<#|NAME>` složený **jen z desítkových číslic** je číslo souboru; cokoli jiného je jméno.
Jméno souboru, který se jmenuje třeba `2024`, proto jde zadat jen číslem jeho řádku.
Jméno se před porovnáním převede podle `--charset` (jako při zápisu), takže `get ALPHA` najde soubor,
jehož jméno je v Sharp MZ ASCII uložené jinými bajty než v ASCII.

**--charset MODE** řídí výpis jmen (`eu`, `jp`: jednobajtová konverze do ASCII, `utf8-eu`,
`utf8-jp`: UTF-8 včetně grafických znaků) a výběr varianty znakové sady Sharp MZ (EU, JP) při
zadávání jmen (`<#|NAME>`, `--name`, nové jméno v `rename`). Zadávaná jména se čtou jako UTF-8 v každém
režimu. Jméno souboru QD má nejvýš 16 znaků.

## Pravidlo čistého obrazu

Úpravy (`put`, `put-mzt`, `put-raw`, `rename`, `replace`, `reorder`, `delete` a `compact` bez `--out`) nástroj provede jen nad **čistým obrazem**: obrazem bez
jakéhokoli nálezu v kontrole (`check`). Nálezy jsou například lichý počet bloků, bloky se špatným
koncem, chráněné bloky za rozsahem počtu, neznámá data mimo bloky nebo neobvyklá délka souboru.
Mimo bloky jsou známé (a nálezem nejsou) bajty 00h a 16h, zbytky vzoru po formátování (55h a 0AAh
střídavě, konec bloku vzoru, osamělý 55h nebo 0AAh mezi 00h či 16h), u QDF zbytek starého bloku
počtu za novým blokem počtu (značka, počet a platné CRC, jak ho nechává zápis ROM MZ-800 v emulátoru)
a u MZQ řada 0FFh za koncem vzoru až do konce souboru. Ostatní nenulové bajty jsou neznámá data.
Nad nečistým obrazem příkaz vypíše nálezy a skončí chybou (kód 1) bez jakékoli změny souboru.
Čtení (`info`, `dir`, `blocks`, `check`, `get`, `get-mzt`) a příkazy, které píšou jen do nového souboru
(`convert`, `compact --out`, `recover`, expertní příkazy), fungují i nad obrazem s nálezy; `format` obraz
s nálezy opraví. Soubory z poškozeného obrazu zachrání `recover`.

Výstup nikdy nesmí být zdrojový obraz, ani s `--overwrite`. Nástroj ho pozná i přes jiný zápis cesty
(`..`), pevný nebo symbolický odkaz.

Každá úprava běží na kopii obrazu v paměti, výsledek se znovu rozebere a ověří (stejné soubory,
nezměněné bajty mimo upravenou oblast) a teprve potom se uloží. Uložení jde přes obnovovací kopii:
vedle obrazu vznikne `<jméno>.rescue-YYYYMMDD-HHMMSS.<přípona>`, potom se přepíše originál a po
úspěchu se kopie smaže. Když uložení selže, nástroj vypíše cestu ke kopii s upraveným obrazem.

## Příkazy podrobně

### info, dir, blocks, check

`info` vypíše formát, délku souboru, počet souborů, obsazené a volné místo stopy, největší tělo
dalšího souboru, počet souborů, které se ještě vejdou, a stav (`clean` nebo počet druhů nálezů); u obrazu s nálezy i všechny nálezy stejnými řádky jako `check` (v JSON a CSV pole `findings`).
`dir` vypíše číslo, jméno, typ, velikost, adresu uložení a spuštění a poznámku `damaged` u položky
s poškozenou hlavičkou nebo tělem; u obrazu s nálezy přidá za souhrn řádek "Warning: N finding
kind(s), edits are refused (see 'check')" (u `-o json` a `-o csv` na stderr) a návratový kód zůstává 0.
`blocks` vypíše pro každý blok druh (`count`, `header`, `body`,
`data`, `pattern`, `raw`), offset ve stopě (u QDF bez 16 B hlavičky), offset v souboru obrazu, velikost dat,
značku, příznak, stav konce a vlastníka. V JSON a CSV jsou to pole `offset` (ve stopě) a `file_offset`
(v souboru obrazu, v CSV poslední sloupec). Bez `--all` vypíše bloky v rozsahu počtu (blok s počtem a bloky souborů)
a řádek "N more blocks after the count (use --all)", když za počtem jsou další bloky (chráněné nebo
zbytky). `check` vypíše všechny nálezy s počty, u neznámých bajtů i offset prvního ve stopě a v souboru, a vrací 1, když nějaký nález je.

Formáty `-o json` a `-o csv` podporují tyto čtyři příkazy a také `compact --dry-run`
a `recover --dry-run`. Jinde je nástroj odmítne s chybou.

### get

Vyčte soubor jako MZF (hlavička 128 B + tělo). Bajty 12h a 13h hlavičky QD se ztratí, komentář MZF má
38 B z QD a nuly. Soubor se nejdřív zapíše do nového dočasného souboru `<výstup>.qdtmp` (když to jméno už existuje, `<výstup>.qdtmp-1` a dál; existující soubor takového jména se nikdy nepřepíše ani nesmaže) a teprve po úspěchu se přejmenuje na cíl, takže při chybě nezůstane neúplný soubor a existující cíl (s `--overwrite`) zůstane beze změny; `--out` rovné obrazu se odmítne. Bez `--out` se zapíše `<jméno>.mzf` do aktuálního adresáře (jméno očištěné pro
souborový systém); existující soubor se bez `--overwrite` nepřepíše. Funguje i nad obrazem s nálezy.

### put

Přidá soubor MZF za poslední soubor. Jméno je z hlavičky MZF, nebo z `--name`. Při kolizi jmen příkaz
bez `--auto-rename` skončí chybou a obraz se nezmění; s `--auto-rename` se ke jménu připojí `~N`
(první volné N) a jméno se zkrátí na 16 znaků. Typ souboru se nemění; `--rom-types` převede typy 04h
a 05h jako monitor QX. Soubor se musí vejít (u MZQ nejvýš do 82 958 B obrazu).

### rename, delete

`rename` změní jen jméno; jméno nesmí patřit jinému souboru. `delete` smaže jeden nebo víc souborů
najednou na jedné kopii a ověří výsledek jednou. Bez `-y` se na interaktivním terminálu ptá na potvrzení.

### create

Vytvoří nový naformátovaný obraz (QDF 81 936 B, MZQ 61 454 B); `--blank` vyrobí nenaformátovaný (samé
nuly, takže není čistý a projde na něm jen `format`). Existující soubor se bez `--overwrite` nepřepíše.

### format

Naformátuje obraz a smaže vše. Před operací vypíše každý ztracený soubor (číslo od 1, jméno podle `--charset`, velikost), chráněné
bloky a bloky s vadným CRC za počtem a neznámé bajty mimo bloky; totéž vypíše i s `-y`. Když je obraz neobvyklý (MZQ delší než 82 958 B, QDF jiné délky
než 81 936 B nebo s jinými bajty rezervy hlavičky než FFh), nahradí se novým standardním obrazem stejného
formátu a nástroj před potvrzením i po operaci řekne, že se **změní délka souboru nebo hlavička**.
Bez `-y` se na interaktivním terminálu ptá na potvrzení.

### convert

Převede obraz do druhého formátu do **nového souboru**; zdroj se nikdy nemění. Vždy vypíše zprávu
(bloky vstupní a výstupní, ztráty, délka výsledku). Ztráta, která vyžaduje souhlas, je vynechaný
useknutý poslední blok, blok s vadným koncem, surový blok s neznámou značkou nebo neznámá data mimo
bloky; rozdíl CRC, mezer a poloh bloků plyne z formátu a souhlas nevyžaduje.

- bez `--accept-loss` převod se ztrátou skončí chybou (kód 1), zpráva se vypíše a nic se nezapíše;
- `--dry-run` vypíše zprávu a nezapíše nic (kód 0, při ztrátě s poznámkou, že ostrý běh by potřeboval
  `--accept-loss`);
- `--out` rovné zdrojovému souboru se odmítne; existující `--out` jen s `--overwrite`;
- převod do téhož formátu se odmítne; zdroj bez jediného bloku se odmítne.

QDF -> MZQ doplní výsledek nulami na 82 958 B, MZQ -> QDF dá standardní QDF 81 936 B se skutečnými
CRC-16 a kanonickými mezerami.

### reorder

Seřadí soubory. Argumenty jsou dosavadní čísla (nebo jména) **všech** souborů v novém pořadí, každý právě
jednou: `reorder 3 1 2` dá na první místo dosavadní třetí soubor. Stejné pořadí není chyba a soubor se pak
nepřepisuje.

### replace

Nahradí obsah souboru obsahem MZF. Jméno a pozice na disku zůstanou, typ, adresy, komentář a data jsou
z MZF. Nová data smějí být kratší i delší, pokud se vejdou.
Bez `-y` se na interaktivním terminálu ptá na potvrzení a uvede číslo, jméno, dosavadní a novou délku.

### compact

Uloží soubory hned za sebe s kanonickými mezerami a zahodí vše mezi nimi a za nimi (zbytky vzoru po
formátování, staré bloky, neznámá data). Soubory zůstanou bajt po bajtu stejné a ve stejném pořadí.

- bez `--out` upraví obraz na místě, a to jen čistý; když se přitom něco zahodí, ptá se bez `-y` na
  interaktivním terminálu na potvrzení;
- s `--out` zapíše nový obraz i ze zdroje s nálezy, zdroj se nemění;
- chráněné bloky za rozsahem počtu přenese jen s `--out` a `--force-protected`, a to za poslední soubor;
- `--dry-run` vypíše zprávu a nic nezapíše, i s `-o json` nebo `-o csv`.

Zpráva vždy uvádí počet zahozených nenulových bajtů mimo bloky (`dropped_outside`), zahozené bloky za
počtem (`dropped_blocks`), zachované chráněné bloky (`kept_protected`) a jejich starou a novou polohu
v souboru obrazu. Když obraz setřást nejde (blok v rozsahu počtu s vadným CRC, chybějící bloky, neplatný
nebo chybějící počet), příkaz vypíše důvod s číslem bloku, nic nezapíše a odkáže na `recover`.

### recover

Najde čitelné soubory i tehdy, když je poškozený počet bloků nebo délka některého bloku, a uloží je do
**nového obrazu**. Zdroj se nikdy nemění. Soubor se zachrání jen tehdy, když má platnou hlavičku i tělo;
poškozená data příkaz neopravuje.

Příkaz vždy vypíše nalezené soubory (číslo od 1, jméno, typ, velikost, adresy a offset bloku
hlavičky) a přeskočené bloky (číslo bloku, offset, délka, stav konce, důvod a soubor, kterému blok patřil).
Jméno ve sloupci `File` je vždy přečtené z hlavičky s platným koncem; `-` znamená, že soubor nejde určit,
`not certain` tělo, jehož délka hlavičce před ním neodpovídá, a `(same header as file N)` hlavičku shodnou
s hlavičkou nalezeného souboru N, tedy možná jen její druhý exemplář. `(same header as another skipped block)`
je totéž u hlavičky souboru, který zachránit nejde: ten se mezi ztracené počítá jen jednou. Řádek s `-` místo čísla bloku a důvodem
`header inside other data` je čitelná hlavička ztraceného souboru, která leží v datech jiného bloku nebo v mezeře.

Souhrn pod výpisem říká, kolik souborů zachránit jde a kolik ne. Nulu ztracených uvede, jen když nic nenaznačuje, že by
další soubor chyběl:

| Souhrn | Význam |
|--------|--------|
| `Files that can be saved: 3, files that cannot: 1.` | Přeskočené bloky patří jen jmenovaným souborům. Hlavička a tělo téhož souboru se počítají jednou |
| `Files that can be saved: 3. Skipped blocks may contain other files.` | Žádný ztracený soubor nejde jmenovat, ale o některém přeskočeném bloku nejde říct, komu patřil |
| `Files that can be saved: 3. Other files may be missing; see Check.` | Na stopě je méně bloků, než udává počet, nebo mimo nalezené soubory zbyly neznámé bajty. Podrobnosti vypíše `check` |
| `Files that can be saved: 3. Other files may be missing or in skipped blocks; see Check.` | Platí oba předchozí důvody |
| `Files that can be saved: 3, files that cannot: at least 1. ...` | Jmenované soubory jsou ztracené a z důvodu v další větě mohou chybět i jiné |

**Souhrn není záruka.** Po ztraceném souboru nemusí na stopě zůstat nic, například když je vynulovaný a blok počtu je
poškozený nebo má nižší počet. Nalezené soubory vždy porovnejte s tím, co na disku mělo být.

Počtu se věří, jen když má jeho blok platný konec a hodnota je nejvýš 254; počet 255 chráněných disků se nebere v úvahu.
Hlavička v datech, která délkou patří ke ztracenému souboru, může být jeho obsahem (například výpisem jiného Quick
Disku): výpis ji uvede, ale mezi prokazatelně ztracené se nepočítá. Data zachráněného souboru se neprohledávají.

Poznámky u souborů:

| Poznámka | Význam |
|----------|--------|
| `after the count` | Soubor leží za rozsahem počtu, běžný výpis ho neukáže |
| `found by search` | Běžný rozbor stopy ho nezná, našlo ho hledání. Může jít i o data uvnitř jiného poškozeného souboru, obsah proto ověřte |
| `same name as N` | Stejné jméno má i soubor N. Zachovají se oba |

- `--dry-run` jen vypíše seznam (`-o json`: pole `files` a `skipped`; `-o csv`: jedna tabulka, první
  sloupec `kind` je `file` nebo `skipped`) a `--out` nepotřebuje. Přeskočený blok má i `file` (jméno souboru,
  prázdné, když není přečtené z hlavičky), `file_state` (`known`, `uncertain`, `unknown`, `repeated` = stejná
  hlavička jako nalezený soubor nebo jako dřívější přeskočený blok), `same_header_as` (číslo nalezeného souboru,
  jinak 0) a `may_hold_file` (s blokem se
  mohl ztratit soubor, o kterém nejde nic říct). Hlavička uvnitř jiných dat má `reason` `hidden_header`, v JSON
  `block` -1 a v CSV prázdné `number`. Na konci JSON jsou `missing_blocks` (kolik bloků podle počtu chybí)
  a `unknown_bytes` (neznámé bajty mimo nalezené soubory); v CSV mají při nenulové hodnotě vlastní poslední řádek
  s `kind` `missing_blocks` nebo `unknown_bytes` a hodnotou v `number`;
- `--pick 3,1` uloží jen vybrané soubory v zadaném pořadí;
- `--format` určí formát výsledku, výchozí je formát zdroje;
- když se vybrané soubory nevejdou, skončí chybou "The selected files do not fit on one Quick Disk";
- když se nenajde žádný soubor, skončí chybou a nic nezapíše (s `--dry-run` kód 0).

Všechny offsety jsou v textu, JSON i CSV **v souboru obrazu** (u QDF včetně 16 B hlavičky), takže jdou rovnou
použít v `patch` a `export-range`. Sloupec `File offset` (v JSON a CSV `offset`) je u souboru i přeskočeného bloku
začátek bloku i se synchronizací, stejně jako ve výpisu `blocks`; u souboru jde o blok hlavičky. `header_offset`
a `body_offset` souboru v JSON a CSV ukazují na značku bloku A5h; data těla začínají o 4 B dál.

QDF s poškozeným textem `-QD format-` na začátku `recover` odmítne. Je-li to ve skutečnosti obraz MZQ, stačí ho
přejmenovat na `.mzq`. U QDF nejdřív text opravte a dál pracujte s kopií:
`patch --offset 0 --hex "2D 51 44 20 66 6F 72 6D 61 74 2D" --out opraveny.qdf`.

### put-mzt, get-mzt

MZT je několik souborů MZF za sebou v jednom souboru. `put-mzt` přidá **všechny, nebo žádný**: nejdřív
ověří celý vstup a při jakékoli chybě se obraz nezmění. Kolize jména je chyba, zpráva uvede číslo souboru
v MZT (od 1, hlavičky rychlosti `CMTSPEED` se do něj nepočítají) a jeho jméno; s `--auto-rename` se kolidující soubory přejmenují na `~N`. Za posledním
souborem nesmí nic být, výplň nulami (třeba po přenosu přes CP/M) příkaz odmítne. Hlavičky rychlosti
`CMTSPEED` se přeskočí a příkaz to ohlásí, stejně jako soubory, které přišly o konec komentáře MZF
(na Quick Disku má jen 38 B).

`get-mzt` zapíše zadané soubory, bez argumentů všechny. Pořadí je vždy podle disku, ne podle argumentů.
Poškozený soubor ve výběru je chyba a nic se nezapíše. Když má hlavička nenulové bajty 12h nebo 13h,
které MZF neuloží, příkaz to ohlásí.

### put-raw

Přidá obsah libovolného souboru (nejvýš 65 535 B) jako nový soubor na konec. `--name` je povinné, typ je
bez volby `--type` 01h a adresy bez `--start` a `--exec` 1200h. Kolize jmen se řeší jako u `put`.

### patch, fix-crc, set-count, export-range

Expertní zásahy do bajtů obrazu. Vždy zapisují **nový soubor** (`--out`), zdroj se nikdy nemění a smí mít
nálezy. Po zápisu nástroj vypíše varování, když má nový obraz nálezy nebo už není rozpoznatelný jako
Quick Disk; návratový kód zůstává 0.

- `patch` přepíše bajty od offsetu v souboru obrazu. Délka obrazu se nemění a CRC bloků se
  nepřepočítávají. `--out` nesmí být soubor z `--from`, ani s `--overwrite`.
- `fix-crc` přepočítá CRC jednoho bloku QDF (číslo od 0 jako v `blocks`) a vypíše uložené i spočítané CRC.
  MZQ žádné CRC nemá. Blok s vadnou délkou se počítá s touto vadnou délkou.
- `set-count` změní počet bloků v bloku počtu, u QDF i s jeho CRC, a vypíše, které bloky do rozsahu přibyly
  nebo z něj vypadly. Počet musí být sudý (každý soubor má dva bloky) a nejvýš takový, kolik bloků na
  stopě je; jinak příkaz vypíše povolené maximum. Když na stopě blok počtu není, použijte `recover`.
- `export-range` zapíše úsek souboru obrazu beze změny do souboru.

## Návratové kódy

| Kód | Význam |
|-----|--------|
| 0 | Úspěch (u `check` čistý obraz) |
| 1 | Chyba (včetně `check` s nálezy, odmítnuté úpravy nečistého obrazu, převodu se ztrátou bez `--accept-loss`, výstupu do zdrojového obrazu) |

## Příklady

```bash
mzdsk-qd disk.qdf create --format qdf
mzdsk-qd disk.qdf put game.mzf
mzdsk-qd disk.qdf put game.mzf --auto-rename
mzdsk-qd disk.qdf dir
mzdsk-qd -o json disk.qdf dir
mzdsk-qd disk.qdf get 1 --out game.mzf
mzdsk-qd disk.qdf get GAME
mzdsk-qd disk.qdf rename 1 NEWNAME
mzdsk-qd -y disk.qdf delete 2 3
mzdsk-qd disk.qdf check
mzdsk-qd disk.qdf blocks --all
mzdsk-qd disk.qdf convert --to mzq --out disk.mzq --dry-run
mzdsk-qd disk.qdf convert --to mzq --out disk.mzq
mzdsk-qd -y disk.qdf format
mzdsk-qd disk.qdf reorder 3 1 2
mzdsk-qd disk.qdf replace GAME game-v2.mzf
mzdsk-qd disk.qdf compact --dry-run
mzdsk-qd disk.qdf compact
mzdsk-qd disk.qdf put-mzt tape.mzt --auto-rename
mzdsk-qd disk.qdf get-mzt --out tape.mzt
mzdsk-qd disk.qdf put-raw data.bin --name DATA --type 03h --start 0xC000 --exec 0xC000
mzdsk-qd damaged.qdf recover --dry-run
mzdsk-qd damaged.qdf recover --out rescued.qdf --pick 1,3
mzdsk-qd damaged.qdf export-range --offset 7998 --length 394 --out block.bin
mzdsk-qd damaged.qdf patch --offset 1F40h --hex "A5 05" --out patched.qdf
mzdsk-qd patched.qdf fix-crc 2 --out fixed.qdf
mzdsk-qd damaged.qdf set-count 4 --out counted.qdf
```

Příklad výstupu `dir`:

```
  #   Name              Type  Size   Start  Exec   Note
  --- ----------------  ----  -----  -----  -----  ----
  1   BETA              01    500    1200   1200

  1 file(s), 73416 bytes free
```

## Soubory a omezení

- Načtení obrazu je omezené na 4 MiB (skutečné obrazy mají nejvýš desítky KB).
- Cesty i jména smí obsahovat jiné než ASCII znaky. Na Windows nástroj bere argumenty ze široké
  příkazové řádky a soubory otevírá, ukládá a přejmenovává přes široké API (UTF-16), takže
  `mzdsk-qd "žluť.qdf" create` vytvoří právě `žluť.qdf`. Zprávy vypisují cesty a jména v UTF-8;
  konzole s jinou kódovou stránkou ukáže jiné než ASCII znaky špatně (jen na obrazovce).
- `mzdsk-info` obraz Quick Disku pozná a vypíše krátký souhrn; k práci s ním použijte `mzdsk-qd`.
  `mzdsk-create` Quick Disk nevytváří, od toho je `mzdsk-qd create`.
