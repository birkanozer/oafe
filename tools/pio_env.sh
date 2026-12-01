# Sourced by the tools/*.sh scripts: finds PlatformIO and Python. The repo's own .venv first (.venv/Scripts on Windows,
# .venv/bin on Linux and macOS), else the ones on PATH (CI runners: .github/workflows/*.yml install them there).
# Needs $root (the repo root). Sets $pio and $py.
if [ -x "$root/.venv/Scripts/pio.exe" ]; then
  pio="$root/.venv/Scripts/pio.exe"; py="$root/.venv/Scripts/python.exe"
elif [ -x "$root/.venv/bin/pio" ]; then
  pio="$root/.venv/bin/pio"; py="$root/.venv/bin/python"
else
  pio="$(command -v pio || true)"; py="$(command -v python3 || command -v python || true)"
fi
if [ -z "$pio" ] || [ -z "$py" ]; then
  echo "no PlatformIO / Python: run the installer (docs/installer.md) or put pio and python on PATH" >&2
  exit 1
fi
# Windows: the portable MinGW-w64 for the native tests (installer); Linux and macOS use the system gcc.
if [ -d "$root/.tools/mingw64/bin" ]; then
  export PATH="$root/.tools/mingw64/bin:$PATH"
fi
