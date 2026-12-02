/* tracker -- a pattern sequencer that plays other programs over MIDI.
 *
 * Open a vst-ace window per instrument, give each track of the tracker one of
 * them as its destination, and the tracker plays them all: every track is its
 * own ALSA sequencer port, connected to whatever that track names, and a
 * separate clock port drives tempo-synced plug-ins. A track can instead play
 * a sample set -- a folder of WAVs, a note each -- which the tracker sounds
 * itself.
 *
 * This is the whole of it apart from the drawing. The Qt and GTK windows are
 * thin -- they translate keys into trk_key() calls and paint what
 * trk_cell_text() says -- so the two can never disagree about what a key does
 * or what a song file means.
 *
 * Threading: the engine runs its own scheduling thread. Anything that reads
 * or writes the song from another thread holds trk_lock() around it; the
 * trk_* calls below that take the engine do their own locking.
 */
#ifndef TRK_H
#define TRK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TRK_TRACKS     16            /* the most a song can have; a song uses trk_song.ntracks of them */
#define TRK_TRACKS_DEFAULT 8
#define TRK_ROWS_MAX   256
#define TRK_PATTERNS   100
#define TRK_ORDER_MAX  256
#define TRK_UNDO_MAX   50
#define TRK_NAME_LEN   32
#define TRK_DEST_LEN   128
#define TRK_PATH_LEN   512

/* Cell values. A note is 0..127; the two markers sit above the MIDI range. */
#define TRK_EMPTY      0xFF          /* note, vel, cc or val: nothing here */
#define TRK_NOTE_OFF   0xFE          /* note: release whatever this track holds */

typedef struct {
    uint8_t note;                    /* 0..127, TRK_NOTE_OFF or TRK_EMPTY */
    uint8_t vel;                     /* 1..127, or TRK_EMPTY: the track's default */
    uint8_t cc;                      /* controller number, or TRK_EMPTY */
    uint8_t val;                     /* controller value, or TRK_EMPTY */
} trk_cell;

/* A pattern is a part of the song -- "Verse", "Chorus" -- and the order
 * list plays parts in sequence, a part as often as it appears in it. */
typedef struct {
    int      rows;                   /* 1..TRK_ROWS_MAX */
    char     name[TRK_NAME_LEN];     /* "" until named: shown as its number */
    trk_cell cell[TRK_ROWS_MAX][TRK_TRACKS];
} trk_pattern;

typedef struct {
    char name[TRK_NAME_LEN];
    /* Where it plays: an ALSA client name and one of its port names, as
     * aconnect lists them -- "pestudio 2" and "pestudio in". Names rather
     * than numbers, because the numbers change every time a window opens and
     * the names are what a saved song has to find again. Empty: nowhere.
     */
    char client[TRK_DEST_LEN];
    char port[TRK_DEST_LEN];
    /* Or an in-process destination -- a synth this same program hosts --
     * named as the shell named it when the song was saved. trk_route_sink
     * keeps it current, and the song file carries it so the shell can open
     * that synth again when the song is opened. Empty: the track plays its
     * ALSA window. */
    char sink[TRK_DEST_LEN];
    /* Or a sample set, which the tracker plays itself: a name from
     * trk_list_sample_sets ("drum-singles"), or a folder's path. The note
     * picks the sample, as the set's kit.txt says or from C-4 up. Set, it
     * wins over client and port. Empty: none. */
    char samples[TRK_PATH_LEN];
    int  channel;                    /* 0..15 */
    int  octave;                     /* 0..9: the note keys' octave on this track */
    int  velocity;                   /* used where a cell gives none */
    int  volume;                     /* 0..100 percent: scales every note's velocity on this track */
    int  mute;
} trk_track;

/* The patterns come last: an undo snapshot copies everything before them and
 * then only the patterns that hold something (see engine.c). */
typedef struct {
    double      bpm;
    int         lpb;                 /* rows per beat: one of trk_lpb_ok() */
    int         volume;              /* master, in percent, 0..150: what the tracker sounds itself */
    int         ntracks;             /* tracks in use, 1..TRK_TRACKS: the grid shows this many */
    int         norder;              /* >= 1 */
    int         order[TRK_ORDER_MAX];
    trk_track   track[TRK_TRACKS];
    trk_pattern pattern[TRK_PATTERNS];
} trk_song;

