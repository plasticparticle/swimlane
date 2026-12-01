# Swimlane

![Swimlane showing a bike shop's order process with two pools](docs/screenshot.png)

A native Linux viewer and modeler for business process diagrams. It opens
BPMN 2.0 files, including ones that carry no drawing at all, draws them as
vectors at any zoom, and lets you edit them by hand or by talking to Claude
or GitHub Copilot in a side panel.

- **Notations:** BPMN 2.0 (processes, collaborations with pools and lanes,
  choreography tasks, conversations), EPC, flowcharts, value chains.
- **Opens anything BPMN:** a file without layout information is arranged
  automatically, left to right, lanes as rows.
- **Vector all the way:** the same painter draws the screen and the SVG, PDF,
  and PNG exports.
- **AI built in:** ask about the open diagram or tell the assistant what to
  change. Its edits arrive as one undoable step.
- **Projects:** a folder holds your diagrams together with notes, images, and
  other files, and the assistant reads them when it answers.
- **Versions:** every save keeps a copy you can bring back.
- **Scriptable:** every file operation also exists as a command without a
  window, so agents and scripts can read, check, change, and render diagrams.

## Quick install

On Omarchy or any Arch-based system:

```sh
git clone <this repository> swimlane && cd swimlane
bin/install
```

`bin/install` builds the app and installs it as a package (`makepkg -fsi`, it
asks for your password). Swimlane then shows up in the app launcher, and
`.bpmn` files open with it.

On other distributions, install Qt 6 (base, declarative, svg, wayland), a C++
compiler, and `make`, then:

```sh
bin/build
build/swimlane path/to/diagram.bpmn
```

To try it without installing anything, `bin/build` and run `build/swimlane`.

## Quickstart

```sh
swimlane examples/bike-order.bpmn     # open a diagram
swimlane examples                     # open a folder as a project
swimlane                              # start empty, or with the last project
```

1. **Look around.** Drag empty space to move, scroll to zoom, `Space` fits
   the whole diagram into the window. `L` switches the whole app between
   dark and light mode.
2. **Edit.** Click a shape in the palette on the left, or drag it to where
   you want it. Select an element to get quick actions beside it: continue
   with a task, a decision, or an end, connect it, delete it. Double-click
   anything to rename it. `Ctrl+L` (Auto layout) tidies up the whole diagram;
   `Ctrl+R` redraws only the flows and leaves the shapes in place.
3. **Ask.** `Ctrl+K` opens the assistant. Try "Explain this process in plain
   words" or "Add an approval step by the manager before the invoice".
   `Ctrl+Z` undoes whatever it changed.
4. **Save and export.** `Ctrl+S` saves, `Ctrl+E` exports to SVG, PDF, or PNG.

## Projects

A project is a folder, nothing more: there is no project file, so you can
copy it, sync it, or keep it in git like any other folder. `Ctrl+Shift+O`
opens an existing folder, `Ctrl+Shift+N` creates a new one (you choose its
name and place), and the Project panel on the left (`F`) lists what is in it.

- **Diagrams** (`.bpmn`, `.bpmn2`, `.swim`, and `.xml` files that hold BPMN)
  open in Swimlane with a click.
- **Everything else** (Markdown notes, images, PDFs, spreadsheets) opens in
  the app your desktop uses for it.
- **+** adds a new diagram, a new Markdown note, or copies files in. You can
  also drop files onto the panel. A file with the same name is never
  replaced; the copy gets a number.
- Right-click a file to move it to the trash.

Swimlane reopens the last project when it starts without a file. Hidden
folders and tooling folders such as `node_modules` are left out of the list.

With a project open, the assistant knows the whole folder: see
[The assistant](#the-assistant).

## Versions and undo

`Ctrl+Z` and `Ctrl+Shift+Z` step back and forth through up to 200 changes
since the diagram was opened.

Across sessions, every save keeps a copy of the diagram, and the first save
also keeps the file as it was before. **Versions** in the top bar lists them
by date and time. Picking one puts that state on the canvas as a single
step: `Ctrl+Z` brings back what you had, and the file itself only changes
when you save. The newest 60 copies per diagram are kept.

Inside a project the copies live in its hidden `.swimlane/versions` folder
and travel with the project (add `.swimlane/` to `.gitignore` if git already
is your history). For a diagram outside a project they go to
`~/.local/share/swimlane/versions`.

Only diagrams are versioned. Notes and other files are edited in other apps,
and Swimlane keeps no copies of those.

## Flows and connection points

Every shape has four connection points, one in the middle of each side. A
new flow picks the pair that gives the shortest clean path: it goes around
other shapes, never through them, and two flows only ever share a stretch of
line when they leave the same shape or arrive at the same shape.

Select a flow to see its two ends and the connection points of the shapes it
joins. Drag an end to

- another connection point, which it snaps to,
- any other spot along the edge of the shape, where it stays, or
- a different shape, to reconnect the flow.

Where two flows cross, one of them steps over the other with a small bridge.
A file that arrives with flows drawn at a slant or straight under shapes gets
those flows redrawn on opening (the file itself changes only when you save).

The flow bends around the shape to reach the side you chose. An end placed
by hand keeps its place when shapes move; "Route automatically again" in the
properties hands it back.

## The assistant

The side panel talks to an AI through the command-line tool you already have
signed in, so there are no API keys to set up:

| Service | Needs | Sign in |
| --- | --- | --- |
| Claude | [Claude Code](https://claude.com/claude-code) (`claude`) | run `claude` once |
| GitHub Copilot | Copilot CLI (`copilot`) | `copilot login` |

Pick the service at the top of the panel. With each message Swimlane sends
the names and structure of the open diagram (no coordinates) to that
service. The only thing the assistant can change is the open diagram, by
proposing edits that Swimlane applies and you can undo.

**Without a project** the assistant gets nothing else: it cannot run tools
or read files.

**With a project open** it also receives, with every message,

- the list of files in the project,
- the text of the notes and other text files (long ones are cut), and
- the structure of the project's other diagrams.

It can also read further files in the project folder on its own, for example
to look at an image or the rest of a long note. It cannot write files, run
commands, or read outside the project folder. So put into a project folder
only what the chosen service may see.

## Keyboard

| Key | Action |
| --- | --- |
| `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | Open / save / save as |
| `Ctrl+Shift+O` | Open a project folder |
| `Ctrl+Shift+N` | New project |
| `F` | Project files |
| `Ctrl+N` | New diagram |
| `Ctrl+E` | Export |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / redo |
| `Space` | Fit the diagram into view |
| `+` / `-` / `1` | Zoom in / out / 100 % |
| `Ctrl+L` | Auto layout: arrange shapes and flows |
| `Ctrl+R` | Draw all flows afresh, shapes stay |
| `F2` or double-click | Rename |
| `C` | Connect from the selected element |
| `T` / `G` / `E` | Add a task / gateway / end event under the pointer |
| `Del` | Delete |
| `Ctrl+C` / `Ctrl+V` | Copy / paste |
| `Ctrl+A` | Select everything |
| `Ctrl+K` | Ask the assistant |
| `I` / `P` | Properties / shapes |
| `L` | Light or dark mode |
| `Esc` | Cancel |
| `?` | All shortcuts |
| `Q` | Quit |

Mouse: drag empty space to move the view, scroll to zoom (two fingers on a
touchpad pan, `Ctrl` + scroll zooms). `Shift`-drag selects an area, `Alt`
moves without the grid.

## Commands for scripts and agents

```sh
swimlane describe FILE [--json]       # elements and flows, without geometry
swimlane check FILE [--json]          # load the file, list modelling problems
swimlane export FILE OUT [--dark]     # render to .svg, .pdf, or .png
swimlane layout FILE -o OUT           # arrange the diagram automatically
swimlane reroute FILE -o OUT          # redraw the flows, shapes stay in place
swimlane apply FILE OPS [-o OUT]      # apply operations; creates FILE if missing
swimlane ask FILE QUESTION            # ask the assistant; --apply saves its changes,
                                      # --project FOLDER gives it the project's files
swimlane project FOLDER [--json]      # the files of a project and their kind
swimlane versions FILE [--json]       # the saved states kept for a diagram
swimlane ops                          # the operation format and element types
swimlane skill install                # install the agent skill for Claude Code
```

Each command exits 0 or 1 and prints errors on stderr. Operations are a JSON
array, for example:

```json
[
  {"op": "add", "id": "Check", "type": "bpmn:userTask", "name": "Check order", "parent": "Sales"},
  {"op": "connect", "from": "Start", "to": "Check"},
  {"op": "layout"}
]
```

`swimlane skill install` teaches Claude Code to use these commands, so you
can ask it in any project to create or revise a process model.

## Files

- **`.bpmn`, `.bpmn2`, `.xml`**: BPMN 2.0. What Swimlane does not model
  (extension elements, expressions, vendor attributes from Camunda and
  others) is kept and written back unchanged.
- **`.swim`**: Swimlane's own JSON format. EPC, flowchart, and value-chain
  shapes need it, because BPMN files cannot hold them.

Saving is atomic, and opening a file never changes it.

## What it does not do yet

- DMN decision tables and CMMN case models.
- Opening up collapsed sub-processes that come without a drawing; their
  contents stay in the file, but are not shown.
- Hand-placed bends in the middle of a flow: you choose where a flow docks,
  the path between the two ends is routed for you.
- Resizing single lanes; resize the pool, or let `Ctrl+L` arrange it.

## Development

```sh
bin/build      # qmake6 + make into build/swimlane
bin/test       # the Qt Test suite, offscreen
bin/install    # build the package and install it
```

C++ and Qt Quick. `src/model` is the diagram, `src/bpmnio` reads and writes
BPMN XML, `src/layout` arranges, `src/router` draws the flows, `src/renderer` paints,
`src/canvas` is the interactive surface, `src/project` is the project folder,
`src/history` keeps the versions, `src/ops` holds the edit operations
shared by the assistant and the commands, and `src/assistant` runs the AI
tools. The interface follows the Omarchy theme and language (English and
German so far; add a catalog in `src/i18n`).

MIT licensed.
