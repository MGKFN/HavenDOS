# Engineering delivery report

## Overview

The native C browser connects its controller, tab and navigation state,
single-hop resource loader, bounded HTML tree, CSS cascade, layout display
list and native painter. The application remains on the `haven-browser`
branch of the user's fork. The implementation commit on GitHub is
`1eac352801eecf0932cec5a82fc15049e9582006`.

## Engines and features

* HTML handles common structural, text, list, table, link, image and form
  elements, entities and limited error recovery. Full HTML tree construction
  remains unimplemented.
* CSS supports compound, descendant, child and grouped selectors, specificity,
  source order, inheritance and inline styles. The property and unit subset
  is documented in [compatibility](compatibility.md).
* Layout supports block flow, measured text wrapping, basic tables and lists,
  scrolling, anchors and bounded image scaling. Complex inline formatting,
  custom fonts and full clipping remain incomplete.
* HTTP and HTTPS use SDK GET requests. Redirects are checked at each hop.
  BearSSL certificate and hostname validation are provided by HavenDOS.
  POST, streaming, cancellation and detailed progress require additional SDK
  interfaces.
* Duktape 2.7.0 executes opt-in classic scripts with memory, recursion,
  bytecode interrupt and DOM operation limits. The bridge provides text
  content and console output. Events, timers, modules and full DOM APIs remain
  unimplemented. The interpreter runs inside the browser process.
* Tabs, navigation, history, bookmarks, settings, private tabs, downloads
  and Haven Shield are implemented. Forms support same-origin GET and
  exclude passwords from submission. Resource caching and image loading
  can be disabled in Settings.

## Security

The browser bounds document, layout, selector, resource and script work.
The SDK save picker controls download destinations. The app does not execute
downloads. JavaScript has no filesystem or network bindings. Duktape's
native bytecode API is not exposed. See [security](security.md) for the
reported dependency vulnerability, residual risks and TLS assumptions.
Ring 3 isolation has not been tested in a guest.

## Validation

The Windows host ran 159 browser checks with zero failures and zero skipped
checks in the five executed suites.

| Suite | Passed | Failed |
| --- | ---: | ---: |
| Browser state | 59 | 0 |
| Rendering | 54 | 0 |
| UI integration | 25 | 0 |
| Image decoding | 9 | 0 |
| JavaScript and resources | 12 | 0 |

The existing chrome, menu geometry, disk name and kernel log host suites
passed 58, 75, 35 and 31 checks respectively. The TLS stage consistency
check passed. The full Linux regression suite was unavailable on this
Windows host. No guest tests were run.

Both 32-bit and 64-bit SDK builds succeeded. The catalogue validator
accepted the native package. Build with

```sh
python3 sdk/hvbuild.py apps/havenweb
```

The outputs are `apps/havenweb/build/app32.hx`,
`apps/havenweb/build/app64.hx` and
`apps/havenweb/build/havenweb.hap`. QEMU and the Linux ISO build tools
were unavailable. Boot, launch, real input, networking, drawing and
isolation remain unverified in HavenDOS. The [guest procedure](testing.md)
is ready for independent testing.

## Remaining work

* Validate both architectures in a bootable HavenDOS guest, including
  certificate failures, UI interaction, memory use and Ring 3 isolation.
* Expand HTML tree construction, CSS properties, layout, font rendering and
  clipping. Full web standards compatibility is unimplemented.
* Extend the JavaScript DOM and event model after independent security
  review. The cooperative budget cannot guarantee a hard wall-clock limit.
* Add a supported SDK interface for POST, cancellable requests, streaming
  downloads and progress. Cookies and authentication are unimplemented.
* Measure guest peak memory and performance. Review native decoder and
  interpreter security before enabling scripting by default.

## GitHub

The implementation was pushed to
`sathvik-coder/HavenDOS:haven-browser` without force. No pull request or
upstream merge was created. The implementation file inventory follows.

### Created

* `apps/havenweb/src/duktape_port.c`
* `apps/havenweb/src/javascript.c`
* `apps/havenweb/src/javascript.h`
* `apps/havenweb/src/resources.c`
* `apps/havenweb/src/resources.h`
* `docs/haven-browser/architecture.md`
* `docs/haven-browser/compatibility.md`
* `docs/haven-browser/delivery.md`
* `docs/haven-browser/security.md`
* `docs/haven-browser/testing.md`
* `tests/haven_image_fixtures.h`
* `tests/test_havenimages.c`
* `tests/test_havenjs.c`
* `third_party/duktape/LICENSE.txt`
* `third_party/duktape/duk_config.h`
* `third_party/duktape/duktape.c`
* `third_party/duktape/duktape.h`

### Modified

* `Makefile`
* `apps/havenweb/readme.md`
* `apps/havenweb/src/browser.c`
* `apps/havenweb/src/browser.h`
* `apps/havenweb/src/css_parser.c`
* `apps/havenweb/src/css_parser.h`
* `apps/havenweb/src/dom.h`
* `apps/havenweb/src/forms.c`
* `apps/havenweb/src/forms.h`
* `apps/havenweb/src/html_parser.c`
* `apps/havenweb/src/images.c`
* `apps/havenweb/src/layout.c`
* `apps/havenweb/src/layout.h`
* `apps/havenweb/src/main.c`
* `apps/havenweb/src/navigation.c`
* `apps/havenweb/src/navigation.h`
* `apps/havenweb/src/network.c`
* `apps/havenweb/src/network.h`
* `apps/havenweb/src/renderer.c`
* `apps/havenweb/src/renderer.h`
* `apps/havenweb/src/storage.c`
* `apps/havenweb/src/storage.h`
* `apps/havenweb/src/url.c`
* `apps/havenweb/src/window.c`
* `tests/test_havenrender.c`
* `tests/test_havenui.c`
* `tests/test_havenweb.c`

### Removed

None.
