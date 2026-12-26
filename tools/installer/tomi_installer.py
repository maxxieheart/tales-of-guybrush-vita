"""Tales of Monkey Island for PS Vita - installer: makes the folder for the Vita from the player's own PC copy of the game.

    TOMIVitaInstaller.exe                    a window: choose the game's folder (and the game), press Install
    python tools/installer/tomi_installer.py --pc <the PC game's folder> --out <folder> [--vpk <TOMI.vpk>]
           [--chapters 1,2,3,4,5] [--no-pictures] [--check]    (the same without a window; --chapters: which of those found,
                                                          all by default; --check: only read and check the game's files,
                                                          nothing made)

What it makes, in <folder>:
    TOMI.vpk                    the game (install it with VitaShell): the one chosen, or the one beside this program,
                                   with the game's own pictures put in (the bubble, the LiveArea: the published package
                                   has none)
    tomi_pc\\                    -> ux0:data/tomi_pc: chapter 1's four archives (Pack\\*.ttarch) and its
                                   MonkeyIsland101.exe (the port reads the scripts' key from it)
    tomi_pc2\\                   -> ux0:data/tomi_pc2: chapter 2's, the same (MonkeyIsland102.exe); its 0_shaders and
                                   0_t3_fx archives are not needed. With more than one on the card the game lets the player
                                   choose.
    tomi_pc3\\                   -> ux0:data/tomi_pc3: chapter 3's, the same (MonkeyIsland103.exe)
    tomi_pc4\\                   -> ux0:data/tomi_pc4: chapter 4's, the same (MonkeyIsland104.exe)
    tomi_pc5\\                   -> ux0:data/tomi_pc5: chapter 5's, the same (MonkeyIsland105.exe)
    READ ME - how to copy.txt

The game's folder is the "Tales of Monkey Island" folder with the chapters' folders in it ("Tales of Monkey Island 1",
"... 2" to "... 5", each with its MonkeyIsland10<n>.exe and Pack\\); one chapter's folder or its Pack folder work too (its
neighbours are found from there). GOG's install places (GOG Galaxy's list in the registry, the usual folders) and the
Steam libraries are searched by themselves. The files are checked against the GOG release the port was made with
(their SHA-256s below); another release (Steam, the old Telltale one) is let through with a warning. The chapters the
port plays are 1 to 5. Nothing leaves the PC; the folder holds the player's own game data: not to be shared.

Made into one program with PyInstaller (tools/installer/build_installer.ps1). One open font (fonts/, SIL Open Font
License); the window is drawn with Python's own Tk: no pictures, nothing from the game. The package's pictures are made
from the player's own files by tools/installer/tomi_pictures.py.
"""
import contextlib
import hashlib
import io
import os
import re
import shutil
import sys
import threading
import time
import traceback
import zipfile

if getattr(sys, "frozen", False):                       # (inside the PyInstaller program: its files are unpacked here)
    BASE = sys._MEIPASS
    sys.path.insert(0, os.path.join(BASE, "formats"))
    sys.path.insert(0, BASE)
    FONTS = os.path.join(BASE, "fonts")
    HERE_EXE = os.path.dirname(os.path.abspath(sys.executable))
else:
    HERE = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, os.path.join(os.path.dirname(HERE), "formats"))
    sys.path.insert(0, HERE)
    FONTS = os.path.join(HERE, "fonts")
    HERE_EXE = os.path.join(os.path.dirname(os.path.dirname(HERE)), "build", "vita")   # (from the project: its build)

