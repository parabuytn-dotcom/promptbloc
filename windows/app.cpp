/* PromptBloc 3 : bloc-notes de prompts par projet. Win32 + GDI+, aucune dependance a installer. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
using std::min;
using std::max;
#include <objidl.h>
#include <objbase.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <commdlg.h>
#include <shellapi.h>
#include <limits.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <gdiplus.h>
#include "app.h"

#define CLASSNAME L"PromptBlocWnd"
#define DLGCLASS  L"PromptBlocDlg"
#define APPTITLE  L"PromptBloc"
#define TIMER_SAVE 1
#define TIMER_TOAST 2
#define TIMER_ANIM 3
#define TIMER_SYNC 4
#define TIMER_MINUTE 5

#include "core.inc"

/* ---------------- Theme ---------------- */
#define RGBX(h) RGB(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)
enum : unsigned {
    C_BG = 0x15161D, C_SIDE = 0x0F1015, C_PANEL = 0x1C1E27, C_CARD = 0x1C1E27, C_HOVER = 0x242734,
    C_SEL = 0x2B2E3F, C_LINE = 0x2C2F3D, C_TEXT = 0xEDEEF5, C_SOFT = 0xA9ADC1, C_MUTED = 0x6F7389,
    C_A1 = 0xFF8A5C, C_A2 = 0xA855F7, C_GREEN = 0x3DD68C, C_RED = 0xF4607A
};
static const unsigned PALETTE[] = { 0xFF8A5C, 0x8B7CFF, 0x38BDF8, 0x3DD68C, 0xF472B6, 0xFACC15, 0x2DD4BF, 0xF87171 };
static unsigned projColor(const std::string &id) { Proj *p = findProj(id); return PALETTE[p ? p->color : 0]; }

static HINSTANCE hInst;
static HWND hMain, hTitle, hBody, hPreview, hDue, hResult;
static std::string sessEmail, sessRefresh;       /* modifies uniquement sur le fil de l'interface */
static std::wstring syncStatus;
static volatile LONG syncBusy = 0;
static void afterMerge(void);
static void redraw(void);
static void showToast(const WCHAR *s);
static void pickPhotos(void);
static void layout(void);
static void dropPhotos(HDROP d);
static void checkReminders(void);
static void removeTray(void);
static UINT dpi = 96;
#define S(x) MulDiv((x), dpi, 96)

static HFONT fText, fSmall, fBold, fCaps, fHead, fTitle, fMono, fRank, fLogo;
static HBRUSH brPanel;

