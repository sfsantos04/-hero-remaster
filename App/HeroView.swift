import UIKit
import SwiftUI
import QuartzCore

/// Recebe o ROM aberto pelo botao "Abrir" do Arquivos (onOpenURL): copia para
/// Documents/hero.a26 e avisa a view para reiniciar o motor.
final class HeroROM {
    static let shared = HeroROM()
    var onLoad: (() -> Void)?
    func open(_ url: URL) {
        let sc = url.startAccessingSecurityScopedResource()
        defer { if sc { url.stopAccessingSecurityScopedResource() } }
        guard let d = try? Data(contentsOf: url), d.count == 8192 else { return }
        let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        let dst = docs.appendingPathComponent("hero.a26")
        try? d.write(to: dst, options: .atomic)
        DispatchQueue.main.async { self.onLoad?() }
    }
}

/// Desenha o frame moderno gerado pelo renderer C (RGBA 1080x1920) e alimenta
/// o nucleo (joystick/toque). O jogo roda o cartucho original (H.E.R.O.).
final class HeroView: UIView {
    private let W = 1080, H = 1920
    private var app: OpaquePointer?
    private var assetBufs: [UnsafeMutableRawPointer] = []
    private var link: CADisplayLink?
    private var frames = 0
    private var romLoaded = false
    private var joy = CGPoint.zero
    private var joyOrigin: CGPoint?
    private var kick = 0
    private var fireHeld = false
    private var joyTouch: UITouch?
    private var fireTouch: UITouch?
    private var userTouched = false
    private let label = UILabel()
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
        boot()
    }

    required init?(coder: NSCoder) { fatalError() }

    override func layoutSubviews() {
        super.layoutSubviews()
        imgLayer.frame = bounds
        label.frame = bounds.insetBy(dx: 24, dy: 120)
    }

    private func boot() {
        link?.invalidate()
        link = nil
        romLoaded = false
        HeroROM.shared.onLoad = { [weak self] in self?.boot() }
        guard let a = heroapp_create(Int32(W), Int32(H)) else {
            label.text = "Falha ao criar o motor."
            return
        }
        app = a
        let n = Int(heroapp_art_count())
        for i in 0..<n {
            guard let cname = heroapp_art_name(Int32(i)) else { continue }
            let nm = String(cString: cname)
            guard let u = Bundle.main.url(forResource: nm, withExtension: "rgba"),
                  let data = try? Data(contentsOf: u) else { continue }
            let w = Int(heroapp_art_w(Int32(i))), h = Int(heroapp_art_h(Int32(i)))
            guard data.count == w * h * 4 else { continue }
            let buf = UnsafeMutableRawPointer.allocate(byteCount: data.count, alignment: 1)
            data.copyBytes(to: buf.assumingMemoryBound(to: UInt8.self), count: data.count)
            assetBufs.append(buf)
            _ = heroapp_bind_art(a, Int32(i), buf.assumingMemoryBound(to: UInt8.self))
        }
        var rom: Data? = nil
        if let u = Bundle.main.url(forResource: "hero", withExtension: "a26"),
           let d = try? Data(contentsOf: u), d.count == 8192 {
            rom = d
        }
        var seen: [String] = []
        if rom == nil {
            let fm = FileManager.default
            let docs = fm.urls(for: .documentDirectory, in: .userDomainMask)[0]
            if let items = try? fm.contentsOfDirectory(at: docs, includingPropertiesForKeys: nil) {
                for u in items {
                    var sz = 0
                    if let d = try? Data(contentsOf: u) { sz = d.count }
                    seen.append("\(u.lastPathComponent) (\(sz) bytes)")
                    if u.pathExtension.lowercased() == "a26", let d = try? Data(contentsOf: u), d.count == 8192 {
                        rom = d
                    }
                }
            }
        }
        guard let rom = rom else {
            let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            label.text = "ROM nao encontrado (.a26 com 8192 bytes).\nPasta: \(docs.path)\nArquivos vistos: \(seen.isEmpty ? "nenhum" : seen.joined(separator: ", "))"
            label.font = .systemFont(ofSize: 11)
            return
        }
        rom.withUnsafeBytes { raw in
            if let base = raw.bindMemory(to: UInt8.self).baseAddress {
                _ = heroapp_start(a, base)
            }
        }
        romLoaded = true
        label.text = nil
        link?.invalidate()
        link = CADisplayLink(target: self, selector: #selector(tick))
        link?.preferredFramesPerSecond = 60
        link?.add(to: .main, forMode: .common)
    }

    @objc private func tick() {
        guard romLoaded, let a = app else { return }
        var swchb = 0x3F, swcha = 0xFF, inpt4 = 0x80
        if userTouched {
            if kick > 0 {
                kick -= 1
                swcha &= ~0x10          // segura "cima" para sair do attract e entrar no jogo
            } else {
                if joy.x > 0.35 { swcha &= ~0x80 }
                if joy.x < -0.35 { swcha &= ~0x40 }
                if joy.y > 0.35 { swcha &= ~0x20 }
                if joy.y < -0.35 { swcha &= ~0x10 }
            }
            if fireHeld { inpt4 = 0x00 }
        } else {
            // piloto automatico ate o primeiro toque (captura no simulador)
            if frames >= 15 && frames < 230 { swcha &= ~0x10 }
            if frames >= 250 {
                let ph = (frames / 45) % 4
                if ph == 0 { swcha &= ~0x80 }
                if ph == 1 { swcha &= ~0x10 }
                if ph == 2 { swcha &= ~0x40 }
                if frames % 30 < 8 { inpt4 = 0x00 }
            }
        }
        heroapp_input(a, Int32(swchb), Int32(swcha), Int32(inpt4))
        heroapp_frame(a)
        frames += 1
        if let px = heroapp_pixels(a) {
            present(px)
        }
    }

    private func present(_ out: UnsafePointer<UInt8>) {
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

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        userTouched = true
        for t in touches {
            let p = t.location(in: self)
            if p.x < bounds.width * 0.55 && joyTouch == nil {
                joyTouch = t
                joy = .zero
                joyOrigin = p
                if kick == 0 { kick = 130 }
            } else if fireTouch == nil {
                fireTouch = t
                fireHeld = true
            }
        }
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        for t in touches where t === joyTouch {
            let p = t.location(in: self)
            let o = joyOrigin ?? p
            let r = bounds.width * 0.09
            joy = CGPoint(x: max(-1, min(1, (p.x - o.x) / r)), y: max(-1, min(1, (p.y - o.y) / r)))
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { finish(touches) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { finish(touches) }

    private func finish(_ touches: Set<UITouch>) {
        for t in touches {
            if t === joyTouch { joyTouch = nil; joy = .zero; joyOrigin = nil }
            if t === fireTouch { fireTouch = nil; fireHeld = false }
        }
    }
}

struct HeroCanvasView: UIViewRepresentable {
    func makeUIView(context: Context) -> HeroView { HeroView(frame: .zero) }
    func updateUIView(_ uiView: HeroView, context: Context) {}
}
