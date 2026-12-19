/**
 * @file fs_utf8.h
 * @brief Souborové operace nad cestami v UTF-8 (bez závislosti na GLib, SDL a ImGui).
 *
 * Všechny cesty v tomto modulu jsou řetězce v UTF-8. Na Windows se převádějí
 * na UTF-16 (MultiByteToWideChar s CP_UTF8 a MB_ERR_INVALID_CHARS) a volají se
 * "široká" API (_wfopen, MoveFileExW, _wremove, _wstat64, _wmkdir), takže
 * funkce nezávisejí na národním nastavení CRT ani na ANSI kódové stránce.
 * Jinde (Linux, macOS) jde o tenký obal nad POSIX funkcemi. Neplatné UTF-8
 * na Windows znamená selhání operace (errno = EINVAL).
 *
 * Modul je určen pro nastavení v uživatelském adresáři, jehož cesta může
 * obsahovat diakritiku (např. C:\\Users\\Jiří\\AppData\\Roaming\\mzdisk).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_FS_UTF8_H
#define MZDISK_FS_UTF8_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>


/**
 * @brief Otevře soubor (obdoba fopen) s cestou v UTF-8.
 *
 * @param path Cesta v UTF-8. Nesmí být NULL.
 * @param mode Režim jako u fopen (jen ASCII znaky). Nesmí být NULL.
 * @return Otevřený soubor, který zavře volající (fclose), nebo NULL při chybě
 *         (včetně neplatného UTF-8 na Windows); errno nastaví fopen, resp. EINVAL.
 */
extern FILE *mzdisk_fs_fopen ( const char *path, const char *mode );


/**
 * @brief Přejmenuje soubor a případný existující cíl nahradí.
 *
 * POSIX rename() a na Windows MoveFileExW(MOVEFILE_REPLACE_EXISTING). Zdroj
 * i cíl musí ležet na stejném svazku. Na POSIX je rename() na stejném
 * souborovém systému atomický; atomicitu náhrady cíle přes MoveFileExW
 * na Windows tento modul nezaručuje [neověřeno].
 *
 * @param from Zdrojová cesta (UTF-8).
 * @param to   Cílová cesta (UTF-8); existující soubor se nahradí.
 * @return 0 při úspěchu, -1 při chybě (zdroj zůstane, cíl se nemění).
 * @note errno: na POSIX ho při chybě nastaví rename(). Na Windows ho nastaví
 *       jen převod UTF-8 (EINVAL, případně ENOMEM); při selhání MoveFileExW
 *       se errno nenastavuje (chybu nese GetLastError), takže může být
 *       nenastavené nebo zastaralé.
 */
extern int mzdisk_fs_rename_replace ( const char *from, const char *to );


/**
 * @brief Smaže soubor (obdoba remove).
 *
 * @param path Cesta k souboru (UTF-8).
 * @return 0 při úspěchu, -1 při chybě (včetně neexistujícího souboru).
 * @note errno nastaví remove(), resp. _wremove(); při NULL argumentu se errno
 *       nenastavuje (může být zastaralé), při neplatném UTF-8 na Windows
 *       záleží na převodu cesty.
 */
extern int mzdisk_fs_remove ( const char *path );


/**
 * @brief Zjistí čas poslední změny a velikost souboru nebo adresáře.
 *
 * Nanosekundy mtime se plní na Linuxu (st_mtim) a macOS (st_mtimespec),
 * jinde (Windows) jsou 0.
 *
 * @param[in]  path       Cesta (UTF-8).
 * @param[out] mtime_sec  Sekundy mtime; smí být NULL.
 * @param[out] mtime_nsec Nanosekundy mtime; smí být NULL.
 * @param[out] size       Velikost v bajtech; smí být NULL.
 * @return true pokud cesta existuje (výstupy jsou naplněny); false jinak
 *         (výstupy se nemění).
 */
extern bool mzdisk_fs_stat ( const char *path, long long *mtime_sec, long long *mtime_nsec, long long *size );


/**
 * @brief Zjistí identitu existujícího souboru, stejnou pro všechny zápisy jeho cesty.
 *
 * Windows: sériové číslo svazku a index z `GetFileInformationByHandle()`,
 * jinde `st_dev` a `st_ino`. Pozná tak soubor i pod jménem s jinou velikostí
 * písmen včetně písmen mimo ASCII. Soubor se jen otevře bez práva čtení
 * a zápisu a hned zavře.
 *
 * @param[in]  path Cesta (UTF-8).
 * @param[out] id   Identita (svazek, soubor); při neúspěchu se nemění.
 * @return true = zjištěno; false = NULL, neplatné UTF-8, chybějící nebo
 *         nepřístupný soubor.
 * @note Platí, jen dokud soubor existuje; po smazání ji systém smí použít znovu.
 */
