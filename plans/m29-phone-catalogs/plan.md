# m29 plan

Spec: [design.md](design.md). After m28 and m32. Rough estimate: 2 to 3 h of work plus a short bench; not measured.

- [ ] **t01 unknown colour.** Both PC and reader sides: write -32768, read both. Fixtures rebuilt.
- [ ] **t02 star builder** (`app/`, from `spike-worker.js`): Worker, parts, retries, stored parts, header check. Test: the
  fixture's lines give the same bytes as `make_catalog.py`.
- [ ] **t03 object builder**: `objects.bin` v2 in JS. Test: same bytes as `make_objects.py`.
- [ ] **t04 page**: dialog, progress, Cancel, leave warning, wake lock, upload; five languages.
- [ ] **t05 Link builders removed**; the image size before and after is noted.
- [ ] **t06 docs**: wiki Star Catalog, FAQ, guide, architecture, decision.
- [ ] **t07 bench**: whole build and upload from the iPhone, a page reload in the middle, a cut upload, a solve with the new
  catalog; an Android phone if there is one.