static HFONT makeFont(int px, int weight, const WCHAR *face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

#include "draw.inc"

/* ---------------- Etat de l'interface ---------------- */
static int page = 0;                 /* 0 = projet, 1 = priorites, 2 = outils */
static RECT cardPdf, cardOcr, attachRow;
static int curKind = K_PROMPT;
static std::string curProj, curItem, prioSel, loadedItem;
static BOOL loadingUI = FALSE;
static int scrollSide = 0, scrollList = 0, scrollPrio = 0;
static int maxSide = 0, maxList = 0, maxPrio = 0;
static RECT areaSide, areaList, areaPrio, cardEditor, cardPreview, titleLine;
static WCHAR toast[160];

enum Act { A_NONE, A_PRIOPAGE, A_PROJECT, A_ADDPROJ, A_RENPROJ, A_DELPROJ, A_PROMPT, A_ADDPR, A_DELPR,
           A_COPY, A_DONE, A_RANKCARD, A_TOP, A_UP, A_DOWN, A_BOTTOM, A_MARKDONE, A_OPEN,
           A_KIND, A_ACCOUNT, A_SIGNOUT, A_PHOTO, A_PHOTODEL, A_PHOTOCAP, A_DUE,
           A_BADCHECK, A_BADDEL, A_ATTACH, A_PATHS, A_FILEOPEN, A_FILEDEL, A_TOOLS,
           A_PDFADD, A_PDFCLEAR, A_PDFLEVEL, A_PDFMAKE, A_PDFSHRINK, A_PDFSHOW, A_KEY, A_OCR, A_OCRCOPY, A_OCRNOTE, A_OCRPROMPT };
struct Hit { RECT r; Act act; DWORD arg; };
/* les zones cliquables designent les elements par leur rang dans cette liste, refaite a chaque affichage */
static std::vector<std::string> keys;
static DWORD keyOf(const std::string &id) {
    for (size_t i = 0; i < keys.size(); i++) if (keys[i] == id) return (DWORD)i;
    keys.push_back(id); return (DWORD)keys.size() - 1;
}
static Hit hits[1024];
static int nHits = 0;
static Act hotAct = A_NONE, downAct = A_NONE;
static DWORD hotArg = 0, downArg = 0;

static void addHit(RECT r, Act a, DWORD arg = 0, const RECT *clip = NULL) {
    if (clip && !IntersectRect(&r, &r, clip)) return;
    if (nHits < 1024) { Hit h = { r, a, arg }; hits[nHits++] = h; }
}
static BOOL isHot(Act a, DWORD arg = 0) { return hotAct == a && hotArg == arg; }
static Hit hitAt(int x, int y) {
    POINT p = { x, y };
    for (int i = nHits - 1; i >= 0; i--) if (PtInRect(&hits[i].r, p)) return hits[i];
    Hit none = { {0, 0, 0, 0}, A_NONE, 0 }; return none;
}

enum Style { ST_PRIMARY, ST_SOFT, ST_GHOST, ST_DANGER, ST_SUCCESS };
static void paintButton(Graphics &g, RECT r, const WCHAR *label, Icon ic, Style st, BOOL hot, BOOL enabled) {
    unsigned fg = C_TEXT;
    int rad = S(10);
    if (st == ST_PRIMARY) { gradRound(g, r, rad, C_A1, C_A2, enabled ? 255 : 70); if (hot && enabled) fillRound(g, r, rad, col(0xFFFFFF, 30)); fg = 0xFFFFFF; }
    else if (st == ST_SOFT) { fillRound(g, r, rad, col(hot && enabled ? 0x343849 : 0x282B39)); }
    else if (st == ST_GHOST) { if (hot && enabled) fillRound(g, r, rad, col(0x2A2D3C)); strokeRound(g, r, rad, col(C_LINE)); fg = C_SOFT; if (hot) fg = C_TEXT; }
    else if (st == ST_DANGER) { fillRound(g, r, rad, col(C_RED, hot && enabled ? 60 : 24)); fg = C_RED; }
    else { fillRound(g, r, rad, col(C_GREEN, hot && enabled ? 60 : 30)); fg = C_GREEN; }
    if (!enabled) fg = st == ST_PRIMARY ? 0xB8A8C4 : C_MUTED;
    int tw = label[0] ? textWidth(label, fBold) : 0;
    int iw = ic != IC_NONE ? S(16) : 0, gap = (tw && iw) ? S(8) : 0;
    int x = r.left + (r.right - r.left - tw - iw - gap) / 2, cy = (r.top + r.bottom) / 2;
    if (iw) icon(g, ic, x + iw / 2, cy, col(fg));
    if (tw) { RECT t = { x + iw + gap, r.top, r.right, r.bottom }; text(g, label, t, fBold, fg); }
}
static void button(Graphics &g, RECT r, const WCHAR *label, Icon ic, Style st, Act a, BOOL enabled = TRUE) {
    paintButton(g, r, label, ic, st, isHot(a), enabled);
    if (enabled) addHit(r, a);
}

static std::wstring displayTitle(const Item &p) {
    const std::wstring &s = p.title.empty() ? p.body : p.title;
    std::wstring o;
    size_t i = s.find_first_not_of(L" \r\n\t");
    for (; i != std::wstring::npos && i < s.size() && s[i] != L'\r' && s[i] != L'\n' && o.size() < 150; i++) o += s[i] == L'\t' ? L' ' : s[i];
    return o.empty() ? L"Sans titre" : o;
}
static std::wstring snippet(const Item &p) {
    std::wstring o; bool space = true;
    for (size_t i = 0; i < p.body.size() && o.size() < 220; i++) {
        WCHAR c = p.body[i]; bool ws = c == L' ' || c == L'\r' || c == L'\n' || c == L'\t';
        if (ws && space) continue;
        o += ws ? L' ' : c; space = ws;
    }
    return o.empty() ? L"Vide" : o;
}
static std::wstring formatDue(long long ms) {
    if (!ms) return L"";
    unsigned long long v = (unsigned long long)(ms + 11644473600000LL) * 10000ULL;
    FILETIME f = { (DWORD)v, (DWORD)(v >> 32) }; SYSTEMTIME u, l;
    if (!FileTimeToSystemTime(&f, &u) || !SystemTimeToTzSpecificLocalTime(NULL, &u, &l)) return L"";
    WCHAR b[40]; wsprintfW(b, L"%02d/%02d/%04d %02d:%02d", l.wDay, l.wMonth, l.wYear, l.wHour, l.wMinute); return b;
}
static long long localToMs(SYSTEMTIME l) {
    SYSTEMTIME u; FILETIME f, check;
    if (!SystemTimeToFileTime(&l, &check) || !TzSpecificLocalTimeToSystemTime(NULL, &l, &u) || !SystemTimeToFileTime(&u, &f)) return 0;
    unsigned long long v = ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime;
    return (long long)(v / 10000ULL - 11644473600000ULL);
}
/* accepte JJ/MM HH:MM ou JJ/MM/AAAA HH:MM */
static long long parseDue(const WCHAR *s) {
    int d = 0, mo = 0, y = 0, h = 0, mi = 0;
    SYSTEMTIME t; GetLocalTime(&t);
    if (swscanf(s, L"%d/%d/%d %d:%d", &d, &mo, &y, &h, &mi) != 5) {
        if (swscanf(s, L"%d/%d %d:%d", &d, &mo, &h, &mi) != 4) return 0;
        y = t.wYear;
    }
    if (y < 100) y += 2000;
    if (y > 2200 || h < 0 || h > 23 || mi < 0 || mi > 59) return 0;
    t.wYear = (WORD)y; t.wMonth = (WORD)mo; t.wDay = (WORD)d; t.wHour = (WORD)h; t.wMinute = (WORD)mi; t.wSecond = 0; t.wMilliseconds = 0; t.wDayOfWeek = 0;
    return localToMs(t);
}
static std::vector<std::string> queue_;
static int queuePos(const std::string &id) { for (size_t i = 0; i < queue_.size(); i++) if (queue_[i] == id) return (int)i; return -1; }
#define nQueue ((int)queue_.size())

/* ---------------- Positions animees des cartes de priorite ---------------- */
struct Anim { std::string id; float y; };
static std::vector<Anim> anims;
static BOOL animating = FALSE, pressCard = FALSE, dragging = FALSE;
static std::string dragId;
static int dragFrom = 0, dragTo = 0, dragGrab = 0, pressY = 0, mouseY = 0;

static void startAnim(void) { if (!animating) { animating = TRUE; SetTimer(hMain, TIMER_ANIM, 15, NULL); } }
static float *animY(const std::string &id, float target) {
    for (auto &a : anims) if (a.id == id) return &a.y;
    anims.push_back({ id, target }); return &anims.back().y;
}
#define PITCH S(86)
#define CARDH S(76)
static int slotOf(int i) { /* case occupee par la carte i pendant un glissement */
    if (!dragging || i == dragFrom) return i;
    int k = i > dragFrom ? i - 1 : i;
    return k >= dragTo ? k + 1 : k;
}

struct BadLayout { RECT title, body; bool found; };
static BadLayout activeBad(void);
static void scrollToActive(void);
/* ---------------- Mise en page des champs de saisie ---------------- */
static void updateScrollbar(HWND h) {
    if (!IsWindowVisible(h)) return;
    RECT r; GetClientRect(h, &r);
    HDC dc = GetDC(h); HGDIOBJ old = SelectObject(dc, fMono);
    TEXTMETRICW tm; GetTextMetricsW(dc, &tm);
    SelectObject(dc, old); ReleaseDC(h, dc);
    int lines = Edit_GetLineCount(h), visible = tm.tmHeight ? r.bottom / tm.tmHeight : 1;
    ShowScrollBar(h, SB_VERT, lines > visible);
}
static void place(HWND h, const RECT &r, BOOL show) {
    if (show) {
        MoveWindow(h, r.left, r.top, max(0, (int)(r.right - r.left)), max(0, (int)(r.bottom - r.top)), TRUE);
        ShowWindow(h, SW_SHOWNA);
    } else ShowWindow(h, SW_HIDE);
}
static RECT dueRow;
static void layout(void) {
    RECT rc; GetClientRect(hMain, &rc);
    int W = rc.right, H = rc.bottom, side = S(240), m = S(28);
    int headH = page == 0 ? S(146) : S(100);
    areaSide = mkr(0, S(242), side, H - S(242) - S(134));
    int x = side + m;
    areaList = mkr(x, headH, curKind == K_PHOTO ? W - x - S(20) : curKind == K_BAD ? W - x - S(18) : S(300), H - headH - S(20));
    int ex = x + S(318);
    cardEditor = mkr(ex, headH, W - ex - m, H - headH - S(24));
    int pw = max(S(340), (W - side - 2 * m) * 42 / 100);
    cardPreview = mkr(W - m - pw, S(100), pw, H - S(124));
    if (page == 1) areaPrio = mkr(x, S(100), cardPreview.left - S(18) - x, H - S(120));

    Item *cur = findItem(curItem);
    BOOL edit = page == 0 && curKind != K_PHOTO && curKind != K_BAD && cur != NULL;
    BOOL rem = edit && cur->kind == K_REMINDER;
    RECT t = mkr(cardEditor.left + S(22), cardEditor.top + S(18), cardEditor.right - cardEditor.left - S(44), S(34));
    BOOL badMode = page == 0 && curKind == K_BAD;
    if (!badMode) place(hTitle, t, edit);
    titleLine = mkr(t.left, t.bottom + S(10), t.right - t.left, 1);
    dueRow = mkr(t.left, titleLine.bottom + S(12), t.right - t.left, rem ? S(82) : 0);
    place(hDue, mkr(dueRow.left + S(12), dueRow.top + S(8), S(150), S(22)), rem);
    int attachH = edit && cur->kind == K_PROMPT ? S(80) : 0;
    attachRow = mkr(t.left, cardEditor.bottom - S(74) - attachH, t.right - t.left, attachH);
    RECT b = { t.left, dueRow.bottom + S(12), cardEditor.right - S(12), cardEditor.bottom - S(78) - attachH };
    if (!badMode) place(hBody, b, edit);
    RECT pv = { cardPreview.left + S(22), cardPreview.top + S(104), cardPreview.right - S(12), cardPreview.bottom - S(130) };
    place(hPreview, pv, page == 1 && findItem(prioSel) != NULL);
    int pdfW = max(S(300), (W - side - 2 * m - S(16)) * 40 / 100);
    cardPdf = mkr(x, S(100), pdfW, H - S(118));
    cardOcr = mkr(cardPdf.right + S(16), S(100), W - m - cardPdf.right - S(16), H - S(118));
    RECT res = { cardOcr.left + S(32), cardOcr.top + S(154), cardOcr.right - S(24), cardOcr.bottom - S(106) };
    place(hResult, res, page == 2);
    if (page == 0 && curKind == K_BAD) {   /* champs poses directement sur la carte active */
        BadLayout bl = activeBad();
        place(hTitle, bl.title, bl.found && bl.title.top >= areaList.top && bl.title.bottom <= areaList.bottom);
        place(hBody, bl.body, bl.found && bl.body.top >= areaList.top && bl.body.bottom <= areaList.bottom);
    }
    updateScrollbar(hBody); updateScrollbar(hPreview); updateScrollbar(hResult);
}
static void redraw(void) { InvalidateRect(hMain, NULL, FALSE); }

/* ---------------- Peinture ---------------- */
static void scrollThumb(Graphics &g, const RECT &area, int pos, int maxPos) {
    if (maxPos <= 0) return;
    int h = area.bottom - area.top, th = max(S(30), MulDiv(h, h, h + maxPos));
    int y = area.top + MulDiv(h - th, pos, maxPos);
    fillRound(g, mkr(area.right - S(5), y, S(4), th), S(2), col(0xFFFFFF, 38));
}
static void clampScroll(int *pos, int *maxPos, int content, const RECT &area) {
    *maxPos = max(0, content - (int)(area.bottom - area.top));
    *pos = max(0, min(*pos, *maxPos));
}
static void emptyState(Graphics &g, RECT r, const WCHAR *head, const WCHAR *sub) {
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    gradRound(g, mkr(cx - S(30), cy - S(86), S(60), S(60)), S(18), C_A1, C_A2, 55);
    icon(g, IC_PLUS, cx, cy - S(56), col(C_TEXT));
    RECT a = { r.left + S(12), cy - S(8), r.right - S(12), cy + S(22) };
    text(g, head, a, fBold, C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    RECT b = { r.left + S(20), cy + S(26), r.right - S(20), cy + S(90) };
    text(g, sub, b, fSmall, C_MUTED, DT_CENTER | DT_WORDBREAK);
}

static void paintSidebar(Graphics &g, int H) {
    int side = S(240);
    SolidBrush bg(col(C_SIDE)); g.FillRectangle(&bg, 0, 0, side, H);
    SolidBrush ln(col(C_LINE, 150)); g.FillRectangle(&ln, side - 1, 0, 1, H);
    RECT logo = mkr(S(20), S(22), S(38), S(38));
    gradRound(g, logo, S(11), C_A1, C_A2);
    {
        Pen p(col(0xFFFFFF), (REAL)S(3)); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
        Point pts[3] = { Point(logo.left + S(11), logo.top + S(12)), Point(logo.left + S(18), logo.top + S(19)), Point(logo.left + S(11), logo.top + S(26)) };
        g.DrawLines(&p, pts, 3);
        g.DrawLine(&p, Point(logo.left + S(21), logo.top + S(26)), Point(logo.left + S(28), logo.top + S(26)));
    }
    text(g, L"PromptBloc", mkr(S(70), S(22), S(160), S(38)), fLogo, C_TEXT);

    queue_ = buildQueue();
    RECT nav = mkr(S(12), S(86), side - S(24), S(46));
    if (page == 1) { gradRound(g, nav, S(11), C_A1, C_A2, 46); strokeRound(g, nav, S(11), col(C_A2, 110)); }
    else if (isHot(A_PRIOPAGE)) fillRound(g, nav, S(11), col(C_HOVER));
    icon(g, IC_LIST, nav.left + S(22), (nav.top + nav.bottom) / 2, col(page == 1 ? C_TEXT : C_SOFT));
    text(g, L"Priorités", mkr(nav.left + S(42), nav.top, S(120), S(46)), fBold, page == 1 ? C_TEXT : C_SOFT);
    WCHAR num[16]; wsprintfW(num, L"%d", nQueue);
    int bw = max(S(28), textWidth(num, fCaps) + S(14));
    RECT badge = mkr(nav.right - bw - S(10), nav.top + S(12), bw, S(22));
    gradRound(g, badge, S(11), C_A1, C_A2);
    text(g, num, badge, fCaps, 0xFFFFFF, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    addHit(nav, A_PRIOPAGE);
    RECT nv = mkr(S(12), S(136), side - S(24), S(46));
    if (page == 2) { gradRound(g, nv, S(11), C_A1, C_A2, 46); strokeRound(g, nv, S(11), col(C_A2, 110)); }
    else if (isHot(A_TOOLS)) fillRound(g, nv, S(11), col(C_HOVER));
    icon(g, IC_PEN, nv.left + S(22), (nv.top + nv.bottom) / 2, col(page == 2 ? C_TEXT : C_SOFT));
    text(g, L"Outils", mkr(nv.left + S(42), nv.top, S(150), S(46)), fBold, page == 2 ? C_TEXT : C_SOFT);
    addHit(nv, A_TOOLS);

    text(g, L"MES PROJETS", mkr(S(24), S(206), S(180), S(24)), fCaps, C_MUTED);
    std::vector<Proj *> pl = listProjs();
    clampScroll(&scrollSide, &maxSide, (int)pl.size() * S(44), areaSide);
    g.SetClip(toR(areaSide));
    for (int i = 0; i < (int)pl.size(); i++) {
        RECT r = mkr(S(12), areaSide.top + i * S(44) - scrollSide, side - S(24), S(40));
        if (r.bottom < areaSide.top || r.top > areaSide.bottom) continue;
        BOOL sel = page == 0 && pl[i]->id == curProj;
        unsigned c = PALETTE[pl[i]->color];
        DWORD key = keyOf(pl[i]->id);
        if (sel) { fillRound(g, r, S(10), col(C_SEL)); fillRound(g, mkr(r.left, r.top + S(10), S(3), S(20)), S(2), col(c)); }
        else if (isHot(A_PROJECT, key)) fillRound(g, r, S(10), col(C_HOVER));
        dot(g, r.left + S(20), (r.top + r.bottom) / 2, S(5), col(c));
        text(g, pl[i]->name.c_str(), mkr(r.left + S(36), r.top, r.right - r.left - S(76), S(40)), sel ? fBold : fText, sel ? C_TEXT : C_SOFT);
        wsprintfW(num, L"%d", (int)listItems(pl[i]->id, K_PROMPT).size());
        text(g, num, mkr(r.right - S(40), r.top, S(28), S(40)), fSmall, C_MUTED, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        addHit(r, A_PROJECT, key, &areaSide);
    }
    g.ResetClip();
    scrollThumb(g, areaSide, scrollSide, maxSide);
    button(g, mkr(S(16), H - S(126), side - S(32), S(42)), L"Nouveau projet", IC_PLUS, ST_SOFT, A_ADDPROJ);
    /* compte et synchronisation */
    BOOL signedIn = !sessRefresh.empty();
    RECT acc = mkr(S(16), H - S(72), side - S(32), S(56));
    fillRound(g, acc, S(12), col(isHot(A_ACCOUNT) ? C_HOVER : 0x17181F));
    strokeRound(g, acc, S(12), col(C_LINE));
    dot(g, acc.left + S(18), acc.top + S(19), S(4), col(syncBusy ? 0xFACC15 : signedIn ? C_GREEN : C_MUTED));
    text(g, signedIn ? L"Synchroniser" : L"Se connecter", mkr(acc.left + S(32), acc.top + S(8), S(140), S(22)), fBold, C_TEXT);
    std::wstring line = !syncStatus.empty() ? syncStatus : signedIn ? wide(sessEmail) : L"pour synchroniser avec l'iPhone";
    text(g, line.c_str(), mkr(acc.left + S(14), acc.top + S(31), acc.right - acc.left - S(22), S(18)), fSmall, C_MUTED);
    addHit(acc, A_ACCOUNT);
    if (signedIn) {
        RECT out = mkr(acc.right - S(34), acc.top + S(6), S(28), S(26));
        if (isHot(A_SIGNOUT)) fillRound(g, out, S(7), col(0x343849));
        text(g, L"×", out, fTitle, C_MUTED, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addHit(out, A_SIGNOUT);
    }
}

/* ---------------- Vignettes des photos ---------------- */
struct Thumb { std::string id; Bitmap *bmp; };
static std::vector<Thumb> thumbs;
static Bitmap *thumbnail(const std::string &id) {
    for (auto &t : thumbs) if (t.id == id) return t.bmp;
    std::wstring path = photoPath(id);
    if (!fileExists(path)) return NULL;
    Bitmap src(path.c_str());
    int w = src.GetWidth(), h = src.GetHeight();
    if (src.GetLastStatus() != Ok || w <= 0 || h <= 0) return NULL;
    int side = min(w, h), out = 360;
    Bitmap *t = new Bitmap(out, out, PixelFormat32bppPARGB);
    { Graphics g(t); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.DrawImage(&src, Rect(0, 0, out, out), (w - side) / 2, (h - side) / 2, side, side, UnitPixel); }
    if (thumbs.size() > 80) { delete thumbs.front().bmp; thumbs.erase(thumbs.begin()); }
    thumbs.push_back({ id, t }); return t;
}
static void paintPhotos(Graphics &g, const std::vector<Item *> &list) {
    int w = areaList.right - areaList.left - S(8), cell = S(190), gap = S(14);
    int cols = max(1, (w + gap) / (cell + gap));
    cell = (w - (cols - 1) * gap) / cols;
    int pitch = cell + S(38);
    clampScroll(&scrollList, &maxList, ((int)list.size() + cols - 1) / cols * pitch, areaList);
    g.SetClip(toR(areaList));
    for (int i = 0; i < (int)list.size(); i++) {
        RECT r = mkr(areaList.left + (i % cols) * (cell + gap), areaList.top + (i / cols) * pitch - scrollList, cell, cell);
        if (r.bottom + S(30) < areaList.top || r.top > areaList.bottom) continue;
        DWORD key = keyOf(list[i]->id);
        fillRound(g, r, S(14), col(C_CARD));
        Bitmap *b = thumbnail(list[i]->id);
        if (b) {
            GraphicsPath path; roundPath(path, r, S(14));
            GraphicsState st = g.Save(); g.SetClip(&path, CombineModeIntersect); g.DrawImage(b, toR(r)); g.Restore(st);
        } else text(g, L"En attente de synchronisation", r, fSmall, C_MUTED, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        BOOL hot = isHot(A_PHOTO, key) || isHot(A_PHOTODEL, key) || isHot(A_PHOTOCAP, key);
        strokeRound(g, r, S(14), hot ? col(C_A2) : col(C_LINE), hot ? 2.0f : 1.0f);
        addHit(r, A_PHOTO, key, &areaList);
        RECT cap = mkr(r.left, r.bottom + S(4), cell, S(24));
        text(g, list[i]->title.empty() ? L"Ajouter une légende" : list[i]->title.c_str(), cap, fSmall, list[i]->title.empty() ? C_MUTED : C_SOFT);
        addHit(cap, A_PHOTOCAP, key, &areaList);
        if (hot) {
            RECT del = mkr(r.right - S(40), r.top + S(8), S(32), S(32));
            fillRound(g, del, S(9), col(0x101116, 220)); icon(g, IC_TRASH, del.left + S(16), del.top + S(16), col(C_RED));
            addHit(del, A_PHOTODEL, key, &areaList);
        }
    }
    g.ResetClip();
    scrollThumb(g, areaList, scrollList, maxList);
    if (list.empty()) emptyState(g, areaList, L"Aucune photo", L"Ajoute des images avec le bouton, ou glisse-les dans la fenêtre.");
}

static void paintBadPage(Graphics &g);
static void paintAttachments(Graphics &g, const Item &prompt, RECT area);
static void paintToolsPage(Graphics &g, int W, int H);
static void paintProjectPage(Graphics &g, int W, int H) {
    int x = S(240) + S(28);
    Proj *pr = findProj(curProj);
    if (!pr) {
        RECT r = { S(240), 0, W, H - S(60) };
        emptyState(g, r, L"Crée ton premier projet", L"Un espace pour tes prompts, idées, photos et rappels.");
        int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        button(g, mkr(cx - S(100), cy + S(72), S(200), S(44)), L"Nouveau projet", IC_PLUS, ST_PRIMARY, A_ADDPROJ);
        return;
    }
    int right = W - S(28), bx = right - S(206);
    button(g, mkr(bx, S(32), S(206), S(42)), KIND_NEW[curKind], IC_PLUS, ST_PRIMARY, A_ADDPR);
    button(g, mkr(bx - S(52), S(32), S(42), S(42)), L"", IC_TRASH, ST_GHOST, A_DELPROJ);
    button(g, mkr(bx - S(104), S(32), S(42), S(42)), L"", IC_PEN, ST_GHOST, A_RENPROJ);
    dot(g, x + S(7), S(43), S(7), col(projColor(curProj)));
    text(g, pr->name.c_str(), mkr(x + S(24), S(24), bx - S(130) - x, S(38)), fHead, C_TEXT);
    WCHAR s[160];
    wsprintfW(s, L"%d prompt(s)  ·  %d photo(s)", (int)listItems(curProj, K_PROMPT).size(), (int)listItems(curProj, K_PHOTO).size());
    text(g, s, mkr(x + S(24), S(62), S(400), S(22)), fSmall, C_MUTED);
    /* sections */
    int cx = x;
    for (int k = 0; k < K_SECTIONS; k++) {
        int n = 0; for (Item *it : listItems(curProj, k)) if (!it->done) n++;
        if (n) wsprintfW(s, L"%s  %d", KIND_LABEL[k], n); else lstrcpynW(s, KIND_LABEL[k], 160);
        int cw = textWidth(s, fBold) + S(24);
        RECT chip = mkr(cx, S(98), cw, S(34));
        if (k == curKind) gradRound(g, chip, S(17), C_A1, C_A2);
        else fillRound(g, chip, S(17), col(isHot(A_KIND, k) ? C_SEL : C_CARD));
        text(g, s, chip, fBold, k == curKind ? 0xFFFFFF : C_SOFT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addHit(chip, A_KIND, k);
        cx += cw + S(7);
    }

    std::vector<Item *> list = listItems(curProj, curKind);
    if (curKind == K_PHOTO) { paintPhotos(g, list); return; }
    if (curKind == K_BAD) { paintBadPage(g); return; }
    int pitch = S(94);
    clampScroll(&scrollList, &maxList, (int)list.size() * pitch, areaList);
    g.SetClip(toR(areaList));
    for (int i = 0; i < (int)list.size(); i++) {
        Item *p = list[i];
        RECT r = mkr(areaList.left, areaList.top + i * pitch - scrollList, areaList.right - areaList.left - S(8), S(84));
        if (r.bottom < areaList.top || r.top > areaList.bottom) continue;
        BOOL sel = p->id == curItem; DWORD key = keyOf(p->id);
        fillRound(g, r, S(12), col(sel ? C_SEL : isHot(A_PROMPT, key) ? C_HOVER : C_CARD));
        strokeRound(g, r, S(12), sel ? col(projColor(curProj), 200) : col(C_LINE), sel ? 1.6f : 1.0f);
        int left = r.left + S(16);
        if (p->done) { dot(g, left + S(8), r.top + S(22), S(9), col(C_GREEN, 45)); icon(g, IC_CHECK, left + S(8), r.top + S(22), col(C_GREEN)); left += S(26); }
        std::wstring t = displayTitle(*p), sn = snippet(*p);
        text(g, t.c_str(), mkr(left, r.top + S(11), r.right - left - S(14), S(22)), fBold, p->done ? C_MUTED : C_TEXT);
        if (p->kind == K_REMINDER) {
            std::wstring d = p->due ? formatDue(p->due) : L"Sans date";
            text(g, d.c_str(), mkr(r.left + S(16), r.top + S(37), r.right - r.left - S(30), S(18)), fCaps, !p->done && p->due && p->due < nowMs() ? C_RED : C_A1);
            text(g, sn.c_str(), mkr(r.left + S(16), r.top + S(57), r.right - r.left - S(30), S(18)), fSmall, C_MUTED);
        } else {
            RECT sr = { r.left + S(16), r.top + S(39), r.right - S(14), r.top + S(75) };
            text(g, sn.c_str(), sr, fSmall, p->done ? 0x565A6E : C_SOFT + 0u, DT_WORDBREAK | DT_EDITCONTROL);
        }
        addHit(r, A_PROMPT, key, &areaList);
    }
    g.ResetClip();
    scrollThumb(g, areaList, scrollList, maxList);
    if (list.empty()) emptyState(g, areaList, L"Rien ici", L"Ctrl+N pour ajouter un élément.");

    fillRound(g, cardEditor, S(16), col(C_PANEL));
    strokeRound(g, cardEditor, S(16), col(C_LINE));
    Item *cur = findItem(curItem);
    if (!cur) {
        emptyState(g, cardEditor, L"Prêt à écrire", L"Choisis un élément dans la liste ou crées-en un nouveau.");
        addHit(cardEditor, A_ADDPR);
        return;
    }
    SolidBrush ln(col(C_LINE)); g.FillRectangle(&ln, toR(titleLine));
    if (cur->kind == K_REMINDER) {
        RECT f = mkr(dueRow.left, dueRow.top, S(174), S(38));
        fillRound(g, f, S(10), col(C_PANEL)); strokeRound(g, f, S(10), col(C_A2, 120));
        std::wstring state = cur->due ? L"Entrée pour valider la date" : L"Format : JJ/MM HH:MM";
        text(g, state.c_str(), mkr(f.right + S(10), f.top, dueRow.right - f.right - S(10), S(38)), fSmall, C_MUTED);
        const WCHAR *lab[5] = { L"+1 h", L"Ce soir", L"Demain 9 h", L"+1 semaine", L"Aucun" };
        int bw = min((int)S(104), (int)(dueRow.right - dueRow.left - 4 * S(6)) / 5);
        for (int k = 0; k < 5; k++) {
            RECT b = mkr(dueRow.left + k * (bw + S(6)), dueRow.top + S(46), bw, S(34));
            paintButton(g, b, lab[k], IC_NONE, ST_SOFT, isHot(A_DUE, k), TRUE); addHit(b, A_DUE, k);
        }
    }
    if (cur->kind == K_PROMPT) paintAttachments(g, *cur, attachRow);
    int fy = cardEditor.bottom - S(60);
    g.FillRectangle(&ln, cardEditor.left + 1, fy - S(10), cardEditor.right - cardEditor.left - 2, 1);
    button(g, mkr(cardEditor.left + S(16), fy + S(4), S(166), S(40)), cur->done ? L"À refaire" : L"Marquer terminé",
           cur->done ? IC_UNDO : IC_CHECK, cur->done ? ST_SOFT : ST_SUCCESS, A_DONE);
    button(g, mkr(cardEditor.left + S(192), fy + S(4), S(40), S(40)), L"", IC_TRASH, ST_DANGER, A_DELPR);
    button(g, mkr(cardEditor.right - S(136), fy + S(4), S(120), S(40)), L"Copier", IC_COPY, ST_PRIMARY, A_COPY);
}

static void paintRankCard(Graphics &g, int rank, const Item *p, RECT r, BOOL lifted) {
    BOOL sel = p->id == prioSel;
    if (lifted) for (int i = 4; i >= 1; i--) { RECT sh = r; InflateRect(&sh, S(i * 2), S(i)); OffsetRect(&sh, 0, S(5)); fillRound(g, sh, S(16), col(0, 22)); }
    fillRound(g, r, S(14), col(lifted ? 0x343850 : sel ? C_SEL : isHot(A_RANKCARD, keyOf(p->id)) ? C_HOVER : C_CARD));
    strokeRound(g, r, S(14), sel || lifted ? col(C_A2, 210) : col(C_LINE), sel || lifted ? 1.6f : 1.0f);
    int cy = (r.top + r.bottom) / 2;
    for (int a = 0; a < 2; a++) for (int b = -1; b <= 1; b++) dot(g, r.left + S(14) + a * S(6), cy + b * S(6), max(1, S(2) - 0), col(C_MUTED, 170));
    RECT badge = mkr(r.left + S(34), cy - S(19), S(38), S(38));
    if (rank == 1) gradRound(g, badge, S(12), C_A1, C_A2);
    else fillRound(g, badge, S(12), rank <= 3 ? col(C_A2, 55) : col(0x2A2D3C));
    WCHAR num[16]; wsprintfW(num, L"%d", rank);
    text(g, num, badge, fRank, rank <= 3 ? 0xFFFFFF : C_SOFT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    int left = r.left + S(88), w = r.right - left - S(14);
    std::wstring t = displayTitle(*p), sn = snippet(*p);
    text(g, t.c_str(), mkr(left, r.top + S(12), w, S(24)), fBold, C_TEXT);
    Proj *pj = findProj(p->pid); unsigned c = projColor(p->pid);
    const WCHAR *name = pj ? pj->name.c_str() : L"?";
    int pw = min(textWidth(name, fCaps) + S(20), w * 55 / 100);
    RECT pill = mkr(left, r.top + S(43), pw, S(21));
    fillRound(g, pill, S(10), col(c, 36));
    RECT pt = pill; InflateRect(&pt, -S(9), 0);
    text(g, name, pt, fCaps, c);
    text(g, sn.c_str(), mkr(pill.right + S(10), pill.top, r.right - pill.right - S(24), S(21)), fSmall, C_MUTED);
}

static void paintPriorityPage(Graphics &g) {
    int x = S(240) + S(28);
    text(g, L"Priorités", mkr(x, S(24), S(400), S(38)), fHead, C_TEXT);
    text(g, L"Glisse les cartes pour choisir ton ordre  ·  Alt + ↑ ↓ au clavier", mkr(x, S(62), S(600), S(22)), fSmall, C_MUTED);

    clampScroll(&scrollPrio, &maxPrio, nQueue * PITCH, areaPrio);
    g.SetClip(toR(areaPrio));
    int w = areaPrio.right - areaPrio.left - S(10), baseY = areaPrio.top + S(2) - scrollPrio;
    for (int i = 0; i < nQueue; i++) {
        Item *it = findItem(queue_[i]);
        if (!it || (dragging && queue_[i] == dragId)) continue;
        float target = (float)(slotOf(i) * PITCH);
        float *y = animY(queue_[i], target);
        if (*y != target) startAnim();
        RECT r = mkr(areaPrio.left + 1, baseY + (int)*y, w, CARDH);
        if (r.bottom < areaPrio.top || r.top > areaPrio.bottom) continue;
        paintRankCard(g, slotOf(i) + 1, it, r, FALSE);
        addHit(r, A_RANKCARD, keyOf(queue_[i]), &areaPrio);
    }
    if (dragging) {
        RECT ghost = mkr(areaPrio.left + 1, baseY + dragTo * PITCH, w, CARDH);
        strokeRound(g, ghost, S(14), col(C_A2, 120), 1.5f);
    }
    g.ResetClip();
    if (dragging) {
        Item *it = findItem(dragId);
        int top = max((int)areaPrio.top - S(20), min(mouseY - dragGrab, (int)areaPrio.bottom - CARDH + S(14)));
        if (it) paintRankCard(g, dragTo + 1, it, mkr(areaPrio.left + 1, top, w, CARDH), TRUE);
    }
    scrollThumb(g, areaPrio, scrollPrio, maxPrio);
    if (!nQueue) emptyState(g, areaPrio, L"Tout est fait", L"Les nouveaux prompts apparaîtront ici, en bas de la liste.");

    fillRound(g, cardPreview, S(16), col(C_PANEL));
    strokeRound(g, cardPreview, S(16), col(C_LINE));
    Item *sel = findItem(prioSel);
    if (!sel) { emptyState(g, cardPreview, L"Aperçu", L"Sélectionne une carte pour lire le prompt."); return; }
    int lx = cardPreview.left + S(22), iw = cardPreview.right - cardPreview.left - S(44);
    Proj *pr = findProj(sel->pid);
    dot(g, lx + S(5), cardPreview.top + S(30), S(5), col(projColor(sel->pid)));
    text(g, pr ? pr->name.c_str() : L"?", mkr(lx + S(18), cardPreview.top + S(19), iw - S(18), S(22)), fCaps, projColor(sel->pid));
    std::wstring t = displayTitle(*sel);
    text(g, t.c_str(), mkr(lx, cardPreview.top + S(47), iw, S(30)), fTitle, C_TEXT);
    SolidBrush ln(col(C_LINE)); g.FillRectangle(&ln, lx, cardPreview.top + S(90), iw, 1);
    g.FillRectangle(&ln, cardPreview.left + 1, cardPreview.bottom - S(120), cardPreview.right - cardPreview.left - 2, 1);

    int pos = queuePos(prioSel), y = cardPreview.bottom - S(108), bw = (iw - 3 * S(8)) / 4;
    const Icon ic[4] = { IC_TOP, IC_UP, IC_DOWN, IC_BOTTOM };
    const Act ac[4] = { A_TOP, A_UP, A_DOWN, A_BOTTOM };
    for (int k = 0; k < 4; k++)
        button(g, mkr(lx + k * (bw + S(8)), y, bw, S(38)), L"", ic[k], ST_SOFT, ac[k], k < 2 ? pos > 0 : pos < nQueue - 1);
    y += S(48);
    int sq = S(42), main = iw - 2 * (sq + S(8));
    button(g, mkr(lx, y, main, S(42)), L"Copier le prompt", IC_COPY, ST_PRIMARY, A_COPY);
    button(g, mkr(lx + main + S(8), y, sq, sq), L"", IC_CHECK, ST_SUCCESS, A_MARKDONE);
    button(g, mkr(lx + main + sq + S(16), y, sq, sq), L"", IC_PEN, ST_SOFT, A_OPEN);
}

static void paint(HDC out) {
    RECT rc; GetClientRect(hMain, &rc);
    int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;
    HDC mem = CreateCompatibleDC(out);
    HBITMAP bmp = CreateCompatibleBitmap(out, W, H);
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        SolidBrush bg(col(C_BG)); g.FillRectangle(&bg, 0, 0, W, H);
        nHits = 0;
        keys.clear();
        paintSidebar(g, H);
        if (page == 0) paintProjectPage(g, W, H); else if (page == 1) paintPriorityPage(g); else paintToolsPage(g, W, H);
        if (toast[0]) {
            int tw = textWidth(toast, fBold) + S(62);
            RECT r = mkr(S(240) + (W - S(240) - tw) / 2, S(4), tw, S(26));
            fillRound(g, r, S(13), col(0x1F3A2E));
            strokeRound(g, r, S(13), col(C_GREEN, 140));
            icon(g, IC_CHECK, r.left + S(20), (r.top + r.bottom) / 2, col(C_GREEN));
            text(g, toast, mkr(r.left + S(36), r.top, tw - S(40), S(26)), fBold, C_TEXT);
        }
    }
    BitBlt(out, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
}

/* ---------------- Sauvegarde et chargement de l'editeur ---------------- */
static void showToast(const WCHAR *s) {
    lstrcpynW(toast, s, 160); SetTimer(hMain, TIMER_TOAST, 2600, NULL); redraw();
}
static void doSave(void) {
    KillTimer(hMain, TIMER_SAVE);
    if (!saveData()) showToast(L"Échec de l'enregistrement, nouvel essai à la prochaine modification");
}
static void touchFile(void) { dirtyFile = true; SetTimer(hMain, TIMER_SAVE, 700, NULL); }
static void changed(void) { touchFile(); SetTimer(hMain, TIMER_SYNC, 4000, NULL); }
/* toujours plus recent que la version precedente, meme si l'horloge retarde */
template <class T> static void stamp(T &r) { r.up = max(nowMs(), r.up + 1); r.dirty = true; changed(); }

static std::wstring getText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, 0);
    GetWindowTextW(h, &s[0], n + 1); s.resize(wcslen(s.c_str())); return s;
}
static void loadEditor(void) {
    Item *i = findItem(curItem);
    loadingUI = TRUE;
    BOOL bad = curKind == K_BAD;
    SendMessageW(hTitle, WM_SETFONT, (WPARAM)(bad ? fBold : fTitle), TRUE);
    SendMessageW(hBody, WM_SETFONT, (WPARAM)(bad ? fText : fMono), TRUE);
    SetWindowTextW(hTitle, i ? i->title.c_str() : L"");
    SetWindowTextW(hBody, i ? i->body.c_str() : L"");
    SetWindowTextW(hDue, i ? formatDue(i->due).c_str() : L"");
    loadingUI = FALSE;
    loadedItem = curItem;
    layout(); redraw();
}
static std::string firstItem(void) {
    if (curKind == K_PHOTO || curKind == K_BAD) return "";
    std::vector<Item *> v = listItems(curProj, curKind);
    return v.empty() ? "" : v[0]->id;
}
static void selectKind(int k) {
    page = 0; curKind = k; curItem = firstItem(); scrollList = 0;
    loadEditor(); SetFocus(hMain);
}
static void selectProject(const std::string &id) { curProj = id; selectKind(curKind); }
static void loadPreview(void) {
    Item *i = findItem(prioSel);
    SetWindowTextW(hPreview, i ? i->body.c_str() : L"");
    layout(); redraw();
}
static void ensureVisible(int index) {
    int h = areaPrio.bottom - areaPrio.top, y = index * PITCH;
    if (y < scrollPrio) scrollPrio = y;
    if (y + PITCH > scrollPrio + h) scrollPrio = y + PITCH - h;
}
static void showPriorities(void) {
    page = 1; queue_ = buildQueue(); anims.clear();
    if (queuePos(prioSel) < 0) prioSel = queuePos(curItem) >= 0 ? curItem : nQueue ? queue_[0] : "";
    loadPreview(); SetFocus(hMain);
}
/* apres reception de donnees de l'autre appareil : on rafraichit sans deranger la saisie */
static void afterMerge(void) {
    touchFile();
    for (auto &t : thumbs) if (!findItem(t.id)) { delete t.bmp; t.bmp = NULL; }
    thumbs.erase(std::remove_if(thumbs.begin(), thumbs.end(), [](const Thumb &t) { return !t.bmp; }), thumbs.end());
    if (!findProj(curProj)) { std::vector<Proj *> v = listProjs(); curProj = v.empty() ? "" : v[0]->id; curItem = ""; }
    if (!findItem(curItem)) curItem = firstItem();
    Item *i = findItem(curItem);
    if (curItem != loadedItem) loadEditor();
    else if (i) {
        loadingUI = TRUE;
        DWORD a, b;
        if (getText(hTitle) != i->title) { SetWindowTextW(hTitle, i->title.c_str()); }
        if (getText(hBody) != i->body) { SendMessageW(hBody, EM_GETSEL, (WPARAM)&a, (LPARAM)&b); SetWindowTextW(hBody, i->body.c_str()); SendMessageW(hBody, EM_SETSEL, a, b); }
        if (GetFocus() != hDue) SetWindowTextW(hDue, formatDue(i->due).c_str());
        loadingUI = FALSE;
    }
    if (page == 0 && curKind == K_BAD && (GetFocus() == hTitle || GetFocus() == hBody)) scrollToActive();
    queue_ = buildQueue();
    if (page == 1) {
        if (queuePos(prioSel) < 0) prioSel = nQueue ? queue_[0] : "";
        Item *p = findItem(prioSel);
        if (getText(hPreview) != (p ? p->body : L"")) SetWindowTextW(hPreview, p ? p->body.c_str() : L"");
        if (dragging) { pressCard = FALSE; dragging = FALSE; if (GetCapture() == hMain) ReleaseCapture(); }
    }
    layout(); redraw();
}

/* Deplace la carte en position "from" vers la position finale "to" : seule elle change */
static void movePriority(int from, int to) {
    queue_ = buildQueue();
    if (from < 0 || from >= nQueue || to < 0 || to >= nQueue || from == to) return;
    std::vector<std::string> order = queue_;
    std::string id = order[from];
    order.erase(order.begin() + from); order.insert(order.begin() + to, id);
    Item *before = to > 0 ? findItem(order[to - 1]) : NULL, *after = to + 1 < (int)order.size() ? findItem(order[to + 1]) : NULL;
    Item *me = findItem(id);
    if (!me) return;
    if (before && after && after->pos - before->pos <= 0.001) {
        for (size_t k = 0; k < order.size(); k++) { Item *it = findItem(order[k]); if (it) { it->pos = (k + 1) * 1024.0; stamp(*it); } }
    } else {
        me->pos = before && after ? (before->pos + after->pos) / 2 : before ? before->pos + 1024 : after->pos - 1024;
        stamp(*me);
    }
    prioSel = id; queue_ = buildQueue(); redraw();
}

#include "dialog.inc"
#include "sync.inc"
static bool orient(Bitmap &src);
static bool toJpeg(Bitmap &src, int maxSide, int q_, std::string &out, int &w, int &h);
#include "extras.inc"
#include "tools.inc"
#include "photos.inc"
static BadLayout activeBad(void) {
    BadLayout b = { {0,0,0,0}, {0,0,0,0}, false };
    for (auto &c : badCards()) if (c.id == curItem) { b.title = c.title; b.body = c.body; b.found = true; }
    return b;
}
static void showTools(void) { page = 2; layout(); redraw(); SetFocus(hMain); }

/* ---------------- Actions ---------------- */
static void newProject(void) {
    std::wstring name;
    if (!askName(L"Nouveau projet", L"Créer", name)) return;
    Proj p; p.id = newId(); p.name = name;
    int used[8] = { 0 }; double last = 0;
    for (Proj *x : listProjs()) { used[x->color]++; last = max(last, x->pos); }
    for (int k = 1; k < 8; k++) if (used[k] < used[p.color]) p.color = k;
    p.pos = last + 1024; p.up = nowMs();
    projs.push_back(p); changed();
    scrollSide = 1 << 28;
    selectProject(p.id);
}
static void renameProject(void) {
    Proj *p = findProj(curProj);
    if (!p) return;
    std::string id = p->id; std::wstring name = p->name;
    if (!askName(L"Renommer le projet", L"Renommer", name)) return;
    p = findProj(id);   /* la synchronisation a pu modifier la liste pendant la boite de dialogue */
    if (p) { p->name = name; stamp(*p); redraw(); }
}
static void removeItem(Item &i) {
    i.deleted = true; stamp(i);
    if (hasBlob(i.kind)) DeleteFileW(blobPath(i).c_str());
    if (i.kind == K_PROMPT) {
        std::string owner = i.id;
        for (auto &f : items) if (!f.deleted && f.kind == K_FILE && f.parent == owner) { f.deleted = true; stamp(f); DeleteFileW(attachPath(f).c_str()); }
    }
}
static void deleteProject(void) {
    Proj *p = findProj(curProj);
    if (!p) return;
    std::string id = p->id;
    std::wstring msg = L"« " + p->name + L" » et tout son contenu (prompts, photos, rappels…) seront supprimés, aussi sur l'iPhone.";
    if (!confirm(L"Supprimer le projet ?", msg.c_str())) return;
    for (auto &i : items) if (i.pid == id && !i.deleted) removeItem(i);
    p = findProj(id);
    if (p) { p->deleted = true; stamp(*p); }
    std::vector<Proj *> v = listProjs();
    selectProject(v.empty() ? "" : v[0]->id);
}
static void newItem(void) {
    if (!findProj(curProj)) { newProject(); if (!findProj(curProj)) return; }
    page = 0;
    if (curKind == K_PHOTO) { layout(); pickPhotos(); return; }
    Item i; i.id = newId(); i.pid = curProj; i.kind = curKind; i.up = nowMs();
    double last = 0; int todo = 0;
    for (auto &x : items) if (!x.deleted && x.kind == curKind) last = max(last, x.pos);
    for (Item *x : listItems(curProj, curKind)) if (!x->done) todo++;
    i.pos = last + 1024;
    items.push_back(i); changed();
    curItem = i.id;
    if (curKind == K_BAD) { loadEditor(); scrollToActive(); layout(); redraw(); SetFocus(hTitle); return; }
    scrollList = curKind == K_REMINDER ? max(0, (todo - 1) * S(94)) : max(0, todo * S(94) - (int)(areaList.bottom - areaList.top));
    loadEditor(); SetFocus(hTitle);
}
static void deleteItem(void) {
    Item *i = findItem(curItem);
    if (!i) return;
    std::string id = i->id;
    if ((!i->title.empty() || !i->body.empty() || !attachments(id).empty()) && !confirm(L"Supprimer cet élément ?", L"Il sera aussi supprimé sur l'iPhone.")) return;
    i = findItem(id);
    if (i) removeItem(*i);
    curItem = firstItem(); loadEditor(); SetFocus(hMain);
}
static void copyPrompt(const std::string &id) {
    Item *i = findItem(id);
    if (!i) return;
    if (i->body.empty()) { showToast(L"Le texte est vide"); return; }
    size_t bytes = (i->body.size() + 1) * sizeof(WCHAR);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!g) return;
    memcpy(GlobalLock(g), i->body.c_str(), bytes); GlobalUnlock(g);
    if (OpenClipboard(hMain)) {
        EmptyClipboard();
        if (SetClipboardData(CF_UNICODETEXT, g)) { g = NULL; showToast(L"Texte copié"); }
        CloseClipboard();
    }
    if (g) { GlobalFree(g); showToast(L"Presse-papiers occupé, réessaie"); }
}
static void openFromPriority(void) {
    Item *i = findItem(prioSel);
    if (!i) return;
    page = 0; curKind = K_PROMPT; curItem = i->id; curProj = i->pid; scrollList = 0;
    loadEditor(); SetFocus(hBody);
}
static void quickDue(int k) {
    Item *i = findItem(curItem);
    if (!i || i->kind != K_REMINDER) return;
    long long now = nowMs(), due = 0;
    SYSTEMTIME t; GetLocalTime(&t); t.wSecond = 0; t.wMilliseconds = 0; t.wMinute = 0;
    if (k == 0) due = (now / 60000 + 60) * 60000;
    if (k == 1) { t.wHour = 20; due = localToMs(t); if (due <= now) due += 86400000; }
    if (k == 2) { t.wHour = 9; long long m = localToMs(t) + 86400000; due = m; }
    if (k == 3) due = (now / 60000) * 60000 + 7LL * 86400000;
    i->due = due; i->notified = 0; stamp(*i);
    loadingUI = TRUE; SetWindowTextW(hDue, formatDue(due).c_str()); loadingUI = FALSE;
    redraw();
}
static void commitDue(void) {
    Item *i = findItem(loadedItem);
    if (!i || i->kind != K_REMINDER) return;
    std::wstring s = getText(hDue);
    if (s == formatDue(i->due)) return;
    long long due = s.empty() ? 0 : parseDue(s.c_str());
    if (!s.empty() && !due) { showToast(L"Date non reconnue, exemple : 25/12 18:30"); }
    else { i->due = due; i->notified = 0; stamp(*i); }
    i = findItem(loadedItem);
    if (i) { loadingUI = TRUE; SetWindowTextW(hDue, formatDue(i->due).c_str()); loadingUI = FALSE; }
    redraw();
}
static void account(void) {
    if (!sessRefresh.empty()) { startSync(); return; }
    Dlg d = {}; d.head = L"Connexion"; d.msg = L""; d.okLabel = L"Se connecter"; d.fields = 2;
    lstrcpynW(d.values[0], wide(sessEmail).c_str(), 256);
    if (!runDialog(&d)) return;
    std::wstring mail = d.values[0];
    while (!mail.empty() && mail.back() == L' ') mail.pop_back();
    startSync(utf8(mail), utf8(d.values[1]));
    SecureZeroMemory(d.values[1], sizeof d.values[1]);
}
static void run(Act a, const std::string &id, int n) {
    switch (a) {
    case A_PRIOPAGE: showPriorities(); break;
    case A_PROJECT:
        if (page == 2) { curProj = id; curItem = ""; redraw(); }
        else selectProject(id);
        break;
    case A_KIND: selectKind(n); break;
    case A_ADDPROJ: newProject(); break;
    case A_RENPROJ: if (page == 0) renameProject(); break;
    case A_DELPROJ: deleteProject(); break;
    case A_PROMPT:
        curItem = id; loadEditor();
        if (curKind == K_BAD) { scrollToActive(); layout(); redraw(); SetFocus(hBody); } else SetFocus(hMain);
        break;
    case A_BADCHECK: { Item *i = findItem(id); if (i) { i->done = !i->done; stamp(*i); layout(); redraw(); } break; }
    case A_BADDEL: {
        Item *i = findItem(id); if (!i) break;
        if ((!i->title.empty() || !i->body.empty()) && !confirm(L"Supprimer ce point ?", L"Il sera aussi supprimé sur l'iPhone.")) break;
        i = findItem(id); if (i) removeItem(*i);
        if (curItem == id) curItem = "";
        loadEditor(); break;
    }
    case A_ATTACH: { std::string owner = curItem; std::vector<std::wstring> v = chooseFiles(L"Tous les fichiers\0*.*\0"); if (!v.empty()) attachMany(v, owner); break; }
    case A_PATHS: copyPaths(curItem); break;
    case A_FILEOPEN: openAttachment(id); break;
    case A_FILEDEL: {
        if (!confirm(L"Retirer ce fichier ?", L"Il sera aussi retiré sur l'iPhone. Ton fichier d'origine ne change pas.", L"Retirer")) break;
        Item *i = findItem(id); if (i) removeItem(*i); layout(); redraw(); break;
    }
    case A_TOOLS: showTools(); break;
    case A_PDFADD: {
        for (auto &f : chooseFiles(L"Images\0*.jpg;*.jpeg;*.png;*.bmp;*.gif\0")) if (pdfImages.size() < 100) pdfImages.push_back(f);
        redraw(); break;
    }
    case A_PDFCLEAR: pdfImages.clear(); pdfStatus.clear(); lastPdf.clear(); redraw(); break;
    case A_PDFLEVEL: pdfLevel = n; redraw(); break;
    case A_PDFMAKE: {
        std::wstring target = chooseSave(L"document.pdf");
        if (target.empty()) break;
        HCURSOR old = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
        lastPdf.clear(); createPdf(target); SetCursor(old); redraw(); break;
    }
    case A_PDFSHRINK: {
        std::vector<std::wstring> v = chooseFiles(L"Document PDF\0*.pdf\0");
        if (v.empty()) break;
        std::wstring target = chooseSave(L"document-compresse.pdf");
        if (target.empty()) break;
        HCURSOR old = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
        lastPdf.clear(); compressPdf(v[0], target); SetCursor(old); redraw(); break;
    }
    case A_PDFSHOW: if (!lastPdf.empty()) showInFolder(lastPdf); break;
    case A_KEY: askKey(); break;
    case A_OCR: transcribe(); break;
    case A_OCRCOPY: setClipboard(getText(hResult), L"Texte copié"); break;
    case A_OCRNOTE: keepText(K_NOTE); break;
    case A_OCRPROMPT: keepText(K_PROMPT); break;
    case A_ADDPR: newItem(); break;
    case A_DELPR: deleteItem(); break;
    case A_COPY: copyPrompt(page == 0 ? curItem : prioSel); break;
    case A_DUE: quickDue(n); break;
    case A_ACCOUNT: account(); break;
    case A_SIGNOUT:
        if (confirm(L"Se déconnecter ?", L"Tes notes restent sur ce PC. La synchronisation s'arrête.", L"Se déconnecter")) { sessRefresh.clear(); saveSession(); syncStatus.clear(); redraw(); }
        break;
    case A_PHOTO: { std::wstring path = photoPath(id); if (fileExists(path)) ShellExecuteW(hMain, L"open", path.c_str(), NULL, NULL, SW_SHOWNORMAL); break; }
    case A_PHOTODEL: {
        if (!confirm(L"Supprimer la photo ?", L"Elle sera aussi supprimée sur l'iPhone.")) break;
        Item *i = findItem(id); if (i) removeItem(*i); redraw(); break;
    }
    case A_PHOTOCAP: {
        Item *i = findItem(id); if (!i) break;
        std::wstring cap = i->title;
        if (askName(L"Légende de la photo", L"Enregistrer", cap)) { i = findItem(id); if (i) { i->title = cap; stamp(*i); } }
        redraw(); break;
    }
    case A_DONE: {
        Item *i = findItem(curItem);
        if (i) { i->done = !i->done; stamp(*i); redraw(); }
        break;
    }
    case A_TOP: case A_UP: case A_DOWN: case A_BOTTOM: {
        if (page != 1) break;
        queue_ = buildQueue();
        int s = queuePos(prioSel);
        if (s < 0) break;
        int to = a == A_TOP ? 0 : a == A_UP ? s - 1 : a == A_DOWN ? s + 1 : nQueue - 1;
        if (to >= 0 && to < nQueue) { movePriority(s, to); ensureVisible(to); }
        break;
    }
    case A_MARKDONE: {
        queue_ = buildQueue();
        int s = queuePos(prioSel); Item *i = findItem(prioSel);
        if (!i) break;
        i->done = true; stamp(*i); queue_ = buildQueue();
        prioSel = nQueue ? queue_[min(max(s, 0), nQueue - 1)] : "";
        loadPreview(); showToast(L"Terminé, retiré des priorités");
        break;
    }
    case A_OPEN: openFromPriority(); break;
    default: break;
    }
}

/* ---------------- Champs de saisie ---------------- */
static std::string downId;
static LRESULT CALLBACK editProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    (void)id; (void)ref;
    LONG style = GetWindowLongW(h, GWL_STYLE);
    BOOL multi = (style & ES_MULTILINE) != 0;
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { SetFocus(hMain); return 0; }
    if (h == hDue && m == WM_KEYDOWN && w == VK_RETURN) { commitDue(); SetFocus(hMain); return 0; }
    if (h == hDue && m == WM_CHAR && (w == L'\r' || w == L'\t')) return 0;
    if (h == hDue && m == WM_KILLFOCUS) { LRESULT x = DefSubclassProc(h, m, w, l); if (!loadingUI) commitDue(); return x; }
    if (m == WM_KEYDOWN && w == 'A' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0) { Edit_SetSel(h, 0, -1); return 0; }
    if (m == WM_CHAR && w == 1) return 0;
    if (h == hTitle && curKind == K_BAD && m == WM_KEYDOWN && w == VK_RETURN) { PostMessageW(hMain, WM_COMMAND, 1000 + A_ADDPR, 0); return 0; }
    if (h == hTitle && m == WM_KEYDOWN && (w == VK_RETURN || w == VK_TAB)) { SetFocus(hBody); return 0; }
    if (h == hTitle && m == WM_CHAR && (w == L'\r' || w == L'\t')) return 0;
    if (h == hBody && m == WM_KEYDOWN && w == VK_TAB && GetKeyState(VK_SHIFT) < 0) { SetFocus(hTitle); return 0; }
    if (h == hBody && m == WM_CHAR && w == L'\t' && GetKeyState(VK_SHIFT) < 0) return 0;
    if (m == WM_PASTE && multi && !(style & ES_READONLY) && OpenClipboard(h)) {
        HANDLE d = GetClipboardData(CF_UNICODETEXT);
        const WCHAR *src = d ? (const WCHAR *)GlobalLock(d) : NULL;
        WCHAR *out = NULL;
        if (src) {
            out = (WCHAR *)malloc((wcslen(src) * 2 + 1) * sizeof(WCHAR));
            if (!out) { GlobalUnlock(d); CloseClipboard(); return 0; }
            WCHAR *o = out;
            for (const WCHAR *s = src; *s; s++) {
                if (*s == L'\r') { *o++ = L'\r'; *o++ = L'\n'; if (s[1] == L'\n') s++; }
                else if (*s == L'\n') { *o++ = L'\r'; *o++ = L'\n'; }
                else *o++ = *s;
            }
            *o = 0; GlobalUnlock(d);
        }
        CloseClipboard();
        if (out) { SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)out); free(out); }
        return 0;
    }
    LRESULT res = DefSubclassProc(h, m, w, l);
    /* texte d'invite dans les champs vides */
    if (m == WM_PAINT && (h == hBody || h == hTitle) && GetWindowTextLengthW(h) == 0) {
        HDC dc = GetDC(h);
        RECT r; SendMessageW(h, EM_GETRECT, 0, (LPARAM)&r);
        HideCaret(h);
        SelectObject(dc, curKind == K_BAD ? (h == hBody ? fText : fBold) : h == hBody ? fMono : fTitle);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGBX(C_MUTED));
        r.left += 2;
        DrawTextW(dc, curKind == K_BAD ? (h == hBody ? L"Détails…" : L"Point à corriger  (Entrée : point suivant, Tab : détails)") : h == hBody ? L"Écris ici…" : L"Titre", -1, &r, DT_NOPREFIX | DT_WORDBREAK);
        ShowCaret(h);
        ReleaseDC(h, dc);
    }
    return res;
}
static HWND mkEdit(DWORD style, int id) {
    HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | style, 0, 0, 10, 10, hMain, (HMENU)(INT_PTR)id, hInst, NULL);
    SetWindowSubclass(h, editProc, 1, 0);
    SetWindowTheme(h, L"DarkMode_Explorer", NULL);
    return h;
}
static void applyFonts(void) {
    HFONT *all[] = { &fText, &fSmall, &fBold, &fCaps, &fHead, &fTitle, &fMono, &fRank, &fLogo };
    HFONT old[9];
    for (int i = 0; i < 9; i++) old[i] = *all[i];
    fText = makeFont(15, FW_NORMAL, L"Segoe UI");
    fSmall = makeFont(13, FW_NORMAL, L"Segoe UI");
    fBold = makeFont(14, FW_SEMIBOLD, L"Segoe UI");
    fCaps = makeFont(12, FW_BOLD, L"Segoe UI");
    fHead = makeFont(28, FW_BOLD, L"Segoe UI");
    fTitle = makeFont(22, FW_SEMIBOLD, L"Segoe UI");
    fMono = makeFont(15, FW_NORMAL, L"Consolas");
    fRank = makeFont(16, FW_BOLD, L"Segoe UI");
    fLogo = makeFont(19, FW_BOLD, L"Segoe UI");
    SendMessageW(hTitle, WM_SETFONT, (WPARAM)fTitle, TRUE);
    SendMessageW(hBody, WM_SETFONT, (WPARAM)fMono, TRUE);
    SendMessageW(hPreview, WM_SETFONT, (WPARAM)fMono, TRUE);
    SendMessageW(hDue, WM_SETFONT, (WPARAM)fText, TRUE);
    SendMessageW(hResult, WM_SETFONT, (WPARAM)fText, TRUE);
    if (curKind == K_BAD) { SendMessageW(hTitle, WM_SETFONT, (WPARAM)fBold, TRUE); SendMessageW(hBody, WM_SETFONT, (WPARAM)fText, TRUE); }
    for (int i = 0; i < 9; i++) if (old[i]) DeleteObject(old[i]);
}
static void darkTitle(HWND h) {
    BOOL on = TRUE; DwmSetWindowAttribute(h, 20, &on, sizeof on);
    COLORREF c = RGBX(C_SIDE); DwmSetWindowAttribute(h, 35, &c, sizeof c);   /* Windows 11 */
}