/* ------------------------------------------------------------------ song */

void trk_song_init(trk_song *s);                 /* empty song, one pattern */
int  trk_song_load(trk_song *s, const char *path, char *err, size_t errn);
int  trk_song_save(const trk_song *s, const char *path, char *err, size_t errn);
int  trk_lpb_ok(int lpb);                        /* divides the queue's PPQ */
int  trk_pattern_used(const trk_song *s, int p); /* any cell set */
/* A part as a list shows it: its name, or "Part 3" for pattern 3. buf >= TRK_NAME_LEN + 8. */
const char *trk_part_label(const trk_song *s, int p, char *buf);

/* ---------------------------------------------------------- MIDI export */

#define TRK_MIDI_PPQ 960             /* ticks per quarter note in everything below */

/* One thing a track plays, placed in ticks from the song's start. A note is
 * [start, end); a controller has no length (end == start). */
typedef struct {
    int      is_cc;
    unsigned start, end;
    int      chan;                   /* 0..15 */
    int      a, b;                   /* note: pitch, velocity; cc: number, value */
} trk_mev;

/* What track t plays when the order list is played through once, as the
 * engine would send it: one note per track, ended by the next note or a
 * note-off (or at the song's end); a track playing a sample set plays each
 * hit out for one row, as the engine does. Events are sorted by start.
 * *out is malloc'd -- free() it; NULL with *n == 0 when the track plays
 * nothing. Returns 0, or -1 on a bad track or no memory. Mute is not
 * applied: the caller decides whether a muted track is wanted. */
int      trk_song_events(const trk_song *s, int t, trk_mev **out, int *n);
unsigned trk_song_ticks(const trk_song *s);      /* the order list's length */

/* The song as a type 1 standard MIDI file: a tempo track, then one track per
 * track that plays anything and is not muted, named as the song names it,
 * on its own channel. 0, or -1 with a reason in err. */
int      trk_song_export_midi(const trk_song *s, const char *path, char *err, size_t errn);

/* "C-4", "C#4", "===" for a note-off, "..." for empty. buf >= 4. */
const char *trk_note_name(int note, char *buf);

/* One cell as the grid shows it, 12 columns: "C-4 64 07 7F", with dots for
 * what is empty. buf >= 13. Column offsets of the fields are TRK_COL_* . */
const char *trk_cell_text(const trk_cell *c, char *buf);
enum { TRK_COL_NOTE = 0, TRK_COL_VEL = 4, TRK_COL_CC = 7, TRK_COL_VAL = 10,
       TRK_CELL_CHARS = 12 };

/* ---------------------------------------------------------------- engine */

typedef struct trk_engine trk_engine;

/* Opens the sequencer client "tracker" (numbered if one is running already),
 * one output port per track, a clock port, and the scheduling thread. NULL
 * with a reason in err when ALSA's sequencer is not there. */
trk_engine *trk_open(char *err, size_t errn);
void        trk_close(trk_engine *e);            /* stops, releases, closes */

trk_song   *trk_song_of(trk_engine *e);
void        trk_lock(trk_engine *e);
void        trk_unlock(trk_engine *e);
const char *trk_client_name(trk_engine *e);      /* as other programs list it */
/* What the samples play out of -- "samples: default, 38 ms" -- or why they
 * cannot; empty until a track has a sample set. */
/* How many times the sample output ran dry since the program started -- each
 * one is an audible click or pop. 0 means the device is not the cause. */
unsigned trk_audio_xruns(trk_engine *e);
const char *trk_audio_status(trk_engine *e);

/* Subscribe each track's port to what its client/port names, and the clock
 * port to every distinct client the tracks play. Call after changing a
 * track's destination, or after other windows have come and gone. Returns
 * how many tracks name a destination that is not there right now. */
int  trk_route(trk_engine *e);
/* Whether track t is connected to what it names, as of the last trk_route. */
int  trk_routed(trk_engine *e, int t);

