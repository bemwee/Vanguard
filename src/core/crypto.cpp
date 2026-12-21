#include "crypto.h"
#include <cstdint>
#include <cstring>

namespace vg {

// SHA-256
namespace {
const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr32(uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

// namespace
}  // namespace

std::string sha256(const std::string& data) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::string m = data;
    uint64_t bits = (uint64_t)data.size() * 8;
    m += (char)0x80;
    while (m.size() % 64 != 56)
        m += (char)0;
    for (int i = 7; i >= 0; i--)
        m += (char)((bits >> (i * 8)) & 0xFF);
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = ((uint32_t)(uint8_t)m[off + (size_t)i * 4] << 24) |
                   ((uint32_t)(uint8_t)m[off + (size_t)i * 4 + 1] << 16) |
                   ((uint32_t)(uint8_t)m[off + (size_t)i * 4 + 2] << 8) | (uint8_t)m[off + (size_t)i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25), ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K256[i] + w[i];
            uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22), mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
    std::string o;
    for (int i = 0; i < 8; i++)
        for (int k = 3; k >= 0; k--)
            o += (char)((h[i] >> (k * 8)) & 0xFF);
    return o;
}

std::string hmacSha256(const std::string& key, const std::string& data) {
    std::string k = key.size() > 64 ? sha256(key) : key;
    k.resize(64, '\0');
    std::string ip(64, '\0'), op(64, '\0');
    for (int i = 0; i < 64; i++) {
        ip[(size_t)i] = (char)(k[(size_t)i] ^ 0x36);
        op[(size_t)i] = (char)(k[(size_t)i] ^ 0x5c);
    }
    return sha256(op + sha256(ip + data));
}

// SHA-512
namespace {
const uint64_t K512[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL};

inline uint64_t rotr64(uint64_t x, int n) {
    return (x >> n) | (x << (64 - n));
}

// namespace
}  // namespace

std::string sha512(const std::string& data) {
    uint64_t h[8] = {0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL,
                     0xa54ff53a5f1d36f1ULL, 0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
                     0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};
    std::string m = data;
    uint64_t bits = (uint64_t)data.size() * 8;
    m += (char)0x80;
    while (m.size() % 128 != 112)
        m += (char)0;
    // high 64 bits of the 128-bit length
    for (int i = 0; i < 8; i++)
        m += (char)0;
    for (int i = 7; i >= 0; i--)
        m += (char)((bits >> (i * 8)) & 0xFF);
    for (size_t off = 0; off < m.size(); off += 128) {
        uint64_t w[80];
        for (int i = 0; i < 16; i++) {
            uint64_t v = 0;
            for (int k = 0; k < 8; k++)
                v = (v << 8) | (uint8_t)m[off + (size_t)i * 8 + (size_t)k];
            w[i] = v;
        }
        for (int i = 16; i < 80; i++) {
            uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
            uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 80; i++) {
            uint64_t S1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41), ch = (e & f) ^ (~e & g);
            uint64_t t1 = hh + S1 + ch + K512[i] + w[i];
            uint64_t S0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39), mj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t t2 = S0 + mj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
    std::string o;
    for (int i = 0; i < 8; i++)
        for (int k = 7; k >= 0; k--)
            o += (char)((h[i] >> (k * 8)) & 0xFF);
    return o;
}

// Ed25519 (after TweetNaCl, public domain)
namespace {
typedef long long i64;
typedef unsigned long long u64;
typedef unsigned char u8;
typedef i64 gf[16];

const gf gf0 = {0};
const gf gf1 = {1};

struct Consts {
    gf D, D2, X, Y, I;
    Consts();
};

void set25519(gf r, const gf a) {
    for (int i = 0; i < 16; i++)
        r[i] = a[i];
}

void car25519(gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        i64 c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * 65536;
    }
}

void sel25519(gf p, gf q, int b) {
    i64 c = ~((i64)b - 1);
    for (int i = 0; i < 16; i++) {
        i64 t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void pack25519(u8* o, const gf n) {
    gf m, t;
    for (int i = 0; i < 16; i++)
        t[i] = n[i];
    car25519(t);
    car25519(t);
    car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) {
        o[2 * i] = (u8)(t[i] & 0xff);
        o[2 * i + 1] = (u8)(t[i] >> 8);
    }
}

int verify32(const u8* x, const u8* y) {
    unsigned d = 0;
    for (int i = 0; i < 32; i++)
        d |= (unsigned)(x[i] ^ y[i]);
    return (1 & ((d - 1) >> 8)) - 1;
}

int neq25519(const gf a, const gf b) {
    u8 c[32], d[32];
    pack25519(c, a);
    pack25519(d, b);
    return verify32(c, d);
}

u8 par25519(const gf a) {
    u8 d[32];
    pack25519(d, a);
    return d[0] & 1;
}

void unpack25519(gf o, const u8* n) {
    for (int i = 0; i < 16; i++)
        o[i] = n[2 * i] + ((i64)n[2 * i + 1] << 8);
    o[15] &= 0x7fff;
}

void A(gf o, const gf a, const gf b) {
    for (int i = 0; i < 16; i++)
        o[i] = a[i] + b[i];
}

void Z(gf o, const gf a, const gf b) {
    for (int i = 0; i < 16; i++)
        o[i] = a[i] - b[i];
}

void M(gf o, const gf a, const gf b) {
    i64 t[31];
    for (int i = 0; i < 31; i++)
        t[i] = 0;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++)
            t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++)
        t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++)
        o[i] = t[i];
    car25519(o);
    car25519(o);
}

