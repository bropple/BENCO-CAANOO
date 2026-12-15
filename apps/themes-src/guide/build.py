#!/usr/bin/env python3
"""
Build GUIDE.pdf, the theme-making guide that ships in the BENCO Themes app
folder. A standalone booklet in the BENCO house style: it borrows THE FLOOR's
look from BENCmag's floor/house.py, not its masthead.

    python3 apps/themes-src/guide/figures.sh   # pictures (once, or when the app changes)
    python3 apps/themes-src/guide/build.py     # -> apps/apps/bencothemes/GUIDE.pdf

Words live in words.py; this file is layout. Needs BENCmag beside this repo
(or $BENCMAG), and BENCsite beside that, for the fonts, brand files and the
headless Chromium that prints the PDF.
"""
import os
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
MAG = pathlib.Path(os.environ.get('BENCMAG', HERE.parents[3] / 'BENCmag'))
OUT = HERE.parents[1] / 'apps/bencothemes/GUIDE.pdf'
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(MAG))
import words as W  # noqa: E402
from floor import house as H  # noqa: E402
from floor.house import copy2, e, filed, sidebox, table  # noqa: E402

SIZES = {}
for line in (HERE / 'figures/stock/sizes.txt').read_text().splitlines():
    name, wh, anim, alpha = line.split()
    SIZES[name] = (wh.replace('x', '&times;'), anim == 'anim', alpha == 'alpha')

CSS = H.CSS + H.FEATURE_CSS + r'''
.steps { display: flex; flex-direction: column; gap: 0.09in; }
.steps .st { display: grid; grid-template-columns: 0.42in 1fr; gap: 0.1in; align-items: start; }
.steps .st .k { font-family: 'Press Start 2P', monospace; font-size: 9pt; color: #0c1408; background: var(--green); border-radius: 3px; text-align: center; padding: 0.06in 0; }
.steps .st .h { font-family: 'VT323', monospace; font-size: 18pt; line-height: 0.9; color: var(--phos); }
.steps .st .d { font-size: 8.8pt; color: var(--dim2); line-height: 1.35; margin-top: 0.03in; }
pre.tree { margin: 0; background: var(--panel); border: 1px solid var(--border); border-radius: 3px; padding: 0.12in 0.16in;
  font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8.1pt; line-height: 1.45; color: var(--dim2); white-space: pre; }
pre.tree b { color: var(--phos); font-weight: normal; }
pre.tree i { color: var(--amber); font-style: normal; font-family: inherit; font-size: 1em; }
pre.ini { margin: 0; background: #070b05; border: 1px solid var(--green-edge); border-left: 3px solid var(--green); border-radius: 3px;
  padding: 0.12in 0.16in; font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8.2pt; line-height: 1.5; color: var(--phos); }
.cap { font-size: 8.3pt; line-height: 1.35; color: var(--dim2); margin-top: 0.06in; }
.fp figure img.px, .plate img { image-rendering: pixelated; }
.plates { display: grid; gap: 0.12in; }
.plate { background: var(--panel); border: 1px solid var(--border); border-radius: 3px; padding: 0.08in; font-size: 8.2pt; line-height: 1.33; color: var(--dim2); }
.plate .im { height: 0.95in; display: flex; align-items: center; justify-content: center; border-radius: 2px;
  background: repeating-conic-gradient(#1c2716 0 25%, #121a0e 0 50%) 0 0 / 0.1in 0.1in; }
.plate .im img { max-width: 100%; max-height: 100%; }
.plate .nm { font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 7.4pt; color: var(--green); margin-top: 0.07in; word-break: break-all; }
.plate .sz { font-family: 'Press Start 2P', monospace; font-size: 5.4pt; color: var(--phos); margin: 0.04in 0 0.05in; }
.plate .sz .an { color: var(--amber); }
.plate b { color: var(--amber); font-weight: normal; }
.anim { border-left: 3px solid var(--amber); }
.anim h4 { color: var(--amber); }
.anim .files { font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8.4pt; color: var(--phos); line-height: 1.5; }
table.t.log td:first-child { font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8pt; color: var(--amber); line-height: 1.3; }
table.t.ways td:first-child { width: 2.1in; }
table.t.dirs td:first-child { font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8pt; color: var(--green); white-space: nowrap; line-height: 1.3; }
.screen { border: 3px solid #2a3a1e; border-radius: 4px; box-shadow: 0 0 0 1px #000; }
/* cover */
.cover .hero { position: absolute; left: 0.55in; top: 4.1in; width: 4.1in; }
.cover .hero img { width: 100%; display: block; border: 0.09in solid #1a2213; border-radius: 0.12in; box-shadow: 0 0 30px rgba(120,185,70,0.25); }
.cover .hero .cp { font-family: 'Press Start 2P', monospace; font-size: 6pt; color: var(--dim2); margin-top: 0.1in; }
.cover .triy { position: absolute; right: 0.1in; top: 3.55in; width: 3.9in; }
.back .flag { top: 2.4in; }
.kit { position: absolute; left: 0.55in; width: 3.75in; bottom: 0.6in; display: flex; flex-direction: column; gap: 0.15in; }
.kit .sidebox p { margin: 0 0 0.05in; }
table.t.keys td:first-child { font-size: 12pt; width: 1.05in; white-space: nowrap; }
.deskpic { position: absolute; right: 1.05in; bottom: 0.85in; width: 2.4in; opacity: 0.95; }
'''


