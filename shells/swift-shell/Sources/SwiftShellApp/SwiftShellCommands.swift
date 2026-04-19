import Foundation
import SwiftUI

extension Notification.Name {
    static let swiftShellReloadWorkspace = Notification.Name("swift-shell.reload-workspace")
    static let swiftShellFocusCanvas = Notification.Name("swift-shell.focus-canvas")
    static let swiftShellRefreshTemplates = Notification.Name("swift-shell.refresh-templates")
    static let swiftShellExportTemplate = Notification.Name("swift-shell.export-template")
    static let swiftShellImportSelectedTemplate = Notification.Name("swift-shell.import-selected-template")
    static let swiftShellCreateSampleNode = Notification.Name("swift-shell.create-sample-node")
    static let swiftShellCreateSampleEdge = Notification.Name("swift-shell.create-sample-edge")
    static let swiftShellUpdateSampleEdge = Notification.Name("swift-shell.update-sample-edge")
    static let swiftShellDeleteSampleEdge = Notification.Name("swift-shell.delete-sample-edge")
}

public struct SwiftShellCommands: Commands {
    @Environment(\.openWindow) private var openWindow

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

            Button("Open Overview Window") {
                openWindow(id: SwiftShellSceneID.overviewWindow)
            }
            .keyboardShortcut("o", modifiers: [.command, .shift])

            Button("Open Activity Window") {
                openWindow(id: SwiftShellSceneID.activityWindow)
            }
            .keyboardShortcut("a", modifiers: [.command, .shift])

            Button("Open Diagnostics Window") {
                openWindow(id: SwiftShellSceneID.diagnosticsWindow)
            }
            .keyboardShortcut("d", modifiers: [.command, .shift])

            Divider()

            Button("Create Sample Node") {
                NotificationCenter.default.post(name: .swiftShellCreateSampleNode, object: nil)
            }
            .keyboardShortcut("n", modifiers: [.command, .shift])

            Button("Create Sample Edge") {
                NotificationCenter.default.post(name: .swiftShellCreateSampleEdge, object: nil)
            }
            .keyboardShortcut("l", modifiers: [.command, .shift])

            Button("Update Sample Edge") {
                NotificationCenter.default.post(name: .swiftShellUpdateSampleEdge, object: nil)
            }
            .keyboardShortcut("u", modifiers: [.command, .shift])

            Button("Delete Sample Edge") {
                NotificationCenter.default.post(name: .swiftShellDeleteSampleEdge, object: nil)
            }
            .keyboardShortcut(.delete, modifiers: [.command, .shift])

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
