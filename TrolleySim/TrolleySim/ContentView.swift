import SwiftUI
#if os(iOS)
import UIKit
#elseif os(macOS)
import AppKit
#endif

struct ContentView: View {
    @State private var trolley = TrolleySimulation()
    @State private var audio = TrolleyAudio()
    @State private var speedDetent = SpeedDetent()
    @Environment(\.scenePhase) private var scenePhase

    var body: some View {
        GeometryReader { geometry in
            if geometry.size.width >= 900 {
                HStack(spacing: 0) {
                    stage.padding(28).frame(maxWidth: .infinity, maxHeight: .infinity)
                    ScrollView { controls.padding(24) }
                        .frame(width: 330)
                        .background(Color(white: 0.065))
                        .overlay(alignment: .leading) { Rectangle().fill(.white.opacity(0.09)).frame(width: 1) }
                }
            } else {
                ScrollView {
                    VStack(spacing: 16) {
                        stage.padding(.horizontal, 20).padding(.top, 16)
                        controls.padding(20).background(Color(white: 0.065), in: RoundedRectangle(cornerRadius: 20))
                    }
                    .padding(.horizontal, 12).padding(.bottom, 16)
                }
            }
        }
        .background(.black)
        .foregroundStyle(.white)
        .preferredColorScheme(.dark)
        .tint(.cyan)
        .task {
            var previous = ContinuousClock.now
            while !Task.isCancelled {
                let now = ContinuousClock.now
                let duration = previous.duration(to: now)
                let delta = Double(duration.components.seconds) + Double(duration.components.attoseconds) / 1e18
                previous = now
                let levels = audio.levels
                trolley.advance(by: delta, spectrum: levels.spectrum, energy: levels.energy)
                audio.synchronize(with: trolley)
                try? await Task.sleep(for: .milliseconds(33))
            }
        }
        .onChange(of: scenePhase) { _, phase in
            if phase != .active { trolley.saveSettings() }
        }
    }

