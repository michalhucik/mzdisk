#!/usr/bin/env python3
"""Doplní do balíku GUI licenci projektu a licence přibaleného cizího kódu. Volá ho `make portable-gui`
a `tools/macos_app.py`.

Do kořene balíku dá:

    LICENSE                     licence mzdisku (GPLv3)
    licenses/README.txt         soupis cizích částí balíku a kde je jejich licence
    licenses/<část>/...         texty licencí vloženého kódu (Dear ImGui, ImGuiFileDialog, dirent, stb,
                                ImWidgets, IconFontCppHeaders) a přibalených knihoven

Licence písem a obrázků leží v ui_resources/ (balík tu složku kopíruje celou), soupis je odkazuje (RESOURCES).

Knihovny DLL z MSYS2 (volba --msys2-prefix): ke každému souboru *.dll v kořeni balíku najde `pacman -Qo` balík
MSYS2 a zkopíruje celý jeho strom share/licenses/<balík>/ i s podsložkami (gettext-runtime má text LGPL k libintl
až v intl/COPYING.LIB). Knihovna bez balíku nebo bez licence je chyba a balík se nesestaví.

Použití:

    python3 tools/package_licenses.py <kořen balíku> [--msys2-prefix /ucrt64]

Spouští se z kořene repozitáře. Návratový kód: 0 = hotovo, jinak chybová zpráva na stderr.
"""
import os
import re
import shutil
import subprocess
import sys

#: Licence projektu v kořeni repozitáře.
PROJECT_LICENSE = "LICENSE"

#: Vložený cizí kód: (popis do soupisu, soubor s licencí v repozitáři, podsložka v licenses/).
EMBEDDED = (
    ("Dear ImGui (MIT)", "src/mzdisk/libs/imgui/LICENSE.txt", "imgui"),
    ("ImGuiFileDialog (MIT)", "src/mzdisk/libs/igfd/LICENSE", "ImGuiFileDialog"),
    ("dirent for Windows, part of ImGuiFileDialog (MIT)", "src/mzdisk/libs/igfd/dirent/LICENSE", "dirent"),
    ("stb_image, part of ImGuiFileDialog (MIT or public domain)", "src/mzdisk/libs/igfd/stb/LICENSE", "stb"),
    ("ImWidgets (Apache License 2.0)", "src/mzdisk/libs/imwidgets/LICENSE", "ImWidgets"),
    ("IconFontCppHeaders (zlib)", "src/mzdisk/libs/uikit/IconFontCppHeaders-licence.txt", "IconFontCppHeaders"),
)

#: Písma a obrázky z ui_resources/ (jen pro soupis; soubory kopíruje balík s ui_resources): (popis, licence,
#: soubor s licencí; cesta v repozitáři je zároveň cestou v balíku).
RESOURCES = (
    ("Inter font", "SIL Open Font License 1.1", "ui_resources/imgui/fonts/Inter-LICENSE.txt"),
    ("JetBrains Mono font", "SIL Open Font License 1.1", "ui_resources/imgui/fonts/JetBrainsMono-OFL.txt"),
    ("Lucide icons", "ISC", "ui_resources/imgui/fonts/lucide-LICENSE.txt"),
    ("Noto Sans CJK JP font", "SIL Open Font License 1.1", "ui_resources/imgui/fonts/NotoSansJP-OFL.txt"),
    ("Droid Sans font", "Apache License 2.0", "ui_resources/imgui/fonts/DroidSans-LICENSE.txt"),
    ("mzglyphs font (Sharp MZ characters), part of mzdisk", "GNU General Public License version 3", "LICENSE"),
    ("Language flags from flagcdn.com (Flagpedia.net)", "public domain", "ui_resources/imgui/images/flags/LICENSE.txt"),
)

README_HEAD = """mzdisk is free software, licensed under the GNU General Public License
version 3. The full text is in the file LICENSE.

This package also contains third-party software. Each part keeps its own
license; the texts are in the folders listed below.
"""


def run(*cmd):
    """Spustí příkaz a vrátí jeho standardní výstup bez koncových mezer.

    @param cmd Program a parametry.
    @return Výstup jako text.
    @exception subprocess.CalledProcessError Když příkaz skončí chybou.
    """
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout.strip()


def copy_into(src, root, rel):
    """Zkopíruje soubor do balíku na relativní cestu, adresáře založí.

    @param src  Zdrojový soubor.
    @param root Kořen balíku.
    @param rel  Cesta v balíku (s lomítky).
    """
    dst = os.path.join(root, *rel.split("/"))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)