/* Every port another program offers to be played on, as "client\tport"
 * lines, written into buf; returns the count. Our own ports are left out. */
int  trk_list_dests(trk_engine *e, char *buf, size_t n);

/* Every sample set a track can play, as "name\tpath" lines; returns the
 * count. Those loaded with trk_add_sample_set (named by their path), then
 * each folder of WAVs under the sample folders and VA_KITS. */
int  trk_list_sample_sets(trk_engine *e, char *buf, size_t n);
/* A folder from anywhere, offered from now on. */
void trk_add_sample_set(trk_engine *e, const char *path);
/* A set's folder, from what a track calls it. -1 when there is none. */
int  trk_sample_set_dir(trk_engine *e, const char *name, char *out, size_t n);
/* What track t's note plays: 1 and the sample's name, when its set has one
 * there; 0 when it has none, with "drum-singles runs C-4 to G#5" in name;
 * -1 when the track plays no set, or its set is not loaded. */
int  trk_sample_at(trk_engine *e, int t, int note, char *name, size_t n);
/* Which notes track t's sample set has a sample on, as 128 bits (note n is
 * bit n%8 of mask[n/8]). Returns 1, or 0 -- mask untouched -- when the track
 * plays no loaded set. Takes the engine's lock: call it before trk_lock, as
 * a grid does to mark the notes that will play nothing. */
int  trk_sample_mask(trk_engine *e, int t, unsigned char mask[16]);
/* Track t's samples in note order, "note\tname" a line (note as MIDI
 * 0..127); returns the count, 0 when the track plays no set or it is not
 * loaded. What a cheat sheet under the track lists. */
int  trk_list_pads(trk_engine *e, int t, char *buf, size_t n);
/* Read a set again -- its kit.txt has been changed -- and route. */
void trk_reload_sample_set(trk_engine *e, const char *name);
/* Play one WAV now, as an editor's Play button does: `file` from `dir`, or
 * a path of its own. -1 when it will not load or there is no output. */
int  trk_audition(trk_engine *e, const char *dir, const char *file, double gain_db, int vel);

/* ------------------------------------------------------- in-process sinks --
 *
 * A MIDI destination inside this process, registered alongside the ALSA
 * outputs: a synth the same program hosts, played without a trip through the
 * sequencer. A track routed to a sink plays there INSTEAD of its ALSA window
 * -- one destination per track, as with a window or a sample set; the window
 * its client/port name stays in the song, and routing back (-1) reconnects
 * it. The pick is saved state: trk_route_sink copies the sink's name into
 * the track's `sink` field and the song file carries it, so the shell opens
 * the same synth again when the song is opened. Routing back, removing the
 * sink and renaming it all keep the field true.
 *
 * Timing mirrors the sample sets: the scheduling thread queues every event
 * against the queue's tick clock, and a delivery thread turns the tick into
 * wall time exactly as the ALSA path's timestamps mean it, calling the sink
 * once per block with the block's start and each event's sample offset in it
 * -- so a sink gets the placement the kernel's queue gives an ALSA window.
 * Clock, start/stop and song position follow a sink-routed track as they
 * follow a window. */

#define TRK_SINK_RATE   48000          /* the clock `frame` counts on */
typedef struct {
    uint32_t frame;                    /* sample offset within the block */
    uint8_t  status, d1, d2;           /* a raw MIDI message */
} trk_sink_ev;

/* Called from the engine's delivery thread, up to one block ahead of `wall`
 * (CLOCK_MONOTONIC seconds, when the block's first sample is due). It runs
 * under the delivery lock: keep it fast, never block, and never call back
 * into the engine. */
typedef void (*trk_sink_fn)(void *ud, double wall, const trk_sink_ev *evs, int n);

/* A named in-process destination -- the name is what a destination list
 * shows. Returns its id (>= 0), or -1 when the slots are full. */
int  trk_add_sink(trk_engine *e, const char *name, trk_sink_fn fn, void *ud);

