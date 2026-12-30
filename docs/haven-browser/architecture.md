# Architecture

Haven Browser is a native C application using SDK table 5. The application
owns the browser state and runs in the required Ring 3 process. The kernel
provides graphics, input, application storage, file pickers and single-hop GET
requests. The application does not open sockets directly.

The controller in `browser.c` manages bounded navigation trails, tab state,
settings and the active document. A navigation fetches the main response
through `network.c`. Redirects are checked at every hop. The HTML parser
constructs nodes and text in the arenas in `dom.c`. Optional scripts run
after parsing, then the resource loader fetches linked stylesheets and the
image loader decodes supported images. CSS rules are applied in document
order with specificity sorting. Layout produces a display list, and the
renderer paints visible runs through the SDK.

Each tab owns its response, form values, stylesheet results and bounded
script changes. The active DOM and display list are rebuilt on tab switches
and resizing. Scripts execute once per navigation and replay their text
changes when the DOM is rebuilt. Closing a tab releases its state. Image
buffers belong to the bounded image cache, which is cleared when switching
tabs and when entering private navigation.

Resource requests are synchronous. The SDK does not expose cancellable
requests or a general asynchronous browser scheduler. Stylesheets are cached
with their document. Image cache entries are bounded and rechecked against
the current URL and Shield rules before use. Redirected images are cached
under their final URL so the original redirect chain is checked again.

Storage uses versioned application files. Version 1 preferences are migrated
to version 2 on the next save. Failed writes are reported to the user.
Downloads use the SDK save picker and never execute the saved file.
