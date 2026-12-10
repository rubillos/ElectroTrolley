import SwiftUI

struct MotionButtonStyle: PrimitiveButtonStyle {
    private let scale: CGFloat = 1.5

    func makeBody(configuration: Configuration) -> some View {
        MotionButtonLayout(scale: scale) {
            Button(role: configuration.role, action: configuration.trigger) {
                configuration.label.scaleEffect(1 / scale)
            }
            .buttonStyle(.bordered)
            .scaleEffect(scale)
        }
    }
}

private struct MotionButtonLayout: Layout {
    let scale: CGFloat

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        let size = subviews.first?.sizeThatFits(.unspecified) ?? .zero
        return CGSize(width: size.width * scale, height: size.height * scale)
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        subviews.first?.place(at: CGPoint(x: bounds.midX, y: bounds.midY), anchor: .center, proposal: .unspecified)
    }
}
