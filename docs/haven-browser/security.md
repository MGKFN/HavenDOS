# Security and dependencies

The app requests the network permission and requires the SDK's Ring 3 launch
path. Guest isolation has not been verified on this host. Browser code does
not change kernel security controls. The kernel and SDK remain trusted.

HTTPS uses the HavenDOS BearSSL client. It supplies the requested hostname
to the TLS client, validates against the system's compiled root store and
uses the RTC for certificate validity dates. A year before 2024 is rejected.
The client supports the TLS versions configured by BearSSL's full client
profile, up to TLS 1.2. The application cannot independently inspect the
certificate chain. A failed TLS connection is reported without downgrading.
The RTC is treated as local time by the OS, which can affect validity near
date boundaries.

The parser, layout, CSS matching, resource sizes, redirect count, tab count
and cache all have bounds. CSS matching stops when its work budget is
exceeded. Image dimensions and MIME signatures are checked before decoding.
Downloads use a user-selected destination and sanitized suggested filenames.
Private tabs do not persist visits or closed tabs. Explicit bookmarks and
downloads still write data. Form passwords remain in memory and are excluded
from submission and persistence.

The JavaScript heap has an 8 MiB allocation budget. Bytecode interruption,
DOM operation limits, native recursion limits and a reduced regular expression
step limit constrain execution. There are no filesystem, network or native
code bindings. The Duktape global is removed to avoid exposing bytecode and
finalizer hooks. Execution limits are cooperative and do not constitute a
hard wall-clock deadline. Native engine or decoder defects can still crash
the application. JavaScript is opt-in pending guest testing and security
review.

Debian's security tracker lists CVE-2026-12216 against Duktape 2.7.0, involving
the native bytecode API. The browser does not expose bytecode loading or the
Duktape global. This is a remaining dependency risk and should be reviewed
before enabling scripting by default.

## Dependencies

* Duktape 2.7.0 is MIT licensed. The source and license are in
  `third_party/duktape`. The source is from
  https://duktape.org/duktape-2.7.0.tar.xz with SHA-256
  `90f8d2fa8b5567c6899830ddef2c03f3c27960b11aca222fa17aa7ac613c2890`.
  The configuration enables interruption and replaces platform date and
  cube-root functions. Recursion and regexp step limits are reduced.
* The existing stb_image dependency is public-domain/MIT licensed. The
  browser enables PNG, JPEG and BMP decoding only.
* The existing OS networking layer uses BearSSL. Its source and license
  are in `third_party/bearssl`.

QuickJS was evaluated as an MIT C engine with memory and interrupt APIs.
Duktape was selected for its compact embeddable distribution and successful
SDK builds on both targets. Neither engine provides a complete browser DOM.
Hubbub and LibCSS were evaluated as MIT candidates and would require
additional parser utilities and integration work. The browser retains its
bounded in-tree HTML and CSS implementation.

Sources
* https://duktape.org/guide.html
* https://wiki.duktape.org/configoptions
* https://security-tracker.debian.org/tracker/CVE-2026-12216
* https://www.bellard.org/quickjs/quickjs.html
