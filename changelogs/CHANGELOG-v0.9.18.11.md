# HavenDOS v0.9.18.11

## The Realtek Wi-Fi + Bluetooth stick is found

Kyan's friend's stick (0BDA:C820) was listed by `wifi start` with a
"<- Realtek" mark, and then: "No Realtek RTL8821CU adapter found on USB".

That stick is a Wi-Fi and Bluetooth combo. Its first USB interfaces are
the Bluetooth part (class E0), and the Wi-Fi is a separate interface
after them, the one Linux uses. HavenDOS looked only at the first
interface, found Bluetooth's endpoints there, and decided it was not a
Wi-Fi adapter.

`wifi start` now reads the stick's whole configuration and takes the
Wi-Fi interface (vendor-specific, class FF), wherever it is. Sticks with
only Wi-Fi on them work as before. `dmesg | grep rtw` shows which
interface it chose.