void S(gf o, const gf a) {
    M(o, a, a);
}

void inv25519(gf o, const gf i) {
    gf c;
    for (int a = 0; a < 16; a++)
        c[a] = i[a];
    for (int a = 253; a >= 0; a--) {
        S(c, c);
        if (a != 2 && a != 4)
            M(c, c, i);
    }
    for (int a = 0; a < 16; a++)
        o[a] = c[a];
}

void pow2523(gf o, const gf i) {
    gf c;
    for (int a = 0; a < 16; a++)
        c[a] = i[a];
    for (int a = 250; a >= 0; a--) {
        S(c, c);
        if (a != 1)
            M(c, c, i);
    }
    for (int a = 0; a < 16; a++)
        o[a] = c[a];
}

// general exponentiation (used once, to derive sqrt(-1)); exponent is little-endian bytes
void gfpow(gf o, const gf a, const u8* e, int nbytes) {
    gf r, b;
    set25519(r, gf1);
    set25519(b, a);
    for (int i = 0; i < nbytes * 8; i++) {
        if ((e[i / 8] >> (i % 8)) & 1)
            M(r, r, b);
        S(b, b);
    }
    set25519(o, r);
}

void addp(gf p[4], gf q[4], const gf D2) {
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]);
    Z(t, q[1], q[0]);
    M(a, a, t);
    A(b, p[0], p[1]);
    A(t, q[0], q[1]);
    M(b, b, t);
    M(c, p[3], q[3]);
    M(c, c, D2);
    M(d, p[2], q[2]);
    A(d, d, d);
    Z(e, b, a);
    Z(f, d, c);
    A(g, d, c);
    A(h, b, a);
    M(p[0], e, f);
    M(p[1], h, g);
    M(p[2], g, f);
    M(p[3], e, h);
}

void cswap(gf p[4], gf q[4], u8 b) {
    for (int i = 0; i < 4; i++)
        sel25519(p[i], q[i], b);
}

void packp(u8* r, gf p[4]) {
    gf tx, ty, zi;
    inv25519(zi, p[2]);
    M(tx, p[0], zi);
    M(ty, p[1], zi);
    pack25519(r, ty);
    r[31] ^= (u8)(par25519(tx) << 7);
}

void scalarmult(gf p[4], gf q[4], const u8* s, const gf D2) {
    set25519(p[0], gf0);
    set25519(p[1], gf1);
    set25519(p[2], gf1);
    set25519(p[3], gf0);
    for (int i = 255; i >= 0; --i) {
        u8 b = (u8)((s[i / 8] >> (i & 7)) & 1);
        cswap(p, q, b);
        addp(q, p, D2);
        addp(p, p, D2);
        cswap(p, q, b);
    }
}

void scalarbase(gf p[4], const u8* s, const Consts& c) {
    gf q[4];
    set25519(q[0], c.X);
    set25519(q[1], c.Y);
    set25519(q[2], gf1);
    M(q[3], c.X, c.Y);
    scalarmult(p, q, s, c.D2);
}

const u64 L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                   0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                   0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

void modL(u8* r, i64 x[64]) {
    i64 carry, i, j;
    for (i = 63; i >= 32; --i) {
        carry = 0;
        for (j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * (i64)L[j - (i - 32)];
            carry = (x[j] + 128) >> 8;
            x[j] -= carry * 256;
        }
        x[j] += carry;
        x[i] = 0;
    }
    carry = 0;
    for (j = 0; j < 32; j++) {
        x[j] += carry - (x[31] >> 4) * (i64)L[j];
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (j = 0; j < 32; j++)
        x[j] -= carry * (i64)L[j];
    for (i = 0; i < 32; i++) {
        x[i + 1] += x[i] >> 8;
        r[i] = (u8)(x[i] & 255);
    }
}

void reduce(u8* r) {
    i64 x[64];
    for (int i = 0; i < 64; i++)
        x[i] = (i64)(u64)r[i];
    for (int i = 0; i < 64; i++)
        r[i] = 0;
    modL(r, x);
}

int unpackneg(gf r[4], const u8 p[32], const Consts& c) {
    gf t, chk, num, den, den2, den4, den6;
    set25519(r[2], gf1);
    unpack25519(r[1], p);
    S(num, r[1]);
    M(den, num, c.D);
    Z(num, num, r[2]);
    A(den, r[2], den);
    S(den2, den);
    S(den4, den2);
    M(den6, den4, den2);
    M(t, den6, num);
    M(t, t, den);
    pow2523(t, t);
    M(t, t, num);
    M(t, t, den);
    M(t, t, den);
    M(r[0], t, den);
    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num))
        M(r[0], r[0], c.I);
    S(chk, r[0]);
    M(chk, chk, den);
    if (neq25519(chk, num))
        return -1;
    if (par25519(r[0]) == (p[31] >> 7))
        Z(r[0], gf0, r[0]);
    M(r[3], r[0], r[1]);
    return 0;
}