/* ---------------- Fenetre principale ---------------- */
static void updateDrag(void) {
    int y = mouseY - dragGrab + CARDH / 2 - areaPrio.top + scrollPrio;
    dragTo = max(0, min(y / PITCH, nQueue - 1));
}
static void endDrag(BOOL drop) {
    BOOL was = dragging;
    pressCard = FALSE; dragging = FALSE;
    if (was && drop) {
        /* la carte part de l'endroit ou on la lache puis glisse jusqu'a sa case */
        float *y = animY(dragId, 0);
        *y = (float)(mouseY - dragGrab - areaPrio.top + scrollPrio);
        movePriority(dragFrom, dragTo);
        startAnim(); loadPreview();
    }
    if (was) redraw();
}

static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_RUNUI: ((void (*)(void *))w)((void *)l); return 0;
    case WM_DROPFILES: dropPhotos((HDROP)w); return 0;
    case WM_CREATE:
        hMain = h; dpi = GetDpiForWindow(h); darkTitle(h);
        brPanel = CreateSolidBrush(RGBX(C_PANEL));
        hTitle = mkEdit(ES_AUTOHSCROLL, 1);
        hBody = mkEdit(ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL, 2);
        hPreview = mkEdit(ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, 3);
        hDue = mkEdit(ES_AUTOHSCROLL, 4);
        hResult = mkEdit(ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL, 5);
        SendMessageW(hResult, EM_SETLIMITTEXT, 400000, 0);
        SendMessageW(hTitle, EM_SETLIMITTEXT, 200, 0);
        SendMessageW(hBody, EM_SETLIMITTEXT, 400000, 0);
        SendMessageW(hPreview, EM_SETLIMITTEXT, 1000000, 0);
        SendMessageW(hDue, EM_SETLIMITTEXT, 20, 0);
        applyFonts();
        DragAcceptFiles(h, TRUE);
        SetTimer(h, TIMER_MINUTE, 20000, NULL);
        return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED) { layout(); redraw(); }
        else { doSave(); SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)l;
        mm->ptMinTrackSize.x = S(1060); mm->ptMinTrackSize.y = S(560); return 0;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l; dpi = HIWORD(w); applyFonts(); anims.clear();
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout(); redraw(); return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)w, RGBX(C_TEXT)); SetBkColor((HDC)w, RGBX(C_PANEL));
        return (LRESULT)brPanel;
    case WM_TIMER:
        if (w == TIMER_SAVE) doSave();
        if (w == TIMER_SYNC) { KillTimer(h, TIMER_SYNC); if (syncBusy) SetTimer(h, TIMER_SYNC, 4000, NULL); else startSync(); }
        if (w == TIMER_MINUTE) {
            checkReminders();
            static int ticks = 0; if (++ticks >= 3) { ticks = 0; if (!IsIconic(h)) startSync(); }
        }
        if (w == TIMER_TOAST) { KillTimer(h, TIMER_TOAST); toast[0] = 0; redraw(); }
        if (w == TIMER_ANIM) {
            BOOL moving = FALSE;
            if (dragging) {   /* defilement automatique pres des bords */
                int step = 0;
                if (mouseY < areaPrio.top + S(40)) step = -S(12);
                if (mouseY > areaPrio.bottom - S(40)) step = S(12);
                int before = scrollPrio;
                scrollPrio = max(0, min(scrollPrio + step, maxPrio));
                if (before != scrollPrio) { updateDrag(); moving = TRUE; }
            }
            for (int i = 0; i < (int)anims.size(); i++) {
                int q = queuePos(anims[i].id);
                if (q < 0 || (dragging && anims[i].id == dragId)) continue;
                float target = (float)(slotOf(q) * PITCH), d = target - anims[i].y;
                if (d > 1 || d < -1) { anims[i].y += d * 0.28f; moving = TRUE; }
                else anims[i].y = target;
            }
            if (!moving) { animating = FALSE; KillTimer(h, TIMER_ANIM); }
            redraw();   /* le minuteur ne tourne que pendant une animation */
        }
        return 0;
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l); mouseY = GET_Y_LPARAM(l);
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 }; TrackMouseEvent(&tme);
        if (pressCard && !dragging && abs(mouseY - pressY) > S(5)) { dragging = TRUE; dragTo = dragFrom; startAnim(); }
        if (dragging) { updateDrag(); startAnim(); redraw(); return 0; }
        Hit hit = hitAt(x, mouseY);
        if (hit.act != hotAct || hit.arg != hotArg) { hotAct = hit.act; hotArg = hit.arg; redraw(); }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (hotAct != A_NONE) { hotAct = A_NONE; hotArg = 0; redraw(); }
        return 0;
    case WM_SETCURSOR:
        if ((HWND)w == h && LOWORD(l) == HTCLIENT) {
            POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
            Hit hit = hitAt(p.x, p.y);
            SetCursor(LoadCursorW(NULL, (LPCWSTR)(dragging ? IDC_SIZENS : hit.act != A_NONE ? IDC_HAND : IDC_ARROW)));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        Hit hit = hitAt(x, y);
        SetFocus(h);
        std::string hid = hit.arg < keys.size() ? keys[hit.arg] : "";
        if (m == WM_LBUTTONDBLCLK && hit.act == A_RANKCARD) { prioSel = hid; openFromPriority(); return 0; }
        if (m == WM_LBUTTONDBLCLK && hit.act == A_PROJECT) { renameProject(); return 0; }
        downAct = hit.act; downArg = hit.arg;
        downId = hid;
        if (hit.act == A_RANKCARD) {
            queue_ = buildQueue();
            prioSel = hid; dragId = hid; dragFrom = queuePos(hid);
            pressCard = TRUE; pressY = mouseY = y;
            dragGrab = y - (areaPrio.top + S(2) - scrollPrio + dragFrom * PITCH);
            loadPreview();
        }
        if (hit.act != A_NONE) SetCapture(h);
        return 0;
    }
    case WM_LBUTTONUP: {
        Hit hit = hitAt(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        Act a = downAct; DWORD arg = downArg;
        std::string id = downId;
        std::string upId = hit.arg < keys.size() ? keys[hit.arg] : "";
        downAct = A_NONE;
        BOOL wasDrag = dragging;
        mouseY = GET_Y_LPARAM(l);
        endDrag(TRUE);
        if (GetCapture() == h) ReleaseCapture();
        bool byId = a == A_BADCHECK || a == A_BADDEL || a == A_FILEOPEN || a == A_FILEDEL || a == A_PROJECT || a == A_PROMPT || a == A_PHOTO || a == A_PHOTODEL || a == A_PHOTOCAP;
        if (!wasDrag && a != A_NONE && a != A_RANKCARD && hit.act == a && (byId ? upId == id : hit.arg == arg)) run(a, id, (int)arg);
        return 0;
    }
    case WM_CAPTURECHANGED: endDrag(FALSE); return 0;
    case WM_MOUSEWHEEL: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(h, &p);
        int delta = -GET_WHEEL_DELTA_WPARAM(w) * S(70) / WHEEL_DELTA;
        if (PtInRect(&areaSide, p)) scrollSide = max(0, min(scrollSide + delta, maxSide));
        else if (page == 0 && PtInRect(&areaList, p)) scrollList = max(0, min(scrollList + delta, maxList));
        else if (page == 1 && PtInRect(&areaPrio, p)) { scrollPrio = max(0, min(scrollPrio + delta, maxPrio)); if (dragging) updateDrag(); }
        if (page == 0 && curKind == K_BAD) layout();
        redraw(); return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE && dragging) { endDrag(FALSE); ReleaseCapture(); }
        if (page == 1 && (w == VK_UP || w == VK_DOWN) && !dragging) {
            queue_ = buildQueue();
            int s = queuePos(prioSel) + (w == VK_UP ? -1 : 1);
            if (s >= 0 && s < nQueue) { prioSel = queue_[s]; ensureVisible(s); loadPreview(); }
        }
        if (page == 1 && w == VK_RETURN) openFromPriority();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (l && (id == 1 || id == 2) && code == EN_CHANGE && !loadingUI) {
            Item *i = findItem(loadedItem);
            if (!i) return 0;
            std::wstring v = getText((HWND)l);
            std::wstring &dst = id == 1 ? i->title : i->body;
            if (dst != v) { dst = v; stamp(*i); }
            if (curKind == K_BAD) { scrollToActive(); layout(); } else if (id == 2) updateScrollbar(hBody);
            redraw();
        }
        if (!l && id >= 1000 && !dragging && !dlg) run((Act)(id - 1000), "", 0);   /* raccourcis clavier */
        if (!l && id == 999 && !dragging && !dlg) selectProject(curProj);
        return 0;
    }
    case WM_ACTIVATEAPP:
        if (!w && dirtyFile) doSave();
        if (w) { SetTimer(h, TIMER_SYNC, 500, NULL); }
        return 0;
    case WM_QUERYENDSESSION: doSave(); return TRUE;
    case WM_ENDSESSION: if (w) saveData(); return 0;
    case WM_CLOSE:
        if (!saveData() && !confirm(L"Enregistrement impossible", L"Quitter quand même et perdre les dernières modifications ?", L"Quitter")) return 0;
        DestroyWindow(h); return 0;
    case WM_DESTROY: removeTray(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, PWSTR cmd, int show) {
    (void)hp; (void)cmd;
    hInst = hi;
    /* une seule instance, pour que deux fenetres ne s'ecrasent pas leurs notes */
    CreateMutexW(NULL, TRUE, L"Local\\PromptBlocInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND o = FindWindowW(CLASSNAME, NULL);
        if (o) { if (IsIconic(o)) ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); }
        return 0;
    }
    if (!initStorage()) {
        MessageBoxW(NULL, L"Impossible d'accéder au fichier de notes dans %APPDATA%\\PromptBloc.", APPTITLE, MB_ICONERROR);
        return 1;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    loadSession();
    loadKey();
    GdiplusStartupInput gsi; ULONG_PTR token;
    GdiplusStartup(&token, &gsi, NULL);
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&ic);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof wc; wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc; wc.hInstance = hi; wc.lpszClassName = CLASSNAME;
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(IDI_APP));
    RegisterClassExW(&wc);
    wc.style = CS_DROPSHADOW; wc.lpfnWndProc = dlgWndProc; wc.lpszClassName = DLGCLASS;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassExW(&wc);

    UINT d = GetDpiForSystem();
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int ww = MulDiv(1200, d, 96), wh = MulDiv(760, d, 96);
    if (ww > wa.right - wa.left) ww = wa.right - wa.left;
    if (wh > wa.bottom - wa.top) wh = wa.bottom - wa.top;
    CreateWindowExW(0, CLASSNAME, APPTITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                    wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2,
                    ww, wh, NULL, NULL, hi, NULL);
    { std::vector<Proj *> v = listProjs(); selectProject(v.empty() ? "" : v[0]->id); }
    ShowWindow(hMain, show);
    updateScrollbar(hBody);
    if (dirtyFile) doSave();
    checkReminders();
    startSync();

    ACCEL acc[] = {
        { FVIRTKEY | FCONTROL, 'N', 1000 + A_ADDPR },
        { FVIRTKEY | FCONTROL | FSHIFT, 'C', 1000 + A_COPY },
        { FVIRTKEY | FCONTROL, '1', 999 },
        { FVIRTKEY | FCONTROL, '2', 1000 + A_PRIOPAGE },
        { FVIRTKEY | FALT, VK_UP, 1000 + A_UP },
        { FVIRTKEY | FALT, VK_DOWN, 1000 + A_DOWN },
        { FVIRTKEY, VK_F2, 1000 + A_RENPROJ },
    };
    HACCEL ha = CreateAcceleratorTableW(acc, sizeof acc / sizeof *acc);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (TranslateAcceleratorW(hMain, ha, &msg)) continue;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    GdiplusShutdown(token);
    return 0;
}
