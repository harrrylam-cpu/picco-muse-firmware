# Picco Store

The Picco downloads `index.json` from this folder (on `main`) and installs the
items it lists, checking each file against its `sha256`.

## App format

An app is one JSON file with a `type` and a `name`:

| type | fields |
| --- | --- |
| `checklist` | `items`: list of strings |
| `flashcards` | `cards`: list of `[front, back]` |
| `timer` | `minutes`: list of preset lengths |
| `quotes` | `lines`: list of strings (one a day) |
| `countdown` | `date` (`YYYY-MM-DD`), `label` |
| `dashboard` | `url`: an https address that returns plain text |

To publish one: add `apps/<id>.json`, then add an entry to `index.json` with
its `sha256` and `size` (or rerun the generator). Ids use a-z, 0-9, - and _.
Muse can write these files for you: ask it for "a Picco flashcards app about ...".
