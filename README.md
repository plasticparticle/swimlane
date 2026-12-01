# Swimlane

![Swimlane showing a bike shop's order process with two pools](docs/screenshot.png)

A native Linux viewer and modeler for business process diagrams. It opens
BPMN 2.0 files, including ones that carry no drawing at all, draws them as
vectors at any zoom, and lets you edit them by hand or by talking to Claude
or GitHub Copilot in a side panel.

- **Notations:** BPMN 2.0 (processes, collaborations with pools and lanes,
  choreography tasks, conversations), DMN decision models with their
  decision tables, CMMN case models, EPC, flowcharts, value chains.
- **Opens anything BPMN:** a file without layout information is arranged
  automatically, left to right, lanes as rows.
- **Vector all the way:** the same painter draws the screen and the SVG, PDF,
  and PNG exports.
- **AI built in:** ask about the open diagram or tell the assistant what to
  change. Its edits arrive as one undoable step.
- **Projects:** a folder holds your diagrams together with notes, images, and
  other files, and the assistant reads them when it answers.
- **Versions:** every save keeps a copy you can bring back.
- **More than boxes:** Markdown notes, a data description, labels, and a
  colour on any element, sticky notes on the diagram, and a search that
  highlights what it finds.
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
and travel with the project (add `.swimlane/versions/` to `.gitignore` if git
already is your history; `.swimlane/palette.json` is worth keeping). For a diagram outside a project they go to
`~/.local/share/swimlane/versions`.

Notes in a project (Markdown, plain text, and CSV files up to 512 KB) are
versioned too: Swimlane keeps a copy whenever it sees that one changed,
while the project is open. Right-click a note and choose **Earlier
versions…** to put an older state back; the state it had just before is
kept as well. Images, PDFs, and other files are not versioned.

## Notes, data, and sticky notes

Select any shape, pool, lane, or flow, and the properties show two more
fields:

- **Notes**: free text in Markdown, for background, rules, and open
  questions.
- **Data**: the data used or produced there, as a table with one row per
  field: name, type, and what it means. **As text** shows the same as plain
  lines, for example `orderId: string - the shop's order number`.

An element that has either carries a small round mark in the accent colour:
on its top right corner, in the name strip of a pool or lane, or halfway
along a flow. Rest the pointer on the element to read what is stored. The
mark is part of the drawing, so it also appears in exports.

A **sticky note** (in the palette under Data & artifacts) is a coloured note
placed on the diagram itself, for remarks to the reader. Double-click to
write on it, drag a corner to resize it, and pick one of five colours in the
properties.

All of this is saved in the BPMN file. Notes become the element's standard
`documentation`, which other BPMN tools show as well. The data description
is a second `documentation` with its own format, and a sticky note is a text
annotation with a colour attribute, so another tool shows it as a plain
annotation. The assistant reads notes and data with the diagram and can
write them.

## Colours, labels, and search

**Colours.** Select one or more shapes or flows and click a dot under
**Colour** in the properties; the crossed-out dot takes the colour off again.
The dots are the palette. **Edit…** (or the properties of the diagram
itself, with nothing selected) lets you add colours, rename them, change
them, and delete them. Elements point at a palette colour rather than
carrying one of their own, so changing a colour changes everything that uses
it, and deleting a colour returns those elements to their usual look. A
palette starts with seven colours.

A project has one palette for all its diagrams, kept in
`.swimlane/palette.json`. A change shows in the open diagram at once, in
other Swimlane windows within a couple of seconds, and in the other
diagrams when they are next opened; a colour deleted in one diagram is
gone from all of them. The first diagram in which you use a colour gives the
project its palette. Each diagram also carries a copy in its own file, so it
keeps its colours when it leaves the project. A diagram outside a project
has just that copy.

**Labels.** Short tags such as `manual` or `GDPR`, shown as pills in the
properties and in the hover card. Type one and press Enter; labels already
used elsewhere in the diagram are offered below the field. An element with
labels carries the same round mark as one with notes.

**Search.** `Ctrl+F` or `/` opens the search. Elements and flows that match
stay bright with a glow behind them, everything else fades. Every word you
type has to appear in the name, the kind of element, the notes, the data,
a label, or the name of the colour, so `manual` or `red` find what you
tagged or coloured. `Enter` and the arrow keys walk through the hits, `Esc`
ends the search.

To ask for exactly one label or colour, write `label:manual` or
`color:red` (quotes keep words together: `label:"needs review"`), or pick
them from **Filter** in the search bar. With a project open, the search
also lists the project's other diagrams that hold a match; a click opens
that diagram with the search still on.

In a BPMN file the colour and labels are attributes in Swimlane's own
namespace (`swim:color`, `swim:labels`, and `swim:palette` on the root).
The colour is also written the way bpmn.io-based tools such as Camunda
Modeler read it, so the diagram is coloured there too. Colours set in
those tools are not read into the palette.

## Decisions and cases

**DMN.** A `.dmn` file opens as its decision requirements diagram:
decisions, input data, business knowledge, and knowledge sources, joined by
their requirements. A file without a drawing is arranged automatically. A
decision that holds a table carries a small grid in its corner; **Decision
table…** in its properties opens the table, where you edit cells, add and
remove rules, inputs, and outputs, and set the hit policy. Each change is
one undo step. Saving writes a `.dmn` file again.

Swimlane writes what it models: names, descriptions, requirements, tables,
literal expressions, and type references. Anything else a DMN file from
another tool holds (extension elements, further diagrams, contexts and
other boxed expressions) is not written back, so save under a new name if
the file came from elsewhere. The copy kept under **Versions** has the
original either way.

**CMMN.** A `.cmmn` file opens with its drawing: the case, stages, tasks,
milestones, listeners, entry and exit criteria, and case file items. What
stands in a stage or case moves with it. Swimlane reads CMMN but does not
write it; an edited case is saved as a `.swim` file.

Both notations are also in the shape palette, to draw from scratch.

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

The path in between can be bent by hand too. A selected flow shows a small
bar on each stretch; drag a stretch sideways and it stays there. Where it
ends on a task or another shape with straight sides, the end slides along
that side; on an event or gateway a short stub stays and the bend begins
after it. When a shape moves, the ends follow and the bends are kept as long
as they still make sense; otherwise the flow is routed afresh. `Ctrl+R`,
Auto layout, and "Route automatically again" give the path back to Swimlane.

## Lanes and sub-processes

Select a lane and drag the bar on its lower edge to make that lane taller
or lower; the lanes below and the pool follow. A lane never gets lower than
what stands in it.

A collapsed sub-process that has steps inside shows **Show the steps
inside** in its properties. That opens it up: the steps are arranged in the
order of their flow, the sub-process grows around them, and what stood to
its right moves over. **Close it again** hides the inside, which stays in
the file.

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
| `Ctrl+F` or `/` | Search the diagram |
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
- **`.dmn`**: DMN decision models, read and written.
- **`.cmmn`**: CMMN case models, read only.
- **`.swim`**: Swimlane's own JSON format. Case models, EPC, flowchart, and
  value-chain shapes need it, because BPMN files cannot hold them.

Saving is atomic, and opening a file never changes it.

## What it does not do yet

- Writing CMMN files, and DMN content beyond requirements diagrams, decision
  tables, and literal expressions.
- Arranging the steps inside a sub-process to your liking is by hand; opening
  one up places them in simple columns.
- Resizing lanes in a vertical pool; Auto layout arranges those.
- Reading colours set in other BPMN tools.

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
