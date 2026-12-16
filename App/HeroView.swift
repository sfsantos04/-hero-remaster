import UIKit
import SwiftUI
import QuartzCore

/// Desenha o frame moderno gerado pelo renderer C (RGBA 1080x1920) e alimenta
/// o nucleo (teclado/joystick por toque). Porte do H.E.R.O. rodando o ROM.
final class HeroView: UIView {
    private var hero = Hero()
    private var renderer = Renderer()
    private let W = 1080, H = 1920
    private var scratch: UnsafeMutablePointer<UInt8>?
    private var outBuf: UnsafeMutablePointer<UInt8>?
    private var assetBufs: [(UnsafeMutableRawPointer, Int)] = []
    private var link: CADisplayLink?
    private var frames = 0
    private var romLoaded = false
    private var joy = CGPoint.zero
    private var fireHeld = false
    private var joyTouch: UITouch?
    private var fireTouch: UITouch?
    private var userTouched = false
    private var label = UILabel()
    private let imgLayer = CALayer()

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .black
        layer.addSublayer(imgLayer)
        imgLayer.magnificationFilter = .linear
        label.numberOfLines = 0
        label.textAlignment = .center
        label.textColor = .white
        label.font = .systemFont(ofSize: 16, weight: .medium)
        addSubview(label)
        loadROM()
    }

    required init?(coder: NSCoder) { fatalError() }

    override func layoutSubviews() {
        super.layoutSubviews()
        imgLayer.frame = bounds
        label.frame = bounds.insetBy(dx: 24, dy: 120)
    }

    private func setupEngine() {
        let bytes = renderer_scratch_bytes(Int32(W), Int32(H))
        scratch = UnsafeMutablePointer<UInt8>.allocate(capacity: bytes)
        outBuf = UnsafeMutablePointer<UInt8>.allocate(capacity: W * H * 4)
        renderer_init(&renderer, Int32(W), Int32(H), scratch)
        let n = Int(hero_art_count())
        for i in 0..<n {
            guard let name = hero_art_name(Int32(i)) else { continue }
            let nm = String(cString: name)
            let url = Bundle.main.url(forResource: nm, withExtension: "rgba")
            guard let u = url, let data = try? Data(contentsOf: u) else { continue }
            let w = Int(hero_art_w(Int32(i))), h = Int(hero_art_h(Int32(i)))
            guard data.count == w * h * 4 else { continue }
            let buf = UnsafeMutableRawPointer.allocate(byteCount: data.count, alignment: 1)
            data.copyBytes(to: buf.assumingMemoryBound(to: UInt8.self), count: data.count)
            assetBufs.append((buf, data.count))
            let slot = renderer_asset_slot(&renderer)
            renderer_bind_asset(&renderer, slot, name, buf.assumingMemoryBound(to: UInt8.self), Int32(w), Int32(h))
        }
    }

    private func loadROM() {
        var url = Bundle.main.url(forResource: "hero", withExtension: "a26")
        if url == nil {
            let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            url = docs.appendingPathComponent("hero.a26")
        }
        guard let u = url, let data = try? Data(contentsOf: u), data.count == 8192 else {
            label.text = "Coloque o ROM H.E.R.O. (hero.a26, 8192 bytes) na pasta do app (Arquivos > HERO) e reabra o app."
            return
        }
        let start = Date()
        setupEngine()
        data.withUnsafeBytes { (raw: UnsafeRawBufferPointer) in
            if let base = raw.bindMemory(to: UInt8.self).baseAddress {
                hero_init(&hero, base)
            }
        }
        romLoaded = true
        label.text = nil
        frames = 0
        link?.invalidate()
        link = CADisplayLink(target: self, selector: #selector(tick))
        link?.preferredFramesPerSecond = 60
        link?.add(to: .main, forMode: .common)
        NSLog("HERO: engine pronto em %.0f ms", Date().timeIntervalSince(start) * 1000)
    }

    @objc private func tick() {
        guard romLoaded else { return }
        applyInput()
        hero_run_frame(&hero)
        if let out = outBuf {
            renderer_frame(&renderer, &hero, out)
            present(out)
        }
        frames += 1
        if frames == 400 {
            NSLog("HERO: f=%d pc=%04X power=%d lives=%d", frames, Int(hero.pc), Int(hero_peek(&hero, 0xAB)), Int(hero_peek(&hero, 0xB3)))
        }
    }

    private func present(_ out: UnsafeMutablePointer<UInt8>) {
        let provider = CGDataProvider(dataInfo: nil, data: UnsafeRawPointer(out), size: W * H * 4) { _, _, _ in }
        guard let provider = provider,
              let cg = CGImage(width: W, height: H, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: W * 4,
                               space: CGColorSpaceCreateDeviceRGB(),
                               bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                               provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { return }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        imgLayer.contents = cg
        CATransaction.commit()
    }

    private func applyInput() {
        hero.swchb = 0x3F
        hero.swcha = 0xFF
        hero.inpt4 = 0x80
        if userTouched {
            if joy.x > 0.35 { hero.swcha &= ~0x80 }   // direita
            if joy.x < -0.35 { hero.swcha &= ~0x40 }  // esquerda
            if joy.y > 0.35 { hero.swcha &= ~0x20 }   // baixo
            if joy.y < -0.35 { hero.swcha &= ~0x10 }  // cima
            if fireHeld { hero.inpt4 = 0x00 }
        } else {
            // piloto automatico (captura no simulador): segura "cima" para
            // entrar no jogo, depois alterna direcao e dispara
            if frames >= 15 && frames < 230 { hero.swcha &= ~0x10 }
            if frames >= 250 {
                let ph = (frames / 45) % 4
                if ph == 0 { hero.swcha &= ~0x80 }
                if ph == 1 { hero.swcha &= ~0x10 }
                if ph == 2 { hero.swcha &= ~0x40 }
                if frames % 30 < 8 { hero.inpt4 = 0x00 }
            }
        }
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        userTouched = true
        for t in touches {
            let p = t.location(in: self)
            if p.x < bounds.width * 0.55 && joyTouch == nil {
                joyTouch = t
                joy = .zero
            } else if fireTouch == nil {
                fireTouch = t
                fireHeld = true
            }
        }
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        for t in touches where t === joyTouch {
            let p = t.location(in: self)
            let cx = bounds.width * 0.28, cy = bounds.height * 0.60, r = bounds.width * 0.16
            joy = CGPoint(x: max(-1, min(1, (p.x - cx) / r)), y: max(-1, min(1, (p.y - cy) / r)))
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        finish(touches)
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        finish(touches)
    }

    private func finish(_ touches: Set<UITouch>) {
        for t in touches {
            if t === joyTouch { joyTouch = nil; joy = .zero }
            if t === fireTouch { fireTouch = nil; fireHeld = false }
        }
    }
}

struct HeroCanvasView: UIViewRepresentable {
    func makeUIView(context: Context) -> HeroView { HeroView(frame: .zero) }
    func updateUIView(_ uiView: HeroView, context: Context) {}
}