VERSION = "1.2"
TITLE = "Tales of Monkey Island"
TITLE_ID = b"TOMI00001"
# The chapters the port plays, as the GOG release has them (RECON.md): for each its title, the Vita folder and its five
# files -> (size, SHA-256). The exe is copied last: the game takes a chapter for present once its exe is there.
CHAPTERS = {
    1: ("Launch of the Screaming Narwhal", "tomi_pc", {
        "MonkeyIsland101.exe": (6003200, "c7bd3b40fd67aabde0130e8e73fe8ef227a6e41a7519a216c517cb6c0161ce03"),
        "1_MonkeyIsland101_pc_data.ttarch": (125174824, "f04b7719928b0d265be0ee13cfd4837792b804fd1138f79473476377df56ed5b"),
        "2_MonkeyIsland101_pc_voice.ttarch": (31613220, "83cec77d68fd224783bac0b23093ecb808211c3b5dcd5570e54a9fb146425d9f"),
        "3_MonkeyIsland101_pc_ms.ttarch": (39793526, "13553abfd27c12a760cb3b6734fca6bd30dc6edaadf4e40fd7e4a3f5155f0770"),
        "4_MonkeyIsland101_pc_tx.ttarch": (73071741, "a0bad1f08fee612e40729dd353bc0d95744633159570f972ae9786dc8e8f2d12"),
    }),
    2: ("The Siege of Spinner Cay", "tomi_pc2", {
        "MonkeyIsland102.exe": (6320128, "35939e882bcdbc7f2061faa56bb4c8c62d86e79db8cc8378405439c9643ee7ae"),
        "1_MonkeyIsland102_pc_data.ttarch": (58177975, "9563fe04de42455efe7d126891d2e21acb45359b96dd2ed066d5748886aebcef"),
        "2_MonkeyIsland102_pc_voice.ttarch": (49376822, "22b5e10b68013c3bf122340cd8a7f5d9de0780162aa7e60e7251f822f25908aa"),
        "3_MonkeyIsland102_pc_ms.ttarch": (22365040, "b2ab9344a978e441880240a2e893e96944f207ff345c325caf7a71e6d9a251f4"),
        "4_MonkeyIsland102_pc_tx.ttarch": (60978985, "687f6e0c33c7e3e8eb5d8549ca39bcf574f9b73a904f158c0a0f6748bc7f9094"),
    }),
    3: ("Lair of the Leviathan", "tomi_pc3", {
        "MonkeyIsland103.exe": (6009344, "e96bf6cf81ad148ce674247aa6778af9bdb9d744263f58f5d82e3c7a07ad694e"),
        "1_MonkeyIsland103_pc_data.ttarch": (55064332, "ae5ea376b0a863eafc91b821c3dc3cf37554df5bbd6de604dd569c0cee07358e"),
        "2_MonkeyIsland103_pc_voice.ttarch": (52825016, "07487e47c539d36d1b4b6a49ec4495aeabcd9f405680cdfd2a9a5cf8f8c3296a"),
        "3_MonkeyIsland103_pc_ms.ttarch": (34217939, "ecc8393e21313b13ae39280bfdeb627016911b1dea3b7cb9c9aaace1441d2f5a"),
        "4_MonkeyIsland103_pc_tx.ttarch": (61125051, "18a931c8cd621da5b401ec9e416f2e8f62315776d0b8a975fbe04fdbbca6e1b7"),
    }),
    4: ("The Trial and Execution of Guybrush Threepwood", "tomi_pc4", {
        "MonkeyIsland104.exe": (6009344, "33bd393273e93dd882113c2b85e949299cf7010274feebe720ec666325f126d7"),
        "1_MonkeyIsland104_pc_data.ttarch": (70068427, "7781e00a44de1916a69d3308fc729fc5238ac1f9266f0338328d1b1688c88b26"),
        "2_MonkeyIsland104_pc_voice.ttarch": (65098946, "8aa4c245997a0428f4ed25c2c2e86ee3d2eec08a93c23efbcd4b009f4941c18d"),
        "3_MonkeyIsland104_pc_ms.ttarch": (30679604, "ed3b2e92ce4f18d0617f08be7aeb36885920d1a7115f94fe6c8f85d660218520"),
        "4_MonkeyIsland104_pc_tx.ttarch": (70835108, "aa22bdb96a2f9708f159537d10aa5962bc6fa9f779ce745c238c529d8dc1f03a"),
    }),
    5: ("Rise of the Pirate God", "tomi_pc5", {
        "MonkeyIsland105.exe": (6009344, "43ce5d0316735ecd4f355512c6814b87f9a0a1a3b18cc292dc6fa2202ddfc2dc"),
        "1_MonkeyIsland105_pc_data.ttarch": (41261041, "a25c47e87dc4318ab2a9b916d84be2d993f264c6bf911847fc6be5303e674dcc"),
        "2_MonkeyIsland105_pc_voice.ttarch": (57077480, "476ae59eb63a33d1113d3e6f83c4087384132b75c2aeed62a9a22b5f758adea6"),
        "3_MonkeyIsland105_pc_ms.ttarch": (29164593, "d9e4a4f9e608c7a0f34506fb4fdfa9d55ab894448d071ccd0084426356560b04"),
        "4_MonkeyIsland105_pc_tx.ttarch": (67882100, "8a06145ce089d6c96851e0ce50ab0fceccf42c7fd9da8369680718fd77706b28"),
    }),
}


def exe_name(n):
    return "MonkeyIsland10%d.exe" % n


def archives(n):
    return sorted(f for f in CHAPTERS[n][2] if f.endswith(".ttarch"))


def chapter_label(n):
    return "Chapter %d: %s" % (n, CHAPTERS[n][0])


class Stop(Exception):
    """a problem the player can fix: shown as it is, without a trace"""


# ---- the PC game

def is_chapter(folder, n):
    return os.path.isfile(os.path.join(folder, exe_name(n))) and os.path.isdir(os.path.join(folder, "Pack"))


def find_chapters(path):
    """{chapter: its folder} for a path the player chose: the "Tales of Monkey Island" folder with the chapters in it,
    one chapter's folder (its neighbours too) or its Pack folder"""
    found = {}
    if not path:
        return found
    path = os.path.abspath(path)
    roots = [path, os.path.dirname(path), os.path.dirname(os.path.dirname(path))]
    for n in CHAPTERS:
        for r in roots:
            for c in (r, os.path.join(r, "Tales of Monkey Island %d" % n)):
                if n not in found and is_chapter(c, n):
                    found[n] = c
    return found


def steam_libraries():
    """Steam's library folders on this PC (its libraryfolders.vdf), the default one first"""
    roots = []
    for base in (os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), os.environ.get("ProgramFiles", r"C:\Program Files")):
        roots.append(os.path.join(base, "Steam"))
    libs = []
    for r in roots:
        vdf = os.path.join(r, "steamapps", "libraryfolders.vdf")
        if os.path.isdir(os.path.join(r, "steamapps")):
            libs.append(r)
        try:
            with open(vdf, encoding="utf-8", errors="replace") as f:
                libs += [p.replace("\\\\", "\\") for p in re.findall(r'"path"\s+"([^"]+)"', f.read())]
        except OSError:
            pass
    seen, out = set(), []
    for lib in libs:
        k = os.path.normcase(os.path.abspath(lib))
        if k not in seen:
            seen.add(k)
            out.append(lib)
    return out


def gog_places():
    """where GOG installed it: GOG Galaxy's / the offline installers' list in the registry (GOG.com\\Games\\<id>:
    gameName, path), then the usual folders"""
    out = []
    try:
        import winreg
        for hive, key in ((winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\GOG.com\Games"),
                          (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\GOG.com\Games"),
                          (winreg.HKEY_CURRENT_USER, r"SOFTWARE\GOG.com\Games")):
            try:
                games = winreg.OpenKey(hive, key)
            except OSError:
                continue
            i = 0
            while True:
                try:
                    sub = winreg.OpenKey(games, winreg.EnumKey(games, i))
                except OSError:
                    break
                i += 1
                try:
                    name = str(winreg.QueryValueEx(sub, "gameName")[0])
                    path = str(winreg.QueryValueEx(sub, "path")[0])
                except OSError:
                    continue
                if "monkey island" in name.lower() and "tales" in name.lower():
                    out.append(path)
    except ImportError:
        pass
    for base in (r"C:\GOG Games", os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "GOG Galaxy", "Games"),
                 os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "GOG.com"),
                 os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "GOG Galaxy", "Games")):
        out.append(os.path.join(base, "Tales of Monkey Island"))
    return out


