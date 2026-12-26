// Тёмная тема: цвета, рисование, кнопки, переключатели, поле горячей клавиши.
#pragma once
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>

namespace ui {

const COLORREF BG = RGB(15, 16, 22), SIDE = RGB(11, 12, 17), PANEL = RGB(24, 26, 35), RAISED = RGB(33, 36, 48),
               BORDER = RGB(46, 50, 66), TEXT = RGB(233, 235, 244), MUTED = RGB(134, 140, 163),
               ACCENT = RGB(124, 92, 255), ACCENT2 = RGB(168, 92, 255), RED = RGB(255, 84, 112), GREEN = RGB(61, 214, 140);

inline double scale = 1.0;
inline HFONT font, bold, small, title, mono;
inline int S(int v) { return (int)(v * scale + 0.5); }

inline HFONT MakeFont(int px, int weight, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}
inline void Init() {
    font = MakeFont(13, FW_NORMAL, L"Segoe UI");
    bold = MakeFont(13, FW_SEMIBOLD, L"Segoe UI");
    small = MakeFont(11, FW_SEMIBOLD, L"Segoe UI");
    title = MakeFont(20, FW_BOLD, L"Segoe UI");
    mono = MakeFont(14, FW_NORMAL, L"Consolas");
}
inline HBRUSH Brush(COLORREF c) {
    static HBRUSH bg = CreateSolidBrush(BG), side = CreateSolidBrush(SIDE), panel = CreateSolidBrush(PANEL);
    return c == SIDE ? side : c == PANEL ? panel : bg;
}
inline Gdiplus::Color C(COLORREF c, int a = 255) { return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }

inline void Path(Gdiplus::GraphicsPath& p, const RECT& r, int radius) {
    int d = radius * 2, x = r.left, y = r.top, w = r.right - r.left - 1, h = r.bottom - r.top - 1;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}
inline void Round(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border, COLORREF fill2 = CLR_INVALID) {
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath p;
    Path(p, r, radius);
    if (fill2 == CLR_INVALID) {
        Gdiplus::SolidBrush b(C(fill));
        g.FillPath(&b, &p);
    } else {
        Gdiplus::LinearGradientBrush b(Gdiplus::Point(r.left, 0), Gdiplus::Point(r.right, 0), C(fill), C(fill2));
        g.FillPath(&b, &p);
    }
    Gdiplus::Pen pen(C(border));
    g.DrawPath(&pen, &p);
}
inline void Text(HDC dc, const std::wstring& s, RECT r, HFONT f, COLORREF c, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    HGDIOBJ old = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s.c_str(), -1, &r, fmt | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}
inline void DarkWindow(HWND h) {
    BOOL on = TRUE;
    DwmSetWindowAttribute(h, 20, &on, sizeof on);
    COLORREF cap = SIDE, txt = TEXT, br = BORDER;   // Windows 11
    DwmSetWindowAttribute(h, 35, &cap, sizeof cap);
    DwmSetWindowAttribute(h, 36, &txt, sizeof txt);
    DwmSetWindowAttribute(h, 34, &br, sizeof br);
}

// ---------- кнопки ----------
enum Style { NORMAL, PRIMARY, DANGER, CHIP, TOGGLE };
enum Icon { NONE, PLAY, STOP, RECORD, PLUS };
struct Button {
    Style style;
    Icon icon;
    COLORREF back;
    bool hover, on;
};
inline Button* Data(HWND h) { return (Button*)GetWindowLongPtrW(h, GWLP_USERDATA); }

inline LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    Button* b = Data(h);
    if (b && m == WM_MOUSEMOVE && !b->hover) {
        b->hover = true;
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        InvalidateRect(h, nullptr, FALSE);
    }
    if (b && m == WM_MOUSELEAVE) {
        b->hover = false;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_LBUTTONDBLCLK) m = WM_LBUTTONDOWN;   // быстрые клики не теряются
    if (m == WM_NCDESTROY) {
        delete b;
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
    }
    return DefSubclassProc(h, m, w, l);
}
inline void Attach(HWND h, Style s, Icon i, COLORREF back) {
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR) new Button{s, i, back, false, false});
    SetWindowSubclass(h, ButtonProc, 1, 0);
}
inline bool Checked(HWND h) { return Data(h)->on; }
inline void SetChecked(HWND h, bool on) {
    Data(h)->on = on;
    InvalidateRect(h, nullptr, FALSE);
}

