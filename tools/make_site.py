"""Builds the GitHub Pages guides from Markdown, and makes sure every page's navigation links to them:
docs/user-guide.html (how to use the editor) from docs/USER_GUIDE.md, and
docs/runtime-guide.html (the runtime user guide) from docs/runtimes/USER_GUIDE.md,
and docs/play.html, the player that opens File > Share Link addresses (web runtime inlined from runtimes/web).

Run after editing a guide:  python tools/make_site.py
The page shell (head, nav, footer) is taken from docs/runtimes.html, so the guide matches the rest of the site.
A small Markdown converter is included (headings, paragraphs, lists, tables, code blocks, quotes, inline code,
bold, italic, links), enough for the guides; no extra Python packages are needed.
"""
import html, os, re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "docs")
GH = "https://github.com/Divyash93/Osteon2D"
# (Markdown source, page, page title, description, nav label, the nav link it goes after)
GUIDES = [
    ("docs/USER_GUIDE.md", "user-guide.html", "User guide", "How to use Osteon2D: import art, rig, animate, export and play it in your game.",
     "User guide", "getting-started.html"),
    ("docs/runtimes/USER_GUIDE.md", "runtime-guide.html", "Runtime guide", "Step-by-step guide to playing Osteon2D animations in Godot, Unity, web pages and C / C++.",
     "Runtime guide", "runtimes.html"),
]
SRC_DIR = "docs/runtimes"   # the folder of the guide being converted; repository-relative links are resolved from it


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", re.sub(r"<[^>]+>", "", text).lower()).strip("-")


def fix_link(url):
    # Repository-relative links in the guide point at GitHub; absolute links stay as they are.
    if re.match(r"^[a-z]+://", url) or url.startswith("#") or url.startswith("mailto:"):
        return url
    path = os.path.normpath(os.path.join(SRC_DIR, url)).replace("\\", "/")
    kind = "blob" if os.path.isfile(os.path.join(ROOT, path.split("#")[0])) or os.path.splitext(path)[1] else "tree"
    return f"{GH}/{kind}/main/{path}"


def inline(text):
    # Links first, so link text may itself contain `code`.
    m = re.search(r"\[([^\]]+)\]\(([^)\s]+)\)", text)
    if m:
        return inline(text[:m.start()]) + f'<a href="{fix_link(m.group(2))}">{inline(m.group(1))}</a>' + inline(text[m.end():])
    m = re.search(r"\*\*(.+?)\*\*", text)   # bold may wrap `code` too
    if m:
        return inline(text[:m.start()]) + "<b>" + inline(m.group(1)) + "</b>" + inline(text[m.end():])
    parts = re.split(r"(`[^`]+`)", text)
    out = []
    for p in parts:
        if p.startswith("`") and p.endswith("`") and len(p) > 1:
            out.append("<code>" + html.escape(p[1:-1]) + "</code>")
            continue
        p = html.escape(p, quote=False)
        p = re.sub(r"&lt;(https?://[^&\s]+)&gt;", lambda m: f'<a href="{m.group(1)}">{m.group(1)}</a>', p)
        p = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", lambda m: f'<a href="{fix_link(m.group(2))}">{m.group(1)}</a>', p)
        p = re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", p)
        p = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<i>\1</i>", p)
        out.append(p)
    return "".join(out)


def table(rows):
    cells = [[c.strip() for c in r.strip().strip("|").split("|")] for r in rows]
    head, body = cells[0], [r for r in cells[2:]]
    h = "<tr>" + "".join(f"<th>{inline(c)}</th>" for c in head) + "</tr>"
    b = "".join("<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>" for r in body)
    return f"<table>{h}{b}</table>"


