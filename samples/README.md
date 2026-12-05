
## samples

This folder contains the following sample songs, intended for use with Tony:

* `VIVALDI OP3-8-1.alf` — Concerto in A minor, Op. 3 No. 8, 1st movement (RV 522); converted to ALF from data originally entered from a score in the 1980s.
* `VIVALDI OP3-10-1.alf` — Concerto in B minor, Op. 3 No. 10, 1st movement (RV 580); converted to ALF from data originally entered from a score in the 1980s.
* `VIVALDI OP3-10-2.alf` — Concerto in B minor, Op. 3 No. 10, 2nd movement (RV 580); converted to ALF from data originally entered from a score in the 1980s.
* `VIVALDI OP3-10-3.alf` — Concerto in B minor, Op. 3 No. 10, 3rd movement (RV 580); converted to ALF from data originally entered from a score in the 1980s.
* `VIVALDI RV 813.alf` — RV 813; derived from an IMSLP Public Domain (Dedicated) score engraved by Pablo Ramis, processed via MuseScore, and converted to ALF with `midi2alf`.

All pieces are works by **Antonio Vivaldi** (public domain).

--- 

### About **FUZZ_ENABLE.alf** and **FUZZ_DISABLE.alf**  


`FUZZ_ENABLE.alf` and `FUZZ_DISABLE.alf` are files used to toggle the alternative functionality of the `FUZZ` command.  
These are special files consisting of a single part that contains only control commands; they are executed by being played just like a standard music file.  
Using these files, you can enable the feature (resulting in a sound similar to the MC1) or disable it (conforming to the sound of the MC16).  
These files have a very short playback duration and produce no sound when played.
By placing them within a playlist—as shown below—they can function as toggle switches.

```text
FUZZ_ENABLE.alf
#SONG_GAP=0
some other song.alf
#SONG_GAP=2500
```

Playing `FUZZ_ENABLE.alf` or `FUZZ_DISABLE.alf` triggers a LORES graphic display, just as it would for a standard music file. Although the playback duration for these files is extremely short, a 2.5-second period of silence follows; consequently, if no further action is taken, a horizontal line representing one part will remain on the screen for those 2.5 seconds.  By specifying `#SONG_GAP=0`, you can skip this display entirely (and subsequently revert to your standard inter-song gap setting).  

Please note that the `CHECK` command (available in default mode) only processes ALF `ENTRY`-compatible `.alf` files. Therefore, it is expected behavior and not an issue if `FUZZ_ENABLE.alf` or `FUZZ_DISABLE.alf` are reported as corrupted.
