/* ---------------- Boites de dialogue au style de l'application ---------------- */
struct Dlg {
    const WCHAR *head, *msg, *okLabel;
    int fields;                 /* 0 = confirmation, 1 = un champ, 2 = connexion */
    bool secret;                /* champ unique masque */
    WCHAR values[2][256];
    HWND edit[2];
    int result, hot; bool finished;
};
static Dlg *dlg;
static RECT dlgOk(const RECT &c) { return mkr(c.right - S(170), c.bottom - S(62), S(146), S(40)); }
static RECT dlgCancel(const RECT &c) { return mkr(c.right - S(294), c.bottom - S(62), S(114), S(40)); }
static RECT dlgField(const RECT &c, int k) { return mkr(S(24), S(70) + k * S(76) + (dlg && dlg->fields == 2 ? S(20) : 0), c.right - S(48), S(42)); }

static void dlgFinish(HWND h, int result) {
    if (dlg->finished) return;
    if (result) for (int k = 0; k < dlg->fields; k++) {
        GetWindowTextW(dlg->edit[k], dlg->values[k], 256);
        if (!dlg->values[k][wcsspn(dlg->values[k], L" ")]) { MessageBeep(MB_ICONWARNING); SetFocus(dlg->edit[k]); return; }
    }
    dlg->result = result; dlg->finished = true;
    EnableWindow(hMain, TRUE);
    DestroyWindow(h);
}
static LRESULT CALLBACK dlgEditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    (void)id; (void)ref;
    if (m == WM_KEYDOWN && w == VK_RETURN) { dlgFinish(GetParent(h), 1); return 0; }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { dlgFinish(GetParent(h), 0); return 0; }
    if (m == WM_KEYDOWN && w == VK_TAB && dlg->fields == 2) { SetFocus(dlg->edit[h == dlg->edit[0] ? 1 : 0]); return 0; }
    if (m == WM_CHAR && (w == L'\r' || w == 27 || w == L'\t')) return 0;
    if (m == WM_CHAR && w == 1) { Edit_SetSel(h, 0, -1); return 0; }
    return DefSubclassProc(h, m, w, l);
}
static LRESULT CALLBACK dlgWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!dlg) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC out = BeginPaint(h, &ps);
        RECT c; GetClientRect(h, &c);
        HDC mem = CreateCompatibleDC(out); HBITMAP bmp = CreateCompatibleBitmap(out, c.right, c.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias);
            SolidBrush bg(col(C_PANEL)); g.FillRectangle(&bg, 0, 0, c.right, c.bottom);
            Pen edge(col(0x45495E)); g.DrawRectangle(&edge, 0, 0, c.right - 1, c.bottom - 1);
            gradRound(g, mkr(S(24), 0, S(56), S(4)), S(2), C_A1, C_A2);
            text(g, dlg->head, mkr(S(24), S(20), c.right - S(48), S(32)), fTitle, C_TEXT);
            for (int k = 0; k < dlg->fields; k++) {
                RECT f = dlgField(c, k);
                if (dlg->fields == 2) text(g, k ? L"Mot de passe" : L"E-mail", mkr(f.left, f.top - S(22), S(200), S(20)), fSmall, C_SOFT);
                fillRound(g, f, S(10), col(C_SIDE)); strokeRound(g, f, S(10), col(C_A2, 170), 1.5f);
            }
            if (!dlg->fields) { RECT r = { S(24), S(62), c.right - S(24), c.bottom - S(74) }; text(g, dlg->msg, r, fText, C_SOFT, DT_WORDBREAK); }
            paintButton(g, dlgCancel(c), L"Annuler", IC_NONE, ST_GHOST, dlg->hot == 2, TRUE);
            paintButton(g, dlgOk(c), dlg->okLabel, IC_NONE, dlg->fields ? ST_PRIMARY : ST_DANGER, dlg->hot == 1, TRUE);
        }
        BitBlt(out, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps); return 0;
    }
    case WM_CTLCOLOREDIT: {
        static HBRUSH br;
        if (!br) br = CreateSolidBrush(RGBX(C_SIDE));
        SetTextColor((HDC)w, RGBX(C_TEXT)); SetBkColor((HDC)w, RGBX(C_SIDE));
        return (LRESULT)br;
    }
    case WM_MOUSEMOVE: case WM_LBUTTONUP: {
        RECT c; GetClientRect(h, &c);
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        RECT a = dlgOk(c), b = dlgCancel(c);
        int hot = PtInRect(&a, p) ? 1 : PtInRect(&b, p) ? 2 : 0;
        if (hot != dlg->hot) { dlg->hot = hot; InvalidateRect(h, NULL, FALSE); }
        if (m == WM_LBUTTONUP && hot) dlgFinish(h, hot == 1);
        return 0;
    }
    case WM_KEYDOWN:   /* confirmation : Entree et Echap annulent, par prudence */
        if (w == VK_ESCAPE || w == VK_RETURN) dlgFinish(h, 0);
        return 0;
    case WM_CLOSE: dlgFinish(h, 0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static int runDialog(Dlg *d) {
    if (dlg) return 0;
    dlg = d;
    RECT o; GetWindowRect(hMain, &o);
    int w = S(440), ht = d->fields == 2 ? S(298) : d->fields == 1 ? S(196) : S(204);
    HWND h = CreateWindowExW(0, DLGCLASS, d->head, WS_POPUP | WS_CLIPCHILDREN, (o.left + o.right - w) / 2,
                             (o.top + o.bottom - ht) / 2, w, ht, hMain, NULL, hInst, NULL);
    if (!h) { dlg = NULL; return 0; }
    int corner = 2; DwmSetWindowAttribute(h, 33, &corner, sizeof corner);
    RECT c; GetClientRect(h, &c);
    for (int k = 0; k < d->fields; k++) {
        RECT f = dlgField(c, k);
        d->edit[k] = CreateWindowExW(0, L"EDIT", d->values[k], WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | (k == 1 || d->secret ? ES_PASSWORD : 0),
                                     f.left + S(14), f.top + S(10), f.right - f.left - S(28), S(23), h, NULL, hInst, NULL);
        SendMessageW(d->edit[k], WM_SETFONT, (WPARAM)fText, TRUE);
        SendMessageW(d->edit[k], EM_SETLIMITTEXT, 200, 0);
        SetWindowSubclass(d->edit[k], dlgEditProc, 1, 0);
    }
    if (d->fields == 1) Edit_SetSel(d->edit[0], 0, -1);
    EnableWindow(hMain, FALSE);
    ShowWindow(h, SW_SHOW); SetForegroundWindow(h);
    SetFocus(d->fields ? d->edit[d->fields == 2 && d->values[0][0] ? 1 : 0] : h);
    MSG msg;
    while (!d->finished) {
        BOOL r = GetMessageW(&msg, NULL, 0, 0);
        if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); EnableWindow(hMain, TRUE); break; }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    dlg = NULL;
    SetForegroundWindow(hMain); SetFocus(hMain);
    return d->result;
}
static bool askName(const WCHAR *head, const WCHAR *okLabel, std::wstring &name) {
    Dlg d = {}; d.head = head; d.msg = L""; d.okLabel = okLabel; d.fields = 1; lstrcpynW(d.values[0], name.c_str(), 256);
    if (!runDialog(&d)) return false;
    const WCHAR *s = d.values[0]; while (*s == L' ') s++;
    name = std::wstring(s).substr(0, 100); return true;
}
static bool confirm(const WCHAR *head, const WCHAR *msg, const WCHAR *okLabel = L"Supprimer") {
    Dlg d = {}; d.head = head; d.msg = msg; d.okLabel = okLabel; d.fields = 0;
    return runDialog(&d) == 1;
}
