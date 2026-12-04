<p align="center"><a href="https://github.com/cosh03/pspurp"><img src="https://raw.githubusercontent.com/cosh03/pspurp/main/assets/brand/pspurp-logo-horizontal-2x.png" width="568" alt="PSPURP – PSP Ultimate Revival Project"></a></p>

# PSPURP Ren'Py player (experimental)

**Play Ren'Py visual novels on a custom-firmware PSP: a PC-side converter that turns a Ren'Py game into a compact
PSP format, and a native PSP player (C, sceGu) that runs it. No Ren'Py and no Python run on the PSP.**

Website: https://pspurp.quire-studio.com · App: [cosh03/pspurp](https://github.com/cosh03/pspurp) (imports,
converts and syncs games for you; this repository is its Ren'Py engine)

## How it works

1. **Converter** (`proto/convert.py`, Python 3 + Pillow + numpy + ffmpeg). Reads the game **without running any of
   its code**: RPA archives through a restricted unpickler, `.rpyc` scripts through
   [unrpyc](https://github.com/CensoredUsername/unrpyc), then compiles a subset of the Ren'Py script and screen
   language into bytecode. Pictures become tiled 16-bit textures, music MP3 for the PSP's decoder, sounds/voice
   PCM, movies PSP video (PSMF), fonts glyph atlases at the size they appear on the PSP. It writes a
   `report.txt` with everything it could not convert.
2. **Player** (`proto/psp/`): dialogue, choices, the game's own look (fonts, text box, name box), transitions,
   simple ATL, text effects, music / sound / voice, movies, the game's simple screens (menus, imagemaps, timed
   choices) driven by buttons, an on-screen keyboard when the game asks you to type (a name), saves, history,
   skip, sleep and resume, Small / Normal / Large text.

What's not there (yet): Python beyond simple variables, custom
displayables, drag and drop, Live2D, 3D. The PSPURP app checks a game before converting and tells you whether it
works, mostly works, may not work or won't run.

## Use

```sh
python3 -I proto/convert.py <game folder> <out folder>      # the folder holding game/ (or game/ itself)
```

Options: `--set name=value` (a variable / persistent / config value the game sets in Python), `--movies off`
(movies as still frames), `--layers a,b,master,c` (layer order when the game builds it in code). Environment:
`JOBS` (parallel media conversions, default 4), `FONT_MIN` (smallest dialogue text in px, default 13),
`MOVIE_KBPS` (default 600), `TILE` (texture tile size, default 512).

Copy the out folder and the player's `EBOOT.PBP` to the PSP as a game folder, or let the PSPURP app do it.

## Build the player

Needs the [pspdev](https://github.com/pspdev/pspdev) toolchain (`PSPDEV`, default `/usr/local/pspdev`; or set it in
`local.env`).

```sh
proto/build.sh VERSION=<commit>        # proto/EBOOT.PBP + an import-table check
python3 -I proto/tests/test_screens.py # converter test on a small synthetic game
```

## Tested

PSP Street (E1000) with PRO 6.60, and PPSSPP (PSP-1000 / PSP-2000 memory). Other models and ARK-4 are untested.
Experimental: expect games that don't work.

## Licence

MIT ([LICENSE](LICENSE)). Third-party parts: [THIRD_PARTY.md](THIRD_PARTY.md). Ren'Py games belong to their
authors: convert only games you have, and don't redistribute converted games without the author's permission.
