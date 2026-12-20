#!/usr/bin/env python3
"""
Build MANUAL.pdf, the manual that ships in the emu app folder. A standalone
booklet in the BENCO house style, as BENCO Themes' guide is: THE FLOOR's look
from BENCmag's floor/house.py, not its masthead.

    bash apps/emu-src/manual/figures.sh     # screenshots (once, or when the app changes)
    python3 apps/emu-src/manual/build.py    # -> apps/game/emu/MANUAL.pdf

Words live in words.py; this file is layout. Needs BENCmag beside this repo
(or $BENCMAG), and the BENCO design system: BENCsite beside BENCmag, or
$BENCSITE (any checkout holding benco-design-system/, such as kde/), for the
fonts, brand files and the headless Chromium that prints the PDF.
"""
import os
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
MAG = pathlib.Path(os.environ.get('BENCMAG', HERE.parents[3] / 'BENCmag'))
OUT = pathlib.Path(os.environ.get('MANUAL_OUT', HERE.parents[1] / 'game/emu/MANUAL.pdf'))
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(MAG))
import words as W  # noqa: E402
from floor import house as H  # noqa: E402
from floor.house import cards, copy2, e, filed, sidebox, table  # noqa: E402

CSS = H.CSS + H.FEATURE_CSS + r'''
pre.tree { margin: 0; background: var(--panel); border: 1px solid var(--border); border-radius: 3px; padding: 0.12in 0.16in;
  font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace; font-size: 8.1pt; line-height: 1.45; color: var(--dim2); white-space: pre; }
pre.tree b { color: var(--phos); font-weight: normal; }
.cap { font-size: 8.3pt; line-height: 1.35; color: var(--dim2); margin-top: 0.06in; }
figure img.px { image-rendering: pixelated; }
.screen { border: 3px solid #2a3a1e; border-radius: 4px; box-shadow: 0 0 0 1px #000; }
table.t td:first-child { white-space: nowrap; }
table.t.dirs td:first-child, table.t.code td:first-child { font-family: 'IBM Plex Mono', 'DejaVu Sans Mono', monospace;
  font-size: 8pt; color: var(--green); line-height: 1.3; }
table.t.wrap td:first-child { white-space: normal; width: 1.75in; }
table.t.sys td:first-child { color: var(--amber); width: 0.9in; }
table.t.sys td:nth-child(2) { color: var(--phos); width: 1.55in; }
table.t.keys3 td:first-child { width: 1.1in; }
table.t td:not(:first-child) { font-size: 9pt; line-height: 1.32; }
.roomy .copy2 { font-size: 10.2pt; line-height: 1.5; }
.roomy table.t td:not(:first-child) { font-size: 10pt; line-height: 1.4; }
.roomy .sidebox { font-size: 10.4pt; line-height: 1.5; }
.roomy .sidebox p { margin: 0 0 0.12in; }
.roomy .cards .card { font-size: 8.9pt; line-height: 1.38; }
.roomy pre.tree { font-size: 9.2pt; }
.roomy .cap, .roomy figcaption { font-size: 8.8pt; }
/* cover */
.cover .hero { position: absolute; left: 0.55in; top: 4.1in; width: 4.1in; }
.cover .hero img { width: 100%; display: block; border: 0.09in solid #1a2213; border-radius: 0.12in; box-shadow: 0 0 30px rgba(120,185,70,0.25);
  image-rendering: pixelated; }
.cover .hero .cp { font-family: 'Press Start 2P', monospace; font-size: 6pt; color: var(--dim2); margin-top: 0.1in; }
.cover .triy { position: absolute; right: 0.1in; top: 3.55in; width: 3.9in; }
.back .flag { top: 2.4in; }
.kit { position: absolute; left: 0.55in; width: 3.75in; bottom: 0.6in; display: flex; flex-direction: column; gap: 0.15in; }
.kit .sidebox p { margin: 0 0 0.05in; }
table.t.keys td:first-child { font-size: 11pt; width: 1.15in; white-space: nowrap; }
.deskpic { position: absolute; right: 1.05in; bottom: 0.85in; width: 2.4in; opacity: 0.95; }
'''


def header(n):
    return H.header(n, W.RUNHEAD)


def page(n, inner, cls=''):
    return H.page(header(n), inner, cls)


def top(d):
    return H.top(d['kicker'], d['title'], d['lede'])


def fig(pair, style=''):
    return f'<figure style="{style}"><img class="px screen" src="{pair[0]}"><figcaption>{pair[1]}</figcaption></figure>'


def foot(note):
    return f'<div class="push">{filed(note)}</div>'


def col(*parts, width=None):
    w = f'width:{width};flex:none' if width else 'flex:1'
    return f'<div style="{w};display:flex;flex-direction:column;gap:0.14in">' + ''.join(parts) + '</div>'


