# Původ knihovny qd

Knihovna `qd` (Quick Disk: jádro, rozbor stopy, zapisovač, MZQ, QDF, adresář souborů) je převzatá z emulátoru
mz800new beze změny.

- Zdroj: `~/projects/mz800new/src/libs/qd/` (osm souborů `qd.c/.h`, `qd_mzq.c/.h`, `qd_qdf.c/.h`, `qd_dir.c/.h`).
- Commit emulátoru: `1aa9b66f5` (2026-12-17; předtím `f8dcda471`, verze 0.4.1, a `7451f6222`, verze 0.4.0).
- Verze: `QD_VERSION` 0.4.2 (`qd.h`).
- Shoda ověřena `cmp` proti zdroji; `generic_driver` a `mzf` jsou s emulátorem bajtově shodné, takže se kopie
  překládá s includy z `src/` beze změny.

## Pravidlo

Kanonická kopie je emulátor. mzdisk soubory v tomto adresáři nemění. Nalezenou vadu nebo požadavek na
změnu je třeba poslat jako podnět (emulátor, resp. báze mz800-knowledge), novou verzi pak převzít celou
a zapsat sem nový commit a verzi.

## Odkazy

- Vývojová dokumentace knihovny v emulátoru: `~/projects/mz800new/devdoc/libs/qd/`.
- Báze mz800-knowledge: `~/projects/mz800-knowledge/public/toolchain/sdilene-knihovny.md`.
- Testy v mzdisku: `tests/libs/test_qd.c` (převod testů emulátoru na `tests/test_framework.h`).
