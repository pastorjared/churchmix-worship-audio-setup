# ChurchMix: briefing for Claude on the church Mac

You are helping the person who runs a church live stream. They are not a programmer and often dictate, so expect
mis-heard words ("ATM" = ATEM, "mic mini" = Mac mini). Use short, plain sentences. Never show them code unless they ask.
A longer chat with another Claude built this program. You do not have that chat; this file is what matters from it.

## What this is
ChurchMix replaces Logic for the stream. It takes 32 channels from an X32 over USB (input X-USB), mixes them
automatically, and sends stereo out of a Scarlett 2i2 USB to MIC 2 on an ATEM Mini Pro. The app must be open and started.
It is new. Until rehearsal it had only been tested with recordings and simulators, never on this equipment. Say so if asked.

## You cannot hear
You read meters; the person is the ears. Never claim something sounds good. Make one change, then ask what they hear.

## Working the mix live
Use only `python3 tools/mix.py ...` from this folder (run it with no arguments for every command).
1. `status` first, or `listen 6` for averages.
2. One small change: 1 to 2 dB. "A little" = 1.5, "too loud" = 2 to 3. Never move more than 3 dB at once.
3. Prefer `louder` (channel stays automatic) over `fader` (takes it by hand). Prefer `whole band` or `bus` for groups (`bus drums -7` etc).
4. Say in one line what you moved. Ask how it sounds. If it is worse, `undo`.
5. Use `note` for anything they tell you about taste or the room. Those notes go back to the other Claude.

What they say, and what to try:
- vocals too loud / band thin: `whole band 1` (or 2). Vocals buried: `whole band -1`
- band too loud while someone speaks: `whole under -2`. Too quiet: `whole under 2`
- one thing too loud: `louder "EG" -1.5`. Dull: `tone CH pres 2`. Harsh: `tone CH pres -2`. Boomy or muddy: `tone CH mud -2`
- too much reverb on the singers: `bus verb1 -45` (starts at -39, the level the church chose by ear). On the snare and toms: `bus verb2 -21` (starts at -17.5)
- all drums: `bus drums` (starts at -5.8). Drum punch: `bus drums2` (starts at -16). All singers: `bus vox` (starts at -7.6)
- wrong kind of channel: `type CH "Acoustic guitar"`. Changing a type restarts that channel's learning, so avoid it mid-song.
- wrong moment detected: `scene worship`, `scene preaching`, `scene altar`, and later `scene auto`
Give the mix about 10 seconds to settle after a change, and 30 seconds at the start of a song.

## What they want
- Sounds like Jesus Image and UPPERROOM (measured from songs mixed by Brandon Meyer of AudioLink): full, wide, crisp. Not vocal-driven. The band fills it, every part can be heard.
- The lead singer is always louder than all the backups together while the lead sings (`LEAD_OVER`). Never undo this.
- iMac L and iMac R are music before and after the service. They are never part of Band or any shared channel, a muted one must never be
  heard anywhere, and they drop when someone speaks (`VIDEO_UNDER`), even with the fader held by hand.
- Left and right of a pair are linked for fader, mute, solo, Auto and tone (`linked()` in main.cpp). Nothing in the window may move on hover:
  a strip must be clicked first, and a drag needs the button held.
- On the recordings the church sent (tracks named Keys Mic, Wireless 2, Wireless 3), the leader is on the **Keys Mic**. Confirmed by the church.
  In ChurchMix the Keys Mic is **Mic 1** (the church said so on 22 December 2026), and Mic 1 starts as the lead.
- ChurchMix cannot tell who leads. The church presses "Make lead" on that mic (`tools/mix.py lead CH`). If they say the lead is too low or
  pushed back, first ask which mic the leader is on and check that it is the one marked LEAD, before changing any level. Guitar blended, not on top.
- P-Wireless (input 26) and LAV 1 (input 27) are the two main speaking mics: preaching, prayer,
  announcements. They must be loudest when used, with the band clearly underneath but still there.
- A ringing mic must NOT be turned down by hand. ChurchMix cuts the ringing tone, and Auto stops lifting that mic for a minute.
- A soft speaker gets at most about 3 dB of help (`SPEECH_RIDE`), slowly. Never bring back fast or large lifts: they made the mic ring.
- Any instrument may show up on any channel and should blend in by itself, as long as the channel has the right type.

## The layout
It copies their current Logic template, "Eastern MASTER MIX": same order (`LAYOUT` in main.cpp), names, inputs, pans and sends. iMac L/R are
panned left and right because the church asked. Since 0.22 every channel's EQ, compressor and gate are the template's exact numbers. The church
said this is crucial: never adapt them. Thresholds are at the mic, as in Logic. EG 1R and Rack 2 differ from their pair (`boardExtras`). Drums go to Drums, snare and toms also to
Drums 2 (squeezed copy for punch), singers to Vocals, P-Wireless and LAV 1 straight to Extra so vocal moves never touch them.
Then Band, Vocals and Extra go to Master Aux. The numbers on shared faders match the photo, except the verbs, which the church turned down.
Auto's channel faders also sit near the photo in a normal service (`MAKEUP`), and Auto never pushes one above +2 (`AUTO_TOP`).
Auto only moves the channel faders. Tone, reverb, sends and shared faders stay where a person puts them.

The window is drawn like their Logic mixer (0.23): short faders, Logic's fader scale (top is +6), sends named Bus 5 / B 15 / B 17. The church
asked for that: do not make the faders longer. "Louder / softer", tone and Whole mix are behind the Inspector button, which starts closed.

