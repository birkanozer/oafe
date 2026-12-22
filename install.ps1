# OAC installer for Windows (PowerShell 5.1+ and pwsh). docs/installer.md
#
# From the repo folder:   powershell -ExecutionPolicy Bypass -File install.ps1 [options]
# Without the repo:       irm https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.ps1 | iex
#   (downloads the repo into a folder you pick, default ~\openastrocam, or C:\oac when the profile path is not ASCII, then
#   runs this script from there)
#
# This script only finds or installs Python 3.10+ (winget, after asking) and makes the repo's .venv; everything else
# (PlatformIO, config questions, build, flash) is tools/installer.py. Options go to it: --check, --dry-run,
# --target motus|iris|both, --defaults, --config FILE, --build-only, --flash, --release, --port COMx.
# Pure ASCII on purpose: Windows PowerShell 5.1 misreads UTF-8 files without a BOM.

# $ErrorActionPreference is set inside the two entry functions only: under 'irm | iex' a top-level one would stay in
# the user's session.
$OacArgs = @($args)
$OacSlug = 'birkanozer/openastrocam'
$OacRepoUrl = if ($env:OAC_REPO_URL) { $env:OAC_REPO_URL } else { "https://github.com/$OacSlug.git" }
$OacCheckOnly = ($OacArgs -contains '--check') -or ($OacArgs -contains '--dry-run')
$OacQuiet = ($OacArgs -contains '--defaults') -or ($OacArgs -contains '--config')

function Write-OacStep([string]$Name, [string]$Status, [string]$Hint) {
    Write-Host ('  [{0,-10}] {1}' -f $Status, $Name)
    if ($Hint) { Write-Host "               -> $Hint" }
}

function Read-OacYes([string]$Question, [bool]$Default) {
    if ($OacQuiet) { return $false }  # unattended runs never install anything outside the repo
    $d = 'y/N'
    if ($Default) { $d = 'Y/n' }
    $r = Read-Host "  $Question [$d]"
    if ([string]::IsNullOrWhiteSpace($r)) { return $Default }
    return $r.Trim().ToLower().StartsWith('y')
}

function Test-OacPython([string[]]$Cmd) {
    # True when the command runs Python 3.10 or newer. The Microsoft Store stub fails here without opening anything.
    try {
        $exe = $Cmd[0]
        $pre = @()
        if ($Cmd.Count -gt 1) { $pre = $Cmd[1..($Cmd.Count - 1)] }
        $out = & $exe @pre -c "import sys; print('%d.%d' % sys.version_info[:2]); sys.exit(0 if sys.version_info >= (3, 10) else 1)" 2>$null
        return ($LASTEXITCODE -eq 0) -and ($out -match '^\d+\.\d+')
    } catch {
        return $false
    }
}

function Find-OacPython {
    $cands = @()
    if (Get-Command py -ErrorAction SilentlyContinue) {
        foreach ($v in '3.13', '3.12', '3.11', '3.10') { $cands += , @('py', "-$v") }
        $cands += , @('py', '-3')
    }
    foreach ($n in 'python', 'python3') {
        $c = Get-Command $n -ErrorAction SilentlyContinue
        if ($c) { $cands += , @($c.Source) }
    }
    foreach ($dir in @("$env:LOCALAPPDATA\Programs\Python", "$env:ProgramFiles\Python*")) {
        Get-ChildItem -Path $dir -Filter 'Python3*' -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object {
                $p = Join-Path $_.FullName 'python.exe'
                if (Test-Path $p) { $cands += , @($p) }
            }
        $p = Join-Path $dir 'python.exe'
        if (Test-Path $p) { $cands += , @($p) }
    }
    foreach ($c in $cands) {
        if (Test-OacPython $c) { return , $c }
    }
    return $null
}

# Functions that run programs are called as statements (never captured), so their output and prompts reach the console;
# they report through $script:OacCode.
$script:OacCode = 0

function Install-OacPython {
    $script:OacCode = 1
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Write-OacStep 'Python 3.10+' 'FAILED' 'install Python 3.12 from https://www.python.org/downloads/windows/ (tick "Add python.exe to PATH"), then run this again'
        return
    }
    if (-not (Read-OacYes 'Python 3.10+ is missing. Install Python 3.12 for your user with winget?' $true)) {
        Write-OacStep 'Python 3.10+' 'FAILED' 'install Python 3.12 from https://www.python.org/downloads/windows/, then run this again'
        return
    }
    Write-OacStep 'Python 3.12 (winget)' 'installing'
    & winget install --exact --id Python.Python.3.12 --scope user
    $script:OacCode = 0
}

