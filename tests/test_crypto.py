"""Execute the real WPA2 calculations on Windows x64 and compare them with
Python's own implementations (hashlib, hmac) and with published results.
Python has no AES: AES and the key wrap are checked against the examples of
FIPS 197 and RFC 3394, and against each other.
"""
import ctypes
import hashlib
import hmac
import os
import random
import unittest
from native_video import load_renderer


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CryptoTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.rng = random.Random(19)

    def some(self, size):
        return bytes(self.rng.randrange(256) for _ in range(size))

    def sha1(self, *pieces):
        state, out = ctypes.create_string_buffer(128), ctypes.create_string_buffer(21)
        out[20] = b"\xa5"
        self.lib.xo_sha1_start(state)
        for piece in pieces:
            self.lib.xo_sha1_add(state, piece, len(piece))
        self.lib.xo_sha1_finish(state, out)
        self.assertEqual(out.raw[20:], b"\xa5")
        return out.raw[:20]

    def hmac(self, key, a=b"", b=b"", c=b""):
        out = ctypes.create_string_buffer(21)
        out[20] = b"\xa5"
        self.lib.xo_hmac_sha1(key, len(key), a, len(a), b, len(b), c, len(c), out)
        self.assertEqual(out.raw[20:], b"\xa5")
        return out.raw[:20]

    def test_self_test_passes(self):
        self.assertEqual(self.lib.xo_crypto_selftest(), 0)

    def test_sha1(self):
        self.assertEqual(self.sha1(b"abc").hex(), "a9993e364706816aba3e25717850c26c9cd0d89d")
        self.assertEqual(self.sha1().hex(), "da39a3ee5e6b4b0d3255bfef95601890afd80709")
        for size in list(range(0, 200)) + [511, 512, 513, 1000, 4096, 10000]:
            data = self.some(size)
            self.assertEqual(self.sha1(data), hashlib.sha1(data).digest(), size)
        # In pieces of any size, the result is the same.
        data = self.some(3000)
        for _ in range(40):
            cuts = sorted(self.rng.randrange(len(data) + 1) for _ in range(self.rng.randrange(6)))
            pieces = [data[a:b] for a, b in zip([0] + cuts, cuts + [len(data)])]
            self.assertEqual(self.sha1(*pieces), hashlib.sha1(data).digest())

    def test_hmac_sha1(self):
        self.assertEqual(self.hmac(b"Jefe", b"what do ya want for nothing?").hex(),
                         "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79")
        for key_size in (0, 1, 16, 20, 32, 63, 64, 65, 100, 200):
            for size in (0, 1, 55, 56, 64, 99, 300):
                key, data = self.some(key_size), self.some(size)
                expected = hmac.new(key, data, hashlib.sha1).digest()
                self.assertEqual(self.hmac(key, data), expected)
                a, b = size // 3, 2 * size // 3
                self.assertEqual(self.hmac(key, data[:a], data[a:b], data[b:]), expected)
        out = ctypes.create_string_buffer(20)                       # Missing pieces are skipped.
        self.lib.xo_hmac_sha1(b"k", 1, None, 0, b"xy", 2, None, 0, out)
        self.assertEqual(out.raw, hmac.new(b"k", b"xy", hashlib.sha1).digest())

    def test_pbkdf2(self):
        def derive(password, salt, rounds, size):
            out = ctypes.create_string_buffer(size + 1)
            out[size] = b"\xa5"
            self.lib.xo_pbkdf2_sha1(password, len(password), salt, len(salt), rounds, out, size)
            self.assertEqual(out.raw[size:], b"\xa5")
            return out.raw[:size]
        self.assertEqual(derive(b"password", b"salt", 2, 20).hex(), "ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957")
        # The example of the 802.11 standard: passphrase "password", network "IEEE".
        self.assertEqual(derive(b"password", b"IEEE", 4096, 32).hex(),
                         "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e")
        for password, salt, rounds, size in ((b"", b"", 1, 1), (b"p", b"s", 1, 20), (b"p", b"s", 3, 21),
                                             (self.some(63), self.some(32), 50, 32), (b"abc", self.some(7), 10, 70),
                                             (self.some(100), b"reseau de test", 4096, 32)):
            self.assertEqual(derive(password, salt, rounds, size),
                             hashlib.pbkdf2_hmac("sha1", password, salt, rounds, size))

    def test_wpa_prf(self):
        def reference(key, label, data, size):
            out = b""
            for counter in range((size + 19) // 20):
                out += hmac.new(key, label + b"\0" + data + bytes([counter]), hashlib.sha1).digest()
            return out[:size]
        for size in (1, 16, 20, 21, 32, 48, 64, 80):
            for data_size in (0, 1, 76, 128):
                key, data = self.some(32), self.some(data_size)
                out = ctypes.create_string_buffer(size + 1)
                out[size] = b"\xa5"
                self.lib.xo_wpa_prf(key, 32, b"Pairwise key expansion", data, data_size, out, size)
                self.assertEqual(out.raw, reference(key, b"Pairwise key expansion", data, size) + b"\xa5")
        out = ctypes.create_string_buffer(b"\xa5" * 100, 100)       # Never more than 80 bytes.
        self.lib.xo_wpa_prf(b"k" * 32, 32, b"Group key expansion", b"x", 1, out, 99)
        self.assertEqual(out.raw[80:], b"\xa5" * 20)
        self.assertEqual(out.raw[:80], reference(b"k" * 32, b"Group key expansion", b"x", 80))

    def aes(self, key):
        state = ctypes.create_string_buffer(11 * 16)
        self.lib.xo_aes128_key(state, key)
        return state

    def test_aes128(self):
        out = ctypes.create_string_buffer(17)
        out[16] = b"\xa5"
        for key, plain, cipher in (
                ("000102030405060708090a0b0c0d0e0f", "00112233445566778899aabbccddeeff",
                 "69c4e0d86a7b0430d8cdb78070b4c55a"),                           # FIPS 197, C.1
                ("2b7e151628aed2a6abf7158809cf4f3c", "3243f6a8885a308d313198a2e0370734",
                 "3925841d02dc09fbdc118597196a0b32"),                           # FIPS 197, appendix B
                ("2b7e151628aed2a6abf7158809cf4f3c", "6bc1bee22e409f96e93d7e117393172a",
                 "3ad77bb40d7a3660a89ecaf32466ef97")):                          # SP 800-38A, ECB
            state = self.aes(bytes.fromhex(key))
            self.lib.xo_aes128_encrypt(state, bytes.fromhex(plain), out)
            self.assertEqual(out.raw.hex(), cipher + "a5")
            self.lib.xo_aes128_decrypt(state, bytes.fromhex(cipher), out)
            self.assertEqual(out.raw.hex(), plain + "a5")
        # The last round key of the first example, as printed in FIPS 197.
        self.assertEqual(self.aes(bytes(range(16))).raw[160:].hex(), "13111d7fe3944a17f307a78b4d2b30c5")
        for _ in range(300):                                        # Decryption undoes encryption.
            state, block = self.aes(self.some(16)), self.some(16)
            self.lib.xo_aes128_encrypt(state, block, out)
            self.assertNotEqual(out.raw[:16], block)
            self.lib.xo_aes128_decrypt(state, out.raw[:16], out)
            self.assertEqual(out.raw[:16], block)

    def test_key_wrap(self):
        key, plain = bytes(range(16)), bytes.fromhex("00112233445566778899aabbccddeeff")
        wrapped = bytes.fromhex("1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5")    # RFC 3394, 4.1
        out = ctypes.create_string_buffer(b"\xa5" * 300, 300)
        self.assertEqual(self.lib.xo_aes_wrap(key, plain, 16, out), 1)
        self.assertEqual(out.raw[:25], wrapped + b"\xa5")
        out = ctypes.create_string_buffer(b"\xa5" * 300, 300)
        self.assertEqual(self.lib.xo_aes_unwrap(key, wrapped, 16, out), 1)
        self.assertEqual(out.raw[:17], plain + b"\xa5")
        for size in range(16, 257, 8):
            key, plain = self.some(16), self.some(size)
            wrapped = ctypes.create_string_buffer(b"\xa5" * 300, 300)
            self.assertEqual(self.lib.xo_aes_wrap(key, plain, size, wrapped), 1)
            self.assertEqual(wrapped.raw[size + 8:], b"\xa5" * (292 - size))
            out = ctypes.create_string_buffer(b"\xa5" * 300, 300)
            self.assertEqual(self.lib.xo_aes_unwrap(key, wrapped.raw[:size + 8], size, out), 1)
            self.assertEqual(out.raw, plain + b"\xa5" * (300 - size))
            # One wrong bit anywhere, or the wrong key: refused, and nothing is given back.
            damaged = bytearray(wrapped.raw[:size + 8])
            damaged[self.rng.randrange(size + 8)] ^= 1 << self.rng.randrange(8)
            self.assertEqual(self.lib.xo_aes_unwrap(key, bytes(damaged), size, out), 0)
            self.assertEqual(out.raw[:size], bytes(size))
            self.assertEqual(self.lib.xo_aes_unwrap(self.some(16), wrapped.raw[:size + 8], size, out), 0)
        for size in (0, 8, 15, 17, 264, 1000):                      # Sizes that are not accepted.
            self.assertEqual(self.lib.xo_aes_wrap(key, bytes(1100), size, out), 0)
            self.assertEqual(self.lib.xo_aes_unwrap(key, bytes(1100), size, out), 0)
        self.assertEqual(self.lib.xo_aes_wrap(None, plain, 16, out), 0)
        self.assertEqual(self.lib.xo_aes_unwrap(key, None, 16, out), 0)


if __name__ == "__main__":
    unittest.main()
