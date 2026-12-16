import SwiftUI

@main
struct HeroApp: App {
    var body: some Scene {
        WindowGroup {
            HeroCanvasView()
                .ignoresSafeArea()
                .background(Color.black)
                .preferredColorScheme(.dark)
                .statusBarHidden(true)
                .onOpenURL { url in HeroROM.shared.open(url) }
        }
    }
}
