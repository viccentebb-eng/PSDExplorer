// Visual theme for the manager window: sidebar navigation, cards, flat owner-drawn buttons.
// Everything is laid out in 96-dpi "design pixels" and scaled with S().

constexpr COLORREF kBgSide = RGB(20, 27, 41);
constexpr COLORREF kSideHot = RGB(33, 43, 64);
constexpr COLORREF kSideSel = RGB(45, 60, 92);
constexpr COLORREF kSideText = RGB(190, 201, 218);
constexpr COLORREF kAccent = RGB(37, 99, 235);
constexpr COLORREF kAccentHot = RGB(29, 78, 216);
constexpr COLORREF kAccentDown = RGB(30, 64, 175);
constexpr COLORREF kBg = RGB(243, 244, 246);
constexpr COLORREF kCard = RGB(255, 255, 255);
constexpr COLORREF kBorder = RGB(221, 225, 232);
constexpr COLORREF kText = RGB(17, 24, 39);
constexpr COLORREF kMuted = RGB(107, 114, 128);
constexpr COLORREF kOk = RGB(22, 163, 74);
constexpr COLORREF kErr = RGB(220, 38, 38);
constexpr COLORREF kIdle = RGB(156, 163, 175);

enum class LabelKind { Normal, Muted, Title, Section, Big };
struct LabelInfo { LabelKind kind; bool onCard; };
enum class BtnKind { Primary, Secondary, Danger, Nav };

std::map<HWND, LabelInfo> g_labels;
std::map<HWND, BtnKind> g_btnKind;
std::set<HWND> g_hot;
std::vector<RECT> g_cards[4];
HBRUSH g_brBg{}, g_brCard{};
RECT g_statusDot{};

int PageIndex(HWND h) {
    for (int i = 0; i < 4; ++i) if (g_pages[i] == h) return i;
    return -1;
}

HFONT MakeFont(int points, int weight, const wchar_t* face = L"Segoe UI") {
    return CreateFontW(-MulDiv(points, g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

void InitTheme() {
    HDC dc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    if (g_dpi < 96) g_dpi = 96;
    g_font = MakeFont(10, FW_NORMAL);
    g_fontBold = MakeFont(10, FW_SEMIBOLD);
    g_fontTitle = MakeFont(21, FW_SEMIBOLD);
    g_fontBig = MakeFont(15, FW_SEMIBOLD);
    g_fontSmall = MakeFont(9, FW_NORMAL);
    g_fontMono = MakeFont(10, FW_NORMAL, L"Consolas");
    g_brBg = CreateSolidBrush(kBg);
    g_brCard = CreateSolidBrush(kCard);
}

void DestroyTheme() {
    for (HFONT f : {g_font, g_fontBold, g_fontTitle, g_fontBig, g_fontSmall, g_fontMono}) if (f) DeleteObject(f);
    if (g_brBg) DeleteObject(g_brBg);
    if (g_brCard) DeleteObject(g_brCard);
}

RECT Scaled(int x, int y, int w, int h) { return RECT{S(x), S(y), S(x + w), S(y + h)}; }

void AddCard(int page, int x, int y, int w, int h) { g_cards[page].push_back(Scaled(x, y, w, h)); }

HWND MakeLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h,
               LabelKind kind = LabelKind::Normal, bool onCard = false, DWORD extra = 0) {
    HWND c = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | extra,
                           S(x), S(y), S(w), S(h), parent, nullptr, nullptr, nullptr);
    HFONT f = g_font;
    if (kind == LabelKind::Title) f = g_fontTitle;
    else if (kind == LabelKind::Section) f = g_fontBold;
    else if (kind == LabelKind::Big) f = g_fontBig;
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    g_labels[c] = {kind, onCard};
    return c;
}

LRESULT CALLBACK ButtonSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    switch (m) {
        case WM_MOUSEMOVE:
            if (!g_hot.count(h)) {
                g_hot.insert(h);
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0};
                TrackMouseEvent(&t);
                InvalidateRect(h, nullptr, FALSE);
            }
            break;
        case WM_MOUSELEAVE: g_hot.erase(h); InvalidateRect(h, nullptr, FALSE); break;
        case WM_NCDESTROY: g_hot.erase(h); RemoveWindowSubclass(h, ButtonSubclass, 1); break;
    }
    return DefSubclassProc(h, m, w, l);
}

HWND MakeButton(HWND parent, const wchar_t* text, int id, int x, int y, int w, int h, BtnKind kind = BtnKind::Secondary) {
    HWND c = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                           S(x), S(y), S(w), S(h), parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontBold), TRUE);
    g_btnKind[c] = kind;
    SetWindowSubclass(c, ButtonSubclass, 1, 0);
    return c;
}

HWND MakeField(HWND parent, int x, int y, int w, int h, int id, DWORD style, DWORD exStyle, const wchar_t* text = L"") {
    HWND c = CreateWindowExW(exStyle, L"EDIT", text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    return c;
}

void FillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HBRUSH br = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, op); SelectObject(dc, ob);
    DeleteObject(pen); DeleteObject(br);
}

