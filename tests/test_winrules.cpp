// the Windows layer's own decisions (links, files, redirects) - plain logic, so they run here
#include "t.h"
#include "../src/platform/winrules.h"
#include "../src/core/util.h"
#include "../src/core/version.h"

using namespace vg::winrules;

TEST(winrules_urls_only_web_addresses) {
    CHECK(urlAllowed("https://discord.com/developers"));
    CHECK(urlAllowed("http://localhost:8765/callback"));
    CHECK(urlAllowed("HTTPS://GITHUB.COM/bemwee/Vanguard"));
    CHECK(!urlAllowed(""));
    CHECK(!urlAllowed("file:///C:/Windows/System32/calc.exe"));
    CHECK(!urlAllowed("calc.exe"));
    CHECK(!urlAllowed("javascript:alert(1)"));
    CHECK(!urlAllowed("ms-msdt:/id PCWDiagnostic"));
    CHECK(!urlAllowed("https://a.example/ b"));
    CHECK(!urlAllowed(std::string("https://a.example/\r\nx")));
    CHECK(!urlAllowed("\\\\server\\share\\x"));
}

TEST(winrules_paths_never_start_programs) {
    CHECK(pathOpenAllowed("C:\\Users\\me\\AppData\\Roaming\\VanguardRestore"));
    CHECK(pathOpenAllowed("C:\\Users\\me\\Documents\\issued_keys.txt"));
    CHECK(pathOpenAllowed("D:/backups/server.json"));
    CHECK(pathOpenAllowed("C:\\folder.with.dots\\data"));
    CHECK(!pathOpenAllowed(""));
    CHECK(!pathOpenAllowed("C:\\Windows\\System32\\calc.exe"));
    CHECK(!pathOpenAllowed("C:\\x\\run.BAT"));
    CHECK(!pathOpenAllowed("C:\\x\\run.ps1"));
    CHECK(!pathOpenAllowed("C:\\x\\setup.msi"));
    CHECK(!pathOpenAllowed("C:\\x\\shortcut.lnk"));
    // Windows drops trailing dots and spaces
    CHECK(!pathOpenAllowed("C:\\x\\evil.exe. "));
    CHECK(!pathOpenAllowed("C:\\x\\script.js"));
    // a link is not a path
    CHECK(!pathOpenAllowed("https://example.com"));
    CHECK(!pathOpenAllowed(std::string("C:\\x\\a\nb")));
}

TEST(winrules_dialog_filter_is_a_double_nul_list) {
    std::wstring f = dialogFilter("*.json;*.csv");
    std::wstring want = L"Files (*.json;*.csv)";
    want.push_back(L'\0');
    want += L"*.json;*.csv";
    want.push_back(L'\0');
    want += L"All files";
    want.push_back(L'\0');
    want += L"*.*";
    want.push_back(L'\0');
    want.push_back(L'\0');
    CHECK(f == want);
    std::wstring any = dialogFilter("");
    CHECK(any.find(L"*.*") != std::wstring::npos);
    CHECK(any.size() >= 4u && any[any.size() - 1] == L'\0' && any[any.size() - 2] == L'\0');
    // nothing that could break the list apart
    std::wstring odd = dialogFilter("*.a|b;<x>");
    CHECK(odd.find(L'|') == std::wstring::npos);
}

