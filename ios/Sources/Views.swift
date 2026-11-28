import SwiftUI
import UserNotifications

struct RootView: View {
    @EnvironmentObject var store: Store

    var body: some View {
        TabView {
            ProjectsView().tabItem { Label("Projets", systemImage: "square.grid.2x2") }
            PrioritiesView().tabItem { Label("Priorités", systemImage: "list.number") }
            ToolsView().tabItem { Label("Outils", systemImage: "wand.and.stars") }
            SyncView().tabItem { Label("Synchro", systemImage: "arrow.triangle.2.circlepath") }
        }
        .overlay(alignment: .top) {
            if !store.toast.isEmpty {
                Text(store.toast)
                    .font(.subheadline.weight(.semibold))
                    .padding(.horizontal, 18).padding(.vertical, 10)
                    .background(Theme.card, in: Capsule())
                    .overlay(Capsule().stroke(Theme.green.opacity(0.6)))
                    .padding(.top, 6)
                    .allowsHitTesting(false)
            }
        }
        .animation(.spring(), value: store.toast)
    }
}

extension View {
    func card() -> some View {
        padding(16)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(Theme.card, in: RoundedRectangle(cornerRadius: 16))
            .overlay(RoundedRectangle(cornerRadius: 16).stroke(Theme.line))
    }
    func plainRow() -> some View {
        listRowBackground(Color.clear)
            .listRowSeparator(.hidden)
            .listRowInsets(EdgeInsets(top: 5, leading: 16, bottom: 5, trailing: 16))
    }
    func screen() -> some View {
        scrollContentBackground(.hidden).background(Theme.bg.ignoresSafeArea())
    }
}

struct EmptyHint: View {
    let icon: String
    let text: String
    var body: some View {
        VStack(spacing: 14) {
            Image(systemName: icon).font(.system(size: 30))
                .frame(width: 70, height: 70)
                .background(Theme.gradient.opacity(0.25), in: RoundedRectangle(cornerRadius: 20))
            Text(text).font(.subheadline).foregroundColor(Theme.soft).multilineTextAlignment(.center)
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, 50)
    }
}

// MARK: - Projets

struct ProjectsView: View {
    @EnvironmentObject var store: Store
    @EnvironmentObject var syncer: Syncer
    @State private var adding = false
    @State private var name = ""
    @State private var renaming: Project?
    @State private var removing: Project?

    var body: some View {
        NavigationStack {
            List {
                if store.projects.isEmpty {
                    EmptyHint(icon: "plus", text: "Crée ton premier projet avec le bouton +.").plainRow()
                }
                ForEach(store.projects) { p in
                    ZStack {
                        NavigationLink(value: p.id) { EmptyView() }.opacity(0)
                        ProjectCard(project: p)
                    }
                    .plainRow()
                    .swipeActions(allowsFullSwipe: false) {
                        Button { removing = p } label: { Label("Supprimer", systemImage: "trash") }.tint(.red)
                        Button { name = p.name; renaming = p } label: { Label("Renommer", systemImage: "pencil") }.tint(.indigo)
                    }
                }
            }
            .listStyle(.plain)
            .screen()
            .refreshable { await syncer.sync() }
            .navigationTitle("PromptBloc")
            .navigationDestination(for: String.self) { ProjectView(projectId: $0) }
            .toolbar {
                Button { name = ""; adding = true } label: { Image(systemName: "plus.circle.fill").font(.title2) }
            }
            .alert("Nouveau projet", isPresented: $adding) {
                TextField("Nom du projet", text: $name)
                Button("Annuler", role: .cancel) {}
                Button("Créer") { store.addProject(name) }
            }
            .alert("Renommer le projet", isPresented: Binding(get: { renaming != nil }, set: { if !$0 { renaming = nil } })) {
                TextField("Nom du projet", text: $name)
                Button("Annuler", role: .cancel) {}
                Button("Renommer") {
                    let clean = name.trimmingCharacters(in: .whitespacesAndNewlines)
                    if let p = renaming, !clean.isEmpty { store.editProject(p.id) { $0.name = String(clean.prefix(100)) } }
                }
            }
            .confirmationDialog("Supprimer ce projet et tout son contenu ?",
                                isPresented: Binding(get: { removing != nil }, set: { if !$0 { removing = nil } }),
                                titleVisibility: .visible) {
                Button("Supprimer définitivement", role: .destructive) {
                    if let p = removing { store.deleteProject(p.id) }
                }
            }
        }
    }
}