    private var stage: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 5) {
                    Text("ElectroTrolley").font(.system(.title, design: .rounded, weight: .semibold))
                    Text("SIMULATOR").font(.caption2.weight(.semibold)).tracking(3).foregroundStyle(.secondary)
                }
                Spacer(minLength: 8)
                Label("Local", systemImage: "circle.fill")
                    .font(.caption).foregroundStyle(.cyan)
            }
            Spacer(minLength: 0)
            TrolleyArtwork(lights: trolley.lights)
            Spacer(minLength: 0)
            HStack {
                Circle().fill(trolley.theme.accent.color).frame(width: 7, height: 7)
                Text(trolley.theme.name).fontWeight(.medium)
                Spacer()
                Text(trolley.motionLabel).foregroundStyle(.secondary)
            }
            .font(.callout)
            virtualTrack
            HStack {
                Text(trolley.automatic ? "Auto · \(trolley.tripPasses)/\(trolley.tripTarget) magnet passes" : "Manual")
                Spacer()
                Text("Motor \(Int(abs(trolley.motorSpeed).rounded()))% PWM").monospacedDigit()
            }
            .font(.caption).foregroundStyle(.secondary)
            if let issue = audio.issue { Text(issue).font(.caption).foregroundStyle(.orange) }
        }
        .accessibilityElement(children: .contain)
    }

    private var virtualTrack: some View {
        GeometryReader { geometry in
            ZStack(alignment: .leading) {
                Capsule().fill(.white.opacity(0.1)).frame(height: 2)
                Capsule().fill(.cyan.opacity(0.8)).frame(width: 3, height: 10)
                Circle().fill(.white).frame(width: 6, height: 6)
                    .offset(x: trolley.trackPosition * max(0, geometry.size.width - 6))
            }
            .frame(maxHeight: .infinity)
        }
        .frame(height: 12)
        .accessibilityLabel("Virtual track, \(trolley.magnetPasses) magnet passes")
        .help("The cyan marker is the track magnet. A lap takes about 8 seconds at full motor PWM.")
    }

    private var controls: some View {
        VStack(alignment: .leading, spacing: 24) {
            VStack(alignment: .leading, spacing: 12) {
                Text("Themes").font(.headline)
                LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 8) {
                    ForEach(SimulatorTheme.displayOrder) { theme in
                        Button { trolley.set(.theme, to: theme.rawValue) } label: {
                            HStack(spacing: 7) {
                                Circle().fill(theme.accent.color).frame(width: 6, height: 6)
                                Text(theme.name).font(.callout)
                                Spacer(minLength: 0)
                                if trolley.theme == theme {
                                    Image(systemName: "checkmark").font(.caption.weight(.bold))
                                }
                            }
                            .foregroundStyle(trolley.theme == theme ? .white : .white.opacity(0.65))
                            .padding(.horizontal, 10).padding(.vertical, 11)
                            .background(trolley.theme == theme ? Color.white.opacity(0.12) : Color.white.opacity(0.035),
                                        in: RoundedRectangle(cornerRadius: 9))
                            .overlay(RoundedRectangle(cornerRadius: 9)
                                .strokeBorder(trolley.theme == theme ? .cyan.opacity(0.5) : .clear))
                            .contentShape(RoundedRectangle(cornerRadius: 9))
                        }
                        .buttonStyle(.plain)
                        .accessibilityAddTraits(trolley.theme == theme ? .isSelected : [])
                    }
                }
            }
            Divider()
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 8) {
                    speedButtons
                    Spacer(minLength: 0)
                    autoControl
                }
                VStack(alignment: .trailing, spacing: 14) {
                    speedButtons.frame(maxWidth: .infinity, alignment: .leading)
                    autoControl
                }
            }
            VStack(spacing: 5) {
                HStack {
                    Label("Speed", systemImage: "speedometer")
                    Spacer()
                    Text(speedLabel).foregroundStyle(.secondary).monospacedDigit()
                }
                .font(.callout)
                Slider(value: Binding(get: { Double(trolley.speed) }, set: { value in
                    let next = speedDetent.apply(value)
                    if next == 0 && trolley.speed != 0 { selectionFeedback() }
                    trolley.set(.speed, to: next)
                }), in: -100...100, step: 1) { editing in
                    if editing { speedDetent = SpeedDetent(); _ = speedDetent.apply(Double(trolley.speed)) }
                }
                .overlay(alignment: .center) {
                    Rectangle().fill(.secondary.opacity(0.6)).frame(width: 1, height: 7)
                        .offset(y: 12).allowsHitTesting(false)
                }
                .accessibilityLabel("Speed").accessibilityValue(speedLabel)
                HStack { Text("−100%"); Spacer(); Text("0%"); Spacer(); Text("100%") }
                    .font(.caption2).foregroundStyle(.secondary)
            }
            percentageSlider("Lighting", symbol: "lightbulb.fill", setting: .lighting)
            percentageSlider("Volume", symbol: "speaker.wave.2.fill", setting: .volume)
        }
    }

    private var speedButtons: some View {
        HStack(spacing: 8) {
            Button { setManualSpeed(-5) } label: {
                Image(systemName: "play.fill")
                    .scaleEffect(x: -1, y: 1)
                    .frame(width: 20)
            }
            .accessibilityLabel("Reverse")
            .accessibilityHint("Sets reverse speed to 5 percent and turns off Auto")
            .help("Reverse")
            Button { setManualSpeed(0) } label: {
                Image(systemName: "stop.fill").frame(width: 20)
            }
            .accessibilityLabel("Stop")
            .accessibilityHint("Stops the trolley and turns off Auto")
            .help("Stop")
            Button { setManualSpeed(5) } label: {
                Image(systemName: "play.fill").frame(width: 20)
            }
            .accessibilityLabel("Forward")
            .accessibilityHint("Sets forward speed to 5 percent and turns off Auto")
            .help("Forward")
        }
        .buttonStyle(MotionButtonStyle())
        .fixedSize()
    }

    private var autoControl: some View {
        Toggle("Auto", isOn: Binding(get: { trolley.automatic }, set: { trolley.set(.auto, to: $0 ? 1 : 0) }))
            .toggleStyle(.switch).fixedSize()
    }

    private func setManualSpeed(_ value: Int) {
        speedDetent = SpeedDetent()
        trolley.set(.speed, to: value)
        selectionFeedback()
    }

    private var speedLabel: String {
        if trolley.speed == 0 { return "0% · Stop" }
        return trolley.speed < 0 ? "\(trolley.speed)% · Reverse" : "+\(trolley.speed)% · Forward"
    }

    private func percentageSlider(_ title: String, symbol: String, setting: TrolleyProtocol.Setting) -> some View {
        VStack(spacing: 5) {
            HStack {
                Label(title, systemImage: symbol)
                Spacer()
                Text("\(trolley.value(for: setting))%")
                    .monospacedDigit().foregroundStyle(.secondary)
            }
            .font(.callout)
            Slider(value: Binding(get: { Double(trolley.value(for: setting)) },
                                  set: { trolley.set(setting, to: Int($0.rounded())) }), in: 0...100, step: 1)
                .accessibilityLabel(title)
        }
    }

    private func selectionFeedback() {
        #if os(iOS)
        UISelectionFeedbackGenerator().selectionChanged()
        #elseif os(macOS)
        NSHapticFeedbackManager.defaultPerformer.perform(.alignment, performanceTime: .now)
        #endif
    }
}

#Preview {
    ContentView().frame(width: 1180, height: 760)
}