extern bool mzdisk_fs_file_id ( const char *path, uint64_t id[2] );


/**
 * @brief Upraví jméno souboru z diskety na jméno použitelné v počítači.
 *
 * Řídicí znaky a znaky `/ \\ : * ? " < > |` nahradí podtržítkem (dvojtečka by na
 * NTFS zapsala data do skrytého proudu jiného souboru) a odřízne mezery
 * a tečky na konci. Před jméno zařízení Windows (CON, PRN, AUX, NUL, COM1-9,
 * LPT1-9, i s příponou) přidá podtržítko, jinak by zápis do `NUL` data bez
 * chyby zahodil. Stejně na všech systémech.
 *
 * @param[in,out] name Jméno bez cesty (UTF-8); NULL = nic. Může zůstat prázdné.
 * @param[in]     size Velikost bufferu @p name; když se podtržítko nevejde,
 *                     nahradí první znak.
 */
extern void mzdisk_fs_safe_name ( char *name, size_t size );


/**
 * @brief Ověří, že cesta existuje a je běžným souborem.
 *
 * @param path Cesta (UTF-8).
 * @return true pokud jde o soubor, jinak false.
 */
extern bool mzdisk_fs_is_file ( const char *path );


/**
 * @brief Ověří, že cesta existuje a je adresářem.
 *
 * @param path Cesta (UTF-8).
 * @return true pokud jde o adresář, jinak false.
 */
extern bool mzdisk_fs_is_dir ( const char *path );


/**
 * @brief Vytvoří adresář včetně všech chybějících rodičů (obdoba mkdir -p).
 *
 * Oddělovačem je '/' i '\\'. Existující adresář není chyba. NULL ani prázdný
 * řetězec se nepřijímají: mzdisk_fs_mkdir_p("") vrací -1 bez jakékoli změny.
 *
 * @param path Cesta k adresáři (UTF-8).
 * @return 0 pokud adresář po volání existuje (existoval nebo vznikl), -1 jinak.
 * @note Při návratu -1 není errno spolehlivé: úspěch se posuzuje kontrolou
 *       existence adresáře, ne návratem mkdir, takže errno může pocházet
 *       z dílčího volání nebo být zastaralé (vč. případů "" a NULL).
 * @post Při selhání mohli vzniknout nadřazené adresáře (neodstraňují se).
 */
extern int mzdisk_fs_mkdir_p ( const char *path );


/**
 * @brief Zavře zapisovaný soubor a řekne, jestli se zapsalo všechno.
 *
 * Samotný úspěch fclose() nestačí: chyba dřívějšího zápisu (plný disk) zůstane jen v příznaku ferror(), když se zbytek
 * bufferu zapíše. Volat po zápisech, jejichž návratová hodnota se nekontroluje (fprintf()).
 *
 * @param f Soubor otevřený pro zápis; NULL = chyba.
 * @return 0 = všechny zápisy i zavření uspěly, -1 = některý selhal (errno nemusí odpovídat příčině).
 * @post Soubor je zavřený i při chybě, @p f už není platný.
 */
extern int mzdisk_fs_close_written ( FILE *f );


/**
 * @brief Zkopíruje soubor bajtově, cíl se nahradí přejmenováním dočasného souboru.
 *
 * Data se zapíšou do "<to>.tmp.<pid>" a teprve po úspěšném zápisu se dočasný
 * soubor přejmenuje na @p to (mzdisk_fs_rename_replace(); k atomicitě viz tam).
 *
 * @param from Zdrojový soubor (UTF-8).
 * @param to   Cílový soubor (UTF-8); existující se nahradí.
 * @return 0 při úspěchu, -1 při chybě; při chybě cíl nevznikne ani se
 *         nezmění a dočasný soubor se odstraní.
 */
extern int mzdisk_fs_copy_file ( const char *from, const char *to );


/**
 * @brief Otisk obsahu (velikost a FNV-1a 64) souboru nebo bufferu v paměti.
 *
 * Slouží k poznání změny obsahu, ne k ochraně proti úmyslné záměně.
 *
 * @par Invarianty:
 * Platí po mzdisk_fs_print_init(); otisky se porovnávají jen
 * mzdisk_fs_print_equal(). Nic nevlastní, kopíruje se přiřazením.
 */
typedef struct st_MZDISK_FS_PRINT {
    uint64_t size;  /**< Počet bajtů. */
    uint64_t hash;  /**< FNV-1a 64 všech bajtů. */
} st_MZDISK_FS_PRINT;


/**
 * @brief Nastaví otisk prázdného obsahu.
 * @param[out] p Otisk; nesmí být NULL.
 */
extern void mzdisk_fs_print_init ( st_MZDISK_FS_PRINT *p );


