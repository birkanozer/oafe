# History audit of birkanozer/oafe before the approved rewrite (2026-12-10, attempt 2)

Fresh `git clone --mirror` (2 heads, 37 annotated tags, 141 commits; gitleaks counts 131) plus the wiki mirror and the 32 GitHub release
bodies. No leaked values below; masked only. First pass stopped on three findings beyond the approval; after the orchestrator's rulings the rewrite was done the
same day (see Result).

## Scans run
- gitleaks (docker, `--log-opts=--all`): 5 hits, all false positives: ESP-IDF's default test-event key in
  sdkconfig.defaults, RFC 6455's sample `Sec-WebSocket-Key` (2 files), upstream `DISPLAY_TYPE_*` names in matrix_build.py.
- Personal lists (global 7 entries, repo 4) + patterns (home paths, Windows user paths, e-mails, LAN IPs, first name)
  over every blob, every path ever, every commit message and every annotated tag.
- Author/committer/tagger identities; GitHub release names, bodies, asset names; wiki repo history; PRs 0, issues 0.

## Approved removals, confirmed present
1. Role phrase "<first name> adds" in BACKLOG.md (many blob versions; still in `main`'s tree). No other
   first-name + role-verb phrase anywhere in blobs, messages or tags.
2. The four handoff files (plans/archive/image-quality/handoff*.md, plans/archive/night-tools/handoff.md).
   They also exist under their pre-archive paths plans/image-quality/handoff{,-2,-3}.md and
   plans/night-tools/handoff.md (not named in the approval): the `--invert-paths` list needs all eight paths.

## Findings beyond the approval (user decision needed)
A. GitHub release body of v0.19.0-beta.1: one network name from the personal lists (one occurrence; it matches two
   list entries). Not in git history; fix = `gh release edit` of the notes.
B. Git history: tools/tests/test_leak_scan.py had a `users=("<name>",)` test fixture from 9ed5d19 until 65d25ec (both
   2026-12-08); the 65d25ec scrub already removed it from the tree. Fix = add the full literal `users=("<name>",)` to
   the `--replace-text` list (never the bare name, which would also hit the owner name).
C. Wiki repo (birkanozer/oafe.wiki): commit f425d4a "Initial Home page" has author/committer e-mail `sel***.tr`
   (not noreply, not the main repo's address). Fix = rewrite the wiki repo (mailmap) or leave it.

## Reviewed, judged not leaks
- Commit/tag identity `hel***ech` (the owner's public address, same as the GitHub owner name): brief says never touch.
- Home-folder fixtures with the GitHub owner name in test_leak_scan.py (current tree).
- Placeholder home folders (you, a sample non-ASCII name, <name>, ann, jdoe) and the CI runner's home folder.
- Code comments listing moves (GoTo, home, park) that matched the path pattern.
- IPs: 192.168.4.x (ESP32 soft-AP default), 172.20.10.x (iPhone hotspot range), one home-range address in upstream OAT's own Meade test (already in leak_scan's REPO_ALLOW).
- E-mails in blobs: upstream OAT .mailmap / CODE_OF_CONDUCT, vendored esp32-camera headers, licence texts, noreply
  attribution lines, test fixtures (fake addresses), the known chance hit in leak_scan's CHANCE_HITS.
- Images: rendered hardware/UI previews, icon, tools/wiki_shots/stars.jpg (no EXIF/GPS).
- E-mails, all distinct addresses enumerated: upstream OAT contributors and vendored-library authors, noreply, the
  owner's address, test fixtures and chance bytes. Forks: 0.
- Not checked: GitHub Actions logs.

## Rulings and result (2026-12-10)
- Rulings: remove all 8 handoff paths; include finding B; fix A in the release notes; leave C (wiki) to the user.
- A: v0.19.0-beta.1 release notes edited with `gh release edit` (the network name became a neutral placeholder).
  Re-scan clean; still a pre-release, not a draft, same 6 assets.
- `git filter-repo` on the mirror: `--replace-text` with two exact old lines (BACKLOG role sentence -> "The maintainer
  adds items"; the test fixture line -> the line 65d25ec put in its place) and `--invert-paths` for the 8 handoff
  paths. Commit count unchanged (141); all 39 refs rewritten (2 branches, 37 annotated tags).
- Before the push: origin refs matched the backup mirror ref by ref; no signed commits or tags; `release` workflow
  disabled for the push and re-enabled after. No release run started (only `ci` on the dev and main pushes).
- Per-ref tree check against the backup: dev tip identical; main and 34 tags differ only in BACKLOG.md; 2 tags in
  BACKLOG.md + pre-archive handoff paths; 1 tag only in the archived handoff paths. Nothing else changed.
- Re-scan of a fresh clone: no handoff path in history; first name only in tagger lines; gitleaks the same 5 false
  positives; personal lists hit only the owner-name home-folder fixture (current tree, accepted). 37 tags;
  main is an ancestor of dev; 32 releases published (none draft), pre-release flags match the tag channel, asset names
  identical to the pre-push snapshot for all 32 (16 early releases have none).
- Tag-on-branch (sign_release.py): every beta tag is on dev and every stable tag on main except v0.20.0, which
  was not on main before the rewrite either. Old Actions runs carry the old commit SHAs, so re-signing an old tag
  would not find a run built from its commit.
- Old commits stay reachable on GitHub by their old SHA until GitHub garbage-collects them (support can purge them).
- Clones: the only clone on this machine is the working repo (plus its camera-lab worktree); a clone left on the
  old Windows PC would need a reset or deletion.
- CI on the rewritten dev and main (includes the repo leak scan): success.
