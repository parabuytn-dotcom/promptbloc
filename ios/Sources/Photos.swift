import SwiftUI
import PhotosUI

struct PhotoGrid: View {
    @EnvironmentObject var store: Store
    let projectId: String
    @State private var picked: [PhotosPickerItem] = []
    @State private var camera = false
    @State private var open: Selection?

    var body: some View {
        let list = store.items(projectId, .photo)
        ScrollView {
            HStack(spacing: 10) {
                PhotosPicker(selection: $picked, maxSelectionCount: 10, matching: .images) {
                    Label("Galerie", systemImage: "photo.on.rectangle").frame(maxWidth: .infinity).padding(.vertical, 6)
                }
                if UIImagePickerController.isSourceTypeAvailable(.camera) {
                    Button { camera = true } label: {
                        Label("Appareil photo", systemImage: "camera").frame(maxWidth: .infinity).padding(.vertical, 6)
                    }
                }
            }
            .buttonStyle(.bordered)
            .padding(.horizontal, 16)
            if list.isEmpty { EmptyHint(icon: "photo", text: "Aucune photo.") }
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 3), spacing: 8) {
                ForEach(list) { it in
                    Button { open = Selection(id: it.id) } label: {
                        Color.clear
                            .aspectRatio(1, contentMode: .fit)
                            .overlay { Thumbnail(url: store.photoURL(it.id)) }
                            .clipShape(RoundedRectangle(cornerRadius: 12))
                            .contentShape(Rectangle())
                    }
                }
            }
            .padding(16)
        }
        .onChange(of: picked) { selection in
            guard !selection.isEmpty else { return }
            picked = []
            Task {
                for s in selection {
                    if let data = try? await s.loadTransferable(type: Data.self), let image = UIImage(data: data) {
                        store.addPhoto(image, to: projectId)
                    } else {
                        store.show("Une photo n'a pas pu être importée")
                    }
                }
            }
        }
        .fullScreenCover(isPresented: $camera) {
            CameraView { image in store.addPhoto(image, to: projectId) }.ignoresSafeArea()
        }
        .sheet(item: $open) { PhotoDetail(itemId: $0.id) }
    }
}

struct Thumbnail: View {
    let url: URL
    @State private var image: UIImage?
    var body: some View {
        ZStack {
            Theme.card
            if let img = image { Image(uiImage: img).resizable().scaledToFill() }
            else { Image(systemName: "icloud.and.arrow.down").foregroundColor(Theme.soft) }
        }
        .task(id: FileManager.default.fileExists(atPath: url.path)) {
            if let full = UIImage(contentsOfFile: url.path) {
                image = await full.byPreparingThumbnail(ofSize: CGSize(width: 360, height: 360 * full.size.height / max(full.size.width, 1)))
            }
        }
    }
}

struct PhotoDetail: View {
    @EnvironmentObject var store: Store
    @Environment(\.dismiss) private var dismiss
    let itemId: String
    @State private var confirming = false

    var body: some View {
        NavigationStack {
            VStack(spacing: 14) {
                if let img = UIImage(contentsOfFile: store.photoURL(itemId).path) {
                    Image(uiImage: img).resizable().scaledToFit().frame(maxHeight: .infinity)
                    ShareLink(item: store.photoURL(itemId)) { Label("Partager", systemImage: "square.and.arrow.up") }
                } else {
                    EmptyHint(icon: "icloud.and.arrow.down", text: "Image pas encore téléchargée.").frame(maxHeight: .infinity)
                }
                TextField("Légende", text: Binding(get: { store.item(itemId)?.title ?? "" },
                                                   set: { v in store.edit(itemId) { $0.title = String(v.prefix(900)) } }))
                    .card()
            }
            .padding(16)
            .background(Theme.bg.ignoresSafeArea())
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(role: .destructive) { confirming = true } label: { Image(systemName: "trash") }
                }
                ToolbarItem(placement: .confirmationAction) { Button("OK") { dismiss() } }
            }
            .confirmationDialog("Supprimer cette photo ?", isPresented: $confirming, titleVisibility: .visible) {
                Button("Supprimer", role: .destructive) { store.delete(itemId); dismiss() }
            }
        }
    }
}

struct CameraView: UIViewControllerRepresentable {
    let onImage: (UIImage) -> Void
    @Environment(\.dismiss) private var dismiss

    func makeUIViewController(context: Context) -> UIImagePickerController {
        let picker = UIImagePickerController()
        picker.sourceType = .camera
        picker.delegate = context.coordinator
        return picker
    }
    func updateUIViewController(_ controller: UIImagePickerController, context: Context) {}
    func makeCoordinator() -> Coordinator { Coordinator(self) }

    final class Coordinator: NSObject, UIImagePickerControllerDelegate, UINavigationControllerDelegate {
        let parent: CameraView
        init(_ parent: CameraView) { self.parent = parent }
        func imagePickerController(_ picker: UIImagePickerController, didFinishPickingMediaWithInfo info: [UIImagePickerController.InfoKey: Any]) {
            if let image = info[.originalImage] as? UIImage { parent.onImage(image) }
            parent.dismiss()
        }
        func imagePickerControllerDidCancel(_ picker: UIImagePickerController) { parent.dismiss() }
    }
}
