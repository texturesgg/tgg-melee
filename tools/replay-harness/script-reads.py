# script-reads.py READS LOG: the curated layer's golden dump written from C (TGG_REPLAY_READS_FULL)
# against the same reads made through the script API (mods/tests/scripts/test.reads, in the log).
# Each line is a fighter on a frame; the C dump's frame number goes and its floats (%a) are written
# as the script writes them (%.9g, which tells every float apart), so the two must be byte-identical.
import sys

def from_c(line):
    parts = line.split()
    out = ["reads", parts[1]]
    for kv in parts[2:]:
        k, v = kv.split("=", 1)
        if "0x" in v or v in ("inf", "-inf"):
            v = "%.9g" % float.fromhex(v)
        out.append(f"{k.removeprefix('tgg_fighter_')}={v}")
    return " ".join(out)

with open(sys.argv[1]) as f:
    c = [from_c(l) for l in f if l.strip()]
prefix = "mods: test.reads: "
with open(sys.argv[2], errors="replace") as f:
    script = [l[len(prefix):].rstrip("\n") for l in f if l.startswith(prefix + "reads ")]
def frames(lines):
    """Lines grouped into frames: each frame lists its fighters in order"""
    out = []
    last = None
    for line in lines:
        n = int(line.split()[1])
        if last is None or n <= last:
            out.append([])
        out[-1].append(line)
        last = n
    return out

# tick_end runs on frames the dump doesn't write: while the match is paused (the game runs no
# fighter, so a paused frame repeats the one before), and the frame past the replay's last. So a
# script frame that repeats its last is skipped when the dump has moved on, and the script may
# go on past the dump's end.
cf, sf = frames(c), frames(script)
i = j = paused = 0
bad = None
while i < len(cf) and j < len(sf):
    if cf[i] == sf[j]:
        i += 1
        j += 1
    elif j > 0 and sf[j] == sf[j - 1]:
        j += 1
        paused += 1
    else:
        bad = (i, j)
        break
same = sum(len(f) for f in cf[:i])
print(f"{len(cf)} frames from C, {len(sf)} from the script ({paused} paused, {len(sf) - j} past the replay's end), "
      f"{i} the same ({same} fighter lines)")
if bad is not None:
    for a, b in zip(cf[bad[0]], sf[bad[1]]):
        if a != b:
            print(f"first difference, frame {bad[0] + 1}:\n  C:      {a}\n  script: {b}")
            break
    else:
        print(f"first difference, frame {bad[0] + 1}: {len(cf[bad[0]])} fighters from C, {len(sf[bad[1]])} from the script")
sys.exit(0 if i == len(cf) else 1)
