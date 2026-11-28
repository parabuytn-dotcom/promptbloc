/* ---------------- Donnees et fichier local ---------------- */
enum { K_PROMPT, K_FEATURE, K_GOOD, K_BAD, K_PHOTO, K_REMINDER, K_NOTE, K_FILE, K_COUNT };
#define K_SECTIONS K_FILE      /* les fichiers joints ne sont pas une section */
static const char *KIND_ID[K_COUNT] = { "prompt", "feature", "good", "bad", "photo", "reminder", "note", "file" };
static const WCHAR *KIND_LABEL[K_COUNT] = { L"Prompts", L"Fonctionnalités", L"Points forts", L"À corriger", L"Photos", L"Rappels", L"Notes", L"Fichiers" };
static const WCHAR *KIND_NEW[K_COUNT] = { L"Nouveau prompt", L"Nouvelle idée", L"Nouveau point fort", L"Nouveau point", L"Ajouter des photos", L"Nouveau rappel", L"Nouvelle note", L"" };

struct Proj { std::string id; std::wstring name; int color = 0; double pos = 0; bool deleted = false; long long up = 0, base = 0; bool dirty = true; };
struct Item {
    std::string id, pid; int kind = 0; std::wstring title, body; bool done = false; double pos = 0; long long due = 0;
    bool deleted = false; long long up = 0, base = 0; bool dirty = true, uploaded = false; long long notified = 0;
    std::string parent;   /* fichier joint : le prompt auquel il appartient */
};
static std::vector<Proj> projs;
static std::vector<Item> items;
static long long syncCursor = 0;
static std::string syncOwner;
static std::wstring dataDir, dataPath, bakPath, tmpPath, photoDir, fileDir;
static bool dirtyFile = false;