def header(n):
    return H.header(n, W.RUNHEAD)


def page(n, inner, cls=''):
    return H.page(header(n), inner, cls)


def top(d):
    return H.top(d['kicker'], d['title'], d['lede'])


def fig(pair, style='', cls='px screen'):
    return f'<figure style="{style}"><img class="{cls}" src="{pair[0]}"><figcaption>{pair[1]}</figcaption></figure>'


def steps(items):
    return '<div class="steps">' + ''.join(
        f'<div class="st"><div class="k">{i:02d}</div><div><div class="h">{e(a)}</div><div class="d">{e(b)}</div></div></div>'
        for i, (a, b) in enumerate(items, 1)) + '</div>'


def plates(items, cols, folder='figures/stock'):
    out = []
    for name, text in items:
        wh, anim, _ = SIZES[name]
        tag = f'{wh} PX' + (' &middot; <span class="an">ANIMATED</span>' if anim else '')
        out.append(f'<div class="plate"><div class="im"><img src="{folder}/{name}"></div>'
                   f'<div class="nm">{name}</div><div class="sz">{tag}</div>{text}</div>')
    return f'<div class="plates" style="grid-template-columns:repeat({cols},1fr)">' + ''.join(out) + '</div>'


def foot(note):
    return f'<div class="push">{filed(note)}</div>'


# ---------------------------------------------------------------- pages
def cover():
    lines = ''.join(f'<div class="line"><b>{e(a)}</b><span>{e(b)}</span></div>' for a, b in W.COVER_LINES)
    return f'''<section class="page cover">
<img class="wall" src="{H.brand('benco_wallpaper_pattern.svg')}" style="opacity:0.22"><div class="shade"></div>
{H.masthead(W.TITLE, W.LINE_L, W.LINE_R, W.SUB)}
<div class="hero"><img src="figures/screens/benco.png"><div class="cp">BENCO THEMES, ON A CAANOO</div></div>
<img class="triy" src="renders/rtriy_0.png">
<div class="lines">{lines}</div>
</section>'''


def contents(pages):
    need = ''.join(f'<p>&middot; {e(t)}</p>' for t in W.NEED)
    extra = (f'<div class="kit">{sidebox(W.NEED_TITLE, [need])}'
             f'<div class="sidebox"><h4>{W.KEYS_TITLE}</h4>{table(["press", "to"], W.KEYS, "t keys")}</div></div>'
             f'<img class="deskpic" src="renders/rtriy_0.png">')
    return H.contents(header(2), pages, W.LETTER, W.LETTER_SIGN).replace('</section>', extra + '</section>')


