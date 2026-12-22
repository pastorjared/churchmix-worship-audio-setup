# ChurchMix mixing standard

**This is the gold standard for how ChurchMix mixes. Approved 22 December 2026, after a before-and-after listening test.**
Every future version is held to it. Read this before changing anything that affects the sound.

## The goal in one paragraph
Sound like the UPPERROOM live albums: full, wide and crisp. Not vocal-driven. The singers sit inside a big band, the lows are
full, nothing is boxy, the top sparkles, and guitars, keys and pads spread out wide. Every instrument can be heard. When
someone speaks, they are clearly on top of everything without being harsh or overpowering.

## Where it comes from
24 official 30-second previews of UPPERROOM live songs. Ten of them are credited to **Brandon Meyer** as mix engineer. He is
UPPERROOM's audio director and a co-founder of AudioLink. The other 14 are the rest of the album *1350*, which he mixed at least
four songs on. AudioLink does not publish its settings, so these are measurements of finished songs, not its recipe.
Nothing found shows that AudioLink mixes Jesus Image, so Jesus Image is not part of these numbers.

## The numbers
"Usual range" is the middle half of the 24 songs. The balance was found by splitting each song into vocals, drums, bass and
everything else with a separation tool (Demucs), so treat those rows as good to about 1 or 2 dB.

### Balance during worship (each part compared with the whole band)
| Part | UPPERROOM | Usual range | ChurchMix 0.14 |
|---|---|---|---|
| Singers, all together | -2.2 dB | -2.9 to -1.2 | -2.1 to -0.5 (on purpose, see the changes below) |
| Drums | -6.2 dB | -8.4 to -5.0 | -7.1 to -5.6 |
| Bass | -6.4 dB | -8.0 to -5.1 | -7.3 to -6.2 |
| Guitars, keys, pads and the rest | -3.0 dB | -3.5 to -2.5 | -3.0 to -2.1 |

### Width (side level against middle, higher is wider)
| Part | UPPERROOM | Usual range | ChurchMix 0.14 |
|---|---|---|---|
| Guitars, keys, pads | +3.4 dB | +2.1 to +3.9 | +1.2 to +3.2 |
| Singers | -9.9 dB | -11.2 to -8.6 | -10.3 to -9.8 |
| Whole mix | -5.2 dB | -6.0 to -4.7 | -5.1 to -4.8 |

### Tone of the whole mix during worship (share of the sound in each area, dB)
| Hz | 90 | 180 | 350 | 700 | 1400 | 2800 | 5600 | 10500 |
|---|---|---|---|---|---|---|---|---|
| UPPERROOM | -7.1 | -7.0 | -7.2 | -7.6 | -9.8 | -11.5 | -15.6 | -19.6 |
| Usual range, low | -7.6 | -7.6 | -7.9 | -8.0 | -10.6 | -12.6 | -16.8 | -21.2 |
| Usual range, high | -6.5 | -6.7 | -6.6 | -7.1 | -8.9 | -10.9 | -14.3 | -18.7 |

### What we do NOT copy
Album loudness. Those songs are mastered (peaks only about 8 dB over the average). A live stream should breathe more.
ChurchMix stays near -16 LUFS with about 13 dB of peaks.

## How each part is mixed
What is measured comes from the tables. The rest is how ChurchMix is set up to get there, and is our own choice.
- **Singers:** together a little under the band. The **lead** is in the middle, clearest and always the loudest singer. The backing
  singers together stay about 6 dB or more under the lead, moment by moment. When the lead rests they come up, so one can carry a line. Two gentle
  stages of compression, a de-esser, mud cut near 300 Hz, some air on top. Reverb behind them, not on top.
- **Bass:** full and steady. It carries the low end with the kick. This was the biggest thing missing before.
- **Drums:** punch from Drums 2 (a squeezed copy of snare and toms). They sit right in the range now.
- **Guitars, keys and pads:** the bed that fills the mix, spread right out to the sides so the middle is
  free for the singers, the bass and whoever is speaking. Kick, bass and singers are never widened with them. Low mids cut so they do not get boxy.
- **Crowd mics:** up when the band drops down, back when it is loud, down when someone speaks. AudioLink's podcast calls crowd mics
  a "secret weapon" for livestreams. How loud is our choice; it could not be measured.
- **Pastor (P-Wireless, LAV 1) and anyone speaking:** at least 7 dB over everything else, usually 8 to 13. Band and singers step back.

## Rules that never change
1. P-Wireless, LAV 1 and anyone else speaking stay on top of everything, **the lead singer included**. No learned balance, shared fader,
   fader held by hand, "Make lead" or new feature may break this. (`SPEECH_OVER` in the code.)
2. The backing singers never get louder than the lead while the lead is singing, whatever Auto has been taught.
   (A backing mic moved by hand is left where it was put.) The lead is the mic marked LEAD, so the church has to mark the right one.
3. When a mic rings, the ring itself is cut. Auto also takes back what it had added and does not lift that mic again for a minute.
   Someone who speaks softly, or backs off the mic, is lifted about 3 dB at most, slowly. (`SPEECH_RIDE`)
