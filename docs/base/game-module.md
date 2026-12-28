# The game module interface

`zgame` is the contract between the program and a game. A game module gives the program one descriptor, a `ZGameModule`, that names the game, describes its discs and its data, names the converter that makes the data from the discs, registers its settings and controls, and supplies a `run` function and a few optional hooks. The program prepares everything a session needs (memory, files, settings, the window, rendering, input, debug panels, detectors) and then calls `run`, which returns an exit reason when the game ends. The interface is the header `base/include/zohar/zgame.h` and nothing else. The base has no implementation for it: the program in `app/` is the caller and the game module is the callee.

This page is written for someone who writes or maintains a game module. It explains what the descriptor and the run arguments mean, what the program does before and after `run`, what `run` is expected to do, and which parts of the contract are still shaped by having one game. Episode I's module, in `games/x1/port/x1_module.c`, is the example throughout.

[← Back to the index](README.md)

## One session, one process

A session is one run of a game, in a process of its own. The launcher lists the linked game modules, and when the user presses play it starts the program's own executable again with `--game ID` (`zp_spawn_self`, see [platform](platform.md)) and waits for it to exit. The child process runs `app_run_session` in `app/session.cpp` and ends when the game does.

A game module can rely on that. Its global variables start at their initial values, exactly once. Its threads are created once and are never unwound: when the session ends they stay parked until the process exits ([runtime](runtime.md)). Game code was written for a machine that loaded a fresh program at power-on, and a fresh process gives it the same start. The cost is that a game cannot return to the launcher inside one process, and the interface does not try to support it.

## The descriptor

The program finds a game's descriptor by its id. The list of descriptors is `app_games` in `app/main.cpp`. Each field of `ZGameModule` is constant data or a function, and every string and table it points to lives for the whole program.

| Field | Meaning |
| --- | --- |
| `id` | The game's id, such as `"x1"`. Selected with `--game`, used as the name of the game's data folder and of its project pack, and by convention in its settings keys (`game.x1.`) |
| `label` | A neutral label shown before any data is converted, as the launcher's heading for the game |
| `discs`, `disc_count` | The discs the game expects, as `ZGameDiscSpec` entries |
| `main_pack` | The file name of the main pack inside the game's data folder, such as `"main.zpk"` |
| `run` | Runs one session and returns an exit reason |
| `register_options` | Registers the game's settings in the registry and retires the keys of the settings it removed ([settings](settings.md)). May be null |
| `argument_help` | The lines that `--help` prints for the game's own arguments. May be null |
| `input_actions`, `input_action_count` | The game's controls, with the names and labels of the remapping screen and the settings file. Null for the input module's table of the console pad ([input](input.md)) |
| `stats_text` | Writes a short line of the game's own counters for the statistics line. May be null |
| `register_debug` | Declares the game's debug content: panels, actions, watch values and detectors. May be null |
| `where_text` | Writes where the play is, in one sentence, for a problem report or a tester's note. May be null |
| `state_text` | Writes the game's state in one sentence or as a short label. May be null |
| `fields_per_frame` | Display fields per logic frame of the game, 2 for a game that advances once every second field. 0 is taken as 2 |
| `in_battle` | True while a battle runs, from its start to its end, the fight and its result screens: the program's battle speed applies while it is. Main thread, at the program's turn between two rounds of the game's threads, which wait meanwhile. Null for a game without battles |
| `autosave_wait_reason` | Null when a save made now is one the game's own save screen could make and load back cleanly, otherwise the interface-string key of the reason. Main thread, at the main turn. Null for a game without the automatic save |
| `autosave_write` | Writes the save data the game's save screen would write into the autosave slot of its store and leaves the game's state as it was. Returns `Z_OK` or the error. Null for a game without the automatic save |
| `converter` | The game's converter: how its discs become its packs (see [The converter](#the-converter)) |
| `modding` | What the mod support needs of the game's files: its containers, the twins of changed files and its editable forms (see [The modding hooks](#the-modding-hooks)). Null for a game without mods |
| `abilities_to_set` | True for a game in which some learned abilities do nothing until they are set in a menu. While a game without them runs, the settings lists leave out `field.auto_set` |

