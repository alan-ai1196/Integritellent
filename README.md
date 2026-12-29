# Integritellent

Integritellent is a local-first workspace for turning work you do by hand into a method you can inspect, change and run again. A browser, files, tools and models can contribute to one graph. The person doing the work decides which steps become reusable and which decisions still need review.

**Repository refresh · 2026-12-29.** The Swift checkpoint is merged into main. The existing app is a runnable checkpoint. Its visual design, behavior, technologies and wire formats impose no compatibility requirements on the replacement. The new product and architecture are requirements for the next implementation.

## Start here

| Question | Read |
| --- | --- |
| Who is this for and how do we test the idea? | [Product and acceptance tasks](docs/PRODUCT.md) |
| What owns the graph, its history and runtime state? | [Architecture and implementation status](docs/ARCHITECTURE.md) |
| What should the next Mac interaction feel like? | [Interaction requirements and 20-product study](docs/INTERFACE.md) |
| How do we select and verify current technology? | [Official documentation, tutorials and experiments](docs/TECHNOLOGY.md) |
| How do I run, test or package it? | [Development and diagnostics](docs/DEVELOPMENT.md) |

## Check the repository

Read the [working instructions](AGENTS.md) before starting work. For the portable headless build, set up the [native toolchain](docs/DEVELOPMENT.md#native-build) and run

```sh
cmake --workflow --preset ninja-workflow-release
```

For a packaged Windows build, extract the entire archive and start `Integritellent.exe`. See the [Windows notes](docs/DEVELOPMENT.md#windows-and-packaging) for logs and diagnostics.

The [pre-rebuild checkpoint](https://github.com/alan-ai1196/Integritellent/commit/19bb8c723eb0cbdbd698bda54d3ad373bef0b1a5) remains available in Git. The current design has no compatibility obligation to that checkpoint.
