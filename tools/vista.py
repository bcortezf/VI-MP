# Top-view test (autotest.ps1 -Vista): from a run's vista-NNNN.jpg frames, pista.csv and vimp.log, makes
#   vista.gif          the run animated: the game's frame on the left, on the right a map drawn from the
#                      positions (player yellow, copy cyan, red line from the copy to where it should be)
#   trayectorias.png   whole paths on the map, one panel per part: player yellow, copy cyan, where the copy should
#                      be white, red lines from the copy to that spot every 1 s
#   tramos.txt         per part: error, lag, speed and gait (from the "autotest: part" lines of vimp.log)
# Usage: python tools\vista.py runs\autotest\<run>
import sys, os, glob, csv, re
from PIL import Image, ImageDraw

d = sys.argv[1]
# Frame number -> file (frames covered by another window are moved out by autotest.ps1 or by hand: skipped).
frames = {int(re.search(r'vista-(\d+)', os.path.basename(x)).group(1)) - 1: x for x in glob.glob(os.path.join(d, 'vista-[0-9]*.jpg'))}
rows = [r for r in csv.DictReader(open(os.path.join(d, 'pista.csv'))) if int(r['part']) >= 0]
fcsv = os.path.join(d, 'vista-cuadros.csv')
fparts = []
ftimes = []   # game time of the track row shown in the caption (vimp-tramo.txt "... @t_ms"), when there
fwin = []     # window size per frame
if os.path.exists(fcsv):
    for line in open(fcsv, encoding='utf-8', errors='replace'):
        c = line.rstrip('\n').split(',', 6)
        m = re.match(r'(\d+)', c[6]) if len(c) > 6 else None
        fparts.append(int(m.group(1)) if m else -1)
        t = re.search(r'@(\d+)', c[6]) if len(c) > 6 else None
        ftimes.append(int(t.group(1)) if t else None)
        fwin.append((int(c[4]), int(c[5])) if len(c) > 5 else None)
names = {}
partlines = []
log = os.path.join(d, 'vimp.log')
if os.path.exists(log):
    for line in open(log, encoding='utf-8', errors='replace'):
        if 'autotest: part' in line:
            partlines.append(line)
            m = re.search(r"autotest: part '([^']+)'", line)
            if m: names[len(names)] = m.group(1)

def f(r, k): return float(r[k])

# Map: 40 x 40 m around the camera point, north up.
S = 300
cx, cy = (f(rows[0], 'cam_x'), f(rows[0], 'cam_y')) if rows else (0, 0)
ppm = S / 40.0
def mp(x, y): return (S / 2 + (x - cx) * ppm, S / 2 - (y - cy) * ppm)

def base(title):
    im = Image.new('RGB', (S, S), (24, 28, 32))
    dr = ImageDraw.Draw(im)
    for m in range(-20, 21, 5):
        c = (60, 66, 72) if m else (90, 96, 102)
        dr.line([mp(cx + m, cy - 20), mp(cx + m, cy + 20)], fill=c)
        dr.line([mp(cx - 20, cy + m), mp(cx + 20, cy + m)], fill=c)
    dr.text((6, 4), title, fill=(255, 255, 255))
    dr.text((S - 110, S - 16), 'norte arriba, 5 m', fill=(150, 150, 150))
    return im, dr

# Rows per part, to match frames to rows (game clock vs wall clock): same fraction of the way through the part.
byPart = {}
for r in rows: byPart.setdefault(int(r['part']), []).append(r)

