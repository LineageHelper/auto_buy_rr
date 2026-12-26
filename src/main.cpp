// AutoBuy — запись и проигрывание макросов, поиск по картинкам, трей, авто-обновление.
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <algorithm>
#include <memory>
#include <thread>
#include "core.h"
#include "updater.h"

#ifndef APP_BUILD
#define APP_BUILD 0
#endif
#ifndef APP_REPO
#define APP_REPO ""
#endif

enum {
    ID_LIST = 100, ID_NAME, ID_HOTKEY, ID_REPEAT, ID_SCRIPT, ID_NEW, ID_DELETE, ID_SAVE,
    ID_RECORD, ID_PLAY, ID_STOP, ID_CAPTURE, ID_SETTINGS, ID_UPDATE, ID_HELPTEXT, ID_STATUS,
    ID_S_REPO = 200, ID_S_AUTO, ID_S_RUN, ID_S_REC, ID_S_STOP, ID_S_TOL, ID_S_SPEED, ID_S_DELAY, ID_S_OK, ID_S_CANCEL,
    ID_T_OPEN = 300, ID_T_STOP, ID_T_EXIT, ID_T_MACRO = 1000
};
enum { HK_RECORD = 1, HK_STOP = 2, HK_MACRO = 100 };
enum { WM_TRAY = WM_APP + 1, WM_PLAYDONE, WM_UPDATE, WM_SHOWME };

struct Macro {
    std::wstring name, script;
    int hotkey = 0;   // MAKEWORD(vk, HOTKEYF_*)
    int repeat = 1;
};
struct Settings {
    std::wstring repo = Widen(APP_REPO);
    int autoUpdate = 1;
    int hkRecord = MAKEWORD(VK_F9, 0), hkStop = MAKEWORD(VK_F8, 0);
    int tolerance = 25, speed = 100, clickDelay = 60;
};

static HINSTANCE g_inst;
static HWND g_wnd, g_settings, g_overlay;
static HFONT g_font, g_mono;
static double g_scale = 1.0;
static std::wstring g_exe, g_dir;
static Settings g_cfg;
static std::vector<Macro> g_macros;
static int g_cur = -1;
static bool g_loading = false, g_dirty = false;

static Player g_player;
static std::thread g_thread;
static bool g_playing = false, g_recording = false, g_checking = false, g_manualCheck = false;
static std::wstring g_playError, g_pendingFile;

static HHOOK g_kbHook, g_msHook;
static std::wstring g_rec;
static ULONGLONG g_recLast;
static std::set<int> g_recKeys;
static int g_recButtons;

static Image g_shot;
static POINT g_from, g_to;
static bool g_drag;
static NOTIFYICONDATAW g_nid;

static int S(int v) { return (int)(v * g_scale + 0.5); }
static HWND Item(int id) { return GetDlgItem(g_wnd, id); }
static std::wstring Text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, 0);
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(wcslen(s.c_str()));
    return s;
}
static void Status(const std::wstring& s) { SetWindowTextW(Item(ID_STATUS), s.c_str()); }
static void Balloon(const std::wstring& title, const std::wstring& text) {
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    lstrcpynW(n.szInfoTitle, title.c_str(), 64);
    lstrcpynW(n.szInfo, text.c_str(), 256);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ---------- настройки и макросы ----------
static std::wstring Ini() { return g_dir + L"\\config.ini"; }
static int IniInt(const wchar_t* key, int def) { return GetPrivateProfileIntW(L"main", key, def, Ini().c_str()); }
static void IniPut(const wchar_t* key, const std::wstring& v) { WritePrivateProfileStringW(L"main", key, v.c_str(), Ini().c_str()); }

static void LoadSettings() {
    wchar_t buf[256];
    GetPrivateProfileStringW(L"main", L"repo", g_cfg.repo.c_str(), buf, 256, Ini().c_str());
    g_cfg.repo = buf;
    if (g_cfg.repo.empty()) g_cfg.repo = Widen(APP_REPO);
    g_cfg.autoUpdate = IniInt(L"autoUpdate", g_cfg.autoUpdate);
    g_cfg.hkRecord = IniInt(L"hkRecord", g_cfg.hkRecord);
    g_cfg.hkStop = IniInt(L"hkStop", g_cfg.hkStop);
    g_cfg.tolerance = IniInt(L"tolerance", g_cfg.tolerance);
    g_cfg.speed = IniInt(L"speed", g_cfg.speed);
    g_cfg.clickDelay = IniInt(L"clickDelay", g_cfg.clickDelay);
}
static void SaveSettings() {
    IniPut(L"repo", g_cfg.repo);
    IniPut(L"autoUpdate", std::to_wstring(g_cfg.autoUpdate));
    IniPut(L"hkRecord", std::to_wstring(g_cfg.hkRecord));
    IniPut(L"hkStop", std::to_wstring(g_cfg.hkStop));
    IniPut(L"tolerance", std::to_wstring(g_cfg.tolerance));
    IniPut(L"speed", std::to_wstring(g_cfg.speed));
    IniPut(L"clickDelay", std::to_wstring(g_cfg.clickDelay));
}

static std::wstring MacroPath(const std::wstring& name) { return g_dir + L"\\macros\\" + name + L".txt"; }
static std::wstring CleanName(std::wstring s) {
    for (auto& c : s)
        if (c < 32 || wcschr(L"\\/:*?\"<>|.", c)) c = L'_';
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    return s.substr(0, 60);
}
static bool NameTaken(const std::wstring& name, int except) {
    for (int i = 0; i < (int)g_macros.size(); ++i)
        if (i != except && !lstrcmpiW(g_macros[i].name.c_str(), name.c_str())) return true;
    return false;
}
static bool StoreMacro(const Macro& m) {
    std::wstring s = L"#hotkey=" + std::to_wstring(m.hotkey) + L"\r\n#repeat=" + std::to_wstring(m.repeat) + L"\r\n" + m.script;
    return WriteFileAll(MacroPath(m.name), Narrow(s));
}
static void LoadMacros() {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_dir + L"\\macros\\*.txt").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string raw;
        std::wstring file = fd.cFileName;
        if (file.size() < 5 || !ReadFileAll(g_dir + L"\\macros\\" + file, raw)) continue;
        if (raw.rfind("\xEF\xBB\xBF", 0) == 0) raw.erase(0, 3);
        Macro m;
        m.name = file.substr(0, file.size() - 4);
        std::wstringstream in(Widen(raw));
        std::wstring line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == L'\r') line.pop_back();
            if (line.rfind(L"#hotkey=", 0) == 0) m.hotkey = (int)wcstol(line.c_str() + 8, nullptr, 10);
            else if (line.rfind(L"#repeat=", 0) == 0) m.repeat = (int)wcstol(line.c_str() + 8, nullptr, 10);
            else m.script += line + L"\r\n";
        }
        g_macros.push_back(m);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// ---------- горячие клавиши ----------
