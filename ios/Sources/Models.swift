import SwiftUI

struct Project: Identifiable, Codable, Equatable {
    var id: String
    var name: String
    var color: Int
    var position: Double
    var deleted = false
    var updatedAt: Int64
    /// Version (updated_at) sur laquelle le serveur et ce téléphone sont d'accord.
    var base: Int64 = 0
    var dirty = true
}

struct Item: Identifiable, Codable, Equatable {
    var id: String
    var projectId: String
    var kind: Kind
    var title = ""
    var body = ""
    var done = false
    var position: Double
    var dueAt: Int64 = 0
    var deleted = false
    var updatedAt: Int64
    var base: Int64 = 0
    var dirty = true
    var uploaded = false
    /// Fichier joint : le prompt auquel il appartient. Optionnel pour relire les anciennes notes.
    var parentId: String?

    var hasBlob: Bool { kind == .photo || kind == .file }

    var displayTitle: String {
        if !title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { return title }
        let first = body.split(whereSeparator: \.isNewline).first.map(String.init) ?? ""
        return first.isEmpty ? "Sans titre" : first
    }
    var due: Date? { dueAt > 0 ? Date(timeIntervalSince1970: Double(dueAt) / 1000) : nil }
}

enum Kind: String, Codable, CaseIterable, Identifiable {
    case prompt, feature, good, bad, photo, reminder, note, file
    /// Les fichiers joints ne forment pas une section.
    static var sections: [Kind] { allCases.filter { $0 != .file } }
    var id: String { rawValue }
    var label: String {
        switch self {
        case .prompt: return "Prompts"
        case .feature: return "Fonctionnalités"
        case .good: return "Points forts"
        case .bad: return "À corriger"
        case .photo: return "Photos"
        case .reminder: return "Rappels"
        case .note: return "Notes"
        case .file: return "Fichiers"
        }
    }
    var icon: String {
        switch self {
        case .prompt: return "terminal"
        case .feature: return "sparkles"
        case .good: return "hand.thumbsup"
        case .bad: return "wrench.and.screwdriver"
        case .photo: return "photo"
        case .reminder: return "bell"
        case .note: return "note.text"
        case .file: return "paperclip"
        }
    }
}

enum Theme {
    static func rgb(_ h: UInt) -> Color {
        Color(red: Double((h >> 16) & 255) / 255, green: Double((h >> 8) & 255) / 255, blue: Double(h & 255) / 255)
    }
    static let bg = rgb(0x15161D)
    static let card = rgb(0x1F212C)
    static let line = rgb(0x2C2F3D)
    static let soft = rgb(0xA9ADC1)
    static let green = rgb(0x3DD68C)
    static let a1 = rgb(0xFF8A5C)
    static let a2 = rgb(0xA855F7)
    static let gradient = LinearGradient(colors: [a1, a2], startPoint: .topLeading, endPoint: .bottomTrailing)
    static let palette: [Color] = [0xFF8A5C, 0x8B7CFF, 0x38BDF8, 0x3DD68C, 0xF472B6, 0xFACC15, 0x2DD4BF, 0xF87171].map { rgb($0) }
    static func color(_ i: Int) -> Color { palette[((i % 8) + 8) % 8] }
}

func nowMs() -> Int64 { Int64(Date().timeIntervalSince1970 * 1000) }
