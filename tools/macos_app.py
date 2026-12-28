#!/usr/bin/env python3
"""Sestaví z přeloženého GUI aplikaci pro macOS (mzdisk.app) a zabalí ji do ZIPu. Volá ho `make portable-mac`.

Samotný `build-gui/mzdisk` potřebuje knihovny z Homebrew a nejde na něj pustit soubor z Finderu ani Docku.
Aplikace má tuto stavbu:

    mzdisk.app/Contents/Info.plist        jméno, verze, typy souborů (DSK, QDF, MZQ)
    mzdisk.app/Contents/MacOS/mzdisk      program
    mzdisk.app/Contents/Frameworks/       přibalené knihovny (SDL3, libintl a co potřebují)
    mzdisk.app/Contents/Resources/        ui_resources, locale, docs, ikona, LICENSE a licenses/

Program hledá písma, překlady a příručku ve složce, kterou vrátí SDL_GetBasePath(). To je v aplikaci `.app`
složka Resources, mimo ni složka programu.

Skript používá jen nástroje z Xcode Command Line Tools a systému: otool, install_name_tool, codesign, sips,
iconutil a ditto. Aplikace je podepsaná jen místně (ad hoc), bez účtu vývojáře Apple. Staženou aplikaci proto
macOS napoprvé zablokuje, návod je v přiloženém README-macOS.txt.

Licence: LICENSE projektu a licence vloženého kódu přidá tools/package_licenses.py, licence každé přibalené
knihovny se hledají v jejím balíku Homebrew (homebrew_notices()). Knihovna bez licence aplikaci nesestaví.

Výsledek se na konci zkontroluje: všechny odkazy na knihovny míří do systému nebo do Frameworks a podpis platí.
"""
import os
import platform
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import package_licenses                 # noqa: E402  (sdílený sběr licencí s make portable-gui)

APP = "mzdisk.app"
BUNDLE_ID = "io.github.michalhucik.mzdisk"
FRAMEWORKS = "@executable_path/../Frameworks/"
#: Soubory s licencí v kořeni balíku Homebrew: obvyklá jména a jména podle identifikátoru SPDX (podle emulátoru).
NOTICES = re.compile(r"(?:LICEN[CS]E|COPYING|COPYRIGHT|NOTICE)(?:[._-].*)?"
                     r"|(?:[AL]?GPL|MIT|BSD|Apache|MPL|ISC|Zlib|Unlicense|CC0|BSL|OFL|Unicode)"
                     r"(?:-[A-Za-z0-9.+-]+)?\.(?:txt|md)", re.I)
#: Text LGPL k libintl pro případ, že ho balík gettext v Homebrew nemá (zdroj gettext ho má jen
#: v gettext-runtime/intl/COPYING.LIB, kořenový COPYING je GPL a na něj jen odkazuje).
LIBINTL_LGPL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "licenses", "libintl-COPYING.LIB")
#: Knihovny, které má každý macOS, se nepřibalují.
SYSTEM = ("/usr/lib/", "/System/")
#: (přípona, popis) obrazů, které jde otevřít dvojklikem a puštěním na ikonu. MZF není obraz, do seznamu nepatří.
DOCUMENTS = (("dsk", "Sharp MZ floppy disk image"), ("qdf", "Sharp MZ Quick Disk image (QDF)"),
             ("mzq", "Sharp MZ Quick Disk image (MZQ)"))

README = """mzdisk {version} for macOS ({arch})

Requires macOS {minos} or newer.

First start
-----------
The application is not signed with an Apple developer certificate, so macOS
blocks it after download:

1. Move mzdisk.app to the Applications folder and open it. macOS refuses.
2. Open System Settings > Privacy & Security, scroll down and click
   "Open Anyway" next to mzdisk. Confirm.

Or remove the download mark in Terminal:

    xattr -dr com.apple.quarantine /Applications/mzdisk.app

This is needed only once.

Opening files
-------------
Drop a DSK, QDF or MZQ image onto the window or onto the icon in Finder or
the Dock, or use Open With. If all windows already show a disk, the image
opens in a new one.

Keyboard shortcuts use Cmd. The user manual writes them with Ctrl.

Licenses
--------
mzdisk is free software under the GNU General Public License version 3.
The license and the licenses of the bundled libraries, code and fonts are
inside the application: mzdisk.app/Contents/Resources/LICENSE and
mzdisk.app/Contents/Resources/licenses/README.txt.

https://github.com/michalhucik/mzdisk
"""


