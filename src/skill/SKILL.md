---
name: swimlane
description: Read, check, change, lay out, and render business process diagrams (BPMN 2.0 .bpmn files, and .swim files for EPC, flowcharts, and value chains) with the swimlane command. Use when asked to create or edit a process model, review a BPMN file, or turn one into SVG, PDF, or PNG.
---

# Swimlane

`swimlane` is a desktop process modeler with commands that need no window.
Every command takes `--json`, exits 0 or 1, and prints errors on stderr.

- `swimlane describe FILE --json` lists elements and flows without geometry.
  Read this before changing anything, to learn the ids.
- `swimlane check FILE --json` loads the file and lists modelling problems
  (dangling flows, dead ends, unnamed activities).
- `swimlane ops` prints the operation format and every element type.
- `swimlane apply FILE OPS.json` applies operations in place; `-o OUT` writes
  elsewhere. FILE is created when it does not exist, so this also makes new
  diagrams. Pass `-` to read the operations from stdin.
- `swimlane layout FILE -o OUT` arranges the whole diagram automatically.
- `swimlane export FILE OUT.svg` renders to `.svg`, `.pdf`, or `.png`
  (`--dark` for a dark background).
- `swimlane project FOLDER --json` lists the files of a project folder
  (diagrams, notes, images) and their kind.
- `swimlane versions FILE --json` lists the saved states kept for a diagram
  (`--project FOLDER` when it belongs to a project). Each is a file that
  `describe` and `export` can read; copy one over FILE to go back to it.
- `swimlane FILE` opens the diagram in the window for the user; a folder
  opens as a project.

## Working with it

1. `describe` the file, then write a JSON array of operations.
2. Leave out coordinates; new elements are placed automatically. Add
   `{"op":"layout"}` when adding pools or lanes, more than three elements, or
   when restructuring.
3. Every element and flow takes the props `notes` (free Markdown) and `data`
   (the data it uses or produces, one field per line); `describe` returns
   them. `bpmn:sticker` adds a sticky note whose name is its text.
   They also take `labels` (a list of short tags) and `color` (the id or
   name of a palette colour; `describe --json` lists the palette as
   `colors`). `{"op":"color","name":"Urgent","value":"#E5534B"}` adds a
   colour to the palette, `"remove":true` deletes one.
4. `apply`, then `check`. Render with `export` and look at the result when
   the picture matters.

A new diagram, start to finish:

```sh
cat > ops.json <<'JSON'
[
  {"op":"add","id":"Pool","type":"bpmn:participant","name":"Order handling"},
  {"op":"add","id":"Sales","type":"bpmn:lane","name":"Sales","parent":"Pool"},
  {"op":"add","id":"Start","type":"bpmn:startEvent","name":"Order received","parent":"Sales"},
  {"op":"add","id":"Check","type":"bpmn:userTask","name":"Check order","parent":"Sales"},
  {"op":"add","id":"End","type":"bpmn:endEvent","name":"Order confirmed","parent":"Sales"},
  {"op":"connect","from":"Start","to":"Check"},
  {"op":"connect","from":"Check","to":"End"},
  {"op":"layout"}
]
JSON
swimlane apply order.bpmn ops.json && swimlane check order.bpmn && swimlane export order.bpmn order.svg
```

BPMN files keep what swimlane does not model (extension elements,
expressions, vendor attributes) across a round trip. EPC, flowchart, and
value-chain shapes need a `.swim` file.

`.dmn` files (decisions with their tables) and `.cmmn` case models are read
and written. `export FILE OUT.html` (or `.md`) writes documentation with the
picture, notes, data, and tables. Any element takes the prop `link`, the
path of another file it leads to. A `dmn:decision` takes the prop `table` (see `swimlane
ops`). Search terms in `describe` output are not needed: read the JSON.