/* A sink's output gain. A track's volume fader is exact for a synth only if it
 * scales what the synth *sounds*: velocity does nothing on a synth that is not
 * velocity-sensitive, and most ignore channel volume. So a sink with a gain
 * callback is handed the loudest fader (0..1) among the tracks playing it as its
 * output gain -- for one track alone, exactly its volume -- and each track's
 * notes are scaled by velocity only relative to that loudest one. The callback
 * runs under the engine's lock, from whichever thread changed the routing or
 * the volume: it must only store the number, with the `ud` the sink was added
 * with. */
typedef void (*trk_gain_fn)(void *ud, double gain);
void trk_sink_set_gain_cb(trk_engine *e, int id, trk_gain_fn cb);
/* Recompute every sink's gain after a track's volume changed. */
void trk_sink_gains_refresh(trk_engine *e);
/* Unregister: tracks routed to the sink go back to their ALSA windows (what
 * they have sounding is released to the sink first, while it is still there
 * to hear it), and any delivery call in flight is waited out -- after this
 * returns, the sink is never called again. */
void trk_remove_sink(trk_engine *e, int id);
void trk_sink_rename(trk_engine *e, int id, const char *name);
/* Route track t to a sink, or back to its ALSA window with id -1. What the
 * track has sounding is released to the destination it is leaving. */
void trk_route_sink(trk_engine *e, int t, int id);
/* The sink track t plays, or -1. */
int  trk_sink_of(trk_engine *e, int t);
/* Whether another track plays the same synth at a different volume. They share
 * one output, which follows the louder, so the quieter only gets a lower velocity:
 * how far that carries is up to the synth, and many hardly change. A copy of the
 * synth for the track gives it a fader of its own. */
int  trk_track_shares_synth(trk_engine *e, int t);
/* Before a song replaces the one in the engine (open, new): every track routed
 * to a sink goes back to its window, so the routing and the new song's sink
 * names agree. */
void trk_unroute_sinks(trk_engine *e);
/* A sink's name, copied out; -1 when there is no such sink. */
int  trk_sink_name(trk_engine *e, int id, char *buf, size_t n);

enum { TRK_PLAY_PATTERN = 0, TRK_PLAY_SONG = 1 };
/* Start at a position: `order` indexes the order list (the pattern is
 * order[] of it) for TRK_PLAY_SONG; for TRK_PLAY_PATTERN `order` is the
 * pattern number itself, looped. */
void trk_play(trk_engine *e, int mode, int order, int row);
/* As trk_play, ending after `passes` times through -- the pattern looped that
 * often, or the song played to its end and round again -- or endless, as
 * trk_play, for 0. Nothing is laid down after the last pass, and every note a
 * track holds is let go where the next row would have been; trk_poll's
 * `ended` then turns on once that point has sounded. Playing goes on (the
 * clock runs, sample hits ring out) until trk_stop: a recording takes the
 * tail it wants first. A tempo change or a re-route meanwhile keeps the
 * count. */
void trk_play_passes(trk_engine *e, int mode, int order, int row, int passes);
void trk_stop(trk_engine *e);                    /* and release every note */
int  trk_playing(trk_engine *e);
/* What is sounding now -- not what has been scheduled ahead. -1s when
 * stopped. */
void trk_position(trk_engine *e, int *order, int *pattern, int *row);
/* Each track's level, 0..1, for a meter: a note's velocity the moment it
 * sounds (previews too), then falling away. Call it on a UI timer; it
 * takes the lock itself. */
void trk_levels(trk_engine *e, float out[TRK_TRACKS]);

/* Everything a window's playback timer reads, in one take of the engine's lock. */
typedef struct {
    int      order, pattern, row;       /* the row sounding, or -1 */
    int      playing, recording;        /* recording: 0, 1, or 2 for the count-in */
    int      pass;                      /* the time through sounding, from 1; -1 stopped */
    int      passes;                    /* trk_play_passes' count, 0 for endless */
    int      ended;                     /* a counted play's last pass has sounded */
    float    level[TRK_TRACKS];
    unsigned xruns;
    int      quiet;                     /* idle, and the meters have died away */
} trk_poll_state;
void trk_poll(trk_engine *e, trk_poll_state *st);
void trk_set_bpm(trk_engine *e, double bpm);     /* takes effect at once */

