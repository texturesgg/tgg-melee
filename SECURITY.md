# Security Policy

## Reporting a vulnerability

Email **security@textures.gg** with what you found and how to reproduce it.
Do not open a public issue or pull request for a suspected vulnerability.

Areas in scope include:

- escaping the Luau script sandbox or bypassing mod class enforcement (`display`, `offline`);
- memory safety bugs in the mod loader, archive converter, replay reader, or netplay transport;
- crashes, unbounded allocations, or code execution triggered by untrusted replays, skins, or
  network packets.

Include, where you can:

- the port version (`tgg-melee --version`) and platform;
- minimal reproduction steps or a crafted test input (no copyrighted game files);
- what an attacker gains from it.

Related repositories ([texturesgg/texturesgg](https://github.com/texturesgg/texturesgg),
[texturesgg/mods](https://github.com/texturesgg/mods),
[texturesgg/site](https://github.com/texturesgg/site)) use the same address.