def convert(md):
    lines = md.replace("\r\n", "\n").split("\n")
    out, toc, used = [], [], {}
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            lang = line[3:].strip()
            i += 1
            code = []
            while i < len(lines) and not lines[i].startswith("```"):
                code.append(lines[i]); i += 1
            i += 1
            out.append(f'<pre><code class="lang-{lang}">' + html.escape("\n".join(code)) + "</code></pre>")
            continue
        m = re.match(r"^(#{1,4})\s+(.*)", line)
        if m:
            level, text = len(m.group(1)), inline(m.group(2))
            sid = slug(text)
            used[sid] = used.get(sid, 0) + 1
            if used[sid] > 1:
                sid += "-" + str(used[sid])   # e.g. the second "Control it from a script"
            if level == 2:
                toc.append((sid, re.sub(r"<[^>]+>", "", text)))
            out.append(f'<h{level} id="{sid}">{text}</h{level}>')
            i += 1
            continue
        m = re.match(r"^!\[([^\]]*)\]\(([^)\s]+)\)\s*$", line)   # a picture on a line of its own, relative to docs/
        if m:
            out.append(f'<img class="shot" src="{html.escape(m.group(2))}" alt="{html.escape(m.group(1))}">')
            i += 1
            continue
        if line.strip() == "---":
            out.append("<hr>"); i += 1; continue
        if line.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(lines[i]); i += 1
            out.append(table(rows))
            continue
        if line.startswith(">"):
            quote = []
            while i < len(lines) and lines[i].startswith(">"):
                quote.append(lines[i].lstrip(">").strip()); i += 1
            out.append('<p class="warn">' + inline(" ".join(quote)) + "</p>")
            continue
        if re.match(r"^(\d+\.|-)\s", line):
            # A list, possibly with indented sub-items or continuation lines.
            ordered = bool(re.match(r"^\d+\.", line))
            items = []
            while i < len(lines) and (re.match(r"^(\d+\.|-)\s", lines[i]) or (lines[i].startswith("   ") and lines[i].strip())):
                l = lines[i]
                if re.match(r"^(\d+\.|-)\s", l):
                    items.append([re.sub(r"^(\d+\.|-)\s+", "", l), []])
                else:
                    sub = l.strip()
                    if sub.startswith("- "):
                        items[-1][1].append(sub[2:])
                    else:
                        items[-1][0] += " " + sub
                i += 1
            tag = "ol" if ordered else "ul"
            body = ""
            for text, subs in items:
                subhtml = "<ul>" + "".join(f"<li>{inline(s)}</li>" for s in subs) + "</ul>" if subs else ""
                body += f"<li>{inline(text)}{subhtml}</li>"
            out.append(f"<{tag}>{body}</{tag}>")
            continue
        if not line.strip():
            i += 1
            continue
        para = []
        while i < len(lines) and lines[i].strip() and not re.match(r"^(#|\||>|```|---|\d+\.\s|-\s)", lines[i]):
            para.append(lines[i].strip()); i += 1
        out.append("<p>" + inline(" ".join(para)) + "</p>")
    return "\n".join(out), toc


def build(src, out_name, title, desc):
    global SRC_DIR
    SRC_DIR = os.path.dirname(src)
    md = open(os.path.join(ROOT, src), encoding="utf-8").read()
    body, toc = convert(md)
    shell = open(os.path.join(DOCS, "runtimes.html"), encoding="utf-8").read()
    # The shell: everything up to the content wrapper after the nav, and the footer onward.
    nav_end = shell.index("</nav>") + len("</nav>")
    start = shell[: nav_end] + '<div class="wrap">'
    foot = shell[shell.index("<footer>"):]
    start = start.replace("<title>Runtimes - Osteon2D</title>", f"<title>{title} - Osteon2D</title>")
    start = re.sub(r'<meta name="description" content="[^"]*">', f'<meta name="description" content="{html.escape(desc)}">', start)
    toc_html = '<p class="toc">' + " &middot; ".join(f'<a href="#{s}">{html.escape(t)}</a>' for s, t in toc) + "</p>"
    edit = f'<p style="color:var(--mute);font-size:14px">This page is built from <a href="{GH}/blob/main/{src}">{src}</a>.</p>'
    # Put the table of contents right after the title.
    first_h1 = body.index("</h1>") + len("</h1>")
    page = start + body[:first_h1] + toc_html + body[first_h1:] + edit + foot
    out = os.path.join(DOCS, out_name)
    open(out, "w", encoding="utf-8").write(page)
    print("wrote", out, len(page), "bytes;", len(toc), "sections")


