<#
WWHD setup for Windows: builds WWHD for the Switch 2 from your own copy of the game and lays out an SD card folder.

Easiest: double-click setup.bat in the top folder of WWHD and answer the questions.
Or, from PowerShell in that folder:

  .\setup.bat                                   asks for everything
  .\setup.bat -GameDir D:\WWHD\game             an extracted game (code\, content\, meta\)
  .\setup.bat -Image D:\WWHD\game.wux           a disc image (.wux or .wud): GAME.key next to it, and the Wii U
                                                common key in common.key next to it (or WIIU_COMMON_KEY)
  .\setup.bat -Wua D:\WWHD\game.wua             a Cemu archive (no keys)
  .\setup.bat -Fresh                            translate the game code again even if it is up to date

What it does (each step is skipped when it is already done):
  1. checks devkitPro (the Switch toolchain), Python 3.14 or newer, and the Python packages
  2. adds the ouncebrew package repository and installs libounce, ouncevk and libkaihen (the Switch 2 SDK)
  3. installs drako3d, libuam2rt and uam2 (Switch 2 graphics) from the WWHD build tools release
  4. checks your game (USA or EU, version 0) and translates its code to C (build\gen)
  5. builds build\switch2-dk\wwhd.nro
  6. writes build\sd\switch\wwhd\ (wwhd.nro and the game), ready to copy to the SD card

Nothing from the game is downloaded or uploaded. What this makes contains the game: it is for your own console
only. Do not share it.
#>
[CmdletBinding()]
param(
    [string]$GameDir,
    [string]$Image,
    [string]$Wua,
    [string]$DepsDir,
    [switch]$Fresh,
    [switch]$NoPause
)

# Native programs (bash, python, pacman) write progress and warnings to stderr. That must not stop the script, so
# a failing cmdlet stops it (the default below) and a program stops it only through an exit code checked here.
$ErrorActionPreference = 'Continue'
$PSDefaultParameterValues = @{ '*:ErrorAction' = 'Stop' }
Set-StrictMode -Version 1

# ---------------------------------------------------------------------------------------------------------------
# settings

# The WWHD build tools: drako3d, libuam2rt and uam2, prebuilt from ouncebrew's sources (licences inside each zip).
# No game files in them: only the Switch 2 graphics libraries and their shader compiler.
# libuam2rt and uam2 need tools/setup/patches/uam2-invariant-position.patch (in uam2's source tree: git apply), until
# uam2 has it: without it, `invariant gl_Position` has no effect on shaders compiled from SPIR-V, and surfaces drawn in
# several passes flicker (runtime/src/gfx/deko/shader_files.h).
$DepsRelease = 'https://github.com/Nazh-AU/WWHD/releases/download/build-tools-1'
$Deps = @(
    @{ Name = 'drako3d-switch2-prebuilt.zip'
       Sha256 = '202cc902a6f26fcb457bafce1670ca23d9a1cef04f16e54a214fcecc62f14239'
       Files = @('libounce\lib\libdrako3d.a', 'libounce\include\drako3d.h', 'portlibs\switch2\lib\libuam2rt.a') },
    @{ Name = 'uam2-windows.zip'
       Sha256 = '733806f5d9176c97df62a27fcd2b8d38ca2e6d24c8f726ad37faa7c580d247c6'
       Files = @('tools\bin\uam2.exe') }
)
# devkitPro's own packages the build uses (switch-dev is a group: pacman -Q cannot check it, so libnx and
# switch-tools stand for it in the check)
$DkpPackages = @('devkitA64', 'switch-dev', 'switch-cmake', 'switch-lz4', 'switch-zlib', 'deko3d', 'uam', 'cmake', 'make')
$DkpCheck = @('devkitA64', 'libnx', 'switch-tools', 'switch-cmake', 'switch-lz4', 'switch-zlib', 'deko3d', 'uam', 'cmake', 'make')
# the Switch 2 SDK, from ouncebrew's package repository (github.com/ouncebrew/pacman)
$OuncePackages = @('libounce', 'ouncevk', 'libkaihen')
$OunceServer = 'https://pkg.ouncebrew.org'
$OunceKey = 'DFEAE7FA965D1E6C0D41D4D75DB9FDBFA4A4DE29'

$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Build = Join-Path $Root 'build'
$Total = 6

