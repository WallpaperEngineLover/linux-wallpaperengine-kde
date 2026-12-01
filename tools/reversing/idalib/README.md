# idalib helpers (run headless against a COPY of the database, never the GUI)

Small scripts that open `wallpaper64.exe` (a copy of `<ida cache>/wallpaper64_2842/wallpaper64.exe` + `.i64`, in the current directory) with
idalib and print one thing each. The container image has `IDADIR` / `PYTHONPATH` set (see the memory note "IDA headless setup").

    mkdir -p $SCRATCH/ida && cp <ida cache>/wallpaper64_2842/wallpaper64.exe* $SCRATCH/ida && cd $SCRATCH/ida
    ulimit -c 0        # a crashing idalib would otherwise hand a core dump to the host's crash handler
    python3 <repo>/tools/reversing/idalib/lwe_strx.py '^(autosort|fadesize)$'   # string -> functions that reference it
    python3 .../lwe_xrefs.py 0x1402091E0          # references to an address (vtable slots show up here)
    python3 .../lwe_disasm.py 0x140180150 0x140180300
    python3 .../lwe_calls.py 0x1400D5070          # D3DCompile call sites of a function with the argument set-up before them
    python3 .../lwe_callctx.py 0x1402308A0 0x1401D8DF0   # the instructions before every call to a target inside a function

Never name a script after a standard library module (`dis.py` shadowed `dis` and idalib died with a circular import). The per function
decompiles (`<ida cache>/wallpaper64_2842/dec_all/<addr>.c`) answer most questions without idalib: grep them first.
