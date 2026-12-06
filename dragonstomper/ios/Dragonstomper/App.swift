// Dragonstomper for iPhone and iPad: the web game full screen in WKWebView, served from inside the app
// (dragonstomper://game/...) so it plays offline, with Xbox and PlayStation controllers bridged in
// through Apple's GameController framework.
import AVFoundation
import GameController
import UIKit
import WebKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?
    private let game = GameViewController()

    func application(_ application: UIApplication, didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        // the game's sound plays even with the ring / silent switch off, like other games with music
        try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
        try? AVAudioSession.sharedInstance().setActive(true)
        application.isIdleTimerDisabled = true
        window = UIWindow(frame: UIScreen.main.bounds)
        window?.rootViewController = game
        window?.makeKeyAndVisible()
        return true
    }
    // a call, Control Centre or the Home gesture: pause, as on Android
    func applicationWillResignActive(_ application: UIApplication) { game.pauseGame() }
    func applicationDidBecomeActive(_ application: UIApplication) {
        try? AVAudioSession.sharedInstance().setActive(true)
        application.isIdleTimerDisabled = true
    }
}

final class GameViewController: UIViewController, WKNavigationDelegate, WKUIDelegate {
    private var web: WKWebView!
    private var link: CADisplayLink?
    private var sent: [Int: String] = [:]