def find_game():
    """the game's folder where GOG (the release the port knows) or Steam put it, if it is installed there"""
    places = gog_places() + [os.path.join(lib, "steamapps", "common", "Tales of Monkey Island") for lib in steam_libraries()]
    for p in places:
        if find_chapters(p):
            return p
    return None


def sha256(path, progress=None):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            b = f.read(1 << 20)
            if not b:
                break
            h.update(b)
            if progress:
                progress(len(b))
    return h.hexdigest()


def chapter_files(folder, n):
    """[(path, name)] of a chapter's five files, the archives first and the exe last"""
    return [(os.path.join(folder, "Pack", a), a) for a in archives(n)] + [(os.path.join(folder, exe_name(n)), exe_name(n))]


def check_chapter(folder, n, full=False):
    """(True | "warn" | False, message): the chapter's files there, and whether they are the release the port knows (by
    size; full: by SHA-256 as well)"""
    files = chapter_files(folder, n)
    missing = [nm for p, nm in files if not os.path.isfile(p)]
    if missing:
        return False, "%s missing" % missing[0]
    known = all(os.path.getsize(p) == CHAPTERS[n][2][nm][0] and (not full or sha256(p) == CHAPTERS[n][2][nm][1])
                for p, nm in files)
    return (True, "GOG release") if known else ("warn", "another release: may not work")


def check_game(path):
    """the badge for the game's folder: which chapters are there, and whether they are the release the port knows"""
    found = find_chapters(path)
    if not found:
        return False, "no chapter of the game here"
    states = {n: check_chapter(f, n) for n, f in found.items()}
    bad = [n for n, (ok, _) in states.items() if ok is False]
    if bad:
        return False, "chapter %d: %s" % (bad[0], states[bad[0]][1])
    names = " and ".join(", ".join(str(n) for n in sorted(found)).rsplit(", ", 1))
    plural = "s" if len(found) > 1 else ""
    if any(ok == "warn" for ok, _ in states.values()):
        return "warn", "chapter%s %s: another release" % (plural, names)
    return True, "chapter%s %s, GOG release" % (plural, names)


def find_vpk(given=None):
    """the game: the one given, else a TOMI.vpk beside this program (or, from the project, its own build)"""
    if given:
        return given
    for folder in (HERE_EXE, os.getcwd()):
        p = os.path.join(folder, "TOMI.vpk")
        if os.path.isfile(p):
            return p
    return None


def check_vpk(path):
    """True when path is this project's game app (a zip with the game's program and its title id)"""
    try:
        with zipfile.ZipFile(path) as z:
            return "eboot.bin" in z.namelist() and TITLE_ID in z.read("sce_sys/param.sfo")
    except (zipfile.BadZipFile, OSError, KeyError):
        return False


