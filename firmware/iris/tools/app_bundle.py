# The phone page as Iris serves it, built from app/ (stdlib only, no PlatformIO: tools/tests imports it).
#
# bundle(): the ES module graph rooted at the <script type="module" src> of index.html becomes ONE script, each module a
# function scope in a tiny registry, required lazily in source order (the order ES evaluates them). Only these forms are
# understood, one statement per line at column 0; anything else fails the build (BundleError) instead of emitting a
# broken bundle:
#   import { a, b as c } from "./x.js";      import * as X from "./x.js";
#   import x from "./x.js";  (default)        import "./x.js";
#   export const|function|async function|class NAME ...      export default <expression>
#   import("./lang/" + l + ".js")  or  import("./lang/" + l + ".js" + q)  (once: the language files, which stay
#   separate assets; q is a query suffix for a retry)
# Refused: export let/var (live bindings), export const a = 1, b = 2 (several names), export { } / export * /
# destructuring, an import or export anywhere but the start of a line, multi-line imports, bare specifiers,
# import.meta, top-level await, import cycles, a named import the module does not export, a .js file the page never
# imports (outside app/lang/). A small scanner (_tokens: strings, templates, comments and regex literals skipped,
# brackets counted) checks what the line patterns cannot see.
# The Worker entry: when the graph holds app/measwork.js (its startWorker runs the inline bundle's text in a Worker), the
# bundle's last line requires the module named by self.oacEntry in a WorkerGlobalScope and the page's entry otherwise; no
# second served file.
#
# assets(): every served file with its gzip bytes, a strong ETag (SHA-256 of the raw bytes, so independent of the zlib
# build) and its Cache-Control. index.html is the whole page in one file: the bundle goes inline into its
# <script type="module"> and style.css into a <style> (fewer requests, so fewer of Iris's few sockets), and it is
# no-cache: the browser asks on every open and gets a 304 of a few bytes, so a cached page never outlives Iris's.
# The language files (except the bundled en) stay separate, loaded on demand, with content-hashed names
# (lang/<l>.<hash8>.js), immutable: each is ~21 KB gzip, so inlining all of them would add ~85 KB to every full load.
# manifest.json and the icon keep their names and are cached SHELL_MAX_AGE. The page fingerprint (SHA-256 of every app/
# file and of this file, 16 hex) replaces the one FINGERPRINT_TOKEN string in the bundle; Iris reports the same
# value in GET /api/info "page", so a page from another build (one kept anyway, e.g. from the back/forward cache)
# refreshes itself (app/fresh.js). An old page that still names a hashed app.<hash8>.js gets Iris's stub
# (net/Http.cpp), which fetches the page again.
import gzip
import hashlib
import os
import re

TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".json": "application/json",
    ".png": "image/png",
    ".svg": "image/svg+xml",
    ".ico": "image/x-icon",
}
MANIFEST_TYPE = "application/manifest+json"

ID = r"[A-Za-z_$][\w$]*"
SPEC = r'"(\.{1,2}/[^"]+\.js)"'  # double quotes only
TAIL = r"\s*;?\s*(?://.*)?$"
RE_NAMED = re.compile(r"^import\s*\{([^}]*)\}\s*from\s*" + SPEC + TAIL)
RE_NS = re.compile(r"^import\s*\*\s*as\s+(" + ID + r")\s+from\s*" + SPEC + TAIL)
RE_DEFAULT = re.compile(r"^import\s+(" + ID + r")\s+from\s*" + SPEC + TAIL)
RE_BARE = re.compile(r"^import\s*" + SPEC + TAIL)
RE_EXPORT_DECL = re.compile(r"^export\s+((?:const|function|async\s+function|class)\s+(" + ID + r")(?![\w$]))")
RE_EXPORT_DEFAULT = re.compile(r"^export\s+default\s+")
RE_STATEMENT = re.compile(r"^\s*(import|export)\b")
RE_LANG_IMPORT = re.compile(r"""import\(\s*"\./lang/"\s*\+\s*(""" + ID + r""")\s*\+\s*"\.js"\s*(?:\+\s*("""
                            + ID + r""")\s*)?\)""")