def fix_nav():
    # Every page links to each guide, right after the page named in GUIDES; the current page is marked.
    for name in os.listdir(DOCS):
        if not name.endswith(".html"):
            continue
        p = os.path.join(DOCS, name)
        s = open(p, encoding="utf-8").read()
        for _, page, _, _, label, after in GUIDES:
            link = f'<a href="{page}">{label}</a>'
            s = s.replace(f'<a href="{page}" class="cur">{label}</a>', link)
            if link not in s:
                s = re.sub(rf'(<a href="{re.escape(after)}"( class="cur")?>[^<]*</a>)', lambda m: m.group(1) + link, s, count=1)
            if name == page:
                s = s.replace(' class="cur"', "").replace(link, f'<a href="{page}" class="cur">{label}</a>')
        open(p, "w", encoding="utf-8").write(s)


PLAYER_STYLE = """
html, body { margin: 0; height: 100%; overflow: hidden; font: 13px system-ui, "Segoe UI", sans-serif; color: #e6e6e6; background: #1c1d21; }
canvas { position: fixed; inset: 0; width: 100%; height: 100%; display: block; }
body.controls canvas { bottom: 64px; height: auto; }
#bar { position: fixed; left: 50%; bottom: 14px; transform: translateX(-50%); display: flex; gap: 8px; align-items: center;
       padding: 8px 10px; background: rgba(28, 29, 33, .85); border: 1px solid #34363d; border-radius: 10px; }
#bar[hidden], #bar [hidden] { display: none; }
#bar select, #bar button { background: #1f2025; color: #e6e6e6; border: 1px solid #34363d; border-radius: 6px; padding: 5px 8px; font: inherit; }
#bar select:hover { border-color: #2f81f7; }
#bar button { background: #2f81f7; border-color: #2f81f7; color: #fff; font-weight: 600; min-width: 64px; cursor: pointer; }
#bar a { color: #8b949e; font-size: 11px; text-decoration: none; margin-left: 4px; }
#bar a:hover { color: #2f81f7; }
#msg { position: fixed; inset: 0; display: none; align-items: center; justify-content: center; padding: 24px; text-align: center; line-height: 1.6; }
#msg a { color: #2f81f7; }
"""

PLAYER_BODY = """<canvas id="osteon"></canvas>
<div id="bar" hidden>
  <select id="anim" title="Animation"></select>
  <select id="skin" title="Skin"></select>
  <button id="play">Pause</button>
  <a href="./" target="_blank" rel="noopener">Made with Osteon2D</a>
</div>
<div id="msg"></div>
"""

