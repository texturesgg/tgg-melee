# rules.py <file.slp>: the Slippi-rule mods (folder names under ~/dev/texturesgg/mods) that the
# replay's console ran, one per line. Chosen from the gecko code list Slippi records (each mod
# reproduces the code injected at that address), except frozen Stadium, which Slippi toggles at
# runtime: a Stadium replay with no transformation events (0x41) was frozen.
import sys, struct

CODES = {
    0x8016E510: 'neutral-spawns',       # External/NeutralSpawn
    0x8006A880: 'offscreen-damage',     # Online/Core/BrawlOffscreenDamage
    0x800D4C1C: 'freeze-dead-up-fall',  # Online/Core/FreezeDeadUpFallPhysics
    0x801D24FC: 'stadium-monitor',      # Common/PSCameraIndependentMonitor
    0x801D45EC: 'stadium-preload',      # Common/Preload Stadium Transformations
    0x8008653C: 'whispy-blow-dir-fix',  # Online/Core/WhispyBlowDirFix
    0x800DB880: 'prevent-wobbling',     # External/PreventWobbling (3.14 and later)
    0x801239A8: 'freeze-glitch-fix',    # External/FreezeGlitchFix
}

d = open(sys.argv[1], 'rb').read()
# A replay cut short (or with no raw length) ends where the file does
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
gecko = b''
stage = None
transforms = 0
while at < end:
    c = d[at]
    s = sizes.get(c)
    if s is None or at + 1 + s > end:
        break
    if c == 0x36:
        stage = struct.unpack('>H', d[at + 5 + 0xE:at + 5 + 0x10])[0]
    elif c == 0x10 and s >= 0x204 and d[at + 0x203] == 0x3D:
        part = struct.unpack('>H', d[at + 0x201:at + 0x203])[0]
        gecko += d[at + 1:at + 1 + part]
    elif c == 0x41:
        transforms += 1
    at += 1 + s

found = set()
injected = set()
for i in range(0, len(gecko) - 3, 4):
    w = struct.unpack('>I', gecko[i:i + 4])[0]
    addr = 0x80000000 | (w & 0x01FFFFFF)
    if (w >> 24) in (0xC2, 0x04):
        injected.add(addr)
        if addr in CODES:
            found.add(CODES[addr])
if stage == 3 and transforms == 0:
    found.add('frozen-stadium')
# UCF: tgg.ucf 0.84 (folder ucf, External/UCF 0.84/UCF, Slippi 3.17 and later, with its pad
# buffer at 0x8006B460), or tgg.ucf-legacy (folder ucf-legacy, External/UCF 0.8/Logic, Slippi
# 3.9 to 3.16: dashback, shield drop and tumble at 0x800C9A44, 0x800998A4 and 0x800908F4). A replay with neither ran no UCF. (3.7 and 3.8
# ran an older UCF switched per port, without the tumble code, which neither reproduces.)
if 0x8006B460 in injected:
    found.add('ucf')
elif 0x800908F4 in injected:
    found.add('ucf-legacy')
print('\n'.join(sorted(found)))
