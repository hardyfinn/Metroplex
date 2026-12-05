// Tests for the 2.4.0 features, run on the Rack-free Core.
//   c++ -std=c++11 -O2 -o test/features_test test/features_test.cpp && test/features_test
#include "../src/Core.hpp"
#include "../src/Mutate.hpp"
#include <cstdio>
#include <vector>
#include <string>

using namespace mpx;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static const float DT = 1.f / 48000.f;

// A core with plain stages: every stage Single, 1 pulse, pitch = degree i of
// a major scale over one octave (so stage i plays scale degree i).
struct Rig {
	Core c;
	struct Note { float t; int stage; float pitch; };
	std::vector<Note> notes[2];
	float t = 0.f;
	bool lastGate[2] = {false, false};

	Rig() {
		c.prog[F_RANGE] = 1;
		c.prog[F_SCALE] = 1;
		c.prog[F_TEMPO] = 120;
		for (int i = 0; i < NUM_STAGES; i++) {
			c.stages[i].pitch = std::min(i, 7) / 7.f;
			c.stages[i].gate = GATE_SINGLE;
			c.stages[i].pulses = 1;
		}
	}
	void set(int f, int v) {
		c.prog[f] = v;
	}
	void apply() {
		ModSource src[NUM_CTRLS + NUM_MODS];
		int n = c.modSources(src);
		computeEffectiveFull(c.prog, src, n, 0.f, &c.eff);
		c.buildAll();
	}
	// run for `seconds`, logging gate onsets
	void run(float seconds, bool extEdges = false) {
		int n = (int)(seconds / DT);
		for (int k = 0; k < n; k++) {
			apply();
			c.process(DT, false, false, true, nullptr);
			t += DT;
			for (int tr = 0; tr < 2; tr++) {
				bool g = c.outGate[tr] > 5.f;
				if (g && !lastGate[tr])
					notes[tr].push_back({t, c.tracks[tr].curStage, c.outPitch[tr]});
				lastGate[tr] = g;
			}
		}
	}
	std::vector<int> stageList(int tr) {
		std::vector<int> v;
		for (auto& n : notes[tr]) v.push_back(n.stage);
		return v;
	}
	// scale degree of each note (major scale, root C)
	std::vector<int> degrees(int tr) {
		std::vector<int> v;
		for (auto& n : notes[tr]) {
			int semis = (int)std::lround(n.pitch * 12.f);
			const Scale& s = SCALES[1];
			int d = 0;
			for (int k = -28; k <= 40; k++)
				if (degreeToSemis(s, k) == semis) { d = k; break; }
			v.push_back(d);
		}
		return v;
	}
};

static std::vector<int> orderOf(int order, int dir, int len, int steps) {
	SeqEngine e;
	Stage st[NUM_STAGES];
	Settings s;
	s.order = order;
	s.direction = dir;
	s.length = len;
	std::vector<int> out;
	for (int i = 0; i < steps; i++)
		out.push_back(e.pulse(st, s).stage + 1);
	return out;
}

static std::vector<int> V(std::initializer_list<int> l) {
	return std::vector<int>(l);
}