# ---------------------------------------------------------------------------------------------------------------
# helpers

function Say([string]$text) { Write-Host $text }
function Step([int]$n, [string]$text) { Write-Host ''; Write-Host ("[{0}/{1}] {2}" -f $n, $Total, $text) -ForegroundColor Cyan }
function Ok([string]$text) { Write-Host ('  OK: ' + $text) -ForegroundColor Green }
function Note([string]$text) { Write-Host ('  ' + $text) }
function Warn([string]$text) { Write-Host ('  WARNING: ' + $text) -ForegroundColor Yellow }
function Stop-Setup([string]$text) { throw ('SETUP: ' + $text) }

function Ask-YesNo([string]$question) {
    $a = Read-Host ('  ' + $question + ' [Y/n]')
    return ($a -eq '' -or $a -match '^[Yy]')
}

function Clean-Path([string]$p) {
    # a path dragged into the window comes with quotes around it
    if (-not $p) { return $p }
    return $p.Trim().Trim('"').Trim("'")
}

function Msys-Path([string]$p) {
    # C:\x\y becomes /c/x/y, for devkitPro's bash
    $p = $p.Replace('\', '/')
    if ($p -match '^([A-Za-z]):/(.*)$') { return '/' + $Matches[1].ToLower() + '/' + $Matches[2] }
    return $p
}

function Invoke-Native([string]$exe, [string[]]$arguments) {
    # runs a program with its output (stderr too) on screen and in the log; returns its exit code
    & $exe @arguments 2>&1 | ForEach-Object { Write-Host ([string]$_) }
    return $LASTEXITCODE
}

function Find-DevkitPro {
    $letters = @('C') + @([char[]]([int][char]'A'..[int][char]'Z') | Where-Object { $_ -ne 'C' })
    foreach ($letter in $letters) {
        $dir = "${letter}:\devkitPro"
        if (Test-Path "$dir\msys2\usr\bin\bash.exe") { return $dir }
    }
    return $null
}

function Find-Python {
    # py.exe (the Python launcher) knows every Python installed from python.org; else python.exe on PATH
    $candidates = @()
    if (Get-Command py -ErrorAction SilentlyContinue) {
        # (py -0p lists every Python it knows with its path, and writes nothing to stderr)
        foreach ($line in @(& py -0p)) {
            if ([string]$line -match '([A-Za-z]:\\.*python\.exe)') { $candidates += $Matches[1] }
        }
    }
    foreach ($c in @(Get-Command python -All -ErrorAction SilentlyContinue)) {
        if ($c.Source -notlike '*\WindowsApps\*') { $candidates += $c.Source }  # (the Store's stand-in only opens the Store)
    }
    $candidates += @(Get-ChildItem -Path 'C:\Python3*\python.exe', "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    foreach ($exe in $candidates) {
        $v = & $exe -c "import sys; print('%d.%d' % sys.version_info[:2])" 2>$null
        if ($LASTEXITCODE -eq 0 -and $v) {
            try { if ([version](([string]$v).Trim()) -ge [version]'3.14') { return $exe } } catch { }
        }
    }
    return $null
}

function Dkp-Bash([string]$command, [switch]$Quiet) {
    # runs a command in devkitPro's MSYS2 bash, in the WWHD folder (as make_sd.py does); returns its exit code
    $env:DEVKITPRO = '/opt/devkitpro'
    $env:CHERE_INVOKING = '1'
    $env:MSYS2_PATH_TYPE = 'inherit'
    $bash = Join-Path $script:Dkp 'msys2\usr\bin\bash.exe'
    Push-Location $Root
    try {
        # stderr joined to stdout inside bash, so PowerShell gets plain lines
        if ($Quiet) { & $bash -l -c "( $command ) >/dev/null 2>&1"; return $LASTEXITCODE }
        & $bash -l -c "( $command ) 2>&1" | ForEach-Object { Write-Host ([string]$_) }
        return $LASTEXITCODE
    } finally { Pop-Location }
}

# Python runs with -E -P (no PYTHON* variables, no script folder on the import path) but not -I: -I would also leave
# out the user's own packages folder, where pip puts pycryptodome and Pillow for a Python installed for one user.
function Run-Python([string[]]$arguments, [string]$what) {
    Note ('> python ' + ($arguments -join ' '))
    Push-Location $Root
    try { $rc = Invoke-Native $script:Py $arguments } finally { Pop-Location }
    if ($rc -ne 0) { Stop-Setup "$what failed (exit code $rc; see the messages above)" }
}

function Valid-GameFolder([string]$dir) {
    return ($dir -and (Test-Path (Join-Path $dir 'code\cking.rpx')) -and (Test-Path (Join-Path $dir 'content')) -and
            (Test-Path (Join-Path $dir 'meta\meta.xml')))
}

function Copy-Game([string]$from, [string]$to) {
    foreach ($part in @('code', 'content', 'meta')) {
        # robocopy copies only what changed (a second run takes seconds); its exit codes below 8 mean success
        & robocopy (Join-Path $from $part) (Join-Path $to $part) /E /NJH /NJS /NDL /NFL /NP /R:1 /W:1 | Out-Null
        if ($LASTEXITCODE -ge 8) { Stop-Setup "copying the game's $part folder failed (robocopy code $LASTEXITCODE)" }
    }
}

# ---------------------------------------------------------------------------------------------------------------

New-Item -ItemType Directory -Force -Path $Build | Out-Null
$log = Join-Path $Build 'setup.log'
try { Start-Transcript -Path $log -Force | Out-Null } catch { }

$failed = $false
try {
    Say ''
    Say 'WWHD setup (Switch 2)'
    Say ('  folder: ' + $Root)
    if (-not (Test-Path (Join-Path $Root 'tools\switch\build.sh'))) {
        Stop-Setup 'this is not the WWHD folder (no tools\switch\build.sh). Run setup.bat from the top folder of WWHD.'
    }

    # -------------------------------------------------------------------------------------------------------
    # the question first, so the long part runs without anyone watching
    $sources = @(@($GameDir, $Image, $Wua) | Where-Object { $_ })
    if ($sources.Count -gt 1) { Stop-Setup 'give only one of -GameDir, -Image or -Wua' }
    if ($sources.Count -eq 0) {
        $here = Join-Path $Root 'game'
        if (Valid-GameFolder $here) {
            $GameDir = $here
            Say ('  game: ' + $here + ' (found in the WWHD folder)')
        } else {
            Say ''
            Say '  Where is your game? Drag one of these into this window, then press Enter:'
            Say '    - the extracted game folder (the one with code, content and meta in it)'
            Say '    - a disc image (.wux or .wud), with GAME.key and common.key next to it'
            Say '    - a Cemu archive (.wua)'
            $p = Clean-Path (Read-Host '  Game')
            if (-not $p) { Stop-Setup 'no game given' }
            if (Test-Path $p -PathType Container) { $GameDir = $p }
            elseif ($p -match '\.wua$') { $Wua = $p }
            elseif ($p -match '\.(wux|wud)$') { $Image = $p }
            else { Stop-Setup "not a game folder, .wux, .wud or .wua: $p" }
        }
    }
    if ($GameDir) { $GameDir = (Resolve-Path (Clean-Path $GameDir)).Path }
    if ($Image) { $Image = (Resolve-Path (Clean-Path $Image)).Path }
    if ($Wua) { $Wua = (Resolve-Path (Clean-Path $Wua)).Path }

    # -------------------------------------------------------------------------------------------------------
    Step 1 'devkitPro and Python'
    $script:Dkp = Find-DevkitPro
    if (-not $script:Dkp) {
        Say ''
        Say '  devkitPro is not installed. It is the free toolchain Switch homebrew is built with.'
        Say '  1. Download its installer (devkitProUpdater-X.Y.Z.exe) from'
        Say '     https://github.com/devkitPro/installer/releases/latest'
        Say '  2. Run it, keep the default folder (C:\devkitPro), and tick "Switch Development".'
        Say '  3. When it is done, run setup.bat again.'
        try { Start-Process 'https://github.com/devkitPro/installer/releases/latest' } catch { }
        Stop-Setup 'devkitPro is needed first'
    }
    Ok ('devkitPro in ' + $script:Dkp)

    $script:Py = Find-Python
    if (-not $script:Py) {
        Say '  Python 3.14 or newer is not installed.'
        if ((Get-Command winget -ErrorAction SilentlyContinue) -and (Ask-YesNo 'Install Python 3.14 now (with winget, for your user only)?')) {
            Invoke-Native 'winget' @('install', '--id', 'Python.Python.3.14', '--scope', 'user',
                                     '--accept-package-agreements', '--accept-source-agreements') | Out-Null
            $script:Py = Find-Python
        }
        if (-not $script:Py) {
            Say '  Install Python 3.14 from https://www.python.org/downloads/ (tick "Add python.exe to PATH"),'
            Say '  then run setup.bat again.'
            Stop-Setup 'Python 3.14 or newer is needed'
        }
    }
    Ok ('Python: ' + $script:Py)

    $mods = @{ 'PIL' = 'pillow' }  # the homebrew icon
    if ($Image) { $mods['Crypto'] = 'pycryptodome' }  # opening the disc image
    $missing = @()
    foreach ($m in $mods.Keys) {
        # (find_spec prints nothing either way: a failed import's traceback on stderr shows as a red PowerShell error)
        & $script:Py -E -P -c "import importlib.util, sys; sys.exit(0 if importlib.util.find_spec('$m') else 1)"
        if ($LASTEXITCODE -ne 0) { $missing += $mods[$m] }
    }
    if ($missing.Count -gt 0) {
        Note ('installing Python packages: ' + ($missing -join ', '))
        $rc = Invoke-Native $script:Py (@('-m', 'pip', 'install', '--user', '--disable-pip-version-check') + $missing)
        if ($rc -ne 0) {
            if ($missing -contains 'pycryptodome') { Stop-Setup 'pycryptodome could not be installed (it opens the disc image)' }
            Warn 'Pillow could not be installed: the game gets the default homebrew icon'
        }
    }
    Ok 'Python packages'

    # -------------------------------------------------------------------------------------------------------
    Step 2 'the Switch toolchain and the Switch 2 SDK (devkitPro packages)'
    $want = @($DkpPackages + $OuncePackages)
    if ((Dkp-Bash ('pacman -Q ' + (@($DkpCheck + $OuncePackages) -join ' ')) -Quiet) -eq 0) {
        Ok 'all installed'
    } else {
        $conf = Join-Path $script:Dkp 'msys2\etc\pacman.conf'
        if (-not (Select-String -Path $conf -Pattern '^\[ounce\]' -Quiet)) {
            Note 'adding the ouncebrew package repository (pkg.ouncebrew.org: the Switch 2 SDK)'
            $cmd = "set -e; cd /tmp; curl -fsSLO $OunceServer/ounce.gpg; pacman-key --add ounce.gpg; " +
                   "pacman-key --lsign-key $OunceKey; printf '\n[ounce]\nServer = $OunceServer\n' >> /etc/pacman.conf"
            if ((Dkp-Bash $cmd) -ne 0) { Stop-Setup 'the ouncebrew repository could not be added (see above)' }
        }
        # a full update first (-Syu), as devkitPro asks: installing new packages over old ones (-Sy alone) can leave
        # programs such as cmake without the libraries they need. Twice, since an update of MSYS2's own core stops
        # after that part.
        Note 'updating devkitPro and installing (a few hundred MB the first time)'
        Dkp-Bash 'pacman -Syu --noconfirm' | Out-Null
        if ((Dkp-Bash ('pacman -Syu --needed --noconfirm ' + ($want -join ' '))) -ne 0) {
            Stop-Setup ('pacman could not install the packages. Open MSYS2 from the devkitPro folder of the Start menu, ' +
                        'run: pacman -Syu  (again if it asks you to close the window), then run setup.bat again')
        }
        Ok 'installed'
    }
    if (-not (Test-Path (Join-Path $script:Dkp 'libounce\switch2_rules'))) { Stop-Setup 'libounce did not install (no libounce\switch2_rules)' }

    # -------------------------------------------------------------------------------------------------------
    Step 3 'Switch 2 graphics: drako3d, libuam2rt and uam2'
    foreach ($d in $Deps) {
        $have = $true
        foreach ($f in $d.Files) { if (-not (Test-Path (Join-Path $script:Dkp $f))) { $have = $false } }
        if ($have) { Ok ($d.Name + ' (already installed)'); continue }
        if ($DepsDir) {
            $zip = Join-Path (Clean-Path $DepsDir) $d.Name
        } else {
            $zip = Join-Path $Build $d.Name
            if (-not (Test-Path $zip)) {
                Note ('downloading ' + $d.Name)
                $ProgressPreference = 'SilentlyContinue'  # (its progress bar makes Invoke-WebRequest many times slower)
                [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
                try { Invoke-WebRequest -UseBasicParsing -Uri "$DepsRelease/$($d.Name)" -OutFile "$zip.part" }
                catch { Stop-Setup ('could not download ' + $d.Name + ': ' + $_.Exception.Message) }
                Move-Item -Force "$zip.part" $zip
            }
        }
        if (-not (Test-Path $zip)) { Stop-Setup ('not found: ' + $zip) }
        if ((Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower() -ne $d.Sha256) {
            if (-not $DepsDir) { Remove-Item -Force $zip -ErrorAction SilentlyContinue }
            Stop-Setup ($d.Name + ' does not match its checksum (a broken download?): run setup.bat again')
        }
        $tmp = Join-Path $Build ('deps-' + [IO.Path]::GetFileNameWithoutExtension($d.Name))
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
        Expand-Archive -Path $zip -DestinationPath $tmp
        # merged into devkitPro, where "make install" would have put them (robocopy: exit codes below 8 mean success)
        & robocopy (Join-Path $tmp 'devkitPro') $script:Dkp /E /NJH /NJS /NDL /NFL /NP /R:1 /W:1 | Out-Null
        if ($LASTEXITCODE -ge 8) { Stop-Setup ('could not copy ' + $d.Name + ' into ' + $script:Dkp + ' (robocopy code ' + $LASTEXITCODE + ')') }
        Remove-Item -Recurse -Force $tmp
        foreach ($f in $d.Files) { if (-not (Test-Path (Join-Path $script:Dkp $f))) { Stop-Setup ($d.Name + ' did not install ' + $f) } }
        Ok ($d.Name + ' installed into ' + $script:Dkp)
    }

    # -------------------------------------------------------------------------------------------------------
    Step 4 'your game, and translating its code to C'
    if ($Image -or $Wua) {
        $dst = Join-Path $Build 'sd-game'
        $part = "$dst.partial"
        if (Valid-GameFolder $dst) {
            Ok ('already extracted: ' + $dst)
        } else {
            Remove-Item -Recurse -Force $part -ErrorAction SilentlyContinue
            if ($Image) {
                $key = [IO.Path]::ChangeExtension($Image, '.key')
                if (-not (Test-Path $key)) { Stop-Setup "the disc key was not found: put it next to the image as $key" }
                Run-Python @('-E', '-P', 'tools\wudextract.py', $Image, 'extract', $part) 'extracting the disc image'
            } else {
                Run-Python @('-E', '-P', 'tools\wuaextract.py', $Wua, 'extract', $part) 'extracting the .wua'
            }
            if (-not (Valid-GameFolder $part)) { Stop-Setup 'the extracted files are incomplete (no code\cking.rpx, content or meta\meta.xml)' }
            Remove-Item -Recurse -Force $dst -ErrorAction SilentlyContinue
            Move-Item $part $dst
        }
        $GameDir = $dst
    }
    if (-not (Valid-GameFolder $GameDir)) { Stop-Setup "$GameDir is not an extracted game (code\cking.rpx, content, meta\meta.xml)" }
    Note $GameDir

    # make_sd.py's checks: version 0 of the USA or EU game, and its files against that version's list
    $check = @'
import os, sys
sys.dont_write_bytecode = True
root, game = sys.argv[1], sys.argv[2]
sys.path[:0] = [os.path.join(root, "tools", "installer"), os.path.join(root, "tools", "switch")]
import setup, game_files
try:
    build = setup.check_game_version(game)
except setup.SetupError as e:
    sys.exit("  " + str(e))
print("  OK: The Wind Waker HD (%s), version 0" % build.name)
problems = game_files.check(game, build.name)
if problems and any(problems):
    print("  WARNING: game files missing or damaged: %d" % sum(len(p) for p in problems))
    for line in game_files.report(problems):
        print("    " + line)
    print("  The game may crash where it needs them. Dump or extract the game again.")
'@
    $checkFile = Join-Path $Build 'setup_check.py'
    Set-Content -Path $checkFile -Value $check -Encoding ASCII
    if ((Invoke-Native $script:Py @('-E', '-P', $checkFile, $Root, $GameDir)) -ne 0) { Stop-Setup 'this game cannot be used (see above)' }

    # build\gen is made again when it is missing, when the translator changed since, for another game, or with
    # -Fresh. Plain recomp.py, as the WWHD builds are made: the frame-rate work needs every frame hook, so not
    # make_sd.py's players' code, which leaves some out.
    $gen = Join-Path $Build 'gen'
    $table = Join-Path $gen 'table.c'
    $stamp = Join-Path $gen 'setup-game.txt'
    $rpx = Join-Path $GameDir 'code\cking.rpx'
    $rpxHash = (Get-FileHash -Algorithm SHA256 $rpx).Hash
    $redo = $Fresh -or -not (Test-Path $table)
    if (-not $redo) {
        $made = (Get-Item $table).LastWriteTime
        $newer = @(Get-ChildItem -Recurse -File (Join-Path $Root 'tools\recomp') | Where-Object { $_.LastWriteTime -gt $made }) | Select-Object -First 1
        if ($newer) { $redo = $true; Note ('the translator changed (' + $newer.Name + '): translating again') }
        elseif ((Test-Path $stamp) -and ((Get-Content $stamp -Raw).Trim() -ne $rpxHash)) { $redo = $true; Note 'another game: translating again' }
    }
    if ($redo) {
        Note 'translating (a minute or two)'
        Remove-Item -Recurse -Force $gen -ErrorAction SilentlyContinue
        Run-Python @('-E', '-P', 'tools\recomp\recomp.py', $rpx, $gen) 'translating the game code'
        Set-Content -Path $stamp -Value $rpxHash -Encoding ASCII
        Ok 'build\gen'
    } else {
        Ok 'build\gen is up to date'
    }

    # -------------------------------------------------------------------------------------------------------
    Step 5 'building wwhd.nro (10 to 30 minutes the first time, a few minutes after that)'
    $nro = Join-Path $Build 'switch2-dk\wwhd.nro'
    $env:WWHD_PYTHON = Msys-Path $script:Py
    $env:WWHD_GAME_DIR = Msys-Path $GameDir  # what the homebrew icon is made from
    if ((Dkp-Bash 'bash tools/switch/build.sh --switch2') -ne 0) { Stop-Setup 'the build failed (see the errors above)' }
    if (-not (Test-Path $nro)) { Stop-Setup "the build made no $nro" }
    Ok $nro

    # -------------------------------------------------------------------------------------------------------
    Step 6 'the SD card folder'
    $wwhd = Join-Path $Build 'sd\switch\wwhd'
    New-Item -ItemType Directory -Force -Path $wwhd | Out-Null
    Copy-Item -Force $nro (Join-Path $wwhd 'wwhd.nro')
    Copy-Game $GameDir (Join-Path $wwhd 'game')
    Ok $wwhd

    Say ''
    Write-Host 'Done.' -ForegroundColor Green
    Say ('  Copy the contents of ' + (Join-Path $Build 'sd') + ' to the root of the SD card (by card reader or FTP),')
    Say '  so the card has switch/wwhd/wwhd.nro and switch/wwhd/game/. The game folder only needs copying once;'
    Say '  after a rebuild, wwhd.nro is enough. Saves and settings already on the card are kept.'
    Say '  On the Switch 2 (kaiHEN): hold R while starting a game to open the Homebrew Menu, then pick Wind Waker HD.'
    Say '  The first time, the console prepares the graphics as you play, so expect some stutter at first.'
    Say '  These files contain the game: they are for your own console only. Do not share them.'
} catch {
    $failed = $true
    $msg = [string]$_.Exception.Message
    Write-Host ''
    if ($msg.StartsWith('SETUP: ')) { Write-Host ('setup stopped: ' + $msg.Substring(7)) -ForegroundColor Red }
    else { Write-Host ('setup stopped: ' + $msg) -ForegroundColor Red; Write-Host $_.ScriptStackTrace }
} finally {
    try { Stop-Transcript | Out-Null } catch { }
}
if ($failed) { Write-Host ('The log is in ' + $log + ' (attach it when you report a problem).') }
if (-not $NoPause) { Read-Host 'Press Enter to close' | Out-Null }
if ($failed) { exit 1 }