static bool Register(int id, int hk) {
    int vk = LOBYTE(hk), f = HIBYTE(hk);
    if (!vk) return true;
    UINT mod = MOD_NOREPEAT | ((f & HOTKEYF_ALT) ? MOD_ALT : 0) | ((f & HOTKEYF_CONTROL) ? MOD_CONTROL : 0) |
               ((f & HOTKEYF_SHIFT) ? MOD_SHIFT : 0);
    return RegisterHotKey(g_wnd, id, mod, vk) != FALSE;
}
static void RegisterAll() {
    UnregisterHotKey(g_wnd, HK_RECORD);
    UnregisterHotKey(g_wnd, HK_STOP);
    for (int i = 0; i < 200; ++i) UnregisterHotKey(g_wnd, HK_MACRO + i);
    std::wstring bad;
    if (!Register(HK_STOP, g_cfg.hkStop)) bad += L" стоп";
    if (!Register(HK_RECORD, g_cfg.hkRecord)) bad += L" запись";
    for (int i = 0; i < (int)g_macros.size() && i < 200; ++i)
        if (!Register(HK_MACRO + i, g_macros[i].hotkey)) bad += L" «" + g_macros[i].name + L"»";
    if (!bad.empty()) Status(L"Горячая клавиша занята:" + bad);
}

// ---------- редактор ----------
static void CaretToEnd() {
    int n = GetWindowTextLengthW(Item(ID_SCRIPT));
    SendMessageW(Item(ID_SCRIPT), EM_SETSEL, n, n);
}
static void ShowMacro(int i) {
    g_loading = true;
    g_cur = (i >= 0 && i < (int)g_macros.size()) ? i : -1;
    Macro empty;
    const Macro& m = g_cur < 0 ? empty : g_macros[g_cur];
    SetWindowTextW(Item(ID_NAME), m.name.c_str());
    SetWindowTextW(Item(ID_SCRIPT), m.script.c_str());
    SendMessageW(Item(ID_HOTKEY), HKM_SETHOTKEY, m.hotkey, 0);
    SetWindowTextW(Item(ID_REPEAT), std::to_wstring(m.repeat).c_str());
    for (int id : {ID_NAME, ID_HOTKEY, ID_REPEAT, ID_SCRIPT, ID_DELETE, ID_SAVE, ID_RECORD, ID_PLAY, ID_CAPTURE})
        EnableWindow(Item(id), g_cur >= 0);
    CaretToEnd();
    SendMessageW(Item(ID_LIST), LB_SETCURSEL, g_cur, 0);
    g_loading = false;
    g_dirty = false;
}
static void FillList() {
    SendMessageW(Item(ID_LIST), LB_RESETCONTENT, 0, 0);
    for (auto& m : g_macros) SendMessageW(Item(ID_LIST), LB_ADDSTRING, 0, (LPARAM)m.name.c_str());
}
static bool Commit() {
    if (g_cur < 0 || !g_dirty) return true;
    Macro m = g_macros[g_cur];
    std::wstring old = m.name, name = CleanName(Text(Item(ID_NAME)));
    if (!name.empty() && !NameTaken(name, g_cur)) m.name = name;
    m.script = Text(Item(ID_SCRIPT));
    m.hotkey = (int)SendMessageW(Item(ID_HOTKEY), HKM_GETHOTKEY, 0, 0);
    m.repeat = std::max(0, (int)wcstol(Text(Item(ID_REPEAT)).c_str(), nullptr, 10));
    if (old != m.name) MoveFileExW(MacroPath(old).c_str(), MacroPath(m.name).c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!StoreMacro(m)) {
        Status(L"Не удалось сохранить: нет прав на папку программы");
        return false;
    }
    g_macros[g_cur] = m;
    g_dirty = false;
    int cur = g_cur;
    FillList();
    SendMessageW(Item(ID_LIST), LB_SETCURSEL, cur, 0);
    RegisterAll();
    return true;
}
static void NewMacro() {
    Commit();
    Macro m;
    int n = 1;
    do m.name = L"Макрос " + std::to_wstring(n++);
    while (NameTaken(m.name, -1));
    if (!StoreMacro(m)) {
        Status(L"Не удалось создать макрос: нет прав на папку программы");
        return;
    }
    g_macros.push_back(m);
    FillList();
    ShowMacro((int)g_macros.size() - 1);
    RegisterAll();
}
static void InsertText(const std::wstring& s) {
    HWND e = Item(ID_SCRIPT);
    DWORD at = 0;
    SendMessageW(e, EM_GETSEL, (WPARAM)&at, 0);
    std::wstring cur = Text(e);
    if (at > 0 && at <= cur.size() && cur[at - 1] != L'\n') SendMessageW(e, EM_REPLACESEL, TRUE, (LPARAM)L"\r\n");
    SendMessageW(e, EM_REPLACESEL, TRUE, (LPARAM)s.c_str());
    g_dirty = true;
}

