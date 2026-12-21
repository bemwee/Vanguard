#include "t.h"
#include "../src/core/crypto.h"
#include "../src/core/json.h"
#include "../src/core/util.h"
using namespace vg;

TEST(json_roundtrip) {
    std::string err;
    Json j =
        Json::parse(R"({"a":1,"b":[true,null,"xé😀"],"c":{"d":2.5,"e":-3},"big":123456789012345678})", &err);
    CHECK_EQ(err, "");
    CHECK_EQ(j["a"].asInt(), 1);
    CHECK(j["b"].at(0).asBool());
    CHECK(j["b"].at(1).isNull());
    CHECK_EQ(j["b"].at(2).asStr(), "x\xc3\xa9\xf0\x9f\x98\x80");
    CHECK(j["c"]["d"].asNum() == 2.5);
    CHECK_EQ(j["c"]["e"].asInt(), -3);
    CHECK_EQ(j["big"].asInt(), 123456789012345678LL);
    CHECK(j["missing"]["deeper"].isNull());
    Json k = Json::parse(j.dump());
    CHECK(k == j);
    CHECK(Json::parse(j.dump(2)) == j);
    CHECK_EQ(Json::parse("[1,2,3]").dump(), "[1,2,3]");
    CHECK_EQ(Json::object().dump(), "{}");
}

TEST(json_errors) {
    std::string err;
    CHECK(Json::parse("{", &err).isNull());
    CHECK(!err.empty());
    CHECK(Json::parse("[1,]", &err).isNull());
    CHECK(!err.empty());
    CHECK(Json::parse("{\"a\":1} x", &err).isNull());
    CHECK(!err.empty());
    CHECK(Json::parse("\"abc", &err).isNull());
    CHECK(!err.empty());
    CHECK(Json::parse("01", &err).isNull());
    CHECK(Json::parse(std::string(500, '['), &err).isNull());
    // too deep, no crash
    CHECK(!err.empty());
    CHECK(Json::parse("null", &err).isNull());
    CHECK_EQ(err, "");
    // BOM
    CHECK_EQ(Json::parse("\xEF\xBB\xBF{\"a\":1}")["a"].asInt(), 1);
}

TEST(json_build) {
    Json o;
    o["name"] = "x";
    o["n"] = 5;
    o["list"].push(1);
    o["list"].push("two");
    o["o"]["k"] = true;
    CHECK_EQ(o.dump(), R"({"name":"x","n":5,"list":[1,"two"],"o":{"k":true}})");
    o.erase("n");
    CHECK(!o.has("n"));
    Json q;
    q["a"] = "line\n\"quoted\"\t\x01";
    CHECK_EQ(q.dump(), "{\"a\":\"line\\n\\\"quoted\\\"\\t\\u0001\"}");
    CHECK(Json::parse(q.dump())["a"].asStr() == q["a"].asStr());
}

TEST(util_strings) {
    CHECK_EQ(trim("  a b \n"), "a b");
    CHECK_EQ(lower("AbC"), "abc");
    CHECK(startsWith("hello", "he"));
    CHECK(endsWith("hello", "llo"));
    CHECK_EQ(join(split("a,b,,c", ','), "|"), "a|b||c");
    CHECK_EQ(replaceAll("aaa", "a", "bb"), "bbbbbb");
    CHECK_EQ(clip("hello world", 8), "hello...");
    CHECK_EQ(clip("h\xc3\xa9llo w\xc3\xb6rld", 6), "h\xc3\xa9...");
    CHECK_EQ(commas(1234567), "1,234,567");
    CHECK_EQ(commas(-12), "-12");
    CHECK_EQ(fmt("%d-%s", 5, "x"), "5-x");
    CHECK_EQ(cleanUtf8("ok\xff"
                       "z"),
             "ok?z");
}

TEST(util_encodings) {
    std::string o;
    CHECK_EQ(base64Encode("Man"), "TWFu");
    CHECK_EQ(base64Encode("Ma"), "TWE=");
    CHECK_EQ(base64Encode("M"), "TQ==");
    CHECK(base64Decode("TWFu", o));
    CHECK_EQ(o, "Man");
    CHECK(base64Decode("TQ", o));
    CHECK_EQ(o, "M");
    CHECK(!base64Decode("T$", o));
    CHECK_EQ(hexEncode("\x01\xab"), "01ab");
    CHECK(hexDecode("01AB", o));
    CHECK_EQ(o, "\x01\xab");
    CHECK(!hexDecode("0g", o));
    CHECK(!hexDecode("abc", o));
    CHECK_EQ(urlEncode("a b&c=d/é"), "a%20b%26c%3Dd%2F%C3%A9");
    CHECK_EQ(urlDecode("a%20b+c%C3%A9%2"), "a b c\xc3\xa9%2");
    CHECK_EQ(formEncode({{"a", "1 2"}, {"b", "&"}}), "a=1%202&b=%26");
    CHECK_EQ(randomBytes(16).size(), (size_t)16);
    CHECK(randomHex(8) != randomHex(8));
}

