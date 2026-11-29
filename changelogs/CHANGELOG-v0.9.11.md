# HavenDOS v0.9.11 Beta "Aegis" — the updater

Kyan, 29 November: "the updater maybe needs an update too". He chose
three changes: bigger updates, signed updates, and an Updates page. He
also chose to move HTTPS earlier, so it is next, in 0.9.12.

> **Not tested on a real machine.** Built and tested on the build
> machine and in QEMU.

## Updates up to 32 MB — 0.9.11 is the bridge

- `update` and the installer now take a kernel of up to 32 MB. The limit
  was 8 MB, and the kernel is already 7.76 MB.
- **0.9.11 itself is under 8 MB**, so every HavenDOS can update to it the
  usual way.
- **Older systems need 0.9.11 first.** A system on 0.9.10 or older still
  refuses anything over 8 MB, because that limit is built into its own
  updater. When a later kernel passes 8 MB, such a system has to take
  0.9.11 first. The changelog of that release will say so.
- The update buffer is as big as memory allows: 32 MB, else 16, else 8.
  It is only taken while an update runs.

## Signed updates

- **Release updates are signed** by Tech Haven Studios with an Ed25519 key.
  The release workflow signs `update.inf` as it builds the release.
- **HavenDOS checks the signature** before it writes anything:
  - **Signed by Tech Haven Studios:** the update says so (with the key id)
    and goes on.
  - **Signature does not match:** refused. Something changed the kernel,
    the version or the size after signing, or someone else signed it.
    Nothing is written.
  - **Not signed:** HavenDOS asks first. This is a build you made yourself,
    the bundle zip, or a file from someone else. Answer Y to install it.
- The signature covers the version and the size as well as the kernel.
  That means an old signed kernel can't be passed off as a newer version.
- Older HavenDOS versions ignore the new `sig=` line, so their updates
  work as before.
- The key id is shown in the Updates app (`3414b175`). The check is
  Monocypher (CC0/BSD); it adds 17 KB.

## The Updates app

- **Updates** is in the Start menu under System. It is drawn in pixels.
  It shows:
  - the installed version, codename and channel;
  - whether an update is waiting on a USB stick, the EFI partition or a
    CD, with its version, size and whether it is signed;
  - **Update now**, **Roll back** and **Restart** buttons;
  - a progress bar and the updater's own log while it runs.
- Questions (install this, install an unsigned update, roll back) are
  dialogs.
- It runs the **same steps** as the `update` command. The app can't
  install anything `update` would refuse.
- The `update` and `rollback` commands are unchanged, apart from the new
  signature step.

## Tests

- `make test`: 80 suites, all passing.
- **New `tests/test_updsig.c`, 9 checks.** A test key signs the update with
  Python's Ed25519, and Monocypher checks it. It finds the signature good
  only when nothing changed, and bad after:
  - one bit of the kernel changed;
  - another version or size;
  - another key;
  - a signature bit flipped;
  - a `sig=` that does not parse.
- `tests/test_update.c`: new checks for reading `sig=`.
- `harness/esp_update.py`: installs, stages an update on the EFI partition
  and updates, in three ways, all passing:
  - **unsigned:** asks, then completes;
  - **`--signed`:** says who signed it, then completes;
  - **`--badsig`:** refused, nothing written.
- The Updates app was opened in QEMU and checked a live system. Its
  install and roll-back buttons run the tested updater, but have not been
  clicked through in QEMU yet.

## Next

- **0.9.12: HTTPS.** HavenDOS reaches real websites, and the Updates app
  downloads updates straight from the GitHub releases (signed, of course).
- The trackpad: the HP's Synaptics touchpad (06cb:cee7) refuses the read
  of its 665-byte report descriptor. Reading it in smaller pieces is the
  next thing to try.
