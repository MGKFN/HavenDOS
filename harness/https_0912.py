#!/usr/bin/env python3
"""https_0912.py -- v0.9.12: HTTPS with BearSSL, in QEMU.

The guest reaches the build machine at 10.0.2.2 (QEMU's user network).
Three TLS servers run here:
  8443  a certificate for "10.0.2.2" from a TEST authority
  8444  a self-signed certificate (no authority HavenDOS trusts)
  8445  a certificate from the test authority for ANOTHER name

The ISO under test must trust the test authority: build it with
  python3 tools/make_ca_roots.py --extra /tmp/hd_https/ca.pem && make
(and put the real roots back after: python3 tools/make_ca_roots.py && make).
Run this once with --make-certs first to create /tmp/hd_https/.

Checks: curl over 8443 gets the page (ECDHE, AES-GCM, the chain checked);
8444 is refused as untrusted; 8445 as the wrong site.
"""
import datetime
import os
import socket
import ssl
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
D = "/tmp/hd_https"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print("  %s  %s" % ("ok  " if ok else "FAIL", name))
    if not ok and detail:
        print("          " + str(detail)[-700:])


def make_certs():
    from cryptography import x509
    from cryptography.x509.oid import NameOID
    from cryptography.hazmat.primitives import hashes, serialization as S
    from cryptography.hazmat.primitives.asymmetric import ec
    os.makedirs(D, exist_ok=True)
    now = datetime.datetime.now(datetime.timezone.utc)

    def name(cn):
        return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])

    def save(path, cert, key):
        open(path + ".pem", "wb").write(cert.public_bytes(S.Encoding.PEM))
        open(path + ".key", "wb").write(key.private_bytes(S.Encoding.PEM, S.PrivateFormat.PKCS8, S.NoEncryption()))

    cak = ec.generate_private_key(ec.SECP256R1())
    ca = (x509.CertificateBuilder().subject_name(name("HavenDOS Test CA")).issuer_name(name("HavenDOS Test CA"))
          .public_key(cak.public_key()).serial_number(1).not_valid_before(now - datetime.timedelta(days=1))
          .not_valid_after(now + datetime.timedelta(days=3650))
          .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
          .add_extension(x509.KeyUsage(False, False, False, False, False, True, True, False, False), critical=True)
          .sign(cak, hashes.SHA256()))
    save(D + "/ca", ca, cak)

    def leaf(fn, dns, issuer, ikey, self_signed=False):
        k = ec.generate_private_key(ec.SECP256R1())
        b = (x509.CertificateBuilder().subject_name(name(dns))
             .issuer_name(name(dns) if self_signed else issuer.subject)
             .public_key(k.public_key()).serial_number(x509.random_serial_number())
             .not_valid_before(now - datetime.timedelta(days=1)).not_valid_after(now + datetime.timedelta(days=365))
             .add_extension(x509.SubjectAlternativeName([x509.DNSName(dns)]), critical=False))
        c = b.sign(k if self_signed else ikey, hashes.SHA256())
        save(D + "/" + fn, c, k)

    leaf("good", "10.0.2.2", ca, cak)
    leaf("selfsigned", "10.0.2.2", None, None, self_signed=True)
    leaf("othername", "other.example", ca, cak)
    print("certs in", D)


def serve(port, cert, body):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(D + "/" + cert + ".pem", D + "/" + cert + ".key")
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", port)); s.listen(5)

    def loop():
        while True:
            c, _ = s.accept()
            try:
                t = ctx.wrap_socket(c, server_side=True)
                req = b""
                while b"\r\n\r\n" not in req:
                    d = t.recv(1024)
                    if not d:
                        break
                    req += d
                t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s" % (len(body), body))
                t.close()
            except Exception as e:
                print("   (server %d: %s)" % (port, e))
                try:
                    c.close()
                except Exception:
                    pass
    threading.Thread(target=loop, daemon=True).start()


