import Foundation
import SwiftUI

extension Notification.Name {
    static let swiftShellReloadWorkspace = Notification.Name("swift-shell.reload-workspace")
    static let swiftShellFocusCanvas = Notification.Name("swift-shell.focus-canvas")
    static let swiftShellRefreshTemplates = Notification.Name("swift-shell.refresh-templates")
    static let swiftShellExportTemplate = Notification.Name("swift-shell.export-template")
    static let swiftShellImportSelectedTemplate = Notification.Name("swift-shell.import-selected-template")
}

public struct SwiftShellCommands: Commands {
    public init() {}

    public var body: some Commands {
        CommandMenu("Shell") {
            Button("Reload Workspace") {
                NotificationCenter.default.post(name: .swiftShellReloadWorkspace, object: nil)
            }
            .keyboardShortcut("r", modifiers: [.command, .shift])

            Button("Focus Graph Canvas") {
                NotificationCenter.default.post(name: .swiftShellFocusCanvas, object: nil)
            }
            .keyboardShortcut("g", modifiers: [.command, .shift])

            Divider()

            Button("Refresh Template Registry") {
                NotificationCenter.default.post(name: .swiftShellRefreshTemplates, object: nil)
            }
            .keyboardShortcut("t", modifiers: [.command, .shift])

            Button("Export Current Workspace Template") {
                NotificationCenter.default.post(name: .swiftShellExportTemplate, object: nil)
            }
            .keyboardShortcut("e", modifiers: [.command, .shift])

            Button("Import Selected Template") {
                NotificationCenter.default.post(name: .swiftShellImportSelectedTemplate, object: nil)
            }
            .keyboardShortcut("i", modifiers: [.command, .shift])
        }
    }
}
