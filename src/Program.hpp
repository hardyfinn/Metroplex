// The menu settings (fields), the menu pages, and the CTRL knob destinations.
// No VCV Rack code here either, so the tests can check it.
//
// 2.4.0 rule: everything new is added AFTER what 2.3.0 had (fields, orders,
// scales, destinations, pages), and every new setting's default is the 2.3.0
// behaviour. So a 2.3.0 patch loads and plays exactly as before.
#pragma once
#include "Engine.hpp"
#include <string>

namespace mpx {

// ---------------------------------------------------------------- fields

enum Field {
	// ---- 2.3.0 (do not reorder: these are saved as params)
	F_TEMPO, F_DIV, F_GATELEN,
	F_LENGTH, F_ORDER,
	F_SCALE, F_ROOT, F_RANGE, F_OCTAVE,
	F_SLIDE_TYPE, F_SLIDE_AMT,
	F_MUT_PITCH, F_MUT_RHYTHM, F_MUT_SLIDES, F_MUT_SKIPS,
	F_SNAP_MODE,
	F_START,
	// ---- 2.4.0: track 1 extras (the per-track block, see TRACK_FIELDS)
	F_SWING, F_PULSE_DIV, F_GATE_STRETCH, F_HOLD_TIE, F_REST_PITCH, F_DIRECTION, F_PULSES_LEN,
	F_PROB_TARGET, F_TRANSPOSE, F_SLIDER_DIR, F_GATE_SCALE,
	F_ACC_POS, F_ACC_NEG, F_ACC_MODE, F_ACC_ORDER, F_ACC_POLAR, F_ACC_RESET, F_ACC_TRIG, F_CV_TYPE,
	// ---- 2.4.0: track 2 (its own copy of the per-track settings)
	F2_START, F2_LENGTH, F2_ORDER, F2_DIV, F2_GATELEN, F2_OCTAVE,
	F2_SWING, F2_PULSE_DIV, F2_GATE_STRETCH, F2_HOLD_TIE, F2_REST_PITCH, F2_DIRECTION, F2_PULSES_LEN,
	F2_PROB_TARGET, F2_TRANSPOSE, F2_SLIDER_DIR, F2_GATE_SCALE,
	F2_ACC_POS, F2_ACC_NEG, F2_ACC_MODE, F2_ACC_ORDER, F2_ACC_POLAR, F2_ACC_RESET, F2_ACC_TRIG, F2_CV_TYPE,
	// ---- 2.4.0: Loopy, OUT A/B, MOD lanes, snapshot chain
	F_LOOP_FROM, F_LOOP_TO, F_LOOP_PULSES, F_LOOP_TARGET,
	F_OUTA, F_OUTB,
	F_MOD_FIRST,                                   // 4 lanes x MOD_FIELDS
	F_CHAIN = F_MOD_FIRST + 4 * 6,
	F_LINK_FIRST,                                  // 8 links x (snapshot, repeats)
	NUM_FIELDS = F_LINK_FIRST + 16
};

static const int NUM_FIELDS_2_3 = F_START + 1;  // fields 2.3.0 saved in its own param block

// MOD lane fields, relative to F_MOD_FIRST + 6 * lane
enum { MF_DEST, MF_TRACK, MF_LENGTH, MF_ORDER, MF_DIV, MF_SHAPE, MOD_FIELDS };
inline int modField(int lane, int k) {
	return F_MOD_FIRST + MOD_FIELDS * lane + k;
}
inline int linkSnapField(int k) {
	return F_LINK_FIRST + 2 * k;
}
inline int linkRepField(int k) {
	return F_LINK_FIRST + 2 * k + 1;
}

static const int NUM_MODS = 4;
static const int MOD_STEPS = 8;
static const int NUM_LINKS = 8;
static const int NUM_TRACKS = 2;

// Per-track settings: which field holds each one for track 1 and track 2.
struct TrackFields {
	int start, length, order, div, gatelen, octave;
	int swing, pulseDiv, gateStretch, holdTie, restPitch, direction, pulsesLen;
	int probTarget, transpose, sliderDir, gateScale;
	int accPos, accNeg, accMode, accOrder, accPolar, accReset, accTrig, cvType;
};
static const TrackFields TRACK_FIELDS[NUM_TRACKS] = {
	{F_START, F_LENGTH, F_ORDER, F_DIV, F_GATELEN, F_OCTAVE,
		F_SWING, F_PULSE_DIV, F_GATE_STRETCH, F_HOLD_TIE, F_REST_PITCH, F_DIRECTION, F_PULSES_LEN,
		F_PROB_TARGET, F_TRANSPOSE, F_SLIDER_DIR, F_GATE_SCALE,
		F_ACC_POS, F_ACC_NEG, F_ACC_MODE, F_ACC_ORDER, F_ACC_POLAR, F_ACC_RESET, F_ACC_TRIG, F_CV_TYPE},
	{F2_START, F2_LENGTH, F2_ORDER, F2_DIV, F2_GATELEN, F2_OCTAVE,
		F2_SWING, F2_PULSE_DIV, F2_GATE_STRETCH, F2_HOLD_TIE, F2_REST_PITCH, F2_DIRECTION, F2_PULSES_LEN,
		F2_PROB_TARGET, F2_TRANSPOSE, F2_SLIDER_DIR, F2_GATE_SCALE,
		F2_ACC_POS, F2_ACC_NEG, F2_ACC_MODE, F2_ACC_ORDER, F2_ACC_POLAR, F2_ACC_RESET, F2_ACC_TRIG, F2_CV_TYPE},
};

// Track 1's field for a per-track setting -> the same setting on track 2
// (or -1 if the field is shared by both tracks).
inline int trackTwinField(int f) {
	const int* a = (const int*)&TRACK_FIELDS[0];
	const int* b = (const int*)&TRACK_FIELDS[1];
	int n = sizeof(TrackFields) / sizeof(int);
	for (int i = 0; i < n; i++)
		if (a[i] == f)
			return b[i];
	return -1;
}

enum { ACC_WRAP, ACC_PENDULUM, ACC_RANDOM, ACC_HOLD };
enum { ACC_RESET_MANUAL, ACC_RESET_AUTO, ACC_RESET_CTRL };
enum { ACC_TRIG_STAGE, ACC_TRIG_PULSE, ACC_TRIG_RATCHET };
enum { CV_STEP, CV_SRAMP, CV_PRAMP, CV_GATE };

// OUT A / OUT B sources
enum OutSource {
	OUT_OFF, OUT_CV1, OUT_CV2, OUT_MOD1, OUT_MOD2, OUT_MOD3, OUT_MOD4,
	OUT_FIRST1, OUT_LAST1, OUT_NEWSTAGE1, OUT_FIRST2, OUT_LAST2, OUT_NEWSTAGE2,
	OUT_CLOCK2, OUT_EOC2, OUT_RESET, OUT_RUN, OUT_ROOT, OUT_SLIDER1, OUT_SLIDER2,
	OUT_CTRL1_BI, OUT_CTRL1_UNI, OUT_LOOPY, OUT_ACCUM1,
	NUM_OUT_SOURCES
};
static const char* const OUT_NAMES[NUM_OUT_SOURCES] = {
	"Off", "CV lane 1", "CV lane 2", "MOD 1", "MOD 2", "MOD 3", "MOD 4",
	"First pulse 1", "Last pulse 1", "New stage 1", "First pulse 2", "Last pulse 2", "New stage 2",
	"Clock 2", "End of cycle 2", "Reset", "Run", "Root (1 V/oct)", "Slider 1 (0-5 V)", "Slider 2 (0-5 V)",
	"CTRL 1 (+-5 V)", "CTRL 1 (0-10 V)", "Loopy on", "Accum 1 (1 V/oct)",
};

enum DestKind { DEST_KIND_NONE, DEST_KIND_DIRECT, DEST_KIND_OFFSET, DEST_KIND_MUTATE, DEST_KIND_SNAPSHOT, DEST_KIND_GATE };

enum Dest {
	DEST_NONE,
	// direct: the knob sets the menu value itself
	DEST_TEMPO, DEST_DIV, DEST_GATELEN, DEST_LENGTH, DEST_ORDER, DEST_SCALE, DEST_RANGE,
	DEST_SLIDE_AMT, DEST_MUT_PITCH, DEST_MUT_RHYTHM, DEST_MUT_AMOUNT,
	// offset: noon = no change, left subtracts, right adds
	DEST_PITCH_PRE, DEST_PITCH_POST, DEST_OCTAVE, DEST_PULSES,
	DEST_SNAPSHOT,
	DEST_START,
	// ---- 2.4.0 (added after, so saved destinations stay put)
	DEST_SWING, DEST_GATE_SCALE, DEST_PULSE_DIV, DEST_PULSES_LEN, DEST_DIRECTION, DEST_ROOT,
	DEST_ORDER_ALL, DEST_SCALE_ALL, DEST_ACC_MODE, DEST_ACC_POLAR, DEST_ACC_ORDER,
	DEST_PROB, DEST_RATCH, DEST_LOOP_OFFSET,
	// gates: the right half of the knob (or more than +1 V from a MOD lane) = on
	DEST_SKIP_INVERT, DEST_SLIDER_INVERT, DEST_SLIDE_ALL, DEST_RESET, DEST_MUTE, DEST_LOOPY,
	DEST_ACC_RESET, DEST_ACC_INVERT, DEST_TRACK_SWAP,
	NUM_DESTS
};
static const int NUM_DESTS_2_3 = DEST_START + 1;

struct FieldInfo {
	const char* name;   // shown in the menu and in Rack's tooltip
	const char* unit;
	int min, max, def;
};

#define TRACK_EXTRA_FIELDS(P) \
	{P "Swing", "%", 50, 78, 50}, \
	{P "Pulse count div", "", 1, 8, 1}, \
	{P "Gate stretch", "", 0, 1, 0}, \
	{P "Hold ties", "", 0, 1, 0}, \
	{P "Rest pitch", "", 0, 1, 0}, \
	{P "Direction", "", 0, 1, 0}, \
	{P "Pulses length", "", 0, 64, 0}, \
	{P "Prob target", "", 0, 1, 0}, \
	{P "Transpose", " semis", -60, 60, 0}, \
	{P "Slider dir", "", 0, 1, 0}, \
	{P "Gate scale", "%", 10, 200, 100}, \
	{P "Accum limit +", " deg", 1, 28, 7}, \
	{P "Accum limit -", " deg", 1, 28, 7}, \
	{P "Accum mode", "", 0, 1, 0}, \
	{P "Accum order", "", 0, 3, 0}, \
	{P "Accum polarity", "", 0, 1, 0}, \
	{P "Accum reset", "", 0, 2, 1}, \
	{P "Accum step on", "", 0, 2, 0}, \
	{P "CV lane type", "", 0, 3, 0}

#define MOD_LANE_FIELDS(N) \
	{"MOD " N " destination", "", 0, NUM_DESTS - 1, 0}, \
	{"MOD " N " track", "", 0, 2, 0}, \
	{"MOD " N " length", " steps", 1, MOD_STEPS, MOD_STEPS}, \
	{"MOD " N " order", "", 0, 3, 0}, \
	{"MOD " N " div", " pulses", 1, 64, 4}, \
	{"MOD " N " shape", "", 0, 1, 0}

#define LINK_FIELDS(N, S) \
	{"Link " N " snapshot", "", 0, NUM_SNAPSHOTS_P, S}, \
	{"Link " N " repeats", " cycles", 1, 64, 4}

static const int NUM_SNAPSHOTS_P = 8;

static const FieldInfo FIELDS[NUM_FIELDS] = {
	{"Tempo", " BPM", 20, 300, 120},
	{"Clock div", "", 1, 64, 1},  // 2.3.0 went to /16; CTRL "Clock div" still covers /1-/16
	{"Gate length", "%", 1, 99, 50},
	{"Length", " stages", 1, 16, 16},
	{"Play order", "", 0, NUM_ORDERS - 1, 0},
	{"Scale", "", 0, NUM_SCALES - 1, 1},
	{"Root", "", 0, 11, 0},
	{"Slider range", " oct", 1, 4, 2},
	{"Octave", "", -3, 3, 0},
	{"Slide type", "", 0, NUM_SLIDE_TYPES - 1, 0},
	{"Slide amount", "%", 0, 100, 25},
	{"Mutate pitch", " deg", 0, 12, 3},
	{"Mutate rhythm", "", 0, 1, 1},
	{"Mutate slides", "", 0, 1, 0},
	{"Mutate skips", "", 0, 1, 0},
	{"Snapshot switch", "", 0, 1, 1},
	{"Start stage", "", 1, 16, 1},
	TRACK_EXTRA_FIELDS(""),
	{"T2 Start stage", "", 1, 16, 1},
	{"T2 Length", " stages", 1, 16, 16},
	{"T2 Play order", "", 0, NUM_ORDERS - 1, 0},
	{"T2 Clock div", "", 1, 64, 1},
	{"T2 Gate length", "%", 1, 99, 50},
	{"T2 Octave", "", -3, 3, 0},
	TRACK_EXTRA_FIELDS("T2 "),
	{"Loop from", "", 0, 16, 0},
	{"Loop to", "", 0, 16, 0},
	{"Loop pulses", "", 0, 64, 0},
	{"Loop target", "", 0, 2, 0},
	{"OUT A", "", 0, NUM_OUT_SOURCES - 1, OUT_CV1},
	{"OUT B", "", 0, NUM_OUT_SOURCES - 1, OUT_MOD1},
	MOD_LANE_FIELDS("1"), MOD_LANE_FIELDS("2"), MOD_LANE_FIELDS("3"), MOD_LANE_FIELDS("4"),
	{"Snapshot chain", "", 0, 1, 0},
	LINK_FIELDS("1", 1), LINK_FIELDS("2", 2), LINK_FIELDS("3", 0), LINK_FIELDS("4", 0),
	LINK_FIELDS("5", 0), LINK_FIELDS("6", 0), LINK_FIELDS("7", 0), LINK_FIELDS("8", 0),
};

static const char* const ACC_ORDER_NAMES[4] = {"Wrap", "Pendulum", "Random", "Hold"};
static const char* const ACC_RESET_NAMES[3] = {"Manual", "Auto", "CTRL/MOD only"};
static const char* const ACC_TRIG_NAMES[3] = {"Stage", "Pulse", "Ratchet"};
static const char* const CV_TYPE_NAMES[4] = {"Step", "sRamp", "pRamp", "Gate"};
static const char* const TRACK_TARGET_NAMES[3] = {"Track 1", "Track 2", "Both"};
static const char* const MOD_ORDER_NAMES[4] = {"Forward", "Reverse", "Pendulum", "Random"};

// What kind of setting a field is, ignoring which track it belongs to.
inline int baseField(int f) {
	if (f >= F2_START && f <= F2_CV_TYPE) {
		const int* a = (const int*)&TRACK_FIELDS[0];
		const int* b = (const int*)&TRACK_FIELDS[1];
		int n = sizeof(TrackFields) / sizeof(int);
		for (int i = 0; i < n; i++)
			if (b[i] == f)
				return a[i];
	}
	return f;
}

inline const char* onOff(int v) {
	return v ? "On" : "Off";
}

// Fields that have names rather than numbers (shown as lists in menus).
inline bool fieldIsNamed(int f) {
	int b = baseField(f);
	if (f >= F_MOD_FIRST && f < F_CHAIN) {
		int k = (f - F_MOD_FIRST) % MOD_FIELDS;
		return k == MF_DEST || k == MF_TRACK || k == MF_ORDER || k == MF_SHAPE;
	}
	if (f >= F_LINK_FIRST)
		return (f - F_LINK_FIRST) % 2 == 0;
	switch (b) {
		case F_ORDER: case F_SCALE: case F_ROOT: case F_SLIDE_TYPE: case F_MUT_RHYTHM:
		case F_MUT_SLIDES: case F_MUT_SKIPS: case F_SNAP_MODE:
		case F_GATE_STRETCH: case F_HOLD_TIE: case F_REST_PITCH: case F_DIRECTION: case F_PROB_TARGET:
		case F_SLIDER_DIR: case F_ACC_MODE: case F_ACC_ORDER: case F_ACC_POLAR: case F_ACC_RESET:
		case F_ACC_TRIG: case F_CV_TYPE: case F_LOOP_FROM: case F_LOOP_TO: case F_LOOP_TARGET:
		case F_OUTA: case F_OUTB: case F_CHAIN:
			return true;
		default: return false;
	}
}

// ---------------------------------------------------------------- per-stage lanes

enum Lane { L_RATCH, L_PROB, L_ACCUM, L_CV, L_GLEN, NUM_LANES };
struct LaneInfo {
	const char* name;
	const char* shortName;
	float min, max, def, step;
};
static const LaneInfo LANES[NUM_LANES] = {
	{"Ratchets", "RATCH", 1.f, 8.f, 1.f, 1.f},
	{"Probability", "PROB", 0.f, 100.f, 100.f, 1.f},
	{"Accumulate", "ACCUM", -7.f, 7.f, 0.f, 1.f},
	{"CV lane", "CV", -5.f, 5.f, 0.f, 0.1f},
	{"Gate length", "GATE", 0.f, 100.f, 0.f, 1.f},  // 0 = the track's gate length
};
// Lane views on the LANE page: 5 lanes x 2 tracks, then the 4 MOD lanes.
static const int NUM_LANE_VIEWS = NUM_LANES * NUM_TRACKS + NUM_MODS;

// ---------------------------------------------------------------- pages

enum Page {
	// 2.3.0 pages (the page number is saved with the patch)
	PAGE_HOME, PAGE_CLOCK, PAGE_SEQ, PAGE_SCALE, PAGE_SLIDE, PAGE_MUTATE, PAGE_CTRL1, PAGE_CTRL2, PAGE_CTRL3, PAGE_CTRL4,
	// 2.4.0
	PAGE_TRACK2, PAGE_LANE, PAGE_ACCUM, PAGE_LOOPY, PAGE_MOD, PAGE_OUT,
	NUM_PAGES
};

static const int NUM_CTRLS = 4;  // CTRL 1-2 are knobs (plus CV), CTRL 3-4 are CV inputs

inline bool isCtrlPage(int p) {
	return p >= PAGE_CTRL1 && p < PAGE_CTRL1 + NUM_CTRLS;
}

struct PageInfo {
	const char* title;
	int count;
	int fields[32];
};

#define LINK_ROWS(K) linkSnapField(K), linkRepField(K)
#define ACC_ROWS(T) TRACK_FIELDS[T].accPos, TRACK_FIELDS[T].accNeg, TRACK_FIELDS[T].accMode, TRACK_FIELDS[T].accOrder, \
	TRACK_FIELDS[T].accPolar, TRACK_FIELDS[T].accReset, TRACK_FIELDS[T].accTrig
#define MOD_ROWS(L) modField(L, 0), modField(L, 1), modField(L, 2), modField(L, 3), modField(L, 4), modField(L, 5)

static const PageInfo PAGES[NUM_PAGES] = {
	{"HOME", 0, {}},
	{"CLOCK", 8, {F_TEMPO, F_DIV, F_GATELEN, F_SWING, F_GATE_SCALE, F_PULSE_DIV, F_GATE_STRETCH, F_HOLD_TIE}},
	{"SEQUENCE", 23, {F_START, F_LENGTH, F_ORDER, F_DIRECTION, F_PULSES_LEN, F_PROB_TARGET, F_SNAP_MODE, F_CHAIN,
		LINK_ROWS(0), LINK_ROWS(1), LINK_ROWS(2), LINK_ROWS(3), LINK_ROWS(4), LINK_ROWS(5), LINK_ROWS(6), LINK_ROWS(7)}},
	{"SCALE", 7, {F_SCALE, F_ROOT, F_RANGE, F_OCTAVE, F_TRANSPOSE, F_SLIDER_DIR, F_REST_PITCH}},
	{"SLIDE", 2, {F_SLIDE_TYPE, F_SLIDE_AMT}},
	{"MUTATE", 4, {F_MUT_PITCH, F_MUT_RHYTHM, F_MUT_SLIDES, F_MUT_SKIPS}},
	{"CTRL 1", 0, {}},
	{"CTRL 2", 0, {}},
	{"CTRL 3", 0, {}},
	{"CTRL 4", 0, {}},
	{"TRACK 2", 17, {F2_START, F2_LENGTH, F2_ORDER, F2_DIRECTION, F2_PULSES_LEN, F2_DIV, F2_SWING, F2_GATELEN,
		F2_GATE_SCALE, F2_PULSE_DIV, F2_GATE_STRETCH, F2_HOLD_TIE, F2_OCTAVE, F2_TRANSPOSE, F2_SLIDER_DIR,
		F2_REST_PITCH, F2_PROB_TARGET}},
	{"LANE", 0, {}},
	{"ACCUM", 14, {ACC_ROWS(0), ACC_ROWS(1)}},
	{"LOOPY", 4, {F_LOOP_FROM, F_LOOP_TO, F_LOOP_PULSES, F_LOOP_TARGET}},
	{"MOD", 24, {MOD_ROWS(0), MOD_ROWS(1), MOD_ROWS(2), MOD_ROWS(3)}},
	{"OUT A/B", 4, {F_OUTA, F_OUTB, F_CV_TYPE, F2_CV_TYPE}},
};

// ---------------------------------------------------------------- CTRL destinations

struct DestInfo {
	const char* name;
	const char* help;
	int kind;
	int field;   // for direct destinations: the field it takes over
	int range;   // for offsets: the amount at full left/right. For direct: top value (0 = the field's own max)
};

static const DestInfo DESTS[NUM_DESTS] = {
	{"None", "Not assigned", DEST_KIND_NONE, -1, 0},
	{"Tempo", "Sets the internal tempo, 20 to 300 BPM", DEST_KIND_DIRECT, F_TEMPO, 0},
	{"Clock div", "Sets the clock division, /1 to /16", DEST_KIND_DIRECT, F_DIV, 16},
	{"Gate length", "Sets gate length, 1 to 99%", DEST_KIND_DIRECT, F_GATELEN, 0},
	{"Length", "Sets how many stages play, 1 to 16", DEST_KIND_DIRECT, F_LENGTH, 0},
	{"Play order", "Picks one of the first 8 play orders", DEST_KIND_DIRECT, F_ORDER, NUM_ORDERS_2_3 - 1},
	{"Scale", "Picks one of the first 18 scales", DEST_KIND_DIRECT, F_SCALE, NUM_SCALES_2_3 - 1},
	{"Slider range", "Sets the slider range, 1 to 4 octaves", DEST_KIND_DIRECT, F_RANGE, 0},
	{"Slide amount", "Sets the slide amount, 0 to 100%", DEST_KIND_DIRECT, F_SLIDE_AMT, 0},
	{"Mutate pitch", "Sets how far Mutate moves notes, off to 12 scale degrees", DEST_KIND_DIRECT, F_MUT_PITCH, 0},
	{"Mutate rhythm", "Left half = Off, right half = On", DEST_KIND_DIRECT, F_MUT_RHYTHM, 0},
	{"Mutate amount", "Noon = none. Adds to or takes from the MUTATE knob", DEST_KIND_MUTATE, -1, 0},
	{"Pitch pre", "Noon = none. Shifts every note up to 12 semitones, then puts it back in the scale", DEST_KIND_OFFSET, -1, 12},
	{"Pitch post", "Noon = none. Shifts every note up to 12 semitones after the scale (chromatic)", DEST_KIND_OFFSET, -1, 12},
	{"Octave", "Noon = none. Shifts up to 2 octaves", DEST_KIND_OFFSET, -1, 2},
	{"Pulse count", "Noon = none. Adds or removes up to 7 pulses on every stage", DEST_KIND_OFFSET, -1, 7},
	{"Snapshot", "Picks snapshot 1 to 8 across the knob's travel", DEST_KIND_SNAPSHOT, -1, 0},
	{"Start stage", "Sets the stage the sequence starts on, 1 to 16", DEST_KIND_DIRECT, F_START, 0},
	{"Swing", "Sets the swing, 50% (straight) to 78%", DEST_KIND_DIRECT, F_SWING, 0},
	{"Gate scale", "Scales every gate length, 10 to 200%", DEST_KIND_DIRECT, F_GATE_SCALE, 0},
	{"Pulse count div", "Groups Multi pulses into longer gates, /1 to /8", DEST_KIND_DIRECT, F_PULSE_DIV, 0},
	{"Pulses length", "Resets the track after this many pulses. Far left = Auto", DEST_KIND_DIRECT, F_PULSES_LEN, 0},
	{"Direction", "Left half = forward, right half = reverse", DEST_KIND_DIRECT, F_DIRECTION, 0},
	{"Root", "Sets the root note, C to B", DEST_KIND_DIRECT, F_ROOT, 0},
	{"Play order (all)", "Picks any of the 21 play orders", DEST_KIND_DIRECT, F_ORDER, 0},
	{"Scale (all)", "Picks any of the 51 scales and chord shapes", DEST_KIND_DIRECT, F_SCALE, 0},
	{"Accum mode", "Left half = Stage, right half = Track", DEST_KIND_DIRECT, F_ACC_MODE, 0},
	{"Accum polarity", "Left half = Bipolar, right half = Unipolar", DEST_KIND_DIRECT, F_ACC_POLAR, 0},
	{"Accum order", "Wrap, Pendulum, Random, Hold", DEST_KIND_DIRECT, F_ACC_ORDER, 0},
	{"Prob +-", "Noon = none. Adds to or takes from every stage's probability", DEST_KIND_OFFSET, -1, 100},
	{"Ratchet +-", "Noon = none. Adds or removes up to 7 ratchets on every stage", DEST_KIND_OFFSET, -1, 7},
	{"Loopy offset", "Noon = none. Moves the Loopy start up to 15 stages", DEST_KIND_OFFSET, -1, 15},
	{"Skip invert", "Right half: skipped stages play and the others are skipped", DEST_KIND_GATE, -1, 0},
	{"Slider invert", "Right half: every slider is turned upside down", DEST_KIND_GATE, -1, 0},
	{"Slide (all)", "Right half: every stage slides", DEST_KIND_GATE, -1, 0},
	{"Reset", "Moving into the right half resets the track", DEST_KIND_GATE, -1, 0},
	{"Mute", "Right half: the track's gates are muted", DEST_KIND_GATE, -1, 0},
	{"Loopy", "Right half: Loopy is on", DEST_KIND_GATE, -1, 0},
	{"Accum reset", "Moving into the right half resets the accumulators", DEST_KIND_GATE, -1, 0},
	{"Accum invert", "Right half: every accumulator moves the other way", DEST_KIND_GATE, -1, 0},
	{"Track swap", "Right half: track 1 and track 2 swap outputs", DEST_KIND_GATE, -1, 0},
};

// Text for a field's value, as the display shows it.
inline std::string fieldText(int f, int v) {
	char buf[40];
	int b = baseField(f);
	if (f >= F_MOD_FIRST && f < F_CHAIN) {
		int k = (f - F_MOD_FIRST) % MOD_FIELDS;
		switch (k) {
			case MF_DEST: return DESTS[std::min(std::max(v, 0), NUM_DESTS - 1)].name;
			case MF_TRACK: return TRACK_TARGET_NAMES[std::min(std::max(v, 0), 2)];
			case MF_LENGTH: snprintf(buf, sizeof buf, "%d", v); return buf;
			case MF_ORDER: return MOD_ORDER_NAMES[std::min(std::max(v, 0), 3)];
			case MF_DIV: snprintf(buf, sizeof buf, "/%d", v); return buf;
			case MF_SHAPE: return v ? "Ramp" : "Step";
		}
	}
	if (f >= F_LINK_FIRST) {
		if ((f - F_LINK_FIRST) % 2 == 0) {
			if (v == 0) return "End";
			snprintf(buf, sizeof buf, "Snap %d", v);
			return buf;
		}
		snprintf(buf, sizeof buf, "x%d", v);
		return buf;
	}
	switch (b) {
		case F_TEMPO: snprintf(buf, sizeof buf, "%d BPM", v); break;
		case F_DIV: snprintf(buf, sizeof buf, "/%d", v); break;
		case F_GATELEN: snprintf(buf, sizeof buf, "%d%%", v); break;
		case F_LENGTH: snprintf(buf, sizeof buf, "%d", v); break;
		case F_START: snprintf(buf, sizeof buf, "%d", v); break;
		case F_ORDER: return ORDER_NAMES[std::min(std::max(v, 0), NUM_ORDERS - 1)];
		case F_SCALE: return SCALES[std::min(std::max(v, 0), NUM_SCALES - 1)].name;
		case F_ROOT: return NOTE_NAMES[floorMod(v, 12)];
		case F_RANGE: snprintf(buf, sizeof buf, "%d oct", v); break;
		case F_OCTAVE: snprintf(buf, sizeof buf, "%+d", v); break;
		case F_SLIDE_TYPE: return SLIDE_NAMES[std::min(std::max(v, 0), NUM_SLIDE_TYPES - 1)];
		case F_SLIDE_AMT: snprintf(buf, sizeof buf, "%d%%", v); break;
		case F_MUT_PITCH:
			if (v == 0) return "Off";
			snprintf(buf, sizeof buf, "+-%d deg", v);
			break;
		case F_MUT_RHYTHM:
		case F_MUT_SLIDES:
		case F_MUT_SKIPS: return onOff(v);
		case F_SNAP_MODE: return v ? "End of cycle" : "Now";
		case F_SWING: snprintf(buf, sizeof buf, "%d%%", v); break;
		case F_PULSE_DIV: snprintf(buf, sizeof buf, "/%d", v); break;
		case F_GATE_STRETCH:
		case F_HOLD_TIE:
		case F_CHAIN: return onOff(v);
		case F_REST_PITCH: return v ? "Hold" : "Update";
		case F_DIRECTION: return v ? "Reverse" : "Forward";
		case F_PULSES_LEN:
		case F_LOOP_PULSES:
			if (v == 0) return "Auto";
			snprintf(buf, sizeof buf, "%d", v);
			break;
		case F_PROB_TARGET: return v ? "Pulse" : "Stage";
		case F_TRANSPOSE: snprintf(buf, sizeof buf, "%+d st", v); break;
		case F_SLIDER_DIR: return v ? "Inverted" : "Normal";
		case F_GATE_SCALE: snprintf(buf, sizeof buf, "%d%%", v); break;
		case F_ACC_POS: snprintf(buf, sizeof buf, "+%d", v); break;
		case F_ACC_NEG: snprintf(buf, sizeof buf, "-%d", v); break;
		case F_ACC_MODE: return v ? "Track" : "Stage";
		case F_ACC_ORDER: return ACC_ORDER_NAMES[std::min(std::max(v, 0), 3)];
		case F_ACC_POLAR: return v ? "Unipolar" : "Bipolar";
		case F_ACC_RESET: return ACC_RESET_NAMES[std::min(std::max(v, 0), 2)];
		case F_ACC_TRIG: return ACC_TRIG_NAMES[std::min(std::max(v, 0), 2)];
		case F_CV_TYPE: return CV_TYPE_NAMES[std::min(std::max(v, 0), 3)];
		case F_LOOP_FROM:
			if (v == 0) return "Playing stage";
			snprintf(buf, sizeof buf, "Stage %d", v);
			break;
		case F_LOOP_TO:
			if (v == 0) return "Same (1 stage)";
			snprintf(buf, sizeof buf, "Stage %d", v);
			break;
		case F_LOOP_TARGET: return TRACK_TARGET_NAMES[std::min(std::max(v, 0), 2)];
		case F_OUTA:
		case F_OUTB: return OUT_NAMES[std::min(std::max(v, 0), NUM_OUT_SOURCES - 1)];
		default: snprintf(buf, sizeof buf, "%d", v); break;
	}
	return buf;
}

// Knob position plus CV (+-5 V moves the whole range), as 0..1.
inline float ctrlAmount(float knob, float cv) {
	return std::min(std::max(knob + cv / 10.f, 0.f), 1.f);
}

inline int directValue(int field, float amount) {
	const FieldInfo& fi = FIELDS[field];
	return fi.min + (int)std::lround(amount * (fi.max - fi.min));
}

// The value a direct destination sets (some cover less than the field's range).
inline int destDirectValue(int d, float amount) {
	const DestInfo& di = DESTS[d];
	const FieldInfo& fi = FIELDS[di.field];
	int top = di.range > 0 ? di.range : fi.max;
	return fi.min + (int)std::lround(amount * (top - fi.min));
}

inline int offsetValue(int range, float amount) {
	return (int)std::lround((amount - 0.5f) * 2.f * range);
}

// What the CTRLs and MOD lanes do to one track, beyond its menu settings.
struct TrackMods {
	int probOffset = 0;
	int ratchOffset = 0;
	int loopOffset = 0;
	bool skipInvert = false, sliderInvert = false, slideAll = false, reset = false, mute = false,
		loopy = false, accReset = false, accInvert = false;
};

// Everything the module needs after the CTRL knobs are applied.
struct Effective {
	int value[NUM_FIELDS];
	int owner[NUM_FIELDS];  // 0 = menu, 1-4 = that CTRL
	Settings eng;           // track 1 (the 2.3.0 track)
	Settings eng2;          // track 2
	TrackMods mods[NUM_TRACKS];
	bool trackSwap = false;
	float mutateOffset = 0.f;  // added to the MUTATE knob (-1..+1)
	int snapshot = -1;         // a CTRL picks this snapshot (0..7), -1 = none

