import SwiftUI
import UIKit

struct ContentView: View {
    @StateObject private var trolley = TrolleyBluetooth()
    @State private var speedDrag: Double?
    @State private var lightingDrag: Double?
    @State private var volumeDrag: Double?
    @State private var showingSettings = false

    var body: some View {
        NavigationStack {
            Group {
                if trolley.ready {
                    List {
                        Section("Themes") {
                            ForEach(trolley.themes) { theme in
                                Button {
                                    trolley.set(.theme, to: Int(theme.id))
                                } label: {
                                    HStack {
                                        Text(theme.name).foregroundStyle(.primary)
                                        Spacer()
                                        if trolley.value(for: .theme) == Int(theme.id) {
                                            Image(systemName: "checkmark.circle.fill")
                                                .foregroundStyle(.tint)
                                        }
                                    }
                                    .contentShape(Rectangle())
                                }
                                .accessibilityAddTraits(trolley.value(for: .theme) == Int(theme.id) ? .isSelected : [])
                            }
                        }
                    }
                    .listStyle(.insetGrouped)
                    .safeAreaInset(edge: .bottom, spacing: 0) { controls }
                } else {
                    VStack(spacing: 16) {
                        Image(systemName: "tram.fill")
                            .font(.system(size: 52))
                            .foregroundStyle(.tint)
                        Text("Finding your trolley")
                            .font(.title2.bold())
                        Text(trolley.status)
                            .foregroundStyle(.secondary)
                            .multilineTextAlignment(.center)
                        if trolley.searching { ProgressView() }
                    }
                    .padding(24)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
            .navigationTitle("ElectroTrolley")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                if trolley.ready {
                    ToolbarItem(placement: .topBarLeading) {
                        Button("Settings", systemImage: "gearshape") { showingSettings = true }
                            .labelStyle(.iconOnly)
                    }
                    ToolbarItem(placement: .topBarTrailing) {
                        Label("Connected", systemImage: "circle.fill")
                            .font(.caption)
                            .foregroundStyle(.green)
                            .labelStyle(.iconOnly)
                    }
                }
            }
            .sheet(isPresented: $showingSettings) {
                MotorSettingsView(trolley: trolley)
            }
            .overlay(alignment: .bottom) {
                if let message = trolley.message {
                    Text(message.text)
                        .font(.callout)
                        .foregroundStyle(.white)
                        .multilineTextAlignment(.center)
                        .frame(maxWidth: .infinity, alignment: .center)
                        .padding()
                        .background(.red, in: RoundedRectangle(cornerRadius: 12))
                        .padding(.horizontal, 16)
                        .padding(.bottom, 12)
                        .transition(.opacity)
                        .accessibilityAddTraits(.updatesFrequently)
                }
            }
            .animation(.easeOut(duration: 0.3), value: trolley.message?.id)
            .onChange(of: trolley.ready) { _, ready in
                if !ready {
                    showingSettings = false
                    speedDrag = nil; lightingDrag = nil; volumeDrag = nil
                }
            }
        }
    }

    private var controls: some View {
        VStack(spacing: 14) {
            ViewThatFits(in: .horizontal) {
                HStack {
                    speedButtons
                    Spacer(minLength: 16)
                    autoControl
                }
                VStack(alignment: .trailing, spacing: 14) {
                    speedButtons.frame(maxWidth: .infinity, alignment: .leading)
                    autoControl
                }
            }

            VStack(spacing: 2) {
                HStack {
                    Label("Speed", systemImage: "speedometer")
                    Spacer()
                    Text(speedLabel).monospacedDigit().foregroundStyle(.secondary)
                }
                Slider(value: Binding(
                    get: { speedDrag ?? SpeedSliderScale.position(for: trolley.value(for: .speed)) },
                    set: { proposed in
                        let previous = requestedSpeed
                        let value = SpeedSliderScale.speed(at: proposed)
                        if value == 0, previous != 0 { UISelectionFeedbackGenerator().selectionChanged() }
                        speedDrag = proposed
                        trolley.set(.speed, to: value)
                    }
                ), in: -100...100) { editing in
                    if !editing {
                        // Read back through the scale: a zero command centers the thumb.
                        speedDrag = nil
                    }
                }
                .overlay(alignment: .center) {
                    GeometryReader { geometry in
                        ZStack {
                            Capsule().fill(.secondary.opacity(0.2))
                                .frame(width: geometry.size.width * SpeedSliderScale.centerLimit / 100, height: 8)
                            Rectangle().fill(.secondary.opacity(0.5))
                                .frame(width: 1, height: 8)
                        }
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                        .offset(y: 12)
                    }
                    .allowsHitTesting(false)
                }
                .accessibilityLabel("Speed")
                .accessibilityValue(speedLabel)
                .accessibilityHint("The middle ten percent stops the trolley. Release there to center the slider.")
                HStack {
                    Text("−100%")
                    Spacer()
                    Text("0%")
                    Spacer()
                    Text("100%")
                }
                .font(.caption)
                .foregroundStyle(.secondary)
            }

            percentageSlider("Lighting", symbol: "lightbulb.fill", setting: .lighting, drag: $lightingDrag)
            percentageSlider("Volume", symbol: "speaker.wave.2.fill", setting: .volume, drag: $volumeDrag)
        }
        .padding(.horizontal, 24)
        .padding(.vertical, 16)
        .background(.regularMaterial)
    }

    private var speedButtons: some View {
        HStack {
            Button {
                setManualSpeed(-trolley.value(for: .defaultSpeed))
            } label: {
                Image(systemName: "play.fill")
                    .scaleEffect(x: -1, y: 1)
                    .frame(width: 20)
            }
            .buttonStyle(MotionButtonStyle())
            .accessibilityLabel("Reverse")
            .accessibilityHint("Sets reverse speed to \(trolley.value(for: .defaultSpeed)) percent and turns off Auto")

            Button {
                setManualSpeed(0)
            } label: {
                Image(systemName: "stop.fill").frame(width: 20)
            }
            .buttonStyle(MotionButtonStyle())
            .accessibilityLabel("Stop")
            .accessibilityHint("Stops the trolley and turns off Auto")

            Button {
                setManualSpeed(trolley.value(for: .defaultSpeed))
            } label: {
                Image(systemName: "play.fill").frame(width: 20)
            }
            .buttonStyle(MotionButtonStyle())
            .accessibilityLabel("Forward")
            .accessibilityHint("Sets forward speed to \(trolley.value(for: .defaultSpeed)) percent and turns off Auto")
        }
        .fixedSize()
    }

    private var autoControl: some View {
        HStack(spacing: 8) {
            Text("Auto")
            Toggle("Auto", isOn: Binding(
                get: { trolley.value(for: .auto) != 0 },
                set: { trolley.set(.auto, to: $0 ? 1 : 0) }
            ))
            .labelsHidden()
        }
        .fixedSize()
    }

    private func setManualSpeed(_ speed: Int) {
        speedDrag = nil
        trolley.set(.speed, to: speed)
        UISelectionFeedbackGenerator().selectionChanged()
    }

    private var requestedSpeed: Int {
        speedDrag.map { SpeedSliderScale.speed(at: $0) } ?? trolley.value(for: .speed)
    }

    private var speedLabel: String {
        let value = requestedSpeed
        if value == 0 { return "0% · Stop" }
        return value < 0 ? "\(value)% · Reverse" : "+\(value)% · Forward"
    }

    private func percentageSlider(_ title: String, symbol: String, setting: TrolleyProtocol.Setting, drag: Binding<Double?>) -> some View {
        VStack(spacing: 2) {
            HStack {
                Label(title, systemImage: symbol)
                Spacer()
                Text("\(Int(drag.wrappedValue ?? Double(trolley.value(for: setting))))%")
                    .monospacedDigit().foregroundStyle(.secondary)
            }
            Slider(value: Binding(
                get: { drag.wrappedValue ?? Double(trolley.value(for: setting)) },
                set: { drag.wrappedValue = $0; trolley.set(setting, to: Int($0.rounded())) }
            ), in: 0...100, step: 1) { editing in
                if !editing { drag.wrappedValue = nil }
            }
            .accessibilityLabel(title)
        }
    }
}

#Preview {
    ContentView()
}