# The data after "#o1." is base64url of raw DEFLATE: "OSL1", the manifest length (uint32 LE), the manifest JSON, then
# per page a JPEG (colour) and an alpha mask (w*h bytes, none when opaque). See src/editor/ShareLink.h.
PLAYER_BOOT = """
function show(text, isError) {
  var d = document.getElementById("msg");
  d.innerHTML = text;
  d.style.color = isError ? "#ff6b6b" : "#c9d1d9";
  d.style.display = "flex";
}
function fromBase64Url(s) {
  s = s.replace(/-/g, "+").replace(/_/g, "/");
  while (s.length % 4) s += "=";
  var bin = atob(s), out = new Uint8Array(bin.length);
  for (var i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}
async function inflate(bytes) {
  var stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}
async function pageImage(p, jpeg, alpha) {
  var bmp = await createImageBitmap(new Blob([jpeg], { type: "image/jpeg" }));
  var c = document.createElement("canvas");
  c.width = p.w; c.height = p.h;
  var g = c.getContext("2d");
  g.drawImage(bmp, 0, 0);
  if (alpha.length) {
    var img = g.getImageData(0, 0, p.w, p.h), d = img.data;
    for (var i = 0; i < alpha.length; i++) d[i * 4 + 3] = alpha[i];
    g.putImageData(img, 0, 0);
  }
  return c;
}
async function start() {
  var hash = location.hash;
  if (hash.indexOf("#o1.") !== 0) {
    show('This page plays animations shared from <a href="./">Osteon2D</a> with File &gt; Share Link.<br>Open the whole link you were sent.', false);
    return;
  }
  if (typeof DecompressionStream === "undefined") throw new Error("this browser is too old; try a current Chrome, Edge, Firefox or Safari");
  var data;
  try { data = await inflate(fromBase64Url(hash.slice(4))); }
  catch (e) { throw new Error("the link is incomplete or damaged; copy the whole link again"); }
  if (data.length < 8 || String.fromCharCode(data[0], data[1], data[2], data[3]) !== "OSL1") throw new Error("this is not an Osteon2D share link");
  var n = new DataView(data.buffer, data.byteOffset, data.byteLength).getUint32(4, true);
  var m = JSON.parse(new TextDecoder().decode(data.subarray(8, 8 + n)));
  var pos = 8 + n, images = {};
  for (var i = 0; i < m.pages.length; i++) {
    var p = m.pages[i];
    var jpeg = data.subarray(pos, pos + p.jpeg); pos += p.jpeg;
    var alpha = data.subarray(pos, pos + p.alpha); pos += p.alpha;
    images[p.file] = await pageImage(p, jpeg, alpha);
  }
  var o = m.options || {};
  document.title = o.title || "Osteon2D animation";
  document.body.style.background = o.background || "#1c1d21";
  if (o.controls) document.body.classList.add("controls");
  var p = await Player.fromData(document.getElementById("osteon"), m.skeleton, m.atlas, images,
      { animation: o.animation || undefined, skin: o.skin || undefined, loop: o.loop !== false, background: "transparent" });
  window.osteonPlayer = p;
  if (!o.controls) return;
  var anim = document.getElementById("anim"), skin = document.getElementById("skin"), play = document.getElementById("play");
  function fill(sel, names, current) {
    names.forEach(function (n) { var e = document.createElement("option"); e.textContent = n; e.selected = n === current; sel.appendChild(e); });
    sel.hidden = names.length < 2;
  }
  fill(anim, p.animations, p.animation);
  fill(skin, p.skins, p.skins[p.skeleton.skin]);
  anim.onchange = function () { p.setAnimation(anim.value, o.loop !== false); };
  skin.onchange = function () { p.setSkin(skin.value); };
  function toggle() { p.paused = !p.paused; play.textContent = p.paused ? "Play" : "Pause"; }
  play.onclick = toggle;
  window.addEventListener("keydown", function (e) { if (e.code === "Space") { e.preventDefault(); toggle(); } });
  setInterval(function () { if (p.animation && anim.value !== p.animation) anim.value = p.animation; }, 250);
  document.getElementById("bar").hidden = false;
}
start().catch(function (e) { show(html("This animation cannot be shown: " + (e && e.message || e)), true); });
window.addEventListener("hashchange", function () { location.reload(); });
function html(t) { var d = document.createElement("div"); d.textContent = t; return d.innerHTML; }
"""


def modules_to_script(paths):
    # The same joining as modulesToScript in src/editor/WebExport.cpp: imports dropped, "export " removed.
    out = []
    for path in paths:
        for line in open(os.path.join(ROOT, path), encoding="utf-8").read().splitlines():
            if line.startswith("import "):
                continue
            if line.startswith("export "):
                line = line[7:]
            out.append(line)
    return re.sub(r"</(script)", r"<\\/\1", "\n".join(out) + "\n", flags=re.I)


def build_player():
    runtime = modules_to_script(["runtimes/web/osteon.js", "runtimes/web/osteon-webgl.js"])
    page = ('<!DOCTYPE html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n'
            '<meta name="viewport" content="width=device-width, initial-scale=1">\n'
            '<meta name="robots" content="noindex">\n<title>Osteon2D animation</title>\n'
            f"<style>{PLAYER_STYLE}</style>\n</head>\n<body>\n{PLAYER_BODY}"
            '<script>\n// Osteon2D web runtime (Osteon 2D Community License 1.0)\n(function () {\n"use strict";\n'
            f"{runtime}{PLAYER_BOOT}}})();\n</script>\n</body>\n</html>\n")
    out = os.path.join(DOCS, "play.html")
    open(out, "w", encoding="utf-8", newline="\n").write(page)
    print("wrote", out, len(page), "bytes")


def main():
    for src, page, title, desc, _, _ in GUIDES:
        build(src, page, title, desc)
    build_player()
    fix_nav()


if __name__ == "__main__":
    main()
