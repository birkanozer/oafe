# OAFE installer for Windows (PowerShell 5.1+ and pwsh). docs/installer.md
#
# From the repo folder:   powershell -ExecutionPolicy Bypass -File install.ps1 [options]
# Without the repo:       irm https://raw.githubusercontent.com/birkanozer/oafe/dev/install.ps1 | iex
#   (downloads the repo into a folder you pick, default ~\oafe, or C:\oafe when the profile path is not ASCII, then
#   runs this script from there)
#
# This script only finds or installs Python 3.10+ (winget, after asking) and makes the repo's .venv; everything else
# (PlatformIO, config questions, build, flash) is tools/installer.py. Options go to it: --check, --dry-run,
# --target drive|link|both, --defaults, --config FILE, --build-only, --flash, --release, --port COMx.
# Pure ASCII on purpose: Windows PowerShell 5.1 misreads UTF-8 files without a BOM.

# $ErrorActionPreference is set inside the two entry functions only: under 'irm | iex' a top-level one would stay in
# the user's session.
$OafeArgs = @($args)
$OafeSlug = 'birkanozer/oafe'
$OafeRepoUrl = if ($env:OAFE_REPO_URL) { $env:OAFE_REPO_URL } else { "https://github.com/$OafeSlug.git" }
$OafeCheckOnly = ($OafeArgs -contains '--check') -or ($OafeArgs -contains '--dry-run')
$OafeQuiet = ($OafeArgs -contains '--defaults') -or ($OafeArgs -contains '--config')

function Write-OafeStep([string]$Name, [string]$Status, [string]$Hint) {
    Write-Host ('  [{0,-10}] {1}' -f $Status, $Name)
    if ($Hint) { Write-Host "               -> $Hint" }
}

function Read-OafeYes([string]$Question, [bool]$Default) {
    if ($OafeQuiet) { return $false }  # unattended runs never install anything outside the repo
    $d = 'y/N'
    if ($Default) { $d = 'Y/n' }
    $r = Read-Host "  $Question [$d]"
    if ([string]::IsNullOrWhiteSpace($r)) { return $Default }
    return $r.Trim().ToLower().StartsWith('y')
}

function Test-OafePython([string[]]$Cmd) {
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

function Find-OafePython {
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
        if (Test-OafePython $c) { return , $c }
    }
    return $null
}

# Functions that run programs are called as statements (never captured), so their output and prompts reach the console;
# they report through $script:OafeCode.
$script:OafeCode = 0

function Install-OafePython {
    $script:OafeCode = 1
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Write-OafeStep 'Python 3.10+' 'FAILED' 'install Python 3.12 from https://www.python.org/downloads/windows/ (tick "Add python.exe to PATH"), then run this again'
        return
    }
    if (-not (Read-OafeYes 'Python 3.10+ is missing. Install Python 3.12 for your user with winget?' $true)) {
        Write-OafeStep 'Python 3.10+' 'FAILED' 'install Python 3.12 from https://www.python.org/downloads/windows/, then run this again'
        return
    }
    Write-OafeStep 'Python 3.12 (winget)' 'installing'
    & winget install --exact --id Python.Python.3.12 --scope user
    $script:OafeCode = 0
}

function Invoke-OafeLocal([string]$Root) {
    $ErrorActionPreference = 'Stop'
    Write-Host "OAFE installer: $Root"
    $venvPy = Join-Path $Root '.venv\Scripts\python.exe'
    $installer = Join-Path $Root 'tools\installer.py'
    if (Test-Path $venvPy) {
        Write-OafeStep 'Python environment (.venv)' 'OK'
        & $venvPy $installer @OafeArgs
        $script:OafeCode = $LASTEXITCODE
        return
    }
    $py = Find-OafePython
    if (-not $py) {
        if ($OafeCheckOnly) {
            Write-OafeStep 'Python 3.10+' 'FAILED' 'run install.ps1 without --check/--dry-run to install it'
            $script:OafeCode = 1
            return
        }
        Install-OafePython
        if ($script:OafeCode -ne 0) { return }
        $py = Find-OafePython
        if (-not $py) {
            Write-OafeStep 'Python 3.10+' 'FAILED' 'open a new PowerShell window (PATH changed) and run this again'
            $script:OafeCode = 1
            return
        }
    }
    Write-OafeStep ('Python: ' + ($py -join ' ')) 'OK'
    $exe = $py[0]
    $pre = @()
    if ($py.Count -gt 1) { $pre = $py[1..($py.Count - 1)] }
    if ($OafeCheckOnly) {
        Write-OafeStep 'Python environment (.venv)' 'missing' 'made on the first run without --check/--dry-run'
        & $exe @pre $installer @OafeArgs
        $script:OafeCode = $LASTEXITCODE
        return
    }
    Write-OafeStep 'Python environment (.venv)' 'installing'
    & $exe @pre -m venv (Join-Path $Root '.venv')
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $venvPy)) {
        Write-OafeStep 'Python environment (.venv)' 'FAILED' 'python -m venv failed; reinstall Python from python.org and run again'
        $script:OafeCode = 1
        return
    }
    & $venvPy $installer @OafeArgs
    $script:OafeCode = $LASTEXITCODE
}

