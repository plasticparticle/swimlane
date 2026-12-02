# Swimlane

[![Build and test](https://github.com/plasticparticle/swimlane/actions/workflows/ci.yml/badge.svg)](https://github.com/plasticparticle/swimlane/actions/workflows/ci.yml)

![Swimlane showing an insurer's claim process across three pools, with the project files, tabs, overview map, and properties panel](docs/screenshot.png)

A native Linux app for drawing boxes and arrows, which the industry prefers
to call "business process modelling". It opens BPMN 2.0 files, including the
ones some other tool exported without bothering to include a drawing, renders
them as vectors at any zoom, and lets you edit them by hand or by telling
Claude or GitHub Copilot what you meant.

No Electron. No browser tab pretending to be an app. No account, no cloud
workspace, no "contact sales". It is a single binary that starts before you
have finished regretting the meeting that made the diagram necessary.

- **Notations:** BPMN 2.0 (processes, pools and lanes, choreography tasks,
  conversations), DMN decision models with their decision tables, CMMN case
  models, EPC, flowcharts, and value chains. If your organisation uses all
  six, our thoughts are with you.
- **Opens anything BPMN:** a file with no layout information gets arranged
  automatically, left to right, lanes as rows. You're welcome.
- **Vector all the way:** one painter draws the screen and the SVG, PDF, and
  PNG exports, so the export looks like the screen. A low bar that a
  surprising number of tools trip over.
- **AI built in:** ask about the open diagram, or tell the assistant what to
  change. Its edits arrive as one undoable step, for when it is confidently
  wrong.
- **Projects:** a folder with your diagrams, notes, images, and whatever
  else, which the assistant reads before answering.
- **Versions:** every save keeps a copy, because "final_v3_really_final.bpmn"
  is not a versioning strategy. Unsaved work survives a crash, too.
- **Tabs and links:** several diagrams open side by side, and a task can
  lead straight to the diagram, decision table, or note behind it.
- **Documentation:** one click turns a diagram and everything written on
  it into a web page for the people who refuse to install anything.
- **More than boxes:** Markdown notes, a data description, labels, and a
  colour on any element; sticky notes on the diagram; a search that
  highlights what it finds.
- **Scriptable:** every file operation also exists as a command without a
  window, so scripts and agents can do the modelling while you get coffee.

## Quick install

On Omarchy or any Arch-based system (you use Arch, we know, you mentioned it),
one line does it:

```sh
curl -fsSL https://raw.githubusercontent.com/plasticparticle/swimlane/main/install.sh | sh
```

Yes, that pipes the internet into a shell. The
[script](install.sh) is seventy lines, downloads the package from the latest
[release](https://github.com/plasticparticle/swimlane/releases), checks it
against the published checksum, and hands it to `pacman`, which asks before
it installs anything (and for your password, as is tradition). Swimlane then
shows up in the app launcher, and `.bpmn` files open with it. Run the same
line again to update.

Trust issues? Reasonable. Download the package from the release page and
install it yourself:

```sh
sudo pacman -U swimlane-*.pkg.tar.zst
```

Or build it from source, which `bin/install` does as a package
(`makepkg -fsi`):

```sh
git clone https://github.com/plasticparticle/swimlane.git && cd swimlane
bin/install
```

On other distributions, install Qt 6 (base, declarative, svg, wayland), a C++
compiler, and `make`, then:

```sh
bin/build
build/swimlane path/to/diagram.bpmn
```

Commitment issues? `bin/build` and run `build/swimlane` without installing
anything.

## Quickstart

```sh
swimlane examples/bike-order.bpmn     # open a diagram
swimlane examples                     # open a folder as a project
swimlane                              # start empty, or with the last project
```

1. **Look around.** Drag empty space to move, scroll to zoom, `Space` fits
   the whole diagram into the window. `L` switches between dark and light
   mode, for the one colleague who presents in light mode.
2. **Edit.** Click a shape in the palette, or drag it where you want it.
   Select an element to get quick actions beside it: continue with a task, a
   decision, or an end, connect it, delete it. Double-click anything to
   rename it. `Ctrl+L` (Auto layout) tidies up the whole diagram; `Ctrl+R`
   redraws only the flows and leaves your carefully placed shapes alone.
3. **Ask.** `Ctrl+K` opens the assistant. Try "Explain this process in plain
   words" or "Add an approval step by the manager before the invoice".
   `Ctrl+Z` undoes whatever it did, no hard feelings.
4. **Save and export.** `Ctrl+S` saves, `Ctrl+E` exports to SVG, PDF, or PNG,
   ready to be pasted into a slide deck and never looked at again. **Export**
   in the top bar also writes the documentation: see
   [Documentation](#documentation).

Opening a second diagram does not close the first: each gets a tab above the
canvas, with its own view and its own undo history. `Ctrl+Tab` walks through
them, `Ctrl+W` or a middle click closes one (it asks first if there is
unsaved work, it is not a monster).

## Projects

A project is a folder. That's it. There is no project file, no database, no
proprietary container: copy it, sync it, or put it in git like any other
folder. `Ctrl+Shift+O` opens an existing folder, `Ctrl+Shift+N` creates a new
one, and the Project panel on the left (`F`) lists what is in it.

- **Diagrams** (`.bpmn`, `.bpmn2`, `.dmn`, `.cmmn`, `.swim`, and `.xml` files
  that turn out to hold BPMN) open in Swimlane with a click.
- **Everything else** (Markdown notes, images, PDFs, the inevitable
  spreadsheet) opens in whatever app your desktop uses for it. Swimlane has
  no ambition to become a PDF viewer.
- **+** adds a new process (BPMN), decision model (DMN), case model (CMMN),
  or Markdown note, or copies files in. A new diagram asks for a name and is
  a file of the project from the first second, not a tab that hopes to be
  saved one day. You can also drop files onto the panel. A file with the
  same name is never replaced; the copy gets a number.
- Right-click a file to rename it or move it to the trash. Renaming keeps
  the ending unless you type another, takes the earlier versions along, and
  an open tab simply follows. Links from other diagrams to the old name do
  not follow; nobody is perfect.

Swimlane reopens the last project when it starts without a file. Hidden
folders and tooling folders such as `node_modules` are left out of the list,
for everyone's sanity.

With a project open, the assistant knows the whole folder: see
[The assistant](#the-assistant).

## Versions and undo

`Ctrl+Z` and `Ctrl+Shift+Z` step back and forth through up to 200 changes
since the diagram was opened. If you need more than 200, the problem is
upstream of the software.

Across sessions, every save keeps a copy of the diagram, and the first save
also keeps the file as it was before you touched it. **Versions** in the top
bar lists them by date and time. Picking one puts that state on the canvas as
a single step: `Ctrl+Z` brings back what you had, and the file itself only
changes when you save. The newest 60 copies per diagram are kept.

Inside a project the copies live in its hidden `.swimlane/versions` folder
and travel with the project. If git is already your history, add
`.swimlane/versions/` to `.gitignore`, but keep `.swimlane/palette.json`.
For a diagram outside a project the copies go to
`~/.local/share/swimlane/versions`.

The other files of a project are versioned too: Swimlane keeps a copy
whenever it notices one changed while the project is open. Notes (Markdown,
plain text, CSV, up to 512 KB) get up to 60 copies; images, PDFs, and
everything else up to 8 MB get 10. Right-click a file and choose **Earlier
versions…** to put an older state back; the state it had just before is
kept as well. Yes, that means `.swimlane/versions` holds a copy of every
such file. Disk space is cheap; that one diagram from March is not.

**After a crash.** Diagrams with unsaved changes are written to a recovery
folder every ten seconds. Leave in an orderly way and it is cleared; if
Swimlane (or the laptop battery) dies, the next start offers the unsaved
work back.

## Notes, data, and sticky notes

A box labelled "Check order" tells nobody what checking an order involves.
So select any shape, pool, lane, or flow, and the properties offer:

- **Notes**: free text in Markdown, for background, rules, and the open
  questions nobody wants to own.
- **Data**: the data used or produced there, as a table with one row per
  field: name, type, and what it means. **As text** shows the same as plain
  lines, for example `orderId: string - the shop's order number`.

An element that has either carries a small round mark in the accent colour:
on its top right corner, in the name strip of a pool or lane, or halfway
along a flow. Rest the pointer on the element to read what is stored. The
mark is part of the drawing, so it also appears in exports.

A **sticky note** (in the palette under Data & artifacts) is a coloured note
stuck onto the diagram itself, like on a real whiteboard but without falling
off overnight. Double-click to write on it, drag a corner to resize it, and
pick one of five colours in the properties.

All of this is saved in the BPMN file. Notes become the element's standard
`documentation`, which other BPMN tools show as well. The data description
is a second `documentation` with its own format, and a sticky note is a text
annotation with a colour attribute, so another tool shows it as a plain,
joyless annotation. The assistant reads notes and data with the diagram and
can write them.

## Colours, labels, and search

**Colours.** Select one or more shapes or flows and click a dot under
**Colour** in the properties; the crossed-out dot takes the colour off again.
The dots are the palette. **Edit…** (or the properties of the diagram itself,
with nothing selected) lets you add colours, rename them, change them, and
delete them. Elements point at a palette colour rather than carrying one of
their own, so changing a colour changes everything that uses it, and deleting
a colour quietly returns those elements to their usual look. A palette starts
with seven colours, which is six more than most process diagrams need.

A project has one palette for all its diagrams, kept in
`.swimlane/palette.json`. A change shows in the open diagram at once, in
other Swimlane windows within a couple of seconds, and in the other diagrams
when they are next opened; a colour deleted in one diagram is gone from all
of them. The first diagram in which you use a colour gives the project its
palette. Each diagram also carries a copy in its own file, so it keeps its
colours when it leaves the project. A diagram outside a project has just
that copy.

**Labels.** Short tags such as `manual` or `GDPR`, shown as pills in the
properties and in the hover card. Type one and press Enter; labels already
used elsewhere in the diagram are offered below the field, so you don't end
up with `manual`, `Manual`, and `manuel`. An element with labels carries the
same round mark as one with notes.

**Search.** `Ctrl+F` or `/` opens the search. Elements and flows that match
stay bright with a glow behind them, everything else fades into the
background where, frankly, much of it belongs. Every word you type has to
appear in the name, the kind of element, the notes, the data, a label, or
the name of the colour, so `manual` or `red` find what you tagged or
coloured. `Enter` and the arrow keys walk through the hits, `Esc` ends the
search.

To ask for exactly one label or colour, write `label:manual` or `color:red`
(quotes keep words together: `label:"needs review"`), or pick them from
**Filter** in the search bar. With a project open, the search also lists the
project's other diagrams that hold a match; a click opens that diagram with
the search still on.

In a BPMN file the colour and labels are attributes in Swimlane's own
namespace (`swim:color`, `swim:labels`, and `swim:palette` on the root). The
colour is also written the way bpmn.io-based tools such as Camunda Modeler
read it, so the diagram is coloured there too. It works the other way
round as well: a colour set in one of those tools joins the palette on
opening, named after its hex value until you give it a better one.

## Links between files

Any shape can lead somewhere: a call activity to the process it runs, a
business rule task to its `.dmn` file, a task to the note that explains it.
Under **Leads to** in the properties, type a path or pick a file of the
project. **Open**, or a double-click on the shape, follows the link: a
diagram opens in a new tab, anything else in the app your desktop uses for
it. Web addresses work too.

Wherever there is more behind a shape, it says so with a small tab on its
lower right corner, and a double-click goes there:

| Tab | Behind it | Double-click |
| --- | --- | --- |
| `DMN ↗`, `CMMN ↗`, `BPMN ↗` | a linked diagram | opens it in a tab |
| `≡ 4 ⌄` on the top middle | a decision table with four rules | opens the table editor |
| `+3 ↗` | a sub-process with three steps folded away | opens it up |

Such a shape is renamed with `F2`, since the double-click is taken.

A decision's rule count does two more things. **Hover** it and the rules
appear under the shape, at reading size whatever the zoom. **Click** it and
the table unfolds inside the shape, right in the diagram; whatever stood in
the way steps aside to the right or down. Click again to fold it back. The
unfolded state is saved with the file, and shows in exports too, which is
how you get a decision model that explains itself on one page.

## Documentation

**Export › Documentation as a web page** writes one self-contained HTML
file: the picture, then every element in reading order with its notes, data
table, labels, colour, decision table, link, and where the flow goes next.
Send it to the people who will never open a BPMN file, which is most
people. **Documentation as Markdown** writes the same as a `.md` file with
the picture as an SVG beside it, for wikis and repositories.

## Decisions and cases

Because one three-letter standard from the same committee is never enough.

**DMN.** A `.dmn` file opens as its decision requirements diagram:
decisions, input data, business knowledge, and knowledge sources, joined by
their requirements. A file without a drawing is arranged automatically. A
decision that holds a table carries a small grid in its corner; **Decision
table…** in its properties opens the table, where you edit cells, add and
remove rules, inputs, and outputs, and set the hit policy. Each change is
one undo step. Saving writes a `.dmn` file again.

**Try it** in the table editor adds a row of input values and shows which
rules apply and what comes out, with the others faded. It understands the
everyday entries: `"text"`, numbers, `true`/`false`, comparisons such as
`>= 1000`, ranges such as `[18..65)`, lists, and `not(...)`. A rule with
anything fancier is marked `?` rather than guessed at, and two hits under
UNIQUE are called out as the modelling mistake they are. It is a sanity
check, not a rules engine.

What Swimlane does not model in a DMN file from another tool (extension
elements, item definitions, contexts and other boxed expressions, vendor
attributes) is carried along and written back unchanged, as with BPMN.
The exception is a second drawing of the same model: Swimlane keeps one.

**CMMN.** A `.cmmn` file opens with its drawing: the case, stages, tasks,
milestones, listeners, entry and exit criteria, and case file items. What
stands in a stage or case moves with it. Saving writes a `.cmmn` file
again, as long as there is a case to put things in; connectors into a
criterion become its sentry. Both people still exchanging CMMN files have
been notified.

Both notations are also in the shape palette, to draw from scratch.

**Auto layout** arranges a decision model from left to right, and keeps
together what belongs together: every decision stands with its own input
data in a column to its left and its knowledge sources above it. The
decisions it requires come as such bundles in the column before, and the
decision everything leads to ends up on the right. Decisions that show
their table get the room they need.

**Group**, next to Auto layout in a decision model, also draws a dashed
outline around each decision and its inputs. That outline is DMN's own
Group artifact (since DMN 1.2), so it is saved in the `.dmn` file and other
tools show it too. Groups are in the shape palette as well, can carry a
name, and Auto layout keeps each one around what it surrounded. From the
command line: `{"op":"layout","groups":true}`.

**Auto layout** knows that a case model is boxes in boxes: every stage is
drawn around its own steps, the case plan around its stages, and what a
connector leads to stands to the right of where it comes from. `.dmn` and
`.cmmn` files also keep what their notations have no word for (links,
colours, labels, the name on a connector) in one attribute of Swimlane's
own, which other tools politely ignore.

## Flows and connection points

Every shape has four connection points, one in the middle of each side. A
new flow picks the pair that gives the shortest clean path: it goes around
other shapes, never through them, and two flows only ever share a stretch of
line when they leave the same shape or arrive at the same shape. No
diagonal lines. Ever. We have standards.

Select a flow to see its two ends and the connection points of the shapes it
joins. Drag an end to

- another connection point, which it snaps to,
- any other spot along the edge of the shape, where it stays, or
- a different shape, to reconnect the flow.

Where two flows cross, one of them steps over the other with a small bridge.
A file that arrives with flows drawn at a slant or straight underneath shapes
gets those flows redrawn on opening (the file itself changes only when you
save, so the crime scene is preserved).

An end placed by hand keeps its place when shapes move; "Route automatically
again" in the properties hands it back.

Think you can route better than the router? The path in between can be bent
by hand too. A selected flow shows a small bar on each stretch; drag a
stretch sideways and it stays there. Where it ends on a task or another
shape with straight sides, the end slides along that side; on an event or
gateway a short stub stays and the bend begins after it. When a shape moves,
the ends follow and the bends are kept as long as they still make sense;
otherwise the flow is routed afresh. `Ctrl+R`, Auto layout, and "Route
automatically again" give the path back to Swimlane when you admit defeat.

## Lanes and sub-processes

Select a lane and drag the bar on its lower edge to make that lane taller or
lower; the lanes below and the pool follow. A lane never gets lower than
what stands in it, so you cannot squash the accounting department, however
tempting. In a pool whose lanes run downwards the bar is on the right edge
and changes the width. **Move up** and **Move down** in the lane's
properties swap it with its neighbour, contents and all, for when the org
chart changes again.

A collapsed sub-process that has steps inside shows **Show the steps
inside** in its properties. That opens it up: the steps are arranged in the
order of their flow, the sub-process grows around them, and what stood to
its right moves over. **Close it again** hides the inside, which stays in
the file, out of sight and out of mind.

## Panels where you want them

Project, shapes, properties, and assistant are four panels, and none of
them is nailed down. Drag one by its title and drop it:

- on the **edge of a column** to stand beside it (assistant next to the
  properties, say, which is how a wide window starts out),
- on the **lower or upper part** of another panel to sit below or above it,
- on the **middle** of another panel to share its place as a tab,
- on the **other side** of the canvas, because you are left-handed, or
  contrary.

The line between a column and the canvas drags to change the width, the
line between two stacked panels to change their share. **✕** closes a panel;
its shortcut (`F`, `P`, `I`, `Ctrl+K`) or a right-click on any panel title
brings it back, and **Reset the arrangement** is there for regrets. The
arrangement is remembered.

## Lining things up, and not getting lost

Select two or more shapes and the properties offer **Line up**: left,
right, top, bottom, centred on one line, or spread with equal gaps. The
flows are redrawn to match. Your inner perfectionist may now rest.

When part of the diagram is outside the window, a small overview map
appears in the lower left corner with a frame around what you see. Click or
drag in it to move the view; `M` hides it.

## The assistant

The side panel talks to an AI through the command-line tool you already have
signed in, so there are no API keys to paste into yet another settings page:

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
to look at an image or the rest of a long note. It cannot run commands or
read outside the project folder. That said, everything in the folder may go
to the service you picked, so the project folder is not the place for the
salary spreadsheet.

With a project it can also work beyond the open diagram: change or create
other diagrams (`.bpmn`, `.dmn`, `.cmmn`, `.swim`) and write Markdown notes.
The AI tool itself still writes nothing. It proposes, and Swimlane does the
writing, only inside the project folder, never into hidden folders, and with
the earlier version of every touched file kept under its versions. A diagram
that is open in another tab is left alone until you bring it to the front.
These changes are saved at once and are not on `Ctrl+Z`; **Earlier
versions…** is the way back.

The conversation is remembered per project (in `.swimlane/chat.json`), so
the assistant still knows tomorrow what you argued about today. **Clear**
in the panel empties it.

While it works you can read along: which files it reads, what it searches
for, and the answer as it is being written, with a clock for the impatient.
Afterwards the steps fold away under **Show how it got there** on the
answer. What you do not get is the model's private thinking: Claude Code
does not hand that out, so Swimlane shows what was done, not what was
pondered. Copilot reports no steps at all, only the answer.

## Keyboard

Keyboard first, because reaching for the mouse is how diagrams take all
afternoon.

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
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / previous tab |
| `Ctrl+W` | Close the tab |
| Double-click a shape with a tab | Open what is behind it |
| `M` | Overview map |
| `Ctrl+K` | Ask the assistant |
| `Ctrl+F` or `/` | Search the diagram |
| `I` / `P` | Properties / shapes |
| `L` | Light or dark mode |
| `Esc` | Cancel |
| `?` | All shortcuts, in case this table was too long to read |
| `Q` | Quit (it asks first if you have unsaved work) |

Mouse, if you must: drag empty space to move the view, scroll to zoom (two
fingers on a touchpad pan, `Ctrl` + scroll zooms). `Shift`-drag selects an
area, `Alt` moves without the grid.

## Commands for scripts and agents

Everything the window does to files, without the window:

```sh
swimlane describe FILE [--json]       # elements and flows, without geometry
swimlane check FILE [--json]          # load the file, list modelling problems
swimlane export FILE OUT [--dark]     # render to .svg, .pdf, or .png;
                                      # .html or .md writes the documentation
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

Each command exits 0 or 1 and prints errors on stderr, like a well-raised
Unix tool. Operations are a JSON array, for example:

```json
[
  {"op": "add", "id": "Check", "type": "bpmn:userTask", "name": "Check order", "parent": "Sales"},
  {"op": "connect", "from": "Start", "to": "Check"},
  {"op": "layout"}
]
```

`swimlane skill install` teaches Claude Code to use these commands, so you
can ask it in any project to create or revise a process model, and then
take the credit.

## Files

- **`.bpmn`, `.bpmn2`, `.xml`**: BPMN 2.0. What Swimlane does not model
  (extension elements, expressions, vendor attributes from Camunda and
  others) is kept and written back unchanged. We don't understand it, but we
  respect it.
- **`.dmn`**: DMN decision models, read and written, foreign content kept.
- **`.cmmn`**: CMMN case models, read and written, foreign content kept.
- **`.swim`**: Swimlane's own JSON format. Case models, EPC, flowchart, and
  value-chain shapes need it, because BPMN files cannot hold them.

Saving is atomic, and opening a file never changes it.

## What it does not do yet

In the interest of managing expectations, a skill we picked up from all
these process diagrams:

- Evaluating decision tables for real. **Try it** covers the common
  entries, not full FEEL.
- Arranging the steps inside a sub-process to your taste. Opening one up
  places them in simple columns; the fine-tuning is on you.
- Keeping more than one drawing of the same DMN model.
- Undoing what the assistant wrote into other files with `Ctrl+Z`; those
  go back through their versions.
- Speaking more than English and German.
- Attending the process review meeting on your behalf. Under investigation.

## Development

```sh
bin/build      # qmake6 + make into build/swimlane
bin/test       # the Qt Test suite, offscreen
bin/install    # build the package and install it
```

C++ and Qt Quick, no CMake, no build system you need a diagram to
understand. `src/model` is the diagram, `src/bpmnio` reads and writes BPMN
XML, `src/otherio` does the same for DMN and CMMN, `src/docs` writes the
documentation, `src/layout`
arranges, `src/router` draws the flows, `src/renderer` paints, `src/canvas`
is the interactive surface, `src/project` is the project folder,
`src/history` keeps the versions and the palette, `src/ops` holds the edit
operations shared by the assistant and the commands, and `src/assistant`
runs the AI tools. The interface follows the Omarchy theme and language
(English and German so far; add a catalog in `src/i18n` and become
everyone's favourite contributor).

MIT licensed. Do what you like, just keep the lanes straight.
