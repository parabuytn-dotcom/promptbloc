import SwiftUI
import UserNotifications

@MainActor
final class Store: ObservableObject {
    struct Snapshot: Codable {
        var projects: [Project] = []
        var items: [Item] = []
        var cursor: Int64 = 0
        var owner = ""
        var version: Int?
    }

    @Published var data = Snapshot()
    @Published var toast = ""

    var onChange: (() -> Void)?
    private var saveTask: Task<Void, Never>?
    private var canSave = true

    private let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    private var file: URL { folder.appendingPathComponent("notes.json") }
    var photoFolder: URL { folder.appendingPathComponent("photos", isDirectory: true) }

    var fileFolder: URL { folder.appendingPathComponent("fichiers", isDirectory: true) }

    init() {
        try? FileManager.default.createDirectory(at: photoFolder, withIntermediateDirectories: true)
        defer {
            // L'ancienne version ignorait les fichiers joints : on relit tout une fois.
            if data.version != 2 { data.cursor = 0; data.version = 2 }
        }
        guard FileManager.default.fileExists(atPath: file.path) else { return }
        do {
            let raw = try Data(contentsOf: file)
            do {
                data = try JSONDecoder().decode(Snapshot.self, from: raw)
            } catch {
                // Fichier abîmé : on le met de côté au lieu de l'écraser.
                try FileManager.default.moveItem(at: file, to: folder.appendingPathComponent("notes-abime-\(nowMs()).json"))
                toast = "Fichier de notes abîmé : il a été mis de côté."
            }
        } catch {
            canSave = false
            toast = "Impossible de lire tes notes. Redémarre l'application."
        }
    }

    // MARK: lecture
    var projects: [Project] { data.projects.filter { !$0.deleted }.sorted { ($0.position, $0.id) < ($1.position, $1.id) } }
    func project(_ id: String) -> Project? { data.projects.first { $0.id == id && !$0.deleted } }
    func item(_ id: String) -> Item? { data.items.first { $0.id == id && !$0.deleted } }

    func items(_ projectId: String, _ kind: Kind) -> [Item] {
        let list = data.items.filter { !$0.deleted && $0.projectId == projectId && $0.kind == kind }
        if kind == .reminder {
            return list.sorted { a, b in
                if a.done != b.done { return !a.done }
                let x = a.dueAt == 0 ? Int64.max : a.dueAt, y = b.dueAt == 0 ? Int64.max : b.dueAt
                return (x, a.id) < (y, b.id)
            }
        }
        return list.sorted { a, b in
            if a.done != b.done { return !a.done }
            return (a.position, a.id) < (b.position, b.id)
        }
    }

    /// File des priorités : tous les prompts à faire, tous projets confondus.
    var queue: [Item] {
        let alive = Set(data.projects.filter { !$0.deleted }.map(\.id))
        return data.items.filter { !$0.deleted && !$0.done && $0.kind == .prompt && alive.contains($0.projectId) }
            .sorted { ($0.position, $0.id) < ($1.position, $1.id) }
    }

    // MARK: modifications
    func addProject(_ name: String) {
        let clean = String(name.trimmingCharacters(in: .whitespacesAndNewlines).prefix(100))
        guard !clean.isEmpty else { return }
        let used = projects.map { (($0.color % 8) + 8) % 8 }
        let color = (0..<8).min { a, b in used.filter { $0 == a }.count < used.filter { $0 == b }.count } ?? 0
        data.projects.append(Project(id: UUID().uuidString.lowercased(), name: clean, color: color,
                                     position: (projects.map(\.position).max() ?? 0) + 1024, updatedAt: nowMs()))
        changed()
    }

    func editProject(_ id: String, _ edit: (inout Project) -> Void) {
        guard let i = data.projects.firstIndex(where: { $0.id == id }) else { return }
        var p = data.projects[i]
        edit(&p)
        guard p != data.projects[i] else { return }
        // Toujours plus récent que la version précédente, même si l'horloge retarde.
        p.updatedAt = max(nowMs(), p.updatedAt + 1)
        p.dirty = true
        data.projects[i] = p
        changed()
    }

    func deleteProject(_ id: String) {
        for it in data.items where it.projectId == id && !it.deleted { delete(it.id) }
        editProject(id) { $0.deleted = true }
    }

    @discardableResult
    func addItem(_ projectId: String, _ kind: Kind, id: String = UUID().uuidString.lowercased()) -> String {
        let last = data.items.filter { !$0.deleted && $0.kind == kind }.map(\.position).max() ?? 0
        data.items.append(Item(id: id, projectId: projectId, kind: kind, position: last + 1024, updatedAt: nowMs()))
        changed()
        return id
    }

    func edit(_ id: String, _ change: (inout Item) -> Void) {
        guard let i = data.items.firstIndex(where: { $0.id == id }) else { return }
        var it = data.items[i]
        change(&it)
        guard it != data.items[i] else { return }
        it.updatedAt = max(nowMs(), it.updatedAt + 1)
        it.dirty = true
        data.items[i] = it
        changed()
    }

    func delete(_ id: String) {
        for child in data.items where child.parentId == id && !child.deleted { delete(child.id) }
        if let it = item(id) { removeBlob(it) }
        edit(id) { $0.deleted = true }
    }

    // MARK: fichiers joints
    static let maxAttachment = 10 * 1024 * 1024

