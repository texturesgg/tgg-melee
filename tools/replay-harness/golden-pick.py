# golden-pick.py COVERAGE BASELINE... --history FILE [--min-gain N]: choose the golden set.
#   COVERAGE  coverage.py's output for the corpus
#   BASELINE  sweep results.txt files of the no-mods baseline; every replay that ran there is a
#             candidate (coverage.py --until counts only the frames before one differs)
#   --history one line per regression the full corpus caught, the replays that caught it; the set
#             takes at least one replay from every line
# Then every character twice and every stage once, then greedily the replay adding the most
# weighted, not yet covered behavior per second of run time, until a replay adds less than
# --min-gain. Prints the set (name, seconds, why) and a summary on stderr.
import re, sys

args = sys.argv[1:]
hist = args[args.index('--history') + 1]
min_gain = float(args[args.index('--min-gain') + 1]) if '--min-gain' in args else 25
files = [a for i, a in enumerate(args) if not a.startswith('--') and args[i - 1] not in ('--history', '--min-gain')]
cov_file, base_files = files[0], files[1:]

secs, ok = {}, set()
for b in base_files:
    for l in open(b):
        m = re.match(r'(\S+)\s.*?\s(\d+)s (.*)', l)
        # Every replay the baseline ran: a check compares each one's result line with the
        # baseline's, so one that differs there still checks the frames before it does
        if m and 'frames run' in m.group(3):
            ok.add(m.group(1))
            secs[m.group(1)] = int(m.group(2))
cov = {}
for l in open(cov_file):
    name, *feat = l.split()
    if name in ok and name not in cov:
        cov[name] = set(feat)

WEIGHT = {'act': 1, 'its': 1, 'it': 3, 'ft': 10, 'ch': 10, 'cpu': 5, 'st': 20, 'ps': 5,
          'fod': 10, 'whispy': 10, 'rule': 20, 'ver': 10, 'players': 10, 'items': 10,
          'teams': 10, 'long': 10, 'death': 10}
NEED = {'ch': 2}  # times a feature must be covered
# The special cases, each this many times where the corpus has them: Nana, Peach's turnip,
# Kirby, a Zelda/Sheik transformation, items on (and the Poké Ball), teams, four players, long
# matches
REQUIRE = {'ft:11': 2, 'it:99': 2, 'ft:4': 3, 'zelda-sheik': 2, 'items': 2, 'it:34': 1,
           'teams': 2, 'players:4': 2, 'long': 3}


def kind(f):
    return f.split(':')[0]


chosen, why = [], {}
have = {}  # feature -> times covered


def take(name, reason):
    if name in why:
        return
    chosen.append(name)
    why[name] = reason
    for f in cov[name]:
        have[f] = have.get(f, 0) + 1


def gain(name):
    return sum(WEIGHT.get(kind(f), 1) for f in cov[name]
               if have.get(f, 0) < max(NEED.get(kind(f), 1), REQUIRE.get(f, 1)))


def cost(name):
    return secs.get(name, 30) + 5


# 1. Every regression the full corpus caught: greedy set cover, preferring coverage per second
lines = [set(l.split()) & set(cov) for l in open(hist) if not l.startswith('#')]
missing = [l for l in open(hist) if not l.startswith('#') and not set(l.split()) & set(cov)]
todo = [l for l in lines if l]
while todo:
    counts = {}
    for l in todo:
        for n in l:
            counts[n] = counts.get(n, 0) + 1
    best = max(counts, key=lambda n: (counts[n], (gain(n) + 1) / cost(n)))
    take(best, 'history')
    todo = [l for l in todo if best not in l]
# 2. Every character twice, every stage once, the special cases
needs = [(f, NEED.get(kind(f), 1)) for f in sorted({f for c in cov.values() for f in c if kind(f) in ('ch', 'st')})]
for f, k in needs + list(REQUIRE.items()):
    while have.get(f, 0) < k:
        cands = [n for n in cov if f in cov[n] and n not in why]
        if not cands:
            break
        take(max(cands, key=lambda n: gain(n) / cost(n)), f)
# 3. Greedy by weighted new coverage per second
while True:
    cands = [n for n in cov if n not in why]
    best = max(cands, key=lambda n: gain(n) / cost(n))
    g = gain(best)
    if g < min_gain:
        break
    take(best, 'coverage %d' % g)

universe = {f for c in cov.values() for f in c}
def covered(k):
    u = {f for f in universe if kind(f) == k}
    return '%s %d/%d' % (k, len([f for f in u if f in have]), len(u))
for n in chosen:
    print('%-44s %4ds  %s' % (n, secs.get(n, 0), why[n]))
print('%d of %d candidates, %ds of runs (as measured in the baseline); %s' % (
    len(chosen), len(cov), sum(secs.get(n, 0) for n in chosen),
    ', '.join(covered(k) for k in ('act', 'it', 'its', 'ft', 'ch', 'st', 'ps', 'rule', 'ver'))), file=sys.stderr)
for l in missing:
    print('history line with no candidate: ' + l.strip(), file=sys.stderr)
