# Recording an oracle log

The "oracle" is one extra file, `d3d9.dll`, that you put next to the Windows game for a while.
While it is there, the game writes a log of everything its scripts ask the engine to do. The
port is then checked against that log. Nothing is installed; deleting the file puts the game
back exactly as it was. The steps show chapter 1. The file works with the other
four chapters' programs as well (`Tales of Monkey Island 2` to `5`, `MonkeyIsland102.exe` to `105.exe`).

You need:
- the GOG release of the game, installed on a Windows PC. In this text its install folder is
  `<game folder>`; chapter 1 lives in `<game folder>\Tales of Monkey Island 1` (the folder that
  contains `MonkeyIsland101.exe` and a folder `Pack`).
- the proxy DLL, built from `tests/oracle/d3d9_proxy/` (see below).

**For an unattended run** the game can be started in the background with
`tools\run_oracle.cmd`: the game window stays off the screen, never takes the keyboard or
mouse, starts a new game, plays the opening for about five minutes and quits; the DLL is removed
again afterwards. The steps below are for a run where you play yourself.

## 0. Build the DLL

The game is a 32-bit program, so the DLL must be 32-bit. It is built with the mingw32 gcc of
MSYS2 (no other dependencies):

    sh tests/oracle/d3d9_proxy/build.sh tmp/oracle

The optional argument is the output folder; the result is `tmp/oracle/d3d9.dll`.

## 1. Put the file in place

Copy `tmp/oracle/d3d9.dll` into `<game folder>\Tales of Monkey Island 1`, so that it sits next
to `MonkeyIsland101.exe`.

## 2. Play

1. Double-click `MonkeyIsland101.exe` in that folder. (If nothing happens, start the game the
   usual way - GOG Galaxy or `<game folder>\Launcher.exe` - and choose chapter 1.)
2. Start a **new game** and play the opening for a few minutes (or as far as the check needs).
   Play normally; the game may be a little slower than usual.
3. Quit the game from its own menu (Esc -> Quit), not with Alt + F4 or the Task Manager, so
   the log is written to the end.

## 3. Find the log

In the chapter folder there is now a file named like `tomi_oracle_20261209_153012.log`
(date and time of the start). Each run has its own file. Move it to `tmp/oracle/` and
summarise it with `python -I tools/oracle_log.py <log>`.

## 4. Take the file away again

Delete `d3d9.dll` from `<game folder>\Tales of Monkey Island 1`. Only that file: do not delete
`MonkeyIsland101.exe`, `fmodex.dll` or anything else. The game is now exactly as before. The
`tomi_oracle_*.log` files can be deleted too once they are copied.

## If something goes wrong

- The game does not start, or crashes, while `d3d9.dll` is there: delete `d3d9.dll`. If a
  `tomi_oracle_*.log` file appeared, read it to see why.
- The log only has a few lines starting with `#` and says "not the expected
  MonkeyIsland101.exe": the game was updated or is a different version. Nothing was changed in
  the game; the DLL only supports the build it was written for.

## What the DLL does (for the record)

It forwards the game's Direct3D start-up to Windows' own `d3d9.dll`; it changes nothing on
disk. In memory it wraps the ~880 script functions so each call is written to the log (name,
arguments, results, which script line called it, frame number), and it fixes the clock the
scripts see (`os.time()`) to 2010-01-01 12:00 UTC so the random numbers are the same each run.
Source: `tests/oracle/d3d9_proxy/`; details in docs/verification.md.
