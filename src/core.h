// Скрипт макроса, поиск картинки, ввод мыши/клавиатуры.
#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cwctype>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

inline std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
inline std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
inline std::wstring Upper(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towupper(c);
    return s;
}

// ---------- файлы ----------
inline bool ReadFileAll(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    out.clear();
    char buf[65536];
    DWORD got = 0;
    BOOL ok;
    while ((ok = ReadFile(h, buf, sizeof buf, &got, nullptr)) && got) out.append(buf, got);
    CloseHandle(h);
    return ok != FALSE;
}
// Пишем через временный файл, чтобы сбой не испортил макрос.
inline bool WriteFileAll(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD done = 0;
    bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &done, nullptr) && done == data.size();
    CloseHandle(h);
    if (ok) ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

// ---------- скрипт ----------
enum class Op { Wait, Move, Click, Down, Up, Wheel, Key, KeyDown, KeyUp, FindClick, WaitImg, IfImg, IfNoImg, Else, Repeat, End, Stop };

struct Cmd {
    Op op = Op::Stop;
    int x = 0, y = 0;       // координаты; для WAIT/REPEAT/WHEEL значение в x
    int button = 0;         // 0 левая, 1 правая, 2 средняя
    int vk = 0;
    int timeout = 5000;
    std::wstring image;
    size_t jump = 0;        // IF/ELSE/REPEAT/END: парная команда
    int line = 0;
};

inline int KeyFromName(const std::wstring& raw) {
    static const std::map<std::wstring, int> names = {
        {L"ENTER", VK_RETURN}, {L"ESC", VK_ESCAPE}, {L"SPACE", VK_SPACE}, {L"TAB", VK_TAB},
        {L"BACKSPACE", VK_BACK}, {L"SHIFT", VK_SHIFT}, {L"CTRL", VK_CONTROL}, {L"ALT", VK_MENU},
        {L"UP", VK_UP}, {L"DOWN", VK_DOWN}, {L"LEFT", VK_LEFT}, {L"RIGHT", VK_RIGHT},
        {L"DELETE", VK_DELETE}, {L"INSERT", VK_INSERT}, {L"HOME", VK_HOME}, {L"END", VK_END},
        {L"PGUP", VK_PRIOR}, {L"PGDN", VK_NEXT}};
    std::wstring s = Upper(raw);
    auto it = names.find(s);
    if (it != names.end()) return it->second;
    if (s.size() == 1 && ((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'0' && s[0] <= L'9'))) return s[0];
    wchar_t* end = nullptr;
    if (s.size() >= 2 && s[0] == L'F') {
        long n = wcstol(s.c_str() + 1, &end, 10);
        if (!*end && n >= 1 && n <= 24) return VK_F1 + (int)n - 1;
    }
    if (s.size() >= 2 && s[0] == L'#') {   // #13 — код виртуальной клавиши
        long n = wcstol(s.c_str() + 1, &end, 10);
        if (!*end && n > 0 && n < 255) return (int)n;
    }
    return 0;
}

inline bool ToInt(const std::wstring& s, int& v) {
    wchar_t* end = nullptr;
    long n = wcstol(s.c_str(), &end, 10);
    if (s.empty() || *end || n < -1000000 || n > 100000000) return false;
    v = (int)n;
    return true;
}

// Имя картинки не должно выводить за пределы папки images.
inline bool SafeImageName(const std::wstring& s) {
    return !s.empty() && s.find_first_of(L"\\/:") == std::wstring::npos;
}