// ---------- проигрывание ----------
static void Play(int i) {
    if (g_playing || g_recording || g_overlay || g_settings || i < 0 || i >= (int)g_macros.size()) return;
    Commit();
    Macro m = g_macros[i];
    std::vector<Cmd> cmds;
    std::wstring err;
    if (!ParseScript(m.script, cmds, err) || cmds.empty()) {
        if (err.empty()) err = L"макрос пустой";
        Status(err);
        Balloon(m.name, err);
        return;
    }
    PlayOptions o;
    o.imageDir = g_dir + L"\\images";
    o.repeat = m.repeat;
    o.speed = g_cfg.speed;
    o.tolerance = g_cfg.tolerance;
    o.clickDelay = g_cfg.clickDelay;
    if (g_thread.joinable()) g_thread.join();
    g_player.stop = false;
    g_playing = true;
    Status(L"Выполняется «" + m.name + L"»");
    g_thread = std::thread([cmds, o] {
        g_playError.clear();
        g_player.Run(cmds, o, g_playError);
        PostMessageW(g_wnd, WM_PLAYDONE, 0, 0);
    });
}

// ---------- запись ----------
static void RecAdd(const std::wstring& line) {
    ULONGLONG now = GetTickCount64();
    if (!g_rec.empty() && now - g_recLast >= 5) g_rec += L"WAIT " + std::to_wstring(now - g_recLast) + L"\r\n";
    g_recLast = now;
    g_rec += line + L"\r\n";
}
static LRESULT CALLBACK KbHook(int code, WPARAM w, LPARAM l) {
    auto* k = (KBDLLHOOKSTRUCT*)l;
    if (code == HC_ACTION && k->dwExtraInfo != OWN_INPUT && k->vkCode != LOBYTE(g_cfg.hkRecord) &&
        k->vkCode != LOBYTE(g_cfg.hkStop)) {
        bool down = w == WM_KEYDOWN || w == WM_SYSKEYDOWN;
        int vk = (int)k->vkCode;
        if (down && g_recKeys.insert(vk).second) RecAdd(L"KEYDOWN #" + std::to_wstring(vk));
        if (!down && g_recKeys.erase(vk)) RecAdd(L"KEYUP #" + std::to_wstring(vk));
    }
    return CallNextHookEx(nullptr, code, w, l);
}
static LRESULT CALLBACK MsHook(int code, WPARAM w, LPARAM l) {
    auto* m = (MSLLHOOKSTRUCT*)l;
    // Клики по окну самой программы (кнопка «Стоп запись») не пишем.
    if (code == HC_ACTION && m->dwExtraInfo != OWN_INPUT && GetAncestor(WindowFromPoint(m->pt), GA_ROOT) != g_wnd) {
        std::wstring xy = std::to_wstring(m->pt.x) + L" " + std::to_wstring(m->pt.y);
        auto btn = [&](const wchar_t* op, const wchar_t* b, int bit, bool down) {
            g_recButtons = down ? g_recButtons | bit : g_recButtons & ~bit;
            RecAdd(std::wstring(op) + L" " + xy + L" " + b);
        };
        switch (w) {
        case WM_LBUTTONDOWN: btn(L"MOUSEDOWN", L"L", 1, true); break;
        case WM_LBUTTONUP: btn(L"MOUSEUP", L"L", 1, false); break;
        case WM_RBUTTONDOWN: btn(L"MOUSEDOWN", L"R", 2, true); break;
        case WM_RBUTTONUP: btn(L"MOUSEUP", L"R", 2, false); break;
        case WM_MBUTTONDOWN: btn(L"MOUSEDOWN", L"M", 4, true); break;
        case WM_MBUTTONUP: btn(L"MOUSEUP", L"M", 4, false); break;
        case WM_MOUSEWHEEL:
            RecAdd(L"MOVE " + xy);
            RecAdd(L"WHEEL " + std::to_wstring((short)HIWORD(m->mouseData)));
            break;
        case WM_MOUSEMOVE:   // движения пишем только при перетаскивании
            if (g_recButtons && GetTickCount64() - g_recLast >= 20) RecAdd(L"MOVE " + xy);
            break;
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
static void StopRecord() {
    if (!g_recording) return;
    UnhookWindowsHookEx(g_kbHook);
    UnhookWindowsHookEx(g_msHook);
    g_recording = false;
    SetWindowTextW(Item(ID_RECORD), L"● Запись");
    SetWindowTextW(Item(ID_SCRIPT), g_rec.c_str());
    CaretToEnd();
    g_dirty = true;
    Commit();
    for (int id : {ID_LIST, ID_NEW, ID_DELETE, ID_PLAY, ID_CAPTURE, ID_SETTINGS, ID_SCRIPT, ID_NAME, ID_SAVE}) EnableWindow(Item(id), TRUE);
    Status(L"Запись сохранена");
}
static void ToggleRecord() {
    if (g_recording) { StopRecord(); return; }
    if (g_playing || g_overlay || g_settings || g_cur < 0) return;
    Commit();
    if (!g_macros[g_cur].script.empty() && IsWindowVisible(g_wnd) && GetForegroundWindow() == g_wnd &&
        MessageBoxW(g_wnd, L"Заменить текущие действия макроса новой записью?", L"Запись", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    g_rec.clear();
    g_recKeys.clear();
    g_recButtons = 0;
    g_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, KbHook, g_inst, 0);
    g_msHook = SetWindowsHookExW(WH_MOUSE_LL, MsHook, g_inst, 0);
    if (!g_kbHook || !g_msHook) {
        if (g_kbHook) UnhookWindowsHookEx(g_kbHook);
        if (g_msHook) UnhookWindowsHookEx(g_msHook);
        Status(L"Не удалось включить запись");
        return;
    }
    g_recording = true;
    SetWindowTextW(Item(ID_RECORD), L"■ Стоп запись");
    for (int id : {ID_LIST, ID_NEW, ID_DELETE, ID_PLAY, ID_CAPTURE, ID_SETTINGS, ID_SCRIPT, ID_NAME, ID_SAVE}) EnableWindow(Item(id), FALSE);
    Status(L"Идёт запись. Остановить: горячая клавиша записи или стопа");
    Balloon(L"AutoBuy", L"Идёт запись");
}

// ---------- вырезание картинки ----------
static LRESULT CALLBACK OverlayProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_LBUTTONDOWN:
        g_from = g_to = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        g_drag = true;
        SetCapture(h);
        return 0;
    case WM_MOUSEMOVE:
        if (g_drag) {
            g_to = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        if (!g_drag) return 0;
        g_drag = false;
        ReleaseCapture();
        g_to = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int x0 = std::max(0L, std::min(g_from.x, g_to.x)), y0 = std::max(0L, std::min(g_from.y, g_to.y));
        int x1 = std::min((LONG)g_shot.w, std::max(g_from.x, g_to.x)), y1 = std::min((LONG)g_shot.h, std::max(g_from.y, g_to.y));
        DestroyWindow(h);
        if (x1 - x0 < 5 || y1 - y0 < 5) return 0;
        Image crop;
        crop.w = x1 - x0;
        crop.h = y1 - y0;
        for (int y = y0; y < y1; ++y)
            crop.px.insert(crop.px.end(), &g_shot.px[(size_t)y * g_shot.w + x0], &g_shot.px[(size_t)y * g_shot.w + x0] + crop.w);
        std::wstring name;
        for (int n = 1;; ++n) {
            name = L"img" + std::to_wstring(n) + L".png";
            if (GetFileAttributesW((g_dir + L"\\images\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES) break;
        }
        if (SavePng(crop, g_dir + L"\\images\\" + name)) {
            InsertText(L"FINDCLICK " + name + L" 5000\r\nWAIT 500\r\n");
            Commit();
            Status(L"Картинка сохранена: images\\" + name);
        } else {
            Status(L"Не удалось сохранить картинку");
        }
        return 0;
    }
    case WM_RBUTTONDOWN:
        DestroyWindow(h);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) DestroyWindow(h);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), mem = CreateCompatibleDC(dc);
        HBITMAP bm = CreateCompatibleBitmap(dc, g_shot.w, g_shot.h);
        HGDIOBJ old = SelectObject(mem, bm);
        BITMAPINFO bi = {};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), g_shot.w, -g_shot.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        SetDIBitsToDevice(mem, 0, 0, g_shot.w, g_shot.h, 0, 0, 0, g_shot.h, g_shot.px.data(), &bi, DIB_RGB_COLORS);
        if (g_drag) {
            RECT r = {std::min(g_from.x, g_to.x) - 1, std::min(g_from.y, g_to.y) - 1,
                      std::max(g_from.x, g_to.x) + 1, std::max(g_from.y, g_to.y) + 1};
            HBRUSH red = CreateSolidBrush(RGB(255, 0, 0));
            FrameRect(mem, &r, red);
            DeleteObject(red);
        }
        BitBlt(dc, 0, 0, g_shot.w, g_shot.h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        g_overlay = nullptr;
        ShowWindow(g_wnd, SW_SHOW);
        SetForegroundWindow(g_wnd);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
static void StartCapture() {
    if (g_playing || g_recording || g_overlay || g_cur < 0) return;
    ShowWindow(g_wnd, SW_HIDE);
    Sleep(350);
    int ox, oy;
    if (!CaptureScreen(g_shot, ox, oy)) {
        ShowWindow(g_wnd, SW_SHOW);
        Status(L"Не удалось снять экран");
        return;
    }
    g_drag = false;
    g_overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"AutoBuyOverlay", L"", WS_POPUP | WS_VISIBLE,
                                ox, oy, g_shot.w, g_shot.h, nullptr, nullptr, g_inst, nullptr);
    SetForegroundWindow(g_overlay);
}

// ---------- обновление ----------
static void StartUpdateCheck(bool manual) {
    if (g_cfg.repo.empty()) {
        if (manual) Status(L"Укажите репозиторий GitHub в настройках (владелец/имя)");
        return;
    }
    if (g_checking || (!manual && !g_cfg.autoUpdate)) return;
    g_checking = true;
    g_manualCheck = manual;
    if (manual) Status(L"Проверяю обновления…");
    std::wstring repo = g_cfg.repo, exe = g_exe;
    std::thread([repo, exe] {
        auto* r = new UpdateResult(CheckUpdate(repo, APP_BUILD, exe));
        if (!PostMessageW(g_wnd, WM_UPDATE, 0, (LPARAM)r)) delete r;
    }).detach();
}
// Ставим только когда ничего не выполняется, чтобы не оборвать закупку.
static void TryApplyUpdate() {
    if (g_pendingFile.empty() || g_playing || g_recording || g_overlay || g_settings || !IsWindowEnabled(g_wnd)) return;
    if (!Commit()) return;
    std::wstring fresh = g_pendingFile;
    g_pendingFile.clear();
    if (!SwapExe(g_exe, fresh)) {
        Status(L"Не удалось заменить файл программы");
        return;
    }
    std::wstring cmd = L"\"" + g_exe + L"\" --updated";
    if (!IsWindowVisible(g_wnd) || IsIconic(g_wnd)) cmd += L" --tray";
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(g_exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DestroyWindow(g_wnd);
    } else {
        Status(L"Обновление установлено, перезапустите программу");
    }
}

// ---------- окна ----------
static HWND Make(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, text, style | WS_CHILD | WS_VISIBLE, S(x), S(y), S(w), S(h), parent,
                             (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, FALSE);
    return c;
}
static const wchar_t* AUTORUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool AutoRunOn() {
    return RegGetValueW(HKEY_CURRENT_USER, AUTORUN, L"AutoBuy", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}
static void SetAutoRun(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, AUTORUN, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr)) return;
    if (on) {
        std::wstring v = L"\"" + g_exe + L"\" --tray";
        RegSetValueExW(k, L"AutoBuy", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2));
    } else {
        RegDeleteValueW(k, L"AutoBuy");
    }
    RegCloseKey(k);
}

static LRESULT CALLBACK SettingsProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_COMMAND && LOWORD(w) == ID_S_OK) {
        auto num = [&](int id, int lo, int hi) {
            return std::min(hi, std::max(lo, (int)GetDlgItemInt(h, id, nullptr, FALSE)));
        };
        std::wstring repo = Text(GetDlgItem(h, ID_S_REPO));
        size_t p = repo.find(L"github.com/");
        if (p != std::wstring::npos) repo = repo.substr(p + 11);
        while (!repo.empty() && (repo.back() == L'/' || repo.back() == L' ')) repo.pop_back();
        if (repo.size() > 4 && repo.compare(repo.size() - 4, 4, L".git") == 0) repo.resize(repo.size() - 4);
        if (!repo.empty() && std::count(repo.begin(), repo.end(), L'/') != 1) {
            MessageBoxW(h, L"Репозиторий в виде владелец/имя", L"Настройки", MB_ICONWARNING);
            return 0;
        }
        g_cfg.repo = repo;
        g_cfg.autoUpdate = IsDlgButtonChecked(h, ID_S_AUTO) == BST_CHECKED;
        g_cfg.hkRecord = (int)SendDlgItemMessageW(h, ID_S_REC, HKM_GETHOTKEY, 0, 0);
        g_cfg.hkStop = (int)SendDlgItemMessageW(h, ID_S_STOP, HKM_GETHOTKEY, 0, 0);
        if (!LOBYTE(g_cfg.hkStop)) g_cfg.hkStop = MAKEWORD(VK_F8, 0);
        g_cfg.tolerance = num(ID_S_TOL, 0, 120);
        g_cfg.speed = num(ID_S_SPEED, 10, 1000);
        g_cfg.clickDelay = num(ID_S_DELAY, 1, 2000);
        SetAutoRun(IsDlgButtonChecked(h, ID_S_RUN) == BST_CHECKED);
        SaveSettings();
        DestroyWindow(h);
        return 0;
    }
    if ((msg == WM_COMMAND && LOWORD(w) == ID_S_CANCEL) || msg == WM_CLOSE) {
        DestroyWindow(h);
        return 0;
    }
    if (msg == WM_DESTROY) {
        EnableWindow(g_wnd, TRUE);
        SetForegroundWindow(g_wnd);
        g_settings = nullptr;
        RegisterAll();
    }
    return DefWindowProcW(h, msg, w, l);
}
static void OpenSettings() {
    if (g_settings || g_playing || g_recording) return;
    RECT r = {0, 0, S(430), S(336)}, pr;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&r, style, FALSE);
    GetWindowRect(g_wnd, &pr);
    g_settings = CreateWindowExW(WS_EX_DLGMODALFRAME, L"AutoBuySettings", L"Настройки", style, pr.left + S(80), pr.top + S(60),
                                 r.right - r.left, r.bottom - r.top, g_wnd, nullptr, g_inst, nullptr);
    HWND h = g_settings;
    auto label = [&](const wchar_t* t, int y) { Make(h, L"STATIC", t, 0, 12, y + 4, 200, 20, 0); };
    auto number = [&](int y, int id, int v) {
        Make(h, L"EDIT", std::to_wstring(v).c_str(), ES_NUMBER | WS_TABSTOP, 220, y, 90, 24, id, WS_EX_CLIENTEDGE);
    };
    label(L"Репозиторий GitHub:", 12);
    Make(h, L"EDIT", g_cfg.repo.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 220, 12, 198, 24, ID_S_REPO, WS_EX_CLIENTEDGE);
    Make(h, L"BUTTON", L"Авто-обновление (запуск и каждые 20 мин)", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 44, 400, 22, ID_S_AUTO);
    Make(h, L"BUTTON", L"Запускать вместе с Windows (в трее)", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 70, 400, 22, ID_S_RUN);
    label(L"Клавиша записи:", 104);
    Make(h, HOTKEY_CLASSW, L"", WS_TABSTOP, 220, 104, 140, 24, ID_S_REC, WS_EX_CLIENTEDGE);
    label(L"Клавиша СТОП:", 136);
    Make(h, HOTKEY_CLASSW, L"", WS_TABSTOP, 220, 136, 140, 24, ID_S_STOP, WS_EX_CLIENTEDGE);
    label(L"Допуск поиска картинки (0–120):", 168);
    number(168, ID_S_TOL, g_cfg.tolerance);
    label(L"Скорость пауз, %:", 200);
    number(200, ID_S_SPEED, g_cfg.speed);
    label(L"Удержание клика, мс:", 232);
    number(232, ID_S_DELAY, g_cfg.clickDelay);
    Make(h, L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 220, 290, 96, 30, ID_S_OK);
    Make(h, L"BUTTON", L"Отмена", WS_TABSTOP, 322, 290, 96, 30, ID_S_CANCEL);
    CheckDlgButton(h, ID_S_AUTO, g_cfg.autoUpdate ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, ID_S_RUN, AutoRunOn() ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessageW(h, ID_S_REC, HKM_SETHOTKEY, g_cfg.hkRecord, 0);
    SendDlgItemMessageW(h, ID_S_STOP, HKM_SETHOTKEY, g_cfg.hkStop, 0);
    // Пока открыты настройки, горячие клавиши не должны перехватываться.
    UnregisterHotKey(g_wnd, HK_RECORD);
    UnregisterHotKey(g_wnd, HK_STOP);
    for (int i = 0; i < 200; ++i) UnregisterHotKey(g_wnd, HK_MACRO + i);
    EnableWindow(g_wnd, FALSE);
    ShowWindow(h, SW_SHOW);
}

