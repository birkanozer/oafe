#!/usr/bin/env bash
# OAC installer for native Linux and macOS (not tested) (bash 3.2+). docs/installer.md
#
# From the repo folder:   bash install.sh [options]
# Without the repo:       curl -fsSL https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.sh | bash
#   (downloads the repo into a folder you pick, default ~/openastrocam, then runs this script from there)
#
# This script only finds or installs Python 3.10+ (Homebrew / your package manager, after asking) and makes the repo's
# .venv; everything else (PlatformIO, config questions, build, flash) is tools/installer.py. Options go to it:
# --check, --dry-run, --target motus|iris|both, --defaults, --config FILE, --build-only, --flash, --release, --port P.
set -u

OAC_SLUG="birkanozer/openastrocam"
OAC_REPO_URL="${OAC_REPO_URL:-https://github.com/$OAC_SLUG.git}"

say() { printf '%s\n' "$*"; }
step() { # name status [hint]
    printf '  [%-10s] %s\n' "$2" "$1"
    if [ -n "${3:-}" ]; then printf '               -> %s\n' "$3"; fi
}

# Questions come from the terminal even under `curl | bash` (stdin is the script then).
HAVE_TTY=0
if (exec </dev/tty) 2>/dev/null; then HAVE_TTY=1; fi
QUIET=0
CHECK_ONLY=0
for a in "$@"; do
    case "$a" in
        --defaults|--config|--config=*) QUIET=1 ;;
        --check|--dry-run) CHECK_ONLY=1 ;;
    esac
done

ask() { # prompt default -> REPLY
    REPLY=""
    if [ "$HAVE_TTY" = 1 ] && [ "$QUIET" = 0 ]; then
        printf '  %s [%s]: ' "$1" "$2" >/dev/tty
        IFS= read -r REPLY </dev/tty || REPLY=""
    fi
    if [ -z "$REPLY" ]; then REPLY="$2"; fi
}

yes_no() { # prompt default(y|n); unattended runs answer no: nothing is installed outside the repo without a person
    if [ "$HAVE_TTY" = 0 ] || [ "$QUIET" = 1 ]; then return 1; fi
    ask "$1" "${2:-y}"
    case "$REPLY" in [Yy]*) return 0 ;; *) return 1 ;; esac
}

python_ok() { # cmd -> 0 when it runs Python 3.10+
    "$1" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)' >/dev/null 2>&1
}

find_python() { # -> PY
    PY=""
    for c in python3.13 python3.12 python3.11 python3.10 python3 python \
             /opt/homebrew/bin/python3 /usr/local/bin/python3; do
        if command -v "$c" >/dev/null 2>&1 && python_ok "$c"; then
            PY="$(command -v "$c")"
            return 0
        fi
    done
    return 1
}

install_python() {
    case "$(uname -s)" in
        Darwin)
            if command -v brew >/dev/null 2>&1; then
                if yes_no "Python 3.10+ is missing. Install python@3.12 with Homebrew?" y; then
                    step "Python 3.12 (Homebrew)" "installing"
                    brew install python@3.12 && return 0
                fi
            fi
            step "Python 3.10+" "FAILED" "install Python 3.12 from https://www.python.org/downloads/macos/ (or Homebrew), then run this again"
            return 1 ;;
        Linux)
            local cmd=""
            if command -v apt-get >/dev/null 2>&1; then cmd="sudo apt-get update && sudo apt-get install -y python3 python3-venv python3-pip"
            elif command -v dnf >/dev/null 2>&1; then cmd="sudo dnf install -y python3"
            elif command -v pacman >/dev/null 2>&1; then cmd="sudo pacman -S --needed --noconfirm python"
            elif command -v zypper >/dev/null 2>&1; then cmd="sudo zypper install -y python3"
            fi
            if [ -n "$cmd" ] && yes_no "Python 3.10+ is missing. Run: $cmd ?" y; then
                step "Python 3 (package manager)" "installing"
                sh -c "$cmd" && return 0
            fi
            step "Python 3.10+" "FAILED" "install Python 3.10 or newer with your package manager${cmd:+ ($cmd)}, then run this again"
            return 1 ;;
    esac
    step "Python 3.10+" "FAILED" "unsupported system $(uname -s): install Python 3.10+ and run tools/installer.py"
    return 1
}