/* Play one note now, as feedback while entering it. Released by
 * trk_preview_off, by the next preview on that track, or by trk_panic. */
void trk_preview(trk_engine *e, int track, int note, int vel);
void trk_preview_off(trk_engine *e, int track);
/* Note-off for every note this program may have started, on every track,
 * then CC 123 and 120 on every channel any track uses. */
void trk_panic(trk_engine *e);

/* ----------------------------------------------------------- arranging --
 *
 * The order list, changed as a Parts panel changes it. Each takes the
 * engine's lock itself; each returns where the entry it acted on now is
 * (the place to select), or -1 when it could not. */

/* Insert pattern p into the order after entry `at` (-1: at the front). */
int  trk_order_insert(trk_engine *e, int at, int p);
/* Take entry `at` out of the order -- the pattern itself is kept. The last
 * entry stays: a song plays at least one part. */
int  trk_order_remove(trk_engine *e, int at);
/* Move entry `at` by `by` places, up (-1) or down (+1). */
int  trk_order_move(trk_engine *e, int at, int by);
/* A pattern no part uses yet -- empty, unnamed, at the default length -- or
 * -1 when all TRK_PATTERNS are taken. With `from` >= 0, it starts as a copy
 * of that pattern, named "<its name> 2". */
int  trk_pattern_new(trk_engine *e, int from);

/* -------------------------------------------------------------- recording */

/* Playing a take in: notes from the computer keyboard and from a MIDI input
 * are written into the pattern as it plays, on the cursor's track, each on
 * the row its time falls on.
 *
 * Timing: a MIDI event is stamped by the sequencer with the queue's own tick
 * when it arrives, so it is placed by the clock the song is played on, not by
 * when a thread got round to it. A computer key is stamped when the window
 * hands it over (plus the offset below). Either way the tick is looked up
 * against the rows as scheduled -- tempo changes and loops included. */
enum { TRK_REC_NEAREST = 0,         /* a note goes to the nearest row: a little early rounds up */
       TRK_REC_ROW };               /* ... or stays on the row that is sounding */

typedef struct {
    int count_in;                   /* bars of click before the take starts, 0..4 */
    int metronome;                  /* a click on every beat while recording */
    int quantize;                   /* TRK_REC_NEAREST or TRK_REC_ROW */
    int note_off;                   /* write === where a key is let go */
    int monitor;                    /* the MIDI input sounds the cursor's track as it is played */
    int offset_ms;                  /* computer keys: placed this much earlier, -200..200 */
} trk_rec_opts;

void trk_record_defaults(trk_rec_opts *o);
void trk_record_set(trk_engine *e, const trk_rec_opts *o);     /* clamps what is out of range */
void trk_record_get(trk_engine *e, trk_rec_opts *o);

/* As trk_play, with recording on after the count-in. The song's own undo
 * step is taken first, so one undo removes the whole take. */
void trk_record_start(trk_engine *e, int mode, int order, int row);
/* 0: not recording; 1: recording; 2: counting in. Any stop ends it. */
int  trk_recording(trk_engine *e);
/* The track the MIDI input plays and records on -- the cursor's. */
void trk_record_arm(trk_engine *e, int track);
/* A note from the computer keyboard (vel < 1: the track's own velocity), as
 * the window's keys deliver it. Ignored unless recording. */
void trk_record_note(trk_engine *e, int track, int note, int vel, int on);

/* MIDI inputs: the readable ports other programs offer, as "client: port".
 * Connecting one routes it to this tracker's "Record In" port; "" lets go.
 * Anything can also be connected with aconnect to that port. */
int  trk_input_list(trk_engine *e, char names[][TRK_DEST_LEN], int max);
int  trk_input_connect(trk_engine *e, const char *name);
const char *trk_input_connected(trk_engine *e);
/* The first physical keyboard on the machine, named as trk_input_connect takes
 * it. 0, or -1 when none is plugged in. */
int  trk_input_first_keyboard(trk_engine *e, char name[TRK_DEST_LEN]);
/* Whether the MIDI input sounds on the cursor's track as it is played; it
 * records regardless. A shell turns this off while the keyboard is playing
 * something else, as a synth tab in front. A note already sounding still gets
 * its release. Default on. */