4. Auto finds each level, then leaves it alone. It follows gain changes on the X32, and always aims for this standard.
5. The church's own choices win. What people set by hand, teach Auto or save as an ideal mix sits on top of this standard.
   It does not rewrite it.
6. The X32 is only read, never changed.

## Before any new version goes out
1. Run the checker on at least two recordings of the full band and one with someone speaking:
   `python3 tools/check_standard.py "FOLDER"`
2. Listen to before and after, at the same loudness.
3. If a number moves away from the standard, fix the change. Do not edit the numbers to make it pass.
4. Only the church can change this standard. When they do, write the date, what changed and why at the bottom.

The checker's own limits are in `tools/standard.json`. Its balance numbers differ from the table above because it reads the
channels directly instead of splitting a finished mix. 
In the code: `Reference` (tone, whole width), `Spread` (width of guitars, keys and pads), `BAND_UP` (band level), `LEAD_OVER` (lead over the backups) and `ROLES` (each instrument) in `src/engine.h`.

## Still short of the standard
- Songs with many tracks playing at once come out a little less wide (+1.1) than UPPERROOM's. Real stereo from the keys and two
  different guitar parts help most.

## Songs measured
Credited to Brandon Meyer: Is He Worthy?, Always and Forever, Most Beautiful, Leadership of the Lord (My Reward),
Hazlo Otra Vez / Ven Descansa, Rey De Gloria, My Reward, Dream, Consider Him, You Saved Me.
Rest of *1350*: Abide, Blood of Jesus, Blood of Jesus (Spontaneous), Lamb of God, Slow Down, At Your Altar, Hosanna,
Hosanna (Spontaneous), Open The Scroll, Where You Stand, How Holy, Pure Thing, The Church, His Banner Over Me.

## AudioLink podcast episodes worth taking notes from
Only the topic lists have been read, not what is said. Add anything useful here, with the episode and time.
- Episode 28, Mixing Livestream Audio: keys to consistent mixes 2:35, crowd mics 4:53, livestream tricks 48:35
- Episode 30, Compression: vocals 3:50, guitars and bass 39:07, keeping mixes consistent 46:24
- Episode 31, The Good, the Bad, the Ugly: low end 9:00, drums 23:32, vocals 29:38, crowd mics 45:49
- Episode 22, The Ultimate Plugin Talk: bass with parallel saturation, vocal chains, reverb and delay together
- Episode 35, Snare Masterclass

## Changes to this standard
- 22 December 2026: first version, from the songs above. Built into ChurchMix 0.12.
- 22 December 2026: asked for guitars, keys and pads as wide as UPPERROOM's. The targets did not change. ChurchMix 0.13 now reaches
  that width, and the checker now also flags a mix that is narrower than the usual range (limit moved from -6.5 to -6.0).
- 22 December 2026: the church said the lead was too low and the backups were passing the lead. The lead is now 1.5 dB louder, the
  backups 1 dB lower, and rule 2 was added. All singers together may sit slightly higher than on UPPERROOM's songs because of this.
  Built into ChurchMix 0.14 and added to the checker.
- 22 December 2026: a test clip had the wrong singer marked as the lead. The sound did not change. ChurchMix 0.15 adds a "Make lead"
  button on every singer, which also works during a service.
- 22 December 2026: the church confirmed the leader on its test song is on the Keys Mic. Tests on that song must use it as the lead.
- 22 December 2026: the church asked that the pastor always stays over the lead, whatever happens. Rule 1 now also holds when a singer's
  fader is held up by hand. The iMac (music before and after the service) has its own path to the output, never goes through Band, and
  drops about 22 dB under anyone who speaks, even if nobody muted it. Built into ChurchMix 0.16.
- 22 December 2026, first test on the real system. The church asked for these, all in ChurchMix 0.16:
  - Auto was lifting a soft speaker about 13 dB within seconds, and the mic rang. Now 3 to 4 dB at most, slowly. Rule 3 reworded.
  - Faders sit where the church's Logic faders sit, and Auto stops at +2. The level of the band and singers did not change.
  - iMac music 8 dB lower (the church set it by hand near -11).
  - Verb 1 at -39, Verb 2 at -17.5, Verb 3 at -17, set by ear by the church. Before: -18, -12, -9.
- 22 December 2026: too much background noise in the crowd mics. They now use the EQ and compression from the church's own Logic
  crowd channel, sit 4 dB lower, and fade down 14 dB when nobody sings or claps. Built into ChurchMix 0.17.
- 22 December 2026: the church asked for two things, both in ChurchMix 0.22. The targets did not change.
  - Every channel must match its current Logic template, "Eastern MASTER MIX", exactly. Low cut, EQ, compressor, gate, input and pan of all 30
    channels were compared with the template by a program and are the same (only the iMac pans differ, on request). Where "How each part is
    mixed" above says something else about EQ or compression, the template wins. SubBass, exciters, reverbs and Match EQ are ChurchMix's own versions.
  - Set and leave. A level is found once, then stays. Quiet playing, pauses and speaking no longer move the faders. Rule 4 reworded.
  - Checked on four recordings, with the drum mics raised 4 to 10 dB to the level the church's live meters show. All balance rows are inside the
    limits. On one of them the tone at 180 Hz sits right on its limit and 2800 Hz is 0.1 dB outside it.
