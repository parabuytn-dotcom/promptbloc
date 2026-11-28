/* ---------------- Points a corriger : tout sur une seule page ---------------- */
static int measureText(const std::wstring &s, HFONT f, int width) {
    if (s.empty()) return 0;
    HDC dc = GetDC(hMain); HGDIOBJ old = SelectObject(dc, f);
    RECT r = { 0, 0, width, 0 };
    DrawTextW(dc, s.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    SelectObject(dc, old); ReleaseDC(hMain, dc);
    return r.bottom;
}
struct BadCard { std::string id; RECT card, title, body; };
static std::vector<BadCard> badCards(int *contentOut = NULL) {
    std::vector<BadCard> v;
    int w = areaList.right - areaList.left - S(10), y = areaList.top - scrollList, start = y;
    int textW = w - S(52) - S(58);
    for (Item *it : listItems(curProj, K_BAD)) {
        BOOL active = it->id == curItem;
        int th = measureText(it->body, fText, textW);
        int bh = active ? max(S(96), min(th + S(30), S(230))) : th;
        int h = active ? S(54) + bh + S(14) : bh ? S(48) + bh + S(14) : S(52);
        BadCard c; c.id = it->id;
        c.card = mkr(areaList.left, y, w, h);
        c.title = mkr(areaList.left + S(52), y + S(15), textW, S(22));
        c.body = mkr(areaList.left + S(52), y + S(active ? 52 : 44), textW, bh);
        v.push_back(c); y += h + S(8);
    }
    if (contentOut) *contentOut = y - start;
    return v;
}
static bool inside(const RECT &r, const RECT &area) { return r.top >= area.top && r.bottom <= area.bottom; }
static void paintBadPage(Graphics &g) {
    int content = 0;
    badCards(&content);
    clampScroll(&scrollList, &maxList, content, areaList);
    std::vector<BadCard> cards = badCards();
    g.SetClip(toR(areaList));
    for (auto &c : cards) {
        Item *it = findItem(c.id);
        if (!it || c.card.bottom < areaList.top || c.card.top > areaList.bottom) continue;
        BOOL active = c.id == curItem; DWORD key = keyOf(c.id);
        fillRound(g, c.card, S(12), col(C_CARD));
        strokeRound(g, c.card, S(12), active ? col(C_A2, 210) : col(isHot(A_PROMPT, key) ? 0x45495E : C_LINE), active ? 1.6f : 1.0f);
        addHit(c.card, A_PROMPT, key, &areaList);
        RECT box = mkr(c.card.left + S(14), c.card.top + S(13), S(26), S(26));
        if (it->done) { fillRound(g, box, S(8), col(C_GREEN, 60)); icon(g, IC_CHECK, box.left + S(13), box.top + S(13), col(C_GREEN)); }
        else strokeRound(g, box, S(8), col(isHot(A_BADCHECK, key) ? C_GREEN : 0x555A72), 1.6f);
        addHit(box, A_BADCHECK, key, &areaList);
        RECT del = mkr(c.card.right - S(44), c.card.top + S(10), S(32), S(32));
        if (isHot(A_BADDEL, key)) fillRound(g, del, S(9), col(C_RED, 45));
        icon(g, IC_TRASH, del.left + S(16), del.top + S(16), col(isHot(A_BADDEL, key) ? C_RED : C_MUTED));
        addHit(del, A_BADDEL, key, &areaList);
        /* la carte active recoit les vrais champs de saisie, tant qu'ils sont entierement visibles */
        if (!(active && inside(c.title, areaList))) {
            const WCHAR *t = it->title.empty() ? L"Sans titre" : it->title.c_str();
            text(g, t, c.title, fBold, it->done || it->title.empty() ? C_MUTED : C_TEXT);
        }
        if (active) {
            RECT frame = c.body; InflateRect(&frame, S(8), S(4));
            strokeRound(g, frame, S(9), col(C_LINE));
        }
        if (!(active && inside(c.body, areaList)) && !it->body.empty()) {
            RECT b = c.body;
            text(g, it->body.c_str(), b, fText, it->done ? C_MUTED : C_SOFT, DT_WORDBREAK | DT_EDITCONTROL);
        }
    }
    g.ResetClip();
    scrollThumb(g, areaList, scrollList, maxList);
    if (cards.empty()) emptyState(g, areaList, L"Rien à corriger", L"Ctrl+N pour noter un point. Les détails s'écrivent juste en dessous.");
}
static void scrollToActive(void) {
    for (auto &c : badCards()) if (c.id == curItem) {
        if (c.card.bottom > areaList.bottom) scrollList += c.card.bottom - areaList.bottom;
        else if (c.card.top < areaList.top) scrollList -= areaList.top - c.card.top;
        if (scrollList < 0) scrollList = 0;
    }
}

/* ---------------- Fichiers joints aux prompts ---------------- */
#define MAX_ATTACH (10u * 1024 * 1024)
static std::vector<Item *> attachments(const std::string &promptId) {
    std::vector<Item *> v;
    for (auto &i : items) if (!i.deleted && i.kind == K_FILE && i.parent == promptId) v.push_back(&i);
    std::sort(v.begin(), v.end(), itemBefore); return v;
}
static void attachMany(const std::vector<std::wstring> &paths, const std::string &promptId) {
    Item *owner = findItem(promptId);
    if (!owner || owner->kind != K_PROMPT) return;
    std::string pid = owner->pid;
    int big = 0, bad = 0, added = 0;
    for (auto &path : paths) {
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { bad++; continue; }
        if (a.nFileSizeHigh || a.nFileSizeLow > MAX_ATTACH) { big++; continue; }
        Item i; i.id = newId(); i.pid = pid; i.parent = promptId; i.kind = K_FILE; i.up = nowMs();
        size_t slash = path.find_last_of(L"\\/");
        i.title = slash == std::wstring::npos ? path : path.substr(slash + 1);
        if (i.title.size() > 200) i.title = i.title.substr(i.title.size() - 200);
        double last = 0; for (auto &x : items) if (!x.deleted && x.kind == K_FILE) last = max(last, x.pos);
        i.pos = last + 1024;
        if (!CopyFileW(path.c_str(), attachPath(i).c_str(), FALSE)) { bad++; continue; }
        SetFileAttributesW(attachPath(i).c_str(), FILE_ATTRIBUTE_NORMAL);
        items.push_back(i); added++;
    }
    if (added) changed();
    if (big) showToast(L"Fichier trop gros : 10 Mo au maximum");
    else if (bad) showToast(L"Un fichier n'a pas pu être joint");
    else if (added) showToast(L"Fichier joint au prompt");
    layout(); redraw();
}
static std::vector<std::wstring> chooseFiles(const WCHAR *filter) {
    static WCHAR buf[32768]; buf[0] = 0;
    std::vector<std::wstring> v;
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = hMain; o.lpstrFile = buf; o.nMaxFile = 32768;
    o.lpstrFilter = filter;
    o.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&o)) return v;
    const WCHAR *p = buf; std::wstring first = p; p += first.size() + 1;
    if (!*p) v.push_back(first); else while (*p) { v.push_back(first + L"\\" + p); p += wcslen(p) + 1; }
    return v;
}
static std::wstring chooseSave(const WCHAR *suggested) {
    WCHAR buf[MAX_PATH]; lstrcpynW(buf, suggested, MAX_PATH);
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = hMain; o.lpstrFile = buf; o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"Document PDF\0*.pdf\0"; o.lpstrDefExt = L"pdf";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    return GetSaveFileNameW(&o) ? std::wstring(buf) : std::wstring();
}
static void showInFolder(const std::wstring &path) {
    std::wstring arg = L"/select,\"" + path + L"\"";
    ShellExecuteW(hMain, L"open", L"explorer.exe", arg.c_str(), NULL, SW_SHOWNORMAL);
}
/* les documents courants s'ouvrent ; tout le reste (programmes, scripts...) est seulement montre dans le dossier */
static void openAttachment(const std::string &id) {
    Item *i = findItem(id);
    if (!i) return;
    std::wstring path = attachPath(*i), ext = safeExt(i->title);
    if (!fileExists(path)) { showToast(L"Fichier pas encore téléchargé"); return; }
    static const WCHAR *safe[] = { L".txt", L".md", L".pdf", L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp", L".csv", L".log", L".docx", L".xlsx", L".pptx" };
    for (auto s : safe) if (!_wcsicmp(ext.c_str(), s)) { ShellExecuteW(hMain, L"open", path.c_str(), NULL, NULL, SW_SHOWNORMAL); return; }
    showInFolder(path);
}
/* chemins des fichiers joints, a coller dans Claude Code */
static void setClipboard(const std::wstring &s, const WCHAR *done) {
    size_t bytes = (s.size() + 1) * sizeof(WCHAR);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!g) return;
    memcpy(GlobalLock(g), s.c_str(), bytes); GlobalUnlock(g);
    if (OpenClipboard(hMain)) { EmptyClipboard(); if (SetClipboardData(CF_UNICODETEXT, g)) { g = NULL; showToast(done); } CloseClipboard(); }
    if (g) { GlobalFree(g); showToast(L"Presse-papiers occupé, réessaie"); }
}
static void copyPaths(const std::string &promptId) {
    std::wstring all;
    for (Item *f : attachments(promptId)) if (fileExists(attachPath(*f))) all += L"\"" + attachPath(*f) + L"\"\r\n";
    if (!all.empty()) setClipboard(all, L"Chemins des fichiers copiés");
}
static void paintAttachments(Graphics &g, const Item &prompt, RECT area) {
    std::vector<Item *> files = attachments(prompt.id);
    paintButton(g, mkr(area.left, area.top, S(150), S(32)), L"Joindre un fichier", IC_PLUS, ST_SOFT, isHot(A_ATTACH), TRUE);
    addHit(mkr(area.left, area.top, S(150), S(32)), A_ATTACH);
    int x = area.left + S(158), y = area.top, limit = area.right;
    if (!files.empty()) {
        RECT cp = mkr(area.right - S(150), area.top, S(150), S(32));
        paintButton(g, cp, L"Copier les chemins", IC_NONE, ST_GHOST, isHot(A_PATHS), TRUE); addHit(cp, A_PATHS);
        limit = cp.left - S(8);
    }
    int shown = 0;
    for (Item *f : files) {
        int cw = min(textWidth(f->title.c_str(), fSmall) + S(52), S(230));
        if (x + cw > limit) {
            if (y != area.top) break;
            y += S(38); x = area.left; limit = area.right;
            if (x + cw > limit) break;
        }
        DWORD key = keyOf(f->id);
        RECT chip = mkr(x, y, cw, S(32));
        fillRound(g, chip, S(10), col(isHot(A_FILEOPEN, key) ? C_SEL : C_SIDE)); strokeRound(g, chip, S(10), col(C_LINE));
        text(g, f->title.c_str(), mkr(x + S(12), y, cw - S(44), S(32)), fSmall, fileExists(attachPath(*f)) ? C_TEXT : C_MUTED);
        addHit(chip, A_FILEOPEN, key);
        RECT x1 = mkr(chip.right - S(30), y + S(4), S(26), S(24));
        if (isHot(A_FILEDEL, key)) fillRound(g, x1, S(7), col(C_RED, 45));
        text(g, L"×", x1, fBold, isHot(A_FILEDEL, key) ? C_RED : C_MUTED, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addHit(x1, A_FILEDEL, key);
        x += cw + S(8); shown++;
    }
    if (shown < (int)files.size()) {
        WCHAR more[32]; wsprintfW(more, L"+ %d autre(s)", (int)files.size() - shown);
        text(g, more, mkr(x, y, S(110), S(32)), fSmall, C_MUTED);
    }
}