| Field of `ZGameDiscSpec` | Meaning |
| --- | --- |
| `label` | A neutral label such as `"disc 1"` |
| `boot_file` | The name of the boot program on the disc of the release the module's code follows |
| `product_code` | That release's product code, which the launcher names when no converted data was found |
| `field_rate_millihertz` | The display field rate the game's data was made for, 59940 for 59.94 fields per second |
| `pack` | For a game whose discs are converted one by one: the file name of the pack that holds what only this disc has, beside the main pack, such as `"disc1.zpk"`. Its entries carry the disc's number as their tag. Null when the main pack holds everything |

The base depends on the field rate more than on any other field. The program sets the frame clock's field period from it ([runtime](runtime.md)), the display's pacing derives from it, and a replay is refused when its recording was made at another rate.

### The optional hooks

The four hooks after the controls let the program describe the game without knowing it. Each is called on the main thread, at the main turn, while the game's threads wait, so it may read game state freely.

`stats_text(buffer, size)` writes a short line of counters for the statistics that `--stats-every` writes to the log and the Performance panel shows. The text before a `|`, when there is one, names the game's state, such as a mode and a scene. With statistics on, the program asks for the line every frame and logs each change of that state with its time, which is how load and transition times are measured. Episode I writes `mode=N event=N | field-tasks=N`.

`register_debug()` declares the game's debug content through `zohar/zdbg_content.h`: panels for the debug panels (the code calls them the overlay, `zdbg_overlay`), actions with typed parameters, watch values and detectors ([debug panels](debug.md)). The program calls it once per session, before `run`, after the overlay exists, and also in a session without a window, so that actions given with `--debug-action` and detectors work in hidden runs too.

`where_text(buffer, size)` writes where the play is, in one sentence, such as "field place cf2130, the player in control" or "battle 12.3, turn 4". Problem reports and the problems hub attach it to every problem, so a tester's report says where it happened ([problems and reports](problems-and-reports.md)).

`state_text(buffer, size, detail)` writes the game's state. With detail 1 it is a sentence for the Performance panel. With detail 0 it is a short label, such as "field cf2130", which the hang watchdog keeps and puts into a hang report. When a game has no `state_text`, the program uses the part of its `stats_text` line before the bar.

## The converter

The data of a game comes from the user's discs, and only the game knows its discs. The descriptor's `converter` points to a `ZGameConverter`, five functions that the game's converter library provides (`games/<id>/convert`): Episode I's `x1_game_converter` and Episode II's `x2_game_converter`. The program never includes a game's converter header. It calls these functions in a fixed order, and the same order serves the launcher and `zconv` (`app/conversion.h`, the library `zohar_app_convert`).

| Function | What it does |
| --- | --- |
| `identify(disc, out)` | Says what a disc is (below): `out->disc` is its index in the descriptor's `discs`, or -1 for a disc of another game. For a disc of the game it also gives the release, the program, whether the module's code plays that program (`supported`), whether the disc is complete, the catalog's name of its data (`variant`) and notes in the converter's words |
| `convert_disc(disc, job)` | Writes the packs of one disc into the game's data folder and lists in the job the packs it wrote. A pack that was complete and kept as it was is not listed. A stop request leaves what was written, and the next call continues where it stopped (`Z_ERROR_BUSY`). A disc of another game is refused with `Z_ERROR_NOT_FOUND`, a disc that is not complete with `Z_ERROR_UNSUPPORTED` unless the job skips the checks |
| `build_render_pack(job)` | Builds the render pack in the folder from the packs there. A stopped build leaves no file |
| `render_pack_current(folder)` | True when the render pack in the folder was built by this converter from the packs that are there now. The render pack's identity is made from the identity of the pack it is built from and the versions of the twin formats, so a new main pack or a new converter makes it old |
| `data_identity(folder, out)` | Says what the packs in the folder were converted from, read from their manifests: the program, the catalog's names of the data and whether the module's code plays that program. `Z_ERROR_NOT_FOUND` without a main pack |
| `bytes_done(disc, folder)` | The bytes in the folder that a conversion of this disc continues from or keeps: the parts of its own packs and a finished common pack of the same data. The check of the free space takes them off what the disc needs |