RE_SCRIPT = re.compile(r"""<script\b[^>]*\bsrc\s*=\s*"([^"]*)"[^>]*>""", re.I)
RE_MODULE_SCRIPT = re.compile(r"""<script type="module" src="([^"/][^"]*\.js)"></script>""")
RE_STYLESHEET = re.compile(r"""<link rel="stylesheet" href="([^"/][^"]*\.css)">""")
PREFIX = "__oac_"
FINGERPRINT_TOKEN = '"@PAGE_FINGERPRINT@"'
MODULE_MARK = "// ==== module "  # one line before each module's function in the bundle
IMMUTABLE = "public, max-age=31536000, immutable"
NO_CACHE = "no-cache"  # index.html: revalidated on every open (304 when unchanged)
SHELL_MAX_AGE = "max-age=604800"  # 7 days: manifest.json and the icon
RE_TOKEN = re.compile(ID + r"|\d[\w.]*|=>|\S")
REGEX_AFTER = set("(,=:[!&|?{};+-*%<>~^") | {"=>", "return", "typeof", "case", "do", "else", "in", "of", "new", "delete",
                                            "void", "throw", "yield", "await", "instanceof"}
CLOSE = {")": "(", "]": "[", "}": "{"}


class BundleError(RuntimeError):
    pass


def _tokens(text, where):
    """JS source as [(token, depth, line)]: identifiers, numbers, "=>" and single punctuation characters; strings,
    template text, comments and regex literals are skipped (a template's ${...} is scanned). depth: the open ( [ { and
    template expressions around the token (a closer has the depth after it). Fails on what it cannot follow:
    unterminated strings, comments, templates or regex literals, unbalanced brackets."""
    out, stack = [], []
    i, n, line, prev = 0, len(text), 1, None

    def fail(what):
        raise BundleError("%s:%d: %s (the bundler's scanner cannot follow it)" % (where, line, what))

    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
        elif c.isspace():
            i += 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            if j < 0:
                fail("unterminated comment")
            line += text.count("\n", i, j)
            i = j + 2
        elif c in "'\"":
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == "\n":
                    fail("unterminated string")
                j += 2 if text[j] == "\\" else 1
            if j >= n:
                fail("unterminated string")
            i, prev = j + 1, "str"
        elif c == "`" or (c == "}" and stack and stack[-1] == "${"):
            if c == "}":
                stack.pop()
            j = i + 1
            while j < n and text[j] != "`" and not text.startswith("${", j):
                j += 2 if text[j] == "\\" else 1
            if j >= n:
                fail("unterminated template string")
            line += text.count("\n", i, j)
            if text[j] == "`":
                i, prev = j + 1, "str"
            else:
                stack.append("${")
                i, prev = j + 2, "("
        elif c == "/" and (prev is None or prev in REGEX_AFTER):
            j, cls = i + 1, False
            while j < n and (cls or text[j] != "/"):
                if text[j] == "\n":
                    fail("unterminated regular expression")
                if text[j] == "\\":
                    j += 1
                elif text[j] == "[":
                    cls = True
                elif text[j] == "]":
                    cls = False
                j += 1
            if j >= n:
                fail("unterminated regular expression")
            j += 1
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            i, prev = j, "str"
        else:
            tok = RE_TOKEN.match(text, i).group(0)
            if tok in ("(", "[", "{"):
                out.append((tok, len(stack), line))
                stack.append(tok)
            elif tok in CLOSE:
                if not stack or stack[-1] != CLOSE[tok]:
                    fail("unbalanced %r" % tok)
                stack.pop()
                out.append((tok, len(stack), line))
            else:
                out.append((tok, len(stack), line))
            i += len(tok)
            prev = "num" if tok[0].isdigit() else tok
    if stack:
        fail("unclosed %r" % stack[-1])
    return out


def _check_tokens(src, body, where):
    """What the line patterns cannot see. src: the module source; body: the rewritten module (no import/export left)."""
    toks = _tokens(src, where)
    for k, (tok, depth, line) in enumerate(toks):
        if depth or (k and toks[k - 1][0] == "."):
            continue
        if tok == "export" and k + 1 < len(toks) and toks[k + 1][0] == "const":
            # several declarators: a comma at depth 0 before the statement's ";" (or the next export/import)
            for t2, d2, _ in toks[k + 2:]:
                if d2 == 0 and t2 in (";", "export", "import"):
                    break
                if d2 == 0 and t2 == ",":
                    raise BundleError("%s:%d: export const with several names; write one export per line"
                                      % (where, line))
        if tok == "await":
            # top level, unless in an arrow function's expression body (a "=>" earlier in the same statement)
            arrow = False
            for t2, d2, _ in reversed(toks[:k]):
                if d2 == 0 and t2 in (";", "}", "=>"):
                    arrow = t2 == "=>"
                    break
            if not arrow:
                raise BundleError("%s:%d: top-level await is not supported by the bundler" % (where, line))
    btoks = _tokens(body, where)
    for k, (tok, depth, line) in enumerate(btoks):
        if k and btoks[k - 1][0] == ".":
            continue
        nxt = btoks[k + 1][0] if k + 1 < len(btoks) else None
        if tok == "export" or (tok == "import" and nxt != "("):
            raise BundleError("%s:%d: import/export form not understood by the bundler (one statement per line, at "
                              "the start of the line)" % (where, line))


