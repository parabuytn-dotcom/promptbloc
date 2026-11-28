import SwiftUI
import Network
import Security

enum Config {
    static let url = "https://krpagrssuwwzxcaercea.supabase.co"
    /// Clé publique : les règles de sécurité de la base limitent l'accès aux comptes autorisés.
    static let key = "sb_publishable_gxT0F4zCqUkpbT_Y3jEYuQ_b22-4z67"
}

struct SyncError: LocalizedError {
    let message: String
    var status = 0
    var errorDescription: String? { message }
}

private struct RemoteProject: Codable {
    var id: String, name: String, color: Int, position: Double, deleted: Bool, updated_at: Int64
    var server_at: Int64?
}
private struct RemoteItem: Codable {
    var id: String, project_id: String, kind: String, title: String, body: String
    var done: Bool, position: Double, due_at: Int64, deleted: Bool, updated_at: Int64
    var server_at: Int64?
    var parent_id: String?

    // PostgREST exige les mêmes clés sur toutes les lignes d'un envoi : parent_id part même vide.
    func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(id, forKey: .id)
        try c.encode(project_id, forKey: .project_id)
        try c.encode(kind, forKey: .kind)
        try c.encode(title, forKey: .title)
        try c.encode(body, forKey: .body)
        try c.encode(done, forKey: .done)
        try c.encode(position, forKey: .position)
        try c.encode(due_at, forKey: .due_at)
        try c.encode(deleted, forKey: .deleted)
        try c.encode(updated_at, forKey: .updated_at)
        try c.encode(parent_id, forKey: .parent_id)
    }
    enum CodingKeys: String, CodingKey {
        case id, project_id, kind, title, body, done, position, due_at, deleted, updated_at, server_at, parent_id
    }
}
private struct Session: Decodable {
    struct User: Decodable { let id: String }
    let access_token: String
    let refresh_token: String
    let expires_in: Int
    let user: User
}

enum Keychain {
    private static func query(_ key: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "PromptBloc", kSecAttrAccount as String: key]
    }
    static func set(_ key: String, _ value: String) {
        SecItemDelete(query(key) as CFDictionary)
        var q = query(key)
        q[kSecValueData as String] = Data(value.utf8)
        q[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlock
        SecItemAdd(q as CFDictionary, nil)
    }
    static func get(_ key: String) -> String? {
        var q = query(key)
        q[kSecReturnData as String] = true
        var out: AnyObject?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess, let d = out as? Data else { return nil }
        return String(data: d, encoding: .utf8)
    }
    static func remove(_ key: String) { SecItemDelete(query(key) as CFDictionary) }
}

@MainActor
final class Syncer: ObservableObject {
    @Published var email = UserDefaults.standard.string(forKey: "email") ?? ""
    @Published var signedIn = Keychain.get("refresh") != nil
    @Published var status = ""
    @Published var running = false

    private let store: Store
    private var access = ""
    private var userId = ""
    private var expiry = Date.distantPast
    private var pending: Task<Void, Never>?
    private let monitor = NWPathMonitor()

    init(store: Store) {
        self.store = store
        store.onChange = { [weak self] in self?.soon() }
        monitor.pathUpdateHandler = { [weak self] path in
            if path.status == .satisfied { Task { @MainActor in self?.soon() } }
        }
        monitor.start(queue: DispatchQueue(label: "reseau"))
    }

    func soon() {
        pending?.cancel()
        pending = Task {
            try? await Task.sleep(nanoseconds: 3_000_000_000)
            if !Task.isCancelled { Task { await self.sync() } }
        }
    }

    // MARK: réseau
    private func send(_ method: String, _ path: String, body: Data? = nil, token: String? = nil,
                      headers: [String: String] = [:]) async throws -> Data {
        guard let url = URL(string: Config.url + path) else { throw SyncError(message: "Adresse invalide") }
        var r = URLRequest(url: url)
        r.httpMethod = method
        r.timeoutInterval = 30
        r.httpBody = body
        r.setValue(Config.key, forHTTPHeaderField: "apikey")
        if let t = token { r.setValue("Bearer " + t, forHTTPHeaderField: "Authorization") }
        r.setValue("application/json", forHTTPHeaderField: "Content-Type")
        for (k, v) in headers { r.setValue(v, forHTTPHeaderField: k) }
        let (data, response) = try await URLSession.shared.data(for: r)
        let code = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard (200..<300).contains(code) else { throw SyncError(message: "Erreur du serveur (\(code))", status: code) }
        return data
    }