class Installer:
    def __init__(self, pc, out, vpk=None, pictures=True, chapters=None, log=None, step=None, bar=None):
        self.out = os.path.abspath(out)
        if log is None:
            con = sys.__stdout__ or sys.stderr
            if con is not None:
                log = lambda s: (con.write(s + "\n"), con.flush())   # noqa: E731
            else:
                os.makedirs(self.out, exist_ok=True)
                logf = open(os.path.join(self.out, "install-log.txt"), "a", encoding="utf-8")
                log = lambda s: (logf.write(s + "\n"), logf.flush())  # noqa: E731
        self.pc, self.vpk, self.pictures, self.chapters = pc, vpk, pictures, chapters
        self.log, self.step, self.bar = log, step or (lambda s: log("== " + s)), bar or (lambda f: None)
        self.cancelled = False
        self.problems = []
        self.personal = False
        self.made = []

    def check_cancel(self):
        if self.cancelled:
            raise Stop("Stopped.")

    def run(self, check_only=False):
        t0 = time.time()
        self.step("Looking at your game's folder")
        found = find_chapters(self.pc)
        if not found:
            raise Stop("No chapter of the game in %s: choose the \"Tales of Monkey Island\" folder (with \"Tales of Monkey "
                       "Island 1\" to \"5\" in it) or one chapter's folder." % self.pc)
        wanted = sorted(found) if not self.chapters else sorted(set(self.chapters))
        for n in wanted:
            if n not in CHAPTERS:
                raise Stop("Chapter %d is not one the port plays (1 to %d)." % (n, max(CHAPTERS)))
            if n not in found:
                raise Stop("Chapter %d is not in %s." % (n, self.pc))
        plan = []                                         # (chapter, source path, name)
        for n in wanted:
            ok, msg = check_chapter(found[n], n)
            if ok is False:
                raise Stop("Chapter %d's files are not complete: %s." % (n, msg))
            plan += [(n, p, nm) for p, nm in chapter_files(found[n], n)]
            self.log("%s: %s" % (chapter_label(n), found[n]))
        total = sum(os.path.getsize(p) for _, p, _ in plan)
        self.log("%d files, %.0f MB." % (len(plan), total / 1e6))

        self.step("Checking the game's files")
        done = [0]

        def moved(k):
            done[0] += k
            self.bar(0.3 * done[0] / total)
        for n in wanted:
            known = True
            for c, p, nm in plan:
                if c != n:
                    continue
                self.check_cancel()
                if sha256(p, moved) != CHAPTERS[n][2][nm][1]:
                    known = False
            if known:
                self.log("Chapter %d: the GOG release the port knows." % n)
            else:
                note = ("Chapter %d's files are not the GOG release the port was made with; it may not start with them "
                        "(the game's log, ux0:data/tomi_pc/log.txt, then says why)." % n)
                self.log(note)
                self.problems.append(note)
        need = total + (60 << 20) + (os.path.getsize(self.vpk) * 2 if self.vpk and os.path.isfile(self.vpk) else 0)
        os.makedirs(self.out, exist_ok=True)
        free = shutil.disk_usage(self.out).free
        self.log("Space: %.0f MB needed, %.1f GB free in %s." % (need / 1e6, free / 1e9, self.out))
        if check_only:
            return
        if free < need:
            raise Stop("Not enough free space in %s: %.0f MB needed, %.0f MB free." % (self.out, need / 1e6, free / 1e6))

        self.step("Copying the game's files")
        done[0] = 0

        def copied(k):
            done[0] += k
            self.bar(0.3 + 0.55 * done[0] / total)
        for n, p, nm in plan:                             # (per chapter its archives, then its exe)
            self.check_cancel()
            dst_dir = os.path.join(self.out, CHAPTERS[n][1])
            os.makedirs(dst_dir, exist_ok=True)
            dst = os.path.join(dst_dir, nm)
            if os.path.isfile(dst) and os.path.getsize(dst) == os.path.getsize(p):
                copied(os.path.getsize(p))
                continue
            with open(p, "rb") as fi, open(dst + ".part", "wb") as fo:
                while True:
                    b = fi.read(1 << 20)
                    if not b:
                        break
                    fo.write(b)
                    copied(len(b))
                    self.check_cancel()
            os.replace(dst + ".part", dst)
        for n in wanted:
            self.made.append(n)
            self.log("%s: %s, 5 files." % (CHAPTERS[n][1], chapter_label(n)))

        if self.vpk:
            self.step("The game: TOMI.vpk")
            if not check_vpk(self.vpk):
                raise Stop("%s is not this port's game (TOMI.vpk with the title TOMI00001)." % self.vpk)
            target = os.path.join(self.out, "TOMI.vpk")
            if os.path.abspath(self.vpk) != os.path.abspath(target):
                shutil.copyfile(self.vpk, target)
            if self.pictures:
                first = 1 if 1 in found else min(found)   # (one app: chapter 1's pictures when it is there)
                self.make_pictures(found[first], first, target)
        self.write_readme()
        self.bar(1)
        self.step("Done in %.0f seconds" % max(time.time() - t0, 1))
        for p in self.problems:
            self.log("Note: " + p)
        self.log("Your folder: %s\nOpen \"READ ME - how to copy.txt\" there for the next steps." % self.out)

    def make_pictures(self, folder, chapter, vpk):
        """TOMI.vpk (a zip) with the game's own pictures put in: the bubble, the LiveArea's background and start button
        (tools/installer/tomi_pictures.py, from the chapter's texture archive); every other entry copied as it is"""
        import tempfile
        import tomi_pictures
        self.step("The game's own pictures: the bubble and the LiveArea")
        tmp = tempfile.mkdtemp(prefix="tomi_pictures_")
        try:
            sce = os.path.join(tmp, "sce_sys")
            with contextlib.redirect_stdout(io.StringIO()):
                tomi_pictures.make_all(os.path.join(folder, "Pack"), sce, chapter)
            self.bar(0.93)
            new = {}
            for name in ("icon0.png", "livearea/contents/bg.png", "livearea/contents/startup.png",
                         "livearea/contents/template.xml"):
                with open(os.path.join(sce, *name.split("/")), "rb") as f:
                    new["sce_sys/" + name] = f.read()
            try:
                zin = zipfile.ZipFile(vpk)
            except (zipfile.BadZipFile, OSError):
                raise Stop("TOMI.vpk is not a .vpk (a zip).")
            with zin, zipfile.ZipFile(vpk + ".part", "w") as zout:
                for info in zin.infolist():
                    data = new.pop(info.filename, None)
                    zout.writestr(info, data if data is not None else zin.read(info.filename),
                                  compress_type=info.compress_type)
                for name, data in new.items():             # (those the package lacked)
                    zout.writestr(name, data, compress_type=zipfile.ZIP_DEFLATED)
            os.replace(vpk + ".part", vpk)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        self.personal = True
        self.log("TOMI.vpk: your own copy, with chapter %d's pictures on the bubble and the LiveArea." % chapter)

    def write_readme(self):
        folders = "\n".join("   %-10s  into  ux0:data   (%s)" % (CHAPTERS[n][1], chapter_label(n)) for n in self.made)
        text = """TALES OF MONKEY ISLAND - for your PS Vita
=========================================

This folder holds your own game files: keep it to yourself, don't share it.

WHAT YOU NEED ON THE VITA (once)
- A Vita (or PS TV) that runs homebrew (HENkaku / Enso), with VitaShell.
- "Enable Unsafe Homebrew" switched on in HENkaku Settings.
- The shader compiler ur0:data/libshacccg.suprx (make it from your own Vita with ShaRKF00D).
- About 300 MB free on the memory card for each chapter.

COPYING
1. On the Vita start VitaShell and press SELECT to connect it to the PC (USB cable, or FTP over Wi-Fi).
2. Copy the file  TOMI.vpk  to  ux0:   (the top of the memory card).
3. Copy the chapter folders into ux0:data:
%s
   so that you get  ux0:data/tomi_pc/MonkeyIsland101.exe  and so on. Copy each folder whole (the game takes a
   chapter for present once its .exe is there). If a folder is already there (an older version), let it be merged /
   overwritten: your saves are elsewhere.
4. Disconnect. In VitaShell highlight ux0:TOMI.vpk, press CROSS and choose Install.
5. Start the bubble "Tales of Monkey Island". The first start prepares the shaders behind a progress bar (a minute
   or two); later starts are quick. With more than one chapter on the card the game first lets you choose one.

Saved games and settings go to ux0:data/TOMI00001_pc (chapter 1) and TOMI00001_pc2 ... TOMI00001_pc5 (chapters 2
to 5): each chapter has its own. The game writes its log to ux0:data/tomi_pc/log.txt.
""" % folders
        if self.personal:
            text += """
YOUR OWN TOMI.vpk
The TOMI.vpk in this folder is your own copy of the game: the bubble and the screen after tapping it (the LiveArea)
show pictures from your game. It holds your game's pictures: keep it to yourself, like the folder.
If the bubble was already installed without them, delete the bubble (your saves stay) and install this one fresh.
"""
        if not os.path.isfile(os.path.join(self.out, "TOMI.vpk")):
            text += "\n(No TOMI.vpk was given, so the folder has none: put the game's TOMI.vpk next to it.)\n"
        with open(os.path.join(self.out, "READ ME - how to copy.txt"), "w", encoding="utf-8") as f:
            f.write(text)