inline bool ParseScript(const std::wstring& text, std::vector<Cmd>& out, std::wstring& err) {
    out.clear();
    std::vector<size_t> stack;
    std::wstringstream all(text);
    std::wstring line;
    int no = 0;
    auto fail = [&](const std::wstring& m) {
        err = L"Строка " + std::to_wstring(no) + L": " + m;
        out.clear();
        return false;
    };
    while (std::getline(all, line)) {
        ++no;
        std::wstringstream ls(line);
        std::vector<std::wstring> t;
        for (std::wstring w; ls >> w;) t.push_back(w);
        if (t.empty() || t[0][0] == L'#') continue;
        std::wstring name = Upper(t[0]);
        Cmd c;
        c.line = no;
        size_t n = t.size() - 1;
        auto num = [&](size_t i, int& v) { return i < t.size() && ToInt(t[i], v); };
        auto button = [&](size_t i) {
            if (i >= t.size()) return true;
            std::wstring b = Upper(t[i]);
            if (b == L"L") c.button = 0;
            else if (b == L"R") c.button = 1;
            else if (b == L"M") c.button = 2;
            else return false;
            return true;
        };
        if (name == L"WAIT") {
            c.op = Op::Wait;
            if (n != 1 || !num(1, c.x) || c.x < 0) return fail(L"WAIT миллисекунды");
        } else if (name == L"MOVE") {
            c.op = Op::Move;
            if (n != 2 || !num(1, c.x) || !num(2, c.y)) return fail(L"MOVE x y");
        } else if (name == L"CLICK" || name == L"MOUSEDOWN" || name == L"MOUSEUP") {
            c.op = name == L"CLICK" ? Op::Click : name == L"MOUSEDOWN" ? Op::Down : Op::Up;
            if (n < 2 || n > 3 || !num(1, c.x) || !num(2, c.y) || !button(3)) return fail(name + L" x y [L|R|M]");
        } else if (name == L"WHEEL") {
            c.op = Op::Wheel;
            if (n != 1 || !num(1, c.x)) return fail(L"WHEEL 120 или -120");
        } else if (name == L"KEY" || name == L"KEYDOWN" || name == L"KEYUP") {
            c.op = name == L"KEY" ? Op::Key : name == L"KEYDOWN" ? Op::KeyDown : Op::KeyUp;
            if (n != 1 || !(c.vk = KeyFromName(t[1]))) return fail(name + L" клавиша (A, 5, F2, ENTER, #13)");
        } else if (name == L"FINDCLICK" || name == L"WAITIMG" || name == L"IFIMG" || name == L"IFNOIMG") {
            c.op = name == L"FINDCLICK" ? Op::FindClick : name == L"WAITIMG" ? Op::WaitImg
                 : name == L"IFIMG" ? Op::IfImg : Op::IfNoImg;
            if (c.op == Op::IfImg || c.op == Op::IfNoImg) c.timeout = 0;
            if (n < 1 || !SafeImageName(t[1])) return fail(name + L" картинка.png [таймаут_мс] [L|R|M]");
            c.image = t[1];
            if (n >= 2 && (!num(2, c.timeout) || c.timeout < 0)) return fail(L"таймаут должен быть числом");
            if (n > 3 || !button(3)) return fail(L"лишние или неверные параметры");
        } else if (name == L"REPEAT") {
            c.op = Op::Repeat;
            if (n != 1 || !num(1, c.x) || c.x < 0) return fail(L"REPEAT количество");
        } else if (name == L"ELSE") {
            c.op = Op::Else;
            if (stack.empty() || (out[stack.back()].op != Op::IfImg && out[stack.back()].op != Op::IfNoImg))
                return fail(L"ELSE без IFIMG");
            out[stack.back()].jump = out.size();
            stack.back() = out.size();
        } else if (name == L"END") {
            c.op = Op::End;
            if (stack.empty()) return fail(L"лишний END");
            c.jump = stack.back();
            out[stack.back()].jump = out.size();
            stack.pop_back();
        } else if (name == L"STOP") {
            c.op = Op::Stop;
        } else {
            return fail(L"неизвестная команда " + t[0]);
        }
        if (c.op == Op::IfImg || c.op == Op::IfNoImg || c.op == Op::Repeat) stack.push_back(out.size());
        out.push_back(c);
    }
    if (!stack.empty()) {
        no = out[stack.back()].line;
        return fail(L"блок не закрыт командой END");
    }
    return true;
}

// ---------- картинки ----------
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    bool empty() const { return px.empty(); }
};

inline bool LoadImageFile(const std::wstring& path, Image& img) {
    Gdiplus::Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    img.w = (int)bmp.GetWidth();
    img.h = (int)bmp.GetHeight();
    Gdiplus::Rect r(0, 0, img.w, img.h);
    Gdiplus::BitmapData d;
    if (bmp.LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &d) != Gdiplus::Ok) return false;
    img.px.resize((size_t)img.w * img.h);
    for (int y = 0; y < img.h; ++y)
        memcpy(&img.px[(size_t)y * img.w], (const char*)d.Scan0 + (ptrdiff_t)y * d.Stride, (size_t)img.w * 4);
    bmp.UnlockBits(&d);
    return !img.empty();
}

