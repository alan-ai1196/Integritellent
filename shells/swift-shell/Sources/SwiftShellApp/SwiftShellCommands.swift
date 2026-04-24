import Foundation
import SwiftUI

extension Notification.Name {
    static let swiftShellReloadWorkspace = Notification.Name("swift-shell.reload-workspace")
    static let swiftShellFocusCanvas = Notification.Name("swift-shell.focus-canvas")
    static let swiftShellOpenOverviewWindow = Notification.Name("swift-shell.open-overview-window")
    static let swiftShellOpenActivityWindow = Notification.Name("swift-shell.open-activity-window")
    static let swiftShellOpenDiagnosticsWindow = Notification.Name("swift-shell.open-diagnostics-window")
    static let swiftShellRefreshTemplates = Notification.Name("swift-shell.refresh-templates")
    static let swiftShellExportTemplate = Notification.Name("swift-shell.export-template")
    static let swiftShellImportSelectedTemplate = Notification.Name("swift-shell.import-selected-template")
    static let swiftShellCreateSampleNode = Notification.Name("swift-shell.create-sample-node")
    static let swiftShellDuplicateSelectedNode = Notification.Name("swift-shell.duplicate-selected-node")
    static let swiftShellUpdateSelectedNode = Notification.Name("swift-shell.update-selected-node")
    static let swiftShellDeleteSelectedNode = Notification.Name("swift-shell.delete-selected-node")
    static let swiftShellCreateSampleEdge = Notification.Name("swift-shell.create-sample-edge")
    static let swiftShellDuplicateSelectedEdge = Notification.Name("swift-shell.duplicate-selected-edge")
    static let swiftShellUpdateSelectedEdge = Notification.Name("swift-shell.update-selected-edge")
    static let swiftShellDeleteSelectedEdge = Notification.Name("swift-shell.delete-selected-edge")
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

            ForEach(SwiftShellBottomPanelRoute.allCases, id: \.self) { route in
                Button(route.commandMenuTitle) {
                    NotificationCenter.default.post(name: route.notificationName, object: nil)
                }
                .keyboardShortcut(route.commandMenuShortcut, modifiers: [.command, .shift])
            }

            Divider()

            Button("Open Overview Window") {
                NotificationCenter.default.post(
                    name: SwiftShellAuxiliaryWindowRoute.overview.notificationName,
                    object: nil
                )
            }
            .keyboardShortcut("o", modifiers: [.command, .shift])

            Button("Open Activity Window") {
                NotificationCenter.default.post(
                    name: SwiftShellAuxiliaryWindowRoute.activity.notificationName,
                    object: nil
                )
            }
            .keyboardShortcut("a", modifiers: [.command, .shift])

            Button("Open Diagnostics Window") {
                NotificationCenter.default.post(
                    name: SwiftShellAuxiliaryWindowRoute.diagnostics.notificationName,
                    object: nil
                )
            }
            .keyboardShortcut("d", modifiers: [.command, .shift])

            Divider()

            Button("Create Sample Node") {
                NotificationCenter.default.post(name: .swiftShellCreateSampleNode, object: nil)
            }
            .keyboardShortcut("n", modifiers: [.command, .shift])

            Button("Duplicate Selected Node") {
                NotificationCenter.default.post(name: .swiftShellDuplicateSelectedNode, object: nil)
            }
            .keyboardShortcut("d", modifiers: [.command])

            Button("Update Selected Node") {
                NotificationCenter.default.post(name: .swiftShellUpdateSelectedNode, object: nil)
            }

            Button("Delete Selected Node") {
                NotificationCenter.default.post(name: .swiftShellDeleteSelectedNode, object: nil)
            }

            Button("Create Sample Edge") {
                NotificationCenter.default.post(name: .swiftShellCreateSampleEdge, object: nil)
            }
            .keyboardShortcut("l", modifiers: [.command, .shift])

            Button("Duplicate Selected Edge") {
                NotificationCenter.default.post(name: .swiftShellDuplicateSelectedEdge, object: nil)
            }

            Button("Update Selected Edge") {
                NotificationCenter.default.post(name: .swiftShellUpdateSelectedEdge, object: nil)
            }
            .keyboardShortcut("u", modifiers: [.command, .shift])

            Button("Delete Selected Edge") {
                NotificationCenter.default.post(name: .swiftShellDeleteSelectedEdge, object: nil)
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