static void testOrdersAgainstManual() {
	// the manual's tables (8 stages), forward and reverse
	CHECK(orderOf(ORDER_FORWARD, 1, 8, 8) == V({8, 7, 6, 5, 4, 3, 2, 1}));
	CHECK(orderOf(ORDER_PINGPONG, 1, 8, 16) == V({8, 7, 6, 5, 4, 3, 2, 1, 1, 2, 3, 4, 5, 6, 7, 8}));
	CHECK(orderOf(ORDER_PENDULUM, 1, 8, 14) == V({8, 7, 6, 5, 4, 3, 2, 1, 2, 3, 4, 5, 6, 7}));
	CHECK(orderOf(ORDER_ODDEVEN, 0, 8, 8) == V({1, 3, 5, 7, 2, 4, 6, 8}));
	CHECK(orderOf(ORDER_ODDEVEN, 1, 8, 8) == V({8, 6, 4, 2, 7, 5, 3, 1}));
	CHECK(orderOf(ORDER_JUMP2, 0, 8, 8) == V({1, 3, 5, 7, 1, 3, 5, 7}));
	CHECK(orderOf(ORDER_JUMP2, 1, 8, 4) == V({8, 6, 4, 2}));
	CHECK(orderOf(ORDER_JUMP3, 0, 8, 8) == V({1, 4, 7, 2, 5, 8, 3, 6}));
	CHECK(orderOf(ORDER_JUMP3, 1, 8, 8) == V({8, 5, 2, 7, 4, 1, 6, 3}));
	CHECK(orderOf(ORDER_JUMP4, 0, 8, 4) == V({1, 5, 1, 5}));
	CHECK(orderOf(ORDER_JUMP5, 0, 8, 8) == V({1, 6, 3, 8, 5, 2, 7, 4}));
	CHECK(orderOf(ORDER_JUMP5, 1, 8, 8) == V({8, 3, 6, 1, 4, 7, 2, 5}));
	CHECK(orderOf(ORDER_HOPSCOTCH, 0, 8, 16) == V({1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 6, 8, 7, 1, 8, 2}));
	CHECK(orderOf(ORDER_HOPSCOTCH, 1, 8, 16) == V({8, 6, 7, 5, 6, 4, 5, 3, 4, 2, 3, 1, 2, 8, 1, 7}));
	CHECK(orderOf(ORDER_ARP3, 0, 8, 24) == V({1, 2, 3, 2, 3, 4, 3, 4, 5, 4, 5, 6, 5, 6, 7, 6, 7, 8, 7, 8, 1, 8, 1, 2}));
	CHECK(orderOf(ORDER_ARP3, 1, 8, 6) == V({8, 7, 6, 7, 6, 5}));
	CHECK(orderOf(ORDER_ARP4S2, 0, 8, 8) == V({1, 2, 3, 4, 2, 3, 4, 5}));
	CHECK(orderOf(ORDER_ARP4S2, 0, 8, 32).back() == 3);  // ... 8123
	CHECK(orderOf(ORDER_ARP4S1, 0, 8, 16) == V({1, 2, 3, 4, 3, 4, 5, 6, 5, 6, 7, 8, 7, 8, 1, 2}));
	CHECK(orderOf(ORDER_ARP4S1, 1, 8, 8) == V({8, 7, 6, 5, 6, 5, 4, 3}));
	CHECK(orderOf(ORDER_CONVERGE, 0, 8, 8) == V({1, 8, 2, 7, 3, 6, 4, 5}));
	CHECK(orderOf(ORDER_CONVERGE, 1, 8, 8) == V({8, 1, 7, 2, 6, 3, 5, 4}));
	// Diverge: Metroplex's own (2.3.0) Diverge is the manual's reverse; Direction
	// = Reverse gives the manual's forward.
	CHECK(orderOf(ORDER_DIVERGE, 0, 8, 8) == V({5, 4, 6, 3, 7, 2, 8, 1}));
	CHECK(orderOf(ORDER_DIVERGE, 1, 8, 8) == V({4, 5, 3, 6, 2, 7, 1, 8}));
	CHECK(orderOf(ORDER_GROWING, 0, 4, 10) == V({1, 1, 2, 1, 2, 3, 1, 2, 3, 4}));
	CHECK(orderOf(ORDER_GROWING, 1, 4, 10) == V({4, 4, 3, 4, 3, 2, 4, 3, 2, 1}));
	CHECK(orderOf(ORDER_SHRINKING, 0, 4, 10) == V({1, 2, 3, 4, 1, 2, 3, 1, 2, 1}));
	CHECK(orderOf(ORDER_PEDAL, 0, 8, 14) == V({1, 2, 1, 3, 1, 4, 1, 5, 1, 6, 1, 7, 1, 8}));
	CHECK(orderOf(ORDER_PEDAL, 1, 8, 4) == V({8, 7, 8, 6}));
	// every order, every length, both directions: stays in the window
	for (int o = 0; o < NUM_ORDERS; o++)
		for (int d = 0; d < 2; d++)
			for (int len = 1; len <= 16; len++)
				for (int x : orderOf(o, d, len, 300))
					CHECK(x >= 1 && x <= len);
	// Shuffle: a permutation that repeats, new after a reset
	std::vector<int> sh = orderOf(ORDER_SHUFFLE, 0, 8, 24);
	std::vector<int> seen(9, 0);
	for (int k = 0; k < 8; k++) seen[sh[k]]++;
	for (int k = 1; k <= 8; k++) CHECK(seen[k] == 1);
	for (int k = 0; k < 16; k++) CHECK(sh[k] == sh[k + 8]);
	SeqEngine e;
	Stage st[NUM_STAGES];
	Settings s;
	s.order = ORDER_SHUFFLE;
	s.length = 8;
	std::vector<int> a, b;
	for (int k = 0; k < 8; k++) a.push_back(e.pulse(st, s).stage);
	e.reset();
	for (int k = 0; k < 8; k++) b.push_back(e.pulse(st, s).stage);
	CHECK(a != b);
}

