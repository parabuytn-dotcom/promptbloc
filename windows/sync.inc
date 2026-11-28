/* ---------------- Synchronisation Supabase (WinHTTP, en arriere-plan) ---------------- */
#ifndef SB_URL
#define SB_URL "https://krpagrssuwwzxcaercea.supabase.co"
#endif
/* cle publique : les regles de securite de la base limitent l'acces aux comptes autorises */
#define SB_KEY "sb_publishable_gxT0F4zCqUkpbT_Y3jEYuQ_b22-4z67"

/* --- JSON minimal --- */
struct Json {
    enum T { NUL, BOOL_, NUM, STR, ARR, OBJ } t = NUL;
    bool b = false; std::string s; std::vector<Json> a; std::vector<std::pair<std::string, Json>> o;
    const Json &get(const char *k) const { static Json none; for (auto &p : o) if (p.first == k) return p.second; return none; }
    std::string str() const { return t == STR ? s : ""; }
    long long num() const { return t == NUM ? strtoll(s.c_str(), NULL, 10) : 0; }
    double real() const { return t == NUM ? strtod(s.c_str(), NULL) : 0; }
    bool flag() const { return t == BOOL_ && b; }
};
struct JsonParser {
    const char *p, *end; bool ok = true; int depth = 0;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool eat(char c) { ws(); if (p < end && *p == c) { p++; return true; } return false; }
    int hex4() { if (end - p < 4) { ok = false; return 0; } char h[5] = { p[0], p[1], p[2], p[3], 0 }; p += 4; return (int)strtol(h, NULL, 16); }
    static void enc(std::string &o, unsigned c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    std::string string_() {
        std::string o;
        while (p < end && *p != '"') {
            if (*p != '\\') { o += *p++; continue; }
            if (++p >= end) break;
            char c = *p++;
            if (c == 'n') o += '\n'; else if (c == 'r') o += '\r'; else if (c == 't') o += '\t'; else if (c == 'b') o += '\b'; else if (c == 'f') o += '\f';
            else if (c == 'u') {
                unsigned u = hex4();
                if (u >= 0xD800 && u < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') { p += 2; unsigned lo = hex4(); u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); }
                enc(o, u);
            } else o += c;
        }
        if (p < end) p++; else ok = false;
        return o;
    }
    Json value() {
        Json v; ws();
        if (p >= end || ++depth > 32) { ok = false; return v; }
        if (*p == '"') { p++; v.t = Json::STR; v.s = string_(); }
        else if (*p == '{') {
            p++; v.t = Json::OBJ;
            if (!eat('}')) {
                do {
                    if (!eat('"')) { ok = false; break; }
                    std::string k = string_();
                    if (!eat(':')) { ok = false; break; }
                    v.o.push_back({ k, value() });
                } while (ok && eat(','));
                ok = ok && eat('}');
            }
        } else if (*p == '[') {
            p++; v.t = Json::ARR;
            if (!eat(']')) { do { v.a.push_back(value()); } while (ok && eat(',')); ok = ok && eat(']'); }
        } else if (end - p >= 4 && !strncmp(p, "true", 4)) { p += 4; v.t = Json::BOOL_; v.b = true; }
        else if (end - p >= 5 && !strncmp(p, "false", 5)) { p += 5; v.t = Json::BOOL_; }
        else if (end - p >= 4 && !strncmp(p, "null", 4)) p += 4;
        else { v.t = Json::NUM; while (p < end && strchr("+-.eE0123456789", *p) && *p) v.s += *p++; if (v.s.empty()) ok = false; }
        depth--; return v;
    }
};
static bool parseJson(const std::string &s, Json &out) { JsonParser j; j.p = s.data(); j.end = s.data() + s.size(); out = j.value(); return j.ok; }
static std::string q(const std::string &s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t";
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}
static std::string numS(long long v) { return std::to_string(v); }
static std::string realS(double v) { char b[40]; snprintf(b, sizeof b, "%.17g", v); return b; }

/* --- HTTP --- */
static int http(const WCHAR *method, const std::string &path, const std::string &body, const std::string &token,
                const std::wstring &extra, std::string &out, const WCHAR *type = L"application/json") {
    out.clear();
    std::wstring url = wide(std::string(SB_URL) + path);
    URL_COMPONENTS u = {}; u.dwStructSize = sizeof u;
    WCHAR host[256], rest[2048];
    u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = rest; u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return 0;
    int status = 0;
    HINTERNET s = WinHttpOpen(L"PromptBloc/3", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0), c = NULL, r = NULL;
    if (s) { WinHttpSetTimeouts(s, 10000, 10000, 30000, 30000); c = WinHttpConnect(s, host, u.nPort, 0); }
    if (c) r = WinHttpOpenRequest(c, method, rest, NULL, NULL, NULL, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (r) {
        std::wstring h = L"apikey: " + wide(SB_KEY) + L"\r\nContent-Type: " + type + L"\r\n";
        if (!token.empty()) h += L"Authorization: Bearer " + wide(token) + L"\r\n";
        h += extra;
        if (WinHttpSendRequest(r, h.c_str(), (DWORD)-1, body.empty() ? NULL : (void *)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0)
            && WinHttpReceiveResponse(r, NULL)) {
            DWORD code = 0, len = sizeof code;
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &len, NULL);
            bool complete = true;
            for (;;) {
                char buf[16384]; DWORD got = 0;
                if (!WinHttpReadData(r, buf, sizeof buf, &got)) { complete = false; break; }
                if (!got) break;
                out.append(buf, got);
                if (out.size() > 20u * 1024 * 1024) { complete = false; break; }
            }
            if (complete) status = (int)code;
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return status;
}

/* --- session (jeton chiffre par Windows pour ce compte utilisateur) --- */

#define WM_RUNUI (WM_APP + 7)
template <class F> static void onUI(F f) {
    struct Box { static void call(void *c) { (*(F *)c)(); } };
    SendMessageW(hMain, WM_RUNUI, (WPARAM)&Box::call, (LPARAM)&f);
}
static void saveSession() {
    std::wstring path = dataDir + L"\\session.dat";
    if (sessRefresh.empty()) { DeleteFileW(path.c_str()); return; }
    std::string plain = sessEmail + "\n" + sessRefresh;
    DATA_BLOB in = { (DWORD)plain.size(), (BYTE *)plain.data() }, enc = { 0, NULL };
    if (CryptProtectData(&in, L"PromptBloc", NULL, NULL, NULL, 0, &enc)) { writeAll(path, std::string((char *)enc.pbData, enc.cbData)); LocalFree(enc.pbData); }
}
static void loadSession() {
    std::string raw;
    if (readAll(dataDir + L"\\session.dat", raw) != 1 || raw.empty()) return;
    DATA_BLOB in = { (DWORD)raw.size(), (BYTE *)raw.data() }, dec = { 0, NULL };
    if (!CryptUnprotectData(&in, NULL, NULL, NULL, NULL, 0, &dec)) return;
    std::string plain((char *)dec.pbData, dec.cbData); LocalFree(dec.pbData);
    size_t nl = plain.find('\n');
    if (nl != std::string::npos) { sessEmail = plain.substr(0, nl); sessRefresh = plain.substr(nl + 1); }
}

/* --- fusion : la modification la plus recente gagne, le texte perdant est garde en copie --- */
static void mergeProj(const Json &j) {
    Proj r; r.id = j.get("id").str(); if (!validId(r.id)) return;
    r.name = wide(j.get("name").str()); r.color = (int)(((j.get("color").num() % 8) + 8) % 8); r.pos = j.get("position").real();
    r.deleted = j.get("deleted").flag(); r.up = r.base = j.get("updated_at").num(); r.dirty = false;
    for (auto &l : projs) if (l.id == r.id) {
        if (r.up == l.base) return;
        if (!l.dirty || r.up >= l.up) l = r; else l.base = r.up;
        dirtyFile = true; return;
    }
    projs.push_back(r); dirtyFile = true;
}
static std::wstring crlf(const std::wstring &s) {
    std::wstring o; o.reserve(s.size() + 16);
    for (size_t k = 0; k < s.size(); k++) { if (s[k] == L'\r') continue; if (s[k] == L'\n') o += L'\r'; o += s[k]; }
    return o;
}
static std::wstring lfOnly(const std::wstring &s) { std::wstring o; for (WCHAR c : s) if (c != L'\r') o += c; return o; }
static void mergeItem(const Json &j) {
    Item r; r.id = j.get("id").str(); r.pid = j.get("project_id").str();
    if (!validId(r.id) || !validId(r.pid)) return;
    std::string k = j.get("kind").str(); r.kind = -1;
    for (int n = 0; n < K_COUNT; n++) if (k == KIND_ID[n]) r.kind = n;
    if (r.kind < 0) return;
    r.title = wide(j.get("title").str()); r.body = crlf(wide(j.get("body").str())); r.done = j.get("done").flag();
    r.pos = j.get("position").real(); r.due = j.get("due_at").num(); r.deleted = j.get("deleted").flag();
    r.up = r.base = j.get("updated_at").num(); r.dirty = false; r.uploaded = hasBlob(r.kind);
    r.parent = j.get("parent_id").str(); if (!validId(r.parent)) r.parent.clear();
    for (size_t n = 0; n < items.size(); n++) if (items[n].id == r.id) {
        Item l = items[n];
        if (r.up == l.base) return;
        bool remoteWins = !l.dirty || r.up >= l.up;
        if (l.dirty && !hasBlob(r.kind) && !l.deleted && !r.deleted && (l.title != r.title || lfOnly(l.body) != lfOnly(r.body))) {
            Item copy = remoteWins ? l : r;
            std::wstring name = copy.title.empty() ? L"Sans titre" : copy.title.substr(0, 150);
            copy.id = newId(); copy.title = name + L" (copie en conflit)"; copy.up = nowMs(); copy.base = 0; copy.dirty = true;
            items.push_back(copy);
        }
        if (remoteWins) {
            r.uploaded = r.uploaded || l.uploaded; r.notified = l.notified; items[n] = r;
            if (r.deleted && hasBlob(r.kind)) DeleteFileW(blobPath(l).c_str());
        } else items[n].base = r.up;
        dirtyFile = true; return;
    }
    items.push_back(r); dirtyFile = true;
}
static std::string projJson(const Proj &p) {
    return "{\"id\":" + q(p.id) + ",\"name\":" + q(utf8(p.name)) + ",\"color\":" + numS(p.color) + ",\"position\":" + realS(p.pos)
           + ",\"deleted\":" + (p.deleted ? "true" : "false") + ",\"updated_at\":" + numS(p.up) + "}";
}
static std::string itemJson(const Item &i) {
    return "{\"id\":" + q(i.id) + ",\"project_id\":" + q(i.pid) + ",\"kind\":" + q(KIND_ID[i.kind]) + ",\"title\":" + q(utf8(i.title))
           + ",\"body\":" + q(utf8(lfOnly(i.body))) + ",\"done\":" + (i.done ? "true" : "false") + ",\"position\":" + realS(i.pos)
           + ",\"due_at\":" + numS(i.due) + ",\"parent_id\":" + (i.parent.empty() ? std::string("null") : q(i.parent)) + ",\"deleted\":" + (i.deleted ? "true" : "false") + ",\"updated_at\":" + numS(i.up) + "}";
}

struct SyncJob { std::string email, password, refresh; };   /* password non vide : connexion */

static std::wstring httpError(int status) {
    if (!status) return L"Hors ligne, nouvel essai automatique";
    return L"Erreur du serveur (" + std::to_wstring(status) + L")";
}
static std::string remoteObject(const std::string &uid, const Item &i) {
    return i.kind == K_PHOTO ? "pb-photos/" + uid + "/" + i.id + ".jpg" : "pb-files/" + uid + "/" + i.id;
}
static std::wstring runSync(SyncJob &job) {
    std::string out;
    bool login = !job.password.empty();
    std::string body = login ? "{\"email\":" + q(job.email) + ",\"password\":" + q(job.password) + "}" : "{\"refresh_token\":" + q(job.refresh) + "}";
    int st = http(L"POST", std::string("/auth/v1/token?grant_type=") + (login ? "password" : "refresh_token"), body, "", L"", out);
    if (!job.password.empty()) SecureZeroMemory(&job.password[0], job.password.size());
    if (st == 400 || st == 401) {
        if (!login) onUI([&] { sessRefresh.clear(); saveSession(); });
        return login ? L"E-mail ou mot de passe incorrect" : L"Session expirée, reconnecte-toi";
    }
    Json s;
    if (st != 200 || !parseJson(out, s)) return httpError(st);
    std::string token = s.get("access_token").str(), refresh = s.get("refresh_token").str(), uid = s.get("user").get("id").str();
    if (token.empty() || !validId(uid)) return L"Réponse inattendue du serveur";
    bool cancelled = false;
    onUI([&] {   /* si l'utilisateur s'est deconnecte entre-temps, on s'arrete */
        if (!login && sessRefresh != job.refresh) { cancelled = true; return; }
        sessEmail = job.email; sessRefresh = refresh; saveSession();
    });
    if (cancelled) return L"";

    st = http(L"GET", "/rest/v1/pb_members?select=user_id", "", token, L"", out);
    if (st != 200) return httpError(st);
    if (out == "[]") return L"Compte pas encore autorisé pour PromptBloc";

    long long since = 0;
    onUI([&] {
        if (syncOwner != uid) {
            syncCursor = 0; syncOwner = uid;
            for (auto &p : projs) { p.base = 0; p.dirty = true; }
            for (auto &i : items) { i.base = 0; i.dirty = true; i.uploaded = false; }
            dirtyFile = true;
        }
        since = syncCursor > 120000 ? syncCursor - 120000 : 0;
    });

    /* reception (les deux tables d'abord, puis fusion en une fois) */
    std::vector<Json> got[2]; const char *tables[2] = { "pb_projects", "pb_items" };
    for (int t = 0; t < 2; t++) {
        for (;;) {
            st = http(L"GET", std::string("/rest/v1/") + tables[t] + "?select=*&server_at=gt." + numS(since)
                      + "&order=server_at.asc,id.asc&limit=500&offset=" + numS((long long)got[t].size()), "", token, L"", out);
            Json page;
            if (st != 200 || !parseJson(out, page) || page.t != Json::ARR) return httpError(st);
            for (auto &row : page.a) got[t].push_back(row);
            if (page.a.size() < 500) break;
        }
    }
    onUI([&] {
        for (auto &j : got[0]) { mergeProj(j); syncCursor = std::max(syncCursor, j.get("server_at").num()); }
        for (auto &j : got[1]) { mergeItem(j); syncCursor = std::max(syncCursor, j.get("server_at").num()); }
        if (!got[0].empty() || !got[1].empty()) afterMerge();
    });

    const std::wstring upsert = L"Prefer: resolution=merge-duplicates,return=minimal\r\n";
    /* envoi des projets */
    std::vector<Proj> sendP;
    onUI([&] { for (auto &p : projs) if (p.dirty) sendP.push_back(p); });
    for (size_t a = 0; a < sendP.size(); a += 100) {
        std::string arr = "[";
        for (size_t b = a; b < sendP.size() && b < a + 100; b++) arr += (b > a ? "," : "") + projJson(sendP[b]);
        st = http(L"POST", "/rest/v1/pb_projects?on_conflict=id", arr + "]", token, upsert, out);
        if (st < 200 || st >= 300) return httpError(st);
        onUI([&] { for (size_t b = a; b < sendP.size() && b < a + 100; b++) for (auto &p : projs) if (p.id == sendP[b].id && p.up == sendP[b].up) { p.dirty = false; p.base = p.up; dirtyFile = true; } });
    }
    /* envoi des photos et fichiers avant leurs fiches */
    std::vector<Item> up; std::vector<std::wstring> upPath;
    onUI([&] { for (auto &i : items) if (hasBlob(i.kind) && !i.deleted && !i.uploaded) { up.push_back(i); upPath.push_back(blobPath(i)); } });
    for (size_t a = 0; a < up.size(); a++) {
        std::string blob;
        if (readAll(upPath[a], blob) != 1) continue;
        st = http(L"POST", "/storage/v1/object/" + remoteObject(uid, up[a]), blob, token, L"x-upsert: true\r\n", out,
                  up[a].kind == K_PHOTO ? L"image/jpeg" : L"application/octet-stream");
        if (st < 200 || st >= 300) return httpError(st);
        onUI([&] { for (auto &i : items) if (i.id == up[a].id) { i.uploaded = true; dirtyFile = true; } });
    }
    std::vector<Item> sendI;
    onUI([&] { for (auto &i : items) if (i.dirty && (!hasBlob(i.kind) || i.uploaded || i.deleted)) sendI.push_back(i); });
    for (size_t a = 0; a < sendI.size(); a += 100) {
        std::string arr = "[";
        for (size_t b = a; b < sendI.size() && b < a + 100; b++) arr += (b > a ? "," : "") + itemJson(sendI[b]);
        st = http(L"POST", "/rest/v1/pb_items?on_conflict=id", arr + "]", token, upsert, out);
        if (st < 200 || st >= 300) return httpError(st);
        onUI([&] { for (size_t b = a; b < sendI.size() && b < a + 100; b++) for (auto &i : items) if (i.id == sendI[b].id && i.up == sendI[b].up) { i.dirty = false; i.base = i.up; dirtyFile = true; } });
        for (size_t b = a; b < sendI.size() && b < a + 100; b++)
            if (sendI[b].deleted && hasBlob(sendI[b].kind)) http(L"DELETE", "/storage/v1/object/" + remoteObject(uid, sendI[b]), "", token, L"", out, L"text/plain");
    }
    /* reception des images et fichiers manquants */
    std::vector<Item> need; std::vector<std::wstring> needPath;
    onUI([&] { for (auto &i : items) if (hasBlob(i.kind) && !i.deleted && !fileExists(blobPath(i))) { need.push_back(i); needPath.push_back(blobPath(i)); } });
    int missing = 0;
    for (size_t a = 0; a < need.size(); a++) {
        st = http(L"GET", "/storage/v1/object/authenticated/" + remoteObject(uid, need[a]), "", token, L"", out);
        if (st == 200 && writeAll(needPath[a] + L".part", out) && MoveFileExW((needPath[a] + L".part").c_str(), needPath[a].c_str(), MOVEFILE_REPLACE_EXISTING)) onUI([&] { afterMerge(); });
        else missing++;
    }
    SYSTEMTIME t; GetLocalTime(&t); WCHAR msg[80];
    if (missing) wsprintfW(msg, L"Synchronisé, %d fichier(s) en attente", missing);
    else wsprintfW(msg, L"Synchronisé à %02d:%02d", t.wHour, t.wMinute);
    return msg;
}
static DWORD WINAPI syncThread(void *arg) {
    SyncJob *job = (SyncJob *)arg;
    std::wstring msg = runSync(*job);
    delete job;
    onUI([&] { syncStatus = msg; InterlockedExchange(&syncBusy, 0); if (dirtyFile) saveData(); redraw(); });
    return 0;
}
static void startSync(const std::string &email = "", const std::string &password = "") {
    if (password.empty() && sessRefresh.empty()) return;
    if (InterlockedCompareExchange(&syncBusy, 1, 0)) { if (!password.empty()) showToast(L"Synchronisation en cours, réessaie dans un instant"); return; }
    SyncJob *job = new SyncJob{ password.empty() ? sessEmail : email, password, sessRefresh };
    syncStatus = L"Synchronisation…"; redraw();
    HANDLE h = CreateThread(NULL, 0, syncThread, job, 0, NULL);
    if (h) CloseHandle(h); else { delete job; InterlockedExchange(&syncBusy, 0); }
}
