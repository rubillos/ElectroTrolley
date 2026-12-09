import SwiftUI

struct MotorSettingsView: View {
    @ObservedObject var trolley: TrolleyBluetooth
    @Environment(\.dismiss) private var dismiss

    private var available: Bool { trolley.ready && trolley.motorSettings != nil }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    limitSlider("Minimum motor speed", setting: .minMotorSpeed, range: 0...99)
                    limitSlider("Maximum motor speed", setting: .maxMotorSpeed, range: 1...100)
                    VStack(alignment: .leading, spacing: 8) {
                        HStack {
                            Text("PWM")
                            Spacer()
                            Text("\(pwmFrequency) Hz").monospacedDigit().foregroundStyle(.secondary)
                        }
                        Slider(value: Binding(
                            get: { Double(trolley.value(for: .motorPWM)) },
                            set: { trolley.set(.motorPWM, to: Int($0.rounded())) }
                        ), in: 0...Double(TrolleyMotorSettings.pwmFrequencies.count - 1), step: 1)
                        .accessibilityLabel("PWM frequency")
                        .accessibilityValue("\(pwmFrequency) hertz")
                        HStack {
                            ForEach(TrolleyMotorSettings.pwmFrequencies, id: \.self) { frequency in
                                Text("\(frequency)").frame(maxWidth: .infinity)
                            }
                        }
                        .font(.caption2)
                        .foregroundStyle(.secondary)
                        .accessibilityHidden(true)
                    }
                    limitSlider("Default Speed", setting: .defaultSpeed, range: 5...50)
                        .disabled(trolley.motorSettings?.supportsDefaultSpeed != true)
                    if available, trolley.motorSettings?.supportsDefaultSpeed == false {
                        Text("Update the trolley firmware to adjust Default Speed.")
                            .font(.caption).foregroundStyle(.secondary)
                    }
                } header: {
                    Text("Motor")
                } footer: {
                    Text(trolley.message?.text ?? (available
                         ? "Motor limits are PWM duty percentages. The minimum stays below the maximum. Default Speed sets the Rev/Fwd buttons. Changes apply immediately and are saved on the trolley."
                         : trolley.ready ? "Update the trolley firmware to adjust motor settings."
                         : "Connect to your trolley to adjust motor settings."))
                        .foregroundStyle(trolley.message == nil ? Color.secondary : .red)
                }
                .disabled(!available)
            }
            .navigationTitle("Settings")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Close", systemImage: "xmark") { dismiss() }
                        .labelStyle(.iconOnly)
                }
            }
        }
        .presentationDetents([.large])
    }

    private var pwmFrequency: Int {
        TrolleyMotorSettings.pwmFrequencies[trolley.value(for: .motorPWM)]
    }

    private func limitSlider(_ title: String, setting: TrolleyProtocol.Setting, range: ClosedRange<Double>) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text(title)
                Spacer()
                Text("\(trolley.value(for: setting))%")
                    .monospacedDigit().foregroundStyle(.secondary)
            }
            Slider(value: Binding(
                get: { Double(trolley.value(for: setting)) },
                set: { trolley.set(setting, to: Int($0.rounded())) }
            ), in: range, step: 1)
            .accessibilityLabel(title)
            .accessibilityValue("\(trolley.value(for: setting)) percent")
        }
    }
}
