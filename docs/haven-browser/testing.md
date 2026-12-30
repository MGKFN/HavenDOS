# Build and validation

From the repository root, install Clang and LLD or install Zig with
`python3 -m pip install ziglang`. Build both native architectures with

```sh
python3 sdk/hvbuild.py apps/havenweb
```

The output is `apps/havenweb/build/app32.hx`,
`apps/havenweb/build/app64.hx` and
`apps/havenweb/build/havenweb.hap`. The SDK checks the linked ELF and
packages the manifest and icon. Install the package on a compatible system
with `app add /USB/HAVENWEB.HAP`.

On a Linux build host, `make test` runs the Haven Browser suites and the
existing HavenDOS regressions. The browser suites are
`test_havenweb`, `test_havenui`, `test_havenrender`,
`test_havenimages` and `test_havenjs`. The Makefile records their source
files and minimum check counts. The image and JavaScript suites link libm.
The UI suite simulates the SDK and network. The JavaScript suite runs the
actual interpreter with a simulated network. These tests do not boot the OS.

## Guest procedure

1. Build the HavenDOS image using the repository's normal build instructions.
2. Run `harness/ring3apps_0922.py` with each image and its
   `--only=apps --apps=havenweb` options. Check the script's help for image
   arguments and emulator configuration.
3. Boot each image and launch Haven Browser from App Library. Check the
   toolbar, keyboard, mouse, resize, close and launch of a second app.
4. Open an HTTP page and an HTTPS page with a valid certificate. Check
   an invalid certificate and an HTTPS-to-HTTP redirect. Verify that
   failures do not display a downgraded page.
5. Test the HTML and CSS example in the compatibility guide on a reachable
   server. Exercise linked stylesheets, images, anchors, form controls,
   tabs, history, bookmarks, settings and downloads.
6. Enable JavaScript and test the example. Test an infinite loop and verify
   that diagnostics report the execution limit. Check private tabs and
   restart the app to verify persistence settings.
7. Verify Ring 3 isolation using the repository's harness and check that
   another native application continues to operate after the browser closes.

## Troubleshooting

If HTTPS fails, check the system date and the site's certificate chain.
The SDK does not provide detailed certificate errors to the browser.
If a page is incomplete, check Shield settings, image loading and the
documented compatibility limits. Third-party host blocking can prevent
cross-host resources from loading. JavaScript diagnostics are in Settings.
Requests block the UI until the SDK returns. The SDK has no browser-facing
cancel, progress or streaming download interface.
