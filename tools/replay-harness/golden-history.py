# golden-history.py BASELINES OUT: every sweep the full corpus ran, from this project's agent
# transcripts, as the set of replays that did worse there than in the baseline (crashed, or stopped
# at an earlier frame), one line per distinct set. BASELINES: sweep results.txt files, comma-separated
import json, re, sys, glob, os
base = {}
for b in sys.argv[1].split(','):
    for l in open(b):
        m = re.match(r'(\S+)\s.*?\ds (\d+) frames run', l)
        if m:
            base[m.group(1)] = int(m.group(2))
line = re.compile(r'^(\S+)\s+stage \d+, \d+ frames\s+\d+s (.*)$', re.M)
sets = {}
for path in glob.glob(os.path.expanduser('~/.claude/projects/-home-saavy-dev-texturesgg*/**/*.jsonl'), recursive=True):
    for raw in open(path, errors='replace'):
        if 'frames run' not in raw and 'no result' not in raw:
            continue
        try:
            msg = json.loads(raw)
        except Exception:
            continue
        def texts(o):
            if isinstance(o, str): yield o
            elif isinstance(o, dict):
                for v in o.values(): yield from texts(v)
            elif isinstance(o, list):
                for v in o: yield from texts(v)
        for t in texts(msg.get('message', {})):
            caught = set()
            for name, rest in line.findall(t):
                if name not in base:
                    continue
                m = re.match(r'(\d+) frames run', rest)
                if 'no result' in rest or (m and int(m.group(1)) < base[name]):
                    caught.add(name)
            if caught:
                key = tuple(sorted(caught))
                sets.setdefault(key, set()).add(os.path.basename(path)[:8])
with open(sys.argv[2], 'w') as out:
    for k, src in sorted(sets.items(), key=lambda kv: len(kv[0])):
        out.write(' '.join(k) + '\n')
print(len(sets), 'distinct caught sets; sizes', sorted(len(k) for k in sets))
