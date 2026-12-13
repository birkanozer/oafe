#!/usr/bin/env python3
"""Copies docs/wiki (the wiki's source) to the GitHub wiki and pushes it.

  python tools/sync_wiki.py [--dry-run]

Clones <repo>.wiki.git into a temporary folder (symlinks off), makes it an exact copy of docs/wiki as committed at HEAD
(`git archive`: never untracked or uncommitted files; files gone from docs/wiki are removed), re-runs
tools/leak_scan.py --repo first (a hit stops it), commits only when something changed and pushes.
The commit is made as the GitHub user's noreply address (`gh api user`), never the local git e-mail. Run by
`tools/sign_release.py publish <tag>` after each release goes public; on its own after a docs-only change.
"""
import argparse
import filecmp
import io
import tarfile
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, text=True, capture_output=True, **kw).stdout.strip()


def mirror(src, dst):
    """Makes dst an exact copy of src, leaving dst/.git alone. Returns the number of files added, changed or removed."""
    changed = 0
    for p in sorted(dst.rglob("*")):
        rel = p.relative_to(dst)
        if rel.parts[0] == ".git":
            continue
        if p.is_symlink():  # never write through a link in the clone
            p.unlink()
            changed += 1
            continue
        if not p.is_file():
            continue
        if not (src / rel).is_file():
            p.unlink()
            changed += 1
    for p in sorted(src.rglob("*")):
        if p.is_symlink() or not p.is_file():  # plain files only
            continue
        q = dst / p.relative_to(src)
        if q.is_file() and filecmp.cmp(p, q, shallow=False):
            continue
        if not q.resolve().is_relative_to(dst.resolve()):
            sys.exit(f"sync_wiki: {q} leaves the wiki folder")
        q.parent.mkdir(parents=True, exist_ok=True)
        if q.is_symlink():
            q.unlink()
        shutil.copy2(p, q, follow_symlinks=False)
        changed += 1
    for d in sorted((d for d in dst.rglob("*") if d.is_dir() and ".git" not in d.relative_to(dst).parts),
                    key=lambda d: len(d.parts), reverse=True):
        if not any(d.iterdir()):
            d.rmdir()
    return changed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dry-run", action="store_true", help="copy and commit in the temp folder, but do not push")
    a = ap.parse_args()
    if subprocess.run([sys.executable, str(ROOT / "tools" / "leak_scan.py"), "--repo"]).returncode:
        sys.exit("sync_wiki: leak scan failed: nothing pushed")
    repo = run(["gh", "repo", "view", "--json", "nameWithOwner", "-q", ".nameWithOwner"], cwd=ROOT)
    user = run(["gh", "api", "user", "-q", ".login"])
    uid = run(["gh", "api", "user", "-q", ".id"])
    with tempfile.TemporaryDirectory() as tmp:
        wiki, src = Path(tmp) / "wiki", Path(tmp) / "src"
        # The committed docs/wiki only: what the leak scan checked, nothing untracked or half-edited.
        tar = subprocess.run(["git", "-C", str(ROOT), "archive", "--format=tar", "HEAD", "docs/wiki"],
                             check=True, capture_output=True).stdout
        with tarfile.open(fileobj=io.BytesIO(tar)) as t:
            t.extractall(src, filter="data")
        run(["git", "-c", "core.symlinks=false", "clone", "-q", f"https://github.com/{repo}.wiki.git", str(wiki)])
        n = mirror(src / "docs" / "wiki", wiki)
        if not n:
            print("sync_wiki: the wiki already matches docs/wiki")
            return
        sha = run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"])
        run(["git", "-C", str(wiki), "add", "-A"])
        run(["git", "-C", str(wiki), "-c", f"user.name={user}", "-c", f"user.email={uid}+{user}@users.noreply.github.com",
             "commit", "-q", "-m", f"Wiki: docs/wiki at {sha}"])
        if a.dry_run:
            print(f"sync_wiki: {n} files would change (dry run, not pushed)")
            return
        run(["git", "-C", str(wiki), "push", "-q"])
        print(f"sync_wiki: {n} files updated on the wiki (docs/wiki at {sha})")


if __name__ == "__main__":
    main()