### Identifying a disc

A disc is identified by its structure, not by hashes. Its boot program's name is the product code of its release, and the converter keeps the releases of its game in every region it can confirm (`zgc::Release`, `engine/include/engine/zgc_release.h`): a disc whose boot program is one of them is a disc of the game. Each release names the program it runs, the product code of the release's first disc, so that both discs of a two-disc release carry one program. The program decides two things: the game starts only from data of a program its code plays (`supported`): one, or several when the code follows the differences of another release's program behind a switch of the release, and the saves are kept by program, so that every variant of one program shares them and another program's saves stay apart.

The structure check comes next: the game's archive groups must open and parse and, for a program the code plays, the files that the code reads on its way to the title screen must be there. A disc that passes is complete and is converted. A disc that fails is refused, and the notes name what is missing. The job's `skip_checks` converts such a disc all the same, as far as its archives can be read, for an expert's study of a damaged or reworked disc (`zconv convert --skip-checks`).

Last, the hashes of the boot program and of the archive directories are looked up in the converter's catalog of known variants. The catalog names the data, such as `SLUS-20469` or `Undub v1.0b`, and decides nothing: a complete disc that no entry names is converted as untested, and the launcher and `zconv` say so. A disc of a program the code does not play is converted too: the launcher shows that the game does not start from it, and a session refuses its data unless the program is started with `--start-unsupported`. Each game's conversion page lists its releases, its catalog and the files it checks.

A `ZGameConvertJob` carries the data folder, whether the checks of a disc are skipped, a progress callback and a stop request, both called on the converting thread between files. Progress names its stage: `convert` while the disc is read, `verify` while a written pack is checked and `render` while the render pack is built, with the files and bytes done and in total. The converter fills in the packs written, the files written and those kept from an interrupted run, and its words for a failure.

The program's steps (`convert_game_disc`) are: refuse a disc that is not complete (unless the caller skips the checks) or one that does not fit on the drive, `convert_disc`, check every pack written by reading each entry back against its content hash and the manifest's entry count (`verify_pack`), and build the render pack when `render_pack_current` says the one in the folder is missing or old. Before them `match_disc` opens the disc and asks the converter of every game whose disc it is. `game_data_state` reads what of a game's data is in its folder: the main pack, whether the render pack is there and current, for each disc whether its data are there (its own pack, or the main pack for a disc without one), and what the data were converted from (`data_identity`). A game can start with the main pack, a current render pack and the data of at least one disc, when the data are of a program its code plays.

## The modding hooks

The mod module ([mods](mods.md)) knows no game. What it needs of a game's files the descriptor's `modding` gives, a `ZGameModding` that the game's converter library provides beside its converter: Episode I's `x1_game_modding` (`games/x1/convert/x1_modding.cpp`) and Episode II's `x2_game_modding` (`games/x2/convert/x2_modding.cpp`). The same hooks serve the session, the launcher and tools.