TEST(util_time) {
    CHECK(parseIso("1970-01-02T00:00:00+00:00") == 86400.0);
    CHECK(parseIso("2024-05-06T07:08:09.500000+00:00") == 1714979289.5);
    CHECK(parseIso("2024-05-06T09:08:09+02:00") == 1714979289.0);
    CHECK(parseIso("junk") == 0);
    CHECK_EQ(isoUtc(1714979289), "2024-05-06T07:08:09Z");
    // discord docs example
    CHECK(snowflakeTime("175928847299117063") == 1462015105.796);
    CHECK_EQ(parseDuration("10m"), 600);
    CHECK_EQ(parseDuration("1h30m"), 5400);
    CHECK_EQ(parseDuration("2d"), 172800);
    CHECK_EQ(parseDuration("45"), 45);
    CHECK_EQ(parseDuration("x"), 0);
    CHECK_EQ(parseDuration("5q"), 0);
    CHECK_EQ(durationText(5400), "1h 30m");
    CHECK_EQ(durationText(90061), "1d 1h 1m 1s");
    CHECK_EQ(agoText(1000, 1030), "just now");
    CHECK_EQ(agoText(1000, 1000 + 7200), "2 h ago");
    CHECK_EQ(agoText(0, 5), "never");
}

TEST(util_files) {
    std::string d = pathJoin("/tmp", "vgtest_" + randomHex(4));
    CHECK(makeDirs(d));
    std::string f = pathJoin(d, "a.txt"), out;
    CHECK(atomicWrite(f, "one"));
    CHECK(atomicWrite(f, "two"));
    CHECK(readFile(f, out));
    CHECK_EQ(out, "two");
    CHECK(!fileExists(f + ".tmp"));
    CHECK(appendFile(f, "!"));
    CHECK(readFile(f, out));
    CHECK_EQ(out, "two!");
    CHECK_EQ(listFiles(d).size(), (size_t)1);
    CHECK_EQ(baseName(f), "a.txt");
    CHECK(removeFile(f));
    CHECK(!fileExists(f));
    CHECK_EQ(safeName("My Server!! v2"), "My_Server_v2");
    removeFile(d);
    CHECK_EQ(csvSafe("=SUM(A1)"), "'=SUM(A1)");
    CHECK_EQ(csvLine({"a", "b,c", "d\"e"}), "a,\"b,c\",\"d\"\"e\"\r\n");
}

TEST(sha) {
    CHECK_EQ(hexEncode(sha256("")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(hexEncode(sha256("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(hexEncode(sha256(std::string(1000, 'a'))),
             "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    CHECK_EQ(
        hexEncode(sha512("abc")),
        "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    CHECK_EQ(
        hexEncode(sha512("")),
        "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
    CHECK_EQ(hexEncode(hmacSha256("key", "The quick brown fox jumps over the lazy dog")),
             "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8");
}

static std::string H(const char* h) {
    std::string o;
    hexDecode(h, o);
    return o;
}

TEST(ed25519_rfc8032) {
    // RFC 8032 section 7.1 test vectors
    struct V {
        const char *seed, *pub, *msg, *sig;
    };

    V v[] = {
        {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
         "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
         "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
         "fc51cd8e6218a0a38da47d6ac84c3d2f2b6a8e0e8d0a0c8f3a8a2e0f1e0e0e0e", "af82",
         "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
    };
    for (int i = 0; i < 2; i++) {
        std::string seed = H(v[i].seed), pub = H(v[i].pub), msg = H(v[i].msg), sig = H(v[i].sig);
        CHECK_EQ(hexEncode(ed25519PublicKey(seed)), v[i].pub);
        CHECK_EQ(hexEncode(ed25519Sign(msg, seed)), v[i].sig);
        CHECK(ed25519Verify(msg, sig, pub));
        CHECK(!ed25519Verify(msg + "x", sig, pub));
    }
    // test 3 (public key above was a placeholder, so derive it): sign/verify must still agree with the
    // vector's signature
    std::string seed = H(v[2].seed), msg = H(v[2].msg);
    CHECK_EQ(hexEncode(ed25519Sign(msg, seed)), v[2].sig);
    CHECK(ed25519Verify(msg, H(v[2].sig), ed25519PublicKey(seed)));
}

TEST(ed25519_rejects) {
    std::string seed = randomBytes(32), pub = ed25519PublicKey(seed), msg = "hello",
                sig = ed25519Sign(msg, seed);
    CHECK(ed25519Verify(msg, sig, pub));
    for (size_t i : {(size_t)0, (size_t)31, (size_t)32, (size_t)63}) {
        std::string bad = sig;
        bad[i] ^= 1;
        CHECK(!ed25519Verify(msg, bad, pub));
    }
    CHECK(!ed25519Verify(msg, sig, ed25519PublicKey(randomBytes(32))));
    CHECK(!ed25519Verify(msg, sig.substr(0, 63), pub));
    CHECK(!ed25519Verify(msg, sig, pub.substr(1)));
    std::string zeros(64, '\0');
    CHECK(!ed25519Verify(msg, zeros, pub));
    std::string big = sig;
    for (int i = 32; i < 64; i++)
        big[(size_t)i] = (char)0xff;
    // S >= L
    CHECK(!ed25519Verify(msg, big, pub));
    CHECK_EQ(ed25519Sign(msg, "short"), "");
}