# 1. GIF
if frames and rows:
    framesByPart = {}
    for i, p in enumerate(fparts): framesByPart.setdefault(p, []).append(i)
    out = []
    step = 5
    for i in range(0, len(fparts), step):
        if i not in frames: continue
        p = fparts[i] if i < len(fparts) else -1
        pr = byPart.get(p)
        if not pr or p not in framesByPart: continue
        if i < len(ftimes) and ftimes[i] is not None:
            j = min(range(len(pr)), key=lambda q: abs(int(pr[q]['t_ms']) - ftimes[i]))
        else:
            fi = framesByPart[p]
            k = fi.index(i) / max(1, len(fi) - 1)
            j = min(len(pr) - 1, int(k * (len(pr) - 1)))
        cur = pr[j]
        mapim, dr = base(f'{p} {names.get(p, "")}')
        trail = pr[max(0, j - 30):j + 1]
        if len(trail) > 1:
            dr.line([mp(f(t, 'me_x'), f(t, 'me_y')) for t in trail], fill=(255, 220, 0), width=2)
            ct = [t for t in trail if f(t, 'copy_x') != 0]
            if len(ct) > 1: dr.line([mp(f(t, 'copy_x'), f(t, 'copy_y')) for t in ct], fill=(0, 230, 255), width=2)
        a = mp(f(cur, 'me_x'), f(cur, 'me_y'))
        dr.ellipse([a[0] - 5, a[1] - 5, a[0] + 5, a[1] + 5], fill=(255, 220, 0))
        if f(cur, 'copy_x') != 0:
            b = mp(f(cur, 'copy_x'), f(cur, 'copy_y'))
            dr.ellipse([b[0] - 5, b[1] - 5, b[0] + 5, b[1] + 5], fill=(0, 230, 255))
            if f(cur, 'want_x') != 0:
                w = mp(f(cur, 'want_x'), f(cur, 'want_y'))
                dr.ellipse([w[0] - 3, w[1] - 3, w[0] + 3, w[1] + 3], outline=(255, 255, 255))
                dr.line([b, w], fill=(255, 40, 40), width=2)
        game = Image.open(frames[i]).convert('RGB')
        game = game.resize((S * game.width // game.height, S))
        both = Image.new('RGB', (game.width + S, S))
        both.paste(game, (0, 0)); both.paste(mapim, (game.width, 0))
        out.append(both.convert('P', palette=Image.ADAPTIVE, colors=64))
    if out:
        g = os.path.join(d, 'vista.gif')
        out[0].save(g, save_all=True, append_images=out[1:], duration=100 * step, loop=0, optimize=True)
        print(f'vista.gif: {len(out)} frames (1 in {step} of {len(frames)}), {os.path.getsize(g) // 1024} KB')

# 2. Whole paths, one panel per part.
if rows:
    parts = sorted(byPart)
    cols = 4
    sheet = Image.new('RGB', (cols * S, ((len(parts) + cols - 1) // cols) * S), (0, 0, 0))
    for n, p in enumerate(parts):
        im, dr = base(f'{p} {names.get(p, "")}')
        pr = byPart[p]
        wa = [mp(f(r, 'want_x'), f(r, 'want_y')) for r in pr if f(r, 'want_x') != 0]
        me = [mp(f(r, 'me_x'), f(r, 'me_y')) for r in pr]
        co = [mp(f(r, 'copy_x'), f(r, 'copy_y')) for r in pr if f(r, 'copy_x') != 0]
        if len(wa) > 1: dr.line(wa, fill=(255, 255, 255), width=1)
        if len(me) > 1: dr.line(me, fill=(255, 220, 0), width=2)
        if len(co) > 1: dr.line(co, fill=(0, 230, 255), width=2)
        for i, r in enumerate(pr):
            if i % 10 or f(r, 'copy_x') == 0 or f(r, 'want_x') == 0: continue
            dr.line([mp(f(r, 'copy_x'), f(r, 'copy_y')), mp(f(r, 'want_x'), f(r, 'want_y'))], fill=(255, 40, 40), width=2)
        sheet.paste(im, ((n % cols) * S, (n // cols) * S))
    sheet.save(os.path.join(d, 'trayectorias.png'))
    print(f'trayectorias.png: {len(parts)} parts, {len(rows)} points')

# 3. Table per part
if partlines:
    out = ['part | off avg | lag | speed | gait by speed']
    for line in partlines:
        m = re.search(r"autotest: part '([^']+)'.*?mirror off avg ([0-9.]+) m.*?along the motion ([-+0-9.]+) m, speed ([0-9]+)%.*?by speed ([0-9]+)%", line)
        if m:
            out.append(f'{m.group(1)} | {m.group(2)} m | {m.group(3)} m | {m.group(4)} % | {m.group(5)} %')
    open(os.path.join(d, 'tramos.txt'), 'w', encoding='utf-8').write('\n'.join(out) + '\n')
    print('tramos.txt:', len(out) - 1, 'tramos')

# 4. Paths over a real top-view frame (the game's script camera, straight down, fov 60), when the run had it:
# world to picture is linear: the game area of the window (borders guessed: 8 px sides, 31 px title bar).
if frames and rows and fwin and fwin[-1]:
    import math
    pick = None
    last = [i for i in range(len(fparts)) if fparts[i] == max(byPart) and i in frames]
    if not last: last = [i for i in range(len(fparts)) if fparts[i] >= 1 and i in frames][-1:]
    if last: pick = last[len(last) // 3]  # early in the last (standing) part: the top camera is off at the end
    if pick is not None:
        im = Image.open(frames[pick]).convert('RGB')
        W, H = im.size
        ww, wh = fwin[pick]
        k = W / ww
        left, top, cw, ch = 8 * k, 31 * k, (ww - 16) * k, (wh - 39) * k
        h = f(rows[-1], 'cam_h')
        pp = (ch / 2) / (h * math.tan(math.radians(30)))
        def gp(x, y): return (left + cw / 2 + (x - cx) * pp, top + ch / 2 - (y - cy) * pp)
        dr = ImageDraw.Draw(im)
        me = [gp(f(r, 'me_x'), f(r, 'me_y')) for r in rows]
        co = [gp(f(r, 'copy_x'), f(r, 'copy_y')) for r in rows if f(r, 'copy_x') != 0]
        dr.line(me, fill=(255, 220, 0), width=2)
        if len(co) > 1: dr.line(co, fill=(0, 230, 255), width=2)
        for n, r in enumerate(rows):
            if n % 20 or f(r, 'copy_x') == 0: continue
            dr.line([gp(f(r, 'me_x'), f(r, 'me_y')), gp(f(r, 'copy_x'), f(r, 'copy_y'))], fill=(255, 40, 40), width=1)
        im.save(os.path.join(d, 'trayectorias-juego.png'))
        print(f'trayectorias-juego.png: over frame {pick + 1}, {pp:.1f} px per metre')