def theme(n):
    d = W.THEME
    right = (f'<div style="width:3.05in;flex:none"><pre class="ini">{d["ini"]}</pre><div class="cap">{d["ini_cap"]}</div></div>')
    return page(n, top(d) + f'<div class="row"><pre class="tree" style="flex:1">{d["tree"]}</pre>{right}</div>'
                + H.cards(d['rules'], 3) + copy2(d['body']) + foot(d['note']))


def stock(n):
    d = W.STOCK
    figs = (f'<div style="width:2.35in;flex:none;display:flex;flex-direction:column;gap:0.12in">'
            f'{fig(d["fig_stock"])}{fig(d["fig_done"])}</div>')
    return page(n, top(d) + f'<div class="row"><div style="flex:1">{steps(d["steps"])}</div>{figs}</div>'
                + table(d['table_head'], d['table'], 't dirs') + foot(d['note']))


def main_menu(n):
    d = W.MAIN
    return page(n, top(d) + plates(d['items'], 3) + copy2(d['body']) + foot(d['note']))


def lists(n):
    d = W.LISTS
    return page(n, top(d) + plates(d['items'], 3) + table(d['colors_head'], d['colors'])
                + copy2(d['body']) + foot(d['note']))


def editing(n):
    d = W.EDIT
    anim = sidebox(d['anim_title'], d['anim'] + [f'<span class="files">{d["anim_files"]}</span>'])
    anim = anim.replace('class="sidebox"', 'class="sidebox anim"')
    return page(n, top(d) + H.cards(d['editors'], 4) + copy2(d['body'])
                + f'<div class="row">{fig(d["fig_alpha"], "width:3.6in;flex:none")}<div style="flex:1">{anim}</div></div>'
                + foot(d['note']))


def card(n):
    d = W.CARD
    return page(n, top(d) + f'<div class="row">{fig(d["fig_tpl"], "flex:1")}{fig(d["fig_benco"], "flex:1")}</div>'
                + f'<div class="row"><div style="flex:1">{copy2(d["body"], "column-count:1")}</div>'
                + f'{fig(d["fig_none"], "width:2.4in;flex:none")}</div>' + foot(d['note']))


def try_it(n):
    d = W.TRY
    return page(n, top(d) + f'<div class="row"><div style="flex:1">{steps(d["steps"])}</div>'
                + f'{fig(d["fig"], "width:2.5in;flex:none")}</div>'
                + f'<div>{table(d["log_head"], d["log"], "t log")}<div class="cap">{d["log_cap"]}</div></div>'
                + sidebox(d['pc_title'], d['pc']) + foot(d['note']))


def wrong(n):
    d = W.WRONG
    return page(n, top(d) + table(['if', 'then'], d['rows'], 't ways')
                + f'<div class="row">{fig(d["fig_safe"], "width:2.9in;flex:none")}'
                + f'<div style="flex:1;display:flex;flex-direction:column;gap:0.15in">{sidebox(d["mem_title"], d["mem"])}'
                + f'{sidebox(d["never_title"], d["never"])}{sidebox(d["remove_title"], d["remove"])}</div></div>' + foot(d['note']))


def back():
    return f'''<section class="page back">
<img class="flag" src="{H.brand('benco_flag.svg')}">
<div class="slogan">{W.SLOGAN}</div>
<div class="small">{W.BACK_SMALL}</div></section>'''


def build():
    feats = [theme, stock, main_menu, lists, editing, card, try_it, wrong]
    pages = [(3 + i, t, s) for i, (t, s) in enumerate(W.CONTENTS)]
    out = [cover(), contents(pages)] + [f(3 + i) for i, f in enumerate(feats)] + [back()]
    (HERE / 'guide.html').write_text(H.document('BENCO Themes: make your own', CSS, out))
    return len(out)


if __name__ == '__main__':
    n = build()
    H.print_pdf(HERE / 'guide.html', OUT)
    print(f'{n} pages -> {OUT}')
