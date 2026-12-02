# HavenDOS v0.9.12.1 Beta "Pegasus" — online updates pick the newest version

> **Not tested on a real machine.** Built and tested in QEMU.

- **The online updater now picks the highest version.** 0.9.12 asked
  GitHub for its newest release and took the first one in the list. Right
  after 0.9.12 was published, GitHub's list still left it out for a while,
  so that would have offered 0.9.11.1 instead.
  - Now HavenDOS reads the five newest releases and takes the highest
    version among them, whatever order they come in.
  - An older version is still never installed by mistake: `update`
    compares versions before it does anything.
- **The release workflow's tests found one thing 0.9.12 broke.** A check
  for "more fields than it can hold" still used 64. 0.9.12 raised the
  limit to 160, so the check now uses 255.
- `harness/esp_update.py --online`: the stand-in GitHub now lists an older
  release first. HavenDOS took the newer one, and all checks still pass.
- `make test`: all suites pass.
