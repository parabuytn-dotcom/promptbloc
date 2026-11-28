import SwiftUI
import PhotosUI
import UniformTypeIdentifiers

// MARK: - Points à corriger, tous sur une seule page

struct FixList: View {
    @EnvironmentObject var store: Store
    @EnvironmentObject var syncer: Syncer
    let projectId: String
    @FocusState private var focus: String?

    var body: some View {
        let list = store.items(projectId, .bad)
        List {
            if list.isEmpty { EmptyHint(icon: Kind.bad.icon, text: "Rien à corriger.\nAjoute un point avec le bouton +.").plainRow() }
            ForEach(list) { it in
                HStack(alignment: .top, spacing: 12) {
                    Button { store.edit(it.id) { $0.done.toggle() } } label: {
                        Image(systemName: it.done ? "checkmark.circle.fill" : "circle")
                            .font(.title2).foregroundColor(it.done ? Theme.green : Theme.soft)
                    }
                    .buttonStyle(.borderless)
                    VStack(alignment: .leading, spacing: 6) {
                        TextField("Point à corriger", text: text(it.id, \.title, limit: 900), axis: .vertical)
                            .font(.headline)
                            .focused($focus, equals: it.id)
                        TextField("Ajouter des détails…", text: text(it.id, \.body, limit: 900_000), axis: .vertical)
                            .font(.subheadline).foregroundColor(Theme.soft)
                    }
                    .opacity(it.done ? 0.5 : 1)
                }
                .card()
                .plainRow()
                .swipeActions(allowsFullSwipe: false) {
                    Button { store.delete(it.id) } label: { Label("Supprimer", systemImage: "trash") }.tint(.red)
                }
            }
        }
        .listStyle(.plain)
        .scrollContentBackground(.hidden)
        .scrollDismissesKeyboard(.interactively)
        .refreshable { await syncer.sync() }
        .toolbar {
            ToolbarItemGroup(placement: .keyboard) {
                Spacer()
                Button("OK") { focus = nil }
            }
        }
        .onChange(of: list.map(\.id)) { [old = list.map(\.id)] ids in
            // Le curseur se place dans le point qu'on vient de créer.
            if ids.count == old.count + 1, let added = ids.first(where: { !old.contains($0) }),
               let it = store.item(added), it.title.isEmpty, it.body.isEmpty {
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { focus = added }
            }
        }
        .onDisappear {
            for it in store.items(projectId, .bad) where it.title.isEmpty && it.body.isEmpty { store.delete(it.id) }
        }
    }

    private func text(_ id: String, _ path: WritableKeyPath<Item, String>, limit: Int) -> Binding<String> {
        Binding(get: { store.item(id)?[keyPath: path] ?? "" },
                set: { value in store.edit(id) { $0[keyPath: path] = String(value.prefix(limit)) } })
    }
}

// MARK: - Fichiers joints à un prompt

struct AttachmentList: View {
    @EnvironmentObject var store: Store
    let promptId: String
    @State private var importing = false
    @State private var pickingPhoto = false
    @State private var photo: PhotosPickerItem?
    @State private var removing: Item?

    var body: some View {
        let files = store.attachments(promptId)
        VStack(alignment: .leading, spacing: 8) {
            if !files.isEmpty {
                ScrollView {
                    VStack(spacing: 6) { ForEach(files) { row($0) } }
                }
                .frame(height: min(CGFloat(files.count) * 40, 124))
            }
            Menu {
                Button { importing = true } label: { Label("Depuis Fichiers", systemImage: "folder") }
                Button { pickingPhoto = true } label: { Label("Depuis les photos", systemImage: "photo") }
            } label: {
                Label("Joindre un fichier", systemImage: "paperclip").frame(maxWidth: .infinity).padding(.vertical, 4)
            }
            .buttonStyle(.bordered)
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.item], allowsMultipleSelection: true) { result in
            if case .success(let urls) = result { for url in urls { store.attach(from: url, to: promptId) } }
        }
        .photosPicker(isPresented: $pickingPhoto, selection: $photo, matching: .images)
        .onChange(of: photo) { choice in
            guard let choice else { return }
            photo = nil
            Task {
                if let raw = try? await choice.loadTransferable(type: Data.self),
                   let jpeg = UIImage(data: raw).flatMap({ resized($0, maxSide: 2000).jpegData(compressionQuality: 0.82) }) {
                    store.attach(jpeg, named: "photo-\(nowMs()).jpg", to: promptId)
                } else {
                    store.show("Cette photo n'a pas pu être importée")
                }
            }
        }
        .confirmationDialog("Retirer ce fichier ?", isPresented: Binding(get: { removing != nil }, set: { if !$0 { removing = nil } }),
                            titleVisibility: .visible) {
            Button("Retirer", role: .destructive) { if let f = removing { store.delete(f.id) } }
        }
    }

    private func row(_ file: Item) -> some View {
        let url = store.fileURL(file)
        return HStack(spacing: 10) {
            Image(systemName: "doc")
            Text(file.title).font(.subheadline).lineLimit(1).truncationMode(.middle)
            Spacer()
            if FileManager.default.fileExists(atPath: url.path) {
                ShareLink(item: url) { Image(systemName: "square.and.arrow.up") }
            } else {
                Image(systemName: "icloud.and.arrow.down").foregroundColor(Theme.soft)
            }
            Button { removing = file } label: { Image(systemName: "xmark.circle.fill").foregroundColor(Theme.soft) }
        }
        .buttonStyle(.borderless)
        .padding(.horizontal, 12).frame(height: 34)
        .background(Theme.card, in: RoundedRectangle(cornerRadius: 10))
    }
}