static void testSwing() {
	Rig r;
	r.set(F_SWING, 66);
	r.run(2.f);
	// 120 BPM = 8 pulses a second, pulse = 0.125 s; every 2nd pulse 32% late
	CHECK(r.notes[0].size() >= 14);
	for (size_t k = 1; k + 1 < r.notes[0].size(); k++) {
		float d = r.notes[0][k].t - r.notes[0][k - 1].t;
		float want = (k % 2 == 1) ? 0.125f * 1.32f : 0.125f * 0.68f;
		CHECK(std::fabs(d - want) < 0.001f);
	}
}

static void testRatchetAndProb() {
	Rig r;
	r.c.lanes[0].v[L_RATCH][0] = 4;
	r.set(F_LENGTH, 2);
	r.run(0.3f);  // stage 1 at 0.125 s, stage 2 at 0.25 s
	// stage 1: 4 gates inside one pulse, then stage 2: 1 gate
	CHECK(r.notes[0].size() == 5);
	if (r.notes[0].size() == 5) {
		CHECK(std::fabs((r.notes[0][1].t - r.notes[0][0].t) - 0.125f / 4) < 0.0005f);
		CHECK(r.notes[0][4].stage == 1);
	}
	Rig p;
	for (int i = 0; i < NUM_STAGES; i++) p.c.lanes[0].v[L_PROB][i] = 0;
	p.run(1.f);
	CHECK(p.notes[0].empty());
	Rig h;
	for (int i = 0; i < NUM_STAGES; i++) h.c.lanes[0].v[L_PROB][i] = 50;
	h.run(8.f);
	CHECK(h.notes[0].size() > 20 && h.notes[0].size() < 44);  // about half of 64
	// the Prob +- CTRL
	Rig q;
	for (int i = 0; i < NUM_STAGES; i++) q.c.lanes[0].v[L_PROB][i] = 0;
	ModSource src;
	src.dest = DEST_PROB;
	src.amount = 1.f;  // +100%
	computeEffectiveFull(q.c.prog, &src, 1, 0.f, &q.c.eff);
	CHECK(q.c.eff.mods[0].probOffset == 100 && q.c.eff.mods[1].probOffset == 0);
}

static void testPulsesLength() {
	Rig r;
	r.set(F_PULSES_LEN, 5);
	r.run(1.6f);  // 12 pulses
	std::vector<int> v = r.stageList(0);
	CHECK(v.size() >= 12);
	if (v.size() >= 12)
		CHECK((std::vector<int>(v.begin(), v.begin() + 12) == V({0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0, 1})));
}

