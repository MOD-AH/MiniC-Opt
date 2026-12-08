# Cppify: a guide to the app

Cppify is an editor for MiniC (a subset of C) that shows what each stage of a compiler does to your program. Everything it shows comes from the real compiler (`MiniCCore`), run on your code each time you press Run.

## The window

### Toolbar
- **Run (⌘R)** compiles, optimizes and runs the program on every engine.
- **Stop (⌘.)** appears while a run is going, and ends the compile and the program. Programs are also stopped after 10 seconds.
- **Optimization On/Off** runs the chosen passes, or none (like `--no-opt`).
- **Bounds Checks On/Off** makes native code check every array index and stop on an out-of-bounds one, as the interpreter does. When off, a stray index silently reads or overwrites neighbouring memory.
- The timer shows how long the compile and run took. Hover over it for details. The status pill shows Ready, Compiling, or the outcome.

### Editor
- MiniC syntax highlighting, with line numbers and error markers.
- **Edit → Find (⌘F)** opens a find bar with replace.
- **● Edited** next to the file name means there are unsaved changes. New, Open, a sample or Quit will ask before discarding them.
- Putting the cursor on a line marks its instructions in Views → Assembly.

### Side panel
The preset (Correctness, Balanced, Classic, Optimized, Explorer), the lexer, parser and engine in use, and the passes in the order they run, each with how many changes it made.

### Dock tabs
| Tab | What it shows |
|---|---|
| **Output** | what the program printed, for each engine |
| **Problems** | diagnostics with their stable codes; click one to jump to its line |
| **Processing** | every pass's IR before and after, with each change and the reason the pass recorded |
| **Pipeline** | the stage chips, each with a dot for the last run (green: done, red: failed here, grey: not reached); click a chip to open what it produced. Below them, the passes or the Explorer grid |
| **Views** | the compiler's internals, below |
| **Language** | the MiniC subset, and every construct in your current program that MiniC doesn't have (useful after pasting C from elsewhere) |

### Views
| View | What it shows |
|---|---|
| **Tokens** | the token stream, plus the lexer's automaton sizes under Explorer |
| **AST** | the typed syntax tree |
| **Scopes** | the symbol table's scopes and what each declared: shadowing, frame slots |
| **CFG** | basic blocks and edges, with loops' back edges dashed. Click a block to mark its predecessors (dashed) and successors (solid). Entry and exit blocks are labelled. |
| **SSA IR** | static single assignment, phis highlighted. Click a line to see its value's definition (amber) and every use (blue). |
| **IR** | the optimized IR in the form chosen under Explorer: quadruples, triples, indirect triples, a DAG per block or SSA. Plus what the data-flow solver cost. |
| **Parser** | a table-driven parser's size and conflicts (Explorer) |
| **Assembly** | the ARM64 code. Click a `line N` marker to find its source line, or move the cursor to a source line to mark its instructions. A line with none says so: the optimizer removed or merged its code. |
| **Registers** | each name's live interval as a bar, with the register it got, or memory |
| **Compare** | every engine's output side by side; "All 6 agree" is the check |
| **Benchmark** | **Compare presets**: each preset's IR instructions and instructions executed on this program, against no optimization (a runtime error is named; a compile error is reported instead). Below it, each engine timed on this program |

## The Explorer preset
Pipeline → Preset → **Explorer** gives each compiler stage a menu of the textbook alternatives:
- the lexer;
- the parser, and its error recovery;
- the IR view;
- the data-flow solver;
- dominators;
- the optimizer;
- the execution engine;
- code generation;
- register allocation.

Every choice must leave the program's meaning unchanged, and the compiler's tests check that for each one. A warning under the grid says when one choice makes another irrelevant: for example, the Dragon book generator manages its own registers, so the register-allocation choice is ignored.

## Menus and shortcuts
| Menu | Items |
|---|---|
| **File** | New ⌘N, Open… ⌘O, **Open Recent**, Save ⌘S |
| **Edit → Find** | Find ⌘F, Find and Replace ⌥⌘F, Find Next ⌘G |
| **Samples** | the bundled example programs |
| **Build** | Run ⌘R, Stop ⌘. |

Settings (preset, Explorer choices, optimization, bounds checks) and the recent-files list are remembered between launches. The program's text never is: unsaved edits are protected by the prompts above, not by autosave.
