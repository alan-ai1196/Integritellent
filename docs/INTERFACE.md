# Interface design and measurement requirements

**Before choosing the visual system**, study 20 distinct products in depth and verify the relevant platform controls. Keep a dated evidence set. The table below is a research plan. The links identify first-party entry points. None of these rows claims a completed measurement.

## A recognizable object opens the next level

Use MacFamilyTree as the reference for **in-app objects, depth and readable relationships**. Look at the [interface](https://www.syniumsoftware.com/macfamilytree/manual/mft11/UserInterface), [charts](https://www.syniumsoftware.com/macfamilytree/manual/mft11/Charts) and [3D views](https://www.syniumsoftware.com/macfamilytree/manual/mft11/Views) independently. The following interaction is an Integritellent requirement.

- **Recognize.** A project, source collection, method or run can have a tangible, original illustration. Give objects a clear silhouette, consistent viewing angle, plausible thickness, lighting, surface texture, contact shadow and a name. For example, let a source collection show a stack of papers with a visible clipped excerpt. Test legibility at actual size on light and dark surfaces. Reserve compact system symbols for ordinary commands.
- **Enter.** A single click on an illustrated destination opens its contents in place. Return or the accessibility action opens the same level. A drag never opens it on release. Ordinary editable graph objects retain selection behavior. A visible, named disclosure target opens nested contents without fighting selection, editing or connection handles.
- **Understand.** Show the enclosing project, current object and meaningful neighboring relationships. Keep node titles, direction and relationship labels legible. Distinguish containment, evidence and sequence with structure and language as well as color. Use perspective or parallax only where it explains position or continuity. Preserve a clear flat reading mode and equivalent keyboard or list navigation.
- **Return.** Back, a visible parent path and keyboard navigation restore the previous camera, selection, scroll offset and focus. Following a cross-link preserves the actual return route. Opening and returning never executes the method. Handle a missing or moved destination without losing the preceding view.
- **Reduce motion.** Rehearse the same route without zoom animation, hover or depth cues. A stationary frame must communicate what can be opened. No routine task depends on fine pointer control or solely on animation.

Test an original layered illustration, a rendered object and a live 3D model at identical sizes. Choose the least costly solution that preserves depth, clarity and interaction. Use freshly authored artwork. Do not trace a competitor's imagery, ship screenshots or reproduce its full layout.

## Which 20 to study

Select leaders by the interaction they solve. Score relevance to repeated work, clarity in a dense graph, input and accessibility quality, and availability of verifiable footage or a working build. Explain each selection. Compare at least two plausible alternatives for major patterns. Replace inaccessible or weaker references with a documented peer, retaining 20 distinct products. The shortlist reflects these tasks. Commercial market share has no weight.

| # | Product | Task to reproduce | What to measure and compare |
| --- | --- | --- | --- |
| 01 | [MacFamilyTree](https://www.syniumsoftware.com/macfamilytree/manual/mft11/Views) | Select an illustrated destination, inspect relationships and move the focus back. | Object silhouette, bounding box, visual center, camera displacement and context retained on return. |
| 02 | [Freeform](https://support.apple.com/guide/freeform/welcome/mac) | Create two objects, link them and move one. | Handle offset, hit tolerance, snapping distance, connector clearance and zoom behavior. |
| 03 | [Obsidian Canvas](https://help.obsidian.md/plugins/canvas) | Connect notes, label the link and move them into a group. | Port affordance, text inset, attachment point and label occlusion when group bounds change. |
| 04 | [Heptabase](https://heptabase.com/) | Move from a whiteboard card to reading its source and back. | Board width lost to detail, line length, focus and restoration of reading position. |
| 05 | [Allume](https://allume.com/) | Descend through two nested boards. Return one level. | Thumbnail crop, transition anchor, duration, scale continuity and saved camera. |
| 06 | [TheBrain](https://www.thebrain.com/) | Change the focal item in a dense neighborhood. | Parent, peer and child separation, remaining context and movement of nearby labels. |
| 07 | [Milanote](https://milanote.com/) | Move between a board, a note and a nested board. | Visual weight of the object, icon-to-label gap, drag preview and drop highlight. |
| 08 | [Miro](https://miro.com/diagramming/) | Build a branching diagram and revisit it at low zoom. | Alignment guides, routing around objects, branch spacing and label simplification. |
| 09 | [OmniGraffle](https://www.omnigroup.com/omnigraffle/) | Attach a line, adjust its route and change its properties. | Magnet positions, snapping threshold, handles, inspector field alignment and unit precision. |
| 10 | [n8n](https://docs.n8n.io/workflows/components/nodes/) | Add a workflow node, inspect inputs and diagnose a failed run. | Port shape, selection outline, connector state, failure marker and retry placement. |
| 11 | [Make](https://www.make.com/) | Build a scenario with two routes and a filter. | Module diameter, connector separation, condition badge, branch clarity and insertion point. |
| 12 | [Dify](https://docs.dify.ai/en/cloud/use-dify/debug/step-run) | Inspect one node's inputs, run it and check its output or error. | Input and output hierarchy, empty values, run-state feedback and retained context. |
| 13 | [Node-RED](https://nodered.org/docs/user-guide/editor/) | Drag a node from the palette, wire it and inspect the result. | Palette density, wire grab tolerance, edit affordance, status line and boundary of the debug panel. |
| 14 | [Shortcuts](https://support.apple.com/guide/shortcuts-mac/welcome/mac) | Insert an action, edit a variable and reorder steps. | Inline token baseline, insertion gap, keyboard focus, field expansion and undo. |
| 15 | [Sketch](https://www.sketch.com/docs/interface-and-settings/the-mac-app-interface/) | Select a layer and change a numeric property. | Tree indentation, disclosure target, field alignment, stepping and multi-selection feedback. |
| 16 | [Figma Design](https://www.figma.com/design/) | Drill into a group, select a child and return to a parent. | Selection hierarchy, zoom-invariant handles, overlay placement and escape behavior. |
| 17 | [Xcode](https://developer.apple.com/documentation/xcode) | Navigate from a project item to an issue and back. | Sidebar collapse, active context, toolbar priority and auxiliary pane restoration. |
| 18 | [Raycast](https://manual.raycast.com/) | Find a command, reveal secondary actions and dismiss. | Search baseline, row padding, shortcut alignment, active result and restored responder. |
| 19 | [Linear](https://linear.app/docs/creating-issues) | Create an issue inline and edit it from a dense list. | Row height, hover actions, placeholder treatment, saved state and keyboard continuity. |
| 20 | [Safari](https://support.apple.com/guide/safari/welcome/mac) | Follow a link, return and revisit history through the keyboard. | Navigation grouping, back target, title compression, history menu and content restoration. |

## Pixel-level protocol

1. **Capture the real surface.** Record product, build or observation date, OS, viewport and window size, scale, locale, theme, zoom, input device and entry state. Prefer a running application. Use unscaled first-party imagery or video where necessary. Label an estimate and its uncertainty. A landing-page mockup cannot establish a live hit target, timing or hidden state.
2. **Calibrate.** Work from a lossless original. Keep crop offset, source dimensions and a known reference length. For macOS report points, backing pixels and verified view conversion. For web report CSS pixels, device pixel ratio, viewport and page zoom. Determine any additional image resampling separately. Never apply zoom twice. For the graph record world scale and camera transform independently. Unknown calibration permits image pixels and ratios only.
3. **Trace geometry.** At native scale and magnified, record outer frame, content box, visible ink, hit region, alignment guides, icon optical center, side bearings, baseline, padding, radius, border and separator widths, corner treatment and shadow falloff. Sample colors on known backgrounds. An antialiased edge pixel is poor evidence of a fill color.
4. **Measure behavior.** Record idle, hover, pointer-down, keyboard focus, selected, disabled, pending, success, error and cancellation where applicable. Probe hit slop, drag onset, escape paths, scroll boundaries, rapid re-entry and interrupted transitions. For motion give frame rate, frame numbers and uncertainty. Identify the exact cue that makes a state understandable. Avoid guessing easing functions or hidden implementation.
5. **Extract a reusable technique.** Compare two implementations with the same content. Explain what changes for different fonts, Chinese and Latin text, long labels, keyboard-only navigation, increased contrast, reduced motion and narrow windows. Translate the finding into an original layout rule, token, native control choice or input rule. Record a rejected alternative and why it failed.
6. **Verify against our own target.** Build the smallest isolated control. Check actual layout bounds, target size, behavior, accessibility tree and a magnified overlay against an approved Integritellent reference. Inspect every unexplained one-device-pixel drift in stable geometry. Separate text rasterization, vibrancy and motion variance. Exact agreement with a competitor is never the acceptance criterion.

### Required records

For each product, retain the source citation, annotated measurements from an actual control and its surrounding composition, at least one state transition, one transferable technique, one limitation and an adopt, adapt or reject decision. Store only permitted material. Where redistribution is restricted, retain the URL, timecode, measured values and an original reconstruction of the geometry.

For every control we intend to ship, maintain a row with the fields below. Link to the measured product cases and the relevant [official implementation guidance](TECHNOLOGY.md). No invented pixel values or completion checkmarks.

| Control and task | Measure | Implementation questions and failure test |
| --- | --- | --- |
| Window, toolbar and sidebar | Insets, title centering, icon spacing, row density, divider and collapse thresholds | What moves into overflow? Can a long project title obscure the next action? |
| Illustrated destination and path | Ink versus frame, perspective, focus ring, disclosure target and return animation | Can the user recognize and enter the child with one click, cancel a drag and return to the same point? |
| Buttons, search, command menu and filters | Baseline, glyph weight, key equivalent, padding, focus halo and pressed offset | Check input composition, escape priority, disabled state and mouse-to-keyboard handoff. |
| Node, edge, group and zoom | Anchor, route, label clearance, handle size and independent hit region | Two cards must expose a selectable connection immediately. Verify hover, keyboard selection, zoom, pan and dense overlap. |
| Inspector, editor and popover | Label column, field height, content width, anchor and screen-edge avoidance | Check unsaved edits, focus transfer, undo, failed save and text overflow. |
| Progress, alerts, history and recovery | Status placement, contrast, disclosure and interruption cost | Distinguish local edit, preview, actual execution and uncertain outcome. Count one action once. |

## Decision before drawing production controls

Record measurements as a table per interaction. Use one row per source and state. The minimum fields are product and version, capture or timecode, scale, coordinates, visible bounds, hit bounds, input and state change, observed technique, limitation, chosen rule and test. Add the relevant official control documentation, an isolated implementation and a verification image or trace. Use the same task and sample text on all candidates.

Before committing a direction, show two original alternatives for the illustrated entry and the nested graph. Verify the same path by click, keyboard and assistive technology. Include an interrupted drag, a moved object and a return across a reference. Keep the original composition and the reasons for rejecting its alternative with the decision. The shortlist is still unmeasured.
