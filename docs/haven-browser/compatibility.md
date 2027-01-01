# Compatibility

## HTML and layout

The parser handles document structure, headings, paragraphs, lists, basic
tables, links, images, forms and common containers. It decodes common named
and numeric entities. It recovers from some omitted paragraph, list and
table cell closing tags. It does not implement the HTML standard's full
tokenizer or tree construction algorithm. Scripts and styles are read as
raw text. Unknown elements generally render as inline containers.

Blocks flow vertically and inline text wraps using SDK text measurements.
Tables use equal-width cells. Lists have simple markers. The SDK's font is
ASCII: quotes, dashes, accented Latin letters and common signs are shown as the
nearest ASCII, other characters as a question mark. A page over the limits
(8,192 nodes, 512 KB of text) is shown as far as it goes, and the status line
says so. A text colour too close to its background is replaced by a readable one. Partially visible text
and images are skipped when they cannot be clipped safely. Font families,
custom fonts, table spans and sophisticated inline formatting are unsupported.

## CSS

Supported selectors include universal, element, class, ID, compound,
descendant, child and comma-separated selectors. Rules use specificity and
source order. Inline declarations take precedence. Inherited text properties
include color, size, weight, alignment, whitespace and underline.

Blocks inside `@media screen`, `@media all` and `@layer` are used; other at-rules
are skipped. Flex, grid and list items are laid out as blocks.

The subset includes colors, background colors, font size and weight,
text alignment and underline, line height, whitespace, block/inline/none
display, margins, padding, simple borders, width and height, and pixel
minimum and maximum dimensions. Width and font size support percentages.
Font size and dimensions also accept px, em and rem. The root size is 16 px.
Margins, padding and borders currently accept bounded integral pixel values.
The pre and pre-wrap modes preserve whitespace and both wrap long content
to the viewport. CSS positioning, real flexbox and grid, floats, pseudo-selectors,
vertical alignment and important declarations are unsupported.

Examples

```html
<style>
  article > p { color: #245; font-size: 1.25em; line-height: 1.5 }
  .notice { background: #eee; padding: 8px; border: 1px solid #888 }
</style>
<article><p class="notice">Hello from Haven Browser.</p></article>
```

## Images and forms

PNG, JPEG and BMP are decoded with stb_image. Up to four images per
document are attached, with a 1,024 px dimension limit and a 16 MiB cache.
Image attributes, CSS sizes and aspect ratio are supported within the
viewport limits. Invalid or blocked images show alternate text or a
placeholder.

Forms support text, masked password entry, text areas, labels, checkboxes,
radio buttons, single-select menus, hidden fields and submit buttons.
Submission supports same-origin GET only. Forms containing password fields
cannot submit. The SDK browser request interface has no POST or streaming
upload support. File inputs, validation, multi-select and reset are absent.

## JavaScript

JavaScript is off by default and can be enabled in Settings. Duktape 2.7.0
provides ECMAScript 5.1 and some later features. Up to four classic scripts
of 32 KiB each run in document order after parsing. External scripts and
every redirect must be same-origin. Modules, events, timers, promises,
browser APIs and full DOM behavior are unsupported.

Oversized inline scripts and styles are skipped instead of exhausting the DOM arena.

The bridge exposes `document.getElementById(id).textContent` for elements
with text-only children and `console.log(value)`. The last console message
and script failure counts appear in JavaScript diagnostics in Settings.
Text changes are limited to 32 elements and 255 bytes per element.

```html
<p id="message">Before</p>
<script>
  document.getElementById("message").textContent = "After";
  console.log("Updated");
</script>
```

## Networking

Only HTTP and HTTPS URLs with ASCII hostnames are accepted. Relative paths,
queries, fragments, ports and literal dot segments are supported. IPv6
literals, credentials in URLs and other schemes are rejected. Fragment
navigation within a loaded page scrolls to an element ID.

The SDK provides synchronous GET responses up to 2 MiB. The browser checks
up to five redirects, rejects HTTPS downgrades and checks Shield at each hop.
Stylesheets are limited to four 32 KiB responses per document. Unknown content
types are offered as downloads. No cookies, HTTP authentication, service
workers or general POST requests are implemented.