struct ProjectCard: View {
    @EnvironmentObject var store: Store
    let project: Project

    var body: some View {
        HStack(spacing: 14) {
            Text(String(project.name.prefix(1)).uppercased())
                .font(.title3.bold())
                .frame(width: 46, height: 46)
                .background(Theme.color(project.color).opacity(0.85), in: RoundedRectangle(cornerRadius: 13))
            VStack(alignment: .leading, spacing: 5) {
                Text(project.name).font(.headline).lineLimit(1)
                HStack(spacing: 12) {
                    count(.prompt); count(.feature); count(.bad); count(.reminder)
                }
                .font(.caption).foregroundColor(Theme.soft)
            }
            Spacer()
            Image(systemName: "chevron.right").foregroundColor(Theme.soft)
        }
        .card()
    }

    private func count(_ k: Kind) -> some View {
        HStack(spacing: 3) {
            Image(systemName: k.icon)
            Text("\(store.items(project.id, k).filter { !$0.done }.count)")
        }
    }
}

struct Selection: Identifiable { let id: String }

struct ProjectView: View {
    @EnvironmentObject var store: Store
    @EnvironmentObject var syncer: Syncer
    let projectId: String
    @State private var kind: Kind = .prompt
    @State private var open: Selection?

    var body: some View {
        VStack(spacing: 0) {
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(Kind.sections) { k in
                        Button { kind = k } label: {
                            Label(k.label, systemImage: k.icon)
                                .font(.subheadline.weight(.semibold))
                                .foregroundColor(kind == k ? .white : Theme.soft)
                                .padding(.horizontal, 14).padding(.vertical, 9)
                                .background {
                                    if kind == k { Capsule().fill(Theme.gradient) } else { Capsule().fill(Theme.card) }
                                }
                        }
                    }
                }
                .padding(.horizontal, 16).padding(.vertical, 10)
            }
            if kind == .photo {
                PhotoGrid(projectId: projectId)
            } else if kind == .bad {
                FixList(projectId: projectId)
            } else {
                itemList
            }
        }
        .background(Theme.bg.ignoresSafeArea())
        .navigationTitle(store.project(projectId)?.name ?? "")
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            if kind != .photo {
                Button {
                    let id = store.addItem(projectId, kind)
                    // Les points à corriger s'écrivent directement dans la liste.
                    if kind != .bad { open = Selection(id: id) }
                } label: {
                    Image(systemName: "plus.circle.fill").font(.title2)
                }
            }
        }
        .sheet(item: $open) { ItemEditor(itemId: $0.id) }
    }

    private var itemList: some View {
        let list = store.items(projectId, kind)
        return List {
            if list.isEmpty { EmptyHint(icon: kind.icon, text: "Rien ici pour l'instant.\nAjoute un élément avec le bouton +.").plainRow() }
            ForEach(list) { it in
                Button { open = Selection(id: it.id) } label: { ItemCard(item: it) }
                    .buttonStyle(.plain)
                    .plainRow()
                    .swipeActions(edge: .leading) {
                        Button { store.edit(it.id) { $0.done.toggle() } } label: {
                            Label(it.done ? "À refaire" : "Terminé", systemImage: it.done ? "arrow.uturn.left" : "checkmark")
                        }.tint(.green)
                    }
                    .swipeActions(allowsFullSwipe: false) {
                        Button { store.delete(it.id) } label: { Label("Supprimer", systemImage: "trash") }.tint(.red)
                        if !it.body.isEmpty {
                            Button { store.copy(it.body) } label: { Label("Copier", systemImage: "doc.on.doc") }.tint(.indigo)
                        }
                    }
            }
        }
        .listStyle(.plain)
        .scrollContentBackground(.hidden)
        .refreshable { await syncer.sync() }
    }
}