def serve_update(manifest, kernel, ver, port=8443):
    """As GitHub, for harness/esp_update.py --online: the releases API, and
    downloads that redirect to a long signed address (GitHub's are 700-900
    characters), as the real ones do."""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(D + "/good.pem", D + "/good.key")
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", port)); s.listen(5)
    sig = "X-Amz-Signature=" + "ab" * 400
    files = {"/signed/update.inf": manifest, "/signed/havendos.elf": kernel}
    # an OLDER release listed first: HavenDOS must take the highest version,
    # not the first entry (GitHub's list order is not to be trusted)
    api = ('[{"url":"https://api.github.com/y","tag_name":"v0.0.1","name":"old","prerelease":true,"body":"x"},'
           '{"url":"https://api.github.com/x","tag_name":"v%s","name":"HavenDOS %s",'
           '"prerelease":true,"body":"%s"}]' % (ver, ver, "notes " * 200)).encode()

    def handle(c):
        try:
            t = ctx.wrap_socket(c, server_side=True)
            req = b""
            while b"\r\n\r\n" not in req:
                d = t.recv(4096)
                if not d:
                    break
                req += d
            path = req.split(b" ")[1].decode() if req.count(b" ") >= 2 else "/"
            print("   (as GitHub: GET %s%s)" % (path[:70], "..." if len(path) > 70 else ""))
            if path.startswith("/repos/MGKFN/HavenDOS/releases"):
                body, hdr = api, b"Content-Type: application/json\r\n"
                t.sendall(b"HTTP/1.1 200 OK\r\n%sContent-Length: %d\r\nConnection: close\r\n\r\n%s" % (hdr, len(body), body))
            elif path.startswith("/dl/v%s/" % ver):
                name = path.rsplit("/", 1)[1]
                loc = "https://10.0.2.2:%d/signed/%s?%s" % (port, name, sig)
                # as github.com: ~4.5 KB of headers BEFORE the Location line
                # (Content-Security-Policy, cookies) -- 0.9.12 cut headers at 4 KB
                csp = "Content-Security-Policy: default-src 'none'; " + "x" * 4000 + "\r\n"
                cookie = "Set-Cookie: _gh_sess=" + "y" * 800 + "; path=/\r\n"
                t.sendall(("HTTP/1.1 302 Found\r\n" + csp + "Location: %s\r\n" % loc + cookie +
                           "Content-Length: 0\r\nConnection: close\r\n\r\n").encode())
            elif path.split("?")[0] in files:
                body = files[path.split("?")[0]]
                rng = None
                for line in req.split(b"\r\n"):
                    if line.lower().startswith(b"range: bytes="):
                        rng = int(line.split(b"=")[1].split(b"-")[0])
                if rng is not None:
                    part = body[rng:]
                    print("   (as GitHub: resumed at %d)" % rng)
                    t.sendall(b"HTTP/1.1 206 Partial Content\r\nContent-Length: %d\r\nContent-Range: bytes %d-%d/%d\r\nConnection: close\r\n\r\n"
                              % (len(part), rng, len(body) - 1, len(body)))
                    t.sendall(part)
                elif len(body) > 1000000:
                    # the kernel: the connection drops a third of the way in,
                    # as a phone's might -- HavenDOS has to resume it
                    t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body))
                    t.sendall(body[:len(body) // 3])
                    print("   (as GitHub: dropped the connection at %d)" % (len(body) // 3))
                else:
                    t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(body))
                    t.sendall(body)
            else:
                t.sendall(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            t.close()
        except Exception as e:
            print("   (as GitHub: %s)" % e)

    def loop():
        while True:
            c, _ = s.accept()
            threading.Thread(target=handle, args=(c,), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()


def write_test_header():
    open(os.path.join(os.path.dirname(HERE), "include", "update_net_test.h"), "w").write(
        "/* TEST ONLY (harness/https_0912.py): never commit */\n"
        "#define API_URL   \"https://10.0.2.2:8443/repos/MGKFN/HavenDOS/releases?per_page=1\"\n"
        "#define DL_PREFIX \"https://10.0.2.2:8443/dl/\"\n")


def main():
    if "--test-header" in sys.argv:
        write_test_header()
        return
    if "--make-certs" in sys.argv:
        make_certs()
        return
    import qemu as Q
    from mouse_apps import boot_to_shell
    iso = [a for a in sys.argv[1:] if not a.startswith("--")]
    iso = iso[0] if iso else os.path.join(os.path.dirname(HERE), "havendos.iso")
    serve(8443, "good", b"hello over HTTPS from the build machine")
    serve(8444, "selfsigned", b"should not be read")
    serve(8445, "othername", b"should not be read")
    Q.kill_stale()
    with Q.Qemu(iso=iso, mem=512, extra=["-nic", "user,model=e1000"]) as q:
        boot_to_shell(q)
        q.line("ifconfig dhcp"); time.sleep(8)
        q.line("cls"); time.sleep(1)
        q.line("curl https://10.0.2.2:8443/"); time.sleep(25)
        s = q.screen()
        check("HTTPS to a site with a trusted certificate: the page arrives",
              "hello over HTTPS from the build machine" in s and "HTTP 200" in s, s[-800:])
        q.line("cls"); time.sleep(1)
        q.line("curl https://10.0.2.2:8444/"); time.sleep(20)
        s = q.screen()
        check("a self-signed certificate is refused: not from a trusted authority",
              "not from a trusted authority" in s and "should not be read" not in s, s[-800:])
        q.line("cls"); time.sleep(1)
        q.line("curl https://10.0.2.2:8445/"); time.sleep(20)
        s = q.screen()
        check("a certificate for another name is refused: a different site",
              "different site" in s and "should not be read" not in s, s[-800:])
    n = sum(results)
    print("\n%d/%d" % (n, len(results)))
    sys.exit(0 if n == len(results) else 1)


if __name__ == "__main__":
    main()
