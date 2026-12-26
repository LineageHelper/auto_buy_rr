#include <windows.h>
#include <cstdio>
#include "../src/core.h"
#include "../src/updater.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main() {
    Gdiplus::GdiplusStartupInput gsi; ULONG_PTR tok; Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    std::vector<Cmd> c; std::wstring e;
    CHECK(ParseScript(L"# x\r\nCLICK 1 2 R\r\nREPEAT 3\r\nIFIMG a.png\r\nKEY ENTER\r\nELSE\r\nSTOP\r\nEND\r\nEND\r\n", c, e) && c.size() == 8);
    CHECK(c[1].jump == 7 && c[2].jump == 4 && c[4].jump == 6);
    CHECK(!ParseScript(L"REPEAT 2\n", c, e));
    CHECK(!ParseScript(L"END\n", c, e));
    CHECK(!ParseScript(L"FINDCLICK ..\\x.png\n", c, e));
    CHECK(!ParseScript(L"CLICK a b\n", c, e));
    Image scr; scr.w = 800; scr.h = 600; scr.px.resize(800 * 600);
    unsigned s = 1; for (auto& p : scr.px) { s = s * 1103515245 + 12345; p = 0xFF000000 | (s >> 8); }
    Image t; t.w = 40; t.h = 20;
    for (int y = 0; y < 20; ++y) for (int x = 0; x < 40; ++x) t.px.push_back(scr.px[(y + 333) * 800 + x + 512]);
    POINT p; CHECK(FindImage(scr, t, 10, p) && p.x == 532 && p.y == 343);
    CHECK(SavePng(t, L"t.png")); Image back; CHECK(LoadImageFile(L"t.png", back) && back.w == 40);
    CHECK(FindImage(scr, back, 0, p) && p.x == 532);
    for (auto& v : back.px) v ^= 0x00808080;
    CHECK(!FindImage(scr, back, 25, p));
    CHECK(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Release r;
    CHECK(ParseRelease("{\"tag_name\": \"build-7\",\"assets\":[{\"browser_download_url\":\"https://github.com/a/b/releases/download/build-7/AutoBuy.exe\"},"
                       "{\"browser_download_url\":\"https://github.com/a/b/releases/download/build-7/AutoBuy.exe.sha256\"}]}", r) && r.build == 7);
    Release r2; CHECK(!ParseRelease("{\"message\":\"Not Found\"}", r2));
    CHECK(WriteFileAll(L"a.exe", "old") && WriteFileAll(L"a.new", "new") && SwapExe(L"a.exe", L"a.new"));
    std::string d; CHECK(ReadFileAll(L"a.exe", d) && d == "new" && ReadFileAll(L"a.exe.old", d) && d == "old");
    Player pl; PlayOptions o; o.repeat = 2;
    CHECK(ParseScript(L"REPEAT 3\nWAIT 10\nEND\nMOVE 100 120\nCLICK 100 120\nKEY A\n", c, e) && pl.Run(c, o, e));
    POINT cur; GetCursorPos(&cur); CHECK(abs(cur.x - 100) <= 1 && abs(cur.y - 120) <= 1);
    printf("%s (%d)\n", fails ? "FAILED" : "ALL OK", fails);
    return fails;
}