void trk_input_set_heard(trk_engine *e, int on);
/* A note the MIDI input played with the song stopped, oldest first, for the
 * window to pass to trk_enter_note. 1, or 0 when there is none. A window takes
 * these whether it enters them or not, so none is left to land later. */
int  trk_input_next_note(trk_engine *e, int *note, int *vel);

/* The last take as it was played, before any quantizing: events with their
 * exact ticks. Written as a standard MIDI file (type 1, the song's tempo,
 * one track per track that was played). Returns the number of events kept,
 * 0 when there is no take. */
int  trk_take_events(trk_engine *e);
int  trk_take_export_midi(trk_engine *e, const char *path, char *err, size_t errn);

/* Writes tracks of events as a type 1 standard MIDI file: a tempo track and
 * one track per entry of names/ev/n that has events, each ended at end_tick.
 * trk_song_export_midi and the take export are both this. */
int  trk_midi_write(const char *path, double bpm, unsigned end_tick, int ntracks,
                    const char *const *names, trk_mev *const *ev, const int *n,
                    char *err, size_t errn);

/* ---------------------------------------------------------------- editor */

/* Cursor and entry state. Kept here rather than in the windows so that what
 * every key does is decided once. */
enum { TRK_F_NOTE = 0, TRK_F_VEL, TRK_F_CC, TRK_F_VAL, TRK_FIELDS };

typedef struct {
    int pattern;                     /* the pattern being edited */
    int row, track, field;
    int digit;                       /* 0: next hex digit is the high one */
    int octave;                      /* the cursor's track's octave, as trk_key last left it */
    int step;                        /* rows to advance after an entry, 0..16 */
    int follow;                      /* cursor follows playback */
    int edit;                        /* keys write into the pattern; off, notes only sound */
    int part;                        /* the order entry being edited: where F5 starts */
    /* A block of cells selected, to copy, cut, paste over or clear: from one
     * corner to the other, either way round. */
    int sel;                         /* a block is selected */
    int sel_r0, sel_t0, sel_r1, sel_t1;
    int held[TRK_TRACKS];            /* key char previewing on each track, or 0 */
    int held_note[TRK_TRACKS];       /* ... and the note it is playing */
} trk_editor;

void trk_editor_init(trk_editor *ed);

/* Keys that are not characters. Everything printable arrives as itself. */
enum {
    TRK_K_UP = 0x100, TRK_K_DOWN, TRK_K_LEFT, TRK_K_RIGHT,
    TRK_K_PGUP, TRK_K_PGDN, TRK_K_HOME, TRK_K_END,
    TRK_K_TAB, TRK_K_BACKTAB, TRK_K_DELETE, TRK_K_BACKSPACE, TRK_K_INSERT,
    TRK_K_PLAY_SONG, TRK_K_PLAY_PATTERN, TRK_K_STOP, TRK_K_TOGGLE,
    TRK_K_OCT_DOWN, TRK_K_OCT_UP, TRK_K_PAT_PREV, TRK_K_PAT_NEXT,
    TRK_K_EDIT,                      /* edit mode on / off */
    /* Selecting -- the arrows with Shift: the block from where it started to
     * the cursor -- and the clipboard. */
    TRK_K_SEL_UP, TRK_K_SEL_DOWN, TRK_K_SEL_LEFT, TRK_K_SEL_RIGHT,
    TRK_K_SEL_ALL, TRK_K_COPY, TRK_K_CUT, TRK_K_PASTE, TRK_K_UNDO,
    /* From Furnace's defaults, where they fit: redo; transpose the selection
     * (or the cell) a semitone or an octave; mute, solo and unmute the
     * cursor's track; play the pattern from the cursor row; select a page at
     * a time; paste over only what the clipboard has; the edit step. */
    TRK_K_REDO,
    TRK_K_TRANSPOSE_DOWN, TRK_K_TRANSPOSE_UP, TRK_K_TRANSPOSE_OCT_DOWN, TRK_K_TRANSPOSE_OCT_UP,
    TRK_K_MUTE_TRACK, TRK_K_SOLO_TRACK, TRK_K_UNMUTE_ALL,
    TRK_K_PLAY_FROM_CURSOR,
    TRK_K_SEL_PGUP, TRK_K_SEL_PGDN,
    TRK_K_PASTE_MIX,
    TRK_K_STEP_UP, TRK_K_STEP_DOWN,
    TRK_K_RECORD,                    /* record: play, and write what is played in */
    TRK_K_TRACK_ADD, TRK_K_TRACK_REMOVE   /* the windows act on these: they may need to ask first */
};

