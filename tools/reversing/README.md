# Reverse Engineering Tools
These are the tools and binaries that I use for understanding what's going behind the scenes:

## d3dcompiler_47
A small shim to debug interactions with the d3dcompiler.
It's used to add extra information to wallpaper's themselves, like include processed shader before It's compiled
by d3d. Especially useful when something shader-related doesn't work so It can be inspected either manually
(with the logfile it creates) or in RenderDoc with shader names, source...

For it to work it has to live alongside the real d3dcompiler_74 dll renamed to d3dcompiler_47original.dll

## RenderDoc.cap
A base capture file that allows for Wallpaper Engine to run backgrounds, when used in conjunction with the
d3dcompiler_47 shim allows for taking captures of rendering, inspecting all the rendering performed by Wallpaper Engine.

## Function level pass tools
Per binary the tools build a table of every function and what the repo knows about it (notes in `$LWE_IDA_DIR/wallpaper64_2842/NOTES_function_pass_2026_11_12.md`, outside the repo):
- `ida_function_features.py`, `classify_functions.py`, `ida_decompile_range.py`: one JSON line per function, classes from hand made ranges, decompile of a range.
- `functions_table.py`: builds `functions.tsv` and marks the functions the repo cites by address; `functions_mark.py` sets status, our_code and notes by hand.
- `functions_bulk.py`: marks JsonCpp, STL, CRT and Windows plumbing by strings and imports; `--show` lists what is left.
- `functions_place.py`, `ida_vtable_owners.py`, `skim_function.py`, `constants_check.py`: placing functions in vtables, compact decompile view, constants against the sources.
- `onelines.py`: one line per function (declarations dropped, whitespace collapsed) for reading many small functions of a monolithic `dec_all.c` by status and size class.
- `readfn.py`: readable view of one function of a monolithic `dec_all.c` (declarations and the std::string/vector free boilerplate dropped), for the 20-100 KB handlers of the editor.
- `carry_notes.py`, `logic_diff.py`: carry the table of one build over to the next, then show what changed in the logic of the functions that moved along.
- `nearest_diff.py`: for the functions `carry_notes.py` could not match: diffs each against the most similar old function, so a changed constant or comparison shows even when the same line exists elsewhere in the old build.
- `condense.py`: the functions of a status next to their twins in the other binaries, then only the lines that decide something (comparisons, bit tests, constants, strings) and the numbers this repo does not have; `condense.py show` prints single functions. It finds changed numbers and conditions, it does not replace reading a function with `readfn.py`.
- `compact.py`: a function of the editor on one line without JSON and string plumbing, for reading many writers quickly.
- `flow.py`: like it but with the branches, map iteration, string growth, hash inserts and number formatting folded into one word each; `--list` prints the next unread rows of a list up to a budget of characters.
- `call_order.py`: the calls, strings and constants of a status' functions in the order of the text against their closest old function (`nearest_diff.py`'s index): what moved. The other tools compare sets of lines and miss that; a hit has to be read, blocks are laid out differently now and then.
- `ida_disasm.py <db.i64> <lo> <hi>`: disassembly of an address range (idalib, private copy of the database); used for constants the decompile hides (xmm operands, `.rdata` doubles such as the approxPolyDP epsilon of the puppet mesher).
- `cluster_functions.py <db> <status regex>`: groups the functions of a status by the shape of their decompile (one copy per class of a registry or enum writer falls into one group), `function_callers.py <db> <ea>...`: walks up the callers until one has strings, `functions_apply.py <functions.tsv> <mapping>`: sets status and notes from a tab separated file. Used for the unread tables of wallpaperui, ledextensions64 and resourcecompiler64.
- `panel_rows.py`, `editor_rows.py`: the rows (key, label, options, conditions) of an editor panel of wallpaperui.dll and the defaults it fills in.