TEST(winrules_parse_urls) {
    ParsedUrl u = parseUrl("https://api.github.com/repos/bemwee/Vanguard/releases?per_page=5");
    CHECK(u.ok);
    CHECK_EQ(u.scheme, "https");
    CHECK_EQ(u.host, "api.github.com");
    CHECK_EQ(u.port, 443);
    CHECK_EQ(u.path, "/repos/bemwee/Vanguard/releases?per_page=5");
    ParsedUrl g = parseUrl("wss://gateway.discord.gg/?v=10&encoding=json");
    CHECK(g.ok);
    CHECK(g.secure());
    CHECK_EQ(g.host, "gateway.discord.gg");
    CHECK_EQ(g.path, "/?v=10&encoding=json");
    ParsedUrl l = parseUrl("http://localhost:8765");
    CHECK(l.ok);
    CHECK_EQ(l.port, 8765);
    CHECK_EQ(l.path, "/");
    CHECK(!l.secure());
    ParsedUrl q = parseUrl("https://example.com?x=1");
    CHECK(q.ok);
    CHECK_EQ(q.path, "/?x=1");
    ParsedUrl v6 = parseUrl("http://[::1]:9000/a");
    CHECK(v6.ok);
    CHECK_EQ(v6.host, "::1");
    CHECK_EQ(v6.port, 9000);
    ParsedUrl cred = parseUrl("https://user:pw@example.com/x#frag");
    CHECK(cred.ok);
    CHECK_EQ(cred.host, "example.com");
    CHECK_EQ(cred.path, "/x");
    CHECK(!parseUrl("ftp://example.com/").ok);
    CHECK(!parseUrl("example.com/x").ok);
    CHECK(!parseUrl("https:///nohost").ok);
    CHECK(!parseUrl("https://example.com:99999/").ok);
    CHECK(!parseUrl("https://example.com:80a/").ok);
    CHECK(!parseUrl("https://exa mple.com/").ok);
    CHECK(!parseUrl("").ok);
    CHECK_EQ(parseUrl("https://example.com:8443/x").origin(), "https://example.com:8443");
    CHECK_EQ(parseUrl("https://example.com:443/x").origin(), "https://example.com");
}

TEST(winrules_redirects) {
    std::string base = "https://api.github.com/repos/bemwee/Vanguard/releases/assets/5";
    CHECK_EQ(resolveLocation(base, "https://objects.githubusercontent.com/x?y=1"),
             "https://objects.githubusercontent.com/x?y=1");
    CHECK_EQ(resolveLocation(base, "/other/path?z=2"), "https://api.github.com/other/path?z=2");
    CHECK_EQ(resolveLocation(base, "//cdn.example.com/file"), "https://cdn.example.com/file");
    CHECK_EQ(resolveLocation(base, "6"), "https://api.github.com/repos/bemwee/Vanguard/releases/assets/6");
    CHECK_EQ(resolveLocation("http://localhost:8765/a/b?x=1", "c"), "http://localhost:8765/a/c");
    CHECK_EQ(resolveLocation(base, ""), "");
    CHECK_EQ(resolveLocation(base, "ftp://example.com/x"), "");
    CHECK_EQ(resolveLocation("not a url", "/x"), "");
    CHECK_EQ(redirectMethod(301, "POST"), "GET");
    CHECK_EQ(redirectMethod(302, "post"), "GET");
    CHECK_EQ(redirectMethod(303, "PUT"), "GET");
    CHECK_EQ(redirectMethod(303, "HEAD"), "HEAD");
    CHECK_EQ(redirectMethod(307, "POST"), "POST");
    CHECK_EQ(redirectMethod(308, "PUT"), "PUT");
    CHECK_EQ(redirectMethod(302, "GET"), "GET");
}

TEST(winrules_header_values_cannot_smuggle_headers) {
    CHECK_EQ(cleanHeaderValue("Bot abc.def"), "Bot abc.def");
    CHECK_EQ(cleanHeaderValue("x\r\nEvil: 1"), "xEvil: 1");
    CHECK_EQ(cleanHeaderValue("  padded \n"), "padded");
    CHECK_EQ(cleanHeaderValue(std::string("a\0b", 3)), "ab");
}

// the version in the exe's Properties (vanguard.rc) must be the version the program reports (version.h)
TEST(winrules_resource_version_matches_version_h) {
    std::string rc;
    // run from somewhere else: nothing to compare
    if (!vg::readFile("src/platform/vanguard.rc", rc) && !vg::readFile("../src/platform/vanguard.rc", rc))
        return;
    std::string text = "#define VG_VERSION_TEXT \"" + std::string(VG_VERSION) + "\"";
    CHECK(rc.find(text) != std::string::npos);
    std::string commas = VG_VERSION;
    for (char& c : commas)
        if (c == '.')
            c = ',';
    CHECK(rc.find("#define VG_VERSION_NUMBER " + commas + ",0") != std::string::npos);
    std::string man;
    if (vg::readFile("src/platform/vanguard.manifest", man) ||
        vg::readFile("../src/platform/vanguard.manifest", man))
        CHECK(man.find("version=\"" + std::string(VG_VERSION) + ".0\"") != std::string::npos);
}