static long long nowMs() {
    FILETIME f; GetSystemTimeAsFileTime(&f);
    unsigned long long v = ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime;
    return (long long)(v / 10000ULL - 11644473600000ULL);
}
static std::string newId() {
    GUID g; CoCreateGuid(&g); char s[40];
    snprintf(s, sizeof s, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3,
             g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return s;
}
/* les identifiants servent de noms de fichiers : on refuse tout ce qui n'est pas un UUID */
static bool validId(const std::string &s) {
    if (s.size() != 36) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-')) return false;
    return true;
}
static std::string utf8(const std::wstring &w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, NULL, NULL); return s;
}
static std::wstring wide(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static Proj *findProj(const std::string &id) { for (auto &p : projs) if (p.id == id && !p.deleted) return &p; return NULL; }
static Item *findItem(const std::string &id) { for (auto &i : items) if (i.id == id && !i.deleted) return &i; return NULL; }
static std::wstring photoPath(const std::string &id) { return photoDir + L"\\" + wide(id) + L".jpg"; }
/* nom local d'un fichier joint : l'identifiant, plus une extension nettoyee */
static std::wstring safeExt(const std::wstring &name) {
    size_t dotAt = name.find_last_of(L'.');
    if (dotAt == std::wstring::npos || name.size() - dotAt > 11 || name.size() - dotAt < 2) return L"";
    for (size_t k = dotAt + 1; k < name.size(); k++) { WCHAR c = name[k]; if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9'))) return L""; }
    return name.substr(dotAt);
}
static std::wstring attachPath(const Item &i) { return fileDir + L"\\" + wide(i.id) + safeExt(i.title); }
static std::wstring blobPath(const Item &i) { return i.kind == K_FILE ? attachPath(i) : photoPath(i.id); }
static bool hasBlob(int kind) { return kind == K_PHOTO || kind == K_FILE; }
static bool fileExists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static bool itemBefore(const Item *a, const Item *b) {
    if (a->done != b->done) return !a->done;
    if (a->kind == K_REMINDER) {
        long long x = a->due ? a->due : LLONG_MAX, y = b->due ? b->due : LLONG_MAX;
        if (x != y) return x < y;
    } else if (a->pos != b->pos) return a->pos < b->pos;
    return a->id < b->id;
}
static std::vector<Item *> listItems(const std::string &pid, int kind) {
    std::vector<Item *> v;
    for (auto &i : items) if (!i.deleted && i.pid == pid && i.kind == kind) v.push_back(&i);
    std::sort(v.begin(), v.end(), itemBefore); return v;
}
static std::vector<Proj *> listProjs() {
    std::vector<Proj *> v;
    for (auto &p : projs) if (!p.deleted) v.push_back(&p);
    std::sort(v.begin(), v.end(), [](const Proj *a, const Proj *b) { return a->pos != b->pos ? a->pos < b->pos : a->id < b->id; });
    return v;
}
static std::vector<std::string> buildQueue() {
    std::vector<Item *> v;
    for (auto &i : items) if (!i.deleted && !i.done && i.kind == K_PROMPT && findProj(i.pid)) v.push_back(&i);
    std::sort(v.begin(), v.end(), itemBefore);
    std::vector<std::string> out; for (auto *i : v) out.push_back(i->id); return out;
}

/* --- lecture / ecriture binaire --- */
struct Reader {
    const unsigned char *p, *end; bool ok;
    void raw(void *d, size_t n) { if (!ok || (size_t)(end - p) < n) { ok = false; memset(d, 0, n); return; } memcpy(d, p, n); p += n; }
    unsigned u32() { unsigned v; raw(&v, 4); return v; }
    long long i64() { long long v; raw(&v, 8); return v; }
    double f64() { double v; raw(&v, 8); return v; }
    std::string str() { unsigned n = u32(); if (!ok || (size_t)(end - p) < n) { ok = false; return ""; } std::string s((const char *)p, n); p += n; return s; }
    std::wstring wstr16() { unsigned n = u32(); if (!ok || (size_t)(end - p) / 2 < n) { ok = false; return L""; } std::wstring s(n, 0); if (n) memcpy(&s[0], p, n * 2); p += (size_t)n * 2; return s; }
};
static void put(std::string &o, const void *d, size_t n) { o.append((const char *)d, n); }
static void put32(std::string &o, unsigned v) { put(o, &v, 4); }
static void put64(std::string &o, long long v) { put(o, &v, 8); }
static void putF(std::string &o, double v) { put(o, &v, 8); }
static void putS(std::string &o, const std::string &s) { put32(o, (unsigned)s.size()); o += s; }

static bool parseData(const std::string &buf) {
    Reader r = { (const unsigned char *)buf.data(), (const unsigned char *)buf.data() + buf.size(), true };
    std::vector<Proj> pv; std::vector<Item> iv; long long cur = 0; std::string owner;
    if (buf.size() < 4) return false;
    r.p += 4;
    if (!buf.compare(0, 4, "PBL1")) {   /* notes des versions 1 et 2 : conversion */
        long long now = nowMs();
        r.u32(); unsigned n = r.u32();
        std::vector<std::pair<unsigned, std::string>> map;
        for (unsigned k = 0; k < n && r.ok; k++) {
            unsigned old = r.u32(); Proj p; p.id = newId(); p.name = r.wstr16(); p.color = old % 8; p.pos = (k + 1) * 1024.0; p.up = now;
            map.push_back({ old, p.id }); pv.push_back(p);
        }
        n = r.u32();
        for (unsigned k = 0; k < n && r.ok; k++) {
            r.u32(); unsigned op = r.u32(), done = r.u32(); Item i; i.id = newId(); i.kind = K_PROMPT; i.done = done != 0;
            i.title = r.wstr16(); i.body = r.wstr16(); i.pos = (k + 1) * 1024.0; i.up = now;
            for (auto &m : map) if (m.first == op) i.pid = m.second;
            if (!i.pid.empty()) iv.push_back(i);
        }
    } else if (!buf.compare(0, 4, "PBL2") || !buf.compare(0, 4, "PBL3")) {
        bool v3 = buf[3] == '3';
        cur = r.i64(); owner = r.str();
        unsigned n = r.u32();
        for (unsigned k = 0; k < n && r.ok; k++) {
            Proj p; p.id = r.str(); p.name = wide(r.str()); p.color = r.u32() % 8; p.pos = r.f64();
            unsigned fl = r.u32(); p.deleted = fl & 1; p.dirty = fl & 2; p.up = r.i64(); p.base = r.i64(); pv.push_back(p);
        }
        n = r.u32();
        for (unsigned k = 0; k < n && r.ok; k++) {
            Item i; i.id = r.str(); i.pid = r.str(); i.kind = r.u32() % K_COUNT; i.title = wide(r.str()); i.body = wide(r.str());
            i.pos = r.f64(); i.due = r.i64(); unsigned fl = r.u32();
            i.done = fl & 1; i.deleted = fl & 2; i.dirty = fl & 4; i.uploaded = fl & 8;
            i.up = r.i64(); i.base = r.i64(); i.notified = r.i64();
            if (v3) i.parent = r.str();
            iv.push_back(i);
        }
        if (!v3) cur = 0;   /* on relit tout : l'ancienne version ignorait les fichiers joints */
    } else return false;
    if (!r.ok) return false;
    projs.swap(pv); items.swap(iv); syncCursor = cur; syncOwner = owner;
    return true;
}
static std::string serialize() {
    std::string o = "PBL3"; put64(o, syncCursor); putS(o, syncOwner);
    put32(o, (unsigned)projs.size());
    for (auto &p : projs) { putS(o, p.id); putS(o, utf8(p.name)); put32(o, p.color); putF(o, p.pos); put32(o, (p.deleted ? 1 : 0) | (p.dirty ? 2 : 0)); put64(o, p.up); put64(o, p.base); }
    put32(o, (unsigned)items.size());
    for (auto &i : items) {
        putS(o, i.id); putS(o, i.pid); put32(o, i.kind); putS(o, utf8(i.title)); putS(o, utf8(i.body)); putF(o, i.pos); put64(o, i.due);
        put32(o, (i.done ? 1 : 0) | (i.deleted ? 2 : 0) | (i.dirty ? 4 : 0) | (i.uploaded ? 8 : 0)); put64(o, i.up); put64(o, i.base); put64(o, i.notified); putS(o, i.parent);
    }
    return o;
}
/* 1 = lu, 0 = absent, -1 = illisible */
static int readAll(const std::wstring &path, std::string &out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { DWORD e = GetLastError(); return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : -1; }
    DWORD size = GetFileSize(f, NULL), got = 0; out.assign(size, 0);
    BOOL ok = !size || (ReadFile(f, &out[0], size, &got, NULL) && got == size);
    CloseHandle(f); return ok ? 1 : -1;
}
static bool writeAll(const std::wstring &path, const std::string &data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0; BOOL ok = WriteFile(f, data.data(), (DWORD)data.size(), &w, NULL) && w == data.size() && FlushFileBuffers(f);
    CloseHandle(f); return ok;
}
static bool saveData() {
    if (!dirtyFile) return true;
    if (!writeAll(tmpPath, serialize())) return false;
    if (fileExists(dataPath)) CopyFileW(dataPath.c_str(), bakPath.c_str(), FALSE);
    if (!MoveFileExW(tmpPath.c_str(), dataPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    dirtyFile = false; return true;
}
static bool initStorage() {
    WCHAR base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base))) return false;
    dataDir = std::wstring(base) + L"\\PromptBloc"; CreateDirectoryW(dataDir.c_str(), NULL);
    photoDir = dataDir + L"\\photos"; CreateDirectoryW(photoDir.c_str(), NULL);
    fileDir = dataDir + L"\\fichiers"; CreateDirectoryW(fileDir.c_str(), NULL);
    dataPath = dataDir + L"\\notes.dat"; bakPath = dataDir + L"\\notes.bak"; tmpPath = dataDir + L"\\notes.tmp";
    std::string buf; int r = readAll(dataPath, buf);
    if (r == -1) return false;   /* ne jamais ecraser un fichier qu'on n'a pas pu lire */
    if (r == 1) {
        if (parseData(buf)) {
            if (buf.compare(0, 4, "PBL3")) {   /* copie des anciennes notes avant conversion */
                if (!CopyFileW(dataPath.c_str(), (dataDir + L"\\notes-avant-v4.bak").c_str(), TRUE) && GetLastError() != ERROR_FILE_EXISTS) return false;
                dirtyFile = true;
            }
            return true;
        }
        SYSTEMTIME t; GetLocalTime(&t); WCHAR bad[64];
        wsprintfW(bad, L"\\notes-abime-%04d%02d%02d-%02d%02d%02d.dat", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        if (!MoveFileW(dataPath.c_str(), (dataDir + bad).c_str())) return false;
    }
    std::string bk; int b = readAll(bakPath, bk);
    if (b == -1) return false;
    bool restored = b == 1 && parseData(bk);
    if (restored) dirtyFile = true;
    if (r == 1)
        MessageBoxW(NULL, restored ? L"Le fichier de notes était abîmé : la copie de secours a été restaurée."
                                   : L"Le fichier de notes est abîmé. Il a été mis de côté dans %APPDATA%\\PromptBloc.", L"PromptBloc", MB_ICONWARNING);
    return true;
}