def _read(path):
    with open(path, "r", encoding="utf-8", newline="") as f:
        return f.read()


def _resolve(root, importer, spec, where):
    """App-relative id ("ui.js", "lang/en.js") of a relative specifier; fails outside app/ or for a missing file."""
    base = os.path.dirname(importer)
    rel = os.path.normpath(os.path.join(base, spec)).replace(os.sep, "/")
    if rel.startswith("../") or os.path.isabs(rel):
        raise BundleError("%s: %r leaves app/" % (where, spec))
    if not os.path.isfile(os.path.join(root, rel)):
        raise BundleError("%s: %r: no such file app/%s" % (where, spec, rel))
    return rel


def _named(spec_list, where):
    out = []
    for part in spec_list.split(","):
        part = part.strip()
        if not part:
            continue
        m = re.fullmatch(r"(" + ID + r")(?:\s+as\s+(" + ID + r"))?", part)
        if not m:
            raise BundleError("%s: import name %r not understood" % (where, part))
        out.append(m.group(1) if not m.group(2) else "%s: %s" % (m.group(1), m.group(2)))
    if not out:
        raise BundleError("%s: empty import list" % where)
    return out


def _parse(root, mid):
    """One module: (imports [ids in order], prologue lines, body lines, export names, has default, lang var or None)."""
    text = _read(os.path.join(root, mid))
    if PREFIX in text:
        raise BundleError("app/%s uses the reserved prefix %s" % (mid, PREFIX))
    if "import.meta" in text:
        raise BundleError("app/%s: import.meta is not supported by the bundler" % mid)
    deps, pro, body, names, wants = [], [], [], [], []  # wants: (dep, imported name or "default", where)
    has_default, lang_var = False, None
    for n, line in enumerate(text.split("\n"), 1):
        where = "app/%s:%d" % (mid, n)
        m = RE_NAMED.match(line)
        if m:
            dep = _resolve(root, mid, m.group(2), where)
            deps.append(dep)
            named = _named(m.group(1), where)
            wants += [(dep, x.split(":")[0], where) for x in named]
            pro.append("const { %s } = %sreq(%r);" % (", ".join(named), PREFIX, dep))
            body.append("")
            continue
        m = RE_NS.match(line)
        if m:
            dep = _resolve(root, mid, m.group(2), where)
            deps.append(dep)
            pro.append("const %s = %sreq(%r);" % (m.group(1), PREFIX, dep))
            body.append("")
            continue
        m = RE_DEFAULT.match(line)
        if m:
            dep = _resolve(root, mid, m.group(2), where)
            deps.append(dep)
            wants.append((dep, "default", where))
            pro.append("const %s = %sreq(%r).default;" % (m.group(1), PREFIX, dep))
            body.append("")
            continue
        m = RE_BARE.match(line)
        if m:
            dep = _resolve(root, mid, m.group(1), where)
            deps.append(dep)
            pro.append("%sreq(%r);" % (PREFIX, dep))
            body.append("")
            continue
        m = RE_EXPORT_DECL.match(line)
        if m:
            names.append(m.group(2))
            line = line[m.start(1):]
        elif RE_EXPORT_DEFAULT.match(line):
            if has_default:
                raise BundleError("%s: second export default" % where)
            has_default = True
            line = RE_EXPORT_DEFAULT.sub("const %sdefault = " % PREFIX, line, count=1)
        elif RE_STATEMENT.match(line):
            raise BundleError("%s: import/export form not understood by the bundler: %s" % (where, line.strip()))
        if "import(" in line.replace(" ", ""):
            m = RE_LANG_IMPORT.search(line)
            if not m or lang_var or RE_LANG_IMPORT.search(line, m.end()):
                raise BundleError("%s: dynamic import not understood by the bundler: %s" % (where, line.strip()))
            lang_var = m.group(1)
            suffix = " + " + m.group(2) if m.group(2) else ""
            line = line[:m.start()] + "import(%slang[%s]%s)" % (PREFIX, m.group(1), suffix) + line[m.end():]
        body.append(line)
    if len(set(names)) != len(names):
        raise BundleError("app/%s exports a name twice" % mid)
    _check_tokens(text, "\n".join(body), "app/%s" % mid)
    return deps, pro, body, names, has_default, lang_var, wants


