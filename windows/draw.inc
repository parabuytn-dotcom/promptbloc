/* ---------------- Dessin ---------------- */
using namespace Gdiplus;
static Color col(unsigned h, int a = 255) { return Color((BYTE)a, (BYTE)(h >> 16), (BYTE)(h >> 8), (BYTE)h); }
static Rect toR(const RECT &r) { return Rect(r.left, r.top, r.right - r.left, r.bottom - r.top); }
static RECT mkr(int x, int y, int w, int h) { RECT r = { x, y, x + w, y + h }; return r; }

static void roundPath(GraphicsPath &p, const RECT &r, int rad) {
    int d = max(2, min(rad * 2, (int)min(r.right - r.left, r.bottom - r.top)));
    p.AddArc(r.left, r.top, d, d, 180, 90);
    p.AddArc(r.right - d - 1, r.top, d, d, 270, 90);
    p.AddArc(r.right - d - 1, r.bottom - d - 1, d, d, 0, 90);
    p.AddArc(r.left, r.bottom - d - 1, d, d, 90, 90);
    p.CloseFigure();
}
static void fillRound(Graphics &g, const RECT &r, int rad, Color c) {
    if (r.right <= r.left || r.bottom <= r.top) return;
    GraphicsPath p; roundPath(p, r, rad); SolidBrush b(c); g.FillPath(&b, &p);
}
static void strokeRound(Graphics &g, const RECT &r, int rad, Color c, float w = 1.0f) {
    GraphicsPath p; roundPath(p, r, rad); Pen pen(c, w); g.DrawPath(&pen, &p);
}
static void gradRound(Graphics &g, const RECT &r, int rad, unsigned a, unsigned b, int alpha = 255) {
    GraphicsPath p; roundPath(p, r, rad);
    Rect box(r.left - 1, r.top - 1, r.right - r.left + 2, r.bottom - r.top + 2);
    LinearGradientBrush br(box, col(a, alpha), col(b, alpha), LinearGradientModeForwardDiagonal);
    g.FillPath(&br, &p);
}
static void dot(Graphics &g, int cx, int cy, int rad, Color c) { SolidBrush b(c); g.FillEllipse(&b, cx - rad, cy - rad, rad * 2, rad * 2); }

/* Texte en GDI (net, ClearType). Le decoupage GDI+ courant est reporte sur le HDC. */
static void text(Graphics &g, const WCHAR *s, RECT r, HFONT f, unsigned c, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    Region clip; g.GetClip(&clip);
    HRGN rgn = clip.IsInfinite(&g) ? NULL : clip.GetHRGN(&g);
    HDC dc = g.GetHDC();
    int saved = SaveDC(dc);
    if (rgn) SelectClipRgn(dc, rgn);
    SelectObject(dc, f); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGBX(c));
    DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX | DT_END_ELLIPSIS);
    RestoreDC(dc, saved);
    g.ReleaseHDC(dc);
    if (rgn) DeleteObject(rgn);
}
static int textWidth(const WCHAR *s, HFONT f) {
    HDC dc = GetDC(hMain); HGDIOBJ old = SelectObject(dc, f);
    SIZE z; GetTextExtentPoint32W(dc, s, (int)wcslen(s), &z);
    SelectObject(dc, old); ReleaseDC(hMain, dc); return z.cx;
}

/* Icones vectorielles (grille de 16) */
enum Icon { IC_NONE, IC_PLUS, IC_COPY, IC_CHECK, IC_TRASH, IC_PEN, IC_UP, IC_DOWN, IC_TOP, IC_BOTTOM, IC_LIST, IC_UNDO };
static void icon(Graphics &g, Icon ic, int cx, int cy, Color c) {
    if (ic == IC_NONE) return;
    GraphicsState st = g.Save();
    float k = S(16) / 16.0f;
    g.TranslateTransform(cx - 8 * k, cy - 8 * k); g.ScaleTransform(k, k);
    Pen p(c, 1.7f); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
    auto line = [&](float a, float b, float x, float y) { g.DrawLine(&p, a, b, x, y); };
    switch (ic) {
    case IC_PLUS: line(8, 3, 8, 13); line(3, 8, 13, 8); break;
    case IC_COPY: g.DrawRectangle(&p, 5.5f, 5.5f, 8.0f, 8.0f); line(2.5f, 10, 2.5f, 2.5f); line(2.5f, 2.5f, 10, 2.5f); break;
    case IC_CHECK: line(3, 8.5f, 6.5f, 12); line(6.5f, 12, 13, 4.5f); break;
    case IC_TRASH: line(3, 4.5f, 13, 4.5f); line(6.5f, 2.5f, 9.5f, 2.5f); line(4.5f, 5, 5, 13.5f); line(5, 13.5f, 11, 13.5f); line(11, 13.5f, 11.5f, 5); break;
    case IC_PEN: line(3, 13, 3.8f, 10); line(3.8f, 10, 11, 2.8f); line(11, 2.8f, 13.2f, 5); line(13.2f, 5, 6, 12.2f); line(6, 12.2f, 3, 13); break;
    case IC_UP: line(8, 13, 8, 3.5f); line(4, 7.5f, 8, 3.5f); line(8, 3.5f, 12, 7.5f); break;
    case IC_DOWN: line(8, 3, 8, 12.5f); line(4, 8.5f, 8, 12.5f); line(8, 12.5f, 12, 8.5f); break;
    case IC_TOP: line(3.5f, 2.5f, 12.5f, 2.5f); line(8, 13.5f, 8, 5.5f); line(4.5f, 9, 8, 5.5f); line(8, 5.5f, 11.5f, 9); break;
    case IC_BOTTOM: line(3.5f, 13.5f, 12.5f, 13.5f); line(8, 2.5f, 8, 10.5f); line(4.5f, 7, 8, 10.5f); line(8, 10.5f, 11.5f, 7); break;
    case IC_LIST: line(6, 4, 14, 4); line(6, 8, 14, 8); line(6, 12, 14, 12); line(2.3f, 4, 2.7f, 4); line(2.3f, 8, 2.7f, 8); line(2.3f, 12, 2.7f, 12); break;
    case IC_UNDO: line(3, 6.5f, 10, 6.5f); g.DrawArc(&p, 6.5f, 6.5f, 7.0f, 6.5f, 270, 180); line(10, 13, 7, 13); line(6, 3.5f, 3, 6.5f); line(3, 6.5f, 6, 9.5f); break;
    default: break;
    }
    g.Restore(st);
}