/* Feed one key press. Returns non-zero when the screen should be redrawn.
 * Note keys sound a preview on the cursor's track until trk_key_release
 * gets the same character. */
int  trk_key(trk_engine *e, trk_editor *ed, int key);
void trk_key_release(trk_engine *e, trk_editor *ed, int key);
/* A note from a MIDI keyboard written at the cursor, with its velocity, and the
 * cursor stepped on: what a typed note key does. A keyboard can only mean a note,
 * so it goes in the note column from whichever field the cursor is in. Does
 * nothing with edit mode off. Returns non-zero when it wrote. Sounding it is the
 * input's own business. */
int  trk_enter_note(trk_engine *e, trk_editor *ed, int note, int vel);

/* Selecting. trk_select sets a block, corners either way round, and moves
 * the cursor to the second; trk_selection gives it top-left to bottom-right,
 * returning 0 when nothing is selected. */
void trk_select(trk_editor *ed, int r0, int t0, int r1, int t1);
void trk_select_none(trk_editor *ed);
int  trk_selection(const trk_editor *ed, int *r0, int *t0, int *r1, int *t1);
int  trk_selected(const trk_editor *ed, int r, int t);

/* The clipboard, shared by every pattern and part. Copy takes the block
 * selected, or the cursor's cell; paste puts it down with its top-left at
 * the cursor, cut off at the pattern's edges; clear empties the block. Each
 * returns how many cells it touched. Cut, paste and clear change nothing
 * with edit mode off. trk_clipboard gives the size of what is held. */
int  trk_copy(trk_engine *e, trk_editor *ed);
int  trk_cut(trk_engine *e, trk_editor *ed);
int  trk_paste(trk_engine *e, trk_editor *ed);
int  trk_clear_block(trk_engine *e, trk_editor *ed);
int  trk_clipboard(int *rows, int *tracks);

/* The clipboard as plain text for a text editor: one line per row, only the
 * notes ("C-4", "==="), tracks split by " | ", an empty cell a "-" --
 * no dots, velocities or controllers. Returns the length; stops at whole
 * cells when n is short. */
size_t trk_clipboard_text(char *buf, size_t n);

/* Undo the last edit: cell entry and clearing, insert and backspace, an
 * octave move, cut, paste and clear, the parts list, a pattern copy. Each
 * edit point snapshots the whole song just before it changes, the last
 * TRK_UNDO_MAX snapshots kept; transport, playback and the track header
 * boxes are not edits. Returns 1 when something was restored. */
int  trk_undo(trk_engine *e);
/* Put back what the last undo took off. Any new edit clears what could be
 * redone. Returns 1 when something was restored. */
int  trk_redo(trk_engine *e);
/* Add an empty track at position `at` (the ones from there on move right) or
 * take the track at `at` away (the ones after it move left, its notes go with
 * it). The windows, sample sets and synth routes follow their tracks; playing
 * carries on (what was sounding is released). One undo step each. Returns 0, or -1 when there is no room / only one
 * track is left. trk_track_used says whether a track holds anything, to ask
 * before it is removed. */
int  trk_track_insert(trk_engine *e, int at);
int  trk_track_remove(trk_engine *e, int at);
int  trk_track_used(trk_engine *e, int t);
/* Forget the history -- a song just started or loaded has none. */
void trk_undo_clear(trk_engine *e);

/* The note a computer-keyboard key plays at an octave, or -1. Two rows,
 * tracker fashion: zsxdcvgbhnjm is one octave, q2w3er5t6y7u the next. */
int  trk_key_note(int key, int octave);