def add_common(root):
    """Přidá licenci projektu a licence vloženého kódu.

    @param root Kořen balíku (u .app složka Resources).
    @return Seznam řádků soupisu (popis, složka v balíku).
    @exception SystemExit Když některý soubor s licencí v repozitáři chybí.
    """
    missing = [p for p in [PROJECT_LICENSE] + [e[1] for e in EMBEDDED] if not os.path.isfile(p)]
    missing += [r[2] for r in RESOURCES if not os.path.isfile(r[2])]
    if missing:
        sys.exit("Error: license files missing in the repository: " + ", ".join(missing))
    copy_into(PROJECT_LICENSE, root, "LICENSE")
    rows = []
    for title, src, folder in EMBEDDED:
        copy_into(src, root, "licenses/%s/%s" % (folder, os.path.basename(src)))
        rows.append((title, "licenses/%s/" % folder))
    return rows


def msys2_libraries(root, prefix):
    """Přidá licence knihoven DLL v kořeni balíku podle balíků MSYS2.

    @param root   Kořen balíku s knihovnami *.dll.
    @param prefix Prefix prostředí MSYS2 (`$MSYSTEM_PREFIX`, např. /ucrt64), odkud Makefile knihovny vzal. MSYS2
                  ho nativnímu Pythonu předá jako cestu Windows (C:/msys64/ucrt64), proto se převede `cygpath -u`.
    @return Seznam řádků soupisu (popis, složka v balíku).
    @exception SystemExit Když knihovna nepatří žádnému balíku nebo balík nemá licenci.
    """
    pkg_prefix = os.environ.get("MINGW_PACKAGE_PREFIX", "")
    prefix = run("cygpath", "-u", prefix)
    owners = {}                         # balík -> [knihovny]
    errors = []
    for name in sorted(f for f in os.listdir(root) if f.lower().endswith(".dll")):
        try:
            owners.setdefault(run("pacman", "-Qoq", "%s/bin/%s" % (prefix, name)), []).append(name)
        except (subprocess.CalledProcessError, OSError) as e:
            errors.append("%s (no MSYS2 package: %s)" % (name, e))
    rows = []
    for pkg in sorted(owners):
        short = pkg[len(pkg_prefix) + 1:] if pkg_prefix and pkg.startswith(pkg_prefix + "-") \
            else re.sub(r"^mingw-w64-(?:ucrt-|clang-)?[a-z0-9_]+-", "", pkg)
        version = run("pacman", "-Q", pkg).split()[-1]
        files = [p for p in run("pacman", "-Qlq", pkg).splitlines()
                 if "/share/licenses/" in p and not p.endswith("/")]
        if not files:
            errors.append("%s (package %s has no license files)" % (", ".join(owners[pkg]), pkg))
            continue
        for p in files:
            rel = p.split("/share/licenses/", 1)[1].split("/", 1)[1]
            copy_into(run("cygpath", "-m", p), root, "licenses/%s/%s" % (short, rel))
        rows.append(("%s (MSYS2 package %s %s)" % (", ".join(owners[pkg]), pkg, version), "licenses/%s/" % short))
    if errors:
        sys.exit("Error: library licenses not found: " + "; ".join(errors))
    return rows


def write_readme(root, rows):
    """Zapíše soupis licencí licenses/README.txt.

    @param root Kořen balíku.
    @param rows Řádky (popis, složka v balíku) vloženého kódu a knihoven.
    """
    lines = [README_HEAD, "Bundled code and libraries:", ""]
    lines += ["  %s\n      %s" % (title, where) for title, where in rows]
    lines += ["", "Fonts and images in ui_resources/:", ""]
    lines += ["  %s (%s)\n      %s" % (name, lic, f) for name, lic, f in RESOURCES]
    os.makedirs(os.path.join(root, "licenses"), exist_ok=True)
    with open(os.path.join(root, "licenses", "README.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def main():
    """Zpracuje příkazovou řádku a doplní licence do balíku."""
    args = sys.argv[1:]
    prefix = None
    if len(args) == 3 and args[1] == "--msys2-prefix":
        prefix = args[2]
        args = args[:1]
    if len(args) != 1 or prefix == "":
        sys.exit("Usage: package_licenses.py <package dir> [--msys2-prefix /ucrt64]")
    root = args[0]
    rows = add_common(root)
    if prefix is not None:
        rows += msys2_libraries(root, prefix)
    write_readme(root, rows)
    print("Licenses: %d bundled parts, LICENSE and licenses/README.txt" % len(rows))


if __name__ == "__main__":
    main()