inline void Draw(const DRAWITEMSTRUCT* d) {
    Button* b = Data(d->hwndItem);
    if (!b) return;
    RECT r = d->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bm = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ old = SelectObject(dc, bm);
    HBRUSH bk = CreateSolidBrush(b->back);
    FillRect(dc, &r, bk);
    DeleteObject(bk);
    wchar_t text[128];
    GetWindowTextW(d->hwndItem, text, 128);
    bool off = (d->itemState & ODS_DISABLED) != 0, down = (d->itemState & ODS_SELECTED) != 0;
    bool focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    if (b->style == TOGGLE) {
        RECT sw = {r.left, (h - S(22)) / 2, r.left + S(40), (h - S(22)) / 2 + S(22)};
        COLORREF track = b->on ? ACCENT : RAISED;
        Round(dc, sw, S(10), track, focus ? TEXT : b->on ? ACCENT : BORDER);
        int x = b->on ? sw.right - S(19) : sw.left + S(3);
        RECT knob = {x, sw.top + S(3), x + S(16), sw.top + S(19)};
        Round(dc, knob, S(7), b->on ? RGB(255, 255, 255) : MUTED, b->on ? RGB(255, 255, 255) : MUTED);
        Text(dc, text, {r.left + S(52), r.top, r.right, r.bottom}, font, TEXT);
    } else {
        COLORREF fill = RAISED, fill2 = CLR_INVALID, border = BORDER, fg = TEXT;
        if (b->style == PRIMARY) { fill = ACCENT; fill2 = ACCENT2; border = ACCENT; fg = RGB(255, 255, 255); }
        if (b->style == DANGER) fg = RED;
        if (b->style == CHIP) { fill = PANEL; fg = MUTED; }
        if (b->hover && !off) {
            if (b->style == PRIMARY) { fill = RGB(142, 114, 255); fill2 = RGB(184, 118, 255); }
            else { fill = RGB(44, 48, 64); border = b->style == DANGER ? RED : ACCENT; if (b->style == CHIP) fg = TEXT; }
        }
        if (down) { fill = b->style == PRIMARY ? RGB(104, 74, 226) : PANEL; fill2 = CLR_INVALID; }
        if (off) { fill = PANEL; fill2 = CLR_INVALID; border = BORDER; fg = RGB(84, 89, 108); }
        if (focus) border = TEXT;
        Round(dc, r, S(b->style == CHIP ? 12 : 8), fill, border, fill2);
        HGDIOBJ f = SelectObject(dc, b->style == CHIP ? font : bold);
        SIZE sz;
        GetTextExtentPoint32W(dc, text, (int)wcslen(text), &sz);
        SelectObject(dc, f);
        int iw = b->icon != NONE ? S(18) : 0, x = (w - sz.cx - iw) / 2;
        if (b->icon != NONE) {
            Gdiplus::Graphics g(dc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::SolidBrush ib(C(b->icon == RECORD && !off ? RED : fg));
            int cy = h / 2;
            if (b->icon == PLAY) {
                Gdiplus::Point p[3] = {{x + S(1), cy - S(6)}, {x + S(11), cy}, {x + S(1), cy + S(6)}};
                g.FillPolygon(&ib, p, 3);
            } else if (b->icon == STOP) {
                g.FillRectangle(&ib, x, cy - S(5), S(10), S(10));
            } else if (b->icon == RECORD) {
                g.FillEllipse(&ib, x, cy - S(5), S(11), S(11));
            } else {
                g.FillRectangle(&ib, x, cy - S(1), S(12), S(2));
                g.FillRectangle(&ib, x + S(5), cy - S(6), S(2), S(12));
            }
        }
        Text(dc, text, {x + iw, 0, w, h}, b->style == CHIP ? font : bold, fg);
    }
    BitBlt(d->hDC, r.left, r.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bm);
    DeleteDC(dc);
}

// ---------- поле горячей клавиши ----------
inline std::wstring KeyName(int hk) {
    int vk = LOBYTE(hk), f = HIBYTE(hk);
    if (!vk) return L"";
    std::wstring s;
    if (f & HOTKEYF_CONTROL) s += L"Ctrl + ";
    if (f & HOTKEYF_ALT) s += L"Alt + ";
    if (f & HOTKEYF_SHIFT) s += L"Shift + ";
    if (vk >= VK_F1 && vk <= VK_F24) return s + L"F" + std::to_wstring(vk - VK_F1 + 1);
    wchar_t name[64] = {};
    LONG sc = (LONG)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16;
    if (f & HOTKEYF_EXT) sc |= 1 << 24;
    if (!GetKeyNameTextW(sc, name, 64)) return s + L"#" + std::to_wstring(vk);
    return s + name;
}
// Понимает HKM_SETHOTKEY / HKM_GETHOTKEY, как системный контрол.
inline LRESULT CALLBACK KeyProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    int hk = (int)GetWindowLongPtrW(h, GWLP_USERDATA);
    auto set = [&](int v) {
        SetWindowLongPtrW(h, GWLP_USERDATA, v);
        InvalidateRect(h, nullptr, FALSE);
    };
    auto notify = [&] {
        SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), EN_CHANGE), (LPARAM)h);
    };
    switch (m) {
    case HKM_SETHOTKEY: set((int)w); return 0;
    case HKM_GETHOTKEY: return hk;
    case WM_GETDLGCODE:
        return (w == VK_TAB || w == VK_ESCAPE) ? 0 : DLGC_WANTALLKEYS;
    case WM_LBUTTONDOWN: SetFocus(h); return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_ENABLE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        int vk = (int)w;
        if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_TAB) return 0;
        if (vk == VK_BACK || vk == VK_DELETE) {
            set(0);
        } else {
            int f = 0;
            if (GetKeyState(VK_CONTROL) < 0) f |= HOTKEYF_CONTROL;
            if (GetKeyState(VK_SHIFT) < 0) f |= HOTKEYF_SHIFT;
            if (GetKeyState(VK_MENU) < 0) f |= HOTKEYF_ALT;
            if (l & (1 << 24)) f |= HOTKEYF_EXT;
            set(MAKEWORD(vk, f));
        }
        notify();
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        FillRect(dc, &r, Brush(PANEL));
        std::wstring s = KeyName(hk);
        bool focus = GetFocus() == h;
        Text(dc, s.empty() ? (focus ? L"нажмите клавишу…" : L"не назначена") : s, r, font,
             !IsWindowEnabled(h) || s.empty() ? (focus ? ACCENT2 : MUTED) : TEXT);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace ui