make_venv() { # root
    if "$PY" -m venv "$1/.venv" && [ -x "$1/.venv/bin/python" ]; then return 0; fi
    rm -rf "$1/.venv"
    # Debian/Ubuntu ship venv separately.
    if command -v apt-get >/dev/null 2>&1; then
        local ver
        ver="$("$PY" -c 'import sys; print("%d.%d" % sys.version_info[:2])')"
        if yes_no "python -m venv needs python$ver-venv. Run: sudo apt-get install -y python$ver-venv ?" y; then
            sudo apt-get install -y "python$ver-venv" && "$PY" -m venv "$1/.venv" && [ -x "$1/.venv/bin/python" ] && return 0
        fi
    fi
    step "Python environment (.venv)" "FAILED" "python -m venv failed (Debian/Ubuntu: sudo apt-get install python3-venv), then run this again"
    return 1
}

run_installer() { # root args... ; questions read from the terminal
    local root="$1"
    shift
    local py="$root/.venv/bin/python"
    if [ ! -x "$py" ]; then py="$PY"; fi
    if [ "$HAVE_TTY" = 1 ]; then
        "$py" "$root/tools/installer.py" "$@" </dev/tty
    else
        "$py" "$root/tools/installer.py" "$@"
    fi
}

local_main() { # root args...
    local root="$1"
    shift
    say "OAC installer: $root"
    if [ -x "$root/.venv/bin/python" ]; then
        step "Python environment (.venv)" "OK"
        PY="$root/.venv/bin/python"
        run_installer "$root" "$@"
        return $?
    fi
    if ! find_python; then
        if [ "$CHECK_ONLY" = 1 ]; then
            step "Python 3.10+" "FAILED" "run install.sh without --check/--dry-run to install it"
            return 1
        fi
        install_python || return 1
        hash -r
        if ! find_python; then
            step "Python 3.10+" "FAILED" "open a new terminal (PATH changed) and run this again"
            return 1
        fi
    fi
    step "Python: $PY" "OK"
    if [ "$CHECK_ONLY" = 1 ]; then
        step "Python environment (.venv)" "missing" "made on the first run without --check/--dry-run"
        run_installer "$root" "$@"
        return $?
    fi
    step "Python environment (.venv)" "installing"
    make_venv "$root" || return 1
    run_installer "$root" "$@"
}

latest_tag() {
    curl -fsSL -H "User-Agent: oac-installer" "https://api.github.com/repos/$OAC_SLUG/releases/latest" 2>/dev/null |
        sed -n 's/.*"tag_name": *"\([^"]*\)".*/\1/p' | head -n 1
}

fetch_tarball() { # url dest -> 0 when it holds the installer
    local tmp top
    tmp="$(mktemp -d 2>/dev/null || mktemp -d -t oac)"
    say "  downloading $1"
    if curl -fsSL -H "User-Agent: oac-installer" "$1" | tar -xzf - -C "$tmp" 2>/dev/null; then
        for top in "$tmp"/*; do
            if [ -f "$top/firmware/iris/platformio.ini" ]; then
                mv "$top" "$2" && rm -rf "$tmp" && return 0
            fi
        done
    fi
    rm -rf "$tmp"
    return 1
}

bootstrap_main() {
    say "OAC installer: getting the repository first."
    ask "Folder for OAC" "${OAC_DIR:-$HOME/openastrocam}"
    local dir="$REPLY"
    case "$dir" in "~"*) dir="$HOME${dir#\~}" ;; esac
    if [ -f "$dir/tools/installer.py" ]; then
        step "repository in $dir" "OK"
        if [ -d "$dir/.git" ] && command -v git >/dev/null 2>&1 && yes_no "Update it with git pull?" y; then
            git -C "$dir" pull --ff-only
        fi
    elif [ -e "$dir" ] && [ -n "$(ls -A "$dir" 2>/dev/null)" ]; then
        step "folder $dir" "FAILED" "it exists and is not an OAC repository: pick another folder"
        return 1
    elif command -v git >/dev/null 2>&1; then
        step "git clone into $dir" "installing"
        git clone "$OAC_REPO_URL" "$dir" || { step "git clone" "FAILED" "check the internet connection"; return 1; }
    else
        local tag
        tag="$(latest_tag)"
        # A release from before the OAC names has no firmware/iris: take the development branch then.
        if ! { [ -n "$tag" ] && fetch_tarball "https://github.com/$OAC_SLUG/archive/refs/tags/$tag.tar.gz" "$dir"; }; then
            fetch_tarball "https://github.com/$OAC_SLUG/archive/refs/heads/dev.tar.gz" "$dir" ||
                { step "download" "FAILED" "install git or check the internet connection"; return 1; }
        fi
        step "source in $dir (no git: update by running this again)" "OK"
    fi
    bash "$dir/install.sh" "$@"
}

here=""
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
    here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
fi
if [ -n "$here" ] && [ -f "$here/tools/installer.py" ]; then
    local_main "$here" "$@"
else
    bootstrap_main "$@"
fi
