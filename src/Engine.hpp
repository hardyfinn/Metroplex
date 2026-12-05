// Metroplex sequencer engine. This file has no VCV Rack code in it, so the
// test program in test/ can run it on its own.
//
// The engine knows about stages, play orders, skips, slides and scales.
// The Rack module (Metroplex.cpp) handles clocks, gate timing and slides,
// and asks the engine what to play on each clock pulse.
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <cstdio>

namespace mpx {

static const int NUM_STAGES = 16;

// ---------------------------------------------------------------- scales

struct Scale {
	const char* name;
	const char* shortName;
	int count;          // notes per octave
	int notes[12];      // semitones above the root
};

static const Scale SCALES[] = {
	{"Chromatic", "Chrom", 12, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
	{"Major", "Major", 7, {0, 2, 4, 5, 7, 9, 11}},
	{"Natural minor", "Minor", 7, {0, 2, 3, 5, 7, 8, 10}},
	{"Harmonic minor", "HarMin", 7, {0, 2, 3, 5, 7, 8, 11}},
	{"Melodic minor", "MelMin", 7, {0, 2, 3, 5, 7, 9, 11}},
	{"Dorian", "Dorian", 7, {0, 2, 3, 5, 7, 9, 10}},
	{"Phrygian", "Phryg", 7, {0, 1, 3, 5, 7, 8, 10}},
	{"Lydian", "Lydian", 7, {0, 2, 4, 6, 7, 9, 11}},
	{"Mixolydian", "Mixo", 7, {0, 2, 4, 5, 7, 9, 10}},
	{"Locrian", "Locr", 7, {0, 1, 3, 5, 6, 8, 10}},
	{"Major pentatonic", "MajPen", 5, {0, 2, 4, 7, 9}},
	{"Minor pentatonic", "MinPen", 5, {0, 3, 5, 7, 10}},
	{"Blues", "Blues", 6, {0, 3, 5, 6, 7, 10}},
	{"Whole tone", "Whole", 6, {0, 2, 4, 6, 8, 10}},
	{"Hirajoshi", "Hira", 5, {0, 2, 3, 7, 8}},
	{"Phrygian dominant", "PhrDom", 7, {0, 1, 4, 5, 7, 8, 10}},
	{"Octaves only", "Oct", 1, {0}},
	{"Fifths", "Fifths", 2, {0, 7}},
	// 2.4.0: the rest of the Metropolix factory list, then its chord shapes.
	// New scales go on the end so saved patches keep their scale.
	{"Dorian b2", "Dor b2", 7, {0, 1, 3, 5, 7, 9, 10}},
	{"Lydian augmented", "LydAug", 7, {0, 2, 4, 6, 8, 9, 11}},
	{"Lydian dominant", "LydDom", 7, {0, 2, 4, 6, 7, 9, 10}},
	{"Mixolydian b6", "Mix b6", 7, {0, 2, 4, 5, 7, 8, 10}},
	{"Aeolian b5", "Aeo b5", 7, {0, 2, 3, 5, 6, 8, 10}},
	{"Super Locrian", "SupLoc", 7, {0, 1, 3, 4, 6, 8, 10}},
	{"Locrian nat 6", "Loc n6", 7, {0, 1, 3, 5, 6, 9, 10}},
	{"Ionian #5", "Ion #5", 7, {0, 2, 4, 5, 8, 9, 11}},
	{"Dorian #4", "Dor #4", 7, {0, 2, 3, 6, 7, 9, 10}},
	{"Lydian #2", "Lyd #2", 7, {0, 3, 4, 6, 7, 9, 11}},
	{"Altered", "Altrd", 7, {0, 1, 3, 4, 6, 8, 9}},
	{"Whole-half diminished", "WH dim", 8, {0, 2, 3, 5, 6, 8, 9, 11}},
	{"Half-whole diminished", "HW dim", 8, {0, 1, 3, 4, 6, 7, 9, 10}},
	{"Bhairav / Arabic", "Bhairv", 7, {0, 1, 4, 5, 7, 8, 11}},
	{"Hungarian minor", "HunMin", 7, {0, 2, 3, 6, 7, 8, 11}},
	{"Chinese", "Chinse", 5, {0, 4, 6, 7, 11}},
	{"In-sen", "In-sen", 5, {0, 1, 5, 7, 10}},
	{"Kumoi", "Kumoi", 5, {0, 2, 3, 7, 9}},
	{"Pelog", "Pelog", 5, {0, 1, 3, 7, 8}},
	{"Chord: major", "Maj", 3, {0, 4, 7}},
	{"Chord: major 6th", "Maj6", 4, {0, 4, 7, 9}},
	{"Chord: major 7th", "Maj7", 4, {0, 4, 7, 11}},
	{"Chord: major 7th b5", "M7b5", 4, {0, 4, 6, 11}},
	{"Chord: major 7th #5", "M7#5", 4, {0, 4, 8, 11}},
	{"Chord: dominant 7th", "Dom7", 4, {0, 4, 7, 10}},
	{"Chord: major 9th", "Maj9", 5, {0, 2, 4, 7, 11}},
	{"Chord: minor", "Min", 3, {0, 3, 7}},
	{"Chord: minor 6th", "Min6", 4, {0, 3, 7, 9}},
	{"Chord: minor 7th", "Min7", 4, {0, 3, 7, 10}},
	{"Chord: minor 7th b5", "m7b5", 4, {0, 3, 6, 10}},
	{"Chord: diminished 7th", "Dim7", 4, {0, 3, 6, 9}},
	{"Chord: minor 9th", "Min9", 5, {0, 2, 3, 7, 10}},
	{"Chord: minor 11th", "Min11", 6, {0, 2, 3, 5, 7, 10}},
};
static const int NUM_SCALES_2_3 = 18;  // how many scales 2.3.0 had (CTRL "Scale" keeps this range)
static const int NUM_SCALES = sizeof(SCALES) / sizeof(SCALES[0]);

static const char* const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

inline int floorDiv(int a, int b) {
	int q = a / b;
	if ((a % b != 0) && ((a < 0) != (b < 0)))
		q--;
	return q;
}
inline int floorMod(int a, int b) {
	return a - floorDiv(a, b) * b;
}

// Scale degree (0 = root, 7 = next octave's root in a 7-note scale) to semitones.
inline int degreeToSemis(const Scale& s, int degree) {
	return floorDiv(degree, s.count) * 12 + s.notes[floorMod(degree, s.count)];
}

// Nearest scale note to a (fractional) number of semitones above the root.
// A tie goes to the lower note.
inline int quantizeSemis(const Scale& s, float semis) {
	int base = (int)std::floor(semis / 12.f) * 12;
	int best = 0;
	float bestDist = 1e9f;
	for (int oct = -1; oct <= 1; oct++) {
		for (int i = 0; i < s.count; i++) {
			int n = base + oct * 12 + s.notes[i];
			float d = std::fabs((float)n - semis);
			if (d < bestDist - 1e-4f) {
				bestDist = d;
				best = n;
			}
		}
	}
	return best;
}

// ---------------------------------------------------------------- settings

enum GateType { GATE_REST, GATE_SINGLE, GATE_MULTI, GATE_HOLD, NUM_GATE_TYPES };
static const char* const GATE_NAMES[NUM_GATE_TYPES] = {"Rest", "Single", "Multi", "Hold"};

// The first eight are the 2.3.0 orders, in the same place so saved patches
// keep theirs. 2.4.0 adds the rest of the Metropolix list after them.
enum Order { ORDER_FORWARD, ORDER_REVERSE, ORDER_PENDULUM, ORDER_PINGPONG,
	ORDER_CONVERGE, ORDER_DIVERGE, ORDER_RANDOM, ORDER_BROWNIAN,
	ORDER_ODDEVEN, ORDER_JUMP2, ORDER_JUMP3, ORDER_JUMP4, ORDER_JUMP5, ORDER_HOPSCOTCH,
	ORDER_ARP3, ORDER_ARP4S2, ORDER_ARP4S1, ORDER_GROWING, ORDER_SHRINKING, ORDER_PEDAL, ORDER_SHUFFLE,
	NUM_ORDERS };
static const int NUM_ORDERS_2_3 = 8;
static const char* const ORDER_NAMES[NUM_ORDERS] = {"Forward", "Reverse", "Pendulum", "Ping-pong",
	"Converge", "Diverge", "Random", "Brownian",
	"Odd/Even", "Jump by 2", "Jump by 3", "Jump by 4", "Jump by 5", "Hopscotch",
	"Arp 3 shift -1", "Arp 4 shift -2", "Arp 4 shift -1", "Growing", "Shrinking", "Pedal point", "Shuffle"};
static const char* const ORDER_SHORT[NUM_ORDERS] = {"Fwd", "Rev", "Pend", "PingP", "Conv", "Div", "Rand", "Brown",
	"OddEv", "Jump2", "Jump3", "Jump4", "Jump5", "Hop", "Arp3", "Arp4-2", "Arp4-1", "Grow", "Shrnk", "Pedal", "Shufl"};

enum SlideType { SLIDE_TEMPO, SLIDE_ANALOG, SLIDE_ACID, NUM_SLIDE_TYPES };
static const char* const SLIDE_NAMES[NUM_SLIDE_TYPES] = {"Tempo", "Analog", "Acid"};

struct Stage {
	float pitch = 0.f;  // slider, 0..1
	int pulses = 1;     // 1..8
	int gate = GATE_SINGLE;
	bool slide = false;
	bool skip = false;   // skipped stages are not played at all
	bool mutable_ = true;  // MUT button: this stage may be changed by Mutate
	int degreeOffset = 0;  // set by Mutate: scale degrees added to the slider's note
};

// Everything the engine needs for one pulse, after the CTRL knobs have had
// their say.
struct Settings {
	int length = 16;          // 1..16 stages
	int start = 0;            // first stage of the window, 0..15 (wraps past 16)
	int order = ORDER_FORWARD;
	int scale = 1;            // index into SCALES
	int root = 0;             // 0..11
	int range = 2;            // slider range in octaves, 1..4
	int octave = 0;           // -3..+3
	float preSemis = 0.f;     // added before quantizing (CTRL + TRANSPOSE input)
	int postSemis = 0;        // added after quantizing, chromatic
	int pulseOffset = 0;      // added to every stage's pulse count
	int slideType = SLIDE_TEMPO;
	int direction = 0;        // 2.4.0: 0 = forward, 1 = reverse (mirrors any order)
};

// What happens on one pulse.
struct PulseEvent {
	int stage = 0;
	int pulseIndex = 0;       // 0 = first pulse of the stage
	int stagePulses = 1;      // how many pulses this stage lasts
	bool newStage = false;
	bool gate = false;        // start a gate on this pulse
	bool holdGate = false;    // the gate lasts the whole stage
	bool slide = false;       // glide into this stage
	bool tie = false;         // Acid: the gate runs on into the next stage (legato)
	bool endOfCycle = false;  // first stage of a new cycle
};

// ---------------------------------------------------------------- engine

struct SeqEngine {
	int stage = -1;       // stage now playing, -1 = waiting for the first pulse
	int pulseInStage = 0; // pulses already played in this stage
	int stepCount = 0;    // stages played since reset (drives the orders)
	int walk = 0;         // Brownian position
	bool allSkipped = false;
	bool acidArmed = false;  // Acid: the stage just played had SLIDE on, so glide into the next
	uint32_t rng = 0x12345678u;
	// Shuffle: one random order, kept until a reset or a new length
	int shuffleLen = -1;
	int shuffle[NUM_STAGES] = {};

	void reset() {
		stage = -1;
		allSkipped = false;
		acidArmed = false;
		pulseInStage = 0;
		stepCount = 0;
		walk = 0;
		shuffleLen = -1;
	}

	uint32_t random() {
		// xorshift32
		rng ^= rng << 13;
		rng ^= rng >> 17;
		rng ^= rng << 5;
		return rng;
	}

	static int gcd(int a, int b) {
		while (b) {
			int t = a % b;
			a = b;
			b = t;
		}
		return a;
	}

	static int jumpBy(int order) {
		return order - ORDER_JUMP2 + 2;
	}

	static int cycleLength(int order, int len) {
		switch (order) {
			case ORDER_PENDULUM: return std::max(1, 2 * len - 2);
			case ORDER_PINGPONG: return 2 * len;
			case ORDER_JUMP2: case ORDER_JUMP3: case ORDER_JUMP4: case ORDER_JUMP5:
				return len / gcd(len, jumpBy(order));
			case ORDER_HOPSCOTCH: return 2 * len;
			case ORDER_ARP3: return 3 * len;
			case ORDER_ARP4S2: return 4 * len;
			case ORDER_ARP4S1: return 4 * ((len + 1) / 2);
			case ORDER_GROWING:
			case ORDER_SHRINKING: return len * (len + 1) / 2;
			case ORDER_PEDAL: return std::max(1, 2 * (len - 1));
			default: return len;
		}
	}

	// Stage for the t-th step of a cycle (orders that are not random).
	static int orderedStage(int order, int len, int t) {
		switch (order) {
			case ORDER_REVERSE: return len - 1 - t;
			case ORDER_PENDULUM: return (t < len) ? t : 2 * len - 2 - t;
			case ORDER_PINGPONG: return (t < len) ? t : 2 * len - 1 - t;
			case ORDER_CONVERGE: return (t % 2 == 0) ? t / 2 : len - 1 - t / 2;
			case ORDER_DIVERGE: {
				int u = len - 1 - t;
				return (u % 2 == 0) ? u / 2 : len - 1 - u / 2;
			}
			case ORDER_ODDEVEN: {
				int odds = (len + 1) / 2;  // stages 1, 3, 5... (0-based 0, 2, 4...)
				return (t < odds) ? 2 * t : 2 * (t - odds) + 1;
			}
			case ORDER_JUMP2: case ORDER_JUMP3: case ORDER_JUMP4: case ORDER_JUMP5:
				return (t * jumpBy(order)) % len;
			case ORDER_HOPSCOTCH: return (t % 2 == 0) ? t / 2 : (t / 2 + 2) % len;
			case ORDER_ARP3: return (t / 3 + t % 3) % len;
			case ORDER_ARP4S2: return (t / 4 + t % 4) % len;
			case ORDER_ARP4S1: return (2 * (t / 4) + t % 4) % len;
			case ORDER_GROWING: {
				int g = 1;
				while (t >= g) { t -= g; g++; }
				return t;
			}
			case ORDER_SHRINKING: {
				int g = len;
				while (t >= g && g > 1) { t -= g; g--; }
				return t;
			}
			case ORDER_PEDAL: return (len <= 1 || t % 2 == 0) ? 0 : t / 2 + 1;
			default: return t;
		}
	}

	int nextStage(const Settings& s, bool* endOfCycle) {
		int len = std::min(std::max(s.length, 1), NUM_STAGES);
		int cyc = cycleLength(s.order, len);
		int t = stepCount % cyc;
		*endOfCycle = (t == 0);
		stepCount++;
		bool rev = s.direction != 0;
		if (s.order == ORDER_RANDOM)
			return physical(s, (int)(random() % (uint32_t)len));
		if (s.order == ORDER_BROWNIAN) {
			if (stepCount > 1) {
				int r = (int)(random() % 4u);  // back, stay, forward, forward
				walk += (r == 0) ? -1 : (r == 1) ? 0 : 1;
			}
			else {
				walk = 0;
			}
			walk = floorMod(walk, len);
			return physical(s, rev ? len - 1 - walk : walk);
		}
		if (s.order == ORDER_SHUFFLE) {
			if (shuffleLen != len) {
				for (int i = 0; i < len; i++)
					shuffle[i] = i;
				for (int i = len - 1; i > 0; i--) {
					int j = (int)(random() % (uint32_t)(i + 1));
					std::swap(shuffle[i], shuffle[j]);
				}
				shuffleLen = len;
			}
			int j = shuffle[t];
			return physical(s, rev ? len - 1 - j : j);
		}
		int j = orderedStage(s.order, len, t);
		return physical(s, rev ? len - 1 - j : j);
	}

	// Position j in the window (0 = the start stage) to a stage number.
	static int physical(const Settings& s, int j) {
		return floorMod(s.start + j, NUM_STAGES);
	}

	// Is stage i inside the playing window (start .. start + length - 1)?
	static bool inWindow(const Settings& s, int i) {
		int len = std::min(std::max(s.length, 1), NUM_STAGES);
		return floorMod(i - s.start, NUM_STAGES) < len;
	}

	// Next stage that is not skipped. If every stage in the length is
	// skipped, *allSkipped is set and the sequence keeps moving in silence.
	int nextPlayable(const Stage* stages, const Settings& s, bool* endOfCycle, bool* allSkipped) {
		int len = std::min(std::max(s.length, 1), NUM_STAGES);
		*endOfCycle = false;
		*allSkipped = true;
		for (int i = 0; i < len; i++)
			if (!stages[physical(s, i)].skip)
				*allSkipped = false;
		if (*allSkipped)
			return nextStage(s, endOfCycle);
		int tries = 4 * cycleLength(s.order, len) + 64;
		for (int k = 0; k < tries; k++) {
			bool e = false;
			int c = nextStage(s, &e);
			*endOfCycle = *endOfCycle || e;
			if (!stages[c].skip)
				return c;
		}
		for (int i = 0; i < len; i++)
			if (!stages[physical(s, i)].skip)
				return physical(s, i);
		return physical(s, 0);
	}

	static int effectivePulses(const Stage& st, const Settings& s) {
		return std::min(std::max(st.pulses + s.pulseOffset, 1), 8);
	}

	// Gate, slide and tie for one pulse of a known stage. Shared by the normal
	// sequence and by Loopy.
	void fillEvent(PulseEvent& ev, const Stage* stages, const Settings& s, bool silent) {
		const Stage& st = stages[stage];
		ev.stage = stage;
		ev.pulseIndex = pulseInStage;
		ev.stagePulses = effectivePulses(st, s);
		bool acid = (s.slideType == SLIDE_ACID);
		int gate = st.gate;
		if (acid) {
			// Acid: a SLIDE stage glides *out* into the next played stage, and
			// holds its gate across all its pulses, tied into the next note.
			if (ev.newStage) {
				ev.slide = acidArmed;
				acidArmed = st.slide && !silent;
			}
			if (st.slide) {
				gate = GATE_HOLD;
				ev.tie = true;
			}
		}
		else {
			ev.slide = ev.newStage && st.slide;
			acidArmed = false;
		}
		switch (gate) {
			case GATE_SINGLE: ev.gate = (pulseInStage == 0); break;
			case GATE_MULTI: ev.gate = true; break;
			case GATE_HOLD: ev.gate = (pulseInStage == 0); ev.holdGate = true; break;
			default: break;
		}
		if (silent) {
			ev.gate = false;
			ev.holdGate = false;
			ev.slide = false;
			ev.tie = false;
		}
		pulseInStage++;
	}

	// Called once per (divided) clock pulse.
	PulseEvent pulse(const Stage* stages, const Settings& s) {
		PulseEvent ev;
		bool advance = (stage < 0);
		if (!advance) {
			int pulses = effectivePulses(stages[stage], s);
			if (pulseInStage >= pulses)
				advance = true;
		}
		bool silent = false;
		if (advance) {
			stage = nextPlayable(stages, s, &ev.endOfCycle, &silent);
			pulseInStage = 0;
			ev.newStage = true;
			allSkipped = silent;
		}
		silent = allSkipped;
		fillEvent(ev, stages, s, silent);
		return ev;
	}

	// Semitones above the root (before octave and root).
	static int stageSemis(const Stage& st, const Settings& s) {
		const Scale& sc = SCALES[std::min(std::max(s.scale, 0), NUM_SCALES - 1)];
		int steps = std::max(1, s.range) * sc.count;
		int degree = (int)std::lround(std::min(std::max(st.pitch, 0.f), 1.f) * steps);
		degree += st.degreeOffset;
		int semis = degreeToSemis(sc, degree);
		if (s.preSemis != 0.f)
			semis = quantizeSemis(sc, semis + s.preSemis);
		return semis + s.postSemis;
	}

	// Pitch output in volts (1 V/oct, 0 V = C4).
	static float stageVolts(const Stage& st, const Settings& s) {
		int semis = stageSemis(st, s) + floorMod(s.root, 12);
		return semis / 12.f + s.octave;
	}

	// Will the next pulse begin a new cycle? (Snapshots switch here.)
	bool nextPulseStartsCycle(const Stage* stages, const Settings& s) const {
		if (stage < 0)
			return true;
		if (pulseInStage < effectivePulses(stages[stage], s))
			return false;
		int len = std::min(std::max(s.length, 1), NUM_STAGES);
		return stepCount % cycleLength(s.order, len) == 0;
	}
};

inline void noteName(float volts, char* out, int size) {
	int semis = (int)std::lround(volts * 12.f);
	int pc = floorMod(semis, 12);
	int oct = floorDiv(semis, 12) + 4;
	snprintf(out, size, "%s%d", NOTE_NAMES[pc], oct);
}

}  // namespace mpx