struct ItemCard: View {
    let item: Item
    var body: some View {
        VStack(alignment: .leading, spacing: 7) {
            HStack(spacing: 8) {
                if item.done { Image(systemName: "checkmark.circle.fill").foregroundColor(Theme.green) }
                Text(item.displayTitle).font(.headline).lineLimit(1).opacity(item.done ? 0.5 : 1)
            }
            if !item.body.isEmpty {
                Text(item.body).font(.subheadline).foregroundColor(Theme.soft).lineLimit(2).opacity(item.done ? 0.5 : 1)
            }
            if let due = item.due {
                Label(due.formatted(date: .abbreviated, time: .shortened), systemImage: "bell.fill")
                    .font(.caption)
                    .foregroundColor(!item.done && due < Date() ? .red : Theme.a1)
            }
        }
        .card()
    }
}

struct ItemEditor: View {
    @EnvironmentObject var store: Store
    @Environment(\.dismiss) private var dismiss
    let itemId: String
    @State private var confirming = false

    var body: some View {
        NavigationStack {
            if let it = store.item(itemId) {
                VStack(spacing: 12) {
                    TextField("Titre", text: text(\.title, limit: 900), axis: .vertical)
                        .font(.title3.bold())
                        .card()
                    if it.kind == .reminder { reminder(it) }
                    TextEditor(text: text(\.body, limit: 900_000))
                        .font(it.kind == .prompt ? .system(.body, design: .monospaced) : .body)
                        .scrollContentBackground(.hidden)
                        .padding(10)
                        .background(Theme.card, in: RoundedRectangle(cornerRadius: 16))
                    if it.kind == .prompt { AttachmentList(promptId: itemId) }
                    HStack(spacing: 10) {
                        Button { store.edit(itemId) { $0.done.toggle() } } label: {
                            Label(it.done ? "À refaire" : "Terminé", systemImage: it.done ? "arrow.uturn.left" : "checkmark")
                                .frame(maxWidth: .infinity).padding(.vertical, 6)
                        }
                        .buttonStyle(.bordered).tint(Theme.green)
                        Button { store.copy(it.body) } label: {
                            Label("Copier", systemImage: "doc.on.doc").font(.headline)
                                .frame(maxWidth: .infinity).padding(.vertical, 13)
                                .background(Theme.gradient, in: RoundedRectangle(cornerRadius: 12))
                                .foregroundColor(.white)
                        }
                        .disabled(it.body.isEmpty)
                    }
                }
                .padding(16)
                .background(Theme.bg.ignoresSafeArea())
                .navigationTitle(it.kind.label)
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .cancellationAction) {
                        Button(role: .destructive) { confirming = true } label: { Image(systemName: "trash") }
                    }
                    ToolbarItem(placement: .confirmationAction) { Button("OK") { dismiss() } }
                }
                .confirmationDialog("Supprimer cet élément ?", isPresented: $confirming, titleVisibility: .visible) {
                    Button("Supprimer", role: .destructive) { store.delete(itemId); dismiss() }
                }
            } else {
                Text("Cet élément a été supprimé.").toolbar { Button("OK") { dismiss() } }
            }
        }
        .onDisappear {
            // Un élément laissé entièrement vide est retiré.
            if let it = store.item(itemId), it.title.isEmpty, it.body.isEmpty, it.dueAt == 0, store.attachments(itemId).isEmpty { store.delete(itemId) }
        }
    }

    private func text(_ path: WritableKeyPath<Item, String>, limit: Int) -> Binding<String> {
        Binding(get: { store.item(itemId)?[keyPath: path] ?? "" },
                set: { value in store.edit(itemId) { $0[keyPath: path] = String(value.prefix(limit)) } })
    }

    @ViewBuilder private func reminder(_ it: Item) -> some View {
        VStack(alignment: .leading) {
            Toggle("Me le rappeler", isOn: Binding(get: { it.dueAt > 0 }, set: { on in
                if on { UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound]) { _, _ in
                    Task { @MainActor in store.scheduleReminders() }
                } }
                store.edit(itemId) { $0.dueAt = on ? nowMs() + 3_600_000 : 0 }
            }))
            if it.dueAt > 0 {
                DatePicker("Quand", selection: Binding(get: { it.due ?? Date() }, set: { date in
                    store.edit(itemId) { $0.dueAt = Int64(date.timeIntervalSince1970 / 60) * 60_000 }
                }))
            }
        }
        .card()
    }
}

