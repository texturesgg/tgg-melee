# coverage.py [--until RESULTS]... <file.slp>...: what each replay exercises, one line per replay:
# its name, then its features, space-separated. Read from what the console recorded, so no game
# run is needed. --until takes sweep results (results.txt): a replay that differs there counts
# only the frames before it does, which are all a check of it can cover.
#   ch:<character>        a character played (external id), cpu:<character> as a CPU
#   ft:<fighter>          a fighter that ran (internal id: Nana, Sheik and Zelda count)
#   act:<fighter>:<state> an action state a fighter entered
#   it:<type>             an item, projectile or effect item that existed
#   its:<type>:<state>    an item state
#   st:<stage>            the stage
#   ps:<type>:<step>      a Pokémon Stadium transformation step (Slippi 3.18 and later)
#   fod, whispy           Fountain of Dreams platform and Whispy blow events
#   rule:<mod>            a rule mod the console ran (rules.py)
#   ver:<major.minor>     the Slippi version, which changes what the replay check reads
#   zelda-sheik           both of them ran in one game (a transformation)
#   players:<n>, items, teams, long (a match over 5 minutes), death
import os, re, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))


FIRST_FRAME = -123
until = {}


def features(path, stop):
    d = open(path, 'rb').read()
    end = len(d)
    if len(d) >= 15:
        raw = struct.unpack('>I', d[11:15])[0]
        if raw != 0:
            end = min(end, 15 + raw)
    at = 15
    sizes = {}
    if at + 1 < end:
        n = d[at + 1]
        for i in range(0, n - 1, 3):
            if at + 5 + i <= end:
                sizes[d[at + 2 + i]] = struct.unpack('>H', d[at + 3 + i:at + 5 + i])[0]
        at += 1 + n
    f = set()
    last = 0
    stocks = {}
    while at < end:
        c = d[at]
        s = sizes.get(c)
        if s is None or at + 1 + s > end:
            break
        e = d[at:at + 1 + s]
        if c in (0x38, 0x3B, 0x3F, 0x40, 0x41) and struct.unpack('>i', e[1:5])[0] >= stop:
            at += 1 + s
            continue
        if c == 0x36:
            f.add('ver:%d.%d' % (e[1], e[2]))
            f.add('st:%d' % struct.unpack('>H', e[0x13:0x15])[0])
            if e[0xD]:
                f.add('teams')
            if struct.unpack('b', e[0x10:0x11])[0] >= 0:
                f.add('items')
            n = 0
            for p in range(4):
                o = 0x65 + 0x24 * p
                kind, ptype = e[o], e[o + 1]
                if ptype in (0, 1):
                    n += 1
                    f.add('ch:%d' % kind)
                    if ptype == 1:
                        f.add('cpu:%d' % kind)
            f.add('players:%d' % n)
        elif c == 0x38 and s >= 0x21:
            frame = struct.unpack('>i', e[1:5])[0]
            last = max(last, frame)
            ft = e[7]
            f.add('ft:%d' % ft)
            f.add('act:%d:%d' % (ft, struct.unpack('>H', e[8:10])[0]))
            key = (e[5], e[6])
            st = e[0x21]
            if key in stocks and st < stocks[key]:
                f.add('death')
            stocks[key] = st
        elif c == 0x3B and s >= 8:
            t = struct.unpack('>H', e[5:7])[0]
            f.add('it:%d' % t)
            f.add('its:%d:%d' % (t, e[7]))
        elif c == 0x41 and s >= 8:
            f.add('ps:%d:%d' % (struct.unpack('>H', e[7:9])[0], struct.unpack('>H', e[5:7])[0]))
        elif c == 0x3F:
            f.add('fod')
        elif c == 0x40:
            f.add('whispy')
        at += 1 + s
    if 'ft:7' in f and 'ft:19' in f:
        f.add('zelda-sheik')
    if last > 5 * 60 * 60:
        f.add('long')
    rules = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'rules.py'), path],
                           capture_output=True, text=True).stdout.split()
    f.update('rule:' + r for r in rules)
    return f


args = sys.argv[1:]
while args and args[0] == '--until':
    for l in open(args[1]):
        m = re.match(r'(\S+)\s.*?\ds (\d+) frames run', l)
        if m:
            until[m.group(1)] = FIRST_FRAME + int(m.group(2))
    args = args[2:]
for path in args:
    name = os.path.basename(path)[:-4]
    print(name, ' '.join(sorted(features(path, until.get(name, 1 << 30)))))
