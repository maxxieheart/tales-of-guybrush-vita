# Tales of Monkey Island for PS Vita - makes the installer program: build\installer\TOMIVitaInstaller.exe (one file,
# Python inside).
#   & tools\installer\build_installer.ps1          (PowerShell, from the project folder; needs Python 3 with PyInstaller
#                                                   and Pillow: python -m pip install --user pyinstaller pillow)
# The program holds only this project's own tools (tools/installer, tools/formats/ttarch.py, with Pillow) and one open
# font (tools/installer/fonts, SIL Open Font License): no game data, no game picture. Put the game's TOMI.vpk beside it
# and it finds the game by itself.
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$out = "$repo\build\installer"
New-Item -ItemType Directory -Force $out | Out-Null
$sep = ';'
$ErrorActionPreference = 'Continue'   # (PyInstaller writes its progress to stderr; its exit code decides)
python -m PyInstaller --noconfirm --clean --onefile --windowed `
  --name TOMIVitaInstaller `
  --distpath "$out" --workpath "$out\work" --specpath "$out" `
  --paths "$repo\tools\formats" --paths "$repo\tools\installer" `
  --hidden-import ttarch --hidden-import tomi_pictures `
  --exclude-module PIL.ImageQt --exclude-module PIL.ImageTk --exclude-module matplotlib --exclude-module scipy `
  --exclude-module numpy `
  --add-data "$repo\tools\installer\fonts${sep}fonts" `
  "$repo\tools\installer\tomi_installer.py"
$code = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($code) { throw "PyInstaller failed ($code)" }
Get-Item "$out\TOMIVitaInstaller.exe" | Select-Object Name, Length, LastWriteTime
