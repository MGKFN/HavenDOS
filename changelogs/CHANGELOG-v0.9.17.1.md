# HavenDOS v0.9.17.1 "Orpheus"

- **`/USB` shows the stick's files, not its EFI partition.** A stick
  formatted on a Mac (or by some tools) has a small EFI partition first and
  the real one after it. HavenDOS took the first, so `/USB` showed "EFI",
  "Pictures" and "System Volume Information" and Music and Files could not
  find the MP3 on the HP. Now a partition that is not the EFI one is chosen,
  and the biggest if there are several. Checked in QEMU with a GPT stick laid
  out like Kyan's (200 MB EFI + data): `ls /USB` lists the data partition and
  its MP3 plays.
- Sound itself is confirmed on the HP (15 Dec).
