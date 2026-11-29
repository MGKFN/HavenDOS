"""tools/ed25519_sign.py -- signing an update (v0.9.11, include/upd_sig.h).

sign(seed_hex, message) -> 64-byte Ed25519 signature. Uses the
`cryptography` package when it is there and RFC 8032's reference
arithmetic when it is not, so the release workflow needs nothing
installed. The message is update_message() below; the kernel checks the
same bytes in fs/upd_sig.c.
"""
import hashlib


def update_message(version, kernel_bytes):
    return (b"havendos-update-v1\n" + version.encode() + b"\n"
            + str(len(kernel_bytes)).encode() + b"\n"
            + hashlib.sha512(kernel_bytes).digest())


# ── RFC 8032 section 6, the reference code ──────────────────────────
_p = 2 ** 255 - 19
_L = 2 ** 252 + 27742317777372353535851937790883648493
_d = -121665 * pow(121666, _p - 2, _p) % _p
_I = pow(2, (_p - 1) // 4, _p)


def _xrecover(y):
    xx = (y * y - 1) * pow(_d * y * y + 1, _p - 2, _p)
    x = pow(xx, (_p + 3) // 8, _p)
    if (x * x - xx) % _p:
        x = x * _I % _p
    if x % 2:
        x = _p - x
    return x


_By = 4 * pow(5, _p - 2, _p) % _p
_B = (_xrecover(_By), _By, 1, _xrecover(_By) * _By % _p)


def _add(P, Q):
    A = (P[1] - P[0]) * (Q[1] - Q[0]) % _p
    B = (P[1] + P[0]) * (Q[1] + Q[0]) % _p
    C = 2 * P[3] * Q[3] * _d % _p
    D = 2 * P[2] * Q[2] % _p
    E, F, G, H = B - A, D - C, D + C, B + A
    return (E * F % _p, G * H % _p, F * G % _p, E * H % _p)


def _mul(s, P):
    Q = (0, 1, 1, 0)
    while s:
        if s & 1:
            Q = _add(Q, P)
        P = _add(P, P)
        s >>= 1
    return Q


def _enc(P):
    zi = pow(P[2], _p - 2, _p)
    x, y = P[0] * zi % _p, P[1] * zi % _p
    return (y | ((x & 1) << 255)).to_bytes(32, "little")


def _ref_sign(seed, msg):
    h = hashlib.sha512(seed).digest()
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    A = _enc(_mul(a, _B))
    r = int.from_bytes(hashlib.sha512(h[32:] + msg).digest(), "little") % _L
    R = _enc(_mul(r, _B))
    k = int.from_bytes(hashlib.sha512(R + A + msg).digest(), "little") % _L
    return R + ((r + k * a) % _L).to_bytes(32, "little")


def public_key(seed_hex):
    seed = bytes.fromhex(seed_hex.strip())
    h = hashlib.sha512(seed).digest()
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return _enc(_mul(a, _B))


def sign(seed_hex, msg):
    seed = bytes.fromhex(seed_hex.strip())
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        return Ed25519PrivateKey.from_private_bytes(seed).sign(msg)
    except ImportError:
        return _ref_sign(seed, msg)


if __name__ == "__main__":
    # self-test: the reference code and `cryptography` agree
    import os
    s = os.urandom(32).hex()
    m = b"hello"
    assert _ref_sign(bytes.fromhex(s), m) == sign(s, m)
    print("ed25519_sign: ok")