static void testAccum() {
	// the manual's example: C D E F, +1 on stage 1
	Rig r;
	r.set(F_LENGTH, 4);
	r.c.lanes[0].v[L_ACCUM][0] = 1;
	r.run(1.55f);  // 12 notes
	std::vector<int> d = r.degrees(0);
	CHECK(d.size() >= 12);
	if (d.size() >= 12)
		CHECK((std::vector<int>(d.begin(), d.begin() + 12) == V({0, 1, 2, 3, 1, 1, 2, 3, 2, 1, 2, 3})));
	Rig t;
	t.set(F_LENGTH, 4);
	t.set(F_ACC_MODE, 1);
	t.c.lanes[0].v[L_ACCUM][0] = 1;
	t.run(1.55f);
	d = t.degrees(0);
	if (d.size() >= 12)
		CHECK((std::vector<int>(d.begin(), d.begin() + 12) == V({0, 1, 2, 3, 1, 2, 3, 4, 2, 3, 4, 5})));
	// wrap at the limit: +1 a pass with limit +2 (bipolar) -> 0 1 2 -2 -1 0
	Rig w;
	w.set(F_LENGTH, 1);
	w.set(F_ACC_POS, 2);
	w.set(F_ACC_NEG, 2);
	w.c.lanes[0].v[L_ACCUM][0] = 1;
	w.run(0.8f);
	d = w.degrees(0);
	if (d.size() >= 6)
		CHECK((std::vector<int>(d.begin(), d.begin() + 6) == V({0, 1, 2, -2, -1, 0})));
	// pendulum, unipolar: 0 1 2 1 0 1 2
	Rig pe;
	pe.set(F_LENGTH, 1);
	pe.set(F_ACC_POS, 2);
	pe.set(F_ACC_ORDER, ACC_PENDULUM);
	pe.set(F_ACC_POLAR, 1);
	pe.c.lanes[0].v[L_ACCUM][0] = 1;
	pe.run(0.9f);
	d = pe.degrees(0);
	if (d.size() >= 7)
		CHECK((std::vector<int>(d.begin(), d.begin() + 7) == V({0, 1, 2, 1, 0, 1, 2})));
	// reset puts it back
	r.c.reset();
	r.notes[0].clear();
	r.run(0.2f);
	CHECK(!r.degrees(0).empty() && r.degrees(0)[0] == 0);
}

static void testTrack2() {
	Rig r;
	r.set(F2_ORDER, ORDER_REVERSE);
	r.set(F2_LENGTH, 4);
	r.set(F2_DIV, 2);
	r.run(1.05f);
	std::vector<int> a = r.stageList(0), b = r.stageList(1);
	CHECK(a.size() >= 8 && b.size() >= 4);
	if (b.size() >= 4)
		CHECK((std::vector<int>(b.begin(), b.begin() + 4) == V({3, 2, 1, 0})));
	if (a.size() >= 4)
		CHECK((std::vector<int>(a.begin(), a.begin() + 4) == V({0, 1, 2, 3})));
	// track swap
	ModSource src;
	src.dest = DEST_TRACK_SWAP;
	src.amount = 1.f;
	computeEffectiveFull(r.c.prog, &src, 1, 0.f, &r.c.eff);
	CHECK(r.c.eff.trackSwap);
	// a CTRL aimed at track 2 sets track 2's field, not track 1's
	ModSource g;
	g.dest = DEST_GATELEN;
	g.target = 1;
	g.amount = 0.f;
	computeEffectiveFull(r.c.prog, &g, 1, 0.f, &r.c.eff);
	CHECK(r.c.eff.value[F2_GATELEN] == 1 && r.c.eff.value[F_GATELEN] == 50);
	CHECK(r.c.eff.owner[F2_GATELEN] == 1 && r.c.eff.owner[F_GATELEN] == 0);
}

