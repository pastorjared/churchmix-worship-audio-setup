# ChurchMix

ChurchMix mixes a church live stream automatically. It takes every channel from a Behringer X32 over USB into a Mac mini,
mixes them, and sends the finished sound out of a Scarlett 2i2 to an ATEM Mini Pro. It replaces Logic for the stream.

**It is a test version.** It only reads from the X32 and never changes it. Keep your Logic setup as the backup.

## Install or update
1. Quit ChurchMix if it is open (Command+Q).
2. On this page press **Code**, then **Download ZIP**, and unzip it on the Mac.
3. Open Terminal. Type `bash` and a space, drag in `install.command`, and press Return.
4. When ChurchMix opens, press **Start**.

Updating keeps your settings. Everything else is in **READ ME FIRST.txt**.

## What is here
| | |
|---|---|
| `READ ME FIRST.txt` | How to use it |
| `install.command` | Builds and installs it on a Mac |
| `MIXING STANDARD.md` | The sound every version is held to |
| `CLAUDE.md` | Notes for Claude when it helps on the church Mac |
| `src/` | The program. `miniaudio.h` is by David Reid (public domain or MIT-0) |
| `tools/` | Control it by command, and check a recording against the standard |
| `dev/` | Building, packing and tests |

Do not put recordings, passwords or people's details here. This repository is public.
