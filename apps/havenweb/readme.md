# Haven Browser

Haven Browser is a native C browser for HavenDOS. It uses the SDK's
Ring 3 application path, graphics, storage and single-hop HTTP interface.
The browser includes a bounded HTML and CSS renderer, image decoding,
navigation, tabs, bookmarks, history, downloads, Haven Shield and optional
JavaScript. It implements a limited subset of web platform behavior.

## Build

From the repository root, install Clang and LLD or Zig and run

```sh
python3 sdk/hvbuild.py apps/havenweb
```

The SDK builds both architectures and writes
`apps/havenweb/build/havenweb.hap`. On a compatible HavenDOS system,
install the package with `app add /USB/HAVENWEB.HAP`.

## Controls

| Shortcut | Action |
| --- | --- |
| Ctrl+L | Focus address field |
| Ctrl+T / Ctrl+W | New / close tab |
| Ctrl+Shift+T | Restore last closed public tab |
| Ctrl+Tab | Switch tabs |
| Ctrl+D | Bookmark current page |
| Alt+Left / Alt+Right | Back / forward |
| Ctrl+R | Reload |
| Tab / Shift+Tab | Move focus |
| Up / Down, Page Up / Page Down | Scroll |

The menu provides private tabs, duplication, pinning, bookmarks, history,
downloads and settings. Right-click a bookmark to edit, reorder or remove
it. Settings control images, JavaScript, resource caching and Shield.
JavaScript is disabled by default.

## Engineering documentation

* [Architecture](../../docs/haven-browser/architecture.md)
* [HTML, CSS, JavaScript and networking compatibility](../../docs/haven-browser/compatibility.md)
* [Security and dependencies](../../docs/haven-browser/security.md)
* [Build, tests and guest validation](../../docs/haven-browser/testing.md)

The browser has host-side tests and builds for both architectures.
HavenDOS guest execution and Ring 3 isolation still require independent
validation on a bootable system.
