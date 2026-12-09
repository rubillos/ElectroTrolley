import AVFoundation
import Observation

/// Plays the same three independent channels as the trolley: music, bells, effects.
@MainActor @Observable
final class TrolleyAudio {
    private(set) var issue: String?
    private var music: AVAudioPlayer?
    private var bell: AVAudioPlayer?
    private var effect: AVAudioPlayer?
    private var musicName: String?
    private var effectRevision = 0
    private var analysis = [String: AudioSamples]()

    init() {
        #if os(iOS)
        do {
            try AVAudioSession.sharedInstance().setCategory(.playback, options: [.mixWithOthers])
            try AVAudioSession.sharedInstance().setActive(true)
        } catch { issue = "Audio unavailable: \(error.localizedDescription)" }
        #endif
    }

    func synchronize(with trolley: TrolleySimulation) {
        if effectRevision != trolley.effectRevision {
            effect?.stop(); effect = nil
            effectRevision = trolley.effectRevision
        }
        let desired = trolley.moving ? trolley.theme.music : nil
        if desired != musicName {
            music?.stop()
            music = nil; musicName = desired
            if let desired {
                music = player(for: desired)
                music?.numberOfLoops = -1
                music?.volume = Float(trolley.musicGain)
                music?.play()
                if analysis[desired] == nil, let url = resource(desired) {
                    analysis[desired] = try? AudioSamples(url: url)
                }
            }
        }
        music?.volume = Float(trolley.musicGain)
        bell?.volume = Float(trolley.masterGain)
        effect?.volume = Float(trolley.masterGain)
        for name in trolley.takeSounds() {
            guard let next = player(for: name) else { continue }
            next.volume = Float(trolley.masterGain)
            if name.hasPrefix("ding-") { bell?.stop(); bell = next }
            else { effect?.stop(); effect = next }
            next.play()
        }
    }

    var levels: (spectrum: [Double], energy: Double) {
        guard let music, let name = musicName, let samples = analysis[name] else { return ([], 0) }
        return samples.levels(at: music.currentTime)
    }

    private func resource(_ name: String) -> URL? {
        Bundle.main.url(forResource: name, withExtension: nil, subdirectory: "Audio")
            ?? Bundle.main.url(forResource: name, withExtension: nil)
    }

    private func player(for name: String) -> AVAudioPlayer? {
        guard let url = resource(name) else { issue = "Missing sound: \(name)"; return nil }
        do {
            let player = try AVAudioPlayer(contentsOf: url)
            player.prepareToPlay()
            return player
        } catch {
            issue = "Could not play \(name): \(error.localizedDescription)"
            return nil
        }
    }
}

/// Analyze source PCM, before master volume, so muting never stops light animation.
private struct AudioSamples {
    let samples: [Float]
    let rate: Double

    init(url: URL) throws {
        let file = try AVAudioFile(forReading: url)
        let format = file.processingFormat
        guard let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(file.length)) else {
            throw CocoaError(.fileReadCorruptFile)
        }
        try file.read(into: buffer)
        guard let channels = buffer.floatChannelData else { throw CocoaError(.fileReadCorruptFile) }
        let count = Int(buffer.frameLength)
        let channelCount = Int(format.channelCount)
        var mono = [Float](repeating: 0, count: count)
        for channel in 0..<channelCount {
            for index in 0..<count { mono[index] += channels[channel][index] / Float(channelCount) }
        }
        samples = mono; rate = format.sampleRate
    }

    func levels(at time: Double) -> (spectrum: [Double], energy: Double) {
        guard !samples.isEmpty else { return ([], 0) }
        let size = 1024
        let start = Int(time * rate) % samples.count
        var window = [Double](repeating: 0, count: size)
        var sum = 0.0
        for i in 0..<size {
            let sample = Double(samples[(start + i) % samples.count])
            sum += sample * sample
            window[i] = sample * (0.5 - 0.5 * cos(2 * .pi * Double(i) / Double(size - 1)))
        }
        let bands = (0..<16).map { band -> Double in
            let frequency = min(rate * 0.45, 70 * pow(100, Double(band) / 15))
            let coefficient = 2 * cos(2 * .pi * frequency / rate)
            var q1 = 0.0, q2 = 0.0
            for sample in window {
                let q0 = sample + coefficient * q1 - q2
                q2 = q1; q1 = q0
            }
            let power = max(0, q1 * q1 + q2 * q2 - coefficient * q1 * q2)
            return min(1, sqrt(power) / Double(size) * 18)
        }
        return (bands, min(1, sqrt(sum / Double(size)) * 5))
    }
}
