# Haven Browser

Haven Browser is a native C application for HavenDOS. Its App Library ID is
`havenweb`. The application requires the accompanying SDK table 5 and a
HavenDOS kernel built with the browser request and Ring 3 launch changes.

## Build and install

From the repository root, run `python3 sdk/hvbuild.py apps/havenweb` with
Clang and LLD or Zig installed. The SDK builds both architectures and writes
`apps/havenweb/build/havenweb.hap`. Install on a compatible HavenDOS system
with `app add /USB/HAVENWEB.HAP`. The App Library catalogue builds packages
from source after a pull request is merged.

## Architecture

The native window title is set through the SDK. The toolbar uses the SDK's
drawing, theme and input APIs, with compact controls in narrower windows.
Go submits the address field. The star opens bookmarks, and the gear opens
settings. The menu retains access to downloads and site protection when
the compact toolbar hides their buttons.
Navigation owns bounded tab trails. The request adapter checks each URL and
redirect through Haven Shield before calling the single-hop SDK API. The
document pipeline parses HTML into a bounded DOM, applies a CSS subset,
lays out text and controls, then draws visible runs. PNG and JPEG decoding
uses the repository's public-domain/MIT stb_image library in the app.

The kernel reuses its existing DNS, TCP and BearSSL stack. Table 5 exposes
one GET at a time without following redirects. Requests are currently
synchronous. The application requires Ring 3 at launch. Kernel networking
and certificate validation remain trusted components. TLS uses the system
root store and clock, and invalid certificates fail closed.

## Engine preparation

The repository has no general-purpose HTML engine or JavaScript runtime.
The browser's own bounded parser, CSS subset, layout and display list are
separate modules. They render supported static HTML directly and have host
tests. They do not implement the full HTML or CSS standards.

Hubbub and LibCSS are candidates for a future portability experiment. Their
allocator, C runtime, memory use and licensing need evaluation on both
targets before adoption. A JavaScript engine would also require a separate
isolation and execution-budget design. JavaScript is currently disabled.

## Controls

Use the toolbar to navigate, bookmark the current page, open downloads or
access the menu. The menu contains private tabs, tab duplication, pinning,
restore, bookmarks, history and settings.

| Shortcut | Action |
| --- | --- |
| Ctrl+T / Ctrl+W | New / close tab |
| Ctrl+Shift+T | Restore the last closed public tab |
| Ctrl+Tab | Switch tabs |
| Ctrl+L / Ctrl+D | Focus the address field / bookmark the current page |
| Tab / Shift+Tab, Enter | Move between toolbar controls and activate |
| Alt+Left / Alt+Right | Back / forward |
| Ctrl+R | Reload |
| Up / Down, Page Up / Page Down | Scroll |

The address field searches with the selected provider when given a query.
Settings offers DuckDuckGo, Google, Bing and a custom HTTPS search prefix.
Search text is sent only on submission. History can be searched from its
panel. Right-click a bookmark to reorder, edit or remove it.

## Supported content

The HTML parser builds a bounded parent/child tree from tokens. It handles
document, head, body and title elements, headings, paragraphs, breaks,
links, images, lists, basic tables, divisions, spans and nested text.
It recovers from some omitted paragraph, list and table cell end tags.
Common named entities and decimal or hexadecimal numeric references are
decoded into UTF-8 in the document tree. Tab labels use the document title
when available.

Inline declarations and internal style sheets support element, class, ID,
compound and comma-separated selectors. Rules cascade by specificity and
source order, with inline declarations applied last. Text color, size,
weight and alignment inherit. The subset includes background colors,
nonnegative pixel margins and padding, simple borders, block width in pixels
or percent, minimum content height in pixels, and block, inline and none
display values. Layout supports wrapped inline text, vertical blocks,
ordered list markers and equal-width table cells. The painter clips box
backgrounds and borders to the viewport. Partly visible text and images are
skipped until fully visible because the SDK has no text clipping context.

PNG and JPEG images work within the limits below. Same-origin GET forms
support basic text fields and submit controls. Password fields and POST
forms are disabled.

The parser implements a limited recovery algorithm and does not implement
the full HTML tree-building standard. Native text rendering uses a fallback
glyph for non-ASCII characters. External stylesheets, descendant and
pseudo-selectors, important declarations, CSS positioning, flexbox, grid,
floating elements, table spans and inline box dimensions are unsupported.
JavaScript and cookies are unsupported. Pages requiring these features may
be incomplete or unusable.

## Rendering architecture and memory

`html_parser.c` tokenizes HTML into the node and text arenas in `dom.c`.
`css_parser.c` parses declarations and sorts selector rules by specificity.
`layout.c` traverses the computed styles and creates a bounded display list
of boxes, text, images and controls. `renderer.c` paints the visible list
through the native SDK. Navigation and fetching remain in the existing
browser and network modules.