def run(*cmd):
    """Spustí příkaz a vrátí jeho výstup; při chybě skončí s textem chyby."""
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("Error: %s failed:\n%s%s" % (" ".join(cmd), r.stdout, r.stderr))
    return r.stdout


def libraries(path):
    """Odkazy na knihovny v souboru Mach-O, bez vlastního jména knihovny."""
    refs = re.findall(r"^\t(\S.*?) \(compatibility version", run("otool", "-L", path), re.M)
    own = re.findall(r"^(/\S.*|@\S.*)$", run("otool", "-D", path), re.M) if path.endswith(".dylib") else []
    own = [o for o in own if not o.endswith(":")]
    return [r for r in refs if r not in own]


def load_commands(path):
    """(cesty rpath, nejnižší verze macOS jako dvojice čísel) ze souboru Mach-O."""
    out = run("otool", "-l", path)
    rpaths = re.findall(r"cmd LC_RPATH\n\s*cmdsize \d+\n\s*path (.+?) \(offset", out)
    m = re.search(r"^\s*minos (\d+)\.(\d+)", out, re.M) or re.search(r"LC_VERSION_MIN_MACOSX\n.*\n\s*version (\d+)\.(\d+)", out)
    return rpaths, (int(m.group(1)), int(m.group(2))) if m else (0, 0)


def locate(ref, source, rpaths):
    """Skutečný soubor odkazu `ref` z knihovny nebo programu `source`."""
    here = os.path.dirname(os.path.realpath(source))
    if ref.startswith("@rpath/"):
        name = ref[len("@rpath/"):]
        places = [p.replace("@loader_path", here).replace("@executable_path", here) for p in rpaths] + [here]
        candidates = [os.path.join(p, name) for p in places]
    else:
        candidates = [ref.replace("@loader_path", here).replace("@executable_path", here)]
    for c in candidates:
        if os.path.isfile(c):
            return os.path.realpath(c)
    sys.exit("Error: library %s needed by %s not found" % (ref, source))


def bundle_libraries(program, frameworks):
    """Přibalí všechny nesystémové knihovny programu i knihoven a přepíše odkazy na ně.

    Vrací dvojici: seznam souborů v aplikaci a slovník jméno knihovny -> původní soubor (pro licence)."""
    os.makedirs(frameworks)
    done = {}                           # jméno v aplikaci -> původní soubor
    queue = [(program, program)]        # (soubor v aplikaci, odkud se hledají jeho knihovny)
    while queue:
        target, source = queue.pop()
        rpaths, _ = load_commands(source)
        changes = []
        for ref in libraries(source):
            if ref.startswith(SYSTEM):
                continue
            real = locate(ref, source, rpaths)
            name = os.path.basename(ref)
            if name not in done:
                done[name] = real
                copy = os.path.join(frameworks, name)
                shutil.copy(real, copy)
                os.chmod(copy, 0o755)
                queue.append((copy, real))
            elif done[name] != real:
                sys.exit("Error: two different libraries named %s: %s and %s" % (name, done[name], real))
            changes += ["-change", ref, FRAMEWORKS + name]
        for p in rpaths:
            changes += ["-delete_rpath", p]
        if target != program:
            changes += ["-id", FRAMEWORKS + os.path.basename(target)]
        if changes:
            # podpis se úpravou zneplatní (nástroj na to upozorní), na konci se podepíše znovu
            run("install_name_tool", *changes, target)
    return [os.path.join(frameworks, n) for n in sorted(done)], dict(done)


def is_lgpl(path):
    """Zda soubor obsahuje text GNU Lesser General Public License."""
    with open(path, encoding="utf-8", errors="replace") as f:
        return "GNU LESSER GENERAL PUBLIC LICENSE" in f.read().upper()