    private func adopt(_ s: Session) {
        access = s.access_token
        userId = s.user.id
        expiry = Date().addingTimeInterval(Double(s.expires_in - 60))
        Keychain.set("refresh", s.refresh_token)
        signedIn = true
    }

    func signIn(email: String, password: String) async {
        status = "Connexion…"
        do {
            let body = try JSONEncoder().encode(["email": email, "password": password])
            let data = try await send("POST", "/auth/v1/token?grant_type=password", body: body)
            adopt(try JSONDecoder().decode(Session.self, from: data))
            self.email = email
            UserDefaults.standard.set(email, forKey: "email")
            await sync()
        } catch let e as SyncError where e.status == 400 {
            status = "E-mail ou mot de passe incorrect."
        } catch {
            status = "Connexion impossible : \(error.localizedDescription)"
        }
    }

    func signOut() {
        Keychain.remove("refresh")
        access = ""
        expiry = .distantPast
        signedIn = false
        status = ""
    }

    private func ensureSession() async throws {
        if !access.isEmpty && Date() < expiry { return }
        guard let refresh = Keychain.get("refresh") else { throw SyncError(message: "Non connecté") }
        do {
            let body = try JSONEncoder().encode(["refresh_token": refresh])
            let data = try await send("POST", "/auth/v1/token?grant_type=refresh_token", body: body)
            adopt(try JSONDecoder().decode(Session.self, from: data))
        } catch let e as SyncError where e.status == 400 || e.status == 401 {
            signOut()
            throw SyncError(message: "Session expirée, reconnecte-toi.")
        }
    }

    // MARK: synchronisation
    func sync() async {
        guard signedIn, !running else { return }
        running = true
        defer { running = false }
        do {
            try await ensureSession()
            let members = try await send("GET", "/rest/v1/pb_members?select=user_id", token: access)
            if String(data: members, encoding: .utf8) == "[]" {
                status = "Ce compte n'est pas encore autorisé pour PromptBloc."
                return
            }
            if store.data.owner != userId {
                store.data.cursor = 0
                for i in store.data.projects.indices { store.data.projects[i].base = 0; store.data.projects[i].dirty = true }
                for i in store.data.items.indices {
                    store.data.items[i].base = 0
                    store.data.items[i].dirty = true
                    store.data.items[i].uploaded = false
                }
                store.data.owner = userId
            }
            try await pull()
            try await push()
            let missing = await downloadBlobs()
            store.saveNow()
            let time = Date().formatted(date: .omitted, time: .shortened)
            status = missing == 0 ? "Synchronisé à \(time)" : "Synchronisé à \(time), \(missing) fichier(s) en attente"
        } catch is URLError {
            status = "Hors ligne : la synchronisation reprendra avec la connexion."
        } catch {
            status = error.localizedDescription
        }
    }

    private func fetch<T: Decodable>(_ table: String, since: Int64) async throws -> [T] {
        var all: [T] = []
        while true {
            let data = try await send("GET", "/rest/v1/\(table)?select=*&server_at=gt.\(since)&order=server_at.asc,id.asc&limit=500&offset=\(all.count)", token: access)
            let page = try JSONDecoder().decode([T].self, from: data)
            all += page
            if page.count < 500 { return all }
        }
    }

    private func pull() async throws {
        // Marge de 2 minutes pour ne rater aucune écriture simultanée.
        let since = max(0, store.data.cursor - 120_000)
        let projects: [RemoteProject] = try await fetch("pb_projects", since: since)
        let items: [RemoteItem] = try await fetch("pb_items", since: since)
        var cursor = store.data.cursor

        for r in projects {
            cursor = max(cursor, r.server_at ?? 0)
            let remote = Project(id: r.id, name: r.name, color: r.color, position: r.position, deleted: r.deleted,
                                 updatedAt: r.updated_at, base: r.updated_at, dirty: false)
            guard let i = store.data.projects.firstIndex(where: { $0.id == r.id }) else {
                store.data.projects.append(remote)
                continue
            }
            let local = store.data.projects[i]
            if r.updated_at == local.base { continue }
            if !local.dirty || r.updated_at >= local.updatedAt { store.data.projects[i] = remote }
            else { store.data.projects[i].base = r.updated_at }
        }

        for r in items {
            cursor = max(cursor, r.server_at ?? 0)
            guard let kind = Kind(rawValue: r.kind) else { continue }
            var remote = Item(id: r.id, projectId: r.project_id, kind: kind, title: r.title, body: r.body, done: r.done,
                              position: r.position, dueAt: r.due_at, deleted: r.deleted, updatedAt: r.updated_at,
                              base: r.updated_at, dirty: false, uploaded: kind == .photo || kind == .file,
                              parentId: r.parent_id)
            guard let i = store.data.items.firstIndex(where: { $0.id == r.id }) else {
                store.data.items.append(remote)
                continue
            }
            let local = store.data.items[i]
            if r.updated_at == local.base { continue }
            let remoteWins = !local.dirty || r.updated_at >= local.updatedAt
            // Modifié des deux côtés : le texte perdant est gardé dans une copie.
            if local.dirty && !local.hasBlob && !local.deleted && !r.deleted && (local.title != r.title || local.body != r.body) {
                var copy = remoteWins ? local : remote
                copy.id = UUID().uuidString.lowercased()
                copy.title = String((copy.displayTitle + " (copie en conflit)").prefix(900))
                copy.updatedAt = nowMs()
                copy.base = 0
                copy.dirty = true
                store.data.items.append(copy)
            }
            if remoteWins {
                remote.uploaded = remote.uploaded || local.uploaded
                store.data.items[i] = remote
                if remote.deleted { store.removeBlob(local) }
            } else {
                store.data.items[i].base = r.updated_at
            }
        }
        store.data.cursor = cursor
        store.scheduleSave()
    }