// MARK: - Priorités

struct PrioritiesView: View {
    @EnvironmentObject var store: Store
    @EnvironmentObject var syncer: Syncer
    @State private var open: Selection?

    var body: some View {
        let queue = store.queue
        NavigationStack {
            List {
                if queue.isEmpty { EmptyHint(icon: "checkmark", text: "Aucun prompt à faire.").plainRow() }
                ForEach(Array(queue.enumerated()), id: \.element.id) { index, it in
                    Button { open = Selection(id: it.id) } label: { row(index + 1, it) }
                        .buttonStyle(.plain)
                        .plainRow()
                        .swipeActions(edge: .leading) {
                            Button { store.edit(it.id) { $0.done = true } } label: { Label("Terminé", systemImage: "checkmark") }.tint(.green)
                        }
                        .swipeActions {
                            Button { store.copy(it.body) } label: { Label("Copier", systemImage: "doc.on.doc") }.tint(.indigo)
                        }
                }
                .onMove { store.moveQueue(from: $0, to: $1) }
            }
            .listStyle(.plain)
            .screen()
            .refreshable { await syncer.sync() }
            .navigationTitle("Priorités")
            .toolbar { EditButton() }
            .sheet(item: $open) { ItemEditor(itemId: $0.id) }
        }
    }

    private func row(_ rank: Int, _ it: Item) -> some View {
        let p = store.project(it.projectId)
        return HStack(spacing: 13) {
            Text("\(rank)")
                .font(.headline)
                .frame(width: 38, height: 38)
                .background {
                    if rank == 1 { RoundedRectangle(cornerRadius: 12).fill(Theme.gradient) }
                    else { RoundedRectangle(cornerRadius: 12).fill(rank <= 3 ? Theme.a2.opacity(0.3) : Theme.line) }
                }
            VStack(alignment: .leading, spacing: 5) {
                Text(it.displayTitle).font(.headline).lineLimit(1)
                Text(p?.name ?? "")
                    .font(.caption.bold()).lineLimit(1)
                    .foregroundColor(Theme.color(p?.color ?? 0))
                    .padding(.horizontal, 9).padding(.vertical, 3)
                    .background(Theme.color(p?.color ?? 0).opacity(0.16), in: Capsule())
            }
        }
        .card()
    }
}

// MARK: - Synchronisation

struct SyncView: View {
    @EnvironmentObject var syncer: Syncer
    @State private var email = ""
    @State private var password = ""

    var body: some View {
        NavigationStack {
            Form {
                if syncer.signedIn {
                    Section("Compte") {
                        Text(syncer.email)
                        Button(syncer.running ? "Synchronisation…" : "Synchroniser maintenant") { Task { await syncer.sync() } }
                            .disabled(syncer.running)
                        Button("Se déconnecter", role: .destructive) { syncer.signOut() }
                    }
                } else {
                    Section("Connexion") {
                        TextField("E-mail", text: $email)
                            .keyboardType(.emailAddress).textInputAutocapitalization(.never).autocorrectionDisabled()
                        SecureField("Mot de passe", text: $password)
                        Button("Se connecter") {
                            let mail = email.trimmingCharacters(in: .whitespaces)
                            let secret = password
                            Task { await syncer.signIn(email: mail, password: secret); if syncer.signedIn { password = "" } }
                        }
                        .disabled(email.isEmpty || password.isEmpty)
                    }
                }
                if !syncer.status.isEmpty { Section("État") { Text(syncer.status) } }
                Section {
                    Text("Tes notes restent disponibles hors ligne. Elles se synchronisent quand l'application est ouverte et qu'il y a du réseau.")
                        .font(.footnote).foregroundColor(Theme.soft)
                }
            }
            .screen()
            .navigationTitle("Synchro")
            .onAppear { if email.isEmpty { email = syncer.email } }
        }
    }
}
