import AppKit
import SwiftUI
import WebKit

public enum WebContentRole: String, Sendable, Hashable {
    case preview
    case document
    case authentication
}

public enum WebContentSource: Sendable, Hashable {
    case url(URL)
    case html(String, baseURL: URL?)
}

public struct WKWebViewHost: NSViewRepresentable {
    public var role: WebContentRole
    public var source: WebContentSource?

    public init(role: WebContentRole, source: WebContentSource?) {
        self.role = role
        self.source = source
    }

    public func makeNSView(context: Context) -> WKWebView {
        let configuration = WKWebViewConfiguration()
        configuration.defaultWebpagePreferences.preferredContentMode = .desktop
        let webView = WKWebView(frame: .zero, configuration: configuration)
        webView.setValue(false, forKey: "drawsBackground")
        return webView
    }

    public func updateNSView(_ webView: WKWebView, context: Context) {
        switch source {
        case .url(let url):
            webView.load(URLRequest(url: url))
        case .html(let html, let baseURL):
            webView.loadHTMLString(html, baseURL: baseURL)
        case .none:
            webView.loadHTMLString(
                """
                <html>
                  <body style="font-family: -apple-system; color: #445; background: #f3f5f7;">
                    <p>No auxiliary web content loaded.</p>
                  </body>
                </html>
                """,
                baseURL: nil
            )
        }
    }
}

public struct PreviewSurfacePlaceholder: View {
    public init() {}

    public var body: some View {
        AuxiliaryWebSurfaceCard(
            title: "Preview Surface",
            message: "WKWebView stays an auxiliary preview/document/auth host. It is not the graph workflow substrate."
        )
    }
}

public struct DocumentSurfacePlaceholder: View {
    public init() {}

    public var body: some View {
        AuxiliaryWebSurfaceCard(
            title: "Document Surface",
            message: "Document rendering belongs here when native text/image surfaces are insufficient."
        )
    }
}

public struct AuthSurfacePlaceholder: View {
    public init() {}

    public var body: some View {
        AuxiliaryWebSurfaceCard(
            title: "Auth Surface",
            message: "External login and consent flows can use WKWebView without taking over shell composition."
        )
    }
}

private struct AuxiliaryWebSurfaceCard: View {
    var title: String
    var message: String

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title)
                .font(.headline)
            Text(message)
                .font(.subheadline)
                .foregroundStyle(.secondary)
            RoundedRectangle(cornerRadius: 12)
                .fill(Color(nsColor: .controlBackgroundColor))
                .overlay(
                    Text("Auxiliary web content")
                        .foregroundStyle(.secondary)
                )
                .frame(minHeight: 120)
        }
        .padding()
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}