function Get-OafeLatestTag {
    try {
        $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$OafeSlug/releases/latest" -Headers @{ 'User-Agent' = 'oafe-installer' }
        return $rel.tag_name
    } catch {
        return $null
    }
}

function Save-OafeZip([string]$Url, [string]$Dest) {
    # Downloads a GitHub source zip and moves its one top folder to $Dest. True when it holds the installer.
    # (Its return value is used: only cmdlets without output in here.)
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('oafe-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    try {
        $zip = Join-Path $tmp 'src.zip'
        Write-Host "  downloading $Url"
        Invoke-WebRequest -Uri $Url -OutFile $zip -UseBasicParsing -Headers @{ 'User-Agent' = 'oafe-installer' }
        Expand-Archive -Path $zip -DestinationPath (Join-Path $tmp 'x')
        $top = Get-ChildItem (Join-Path $tmp 'x') -Directory | Select-Object -First 1
        if (-not $top -or -not (Test-Path (Join-Path $top.FullName 'tools\installer.py'))) { return $false }
        Move-Item -Path $top.FullName -Destination $Dest
        return $true
    } catch {
        Write-Host "  download failed: $($_.Exception.Message)"
        return $false
    } finally {
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
    }
}

function Invoke-OafeBootstrap {
    $ErrorActionPreference = 'Stop'
    Write-Host 'OAFE installer: getting the repository first.'
    $default = Join-Path $HOME 'oafe'
    # A profile path with non-ASCII letters (a user name with accents) fails the installer's ASCII-path check: default
    # to a short ASCII folder on the system drive then.
    if ($default -match '[^\x20-\x7E]') { $default = Join-Path ($env:SystemDrive + '\') 'oafe' }
    if ($env:OAFE_DIR) { $default = $env:OAFE_DIR }
    $dir = $default
    if (-not $OafeQuiet) {
        $r = Read-Host "  Folder for OAFE [$default]"
        if (-not [string]::IsNullOrWhiteSpace($r)) { $dir = $r.Trim() }
    }
    $dir = [IO.Path]::GetFullPath($dir)
    if (Test-Path (Join-Path $dir 'tools\installer.py')) {
        Write-OafeStep "repository in $dir" 'OK'
        if ((Test-Path (Join-Path $dir '.git')) -and (Get-Command git -ErrorAction SilentlyContinue)) {
            if (Read-OafeYes 'Update it with git pull?' $true) { & git -C $dir pull --ff-only }
        }
    } elseif ((Test-Path $dir) -and (Get-ChildItem $dir -Force | Select-Object -First 1)) {
        Write-OafeStep "folder $dir" 'FAILED' 'it exists and is not an OAFE repository: pick another folder'
        $script:OafeCode = 1
        return
    } elseif (Get-Command git -ErrorAction SilentlyContinue) {
        Write-OafeStep "git clone into $dir" 'installing'
        & git clone $OafeRepoUrl $dir
        if ($LASTEXITCODE -ne 0) { Write-OafeStep 'git clone' 'FAILED' 'check the internet connection'; $script:OafeCode = 1; return }
    } else {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $tag = Get-OafeLatestTag
        $ok = $false
        if ($tag) { $ok = Save-OafeZip "https://github.com/$OafeSlug/archive/refs/tags/$tag.zip" $dir }
        if (-not $ok) {
            # A release older than the installer has no tools/installer.py: take the development branch then.
            $ok = Save-OafeZip "https://github.com/$OafeSlug/archive/refs/heads/dev.zip" $dir
        }
        if (-not $ok) { Write-OafeStep 'download' 'FAILED' 'install git (winget install Git.Git) or check the connection'; $script:OafeCode = 1; return }
        Write-OafeStep "source in $dir (no git: update by running this again)" 'OK'
    }
    # A child PowerShell: the piped session keeps running if the installer exits, and the execution policy is bypassed
    # for this one script only.
    $hostExe = (Get-Process -Id $PID).Path
    & $hostExe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $dir 'install.ps1') @OafeArgs
    $script:OafeCode = $LASTEXITCODE
}

$OafeHere = $null
if ($PSCommandPath) { $OafeHere = Split-Path -Parent $PSCommandPath }
if ($OafeHere -and (Test-Path (Join-Path $OafeHere 'tools\installer.py'))) {
    Invoke-OafeLocal $OafeHere
    exit $script:OafeCode
} else {
    Invoke-OafeBootstrap  # piped through iex: never exit (it would close the window)
}
