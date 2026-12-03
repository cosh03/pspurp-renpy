# Third-party parts

| Path | What | Licence | Source |
|---|---|---|---|
| `third_party/unrpyc/` | unrpyc, the Ren'Py script decompiler (`.rpyc` → text, its own restricted unpickler; never runs game code). Unmodified subset: `unrpyc.py`, `deobfuscate.py`, `decompiler/`, `README.md`, `LICENSE` | MIT (`third_party/unrpyc/LICENSE`) | [CensoredUsername/unrpyc](https://github.com/CensoredUsername/unrpyc) commit `3ae8334ed71a05535927dcc559663d3aca51215b` |
| `proto/DejaVuSans.ttf` | DejaVu Sans 2.37, Ren'Py's default font; the converter bakes it when a game uses the default font and ships none | Bitstream Vera licence + public-domain DejaVu changes (`proto/DejaVuSans-LICENSE.txt`) | [dejavu-fonts](https://dejavu-fonts.github.io/) |
| PSP player build | links pspsdk / newlib / zlib from the [pspdev](https://github.com/pspdev/pspdev) toolchain | BSD / zlib (their own licences) | pspdev |

Everything else (the converter `proto/*.py`, the player `proto/psp/`) is MIT, see `LICENSE`.

Ren'Py itself is not included and no Ren'Py or Python code runs on the PSP. Ren'Py is © Tom Rothamel and
contributors; PSPURP is not affiliated with the Ren'Py project.