def row(*parts):
    return '<div class="row">' + ''.join(parts) + '</div>'


# ---------------------------------------------------------------- pages
def cover():
    lines = ''.join(f'<div class="line"><b>{e(a)}</b><span>{e(b)}</span></div>' for a, b in W.COVER_LINES)
    return f'''<section class="page cover">
<img class="wall" src="{H.brand('benco_wallpaper_pattern.svg')}" style="opacity:0.22"><div class="shade"></div>
{H.masthead(W.TITLE, W.LINE_L, W.LINE_R, W.SUB)}
<div class="hero"><img src="figures/shots/systems.png"><div class="cp">EMU, ON A CAANOO</div></div>
<img class="triy" src="renders/rtriy_0.png">
<div class="lines">{lines}</div>
</section>'''


def contents(pages):
    need = ''.join(f'<p>&middot; {t}</p>' for t in W.NEED)
    extra = (f'<div class="kit">{sidebox(W.NEED_TITLE, [need])}'
             f'<div class="sidebox"><h4>{W.KEYS_TITLE}</h4>{table(["press", "to"], W.KEYS, "t keys")}</div></div>'
             f'<img class="deskpic" src="renders/rtriy_0.png">')
    return H.contents(header(2), pages, W.LETTER, W.LETTER_SIGN).replace('</section>', extra + '</section>')


def where(n):
    d = W.WHERE
    return page(n, top(d) + row(f'<pre class="tree" style="width:3.55in;flex:none">{d["tree"]}</pre>',
                                col(copy2(d['body'], 'column-count:1')))
                + table(d['table_head'], d['table'], 't dirs') + foot(d['note']), 'roomy')


def lists(n):
    d = W.LISTS
    return page(n, top(d) + row(fig(d['fig_sys'], 'flex:1'), fig(d['fig_list'], 'flex:1'))
                + row(col(table(d['keys_head'], d['keys'], 't keys3'), width='4.1in'), col(copy2(d['body'], 'column-count:1')))
                + foot(d['note']), 'roomy')


def pictures(n):
    d = W.PICTURES
    return page(n, top(d) + row(fig(d['fig_shots'], 'flex:1'), fig(d['fig_boxes'], 'flex:1'))
                + row(fig(d['fig_photos'], 'width:2.4in;flex:none'), col(table(d['keys_head'], d['keys'], 't keys3')))
                + copy2(d['body'])
                + foot(d['note']))


def menu(n):
    d = W.MENU
    return page(n, top(d) + row(col(fig(d['fig']), copy2(d['body'], 'column-count:1'), width='3.2in'),
                                col(table(d['rows_head'], d['rows'])))
                + foot(d['note']), 'roomy')


def common(n):
    d = W.COMMON
    return page(n, top(d) + cards(d['cards'], 4)
                + row(fig(d["fig"], "width:2.2in;flex:none"), col(copy2(d['body'], 'column-count:1')))
                + foot(d['note']))


def systems(n):
    d = W.SYSTEMS
    return page(n, top(d) + table(d['rows_head'], d['rows'], 't sys') + copy2(d['body']) + foot(d['note']))


def ps1(n):
    d = W.PS1
    return page(n, top(d) + row(col(fig(d['fig']), fig(d['fig_game']), width='2.6in'),
                                col(table(d['rows_head'], d['rows'])))
                + copy2(d['body']) + foot(d['note']))


def doom(n):
    d = W.DOOM
    return page(n, top(d) + row(col(sidebox(d['doom_title'], d['doom'])), col(sidebox(d['cave_title'], d['cave'])))
                + foot(d['note']), 'roomy')


def slow(n):
    d = W.SLOW
    return page(n, top(d) + table(d['rows_head'], d['rows'], 't wrap')
                + row(col(sidebox(d['logs_title'], d['logs'])), col(sidebox(d['one_title'], d['one']), width='2.6in'))
                + foot(d['note']))


def back():
    return f'''<section class="page back">
<img class="flag" src="{H.brand('benco_flag.svg')}">
<div class="slogan">{W.SLOGAN}</div>
<div class="small">{W.BACK_SMALL}</div></section>'''


def build():
    feats = [where, lists, pictures, menu, common, systems, ps1, doom, slow]
    pages = [(3 + i, t, s) for i, (t, s) in enumerate(W.CONTENTS)]
    out = [cover(), contents(pages)] + [f(3 + i) for i, f in enumerate(feats)] + [back()]
    (HERE / 'manual.html').write_text(H.document('BENCO Emulators: the manual', CSS, out))
    return len(out)


if __name__ == '__main__':
    n = build()
    H.print_pdf(HERE / 'manual.html', OUT)
    print(f'{n} pages -> {OUT}')