static void testLoopy() {
	// reference without Loopy
	Rig ref;
	ref.run(3.f);
	// Loopy on stages 3-4 from 1 s to 2 s
	Rig r;
	r.set(F_LOOP_FROM, 3);
	r.set(F_LOOP_TO, 4);
	r.run(1.f);
	r.c.loopRequest[0] = true;
	size_t before = r.notes[0].size();
	r.run(1.f);
	std::vector<int> looped;
	for (size_t k = before; k < r.notes[0].size(); k++) looped.push_back(r.notes[0][k].stage);
	for (size_t k = 0; k < looped.size(); k++) CHECK(looped[k] == 2 + (int)(k % 2));
	r.c.loopRequest[0] = false;
	r.run(1.f);
	// back in phase: the last second matches the reference
	CHECK(r.notes[0].size() == ref.notes[0].size());
	size_t n = std::min(r.notes[0].size(), ref.notes[0].size());
	for (size_t k = n > 7 ? n - 7 : 0; k < n; k++)
		CHECK(r.notes[0][k].stage == ref.notes[0][k].stage);
	// Loop target 2 leaves track 1 alone
	Rig t;
	t.set(F_LOOP_TARGET, 1);
	t.set(F_LOOP_FROM, 5);
	t.c.loopRequest[0] = t.c.loopRequest[1] = true;
	t.run(1.f);
	CHECK(!t.c.tracks[0].looping && t.c.tracks[1].looping);
	for (auto& x : t.notes[1]) CHECK(x.stage == 4);
}

static void testGatesExtras() {
	// Pulse count div: a 4-pulse Multi stage with /2 gives 2 gates
	Rig r;
	r.set(F_LENGTH, 1);
	r.c.stages[0].gate = GATE_MULTI;
	r.c.stages[0].pulses = 4;
	r.set(F_PULSE_DIV, 2);
	r.run(0.49f);
	CHECK(r.notes[0].size() == 2);
	// Hold ties: hold stage then single stage, gate never drops between them
	Rig h;
	h.set(F_LENGTH, 2);
	h.c.stages[0].gate = GATE_HOLD;
	h.c.stages[0].pulses = 2;
	h.set(F_HOLD_TIE, 1);
	h.run(0.45f);
	CHECK(h.notes[0].size() == 1);  // one gate across both stages
	Rig h0;
	h0.set(F_LENGTH, 2);
	h0.c.stages[0].gate = GATE_HOLD;
	h0.c.stages[0].pulses = 2;
	h0.run(0.45f);
	CHECK(h0.notes[0].size() == 2);  // default: retriggers (2.3.0)
	// Rest pitch: Hold keeps the last note's pitch through a rest
	Rig p;
	p.set(F_LENGTH, 2);
	p.c.stages[1].gate = GATE_REST;
	p.set(F_REST_PITCH, 1);
	p.run(0.3f);
	CHECK(p.c.tracks[0].curStage == 1 && std::fabs(p.c.outPitch[0] - 0.f) < 1e-6f);
	Rig u;
	u.set(F_LENGTH, 2);
	u.c.stages[1].gate = GATE_REST;
	u.run(0.3f);
	CHECK(u.c.tracks[0].curStage == 1 && u.c.outPitch[0] > 0.1f);
	// Gate stretch: a 4-pulse Single gate at 50% lasts 2 pulses
	Rig s;
	s.set(F_LENGTH, 1);
	s.c.stages[0].pulses = 4;
	s.set(F_GATE_STRETCH, 1);
	int high = 0;
	for (int k = 0; k < (int)(0.5f / DT); k++) {
		s.apply();
		s.c.process(DT, false, false, true, nullptr);
		if (s.c.outGate[0] > 5.f) high++;
	}
	CHECK(std::fabs(high * DT - 0.25f) < 0.002f);
}