/* A track's octave, 0..9 (clamped). Changing it moves the track's existing
 * notes with it, in every pattern, clamping at C-0 (12) and G-9 (127) -- a
 * note already below C-0 at MIDI 0 -- so what was typed keeps sounding as it
 * did. Returns the notes moved, -1 on a bad track. A track playing a sample set is left alone: its notes are
 * the pads, and an octave move would only put them on other samples. */
int  trk_track_set_octave(trk_engine *e, int track, int octave);

/* Put a sample track's octave where its set's lowest sample is, so the
 * note keys land on the pads. Returns the octave, -1 when the track plays
 * no loaded set. Call after trk_route; takes the lock itself. */
int  trk_track_fit_octave(trk_engine *e, int track);

/* A track's volume, 0..100 percent: a fader over every note on it. It scales
 * the velocity each note plays at, so it works on synths and sample tracks
 * alike. Takes the engine's lock itself; returns the value set, -1 on a bad
 * track. At 0 the track plays nothing. */
int  trk_track_set_volume(trk_engine *e, int track, int percent);

/* The velocity a note plays at on track `k`: the cell's, or the track's own
 * where the cell gives none, scaled by the track's volume, 1..127 -- or 0
 * when the volume is 0 and nothing should sound. */
int  trk_track_velocity(const trk_track *k, int cell_velocity);

/* Ask for realtime scheduling for the calling thread (rt.c): directly if the
 * user's limits allow, else through RealtimeKit over the system bus. Returns 1
 * when it got it; either way `how` says what happened, for a log line. The
 * sample audio thread calls this so a busy machine does not starve it into a
 * dropout. */
int  trk_audio_thread_realtime(int priority, char *how, size_t hown);
/* Back to ordinary scheduling, for the calling thread (see rt.c). */
void trk_audio_thread_normal(void);

/* The colour a note is drawn in when notes are coloured by pitch: low to high
 * across the rainbow, red at C1 to violet at C7 (clamped beyond). `dark` is a
 * dark page, which takes brighter colours than a light one. */
void trk_note_rgb(int note, int dark, unsigned char rgb[3]);

/* Help > Columns: what each part of the screen is and what it changes, as
 * plain text for a dialog in a fixed-width font. Both windows show it. */
const char *trk_columns_help(void);

/* The sample output (the tracker's own audio, for sample-set tracks). The
 * devices ALSA offers worth choosing between -- the system default, PipeWire
 * and JACK where their ALSA plug-ins are installed, PulseAudio, and each
 * hardware card -- as ALSA names with labels to show. Choosing one switches the
 * output live and is remembered; "" is the default. Synth tabs in the studio
 * play through PipeWire, a separate path. */
int         trk_audio_devices(char names[][TRK_DEST_LEN], char labels[][96], int max);
const char *trk_audio_device(trk_engine *e);

/* How much room the sample output has before it runs dry: 0 "Low latency" ..
 * TRK_BUFFER_LEVELS-1 "Extra safe". Bigger is safer on a busy machine and delays
 * only a note typed to be heard; a playing song lines up at any size. Changed
 * live and kept between runs. */
#define TRK_BUFFER_LEVELS 4
int         trk_audio_buffer(trk_engine *e);
int         trk_audio_set_buffer(trk_engine *e, int level);
const char *trk_audio_buffer_label(int level);
int         trk_audio_set_device(trk_engine *e, const char *name);

/* A tap on the sample output, for a recorder of the whole studio: `fn` is called
 * from the audio thread with every block as it leaves -- interleaved stereo
 * doubles at TRK_SINK_RATE, after the master volume and the limiter. It must not
 * block or allocate. NULL removes it; the call returns once none is in flight. */
typedef void (*trk_tap_fn)(void *ud, const double *interleaved, int frames);
void        trk_set_tap(trk_engine *e, trk_tap_fn fn, void *ud);

/* The cheat sheet for track t, lines of at most `width` characters: for a
 * track playing a sample set, each sample with its note and the key that
 * types it at `octave` ("z C-4 Clap 08"); for any other, the note keys.
 * `octave` -1 is the track's own.
 * Returns the number of lines. */
int  trk_cheat_sheet(trk_engine *e, int t, int octave, int width, char *buf, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* TRK_H */