inline bool SavePng(const Image& img, const std::wstring& path) {
    static const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    Gdiplus::Bitmap bmp(img.w, img.h, img.w * 4, PixelFormat32bppRGB, (BYTE*)img.px.data());
    return bmp.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
}

inline bool CaptureScreen(Image& img, int& ox, int& oy) {
    ox = GetSystemMetrics(SM_XVIRTUALSCREEN);
    oy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (dib) {
        HGDIOBJ old = SelectObject(mem, dib);
        ok = BitBlt(mem, 0, 0, w, h, screen, ox, oy, SRCCOPY | CAPTUREBLT) != FALSE;
        GdiFlush();
        if (ok) {
            img.w = w;
            img.h = h;
            img.px.assign((uint32_t*)bits, (uint32_t*)bits + (size_t)w * h);
        }
        SelectObject(mem, old);
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}

// tol — допуск на канал 0..255; до 2% пикселей могут не совпасть.
inline bool FindImage(const Image& scr, const Image& t, int tol, POINT& center) {
    if (t.empty() || t.w > scr.w || t.h > scr.h) return false;
    size_t n = (size_t)t.w * t.h, maxBad = n / 50;
    // Обходим шаблон вразброс: несовпадение обнаруживается быстрее.
    size_t step = 7919 % n;
    auto gcd = [](size_t a, size_t b) { while (b) { size_t r = a % b; a = b; b = r; } return a; };
    if (!step) step = 1;
    while (gcd(step, n) != 1) ++step;
    std::vector<std::pair<size_t, uint32_t>> order(n);
    for (size_t i = 0, k = 0; i < n; ++i, k = (k + step) % n)
        order[i] = {(k / t.w) * scr.w + k % t.w, t.px[k]};
    for (int y = 0; y <= scr.h - t.h; ++y)
        for (int x = 0; x <= scr.w - t.w; ++x) {
            const uint32_t* base = &scr.px[(size_t)y * scr.w + x];
            size_t bad = 0;
            for (const auto& p : order) {
                uint32_t a = base[p.first], b = p.second;
                if (std::abs((int)(a & 255) - (int)(b & 255)) > tol ||
                    std::abs((int)((a >> 8) & 255) - (int)((b >> 8) & 255)) > tol ||
                    std::abs((int)((a >> 16) & 255) - (int)((b >> 16) & 255)) > tol)
                    if (++bad > maxBad) break;
            }
            if (bad <= maxBad) {
                center = {x + t.w / 2, y + t.h / 2};
                return true;
            }
        }
    return false;
}

// ---------- ввод ----------
const ULONG_PTR OWN_INPUT = 0x41425559;

inline void MouseEvent(int x, int y, DWORD flags, DWORD data = 0, bool move = true) {
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    in.mi.mouseData = data;
    in.mi.dwExtraInfo = OWN_INPUT;
    if (move) {
        int ox = GetSystemMetrics(SM_XVIRTUALSCREEN), oy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        in.mi.dx = MulDiv(x - ox, 65535, w > 1 ? w - 1 : 1);
        in.mi.dy = MulDiv(y - oy, 65535, h > 1 ? h - 1 : 1);
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    }
    SendInput(1, &in, sizeof in);
}
inline DWORD ButtonFlag(int b, bool down) {
    static const DWORD f[3][2] = {{MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN},
                                  {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN},
                                  {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}};
    return f[b][down];
}
inline void KeyEvent(int vk, bool down) {
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in.ki.wVk = (WORD)vk;
    in.ki.wScan = (WORD)sc;   // игры часто читают скан-код
    bool ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE ||
               vk == VK_RCONTROL || vk == VK_RMENU;
    in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    in.ki.dwExtraInfo = OWN_INPUT;
    SendInput(1, &in, sizeof in);
}

// ---------- проигрывание ----------
struct PlayOptions {
    std::wstring imageDir;
    int repeat = 1;       // 0 — пока не остановят
    int speed = 100;      // % скорости для WAIT
    int tolerance = 25;
    int clickDelay = 60;  // удержание кнопки/клавиши, мс
};

class Player {
public:
    std::atomic<bool> stop{false};

    bool Run(const std::vector<Cmd>& cmds, const PlayOptions& o, std::wstring& err) {
        std::map<std::wstring, Image> cache;
        for (const auto& c : cmds)
            if (!c.image.empty() && !cache.count(c.image) && !LoadImageFile(o.imageDir + L"\\" + c.image, cache[c.image])) {
                err = L"Строка " + std::to_wstring(c.line) + L": не открылась картинка " + c.image;
                return false;
            }
        std::set<int> keys, buttons;
        bool ok = true;
        for (int round = 0; ok && !stop && (o.repeat == 0 || round < o.repeat); ++round) {
            std::map<size_t, int> loops;
            for (size_t i = 0; ok && !stop && i < cmds.size(); ++i) {
                const Cmd& c = cmds[i];
                switch (c.op) {
                case Op::Wait: Sleep_((long long)c.x * 100 / (o.speed > 0 ? o.speed : 100)); break;
                case Op::Move: MouseEvent(c.x, c.y, 0); break;
                case Op::Click: Click(c.x, c.y, c.button, o.clickDelay); break;
                case Op::Down: buttons.insert(c.button); MouseEvent(c.x, c.y, ButtonFlag(c.button, true)); break;
                case Op::Up: buttons.erase(c.button); MouseEvent(c.x, c.y, ButtonFlag(c.button, false)); break;
                case Op::Wheel: MouseEvent(0, 0, MOUSEEVENTF_WHEEL, (DWORD)c.x, false); break;
                case Op::Key: KeyEvent(c.vk, true); Sleep_(o.clickDelay); KeyEvent(c.vk, false); break;
                case Op::KeyDown: keys.insert(c.vk); KeyEvent(c.vk, true); break;
                case Op::KeyUp: keys.erase(c.vk); KeyEvent(c.vk, false); break;
                case Op::FindClick:
                case Op::WaitImg: {
                    POINT p;
                    if (Find(cache[c.image], c.timeout, o.tolerance, p)) {
                        if (c.op == Op::FindClick) Click(p.x, p.y, c.button, o.clickDelay);
                    } else if (!stop) {   // не нашли — не кликаем вслепую
                        err = L"Строка " + std::to_wstring(c.line) + L": на экране не найдено " + c.image;
                        ok = false;
                    }
                    break;
                }
                case Op::IfImg:
                case Op::IfNoImg: {
                    POINT p;
                    bool found = Find(cache[c.image], c.timeout, o.tolerance, p);
                    if (found != (c.op == Op::IfImg)) i = c.jump;   // на ELSE или END
                    break;
                }
                case Op::Else: i = c.jump; break;
                case Op::Repeat:
                    if (c.x == 0) i = c.jump;
                    else loops[i] = c.x;
                    break;
                case Op::End:
                    if (cmds[c.jump].op == Op::Repeat) {
                        if (--loops[c.jump] > 0) i = c.jump;
                        Sleep_(1);
                    }
                    break;
                case Op::Stop: round = 0x7ffffff0; i = cmds.size() - 1; break;
                }
            }
            if (round >= 0x7ffffff0) break;
            Sleep_(10);
        }
        for (int k : keys) KeyEvent(k, false);
        for (int b : buttons) MouseEvent(0, 0, ButtonFlag(b, false), 0, false);
        return ok;
    }

private:
    void Sleep_(long long ms) {
        ULONGLONG end = GetTickCount64() + (ms > 0 ? ms : 0);
        for (ULONGLONG now; !stop && (now = GetTickCount64()) < end;)
            ::Sleep((DWORD)(end - now > 20 ? 20 : end - now));
    }
    void Click(int x, int y, int button, int hold) {
        if (stop) return;
        MouseEvent(x, y, 0);
        Sleep_(20);
        MouseEvent(x, y, ButtonFlag(button, true));
        Sleep_(hold);
        MouseEvent(x, y, ButtonFlag(button, false));
    }
    bool Find(const Image& t, int timeout, int tol, POINT& p) {
        ULONGLONG end = GetTickCount64() + timeout;
        do {
            Image scr;
            int ox, oy;
            if (CaptureScreen(scr, ox, oy) && FindImage(scr, t, tol, p)) {
                p.x += ox;
                p.y += oy;
                return !stop;
            }
            Sleep_(100);
        } while (!stop && GetTickCount64() < end);
        return false;
    }
};
