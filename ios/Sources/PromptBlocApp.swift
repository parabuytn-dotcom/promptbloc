import SwiftUI
import UserNotifications

final class NotificationDelegate: NSObject, UNUserNotificationCenterDelegate {
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification) async -> UNNotificationPresentationOptions {
        [.banner, .sound]
    }
}

@main
struct PromptBlocApp: App {
    @StateObject private var store: Store
    @StateObject private var syncer: Syncer
    @Environment(\.scenePhase) private var phase
    private let notifications = NotificationDelegate()
    private let ticker = Timer.publish(every: 60, on: .main, in: .common).autoconnect()

    init() {
        let s = Store()
        _store = StateObject(wrappedValue: s)
        _syncer = StateObject(wrappedValue: Syncer(store: s))
        UNUserNotificationCenter.current().delegate = notifications
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(store)
                .environmentObject(syncer)
                .preferredColorScheme(.dark)
                .tint(Theme.a1)
                .onReceive(ticker) { _ in
                    if phase == .active { Task { await syncer.sync() } }
                }
        }
        .onChange(of: phase) { newPhase in
            if newPhase == .active { Task { await syncer.sync() } }
            else { store.saveNow() }
        }
    }
}