The application owns fixed-size DOM, CSS and display-list storage. Parsing
and layout do not allocate per node. The DOM is limited to 8,192 nodes,
512 KiB of text and 128 nested elements. CSS is limited to 256 selectors and
the display list to 32,768 runs. Exceeding a DOM or display-list limit
produces a recoverable page error. Image decoding uses the existing
stb_image dependency and a bounded cache. Untrusted documents are processed
in the application's required Ring 3 address space.

On the 64-bit host, `sizeof(hb_browser)` is 16,568,548 bytes, including
3,309,580 bytes for the DOM and 7,077,900 bytes for the display list.
This excludes the separate response buffers, SDK/runtime allocations and
the image cache, which is limited to 16 MiB. These are structure sizes,
and guest peak memory has yet to be measured.

The [Hubbub](https://www.netsurf-browser.org/projects/hubbub/) C parser
and [LibCSS](https://github.com/netsurf-browser/libcss) are MIT-licensed
candidates for future integration. Hubbub requires LibParserUtils and
character encoding support. LibCSS also requires LibParserUtils and a
selection interface. Their build, allocator and memory behavior need
measurement on both HavenDOS targets before adoption. The current engine
uses the existing in-tree modules without adding a library dependency.

## Haven Shield

The blocker supports domain rules such as `||example.com^`, literal URL
patterns, `@@` exceptions and the `$third-party` option. Unsupported rule
syntax is rejected. The default rules cover a small set of advertising and
tracking domains. Third-party classification uses exact host comparison,
which can also block related subdomains. Per-site exceptions can be changed
from the shield button or Site protection menu. HTTPS downgrades and mixed-content requests are
blocked. The blocker applies to browser requests only.
Settings can add individual rules or replace the rule set from an HTTPS
plain-text list. Updates require explicit confirmation.

Private tabs do not save visits or closed tabs. The browser does not store
passwords or cookies. Explicitly saving a bookmark or download still writes
the chosen data. Private downloads do not create download-history entries.
Browsing data may remain in RAM until the browser exits.

## Storage and limits

Settings, bookmarks, visits, shield rules and download records use versioned
files in the application's own `DATA` directory. File names follow 8.3
conventions. Pages and downloads are limited to 512 KiB, with eight tabs,
8,192 DOM nodes and 128 levels of nesting. Up to four images per page are
decoded, with a maximum dimension of 1,024 pixels and a 16 MiB image cache.
The Save As picker handles destination selection and replacement prompts.
Downloads are never executed automatically.

## Known limitations and roadmap

Requests block the browser while connecting or reading. Cancellation,
streaming downloads, reliable resume, and detailed progress require further
SDK work. Full bookmark organization and advanced permission controls remain
to be completed. The document renderer uses a limited text and block layout model.
Future work includes a parser compatibility evaluation, stronger resource
isolation, broader HTTP and CSS support, and separately sandboxed JavaScript
with execution and memory limits.

## Tests

On a Linux build host, `make test` runs the browser state tests and the
host-side interface integration tests along with the existing suites. The
interface tests simulate the SDK table and network responses. They exercise
address submission, navigation, tabs, bookmarks, settings and redirect
rejection. They do not boot HavenDOS or test actual drawing.

### Milestone 2 validation

The SDK built the 32-bit and 64-bit browser packages. The browser state suite
passed 57 checks and the interface suite passed 21 checks on the Windows
host. The catalogue validator accepted the package. Existing chrome,
menu geometry, disk name and kernel log host suites also passed.

The full kernel/ISO builds and `make test` could not run on this host because
the Linux build tools and POSIX test facilities were unavailable. The
existing application loader test requires `mmap` and `mprotect`. QEMU and
bootable HavenDOS images were unavailable. Boot, App Library discovery,
launch, window drawing, real input, close, other apps and Ring 3 isolation
therefore remain unverified in the guest. Use the repository's
`harness/ring3apps_0922.py` workflow with each freshly built ISO and
`--only=apps --apps=havenweb` to check launch and isolation. Perform the
interactive browser checks and boot a second app in each guest before release.

### Milestone 3 validation

`make test` includes `test_havenrender` alongside the browser state and
interface suites. The rendering tests exercise tree construction, entities,
malformed input, cascade and inheritance, box dimensions, wrapping, lists,
tables and viewport boundaries. They use a simulated SDK drawing table.
On the Windows host, the rendering suite passed 42 checks, the state suite
passed 57 and the interface suite passed 23. Both browser architectures
built successfully and the catalogue validator accepted the package.
The chrome, menu geometry, disk name and kernel log suites passed, along
with the TLS stage consistency check. The full HavenDOS regression suite
requires Linux tools and POSIX facilities unavailable on this host.
QEMU runtime testing remains outstanding.