	const Settings& track(int t) const {
		return t == 0 ? eng : eng2;
	}
};

// One modulator: a CTRL (amount 0..1, noon = none) or a MOD lane (volts).
struct ModSource {
	int dest = DEST_NONE;
	int target = 0;      // 0 = track 1, 1 = track 2, 2 = both
	float amount = 0.5f; // CTRL: knob + CV, 0..1
	bool isLane = false; // MOD lane: amount is volts (+-5) and adds to the menu value
	float volts = 0.f;
};

// prog: the menu values. src: the CTRLs then the MOD lanes (count of them).
// transposeVolts: the TRANSPOSE input (added before quantizing, both tracks).
inline void computeEffectiveFull(const int* prog, const ModSource* src, int count, float transposeVolts, Effective* out) {
	for (int f = 0; f < NUM_FIELDS; f++) {
		out->value[f] = prog[f];
		out->owner[f] = 0;
	}
	float preSemis[2] = {transposeVolts * 12.f, transposeVolts * 12.f};
	int postSemis[2] = {0, 0}, octave[2] = {0, 0}, pulses[2] = {0, 0};
	out->mutateOffset = 0.f;
	out->snapshot = -1;
	out->trackSwap = false;
	for (int t = 0; t < NUM_TRACKS; t++)
		out->mods[t] = TrackMods();
	// Higher-numbered CTRLs are applied later, so they win when two set the same thing.
	for (int k = 0; k < count; k++) {
		const ModSource& m = src[k];
		int d = m.dest;
		if (d <= DEST_NONE || d >= NUM_DESTS)
			continue;
		const DestInfo& di = DESTS[d];
		bool on[2] = {m.target == 0 || m.target == 2, m.target == 1 || m.target == 2};
		if (di.kind == DEST_KIND_DIRECT) {
			for (int t = 0; t < NUM_TRACKS; t++) {
				int f = di.field;
				int twin = trackTwinField(f);
				if (twin >= 0) {
					if (!on[t])
						continue;
					if (t == 1)
						f = twin;
				}
				else if (t == 1) {
					continue;  // a shared setting: set it once
				}
				int v;
				if (m.isLane) {
					const FieldInfo& fi = FIELDS[f];
					int top = di.range > 0 ? di.range : fi.max;
					float span = (float)std::max(top - fi.min, 1);
					float a = (out->value[f] - fi.min) / span + m.volts / 10.f;
					v = fi.min + (int)std::lround(std::min(std::max(a, 0.f), 1.f) * span);
					v = std::min(std::max(v, fi.min), fi.max);
				}
				else {
					v = destDirectValue(d, m.amount);
					out->owner[f] = k + 1;
				}
				out->value[f] = v;
			}
		}
		else if (di.kind == DEST_KIND_OFFSET) {
			float a = m.isLane ? std::min(std::max(0.5f + m.volts / 10.f, 0.f), 1.f) : m.amount;
			int v = offsetValue(di.range, a);
			for (int t = 0; t < NUM_TRACKS; t++) {
				if (!on[t])
					continue;
				if (d == DEST_PITCH_PRE) preSemis[t] += v;
				else if (d == DEST_PITCH_POST) postSemis[t] += v;
				else if (d == DEST_OCTAVE) octave[t] += v;
				else if (d == DEST_PULSES) pulses[t] += v;
				else if (d == DEST_PROB) out->mods[t].probOffset += v;
				else if (d == DEST_RATCH) out->mods[t].ratchOffset += v;
				else if (d == DEST_LOOP_OFFSET) out->mods[t].loopOffset += v;
			}
		}
		else if (di.kind == DEST_KIND_MUTATE) {
			float a = m.isLane ? std::min(std::max(0.5f + m.volts / 10.f, 0.f), 1.f) : m.amount;
			out->mutateOffset += (a - 0.5f) * 2.f;
		}
		else if (di.kind == DEST_KIND_SNAPSHOT) {
			float a = m.isLane ? std::min(std::max(m.volts / 5.f, 0.f), 1.f) : m.amount;
			out->snapshot = std::min((int)(a * 8.f), 7);
		}
		else if (di.kind == DEST_KIND_GATE) {
			bool high = m.isLane ? (m.volts > 1.f) : (m.amount > 0.5f);
			if (!high)
				continue;
			if (d == DEST_TRACK_SWAP) {
				out->trackSwap = true;
				continue;
			}
			for (int t = 0; t < NUM_TRACKS; t++) {
				if (!on[t])
					continue;
				TrackMods& tm = out->mods[t];
				switch (d) {
					case DEST_SKIP_INVERT: tm.skipInvert = true; break;
					case DEST_SLIDER_INVERT: tm.sliderInvert = true; break;
					case DEST_SLIDE_ALL: tm.slideAll = true; break;
					case DEST_RESET: tm.reset = true; break;
					case DEST_MUTE: tm.mute = true; break;
					case DEST_LOOPY: tm.loopy = true; break;
					case DEST_ACC_RESET: tm.accReset = true; break;
					case DEST_ACC_INVERT: tm.accInvert = true; break;
					default: break;
				}
			}
		}
	}
	const int* v = out->value;
	for (int t = 0; t < NUM_TRACKS; t++) {
		const TrackFields& tf = TRACK_FIELDS[t];
		Settings& s = (t == 0) ? out->eng : out->eng2;
		s.length = v[tf.length];
		s.start = v[tf.start] - 1;
		s.order = v[tf.order];
		s.scale = v[F_SCALE];
		s.root = v[F_ROOT];
		s.range = v[F_RANGE];
		s.octave = std::min(std::max(v[tf.octave] + octave[t], -5), 5);
		s.preSemis = preSemis[t];
		s.postSemis = postSemis[t] + v[tf.transpose];
		s.pulseOffset = pulses[t];
		s.slideType = v[F_SLIDE_TYPE];
		s.direction = v[tf.direction];
	}
}

// The 2.3.0 call: CTRLs only, all aimed at track 1.
inline void computeEffective(const int* prog, const int* dest, const float* amount, float transposeVolts, Effective* out, int count = 2) {
	ModSource src[NUM_CTRLS];
	int n = std::min(count, NUM_CTRLS);
	for (int k = 0; k < n; k++) {
		src[k].dest = dest[k];
		src[k].amount = amount[k];
	}
	computeEffectiveFull(prog, src, n, transposeVolts, out);
}

}  // namespace mpx