function Invoke-OacLocal([string]$Root) {
    $ErrorActionPreference = 'Stop'
    Write-Host "OAC installer: $Root"
    $venvPy = Join-Path $Root '.venv\Scripts\python.exe'
    $installer = Join-Path $Root 'tools\installer.py'
    if (Test-Path $venvPy) {
        Write-OacStep 'Python environment (.venv)' 'OK'
        & $venvPy $installer @OacArgs
        $script:OacCode = $LASTEXITCODE
        return
    }
    $py = Find-OacPython
    if (-not $py) {
        if ($OacCheckOnly) {
            Write-OacStep 'Python 3.10+' 'FAILED' 'run install.ps1 without --check/--dry-run to install it'
            $script:OacCode = 1
            return
        }
        Install-OacPython
        if ($script:OacCode -ne 0) { return }
        $py = Find-OacPython
        if (-not $py) {
            Write-OacStep 'Python 3.10+' 'FAILED' 'open a new PowerShell window (PATH changed) and run this again'
            $script:OacCode = 1
            return
        }
    }
    Write-OacStep ('Python: ' + ($py -join ' ')) 'OK'
    $exe = $py[0]
    $pre = @()
    if ($py.Count -gt 1) { $pre = $py[1..($py.Count - 1)] }
    if ($OacCheckOnly) {
        Write-OacStep 'Python environment (.venv)' 'missing' 'made on the first run without --check/--dry-run'
        & $exe @pre $installer @OacArgs
        $script:OacCode = $LASTEXITCODE
        return
    }
    Write-OacStep 'Python environment (.venv)' 'installing'
    & $exe @pre -m venv (Join-Path $Root '.venv')
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $venvPy)) {
        Write-OacStep 'Python environment (.venv)' 'FAILED' 'python -m venv failed; reinstall Python from python.org and run again'
        $script:OacCode = 1
        return
    }
    & $venvPy $installer @OacArgs
    $script:OacCode = $LASTEXITCODE
}

function Get-OacLatestTag {
    try {
        $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$OacSlug/releases/latest" -Headers @{ 'User-Agent' = 'oac-installer' }
        return $rel.tag_name
    } catch {
        return $null
    }
}

function Save-OacZip([string]$Url, [string]$Dest) {
    # Downloads a GitHub source zip and moves its one top folder to $Dest. True when it holds the installer.
    # (Its return value is used: only cmdlets without output in here.)
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('oac-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    try {
        $zip = Join-Path $tmp 'src.zip'
        Write-Host "  downloading $Url"
        Invoke-WebRequest -Uri $Url -OutFile $zip -UseBasicParsing -Headers @{ 'User-Agent' = 'oac-installer' }
        Expand-Archive -Path $zip -DestinationPath (Join-Path $tmp 'x')
        $top = Get-ChildItem (Join-Path $tmp 'x') -Directory | Select-Object -First 1
        if (-not $top -or -not (Test-Path (Join-Path $top.FullName 'firmware\iris\platformio.ini'))) { return $false }
        Move-Item -Path $top.FullName -Destination $Dest
        return $true
    } catch {
        Write-Host "  download failed: $($_.Exception.Message)"
        return $false
    } finally {
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
    }
}

function Invoke-OacBootstrap {
    $ErrorActionPreference = 'Stop'
    Write-Host 'OAC installer: getting the repository first.'
    $default = Join-Path $HOME 'openastrocam'
    # A profile path with non-ASCII letters (a user name with accents) fails the installer's ASCII-path check, and one
    # longer than 34 characters (installer.py MAX_ROOT_WINDOWS) fails its length check: default to a short ASCII folder
    # on the system drive then.
    if ($default -match '[^\x20-\x7E]' -or $default.Length -gt 34) { $default = Join-Path ($env:SystemDrive + '\') 'oac' }
    if ($env:OAC_DIR) { $default = $env:OAC_DIR }
    $dir = $default
    if (-not $OacQuiet) {
        $r = Read-Host "  Folder for OAC [$default]"
        if (-not [string]::IsNullOrWhiteSpace($r)) { $dir = $r.Trim() }
    }
    $dir = [IO.Path]::GetFullPath($dir)
    if (Test-Path (Join-Path $dir 'tools\installer.py')) {
        Write-OacStep "repository in $dir" 'OK'
        if ((Test-Path (Join-Path $dir '.git')) -and (Get-Command git -ErrorAction SilentlyContinue)) {
            if (Read-OacYes 'Update it with git pull?' $true) { & git -C $dir pull --ff-only }
        }
    } elseif ((Test-Path $dir) -and (Get-ChildItem $dir -Force | Select-Object -First 1)) {
        Write-OacStep "folder $dir" 'FAILED' 'it exists and is not an OAC repository: pick another folder'
        $script:OacCode = 1
        return
    } elseif (Get-Command git -ErrorAction SilentlyContinue) {
        Write-OacStep "git clone into $dir" 'installing'
        & git clone $OacRepoUrl $dir
        if ($LASTEXITCODE -ne 0) { Write-OacStep 'git clone' 'FAILED' 'check the internet connection'; $script:OacCode = 1; return }
    } else {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $tag = Get-OacLatestTag
        $ok = $false
        if ($tag) { $ok = Save-OacZip "https://github.com/$OacSlug/archive/refs/tags/$tag.zip" $dir }
        if (-not $ok) {
            # A release from before the OAC names has no firmware\iris: take the development branch then.
            $ok = Save-OacZip "https://github.com/$OacSlug/archive/refs/heads/dev.zip" $dir
        }
        if (-not $ok) { Write-OacStep 'download' 'FAILED' 'install git (winget install Git.Git) or check the connection'; $script:OacCode = 1; return }
        Write-OacStep "source in $dir (no git: update by running this again)" 'OK'
    }
    # A child PowerShell: the piped session keeps running if the installer exits, and the execution policy is bypassed
    # for this one script only.
    $hostExe = (Get-Process -Id $PID).Path
    & $hostExe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $dir 'install.ps1') @OacArgs
    $script:OacCode = $LASTEXITCODE
}

$OacHere = $null
if ($PSCommandPath) { $OacHere = Split-Path -Parent $PSCommandPath }
if ($OacHere -and (Test-Path (Join-Path $OacHere 'tools\installer.py'))) {
    Invoke-OacLocal $OacHere
    exit $script:OacCode
} else {
    Invoke-OacBootstrap  # piped through iex: never exit (it would close the window)
}