def homebrew_notices(resources, sources):
    """Zkopíruje licence přibalených knihoven z jejich balíků Homebrew do Resources/licenses/<balík>/.

    Hledá v kořeni balíku (NOTICES), jinak ve složkách LICENSES, share/licenses a share/doc. libintl musí mít
    text LGPL: když ho balík gettext nemá, přidá se kopie LIBINTL_LGPL jako licenses/gettext/intl/COPYING.LIB.

    @param resources Složka Resources aplikace.
    @param sources   Slovník jméno knihovny -> původní soubor v Homebrew (z bundle_libraries()).
    @return Řádky soupisu (popis, složka) pro package_licenses.write_readme().
    @exception SystemExit Když knihovna neleží v Cellar nebo její balík nemá licenci.
    """
    kegs = {}                           # keg -> [knihovny]
    missing = []
    for name, source in sorted(sources.items()):
        parts = source.split(os.sep)
        if "Cellar" not in parts or len(parts) < parts.index("Cellar") + 4:
            missing.append(source)
            continue
        kegs.setdefault(os.sep.join(parts[:parts.index("Cellar") + 3]), []).append(name)
    rows = []
    for keg, names in sorted(kegs.items()):
        formula, version = keg.split(os.sep)[-2:]
        found = sorted(os.path.join(keg, f) for f in os.listdir(keg)
                       if os.path.isfile(os.path.join(keg, f)) and NOTICES.fullmatch(f))
        if not found:
            for place in ("LICENSES", "share/licenses", "share/doc"):
                for d, _, files in os.walk(os.path.join(keg, place)):
                    found += [os.path.join(d, f) for f in sorted(files) if place == "LICENSES" or NOTICES.fullmatch(f)]
        extra = []
        if any(n.startswith("libintl") for n in names) and not any(is_lgpl(f) for f in found):
            libs = [os.path.join(d, f) for d, _, files in os.walk(keg) for f in files if f == "COPYING.LIB"]
            extra = [(f, os.path.relpath(f, keg)) for f in libs if is_lgpl(f)] or [(LIBINTL_LGPL, "intl/COPYING.LIB")]
        if not found and not extra:
            missing.append("%s (%s)" % (", ".join(names), keg))
            continue
        for f in found:
            package_licenses.copy_into(f, resources, "licenses/%s/%s" % (formula, os.path.relpath(f, keg).replace(os.sep, "/")))
        for f, rel in extra:
            package_licenses.copy_into(f, resources, "licenses/%s/%s" % (formula, rel.replace(os.sep, "/")))
        rows.append(("%s (Homebrew %s %s)" % (", ".join(names), formula, version), "licenses/%s/" % formula))
    if missing:
        sys.exit("Error: library licenses not found: " + ", ".join(missing))
    return rows


def make_icon(logo, out):
    """Z čtvercového PNG vyrobí ikonu .icns se všemi velikostmi."""
    with tempfile.TemporaryDirectory() as tmp:
        folder = os.path.join(tmp, "mzdisk.iconset")
        os.makedirs(folder)
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                name = "icon_%dx%d%s.png" % (size, size, "@2x" if scale == 2 else "")
                px = str(size * scale)
                run("sips", "-z", px, px, logo, "--out", os.path.join(folder, name))
        run("iconutil", "-c", "icns", folder, "-o", out)