def entry_of(html):
    """The module script index.html loads (exactly one, no other external script)."""
    srcs = RE_SCRIPT.findall(html)
    mods = RE_MODULE_SCRIPT.findall(html)
    if len(mods) != 1 or len(srcs) != 1:
        raise BundleError('index.html needs exactly one <script type="module" src="x.js"></script> and no other '
                          "external script (found %d module, %d with src)" % (len(mods), len(srcs)))
    return mods[0]


def bundle(root, entry, lang_urls, fingerprint=None):
    """(bundle text, ids of the bundled modules in definition order). lang_urls: code -> URL relative to the bundle;
    fingerprint: replaces FINGERPRINT_TOKEN, which must appear exactly once (None: left alone)."""
    order, state, mods = [], {}, {}
    lang_users = []

    def visit(mid, chain):
        if state.get(mid) == "done":
            return
        if state.get(mid) == "open":
            raise BundleError("import cycle: %s" % " -> ".join(chain + [mid]))
        state[mid] = "open"
        mods[mid] = _parse(root, mid)
        if mods[mid][5]:
            lang_users.append(mid)
        for dep in mods[mid][0]:
            visit(dep, chain + [mid])
        state[mid] = "done"
        order.append(mid)

    entry = _resolve(root, "index.html", "./" + entry, "index.html")
    visit(entry, [])
    if len(lang_users) > 1:
        raise BundleError("the language import appears in more than one module: %s" % ", ".join(lang_users))
    for mid in order:  # ES refuses a named import the module does not export (here it would be undefined)
        for dep, name, where in mods[mid][6]:
            if name not in mods[dep][3] and not (name == "default" and mods[dep][4]):
                raise BundleError("%s: app/%s does not export %r" % (where, dep, name))

    out = ["// OAC phone page, bundled from app/ by firmware/iris/tools/app_bundle.py at build time. Do not edit.",
           "const %slang = {%s};" % (PREFIX, ", ".join('"%s": "%s"' % (k, lang_urls[k]) for k in sorted(lang_urls))),
           "const %sdef = {}, %sdone = {};" % (PREFIX, PREFIX),
           "function %sreq(id) {" % PREFIX,
           "  if (!(id in %sdone)) { %sdone[id] = null; %sdone[id] = %sdef[id](); }" % ((PREFIX,) * 4),
           "  return %sdone[id];" % PREFIX,
           "}"]
    for mid in order:
        deps, pro, body, names, has_default, _, _ = mods[mid]
        ret = ["%s: %s" % (n, n) for n in names] + (["default: %sdefault" % PREFIX] if has_default else [])
        out.append("")
        out.append("%s%s" % (MODULE_MARK, mid))
        out.append("%sdef[%r] = function () {" % (PREFIX, mid))
        out.extend(pro)
        out.extend(body)
        out.append("return Object.freeze({ %s });" % ", ".join(ret))
        out.append("};")
    # A Worker started from the page's own bundle text (app/measwork.js startWorker) runs it with its own module as the entry.
    last = ('%sreq(typeof WorkerGlobalScope !== "undefined" ? self.oacEntry : "%s");' % (PREFIX, entry)
            if "measwork.js" in order else "%sreq(%r);" % (PREFIX, entry))
    out += ["", last, ""]
    text = "\n".join(out)
    if fingerprint is not None:
        if text.count(FINGERPRINT_TOKEN) != 1 or not re.fullmatch(r"[0-9a-f]+", fingerprint):
            raise BundleError("the page needs the string %s exactly once (app/fresh.js), found %d"
                              % (FINGERPRINT_TOKEN, text.count(FINGERPRINT_TOKEN)))
        text = text.replace(FINGERPRINT_TOKEN, '"%s"' % fingerprint)
    for n, line in enumerate(text.split("\n"), 1):
        if RE_STATEMENT.match(line) and not line.lstrip().startswith("//"):
            raise BundleError("bundle line %d still holds an import/export statement: %s" % (n, line.strip()))
    return text, order


def _bytes(root, rel):
    with open(os.path.join(root, rel), "rb") as f:
        return f.read()


def _gz(data):
    return gzip.compress(data, 9, mtime=0)


def _hashed(path, digest):
    stem, ext = os.path.splitext(path)
    return "%s.%s%s" % (stem, digest[:8], ext)