Consts::Consts() {
    gf a, b, inv;
    // D = -121665 / 121666
    gf n121665 = {0xDB41, 1}, n121666 = {0xDB42, 1};
    inv25519(inv, n121666);
    Z(a, gf0, n121665);
    M(D, a, inv);
    A(D2, D, D);
    // I = sqrt(-1) = 2^((p-1)/4), (p-1)/4 = 2^253 - 5
    u8 e[32];
    for (int i = 0; i < 32; i++)
        e[i] = 0xFF;
    e[0] = 0xFB;
    e[31] = 0x1F;
    gf two = {2};
    gfpow(I, two, e, 32);
    // Y = 4/5 ; X = the even x of that point (the standard base point)
    gf n4 = {4}, n5 = {5};
    inv25519(inv, n5);
    M(Y, n4, inv);
    set25519(X, gf0);
    u8 enc[32];
    // sign bit stays 0 (x even)
    pack25519(enc, Y);
    gf pt[4];
    // unpackneg returns the point with x of parity != sign bit; with sign 0 that is the ODD root, so negate
    // it for the even one
    // (D and I are already set; unpackneg only needs those)
    Consts tmp = *this;
    if (unpackneg(pt, enc, tmp) == 0)
        Z(X, gf0, pt[0]);
    (void)b;
}

const Consts& K() {
    static const Consts c;
    return c;
}

std::string toStr(const u8* p, size_t n) {
    return std::string((const char*)p, n);
}

// namespace
}  // namespace

std::string ed25519PublicKey(const std::string& seed) {
    if (seed.size() != 32)
        return std::string();
    std::string d = sha512(seed);
    u8 dd[64];
    std::memcpy(dd, d.data(), 64);
    dd[0] &= 248;
    dd[31] &= 127;
    dd[31] |= 64;
    gf p[4];
    u8 pk[32];
    scalarbase(p, dd, K());
    packp(pk, p);
    return toStr(pk, 32);
}

std::string ed25519Sign(const std::string& message, const std::string& seed) {
    if (seed.size() != 32)
        return std::string();
    const Consts& c = K();
    std::string dh = sha512(seed);
    u8 d[64];
    std::memcpy(d, dh.data(), 64);
    d[0] &= 248;
    d[31] &= 127;
    d[31] |= 64;
    gf p[4];
    u8 pk[32];
    scalarbase(p, d, c);
    packp(pk, p);
    // r = H(prefix || M) mod L
    u8 r[64];
    {
        std::string t = toStr(d + 32, 32) + message;
        std::string h = sha512(t);
        std::memcpy(r, h.data(), 64);
    }
    reduce(r);
    u8 R[32];
    scalarbase(p, r, c);
    packp(R, p);
    // h = H(R || A || M) mod L
    u8 h[64];
    {
        std::string t = toStr(R, 32) + toStr(pk, 32) + message;
        std::string hh = sha512(t);
        std::memcpy(h, hh.data(), 64);
    }
    reduce(h);
    i64 x[64];
    for (int i = 0; i < 64; i++)
        x[i] = 0;
    for (int i = 0; i < 32; i++)
        x[i] = (i64)(u64)r[i];
    for (int i = 0; i < 32; i++)
        for (int j = 0; j < 32; j++)
            x[i + j] += (i64)h[i] * (i64)(u64)d[j];
    u8 s[32];
    modL(s, x);
    return toStr(R, 32) + toStr(s, 32);
}

bool ed25519Verify(const std::string& message, const std::string& sig, const std::string& pub) {
    if (sig.size() != 64 || pub.size() != 32)
        return false;
    const Consts& c = K();
    gf p[4], q[4];
    if (unpackneg(q, (const u8*)pub.data(), c))
        return false;
    // reject S >= L (malleability)
    {
        const u8* s = (const u8*)sig.data() + 32;
        bool lt = false;
        for (int i = 31; i >= 0; i--) {
            if (s[i] < L[i]) {
                lt = true;
                break;
            }
            if (s[i] > L[i])
                break;
        }
        if (!lt)
            return false;
    }
    u8 h[64];
    {
        std::string t = sig.substr(0, 32) + pub + message;
        std::string hh = sha512(t);
        std::memcpy(h, hh.data(), 64);
    }
    reduce(h);
    scalarmult(p, q, h, c.D2);
    scalarbase(q, (const u8*)sig.data() + 32, c);
    addp(p, q, c.D2);
    u8 t[32];
    packp(t, p);
    return verify32((const u8*)sig.data(), t) == 0;
}

// namespace vg
}  // namespace vg