# ---- the window
# A Caribbean night: an indigo sky over a moonlit sea, a palm island against the horizon, a ship's lantern-gold for
# the lines and the buttons, sea teal and coral for the rest. EB Garamond for the lettering (SIL Open Font License,
# tools/installer/fonts). All drawn on one canvas with Python's own Tk: no pictures, nothing from the game.

TEXT, DIM, HINT = "#f3ead2", "#a8b7b4", "#6f8a8c"
GOLD, GOLD_H, BRASS, BRASS_D = "#e2b450", "#f8dc8c", "#a27d3e", "#3c3220"
TEAL, TEAL_H, CORAL = "#1f8a8f", "#5fd0c8", "#ff7f5c"
GOOD, BAD = "#8fe0a8", "#ff8a70"
PANEL, PANEL_LINE, FIELD, FIELD_LINE = "#081a26", "#2a5a66", "#0c2433", "#24495a"
VOID = "#02070d"


def _mix(a, b, t):
    t = max(0.0, min(1.0, t))
    return "#%02x%02x%02x" % tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def _load_fonts():
    """EB Garamond for this program only (Windows: private to the process)."""
    try:
        import ctypes
        p = os.path.join(FONTS, "EBGaramond.ttf")
        if os.path.isfile(p):
            ctypes.windll.gdi32.AddFontResourceExW(p, 0x10, 0)      # FR_PRIVATE
    except Exception:
        pass


