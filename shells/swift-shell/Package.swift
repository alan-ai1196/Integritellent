// swift-tools-version: 6.0

import PackageDescription

let package = Package(
    name: "swift-shell",
    platforms: [
        .macOS(.v14)
    ],
    products: [
        .executable(
            name: "SwiftShellApp",
            targets: ["SwiftShellApp"]
        )
    ],
    targets: [
        .executableTarget(
            name: "SwiftShellApp",
            dependencies: [
                "GraphCanvas",
                "ShellSurfaces",
                "FetchRuntime",
                "LLMRuntime",
                "KernelBridge",
                "WebContent",
            ]
        ),
        .target(
            name: "GraphCanvas",
            dependencies: ["KernelBridge"]
        ),
        .target(
            name: "ShellSurfaces",
            dependencies: [
                "KernelBridge",
                "WebContent",
            ]
        ),
        .target(
            name: "FetchRuntime",
            dependencies: ["KernelBridge"]
        ),
        .target(
            name: "LLMRuntime",
            dependencies: [
                "FetchRuntime",
                "KernelBridge",
            ]
        ),
        .target(name: "KernelBridge"),
        .target(name: "WebContent"),
        .testTarget(
            name: "SwiftShellSmokeTests",
            dependencies: [
                "KernelBridge",
                "ShellSurfaces",
                "FetchRuntime",
                "LLMRuntime",
                "SwiftShellApp",
            ]
        ),
    ]
)
