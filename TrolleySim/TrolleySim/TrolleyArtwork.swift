import SwiftUI

extension LampColor {
    var color: Color {
        let rgb = displayRGB
        return Color(.sRGB, red: rgb.red, green: rgb.green, blue: rgb.blue, opacity: 1)
    }
    // Display exposure is independent of the simulated LED values and slider.
    // A soft shoulder boosts dim LEDs while preserving hue and a true zero.
    var emission: Color { emission(brightness: 1) }

    func emission(brightness: Double) -> Color {
        let rgb = displayRGB
        let peak = max(rgb.red, rgb.green, rgb.blue)
        let gain = peak > 0 ? (1 - exp(-6 * peak)) / peak * brightness : 0
        return Color(.sRGBLinear, red: rgb.red * gain, green: rgb.green * gain, blue: rgb.blue * gain, opacity: 1)
    }
}

/// Coordinates are in the original 1365 × 972 artwork, so masks scale with the photo.
enum TrolleyWindows {
    static let imageSize = CGSize(width: 1365, height: 972)
    static let upper: [CGRect] = (0..<8).map { index in
        CGRect(x: 295 + Double(index) * 99.4, y: 416, width: 82, height: 19)
    }
    static let lower: [CGRect] = {
        var panes: [CGRect] = []
        for index in 0..<8 {
            let x = 311 + Double(index) * 96.8
            panes.append(CGRect(x: x, y: 537, width: 71, height: 36))
            panes.append(CGRect(x: x, y: 587, width: 71, height: 50))
        }
        panes += [CGRect(x: 164, y: 520, width: 27, height: 116),
                  CGRect(x: 211, y: 520, width: 28, height: 116),
                  CGRect(x: 1131, y: 522, width: 25, height: 112),
                  CGRect(x: 1177, y: 522, width: 28, height: 112),
                  CGRect(x: 117, y: 530, width: 17, height: 98),
                  CGRect(x: 1239, y: 530, width: 16, height: 97)]
        return panes
    }()

    static func path(_ panes: [CGRect], in size: CGSize) -> Path {
        var path = Path()
        let transform = CGAffineTransform(scaleX: size.width / imageSize.width, y: size.height / imageSize.height)
        for pane in panes {
            path.addRoundedRect(in: pane, cornerSize: CGSize(width: 2, height: 2), transform: transform)
        }
        return path
    }
}

struct TrolleyArtwork: View {
    let lights: TrolleyLights

    var body: some View {
        GeometryReader { geometry in
            let size = geometry.size
            let windowMask = TrolleyWindows.path(TrolleyWindows.upper + TrolleyWindows.lower, in: size)
            ZStack {
                artwork.opacity(0.64)
                // Broad spill and a tight halo make the recessed strips read as LEDs.
                lightLayer.blur(radius: 10 * size.width / 1365).opacity(0.65)
                lightLayer.blur(radius: 3 * size.width / 1365).opacity(0.7)
                lightLayer
                // Keep the glass texture and printed passengers in front of the light source.
                artwork
                    .blendMode(.multiply)
                    .mask(windowMask.fill(.white))
                    .opacity(0.16)
                directionLamp(at: CGPoint(x: 100, y: 686), color: lights.front, size: size)
                directionLamp(at: CGPoint(x: 1274, y: 686), color: lights.rear, size: size)
            }
            .compositingGroup()
        }
        .aspectRatio(TrolleyWindows.imageSize, contentMode: .fit)
        .accessibilityLabel("Trolley with animated cupola, interior, and direction lights")
    }

    private var artwork: some View {
        Image("Trolley").resizable().interpolation(.high).scaledToFit()
    }

    private var lightLayer: some View {
        Canvas(colorMode: .linear) { context, size in
            drawStrip(lights.upper, panes: TrolleyWindows.upper, from: 294, to: 1074,
                      direction: .up, context: context, size: size)
            drawStrip(lights.lower, panes: TrolleyWindows.lower, from: 112, to: 1256,
                      direction: .down, brightness: 0.8, context: context, size: size)
        }
    }

    private enum ProjectionDirection { case up, down }

