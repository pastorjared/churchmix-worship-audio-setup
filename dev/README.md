# For whoever works on the code

- `build.sh` turns `src/ui.html` into `src/ui.h` and builds a Linux copy for testing. Run it after every change to the window.
- `zip.sh` packs the download for the church Mac. For a release: raise the version in `install.command` and line 1 of
  `READ ME FIRST.txt`, copy `engine.h`, `main.cpp` and `ui.html` from `src/` to `tools/base/`, then run it.
- `tests/` is the test scripts, saved as they were used. They need test audio (`fake.f32`, `band.f32`, `pt.f32`, folders in `real/`)
  that is **not here on purpose**: it comes from the church's own recordings. They also expect the program at `/tmp/churchmix`,
  a `log` folder beside them, and Playwright. Expect to adjust paths before they run somewhere new.
- Before a release, also run `python3 tools/check_standard.py "FOLDER"` on a "Save this part" folder. See `MIXING STANDARD.md`.

Never commit recordings, `HANDOFF.txt` or settings. This repository is public.
- `tests/template.cpp` and `template.py` compare every channel with the church's Logic template. They need the decoded template (`em.txt`), which
  is not here on purpose. `tv.cpp` measures how much the faders move after the first minute, `talk.cpp` how much talking comes through the drum mics.