void DrawCard(HDC dc, const RECT& r) { FillRound(dc, r, S(10), kCard, kBorder); }

void DrawStatusDot(HDC dc) {
    COLORREF col = g_statusState == 1 ? kOk : (g_statusState == 2 ? kErr : kIdle);
    HBRUSH br = CreateSolidBrush(col);
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, g_statusDot.left, g_statusDot.top, g_statusDot.right, g_statusDot.bottom);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(br); DeleteObject(pen);
}

void DrawOwnerButton(const DRAWITEMSTRUCT* d) {
    auto it = g_btnKind.find(d->hwndItem);
    BtnKind kind = it == g_btnKind.end() ? BtnKind::Secondary : it->second;
    const bool hot = g_hot.count(d->hwndItem) != 0;
    const bool down = (d->itemState & ODS_SELECTED) != 0;
    const bool disabled = (d->itemState & ODS_DISABLED) != 0;
    const int id = static_cast<int>(GetDlgCtrlID(d->hwndItem));
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    DrawThemeParentBackground(d->hwndItem, dc, &r);

    COLORREF fill = kCard, border = kBorder, text = kText;
    switch (kind) {
        case BtnKind::Primary:
            fill = down ? kAccentDown : (hot ? kAccentHot : kAccent); border = fill; text = RGB(255, 255, 255); break;
        case BtnKind::Secondary:
            fill = down ? RGB(235, 238, 243) : kCard; border = hot ? kAccent : kBorder; break;
        case BtnKind::Danger:
            fill = down ? RGB(254, 226, 226) : (hot ? RGB(254, 242, 242) : kCard); border = kErr; text = kErr; break;
        case BtnKind::Nav: {
            const bool sel = id - ID_NAV0 == g_navSel;
            fill = sel ? kSideSel : (hot ? kSideHot : kBgSide); border = fill; text = sel ? RGB(255, 255, 255) : kSideText;
            break;
        }
    }
    if (disabled && kind != BtnKind::Nav) { fill = RGB(236, 238, 241); border = kBorder; text = RGB(160, 166, 176); }

    FillRound(dc, r, S(kind == BtnKind::Nav ? 8 : 7), fill, border);
    if (kind == BtnKind::Nav && id - ID_NAV0 == g_navSel) {
        RECT bar{r.left, r.top + S(9), r.left + S(4), r.bottom - S(9)};
        HBRUSH ab = CreateSolidBrush(kAccent); FillRect(dc, &bar, ab); DeleteObject(ab);
    }

    wchar_t buf[128]{};
    GetWindowTextW(d->hwndItem, buf, 128);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text);
    HGDIOBJ of = SelectObject(dc, kind == BtnKind::Nav ? g_font : g_fontBold);
    RECT tr = r;
    UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if (kind == BtnKind::Nav) { tr.left += S(22); fmt |= DT_LEFT; } else fmt |= DT_CENTER;
    DrawTextW(dc, buf, -1, &tr, fmt);
    SelectObject(dc, of);
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT fr = r; InflateRect(&fr, -S(4), -S(4)); DrawFocusRect(dc, &fr);
    }
}

void DrawSidebar(HDC dc, const RECT& client) {
    RECT side{0, 0, S(kSidebarW), client.bottom};
    HBRUSH sb = CreateSolidBrush(kBgSide); FillRect(dc, &side, sb); DeleteObject(sb);

    // Logo mark: rounded accent tile with a small "photo" glyph (mountains + sun).
    RECT tile{S(24), S(28), S(24 + 40), S(28 + 40)};
    FillRound(dc, tile, S(10), kAccent, kAccent);
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    HPEN wpen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HGDIOBJ ob = SelectObject(dc, white), op = SelectObject(dc, wpen);
    POINT peaks[] = {{S(30), S(61)}, {S(40), S(44)}, {S(46), S(53)}, {S(52), S(47)}, {S(58), S(61)}};
    Polygon(dc, peaks, 5);
    Ellipse(dc, S(48), S(36), S(54), S(42));
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(white); DeleteObject(wpen);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ of = SelectObject(dc, g_fontBig);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT t1{S(76), S(28), S(kSidebarW - 8), S(50)};
    DrawTextW(dc, L"PSD Explorer", -1, &t1, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, g_fontSmall);
    SetTextColor(dc, kSideText);
    RECT t2{S(76), S(50), S(kSidebarW - 8), S(68)};
    DrawTextW(dc, (std::wstring(L"Versión ") + kVersion).c_str(), -1, &t2, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    RECT foot{S(24), client.bottom - S(78), S(kSidebarW - 20), client.bottom - S(20)};
    DrawTextW(dc, L"Miniaturas y vista previa de tus PSD, PSB y fotos RAW en el Explorador de Windows.", -1, &foot,
              DT_LEFT | DT_WORDBREAK);
    SelectObject(dc, of);
}