    override func viewDidLoad() {
        super.viewDidLoad()
        let cfg = WKWebViewConfiguration()
        cfg.setURLSchemeHandler(GameFiles(), forURLScheme: GameFiles.scheme)
        cfg.allowsInlineMediaPlayback = true
        cfg.mediaTypesRequiringUserActionForPlayback = []
        cfg.websiteDataStore = .default() // saves and settings persist
        cfg.applicationNameForUserAgent = "Mobile/15E148 DragonstomperiOS"
        cfg.userContentController.addUserScript(WKUserScript(source: GameViewController.padShim, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        web = WKWebView(frame: view.bounds, configuration: cfg)
        web.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        web.navigationDelegate = self
        web.uiDelegate = self
        web.isOpaque = false
        web.backgroundColor = UIColor(red: 7 / 255, green: 8 / 255, blue: 12 / 255, alpha: 1)
        web.scrollView.isScrollEnabled = false
        web.scrollView.bounces = false
        web.scrollView.contentInsetAdjustmentBehavior = .never
        if #available(iOS 16.4, *) { web.isInspectable = true }
        view.backgroundColor = web.backgroundColor
        view.addSubview(web)
        web.load(URLRequest(url: URL(string: "\(GameFiles.scheme)://game/index.html")!))

        link = CADisplayLink(target: self, selector: #selector(pollPads))
        link?.add(to: .main, forMode: .common)
    }

    override var prefersStatusBarHidden: Bool { true }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    // swipes at the screen edges need a second swipe, so they don't drop you out of a fight
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .all }
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { .landscape }

    func pauseGame() { web?.evaluateJavaScript("window.dispatchEvent(new Event('ds-pause'))", completionHandler: nil) }

    // ---------- controllers ----------
    // WebKit only offers the Gamepad API on secure web origins, so the app reads the controllers itself
    // and hands the page the browser's "standard" layout, the one the game's input code reads.
    @objc private func pollPads() {
        let pads = GCController.controllers().filter { $0.extendedGamepad != nil }.prefix(4)
        var live = Set<Int>()
        for (i, c) in pads.enumerated() {
            guard let g = c.extendedGamepad else { continue }
            live.insert(i)
            let buttons: [GCControllerButtonInput?] = [
                g.buttonA, g.buttonB, g.buttonX, g.buttonY, g.leftShoulder, g.rightShoulder, g.leftTrigger, g.rightTrigger,
                g.buttonOptions, g.buttonMenu, g.leftThumbstickButton, g.rightThumbstickButton,
                g.dpad.up, g.dpad.down, g.dpad.left, g.dpad.right, g.buttonHome,
            ]
            let values = buttons.map { b -> String in
                guard let b = b else { return "0" }
                // above zero means pressed; zero or below is released (a released analog trigger can still read a little)
                return b.isPressed ? String(format: "%.3f", max(b.value, 0.001)) : String(format: "%.3f", -b.value)
            }
            let axes = [g.leftThumbstick.xAxis.value, -g.leftThumbstick.yAxis.value, g.rightThumbstick.xAxis.value, -g.rightThumbstick.yAxis.value]
                .map { String(format: "%.3f", $0) }
            let state = "[\(values.joined(separator: ","))],[\(axes.joined(separator: ","))]"
            if sent[i] == state { continue }
            sent[i] = state
            web.evaluateJavaScript("window.__dsPad&&__dsPad(\(i),\(jsString(padName(c))),\(state))", completionHandler: nil)
        }
        for i in sent.keys where !live.contains(i) {
            sent[i] = nil
            web.evaluateJavaScript("window.__dsPad&&__dsPad(\(i),null)", completionHandler: nil)
        }
    }

    // the game shows PlayStation button glyphs when the name says PlayStation, Xbox glyphs otherwise
    private func padName(_ c: GCController) -> String {
        let name = c.vendorName ?? c.productCategory
        if c.extendedGamepad is GCDualSenseGamepad || c.extendedGamepad is GCDualShockGamepad { return "054c PlayStation \(name)" }
        return "Xbox-style \(c.productCategory)"
    }
    private func jsString(_ s: String) -> String {
        let data = (try? JSONSerialization.data(withJSONObject: [s])) ?? Data("[\"Controller\"]".utf8)
        return String(String(data: data, encoding: .utf8)!.dropFirst().dropLast())
    }

    static let padShim = """
    (() => {
      const pads = [null, null, null, null];
      Object.defineProperty(Navigator.prototype, 'getGamepads', { configurable: true, value: () => pads.slice() });
      const fire = (type, gamepad) => { const e = new Event(type); e.gamepad = gamepad; window.dispatchEvent(e); };
      window.__dsPad = (i, id, buttons, axes) => {
        if (id === null) { const p = pads[i]; pads[i] = null; if (p) { p.connected = false; fire('gamepaddisconnected', p); } return; }
        let p = pads[i], fresh = !p;
        if (!p) p = pads[i] = { id, index: i, connected: true, mapping: 'standard', timestamp: 0, axes: [0, 0, 0, 0],
          buttons: Array.from({ length: 17 }, () => ({ pressed: false, touched: false, value: 0 })), vibrationActuator: null };
        p.id = id;
        buttons.forEach((v, k) => { const b = p.buttons[k]; b.pressed = b.touched = v > 0; b.value = Math.abs(v); });
        p.axes = axes; p.timestamp = performance.now();
        if (fresh) fire('gamepadconnected', p);
      };
    })();
    """

    // ---------- navigation ----------
    // the game never leaves its own pages; any web link opens in Safari
    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction, decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        guard let url = action.request.url else { decisionHandler(.cancel); return }
        if url.scheme == GameFiles.scheme || action.targetFrame?.isMainFrame == false { decisionHandler(.allow); return }
        if url.scheme == "https" || url.scheme == "http" { UIApplication.shared.open(url) }
        decisionHandler(.cancel)
    }
    func webView(_ webView: WKWebView, createWebViewWith configuration: WKWebViewConfiguration, for action: WKNavigationAction, windowFeatures: WKWindowFeatures) -> WKWebView? {
        if let url = action.request.url { UIApplication.shared.open(url) }
        return nil
    }
    // iOS can stop a web view's content process under memory pressure: start the game again
    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) { webView.reload() }

    func webView(_ webView: WKWebView, runJavaScriptAlertPanelWithMessage message: String, initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping () -> Void) {
        let a = UIAlertController(title: nil, message: message, preferredStyle: .alert)
        a.addAction(UIAlertAction(title: "OK", style: .default) { _ in completionHandler() })
        present(a, animated: true)
    }
    func webView(_ webView: WKWebView, runJavaScriptConfirmPanelWithMessage message: String, initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping (Bool) -> Void) {
        let a = UIAlertController(title: nil, message: message, preferredStyle: .alert)
        a.addAction(UIAlertAction(title: "Cancel", style: .cancel) { _ in completionHandler(false) })
        a.addAction(UIAlertAction(title: "OK", style: .default) { _ in completionHandler(true) })
        present(a, animated: true)
    }
}

