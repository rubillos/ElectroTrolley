import SwiftUI

@main struct MyApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
                #if os(macOS)
                .frame(minWidth: 700, minHeight: 650)
                #endif
        }
        .defaultSize(width: 1180, height: 780)
    }
}