    private func upsert<T: Encodable>(_ table: String, _ rows: [T]) async throws {
        _ = try await send("POST", "/rest/v1/\(table)?on_conflict=id", body: try JSONEncoder().encode(rows), token: access,
                           headers: ["Prefer": "resolution=merge-duplicates,return=minimal"])
    }

    private func push() async throws {
        let projects = store.data.projects.filter(\.dirty)
        for start in stride(from: 0, to: projects.count, by: 100) {
            let batch = Array(projects[start..<min(start + 100, projects.count)])
            try await upsert("pb_projects", batch.map {
                RemoteProject(id: $0.id, name: $0.name, color: $0.color, position: $0.position, deleted: $0.deleted, updated_at: $0.updatedAt)
            })
            for sent in batch {
                if let i = store.data.projects.firstIndex(where: { $0.id == sent.id }), store.data.projects[i].updatedAt == sent.updatedAt {
                    store.data.projects[i].dirty = false
                    store.data.projects[i].base = sent.updatedAt
                }
            }
        }

        // Les photos et fichiers partent d'abord, pour que l'autre appareil les trouve.
        let waiting = store.data.items.filter { $0.hasBlob && !$0.uploaded && !$0.deleted }
        for blob in waiting {
            guard let raw = try? Data(contentsOf: store.blobURL(blob)) else { continue }
            _ = try await send("POST", "/storage/v1/object/" + remoteObject(blob), body: raw, token: access,
                               headers: ["Content-Type": blob.kind == .photo ? "image/jpeg" : "application/octet-stream", "x-upsert": "true"])
            if let i = store.data.items.firstIndex(where: { $0.id == blob.id }) { store.data.items[i].uploaded = true }
        }

        let items = store.data.items.filter { $0.dirty && (!$0.hasBlob || $0.uploaded || $0.deleted) }
        for start in stride(from: 0, to: items.count, by: 100) {
            let batch = Array(items[start..<min(start + 100, items.count)])
            try await upsert("pb_items", batch.map {
                RemoteItem(id: $0.id, project_id: $0.projectId, kind: $0.kind.rawValue, title: $0.title, body: $0.body, done: $0.done,
                           position: $0.position, due_at: $0.dueAt, deleted: $0.deleted, updated_at: $0.updatedAt, parent_id: $0.parentId)
            })
            for sent in batch {
                if let i = store.data.items.firstIndex(where: { $0.id == sent.id }), store.data.items[i].updatedAt == sent.updatedAt {
                    store.data.items[i].dirty = false
                    store.data.items[i].base = sent.updatedAt
                }
                if sent.deleted && sent.hasBlob {
                    _ = try? await send("DELETE", "/storage/v1/object/" + remoteObject(sent), token: access,
                                        headers: ["Content-Type": "text/plain"])
                }
            }
        }
    }

    private func remoteObject(_ it: Item) -> String {
        it.kind == .photo ? "pb-photos/\(userId)/\(it.id).jpg" : "pb-files/\(userId)/\(it.id)"
    }

    private func downloadBlobs() async -> Int {
        var missing = 0
        for blob in store.data.items where blob.hasBlob && !blob.deleted {
            if FileManager.default.fileExists(atPath: store.blobURL(blob).path) { continue }
            do {
                let raw = try await send("GET", "/storage/v1/object/authenticated/" + remoteObject(blob), token: access)
                try store.writeBlob(raw, for: blob)
                store.objectWillChange.send()
            } catch { missing += 1 }
        }
        return missing
    }
}
