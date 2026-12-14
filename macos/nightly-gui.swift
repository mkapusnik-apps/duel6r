// Native, process-targeted driver for the automated packaged Local Play smoke.
// Never request or change TCC grants. Capture only the owned fullscreen window.
import AppKit
import CoreGraphics
import Foundation
import ScreenCaptureKit

struct Unsupported: Error, CustomStringConvertible {
    let description: String
    init(_ reason: String) { description = reason }
}

struct WindowNotReady: Error {}

func packedRGB(_ image: CGImage) throws -> Data {
    let width = image.width
    let height = image.height
    // Draw at native size into an sRGB RGBX bitmap with explicit channel order.
    let format = CGBitmapInfo.byteOrder32Big.rawValue | CGImageAlphaInfo.noneSkipLast.rawValue
    guard let sRGB = CGColorSpace(name: CGColorSpace.sRGB),
          let bitmap = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8,
                                 bytesPerRow: 0, space: sRGB, bitmapInfo: format),
          let pixels = bitmap.data else {
        throw Unsupported("Could not allocate an sRGB capture bitmap")
    }
    bitmap.setBlendMode(.copy)
    bitmap.draw(image, in: CGRect(x: 0, y: 0, width: width, height: height))

    // Bitmap storage is top-down. Drop the unused channel and any row padding.
    let source = pixels.assumingMemoryBound(to: UInt8.self)
    let stride = bitmap.bytesPerRow
    var rgb = Data(count: width * height * 3)
    rgb.withUnsafeMutableBytes { (output: UnsafeMutableRawBufferPointer) in
        var index = 0
        for row in 0..<height {
            var pixel = source + row * stride
            for _ in 0..<width {
                output[index] = pixel[0]
                output[index + 1] = pixel[1]
                output[index + 2] = pixel[2]
                index += 3
                pixel += 4
            }
        }
    }
    withExtendedLifetime(bitmap) {}  // The bitmap owns the source pointer.
    return rgb
}

@main
struct NightlyGUI {
    @MainActor
    static func main() async {
        do {
            try await run(Array(CommandLine.arguments.dropFirst()))
        } catch is WindowNotReady {
            fputs("Owned process has no unique, focused, on-screen fullscreen game window yet.\n", stderr)
            exit(75)
        } catch {
            fputs("\(error)\n", stderr)
            exit(1)
        }
    }

    @MainActor
    static func run(_ args: [String]) async throws {
        guard let action = args.first else { throw Unsupported("Missing GUI action") }
        guard let session = CGSessionCopyCurrentDictionary() as? [String: Any],
              session["kCGSSessionOnConsoleKey"] as? Bool == true,
              session["kCGSessionLoginDoneKey"] as? Bool == true,
              CGDisplayIsActive(CGMainDisplayID()) != 0 else {
            throw Unsupported("No logged-in, active macOS desktop/WindowServer session")
        }
        guard CGPreflightScreenCaptureAccess(), CGPreflightPostEventAccess() else {
            throw Unsupported("Screen Recording and Accessibility/event posting must already be authorized")
        }
        let display = CGDisplayBounds(CGMainDisplayID())
        if action == "preflight" && args.count == 1 {
            guard let support = NSSearchPathForDirectoriesInDomains(
                .applicationSupportDirectory, .userDomainMask, true).first else {
                throw Unsupported("No user Application Support path")
            }
            print("\(Int(display.width))\n\(Int(display.height))\n\(support)")
            return
        }
        guard args.count >= 5, let pid = pid_t(args[1]), pid > 1,
              let width = Int(args[2]), let height = Int(args[3]),
              display.width == CGFloat(width), display.height == CGFloat(height) else {
            throw Unsupported("Invalid target PID or fullscreen display geometry changed")
        }
        let content = try await SCShareableContent.excludingDesktopWindows(true, onScreenWindowsOnly: true)
        let windows = content.windows.filter {
            $0.owningApplication?.processID == pid && $0.isOnScreen &&
            $0.windowLayer == 0 && $0.frame == display
        }
        guard let app = NSRunningApplication(processIdentifier: pid), app.isActive, windows.count == 1 else {
            throw WindowNotReady()
        }
        let window = windows[0]
        switch action {
        case "capture" where args.count == 5:
            let filter = SCContentFilter(desktopIndependentWindow: window)
            let config = SCStreamConfiguration()
            config.width = width
            config.height = height
            config.showsCursor = false
            config.ignoreShadowsSingleWindow = true
            config.colorSpaceName = CGColorSpace.sRGB
            let image = try await SCScreenshotManager.captureImage(contentFilter: filter, configuration: config)
            guard image.width == width, image.height == height,
                  let png = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:]) else {
                throw Unsupported("Unexpected captured client geometry or image encoding failure")
            }
            try png.write(to: URL(fileURLWithPath: args[4]), options: .atomic)
            try FileHandle.standardOutput.write(contentsOf: packedRGB(image))
        case "click" where args.count == 6:
            guard let x = Int(args[4]), let y = Int(args[5]), (0..<width).contains(x), (0..<height).contains(y),
                  let source = CGEventSource(stateID: .privateState) else {
                throw Unsupported("Pointer coordinate outside the owned fullscreen window")
            }
            let point = CGPoint(x: display.minX + CGFloat(x), y: display.minY + CGFloat(y))
            let types: [CGEventType] = [.mouseMoved, .leftMouseDown, .leftMouseUp]
            for type in types {
                guard let event = CGEvent(mouseEventSource: source, mouseType: type,
                                          mouseCursorPosition: point, mouseButton: .left) else {
                    throw Unsupported("Could not construct process-targeted pointer event")
                }
                event.setIntegerValueField(.mouseEventClickState, value: 1)
                event.setIntegerValueField(.mouseEventWindowUnderMousePointer, value: Int64(window.windowID))
                event.setIntegerValueField(.mouseEventWindowUnderMousePointerThatCanHandleThisEvent,
                                           value: Int64(window.windowID))
                event.postToPid(pid)
                try await Task.sleep(nanoseconds: 80_000_000)
            }
        case "key" where args.count == 5:
            let keys: [String: CGKeyCode] = ["F1": 122, "n": 45]
            guard let code = keys[args[4]],
                  let source = CGEventSource(stateID: .privateState) else {
                throw Unsupported("Unsupported Local Play key")
            }
            for down in [true, false] {
                guard let event = CGEvent(keyboardEventSource: source, virtualKey: code, keyDown: down) else {
                    throw Unsupported("Could not construct process-targeted key event")
                }
                event.postToPid(pid)
                try await Task.sleep(nanoseconds: 80_000_000)
            }
        default:
            throw Unsupported("Unknown GUI action or invalid arguments")
        }
    }
}