def info_plist(version, minos, languages):
    """Obsah Info.plist."""
    types = [("%s.%s" % (BUNDLE_ID, ext), ext, text) for ext, text in DOCUMENTS]
    return {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleDisplayName": "mzdisk",
        "CFBundleDocumentTypes": [{"CFBundleTypeName": text, "CFBundleTypeRole": "Editor", "LSHandlerRank": "Alternate",
                                   "LSItemContentTypes": [uti], "CFBundleTypeExtensions": [ext]}
                                  for uti, ext, text in types],
        "CFBundleExecutable": "mzdisk",
        "CFBundleIconFile": "mzdisk",
        "CFBundleIdentifier": BUNDLE_ID,
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleLocalizations": ["en"] + languages,
        "CFBundleName": "mzdisk",
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "LSApplicationCategoryType": "public.app-category.utilities",
        "LSMinimumSystemVersion": minos,
        "NSHighResolutionCapable": True,
        "NSPrincipalClass": "NSApplication",
        "UTImportedTypeDeclarations": [{"UTTypeIdentifier": uti, "UTTypeDescription": text, "UTTypeConformsTo": ["public.data"],
                                        "UTTypeTagSpecification": {"public.filename-extension": [ext]}}
                                       for uti, ext, text in types],
    }


def verify(app, files):
    """Ověří, že aplikace nepotřebuje nic mimo systém a že podpis platí."""
    frameworks = os.path.join(app, "Contents", "Frameworks")
    for path in files:
        for ref in libraries(path):
            inside = ref.startswith(FRAMEWORKS) and os.path.isfile(os.path.join(frameworks, ref[len(FRAMEWORKS):]))
            if not (inside or ref.startswith(SYSTEM)):
                sys.exit("Error: %s still depends on %s" % (path, ref))
        if load_commands(path)[0]:
            sys.exit("Error: %s still has an rpath" % path)
    run("codesign", "--verify", "--deep", "--strict", app)


def main():
    if len(sys.argv) != 6:
        sys.exit("Usage: macos_app.py <program> <version> <logo.png> <html docs dir> <output dir>")
    if sys.platform != "darwin":
        sys.exit("Error: mzdisk.app can be built only on macOS")
    program, version, logo, html, out = sys.argv[1:]
    arch = platform.machine()
    name = "mzdisk-gui-%s-macos-%s" % (version, arch)
    folder = os.path.join(out, name)
    app = os.path.join(folder, APP)
    contents = os.path.join(app, "Contents")
    resources = os.path.join(contents, "Resources")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(os.path.join(contents, "MacOS"))
    os.makedirs(resources)

    binary = os.path.join(contents, "MacOS", "mzdisk")
    shutil.copy(program, binary)
    libs, sources = bundle_libraries(binary, os.path.join(contents, "Frameworks"))

    shutil.copytree("ui_resources", os.path.join(resources, "ui_resources"))
    shutil.copytree("locale", os.path.join(resources, "locale"))
    for lang in ("cz", "en"):
        docs = os.path.join(resources, "docs", lang)
        os.makedirs(docs)
        shutil.copy(os.path.join("docs", lang, "gui-mzdisk.md"), docs)
        shutil.copy(os.path.join(html, lang, "gui-mzdisk.html"), docs)
        shutil.copytree(os.path.join("docs", lang, "img"), os.path.join(docs, "img"))
    make_icon(logo, os.path.join(resources, "mzdisk.icns"))
    rows = package_licenses.add_common(resources)
    rows += homebrew_notices(resources, sources)
    package_licenses.write_readme(resources, rows)

    minos = "%d.%d" % max(load_commands(f)[1] for f in [binary] + libs)
    with open(os.path.join(contents, "Info.plist"), "wb") as f:
        plistlib.dump(info_plist(version, minos, sorted(os.listdir("locale"))), f)
    with open(os.path.join(folder, "README-macOS.txt"), "w", encoding="utf-8") as f:
        f.write(README.format(version=version, arch=arch, minos=minos))

    for path in libs + [app]:           # nejdřív knihovny, pak celek
        run("codesign", "--force", "--sign", "-", path)
    verify(app, [binary] + libs)

    archive = folder + ".zip"
    if os.path.exists(archive):
        os.remove(archive)
    run("ditto", "-c", "-k", "--keepParent", folder, archive)   # zachová práva a podpis
    print("Bundled libraries: %s" % ", ".join(os.path.basename(f) for f in libs))
    print("Licenses: %d bundled parts in Contents/Resources/licenses" % len(rows))
    print("Requires macOS %s or newer (%s)" % (minos, arch))
    print("=== Done: %s ===" % archive)


if __name__ == "__main__":
    main()
