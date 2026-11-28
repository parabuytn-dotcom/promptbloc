/* ---------------- Ajout de photos (converties en JPEG, 2000 px au plus) ---------------- */
static int jpegEncoder(CLSID *out) {
    UINT n = 0, size = 0; GetImageEncodersSize(&n, &size);
    if (!size) return 0;
    std::vector<char> buf(size); ImageCodecInfo *c = (ImageCodecInfo *)buf.data(); GetImageEncoders(n, size, c);
    for (UINT i = 0; i < n; i++) if (!wcscmp(c[i].MimeType, L"image/jpeg")) { *out = c[i].Clsid; return 1; }
    return 0;
}
static bool importPhoto(const WCHAR *path, const std::string &pid) {
    Bitmap src(path);
    if (src.GetLastStatus() != Ok || !src.GetWidth()) return false;
    /* respecte l'orientation enregistree par l'appareil photo */
    UINT len = src.GetPropertyItemSize(0x0112);
    if (len) {
        std::vector<char> b(len); PropertyItem *p = (PropertyItem *)b.data();
        if (src.GetPropertyItem(0x0112, len, p) == Ok) {
            int o = *(unsigned short *)p->value;
            RotateFlipType t = o == 2 ? RotateNoneFlipX : o == 3 ? Rotate180FlipNone : o == 4 ? Rotate180FlipX : o == 5 ? Rotate90FlipX
                             : o == 6 ? Rotate90FlipNone : o == 7 ? Rotate270FlipX : o == 8 ? Rotate270FlipNone : RotateNoneFlipNone;
            if (t != RotateNoneFlipNone) src.RotateFlip(t);
        }
    }
    int w = src.GetWidth(), h = src.GetHeight(), longest = max(w, h);
    if (longest > 2000) { w = max(1, MulDiv(w, 2000, longest)); h = max(1, MulDiv(h, 2000, longest)); }
    Bitmap dst(w, h, PixelFormat24bppRGB);
    { Graphics g(&dst); g.Clear(Color(255, 255, 255)); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.DrawImage(&src, 0, 0, w, h); }
    CLSID jpg; if (!jpegEncoder(&jpg)) return false;
    ULONG quality = 80;
    EncoderParameters ep; ep.Count = 1;
    ep.Parameter[0].Guid = EncoderQuality; ep.Parameter[0].Type = EncoderParameterValueTypeLong; ep.Parameter[0].NumberOfValues = 1; ep.Parameter[0].Value = &quality;
    Item i; i.id = newId(); i.pid = pid; i.kind = K_PHOTO; i.up = nowMs();
    if (dst.Save(photoPath(i.id).c_str(), &jpg, &ep) != Ok) return false;
    double last = 0; for (auto &x : items) if (!x.deleted && x.kind == K_PHOTO) last = max(last, x.pos);
    i.pos = last + 1024;
    items.push_back(i); changed();
    return true;
}
static void importMany(const std::vector<std::wstring> &paths, const std::string &pid) {
    if (!findProj(pid)) return;
    HCURSOR old = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
    int bad = 0; for (auto &p : paths) if (!importPhoto(p.c_str(), pid)) bad++;
    SetCursor(old);
    if (bad) showToast(L"Certaines images n'ont pas pu être lues (JPG, PNG, BMP ou GIF)");
    redraw();
}
static void pickPhotos(void) {
    static WCHAR buf[32768]; buf[0] = 0;
    std::string pid = curProj;
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = hMain; o.lpstrFile = buf; o.nMaxFile = 32768;
    o.lpstrFilter = L"Images\0*.jpg;*.jpeg;*.png;*.bmp;*.gif\0";
    o.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&o)) return;
    std::vector<std::wstring> v; const WCHAR *p = buf; std::wstring first = p; p += first.size() + 1;
    if (!*p) v.push_back(first); else while (*p) { v.push_back(first + L"\\" + p); p += wcslen(p) + 1; }
    importMany(v, pid);
}
static void dropPhotos(HDROP d) {
    std::vector<std::wstring> v;
    UINT n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0);
    for (UINT i = 0; i < n; i++) { WCHAR p[MAX_PATH]; if (DragQueryFileW(d, i, p, MAX_PATH)) v.push_back(p); }
    DragFinish(d);
    if (!findProj(curProj)) { showToast(L"Crée d'abord un projet"); return; }
    selectKind(K_PHOTO);
    importMany(v, curProj);
}

/* ---------------- Rappels : notification Windows tant que l'application est ouverte ---------------- */
static bool trayOn = false;
static void removeTray(void) {
    if (!trayOn) return;
    NOTIFYICONDATAW n = {}; n.cbSize = sizeof n; n.hWnd = hMain; n.uID = 1; Shell_NotifyIconW(NIM_DELETE, &n); trayOn = false;
}
static void checkReminders(void) {
    long long now = nowMs();
    for (auto &i : items) {
        if (i.deleted || i.done || i.kind != K_REMINDER || !i.due || i.due > now || i.due < now - 86400000 || i.notified == i.due) continue;
        i.notified = i.due; touchFile();
        NOTIFYICONDATAW n = {}; n.cbSize = sizeof n; n.hWnd = hMain; n.uID = 1;
        n.uFlags = NIF_ICON | NIF_TIP | NIF_INFO; n.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP));
        lstrcpynW(n.szTip, L"PromptBloc", 64);
        lstrcpynW(n.szInfoTitle, displayTitle(i).c_str(), 64);
        Proj *p = findProj(i.pid); lstrcpynW(n.szInfo, p ? p->name.c_str() : L"Rappel", 256);
        n.dwInfoFlags = NIIF_USER;
        Shell_NotifyIconW(trayOn ? NIM_MODIFY : NIM_ADD, &n); trayOn = true;
        FlashWindow(hMain, TRUE);
        showToast((L"Rappel : " + displayTitle(i)).substr(0, 120).c_str());
        break;   /* un a la fois, le suivant au prochain passage */
    }
}