/**
 * @brief Přidá bajty na konec otiskovaného obsahu.
 *
 * Výsledek nezávisí na rozdělení obsahu do volání.
 *
 * @param[in,out] p Otisk po mzdisk_fs_print_init(); nesmí být NULL.
 * @param data Bajty; NULL jen při @p size 0.
 * @param size Počet bajtů.
 */
extern void mzdisk_fs_print_add ( st_MZDISK_FS_PRINT *p, const void *data, size_t size );


/**
 * @brief Spočítá otisk celého souboru (soubor jednou přečte po blocích).
 *
 * @param[in]  path Cesta (UTF-8); NULL = false.
 * @param[out] p    Otisk; nesmí být NULL.
 * @return true = otisk platí; false = soubor nejde otevřít nebo přečíst
 *         (@p p se nezmění).
 */
extern bool mzdisk_fs_print_file ( const char *path, st_MZDISK_FS_PRINT *p );


/**
 * @brief Porovná dva otisky.
 * @param a První otisk; nesmí být NULL.
 * @param b Druhý otisk; nesmí být NULL.
 * @return true = stejná velikost i hash.
 */
extern bool mzdisk_fs_print_equal ( const st_MZDISK_FS_PRINT *a, const st_MZDISK_FS_PRINT *b );


/**
 * @brief Spojí adresář a jméno do cesty.
 *
 * Prázdný @p dir dá jen @p name; @p dir končící '/' nebo '\\' se spojí bez
 * oddělovače, jinak se vloží '/'.
 *
 * @param[in]  dir      Adresář (UTF-8), smí být prázdný.
 * @param[in]  name     Jméno souboru (UTF-8).
 * @param[out] out      Výstupní buffer.
 * @param[in]  out_size Velikost bufferu včetně koncové nuly.
 * @return 0 při úspěchu, -1 při oříznutí nebo neplatném argumentu
 *         (obsah @p out je pak prázdný řetězec, je-li out_size > 0).
 */
extern int mzdisk_fs_path_join ( const char *dir, const char *name, char *out, size_t out_size );


/**
 * @brief Textově porovná dvě cesty k souborům.
 *
 * Oddělovače '/' a '\\' jsou rovnocenné a opakované se slučují; na Windows
 * se písmena ASCII porovnávají bez ohledu na velikost. Relativní cesty,
 * odkazy ani tečkové úseky se nerozvádějí (cesty z dialogu i session jsou
 * absolutní) - [neověřeno] pro cestu zadanou jinou formou téhož souboru.
 * Soubory se neotevírají.
 *
 * @param a První cesta (UTF-8); NULL = různé.
 * @param b Druhá cesta (UTF-8); NULL = různé.
 * @return true = stejná cesta.
 */
extern bool mzdisk_fs_paths_same ( const char *a, const char *b );


/**
 * @brief Vytvoří nový prázdný dočasný soubor s jedinečným jménem a vrátí jeho cestu v UTF-8.
 *
 * Windows: adresář z GetTempPathW() (proměnné TMP, TEMP, USERPROFILE ve
 * znacích Unicode), převedený do UTF-8; soubor `<prefix>XXXXXXXX<suffix>`
 * (8 šestnáctkových číslic z čítače, PID a času) vznikne výhradně přes
 * _wopen ( O_CREAT | O_EXCL ), při kolizi jména se zkouší dál (nejvýš 100x).
 * Na rozdíl od getenv ( "TEMP" ) (kódová stránka ANSI, kterou CRT po
 * i18n_crt_utf8() vykládá jako UTF-8) tak funguje i dočasný adresář
 * s diakritikou (review opravy bugu 2026-12-15-004).
 * Jinde: adresář z TMPDIR, jinak `/tmp`, soubor přes mkstemps().
 *
 * @param prefix   Začátek jména souboru (bez oddělovačů cesty), smí být "".
 * @param suffix   Konec jména (např. ".mzf"), smí být "".
 * @param out      Výstup: cesta v UTF-8.
 * @param out_size Velikost @p out včetně koncové nuly.
 * @return 0 = soubor vznikl (prázdný, zavřený), -1 = chyba (errno; ERANGE
 *         = cesta se nevešla do @p out); @p out je pak prázdný řetězec,
 *         je-li out_size > 0.
 * @post Při úspěchu soubor existuje a vlastní ho volající. Smazat ho
 *       spolehlivě jde mzdisk_fs_remove(); úzké remove() a fopen() (jako
 *       v dragdrop.c a panelech) cestu s diakritikou najdou jen při kódové
 *       stránce CRT UTF-8 (v GUI po i18n_crt_utf8(); v testech s locale "C"
 *       ani na Windows starších než 10 1803 ne).
 */
extern int mzdisk_fs_make_temp ( const char *prefix, const char *suffix, char *out, size_t out_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_FS_UTF8_H */