    func fileURL(_ it: Item) -> URL {
        var name = it.title.components(separatedBy: CharacterSet(charactersIn: "/\\:\0")).joined(separator: "_")
        if name.isEmpty || name == "." || name == ".." { name = "fichier" }
        while name.utf8.count > 200 { name.removeFirst() }
        return fileFolder.appendingPathComponent(it.id, isDirectory: true).appendingPathComponent(name)
    }
    func blobURL(_ it: Item) -> URL { it.kind == .file ? fileURL(it) : photoURL(it.id) }
    func removeBlob(_ it: Item) {
        guard it.hasBlob else { return }
        try? FileManager.default.removeItem(at: it.kind == .file ? fileURL(it).deletingLastPathComponent() : photoURL(it.id))
    }
    func writeBlob(_ raw: Data, for it: Item) throws {
        let url = blobURL(it)
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try raw.write(to: url, options: .atomic)
    }
    func attachments(_ promptId: String) -> [Item] {
        data.items.filter { !$0.deleted && $0.kind == .file && $0.parentId == promptId }.sorted { ($0.position, $0.id) < ($1.position, $1.id) }
    }
    func attach(_ raw: Data, named name: String, to promptId: String) {
        guard let owner = item(promptId) else { return }
        guard raw.count <= Store.maxAttachment else { show("Fichier trop gros : 10 Mo au maximum"); return }
        let last = data.items.filter { !$0.deleted && $0.kind == .file }.map(\.position).max() ?? 0
        var it = Item(id: UUID().uuidString.lowercased(), projectId: owner.projectId, kind: .file,
                      position: last + 1024, updatedAt: nowMs())
        it.title = String(name.suffix(200))
        it.parentId = promptId
        do { try writeBlob(raw, for: it) } catch { show("Impossible d'enregistrer le fichier"); return }
        data.items.append(it)
        changed()
    }
    func attach(from url: URL, to promptId: String) {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        let size = (try? url.resourceValues(forKeys: [.fileSizeKey]))?.fileSize ?? 0
        guard size <= Store.maxAttachment else { show("Fichier trop gros : 10 Mo au maximum"); return }
        guard let raw = try? Data(contentsOf: url) else { show("Impossible de lire ce fichier"); return }
        attach(raw, named: url.lastPathComponent, to: promptId)
    }

    func addText(_ text: String, to projectId: String, as kind: Kind) {
        let id = addItem(projectId, kind)
        edit(id) { $0.body = String(text.prefix(900_000)) }
        show((kind == .note ? "Note ajoutée à " : "Prompt ajouté à ") + (project(projectId)?.name ?? ""))
    }

    func moveQueue(from: IndexSet, to: Int) {
        var order = queue
        guard let source = from.first else { return }
        let movedId = order[source].id
        order.move(fromOffsets: from, toOffset: to)
        guard let at = order.firstIndex(where: { $0.id == movedId }) else { return }
        let before = at > 0 ? order[at - 1].position : nil
        let after = at < order.count - 1 ? order[at + 1].position : nil
        var target: Double?
        switch (before, after) {
        case let (b?, a?): if a - b > 0.001 { target = (a + b) / 2 }
        case let (b?, nil): target = b + 1024
        case let (nil, a?): target = a - 1024
        default: return
        }
        if let t = target {
            edit(movedId) { $0.position = t }
        } else {
            for (n, it) in order.enumerated() { edit(it.id) { $0.position = Double(n + 1) * 1024 } }
        }
    }

    // MARK: photos
    func photoURL(_ id: String) -> URL { photoFolder.appendingPathComponent(id + ".jpg") }

    func addPhoto(_ image: UIImage, to projectId: String) {
        let longest = max(image.size.width, image.size.height) * image.scale
        let ratio = min(1, 2000 / max(longest, 1))
        let size = CGSize(width: image.size.width * image.scale * ratio, height: image.size.height * image.scale * ratio)
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        let small = UIGraphicsImageRenderer(size: size, format: format).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
        guard let jpeg = small.jpegData(compressionQuality: 0.8) else { return }
        let id = UUID().uuidString.lowercased()
        do { try jpeg.write(to: photoURL(id), options: .atomic) } catch { show("Impossible d'enregistrer la photo"); return }
        addItem(projectId, .photo, id: id)
    }

    // MARK: divers
    func copy(_ text: String) {
        UIPasteboard.general.string = text
        UIImpactFeedbackGenerator(style: .light).impactOccurred()
        show("Prompt copié")
    }

    func show(_ message: String) {
        toast = message
        Task {
            try? await Task.sleep(nanoseconds: 2_500_000_000)
            if toast == message { toast = "" }
        }
    }

    func changed() {
        scheduleSave()
        onChange?()
    }

    func scheduleSave() {
        saveTask?.cancel()
        saveTask = Task {
            try? await Task.sleep(nanoseconds: 500_000_000)
            if !Task.isCancelled { saveNow() }
        }
    }

    func saveNow() {
        guard canSave else { return }
        do { try JSONEncoder().encode(data).write(to: file, options: .atomic) }
        catch { show("Échec de l'enregistrement") }
        scheduleReminders()
    }

    func scheduleReminders() {
        let center = UNUserNotificationCenter.current()
        let now = nowMs()
        let upcoming = data.items.filter { $0.kind == .reminder && !$0.deleted && !$0.done && $0.dueAt > now }
            .sorted { $0.dueAt < $1.dueAt }.prefix(60)
        let requests = upcoming.compactMap { it -> UNNotificationRequest? in
            guard let date = it.due else { return nil }
            let content = UNMutableNotificationContent()
            content.title = it.displayTitle
            content.body = project(it.projectId)?.name ?? "PromptBloc"
            content.sound = .default
            let parts = Calendar.current.dateComponents([.year, .month, .day, .hour, .minute, .second], from: date)
            return UNNotificationRequest(identifier: it.id, content: content,
                                         trigger: UNCalendarNotificationTrigger(dateMatching: parts, repeats: false))
        }
        center.removeAllPendingNotificationRequests()
        for r in requests { center.add(r) }
    }
}