static void testLanesAndOuts() {
	// CV lane + OUT A
	Rig r;
	r.set(F_LENGTH, 3);
	r.set(F_OUTA, OUT_CV1);
	r.c.lanes[0].v[L_CV][1] = 2.5f;
	r.run(0.3f);  // stage 2 playing
	CHECK(r.c.tracks[0].curStage == 1 && std::fabs(r.c.outA - 2.5f) < 1e-5f);
	// MOD lane 1 on Pitch post, track 1: +5 V = +12 semitones
	Rig m;
	m.set(modField(0, MF_DEST), DEST_PITCH_POST);
	m.set(modField(0, MF_DIV), 1);
	for (int j = 0; j < MOD_STEPS; j++) m.c.modValues[0][j] = 5.f;
	m.set(F_LENGTH, 1);
	m.run(0.3f);
	CHECK(std::fabs(m.c.outPitch[0] - 1.f) < 1e-5f);
	// OUT B shows MOD 1
	m.set(F_OUTB, OUT_MOD1);
	m.run(0.01f);
	CHECK(std::fabs(m.c.outB - 5.f) < 1e-5f);
	// a MOD lane on a direct field adds to the menu value
	Rig d;
	d.set(modField(0, MF_DEST), DEST_LENGTH);
	d.set(F_LENGTH, 8);
	for (int j = 0; j < MOD_STEPS; j++) d.c.modValues[0][j] = 1.f;  // +10% of 1..16
	d.run(0.2f);
	CHECK(d.c.eff.value[F_LENGTH] == 10);
	// gate lane: 100 = tie
	Rig g;
	g.set(F_LENGTH, 2);
	g.c.lanes[0].v[L_GLEN][0] = 100;
	g.run(0.3f);  // stage 1 at 0.125 s ties into stage 2 at 0.25 s
	CHECK(g.notes[0].size() == 1);
}

static void testFieldTables() {
	for (int f = 0; f < NUM_FIELDS; f++) {
		CHECK(FIELDS[f].name != nullptr);
		CHECK(FIELDS[f].def >= FIELDS[f].min && FIELDS[f].def <= FIELDS[f].max);
		for (int v = FIELDS[f].min; v <= FIELDS[f].max; v++)
			CHECK(!fieldText(f, v).empty());
	}
	for (int p = 0; p < NUM_PAGES; p++)
		for (int r = 0; r < PAGES[p].count; r++)
			CHECK(PAGES[p].fields[r] >= 0 && PAGES[p].fields[r] < NUM_FIELDS);
	// track 2's fields mirror track 1's
	CHECK(trackTwinField(F_GATELEN) == F2_GATELEN && trackTwinField(F_TEMPO) == -1);
	CHECK(baseField(F2_SWING) == F_SWING);
	// 2.3.0 CTRL destinations keep their old travel
	CHECK(destDirectValue(DEST_DIV, 1.f) == 16 && destDirectValue(DEST_ORDER, 1.f) == 7 && destDirectValue(DEST_SCALE, 1.f) == 17);
	CHECK(destDirectValue(DEST_ORDER_ALL, 1.f) == NUM_ORDERS - 1 && destDirectValue(DEST_SCALE_ALL, 1.f) == NUM_SCALES - 1);
	for (int d = 0; d < NUM_DESTS; d++) {
		if (DESTS[d].kind != DEST_KIND_DIRECT) continue;
		for (float a = 0.f; a <= 1.f; a += 0.01f) {
			int v = destDirectValue(d, a);
			CHECK(v >= FIELDS[DESTS[d].field].min && v <= FIELDS[DESTS[d].field].max);
		}
	}
	CHECK(NUM_SCALES == 51 && NUM_ORDERS == 21);
}

int main() {
	testOrdersAgainstManual();
	testSwing();
	testRatchetAndProb();
	testPulsesLength();
	testAccum();
	testTrack2();
	testLoopy();
	testGatesExtras();
	testLanesAndOuts();
	testFieldTables();
	if (failures) {
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("all 2.4.0 feature tests passed\n");
	return 0;
}