def window():
    import math
    import tkinter as tk
    import tkinter.font as tkfont
    from tkinter import filedialog, messagebox

    try:
        import ctypes
        ctypes.windll.shcore.SetProcessDpiAwareness(1)    # (sharp on high-DPI screens; everything is scaled by k)
    except Exception:
        pass
    _load_fonts()
    root = tk.Tk()
    root.title("%s for PS Vita - installer %s" % (TITLE, VERSION))
    W, H = 880, 722
    k = min(root.winfo_fpixels("1i") / 96.0, (root.winfo_screenheight() * 0.90) / H, (root.winfo_screenwidth() * 0.95) / W)

    def S(v):
        return int(round(v * k))
    root.geometry("%dx%d" % (S(W), S(H)))
    root.resizable(False, False)
    root.configure(bg=VOID)
    fams = set(tkfont.families(root))
    serif = "EB Garamond" if "EB Garamond" in fams else "Georgia"
    F_TITLE, F_SUB, F_HEAD, F_BTN, F_BIG = (serif, 30, "bold"), (serif, 13, "italic"), (serif, 14, "bold"), \
        (serif, 12, "bold"), (serif, 16, "bold")
    F_BODY, F_SMALL, F_LOG = (serif, 12), (serif, 11), (serif, 10)

    cv = tk.Canvas(root, width=S(W), height=S(H), highlightthickness=0, bd=0, bg=VOID)
    cv.pack()

    def rect(x0, y0, x1, y1, **kw):
        return cv.create_rectangle(S(x0), S(y0), S(x1), S(y1), **kw)

    def text(x, y, s, **kw):
        return cv.create_text(S(x), S(y), text=s, **kw)

    def poly(pts, **kw):
        return cv.create_polygon([S(v) for v in pts], **kw)

    def oval(x0, y0, x1, y1, **kw):
        return cv.create_oval(S(x0), S(y0), S(x1), S(y1), **kw)

    def rounded(x0, y0, x1, y1, r, **kw):
        x0, y0, x1, y1, r = S(x0), S(y0), S(x1), S(y1), S(r)
        pts = [x0 + r, y0, x1 - r, y0, x1, y0, x1, y0 + r, x1, y1 - r, x1, y1, x1 - r, y1, x0 + r, y1, x0, y1,
               x0, y1 - r, x0, y0 + r, x0, y0]
        return cv.create_polygon(pts, smooth=True, **kw)

    # -- the backdrop: deep water below the banner, a little lighter towards the bottom
    for y in range(0, H, 2):
        rect(0, y, W, y + 2, fill=_mix((2, 8, 14), (6, 26, 38), max(0.0, (y - 150) / (H - 150.0)) ** 1.3), width=0)
    # the banner: an indigo sky down to a teal horizon, the moon and its path, a palm island, the sea
    BAND, HZ = 150, 112
    for y in range(0, HZ, 2):
        t = y / float(HZ)
        rect(0, y, W, y + 2, width=0, fill=_mix((6, 10, 34), (24, 56, 96), t / 0.7) if t < 0.7
             else _mix((24, 56, 96), (46, 120, 134), (t - 0.7) / 0.3))
    for y in range(HZ, BAND, 2):
        rect(0, y, W, y + 2, width=0, fill=_mix((14, 70, 90), (4, 22, 36), (y - HZ) / float(BAND - HZ)))
    for i in range(60):                                    # (stars)
        x = (math.sin(i * 12.9898) * 0.5 + 0.5) * W
        y = (math.sin(i * 78.233) * 0.5 + 0.5) * HZ * 0.85
        r = 0.6 + 0.8 * (math.sin(i * 7.7) * 0.5 + 0.5)
        oval(x - r, y - r, x + r, y + r, width=0, fill=_mix((90, 110, 150), (250, 246, 220), math.sin(i * 3.3) * 0.5 + 0.5))
    mx, my = 806, 42
    for i in range(16, 0, -1):                             # (the moon's glow, fading into the sky)
        r = 15 + i * 2.0
        oval(mx - r, my - r, mx + r, my + r, width=0, fill=_mix((14, 28, 62), (104, 122, 138), (1 - i / 16.0) ** 2.0))
    oval(mx - 15, my - 15, mx + 15, my + 15, width=0, fill="#fdf2cf")
    for j in range(8):                                     # (its path on the sea)
        y = HZ + 3 + j * 4.5
        half = 5 + j * 3.2
        cv.create_line(S(mx - half), S(y), S(mx + half), S(y), fill=_mix((250, 236, 180), (30, 90, 110), j / 9.0),
                       width=max(1, S(1.5)))
    # the island and its palms, dark against the horizon
    ix = 168
    poly([ix - 120, HZ + 2, ix - 70, HZ - 10, ix - 10, HZ - 16, ix + 60, HZ - 9, ix + 130, HZ + 2], fill="#03121a",
         width=0, smooth=True)

    def palm(bx, by, h, lean):
        tx, ty = bx + lean, by - h
        cv.create_line(S(bx), S(by), S(bx + lean * 0.4), S(by - h * 0.55), S(tx), S(ty), fill="#03121a",
                       width=S(4), smooth=True, capstyle="round")
        for a, l in ((-2.6, 34), (-2.1, 40), (-1.5, 30), (-0.9, 38), (-0.4, 32), (0.2, 26), (-3.1, 24)):
            ex, ey = tx + l * math.cos(a), ty + l * math.sin(a) * 0.55 + l * 0.35
            midx, midy = tx + l * 0.5 * math.cos(a), ty + l * 0.5 * math.sin(a) * 0.55 - 6
            cv.create_line(S(tx), S(ty), S(midx), S(midy), S(ex), S(ey), fill="#03121a", width=S(3), smooth=True,
                           capstyle="round")
    palm(ix - 40, HZ - 12, 56, 14)
    palm(ix + 10, HZ - 15, 70, -18)
    palm(ix + 52, HZ - 9, 46, 10)
    for i in range(6):                                     # (little waves)
        x = 40 + i * 150 + (i % 2) * 40
        y = HZ + 14 + (i % 3) * 8
        cv.create_line(S(x), S(y), S(x + 10), S(y - 3), S(x + 20), S(y), fill="#2f7f8c", width=max(1, S(1)), smooth=True)
    cv.create_line(S(0), S(BAND), S(W), S(BAND), fill=GOLD, width=max(1, S(1)))

    # -- the frame: a gold line and a brass one, compass stars on the corners
    rect(6, 6, W - 6, H - 6, outline=GOLD, width=max(1, S(1)))
    rect(10, 10, W - 10, H - 10, outline=BRASS_D, width=max(1, S(1)))

    def star(cx, cy, R, fill, points=4):
        pts = []
        for i in range(points * 2):
            a = math.pi * i / points - math.pi / 2
            rr = R if i % 2 == 0 else R * 0.36
            pts += [cx + rr * math.cos(a), cy + rr * math.sin(a)]
        poly(pts, fill=fill, width=0)

    for cx, cy in ((10, 10), (W - 10, 10), (10, H - 10), (W - 10, H - 10)):
        star(cx, cy, 9, GOLD_H)

    # -- the title
    TX = 470
    text(TX + 2, 56 + 2, TITLE, font=F_TITLE, fill="#000000")
    text(TX, 56, TITLE, font=F_TITLE, fill=GOLD_H)
    text(TX + 1, 90 + 1, "Chapters 1 to 5", font=F_SUB, fill="#000000")
    text(TX, 90, "Chapters 1 to 5", font=F_SUB, fill=TEXT)
    text(TX + 1, 128 + 1, "Makes the files for your PS Vita from your own copy of the game", font=F_SUB, fill="#000000")
    text(TX, 128, "Makes the files for your PS Vita from your own copy of the game", font=F_SUB, fill=TEAL_H)

    def panel(x0, y0, x1, y1, title):
        rect(x0 + 3, y0 + 3, x1 + 3, y1 + 3, fill="#010407", width=0)
        rect(x0, y0, x1, y1, fill=PANEL, outline=PANEL_LINE, width=max(1, S(1)))
        for cx, cy in ((x0, y0), (x1, y0), (x0, y1), (x1, y1)):
            poly([cx, cy - 4, cx + 4, cy, cx, cy + 4, cx - 4, cy], fill=GOLD, width=0)
        if title:
            t = text(x0 + 20, y0 + 16, title, font=F_HEAD, fill=GOLD, anchor="w")
            bx = cv.bbox(t)
            cv.create_line(bx[2] + S(10), S(y0 + 16), S(x1 - 20), S(y0 + 16), fill="#1d4250", width=max(1, S(1)))

    class Button:
        def __init__(self, x0, y0, x1, y1, label, command, primary=False, font=None):
            self.command, self.enabled, self.primary, self.hover = command, True, primary, False
            self.shape = rounded(x0, y0, x1, y1, 5, width=max(1, S(1)))
            self.label = text((x0 + x1) / 2, (y0 + y1) / 2, label, font=font or F_BTN)
            for item in (self.shape, self.label):
                cv.tag_bind(item, "<Enter>", lambda e: self.set_hover(True))
                cv.tag_bind(item, "<Leave>", lambda e: self.set_hover(False))
                cv.tag_bind(item, "<Button-1>", lambda e: self.enabled and self.command())
            self.paint()

        def set_hover(self, h):
            self.hover = h
            cv.configure(cursor="hand2" if h and self.enabled else "")
            self.paint()

        def set_enabled(self, on):
            self.enabled = on
            self.paint()

        def paint(self):
            if self.primary:
                fill = ("#f0c45e" if self.hover else "#d9a740") if self.enabled else "#1f2a2e"
                line, fg = (GOLD_H if self.enabled else "#33464c"), ("#1b1004" if self.enabled else "#5c7176")
            else:
                fill = ("#16404d" if self.hover else "#0f2f3b") if self.enabled else "#0a1c24"
                line, fg = (TEAL if self.enabled else "#1d3a44"), (TEXT if self.enabled else "#4f6a70")
            cv.itemconfigure(self.shape, fill=fill, outline=line)
            cv.itemconfigure(self.label, fill=fg)

    # -- the game's folder, the game and the folder to make
    pc = tk.StringVar(value=find_game() or "")
    vpk = tk.StringVar(value=find_vpk() or "")
    out = tk.StringVar(value=os.path.join(os.path.expanduser("~"), "Desktop", "Tales of Monkey Island for Vita"))
    game = tk.BooleanVar(value=bool(vpk.get()))
    pics = tk.BooleanVar(value=True)
    ch_on = {n: tk.BooleanVar(value=False) for n in CHAPTERS}
    panel(40, 168, 840, 342, "Your game")
    field_font = tkfont.Font(root, font=F_SMALL)
    fields = {}

    def field_row(y, label, hint, var, choose):
        text(60, y, label, font=F_BODY, fill=TEXT, anchor="w")
        box = rect(250, y - 15, 700, y + 15, fill=FIELD, outline=FIELD_LINE, width=max(1, S(1)))
        shown = text(262, y, "", font=F_SMALL, anchor="w")
        dot = cv.create_oval(0, 0, 0, 0, width=0, state="hidden")
        badge = text(688, y, "", font=F_SMALL, anchor="e")
        fields[str(var)] = (shown, hint, dot, badge, y)
        for item in (box, shown):
            cv.tag_bind(item, "<Button-1>", lambda e: choose())
            cv.tag_bind(item, "<Enter>", lambda e: cv.configure(cursor="hand2"))
            cv.tag_bind(item, "<Leave>", lambda e: cv.configure(cursor=""))
        Button(712, y - 15, 820, y + 15, "Browse", choose, font=(serif, 11, "bold"))
        var.trace_add("write", lambda *a: show_field(var))
        show_field(var)

    def show_field(var):
        shown, hint, dot, badge, y = fields[str(var)]
        room = S(700 - 262 - 14) - (cv.bbox(badge)[2] - cv.bbox(badge)[0] + S(20) if cv.itemcget(badge, "text") else 0)
        s = var.get()
        if not s:
            cv.itemconfigure(shown, text=hint, fill=HINT, font=(serif, 11, "italic"))
            return
        s = os.path.normpath(s)
        while field_font.measure(s) > room and len(s) > 8:
            s = "…" + s[2:]
        cv.itemconfigure(shown, text=s, fill=TEXT, font=F_SMALL)

    def set_badge(var, ok, msg):
        shown, hint, dot, badge, y = fields[str(var)]
        if ok is None:
            cv.itemconfigure(badge, text="")
            cv.itemconfigure(dot, state="hidden")
        else:
            col = {True: GOOD, False: BAD, "wait": DIM, "warn": CORAL}[ok]
            cv.itemconfigure(badge, text=msg, fill=col)
            bx = cv.bbox(badge)
            cv.coords(dot, bx[0] - S(12), S(y - 4), bx[0] - S(4), S(y + 4))
            cv.itemconfigure(dot, fill=col, state="normal")
        show_field(var)

    def in_background(var, path, check):
        set_badge(var, "wait", "checking…")

        def work():
            try:
                res = check(path)
            except Exception:
                res = (False, "cannot be read")
            if var.get() == path:
                root.after(0, lambda: set_badge(var, *res))
        threading.Thread(target=work, daemon=True).start()

    def vpk_check(q):
        return (True, "the game") if check_vpk(q) else (False, "not this game")

    def game_check(q):
        res = check_game(q)
        found = find_chapters(q)
        root.after(0, lambda: [ch_on[n].set(n in found) for n in CHAPTERS])
        return res

    def pick_pc():
        p = filedialog.askdirectory(title="Your game's folder (\"Tales of Monkey Island\", with the chapters' folders in it)")
        if p:
            pc.set(p)
            in_background(pc, p, game_check)

    def pick_vpk():
        p = filedialog.askopenfilename(title="The game: TOMI.vpk", filetypes=[("Vita packages", "*.vpk"),
                                                                             ("All files", "*.*")])
        if p:
            vpk.set(p)
            game.set(True)
            in_background(vpk, p, vpk_check)

    def pick_dir(var, title):
        p = filedialog.askdirectory(title=title)
        if p:
            var.set(p)

    field_row(212, "The PC game", "the \"Tales of Monkey Island\" folder - needed", pc, pick_pc)
    field_row(256, "The Vita game", "TOMI.vpk - put it beside this program, or choose it", vpk, pick_vpk)
    field_row(300, "Folder to make", "", out, lambda: pick_dir(out, "Where to make the folder for the Vita"))
    if pc.get():
        in_background(pc, pc.get(), game_check)
    if vpk.get():
        in_background(vpk, vpk.get(), vpk_check)

    # -- what to make
    panel(40, 356, 840, 518, "What to make")

    def check_row(y, var, label, note):
        box = rect(62, y - 8, 78, y + 8, fill=FIELD, outline=TEAL, width=max(1, S(1)))
        mark = cv.create_line(S(65), S(y), S(69), S(y + 4), S(76), S(y - 5), fill=GOLD_H, width=S(2.2),
                              capstyle="round", joinstyle="round")
        t1 = text(90, y, label, font=F_BODY, fill=TEXT, anchor="w")
        t2 = text(cv.bbox(t1)[2] / k + 10, y + 1, note, font=(serif, 11, "italic"), fill=DIM, anchor="w")

        def paint(*a):
            cv.itemconfigure(mark, state="normal" if var.get() else "hidden")
            cv.itemconfigure(t1, fill=TEXT if var.get() else DIM)
        for item in (box, mark, t1, t2):
            cv.tag_bind(item, "<Button-1>", lambda e: running.get("inst") is None and var.set(not var.get()))
            cv.tag_bind(item, "<Enter>", lambda e: cv.configure(cursor="hand2"))
            cv.tag_bind(item, "<Leave>", lambda e: cv.configure(cursor=""))
        var.trace_add("write", paint)
        paint()

    for i, n in enumerate(CHAPTERS):
        size = sum(f[0] for f in CHAPTERS[n][2].values())
        check_row(395 + 18.4 * i, ch_on[n], chapter_label(n), "for ux0:data/%s, %.0f MB" % (CHAPTERS[n][1], size / 1e6))
    check_row(487, game, "The game itself", "TOMI.vpk, chosen above")
    check_row(505.4, pics, "The game's pictures", "from your game on the bubble and the LiveArea")

    # -- progress and the log
    status = text(42, 538, "Choose your game's folder and a folder to make, then press Install.", font=F_BODY,
                  fill=TEXT, anchor="w")
    percent = text(838, 538, "", font=(serif, 11, "bold"), fill=GOLD, anchor="e")
    rect(40, 552, 840, 562, fill=FIELD, outline=FIELD_LINE, width=max(1, S(1)))
    fill_bar = rect(41, 553, 41, 561, fill=TEAL, width=0)
    shine = rect(41, 553, 41, 556, fill=TEAL_H, width=0)
    panel(40, 576, 840, 654, None)
    logbox = tk.Text(root, wrap="word", state="disabled", bg=PANEL, fg=DIM, font=F_LOG, relief="flat", bd=0,
                     highlightthickness=0, insertbackground=TEXT, selectbackground=BRASS_D, padx=S(4), pady=S(2))
    cv.create_window(S(52), S(584), anchor="nw", window=logbox, width=S(776), height=S(62))
    logbox.tag_configure("step", foreground=GOLD, font=(serif, 10, "bold"))
    logbox.tag_configure("bad", foreground=BAD)

    text(42, 688, "Your game files stay on this PC: the folder is yours, not to be shared.", font=(serif, 10, "italic"),
         fill=HINT, anchor="w")
    running = {"inst": None}

    def ui(fn):
        root.after(0, fn)

    def log(s, tag=None):
        def add():
            logbox.configure(state="normal")
            logbox.insert("end", s + "\n", tag or ())
            logbox.see("end")
            logbox.configure(state="disabled")
        ui(add)

    def step(s):
        log(s, "step")
        ui(lambda: cv.itemconfigure(status, text=s + "…", fill=TEXT))

    def setbar(f):
        f = max(0.0, min(1.0, f))

        def paint():
            x1 = S(41 + 798 * f)
            cv.coords(fill_bar, S(41), S(553), x1, S(561))
            cv.coords(shine, S(41), S(553), x1, S(556))
            cv.itemconfigure(fill_bar, fill=_mix((31, 138, 143), (226, 180, 80), f))
            cv.itemconfigure(percent, text="%d%%" % round(f * 100) if f > 0 else "")
        ui(paint)

    def finish(ok, msg):
        running["inst"] = None
        go.set_enabled(True)
        stop.set_enabled(False)
        cv.itemconfigure(status, text=msg, fill=GOOD if ok else BAD)
        (messagebox.showinfo if ok else messagebox.showerror)(TITLE, msg)

    def start():
        found = find_chapters(pc.get())
        if not found:
            messagebox.showerror(TITLE, "Choose your PC game's folder first (\"Tales of Monkey Island\").")
            return
        chosen = [n for n in CHAPTERS if ch_on[n].get() and n in found]
        if not chosen:
            messagebox.showerror(TITLE, "Tick at least one chapter (only those found in your game's folder can be made).")
            return
        if game.get() and (not vpk.get() or not os.path.isfile(vpk.get())):
            messagebox.showerror(TITLE, "Choose the game's TOMI.vpk first (or untick \"The game itself\").")
            return
        os.makedirs(out.get(), exist_ok=True)
        inst = Installer(pc.get(), out.get(), vpk=vpk.get() if game.get() else None, pictures=pics.get(),
                         chapters=chosen, log=log, step=step, bar=setbar)
        running["inst"] = inst
        go.set_enabled(False)
        stop.set_enabled(True)
        setbar(0)

        def work():
            try:
                inst.run()
                ui(lambda: finish(True, "Done. Your folder is ready: " + inst.out))
            except Stop as e:
                msg = str(e)
                ui(lambda: finish(False, msg))
            except Exception:
                log(traceback.format_exc(), "bad")
                ui(lambda: finish(False, "Something went wrong; the details are in the box above."))
        threading.Thread(target=work, daemon=True).start()

    def cancel():
        if running.get("inst"):
            running["inst"].cancelled = True
            cv.itemconfigure(status, text="Stopping…", fill=DIM)

    stop = Button(592, 670, 700, 706, "Stop", cancel)
    go = Button(712, 668, 840, 708, "Install", start, primary=True, font=F_BIG)
    stop.set_enabled(False)
    if os.environ.get("TOMI_INSTALLER_SHOT"):     # (a picture of the window for checking its look, then close)
        def shot():
            try:
                from PIL import ImageGrab
                root.attributes("-topmost", True)
                root.lift()
                if os.environ.get("TOMI_INSTALLER_DEMO"):
                    log("Looking at your game's folder", "step")
                    log("Chapter 1: the GOG release the port knows.")
                    log("Chapter 2: the GOG release the port knows.")
                    log("Copying the game's files", "step")
                    setbar(0.42)
                    cv.itemconfigure(status, text="Copying the game's files…")
                root.update()
                time.sleep(1.5)
                root.update()
                x, y = cv.winfo_rootx(), cv.winfo_rooty()
                ImageGrab.grab((x, y, x + cv.winfo_width(), y + cv.winfo_height())).save(os.environ["TOMI_INSTALLER_SHOT"])
            finally:
                root.destroy()
        root.after(1500, shot)
    root.mainloop()


def main():
    args = sys.argv[1:]
    if not args:
        window()
        return

    def val(flag):
        return args[args.index(flag) + 1] if flag in args else None
    if not val("--pc") or not val("--out"):
        print(__doc__)
        sys.exit(2)
    chapters = [int(x) for x in val("--chapters").split(",")] if val("--chapters") else None
    inst = Installer(val("--pc"), val("--out"), vpk=find_vpk(val("--vpk")), pictures="--no-pictures" not in args,
                     chapters=chapters)
    try:
        inst.run(check_only="--check" in args)
    except Stop as e:
        inst.log("STOPPED: %s" % e)
        sys.exit(1)
    except Exception:
        inst.log(traceback.format_exc())
        sys.exit(1)


if __name__ == "__main__":
    main()