    private func drawStrip(_ pixels: [LampColor], panes: [CGRect], from left: Double, to right: Double,
                           direction: ProjectionDirection, brightness: Double = 1,
                           context: GraphicsContext, size: CGSize) {
        guard !pixels.isEmpty else { return }
        var context = context
        let mask = TrolleyWindows.path(panes, in: size)
        context.clip(to: mask)
        context.fill(mask, with: .color(.black))
        let scaleX = size.width / TrolleyWindows.imageSize.width
        let scaleY = size.height / TrolleyWindows.imageSize.height
        let top = panes.map(\.minY).min() ?? 0
        let bottom = panes.map(\.maxY).max() ?? 0
        let pitch = (right - left) / Double(pixels.count)
        let depth = bottom - top
        let sign = direction == .up ? -1.0 : 1.0
        let sourceY = direction == .up ? bottom : top
        let halfWidth = pitch * (direction == .up ? 1.05 : 1.6)

        // Every LED is its own source. Linear additive blending mixes neighboring
        // colors only where their widening cones actually overlap.
        context.blendMode = .plusLighter
        for (index, pixel) in pixels.enumerated() {
            let rgb = pixel.displayRGB
            guard max(rgb.red, rgb.green, rgb.blue) > 0 else { continue }
            let sourceX = left + (Double(index) + 0.5) * pitch
            let source = CGPoint(x: sourceX * scaleX, y: sourceY * scaleY)
            let farY = (sourceY + sign * (depth + 2)) * scaleY
            let emission = pixel.emission(brightness: brightness)
            let radius = hypot(halfWidth * scaleX, (depth + 2) * scaleY) * 1.25

            // The diffuser scatters light sideways around each emitter before
            // the directional beam spreads out. Neighboring halos meet at the
            // strip, filling the otherwise unlit wedges between cone tips.
            context.drawLayer { scatter in
                scatter.blendMode = .plusLighter
                scatter.translateBy(x: source.x, y: source.y)
                scatter.scaleBy(x: pitch * 1.1 * scaleX,
                                y: max(depth * 0.85, pitch * 0.7) * scaleY)
                scatter.fill(Path(ellipseIn: CGRect(x: -1, y: -1, width: 2, height: 2)),
                             with: .radialGradient(Gradient(stops: [
                                .init(color: emission.opacity(0.38), location: 0),
                                .init(color: emission.opacity(0.3), location: 0.35),
                                .init(color: emission.opacity(0.13), location: 0.7),
                                .init(color: .clear, location: 1)
                             ]), center: .zero, startRadius: 0, endRadius: 1))
            }
            context.drawLayer { beam in
                beam.blendMode = .plusLighter
                beam.addFilter(.blur(radius: pitch * 0.09 * scaleX))
                // Nested fans feather the sides rather than drawing hard triangles.
                // Reserve part of the light for the broad diffuser halo above.
                for feather in 0..<10 {
                    let spread = halfWidth * (0.28 + 0.72 * Double(feather) / 9) * scaleX
                    let sourceHalfWidth = pitch * 0.2 * scaleX
                    var cone = Path()
                    cone.move(to: CGPoint(x: source.x - sourceHalfWidth, y: source.y))
                    cone.addLine(to: CGPoint(x: source.x - spread, y: farY))
                    cone.addQuadCurve(to: CGPoint(x: source.x + spread, y: farY),
                                      control: CGPoint(x: source.x, y: farY + sign * 3 * scaleY))
                    cone.addLine(to: CGPoint(x: source.x + sourceHalfWidth, y: source.y))
                    cone.closeSubpath()
                    beam.fill(cone, with: .radialGradient(Gradient(stops: [
                        .init(color: emission.opacity(0.075), location: 0),
                        .init(color: emission.opacity(0.065), location: 0.25),
                        .init(color: emission.opacity(0.038), location: 0.8),
                        .init(color: .clear, location: 1)
                    ]), center: source, startRadius: 0, endRadius: radius))
                }
                let emitter = CGRect(x: source.x - pitch * 0.11 * scaleX,
                                     y: source.y - 1.5 * scaleY,
                                     width: pitch * 0.22 * scaleX, height: 3 * scaleY)
                beam.fill(Path(ellipseIn: emitter), with: .color(emission.opacity(0.15)))
            }
        }
    }

    private func directionLamp(at point: CGPoint, color: LampColor, size: CGSize) -> some View {
        let scale = size.width / TrolleyWindows.imageSize.width
        return ZStack {
            Circle().fill(color.emission).blur(radius: 10 * scale).frame(width: 38 * scale, height: 38 * scale)
            Circle().fill(color.emission).blur(radius: 3 * scale).frame(width: 18 * scale, height: 18 * scale)
            Circle().fill(color.emission).frame(width: 11 * scale, height: 11 * scale)
                .overlay(Circle().strokeBorder(.white.opacity(0.15), lineWidth: scale))
        }
        .position(x: point.x * scale, y: point.y * size.height / TrolleyWindows.imageSize.height)
    }
}
