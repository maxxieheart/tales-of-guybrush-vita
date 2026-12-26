# Tales of Monkey Island (Vita): install build\vita\TOMI.vpk into the Vita3K emulator ($env:VITA3K_DIR, default C:\vita3k), run it
# for a while, take screenshots, then collect the app's log lines.
# Usage (PowerShell; it moves to the project folder itself):
#   & tools\vita\run_vita3k.ps1 [-Seconds 90] [-Shots 20,45,80] [-ShotDir tmp\vita3k] [-Autorun "300:Game_New()"]
#   -Autorun: lines "frame:lua code" (separated by ;;) written to ux0:data/tomi/autorun.txt for this run
#   (the app runs them at those frames), removed afterwards.
# Data: Vita3K's ux0\data\tomi is made a junction (a folder link, nothing copied) to the iPad data
# disc\ios-ch1\Pack the first time. The app's lines: build\vita\vita3k_log.txt (from vita3k.log in the Vita3K folder).
param([int]$Seconds = 90, [int[]]$Shots = @(20, 45, 80), [string]$ShotDir = 'tmp\vita3k',
      [string]$Data = 'disc\ios-ch1\Pack', [string]$Autorun = '',
      [switch]$GpuPvrtc)   # -GpuPvrtc: the textures through the GPU's PVRTC (the real Vita's way); Vita3K draws
                           # some of them wrong (the cutscene vignette as bands), so its runs decode them on the CPU
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
Set-Location $repo
$titleId = 'TOMI00001'
$vpk = "$repo\build\vita\TOMI.vpk"
$vfs = "$env:APPDATA\Vita3K\Vita3K"
$app = "$vfs\ux0\app\$titleId"
$v3k = if ($env:VITA3K_DIR) { $env:VITA3K_DIR } else { 'C:\vita3k' }
$exe = "$v3k\Vita3K.exe"

if (Get-Process Vita3K -ErrorAction SilentlyContinue) { "Vita3K is already running (another run?) - not started"; return }
if (-not (Test-Path $vpk)) { "no $vpk - build it first (cmake --build build/vita)"; return }

# the data: a junction ux0\data\tomi -> the game's .ttarch folder
$link = "$vfs\ux0\data\tomi"
if (-not (Test-Path $link)) {
  cmd /c mklink /J "$link" "$repo\$Data" | Out-Null
  "data: $link -> $repo\$Data"
}

# install: this title's own folder only
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path $app) { Remove-Item -Recurse -Force $app }
[System.IO.Compression.ZipFile]::ExtractToDirectory($vpk, $app)
"installed $titleId"

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Collections.Generic; using System.Runtime.InteropServices;
public class TV3K {
 public delegate bool EnumProc(IntPtr h, IntPtr l);
 [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 public struct RECT { public int L, T, R, B; }
 public static List<IntPtr> Find(uint pid) { var res = new List<IntPtr>(); EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h, out p); if (p==pid && IsWindowVisible(h)) res.Add(h); return true; }, IntPtr.Zero); return res; }
}
"@
[void][TV3K]::SetProcessDPIAware()
function Save-Shot($proc, $out) {
  foreach ($h in [TV3K]::Find([uint32]$proc.Id)) {
    $r = New-Object TV3K+RECT; [void][TV3K]::GetClientRect($h, [ref]$r)
    if ($r.R -lt 10) { continue }
    $bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
    $g = [System.Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc()
    [void][TV3K]::PrintWindow($h, $hdc, 3); $g.ReleaseHdc($hdc); $bmp.Save($out); "screenshot: $out"; return
  }
}

$auto = "$repo\$Data\autorun.txt"
if ($Autorun) { ($Autorun -split ';;') -join "`n" | Set-Content -Encoding ascii $auto } elseif (Test-Path $auto) { Remove-Item $auto }
$pvr = "$repo\$Data\pvrtc-off.txt"
if (-not $GpuPvrtc) { 'x' | Set-Content -Encoding ascii $pvr }
New-Item -ItemType Directory -Force $ShotDir | Out-Null
$p = Start-Process -FilePath $exe -ArgumentList @('--frontend', 'sdl', '-r', $titleId) -WorkingDirectory $v3k -PassThru
$t = 0
foreach ($s in ($Shots | Sort-Object)) {
  if ($s -ge $Seconds) { break }
  Start-Sleep ($s - $t); $t = $s
  if ($p.HasExited) { "Vita3K ended after about $t s"; break }
  Save-Shot $p "$repo\$ShotDir\shot_$s.png"
}
if (-not $p.HasExited) { Start-Sleep ([Math]::Max(0, $Seconds - $t)) }
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }

if (Test-Path $auto) { Remove-Item $auto }
if (Test-Path $pvr) { Remove-Item $pvr }
# the app's own lines (sceClibPrintf) from the emulator's log (its log.txt through the folder link stays empty in Vita3K)
$lines = Select-String -Path "$v3k\vita3k.log" -Pattern 'export_sceClibPrintf\]: (.*)' | ForEach-Object { $_.Matches[0].Groups[1].Value }
$lines | Set-Content -Encoding utf8 "$repo\build\vita\vita3k_log.txt"
"app log: build\vita\vita3k_log.txt ($($lines.Count) lines)"
$lines | Select-String -Pattern 'error|autorun|frame \d+:' | Select-Object -Last 15 | ForEach-Object { $_.Line }