static void ShowMain() {
    ShowWindow(g_wnd, IsIconic(g_wnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g_settings ? g_settings : g_wnd);
}
static void TrayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_T_OPEN, L"Открыть");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < (int)g_macros.size() && i < 30; ++i)
        AppendMenuW(m, MF_STRING, ID_T_MACRO + i, (L"► " + g_macros[i].name).c_str());
    AppendMenuW(m, MF_STRING, ID_T_STOP, L"Стоп");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_T_EXIT, L"Выход");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_wnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr);
    DestroyMenu(m);
}

static const wchar_t* HELP =
    L"Команды:  CLICK x y [R]   WAIT мс   KEY ENTER   MOVE x y   WHEEL -120\r\n"
    L"FINDCLICK img1.png 5000 — ждать картинку и кликнуть   WAITIMG img1.png 5000\r\n"
    L"IFIMG / IFNOIMG img1.png … ELSE … END     REPEAT 10 … END     STOP";

static void Build(HWND h) {
    Make(h, L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, 10, 10, 180, 396, ID_LIST, WS_EX_CLIENTEDGE);
    Make(h, L"BUTTON", L"Новый", WS_TABSTOP, 10, 412, 87, 30, ID_NEW);
    Make(h, L"BUTTON", L"Удалить", WS_TABSTOP, 103, 412, 87, 30, ID_DELETE);
    Make(h, L"STATIC", L"Название:", 0, 202, 14, 70, 20, 0);
    Make(h, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 274, 10, 200, 24, ID_NAME, WS_EX_CLIENTEDGE);
    Make(h, L"STATIC", L"Клавиша:", 0, 486, 14, 66, 20, 0);
    Make(h, HOTKEY_CLASSW, L"", WS_TABSTOP, 554, 10, 110, 24, ID_HOTKEY, WS_EX_CLIENTEDGE);
    Make(h, L"STATIC", L"Повторов (0=∞):", 0, 676, 14, 110, 20, 0);
    Make(h, L"EDIT", L"1", ES_NUMBER | WS_TABSTOP, 788, 10, 62, 24, ID_REPEAT, WS_EX_CLIENTEDGE);
    HWND e = Make(h, L"EDIT", L"", ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP,
                  202, 42, 648, 300, ID_SCRIPT, WS_EX_CLIENTEDGE);
    SendMessageW(e, WM_SETFONT, (WPARAM)g_mono, FALSE);
    SendMessageW(e, EM_SETLIMITTEXT, 4 * 1024 * 1024, 0);
    Make(h, L"STATIC", HELP, 0, 202, 348, 648, 56, ID_HELPTEXT);
    Make(h, L"BUTTON", L"● Запись", WS_TABSTOP, 202, 412, 120, 30, ID_RECORD);
    Make(h, L"BUTTON", L"► Пуск", WS_TABSTOP, 328, 412, 80, 30, ID_PLAY);
    Make(h, L"BUTTON", L"■ Стоп", WS_TABSTOP, 414, 412, 80, 30, ID_STOP);
    Make(h, L"BUTTON", L"Вырезать картинку", WS_TABSTOP, 500, 412, 140, 30, ID_CAPTURE);
    Make(h, L"BUTTON", L"Сохранить", WS_TABSTOP, 646, 412, 98, 30, ID_SAVE);
    Make(h, L"BUTTON", L"Настройки", WS_TABSTOP, 750, 412, 100, 30, ID_SETTINGS);
    Make(h, L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS, 10, 456, 680, 20, ID_STATUS);
    Make(h, L"BUTTON", L"Проверить обновления", WS_TABSTOP, 694, 450, 156, 28, ID_UPDATE);
}

static LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    static UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    if (msg == taskbar) { Shell_NotifyIconW(NIM_ADD, &g_nid); return 0; }
    switch (msg) {
    case WM_CREATE:
        g_wnd = h;
        Build(h);
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (!g_loading && ((code == EN_CHANGE && (id == ID_NAME || id == ID_SCRIPT || id == ID_REPEAT || id == ID_HOTKEY)))) g_dirty = true;
        if (id == ID_LIST && code == LBN_SELCHANGE) {
            int sel = (int)SendMessageW(Item(ID_LIST), LB_GETCURSEL, 0, 0);
            Commit();
            ShowMacro(sel);
        } else if (id == ID_NEW) NewMacro();
        else if (id == ID_DELETE && g_cur >= 0 && !g_playing) {
            if (MessageBoxW(h, (L"Удалить «" + g_macros[g_cur].name + L"»?").c_str(), L"AutoBuy", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                DeleteFileW(MacroPath(g_macros[g_cur].name).c_str());
                g_macros.erase(g_macros.begin() + g_cur);
                g_dirty = false;
                FillList();
                ShowMacro(g_macros.empty() ? -1 : 0);
                RegisterAll();
            }
        } else if (id == ID_SAVE) {
            g_dirty = true;
            std::vector<Cmd> c;
            std::wstring err;
            if (Commit()) {
                if (ParseScript(Text(Item(ID_SCRIPT)), c, err)) Status(L"Сохранено");
                else Status(L"Сохранено, но есть ошибка. " + err);
            }
        } else if (id == ID_RECORD) ToggleRecord();
        else if (id == ID_PLAY) {
            // Пауза перед стартом из окна: прячемся, чтобы не кликать по себе.
            if (!g_playing && g_cur >= 0) {
                Commit();
                ShowWindow(h, SW_MINIMIZE);
                Sleep(600);
                Play(g_cur);
            }
        } else if (id == ID_STOP || id == ID_T_STOP) g_player.stop = true;
        else if (id == ID_CAPTURE) StartCapture();
        else if (id == ID_SETTINGS) OpenSettings();
        else if (id == ID_UPDATE) StartUpdateCheck(true);
        else if (id == ID_T_OPEN) ShowMain();
        else if (id == ID_T_EXIT) { StopRecord(); Commit(); DestroyWindow(h); }
        else if (id >= ID_T_MACRO && id < ID_T_MACRO + 30) Play(id - ID_T_MACRO);
        return 0;
    }
    case WM_HOTKEY:
        if (w == HK_STOP) {
            g_player.stop = true;
            StopRecord();
        } else if (w == HK_RECORD) ToggleRecord();
        else if (w >= HK_MACRO) Play((int)w - HK_MACRO);
        return 0;
    case WM_PLAYDONE:
        if (g_thread.joinable()) g_thread.join();
        g_playing = false;
        if (!g_playError.empty()) {
            Status(g_playError);
            Balloon(L"Макрос остановлен", g_playError);
        } else {
            Status(g_player.stop ? L"Остановлено" : L"Готово");
        }
        TryApplyUpdate();
        return 0;
    case WM_UPDATE: {
        std::unique_ptr<UpdateResult> r((UpdateResult*)l);
        g_checking = false;
        if (g_manualCheck || r->found) Status(r->message);
        if (r->found) {
            g_pendingFile = r->file;
            TryApplyUpdate();
        }
        return 0;
    }
    case WM_TIMER:
        if (w == 1) StartUpdateCheck(false);
        else TryApplyUpdate();   // отложенное обновление
        return 0;
    case WM_TRAY:
        if (LOWORD(l) == WM_LBUTTONUP || LOWORD(l) == WM_LBUTTONDBLCLK) ShowMain();
        if (LOWORD(l) == WM_RBUTTONUP && !g_settings) TrayMenu();
        return 0;
    case WM_SHOWME:
        ShowMain();
        return 0;
    case WM_CLOSE: {   // крестик — в трей
        Commit();
        ShowWindow(h, SW_HIDE);
        static bool told = false;
        if (!told) Balloon(L"AutoBuy", L"Программа работает в трее. Выход — правой кнопкой по значку.");
        told = true;
        return 0;
    }
    case WM_QUERYENDSESSION:
        Commit();
        return TRUE;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)w, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    case WM_DESTROY:
        g_player.stop = true;
        if (g_thread.joinable()) g_thread.join();
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    g_inst = inst;
    std::wstring args = GetCommandLineW();
    bool updated = args.find(L" --updated") != std::wstring::npos;
    bool tray = args.find(L" --tray") != std::wstring::npos;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\AutoBuyMacroInstance");
    // После обновления ждём, пока старая копия закроется.
    if (WaitForSingleObject(mutex, updated ? 15000 : 0) == WAIT_TIMEOUT) {
        HWND other = FindWindowW(L"AutoBuyMain", nullptr);
        if (other) PostMessageW(other, WM_SHOWME, 0, 0);
        return 0;
    }
    SetProcessDPIAware();

    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_exe = path;
    g_dir = g_exe.substr(0, g_exe.find_last_of(L'\\'));
    DeleteFileW((g_exe + L".old").c_str());
    CreateDirectoryW((g_dir + L"\\macros").c_str(), nullptr);
    CreateDirectoryW((g_dir + L"\\images").c_str(), nullptr);

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gdip;
    Gdiplus::GdiplusStartup(&gdip, &gsi, nullptr);
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_HOTKEY_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    HDC dc = GetDC(nullptr);
    g_scale = GetDeviceCaps(dc, LOGPIXELSX) / 96.0;
    ReleaseDC(nullptr, dc);
    g_font = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_mono = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");

    WNDCLASSW wc = {};
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpfnWndProc = MainProc;
    wc.lpszClassName = L"AutoBuyMain";
    RegisterClassW(&wc);
    wc.lpfnWndProc = SettingsProc;
    wc.lpszClassName = L"AutoBuySettings";
    RegisterClassW(&wc);
    wc.lpfnWndProc = OverlayProc;
    wc.lpszClassName = L"AutoBuyOverlay";
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    RegisterClassW(&wc);

    LoadSettings();
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r = {0, 0, S(860), S(488)};
    AdjustWindowRect(&r, style, FALSE);
    std::wstring title = L"AutoBuy — сборка " + std::to_wstring(APP_BUILD);
    CreateWindowExW(0, L"AutoBuyMain", title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                    nullptr, nullptr, inst, nullptr);

    g_nid.cbSize = sizeof g_nid;
    g_nid.hWnd = g_wnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    lstrcpynW(g_nid.szTip, L"AutoBuy", 128);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    LoadMacros();
    FillList();
    ShowMacro(g_macros.empty() ? -1 : 0);
    if (g_macros.empty()) NewMacro();
    RegisterAll();
    if (!tray) ShowWindow(g_wnd, SW_SHOW);
    if (updated) Status(L"Обновлено до сборки " + std::to_wstring(APP_BUILD));

    SetTimer(g_wnd, 1, 20 * 60 * 1000, nullptr);
    SetTimer(g_wnd, 2, 5000, nullptr);
    StartUpdateCheck(false);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_settings && IsDialogMessageW(g_settings, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Gdiplus::GdiplusShutdown(gdip);
    return 0;
}