/// Serves the game's files from the app bundle (Resources/game) under dragonstomper://game/ — a real
/// origin, so ES modules, fetch and saved games work as in a browser. Handles byte ranges for the music.
final class GameFiles: NSObject, WKURLSchemeHandler {
    static let scheme = "dragonstomper"
    private let root = Bundle.main.resourceURL!.appendingPathComponent("game", isDirectory: true).standardizedFileURL
    private var stopped = Set<ObjectIdentifier>()
    private let types = [
        "html": "text/html", "js": "text/javascript", "mjs": "text/javascript", "css": "text/css", "json": "application/json",
        "webmanifest": "application/manifest+json", "gltf": "model/gltf+json", "glb": "model/gltf-binary", "bin": "application/octet-stream",
        "hdr": "application/octet-stream", "jpg": "image/jpeg", "jpeg": "image/jpeg", "png": "image/png", "svg": "image/svg+xml",
        "webp": "image/webp", "mp3": "audio/mpeg", "ogg": "audio/ogg", "m4a": "audio/mp4", "wav": "audio/wav", "txt": "text/plain", "wasm": "application/wasm",
    ]

    func webView(_ webView: WKWebView, start task: WKURLSchemeTask) {
        let request = task.request
        DispatchQueue.global(qos: .userInitiated).async {
            let reply = self.respond(to: request)
            DispatchQueue.main.async {
                guard !self.stopped.contains(ObjectIdentifier(task)) else { self.stopped.remove(ObjectIdentifier(task)); return }
                task.didReceive(reply.0)
                task.didReceive(reply.1)
                task.didFinish()
            }
        }
    }
    func webView(_ webView: WKWebView, stop task: WKURLSchemeTask) { stopped.insert(ObjectIdentifier(task)) }

    private func respond(to request: URLRequest) -> (URLResponse, Data) {
        let url = request.url!
        var path = url.path
        if path.isEmpty || path == "/" { path = "/index.html" }
        let file = root.appendingPathComponent(String(path.dropFirst())).standardizedFileURL
        guard file.path.hasPrefix(root.path + "/"), let data = try? Data(contentsOf: file, options: .mappedIfSafe) else {
            return (HTTPURLResponse(url: url, statusCode: 404, httpVersion: "HTTP/1.1", headerFields: ["Content-Type": "text/plain"])!, Data())
        }
        var headers = ["Content-Type": types[file.pathExtension.lowercased()] ?? "application/octet-stream",
                       "Accept-Ranges": "bytes", "Cache-Control": "no-cache", "Access-Control-Allow-Origin": "*"]
        // byte ranges: the <audio> element asks for the music in pieces
        if let range = request.value(forHTTPHeaderField: "Range"), range.hasPrefix("bytes="), !data.isEmpty {
            let parts = range.dropFirst(6).split(separator: "-", omittingEmptySubsequences: false)
            let n = data.count
            var lo = Int(parts.first ?? "") ?? 0, hi = parts.count > 1 ? (Int(parts[1]) ?? n - 1) : n - 1
            if parts.first?.isEmpty == true, let suffix = parts.count > 1 ? Int(parts[1]) : nil { lo = max(0, n - suffix); hi = n - 1 }
            hi = min(hi, n - 1)
            if lo <= hi {
                headers["Content-Range"] = "bytes \(lo)-\(hi)/\(n)"
                headers["Content-Length"] = "\(hi - lo + 1)"
                return (HTTPURLResponse(url: url, statusCode: 206, httpVersion: "HTTP/1.1", headerFields: headers)!, data.subdata(in: lo..<(hi + 1)))
            }
        }
        headers["Content-Length"] = "\(data.count)"
        return (HTTPURLResponse(url: url, statusCode: 200, httpVersion: "HTTP/1.1", headerFields: headers)!, data)
    }
}