def _asset(path, ctype, raw, cache):
    digest = hashlib.sha256(raw).hexdigest()  # of the raw bytes: gzip output depends on the zlib build
    return {"path": path, "type": ctype, "raw": raw, "gz": _gz(raw), "etag": '"%s"' % digest[:16], "cache": cache,
            "digest": digest}


def _type(rel):
    if rel == "manifest.json":
        return MANIFEST_TYPE
    ext = os.path.splitext(rel)[1].lower()
    if ext not in TYPES:
        raise BundleError("no content type for app/%s (extension %r); add it to TYPES in "
                          "firmware/iris/tools/app_bundle.py" % (rel, ext))
    return TYPES[ext]


def _inline(html, tag, element, content, what):
    """html with its one `tag` replaced by <element>content</element>. Content that would end the element early or
    switch the HTML parser's script state (</script, <!--, <script; </style in CSS) fails the build."""
    name = element.split()[0]
    low = content.lower()
    for bad in (["</" + name] + (["<!--", "<script"] if name == "script" else [])):
        if bad in low:
            raise BundleError("%s holds %r, which cannot be inlined into index.html" % (what, bad))
    parts = html.split(tag)
    if len(parts) != 2:
        raise BundleError("index.html needs %s exactly once, found %d" % (tag, len(parts) - 1))
    return parts[0] + "<%s>\n%s</%s>" % (element, content, name) + parts[1]


def fingerprint_of(root, files):
    """Every app/ file and this bundler (a bundler change renames the bundle too)."""
    h = hashlib.sha256()
    with open(os.path.abspath(__file__), "rb") as fh:
        h.update(fh.read().replace(b"\r\n", b"\n") + b"\0")
    for f in files:
        h.update(f.encode("utf-8") + b"\0")
        with open(os.path.join(root, f), "rb") as fh:
            h.update(fh.read() + b"\0")
    return h.hexdigest()[:16]


def assets(root):
    """(served files, page fingerprint). Files: dicts {path ("/..."), type, raw, gz, etag, cache}, sorted by path."""
    files = []
    for base, dirs, names in os.walk(root):
        dirs.sort()
        for name in sorted(names):
            if not name.startswith("."):  # .gitkeep
                files.append(os.path.relpath(os.path.join(base, name), root).replace(os.sep, "/"))
    if "index.html" not in files:
        raise BundleError("%s has no index.html" % root)
    html = _read(os.path.join(root, "index.html"))
    entry = entry_of(html)
    styles = RE_STYLESHEET.findall(html)

    out, lang_urls = [], {}
    fp = fingerprint_of(root, files)
    # Language files: every app/lang/*.js; whichever the graph imports statically (en) is bundled, the rest are served.
    lang_files = [f for f in files if re.fullmatch(r"lang/[a-z]{2}\.js", f)]
    _, order = bundle(root, entry, {})  # graph only, to know which files are bundled
    graph = set(order)
    for f in lang_files:
        if f in graph:
            continue
        text = _read(os.path.join(root, f))
        if [ln.rstrip() for ln in text.split("\n") if RE_STATEMENT.match(ln)] != ["export default {"]:
            raise BundleError("app/%s: a language file holds exactly one 'export default {' and no import" % f)
        a = _asset("", TYPES[".js"], text.encode("utf-8"), IMMUTABLE)
        a["path"] = "/" + _hashed(f, a["digest"])
        out.append(a)
        lang_urls[f[5:7]] = "." + a["path"]
    text, order = bundle(root, entry, lang_urls, fp)
    for f in files:
        if f.endswith(".js") and f not in graph and f not in lang_files:
            raise BundleError("app/%s is neither imported by the page nor a language file (app/lang/<code>.js)" % f)

    for css in styles:
        if css not in files:
            raise BundleError("index.html links %s, which is not in app/" % css)
        html = _inline(html, '<link rel="stylesheet" href="%s">' % css, "style", _read(os.path.join(root, css)),
                       "app/" + css)
    html = _inline(html, '<script type="module" src="%s"></script>' % entry, 'script type="module"', text, "the bundle")
    out.append(_asset("/index.html", TYPES[".html"], html.encode("utf-8"), NO_CACHE))

    done = graph | set(lang_files) | set(styles) | {"index.html"}
    for f in files:
        if f not in done:
            out.append(_asset("/" + f, _type(f), _bytes(root, f), SHELL_MAX_AGE))
    out.sort(key=lambda a: a["path"])
    for a in out:
        del a["digest"]
    return out, fp