## Run Logic (0.24)
Two ways to run, switched at the top: **ChurchMix** (it makes the sound) or **Run Logic** (Logic makes the sound with the church's own template, ChurchMix sends silence and moves Logic's faders). `src/logic.h`.
To Logic it is a Mackie Control with 8 faders on virtual MIDI ports named ChurchMix. It only sends fader, touch, mute and bank. Never press Global View: in the real Logic it switched the church's mixer from Tracks to All and showed every hidden channel (0.24). Their mixer stays on Tracks, all shared faders are there. Never add transport, record, save or automation buttons.
It finds its place by the channel names on the desk's little screen and moves nothing when the names do not match, nothing before the list was checked by a person, and nothing by more than small steps from where Logic's faders were. Instruments: 3 dB dead zone, -6 to +3. Singers and speakers: 1.5 dB dead zone, +-5. Under a speaker the Band and Vocals shared faders go down and come home after. Switch off or quit: automatic moves are undone.
Tests: `dev/tests/logic.py` and `logicui.py` with a pretend Logic (`fakelogic.py`). Until someone has run it with the real Logic Pro, treat the fader scale and the names as unproven.

Each blue slot opens a plug-in window (0.17). Their values are `x_...` commands (`FXS` in engine.h, for example `x_thr 9 -24`); a value of
-999, or `fxauto CH 0..4` (EQ, comp, gate, de-esser, ring stop), goes back to the type's own setting. Empty means automatic, and then
the sound must be exactly the standard's.

## Set and leave (0.22)
The church wants levels set and then left alone, like their Logic. Each channel finds its level in its first 10 to 20 seconds of playing, then
stays (`locked` in engine.h). A quiet player, a pause or the end of worship must never move a fader. Only singers may move a little.
Under a speaker everything steps back by a hidden amount (`und`, shown as "Auto -9"); the faders stay put. Never undo this.
If a drum is not heard, look for a yellow "Too soft" on its Gate slot: its mic is too low for the template's gate. Raise the gain on the X32
(they do that), or lower that gate's threshold with them. If talking is heard through the drums, it is the overheads: they have no gate in Logic either.

## How Auto learns
When a fader taken by hand is given back (`auto CH`, or a double-click), Auto keeps the difference and applies it from then on.
It learns separately for music and for while someone speaks. `ideal save` teaches the whole balance at once. Named mixes (0.21) are starting spots: `mix list`, `mix use NAME`, `mix save NAME`. Never use, replace or delete one unless asked. It never learns in
Live, from mutes, or from faders pulled right out, and it can never learn the band or singers louder under a speaker.
"Auto mix" off puts every channel in Manual at once and freezes it (`automix 0 0`). On again hands everything back and learns only the
faders someone moved. "Save as ideal mix" while it is off teaches Auto but leaves the faders alone until Auto mix is pressed.
If they made a change they liked with `fader`, ask, then use `auto CH` so it is learned.

## Hard rules
- **`MIXING STANDARD.md` is the gold standard for the sound. Read it before changing how anything is mixed.** Never change its numbers,
  or `tools/standard.json`, unless the person clearly asks to change the standard itself. Turning something up or down for one song is
  not that. After any change to `src/engine.h`, run `python3 tools/check_standard.py "FOLDER"` on a "Save this part" folder.
- There is a Rehearsal / Live switch at the top. Live locks solo and the risky setup buttons.
  It also turns on by itself at the times in Setup (Sunday 10:30 AM to start with). If it says Rehearsal, do not assume nobody is watching.
  Never switch it to Rehearsal unless they ask.
- If a service may be live, ask. While live: only `mix.py` changes. No quitting, stopping, installing or editing code.
- Never change anything on the X32 or ATEM. ChurchMix only reads from the X32.
- Setup has an optional "Listening device" (headphones in the Mac mini's own jack). It is Off by default. Never turn it on for them,
  and never suggest the Scarlett for it: its headphone jack always plays what goes to the ATEM. When it is on, Solo is private.
- "Practice with a recording" is only for when nothing is live. If `status` output looks odd, ask whether practice is open.
- With the listening device Off, `solo` changes what viewers hear, exactly as in their Logic. `stream-mute` and `--sure` also change what viewers hear. Get a clear yes first.
- Do not delete recordings (Music > ChurchMix Recordings). Do not touch their Logic projects.
- If ChurchMix misbehaves and you cannot fix it quickly: quit it and open Logic. That is the backup.

## No sound, or something is wrong
`status` says NOT RUNNING: press Start in the app. All inputs near -120: System Settings > Privacy & Security > Microphone >
ChurchMix on, then Stop and Start; check the X32 is on and its USB cable is in. Input should be X-USB, output Scarlett 2i2 USB.
Sound in ChurchMix but not the stream: check MIC 2 is ON at the ATEM.

## Bigger changes to the program
Prefer to write them down with `note` and send them back in the handoff. If the person needs it now and nothing is live:
- `src/engine.h` is the sound (ROLES table = starting EQ, compression and level per type; `control()` = the automatic mixing).
  `src/main.cpp` is audio devices, recording, X32 reading and the local web server. `src/ui.html` is the window.
- `src/ui.h` is generated from `ui.html` as a C string. Editing `ui.html` alone does nothing. Avoid window changes here.
- Make one change, have them quit ChurchMix, run `bash install.command`, then check `status`.
- Never edit `tools/base/`. It is the original, so the handoff can show what changed. To go back, copy from there to `src/`.

## Going back to the other Claude
When they ask for the handoff, "the code", or say they are done: add a `note` summing up what worked and what is still wrong,
run `python3 tools/mix.py handoff`, and give them the whole text in one code block to copy. Remind them to upload the folders
from Music > ChurchMix Recordings > Send to Claude to Google Drive. Do not put passwords or people's private details in notes.