| Field | What it does |
| --- | --- |
| `version` | A number that changes when the hooks give other bytes for the same input. It is part of the identity of every generated layer, so a new version builds the layers again |
| `is_container(path)` | Whether the game reads the file as a list of members by their places, so that a mod may replace member n as `<path>#<n>` |
| `split(path, data, size, member, user, error, size)` | Calls `member` once per member, in order, with the member as the game takes it (a packed member expanded). Returns the count or a negative error |
| `join(path, original, size, members, count, out, user, error, size)` | Writes the container that holds `members` in place of those of `original`. A member equal to the one `split` gives keeps its stored form, so the members of a split join back byte for byte. The count must be the original's |
| `feeds_twins(path)` | Whether the twins depend on the bytes of the path: a file with a twin, or one that the twin builder reads for the twin of another |
| `build_twins(job)` | Writes into `job->writer` the twins of `job->changed` and of the files whose twins depend on them, with the path entries the game looks them up by, reading every file through `job->files` (the game's packs, the mods and the recomposed containers). Twins whose inputs did not change are not built |
| `export_forms(files, path, data, size, form, user, error, size)` | Writes the editable forms of a path, the keys `<path>.edit\<name>` (in a mod folder below the folder of their kind, [the layout of a mod](mods.md#the-layout-of-a-mod)), one call of `form` per file with its name. Returns their number, 0 for a path without editable forms |
| `import_forms(files, path, data, size, forms, count, replace, entry, user, error, size)` | Builds from the edited forms of a path: `replace` gives new bytes for the path (a file or a member), `entry` gives entries of the generated layer, such as a twin and its path entry, which take the place of the twin builder's of the same keys. `Z_ERROR_UNSUPPORTED` when the hook knows none of the forms |
| `text_export(files, paths, count, row, user, error, size)` | Gives every row of the game's text ([text tables](text-forms.md)): for each text the table it belongs to, its id, its context, its text in the readable form and the game path or table it lies in. `paths` lists the game's files |
| `text_import(files, rows, count, file, problem, user, error, size)` | Writes the game's files with the texts of `rows`: `file` once for each game file it rewrites whole and each table of the program it gives the changed entries of, `problem` once for each row it refuses, with its index and the reason. A text equal to the game's changes nothing |
| `table_export(files, table, user, error, size)` | Gives every data table of the game ([data tables](table-forms.md)): for each table its name, the game paths its records lie in, its columns (the first `id`) and its rows of cells in the readable form, as `files` gives the files |
| `table_import(files, cells, count, file, problem, user, error, size)` | Writes the game's files with the values of `cells` (each a table, an id, a column and a value): `file` once for each file or container member it rewrites, with its whole bytes, `problem` once for each cell it refuses, with its index and the reason. A value equal to the game's changes nothing |
| `glyph_patch(files, patch_path, file, note, user, error, size)` | Applies a glyph patch (`engine/include/engine/zgc_glyph_patch.h`) to the font it names, as `files` gives it, and calls `file` for the font file, its twin and the twin's path entry |

Both games give their models as glTF ([models as glTF](model-forms.md)) and their sound as WAV ([sound as WAV files](sound-forms.md)). The pictures of a path's twin, `<path>.edit\NN.png`, are no form for `import_forms`: the renderer reads them by their path while the game runs. `export_forms` and `import_forms` may be null, and a kind of form is added by the game's hooks alone: the extraction and the generated layer call them for every path. The converters' twin builders read their files through `zgc::TwinSource` (`engine/zgc_twin_source.h`): the entries of a main pack for the render pack, or the game's files with the mods mounted for `build_twins`, with the same code for both. The containers that both games share, the offset archives and the chunk lists of the effect files, are split and joined by `engine/zgc_container.h`. The pictures that `zmod extract` writes beside a path come from its twin, which the tool finds by the render pack's path entries and the content keys of the bytes, without a hook. The text hooks serve `zmod extract`, `zmod check` and the generated layer ([text tables](text-forms.md)): Episode I's (`games/x1/convert/x1_text_forms.cpp`) read and write its script volumes with `games/x1/convert/x1_script_volume.cpp` and its program's tables, Episode II's (`games/x2/convert/x2_text_forms.cpp`) its message libraries, movie captions and program's tables, and both games' glyph patches use `engine/convert/zgc_glyph_patch.cpp` with the layout of their fonts. The table hooks serve the same three and the conflicts of the mods ([data tables](table-forms.md)); they describe each table's records with the layouts of `engine/include/engine/zgc_data_table.h`, which reads and writes every cell, Episode I's are `games/x1/convert/x1_table_forms.cpp` and `x1_terminal_tables.cpp` ([data tables of Episode I](../x1/data-tables.md)) and Episode II's `games/x2/convert/x2_tables.cpp` ([data tables of Episode II](../x2/tables.md)). Either may be null for a game without data tables.

## The run arguments

`run` receives a `ZGameRunArgs`. Every pointer in it stays valid until `run` returns, and the program owns everything it passes in: the game must not destroy the file system, the registry, the render context or the debug panels.

| Field | Meaning |
| --- | --- |
| `files` | The file system with the game's packs and the overrides mounted ([files](files.md)) |
| `config` | The settings registry, loaded from the settings file and the command line |
| `render` | The render context, with its render thread running ([rendering](render.md)) |
| `overlay` | The debug panels, or null in a session without a window surface |
| `service`, `service_user` | The program's turn. The game calls it once per round of its threads, on the main thread. It returns false when the user asked to quit |
| `look_for_discs` | Looks again for the packs of the discs that were not converted when the session started (a pack counts only when it opens at its final name; one still being written is never mounted), mounts a pack that has appeared and returns the mounted discs: bit n for disc n of the game's list, set for a disc without a pack of its own too. The program looks about once a second whatever the game's call rate (in a deterministic run it counts that second in frames that have run) and gives the last answer between looks. The game calls it, with `service_user`, only where the original polled the drive for a disc that is not there. Null when the game has no disc packs |
| `wait_for_disc` | Called while the game waits for a disc, with `service_user` and the disc (1 for the first disc of the list); the program shows a line over the game's screen in the interface language, which says that the disc is converted in the launcher and the game goes on by itself. 0 takes the line away. It may be called every frame |
| `debug_break` | A break request for the game's own debugger, such as the name of a script method (`--script-break`), or null |
| `frame_limit` | For automated runs: stop after this many frames (`--frames`), or 0 for no limit |
| `argc`, `argv` | The game's own arguments: `argv[0]` is the game's id, then one `KEY=VALUE` per `--game-arg`, in the order given |
| `report_path` | For automated runs: the file of the run report (`--report`), or null |
| `autosave_on` | Whether the automatic save is on now, called with `service_user` from the game's threads, so that a game's save screens show the autosave entry. Null when the program has none |
| `save_anywhere_on` | Whether the player may save away from the game's save points (`saves.save_anywhere`), called with `service_user` from the game's threads: the game's menu then offers its save screen wherever the menu opens. Null when the program has no such setting |
| `quick_heal_on` | Whether pressing R3 in the field heals every party member to maximum HP (`field.quick_heal`), called with `service_user` from the game's threads. Null when the program has no such setting |
| `quick_heal_priority` | Which resource quick heal uses first (`field.quick_heal_priority`: `ZGAME_QUICK_HEAL_ITEMS_FIRST` or `ZGAME_QUICK_HEAL_SKILLS_FIRST`), called with `service_user` from the game's threads. Null defaults to items first |
| `quick_heal_notice` | Reports the outcome (`ZGAME_QUICK_HEAL_*`) and counts (`items_used`, `ep_spent`) of a field quick heal so the program can show a short localized notice over the picture. Called with `service_user` from the game's threads. May be null |
| `auto_set_on` | Whether an ability learned in play is set in a free slot by itself (`field.auto_set`), called with `service_user` from the game's threads. Null defaults to false |
| `program` | The label of the program the mounted data were converted from (`ZGameDataIdentity.program`), which keys the game's saves, or null when the converter could not tell; the game then takes the program its code follows |

### Exit reasons

| Reason | Value | Meaning |
| --- | --- | --- |
| `Z_EXIT_QUIT` | 0 | The user quit, or the frame limit was reached |
| `Z_EXIT_TO_LAUNCHER` | 1 | Back to the launcher. Defined, but neither the program nor any game returns it |
| `Z_EXIT_ERROR` | 2 | The session failed |

The exit reason of `run` becomes the exit status of the session's process, which the launcher logs. A limited run (`--frames`) ends with `Z_EXIT_ERROR` instead when graphics errors were counted or fewer frames than asked for were drawn, so that an automated check fails on either.

## The automatic save

The program counts play time as the game's logic frames, so pause, the background and the game's speed are taken into account. When the interval of `saves.autosave_minutes` has passed (or the debug action `saves.autosave` asks), it asks `autosave_wait_reason` at every main turn. Once the game has allowed a save for one second of play without a break, it calls `autosave_write` (`app/autosave.cpp`). A failed save is tried again after a minute of play. Deterministic runs save only with the test setting `saves.autosave_test_seconds` or the action. When the save is written the program shows a short notice through the session's notice, unless `saves.autosave_notice` is off. Episode I allows a save in the field with the player in control under the conditions in which the field accepts START and TRIANGLE. Episode II allows one in the field under the conditions in which the field loop opens its menu. The slot is `ZSV_SLOT_AUTOSAVE` ([saves](saves.md#slots-and-stores)).

## A session from the program's side

`app_run_session` prepares the session in a fixed order. A game module sees the results, and the order explains what is ready when its functions are called.

1. It reserves the game memory range with `zmem_reserve`, before anything else takes address space ([game memory](memory.md)). If the system refuses, the session ends with a message.
2. It finds the descriptor by id, starts the platform layer and opens the run log ([logging](logging.md)).
3. It registers the interface strings and the settings: the program's display and interface options, the game's controls (`zi_set_actions`), the input options, the game's options (`register_options`), the debug options and the override list, and declares the keys of the other games as owned elsewhere (`zcfg_owned_elsewhere`). Then it loads `settings.toml`, applies the command line's settings for this run only and sets the interface language.
4. It creates the file system with two workers and mounts the main pack (`data/<id>/<main_pack>` in the user folder, or `--pack`), the pack of each disc that has one (a disc that was not converted is only logged: the game asks for it when the play reaches it), the render pack beside it, the project pack `<id>.project.zpk` beside the program and the overrides. A missing main pack ends the session with a message to the user, and so does a missing or damaged project pack (`session.start.no_program_files`); a missing render pack is a warning. When the main pack has the descriptor's name, the converter's `data_identity` says which program the data are of: data of a program the module's code does not play end the session with a message (`session.start.unsupported_program`) unless the program was started with `--start-unsupported`, and the program's label goes to the game as `ZGameRunArgs.program`.
5. It creates the window, and the render context with its render thread. With a native surface it creates the debug panels.
6. It starts the debug wiring: the problems hub's log bridge, the problem report, the program's own debug content and then the game's `register_debug`, and the panels' saved layout.
7. It starts the detectors and the hang watchdog, and queues the actions given with `--debug-action`.
8. It starts input, with the pads held at rest for `--no-input`, connects the free camera to the window and the input, and, for `--replay`, opens the recording and refuses it when it was made with another game id or at another field rate.
9. It sets the frame clock's field period from the first disc's field rate. For `--step` it puts the clock into the step mode, the sound into stepped mixing and fixes the date. A hidden run that is not stepped mixes its sound and plays it nowhere.
10. It starts the display options, the settings autosave and the in-game settings page.
11. It fills `ZGameRunArgs`, starts the run report for `--report`, and calls `run`.

After `run` returns, the game's threads are parked. The program stops the detectors and the watchdog, writes the run report (with the game's section, see below), lets the render thread draw and show the last frame, takes the last captures, prints the state hash for `--state-hash`, decides the exit status, puts back the settings held for this run, saves the settings file and returns. Nothing the game's threads could still touch is torn down, and the process ends right after.

## A session from the game's side

`run` is called once per process, on the main thread. What it must do is start the game and keep the main thread inside the game's thread rotation until the game ends. Episode I's `run` shows the usual shape:

1. keep the run arguments for the rest of the session (`x1_session`), so that any part of the game can reach the file system, the render context and the frame limit.
2. read the game's own arguments (`x1_boot_read_arguments`) and settings.
3. add its section to the run report when `report_path` is set (`x1_run_report_start`, which calls `zreport_add_section`). The program writes the report. The game only contributes its part ([problems and reports](problems-and-reports.md)).
4. hand the file system to its file layer, mount its text and prepare its code overlays.
5. call the game's own entry, which creates the cooperative threads, gives them a main turn, and runs them with `zrt_coop_run` until one asks to exit.
6. return the exit reason those threads stopped with.

The main turn is where the game calls `service`. Episode I's `x1_session_main_turn` calls it, and when it returns false asks the threads to exit with `Z_EXIT_QUIT`. In the same turn it runs the queued debug actions that touch no game record, which may run at any frame since every game thread waits there. The frame limit is the game's to enforce: Episode I counts the frames it submits (`x1_frame_flip` in `games/x1/port/x1_frame.c`) and asks for exit at the limit.

A game with discs in separate packs, as Episode II, uses the two disc callbacks. At the start it hands them and `service_user` to its file layer. In its disc-change loop it calls `wait_for_disc` with the disc it needs and `look_for_discs` every frame while the disc is absent, reads the mounted discs again from the mask that comes back, and calls `wait_for_disc` with 0 when the loop ends.

The rules for a game module follow from this:

- `service` must be called on the thread that called `run`, which is the only thread where the platform's events may be handled. A game calls it from the main turn of its cooperative threads, while none of them runs.
- `service` should be called once per logic frame. Input is latched there, captures are taken there, and the watchdog's beat comes from there. A game that stops calling it for ten seconds is reported as hung.
- A game must not create a window, read the platform's events or touch the graphics device directly. It draws through the render context and reads input through the input module.
- A game must not destroy anything it was given, and must not keep pointers from `ZGameRunArgs` past the process. It never needs to, since the process ends with the session.

## What is still shaped by one game

The interface is meant for three games. Several parts of the program around it still call Episode I directly or assume what Episode I happens to need. Each of these is a known limit, and each needs work before a second game module can run.

- **The list of games is fixed at build time.** `app_games` in `app/main.cpp` holds `x1_game_module` and `x2_game_module`, and the program includes each game's module header to get them. Adding a game means adding it there.
- **Saves in the launcher are Episode I's.** The launcher's save section is drawn only for the id `"x1"` and calls Episode I's save card functions directly to import and export saves. The save service itself is in the base ([saves](saves.md)), but nothing in the descriptor describes a game's saves.
- **The field rate is the first disc's.** The program reads `discs[0]` for the field rate and the replay check. The session mounts the pack of every disc, and which disc is in play is the game's business: Episode II selects it in the file system (`zfs_set_disc`) from the discs that are converted ([files](files.md)).
- **`label` and `boot_file` of a disc are not read by the program.** The launcher names a disc by its number, and each converter identifies its discs by its own table of boot programs and hashes.
- **The interface strings of a game live in the program.** A game has no hook to register its own interface strings. The English texts of Episode I's debug panels, tester tools and detectors are in the program's English language file, `app/lang/en.toml`.
- **The pack names are the same for every game.** The session always mounts `render.zpk` beside the main pack and `<id>.project.zpk` beside the program, whether the game has such packs or not. A game without them gets a warning in the log.
- **No return to the launcher.** `Z_EXIT_TO_LAUNCHER` is defined and unused. A game that wants to offer "back to the launcher" cannot do so.

None of this affects how a game module is written inside its own folder. It affects the program's side, which has grown around one game and will need these entries when the second arrives.

## How it is checked

A short session of the real program runs a small test pack through `app_run_session` and Episode I's `run` for a few frames, ended by the frame limit. Registering every game's strings and options through the descriptors is exercised by `--check-language` on the shipped language file ([automated checks](../guide/checks.md)).
