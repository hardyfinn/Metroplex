// Guard test for 2.4.0: with every new setting at its default, track 1 must
// play exactly what 2.3.0 played, sample for sample.
//
// test/legacy/ holds 2.3.0's Engine/Program/Mutate headers (namespace
// mpx_old), and OldModule below is 2.3.0's Metroplex.cpp audio code with the
// Rack calls taken out. NewModule drives the 2.4.0 Core the same way
// Metroplex.cpp does. Thousands of random patches, CTRL settings, clocks,
// resets, run toggles and snapshot changes are played through both, and every
// output sample is compared for exact equality.
//
//   c++ -std=c++11 -O2 -o test/golden_test test/golden_test.cpp && test/golden_test
#include "legacy/Program.hpp"
#include "legacy/Mutate.hpp"
#include "../src/Core.hpp"
#include "../src/Mutate.hpp"
#include <cstdio>
#include <random>

static const int NS = 16;

// Everything a patch sets, in 2.3.0 terms.
struct Patch {
	float pitch[NS];
	int pulses[NS], gate[NS];
	bool slide[NS], mutable_[NS], skip[NS];
	int field[mpx_old::NUM_FIELDS];
	int dest[4];
	float amount[4];
	float mutateKnob = 0.f;
	uint32_t seed = 1;
	float transpose = 0.f;
};

struct SnapStore {
	bool used = false;
	float pitch[NS];
	int pulses[NS], gate[NS];
	bool slide[NS], mutable_[NS], skip[NS];
	int start, length, order;
	uint32_t seed;
};

// ---------------------------------------------------------------- 2.3.0

struct OldModule {
	Patch* p;
	SnapStore snaps[8];
	int pendingSnap = -1;
	mpx_old::SeqEngine seq;
	mpx_old::Stage baseStages[NS], stages[NS];
	mpx_old::Effective eff;
	mpx_old::MutateSettings mut;
	float phase = 0.f, samplesSinceEdge = 0.f, edgePeriod = 0.125f;
	int divCount = 0;
	bool externalClock = false;
	int curStage = -1;
	bool havePrev = false;
	float pitchOut = 0.f;
	bool sliding = false;
	float slideRate = 0.f, gateLeft = 0.f, gapLeft = 0.f;
	bool legato = false;
	float eocRemaining = 0.f, clockOutLeft = 0.f;
	float out[4];

	void readStages() {
		using namespace mpx_old;
		mut.amount = std::min(std::max(p->mutateKnob + eff.mutateOffset, 0.f), 1.f);
		mut.pitchRange = eff.value[F_MUT_PITCH];
		mut.rhythm = eff.value[F_MUT_RHYTHM] != 0;
		mut.slides = eff.value[F_MUT_SLIDES] != 0;
		mut.skips = eff.value[F_MUT_SKIPS] != 0;
		for (int i = 0; i < NS; i++) {
			Stage& s = baseStages[i];
			s.pitch = p->pitch[i];
			s.pulses = p->pulses[i];
			s.gate = p->gate[i];
			s.slide = p->slide[i];
			s.mutable_ = p->mutable_[i];
			s.skip = p->skip[i];
			stages[i] = mutateStage(s, i, p->seed, mut);
		}
	}
	void recall(int j) {
		pendingSnap = -1;
		const SnapStore& s = snaps[j];
		if (!s.used) return;
		for (int i = 0; i < NS; i++) {
			p->pitch[i] = s.pitch[i]; p->pulses[i] = s.pulses[i]; p->gate[i] = s.gate[i];
			p->slide[i] = s.slide[i]; p->mutable_[i] = s.mutable_[i]; p->skip[i] = s.skip[i];
		}
		p->field[mpx_old::F_START] = s.start;
		p->field[mpx_old::F_LENGTH] = s.length;
		p->field[mpx_old::F_ORDER] = s.order;
		p->seed = s.seed;
		readStages();
	}
	void startGate(float seconds) {
		bool tied = legato;
		legato = false;
		if (gateLeft > 0.f && gapLeft <= 0.f && !tied)
			gapLeft = 0.001f;
		gateLeft = std::max(seconds, 0.002f);
	}
	void doReset() {
		seq.reset();
		divCount = 0;
		phase = 0.f;
		curStage = -1;
		havePrev = false;
		sliding = false;
		legato = false;
	}
	void playPulse(float pulsePeriod) {
		using namespace mpx_old;
		const Settings& s = eff.eng;
		PulseEvent ev = seq.pulse(stages, s);
		curStage = ev.stage;
		float target = SeqEngine::stageVolts(stages[curStage], s);
		float slideAmt = eff.value[F_SLIDE_AMT] / 100.f;
		if (ev.slide && havePrev && slideAmt > 0.f && target != pitchOut) {
			float dist = std::fabs(target - pitchOut);
			if (eff.value[F_SLIDE_TYPE] == SLIDE_TEMPO) {
				float t = std::max(slideAmt * pulsePeriod, 1e-4f);
				slideRate = dist / t;
			}
			else {
				slideRate = 1.f / std::max(slideAmt * 2.f, 1e-4f);
			}
			sliding = true;
		}
		else if (ev.newStage) {
			sliding = false;
		}
		float gl = eff.value[F_GATELEN] / 100.f;
		if (ev.gate) {
			float len = ev.holdGate ? (ev.stagePulses - 1 + gl) * pulsePeriod : gl * pulsePeriod;
			if (ev.tie)
				len = (ev.stagePulses + 0.5f) * pulsePeriod;
			startGate(len);
			legato = ev.tie;
		}
		if (ev.endOfCycle && havePrev)
			eocRemaining = std::max(eocRemaining, 1e-3f);
		clockOutLeft = std::max(0.5f * pulsePeriod, 0.001f);
		havePrev = true;
	}
	void process(float dt, bool clockConnected, bool clockEdge, bool resetEdge, bool running, int snapReq) {
		using namespace mpx_old;
		int dest[4];
		for (int k = 0; k < 4; k++) dest[k] = p->dest[k];
		computeEffective(p->field, dest, p->amount, p->transpose, &eff, 4);
		readStages();
		if (resetEdge)
			doReset();
		if (snapReq >= 0) {
			if (eff.value[F_SNAP_MODE] == 0 || !running) recall(snapReq);
			else pendingSnap = snapReq;
		}
		bool edge = false;
		externalClock = clockConnected;
		if (externalClock) {
			samplesSinceEdge += 1.f;
			if (clockEdge) {
				float period = samplesSinceEdge * dt;
				if (period > 0.002f && period < 4.f)
					edgePeriod = period;
				samplesSinceEdge = 0.f;
				edge = true;
			}
		}
		else {
			edgePeriod = 60.f / (eff.value[F_TEMPO] * 4.f);
			if (running) {
				phase += dt / edgePeriod;
				if (phase >= 1.f) {
					phase -= 1.f;
					edge = true;
				}
			}
		}
		if (edge && running) {
			int div = std::max(1, eff.value[F_DIV]);
			if (divCount % div == 0) {
				if (pendingSnap >= 0 && seq.nextPulseStartsCycle(stages, eff.eng))
					recall(pendingSnap);
				playPulse(edgePeriod * div);
			}
			divCount = (divCount + 1) % div;
		}
		if (curStage >= 0) {
			float target = SeqEngine::stageVolts(stages[curStage], eff.eng);
			if (sliding) {
				float step = slideRate * dt;
				if (std::fabs(target - pitchOut) <= step) {
					pitchOut = target;
					sliding = false;
				}
				else {
					pitchOut += (target > pitchOut) ? step : -step;
				}
			}
			else {
				pitchOut = target;
			}
		}
		bool gate = false;
		if (gapLeft > 0.f) gapLeft -= dt;
		else if (gateLeft > 0.f) {
			gate = true;
			gateLeft -= dt;
		}
		bool clockHigh = clockOutLeft > 0.f;
		if (clockHigh) clockOutLeft -= dt;
		bool eoc = false;
		if (eocRemaining > 0.f) {
			eocRemaining -= dt;
			eoc = true;
		}
		out[0] = pitchOut;
		out[1] = gate ? 10.f : 0.f;
		out[2] = eoc ? 10.f : 0.f;
		out[3] = clockHigh ? 10.f : 0.f;
	}
};

// ---------------------------------------------------------------- 2.4.0

struct NewModule : mpx::CoreHost {
	Patch* p;
	SnapStore snaps[8];
	int pendingSnap = -1;
	mpx::Core core;
	mpx::Stage baseStages[NS];
	mpx::MutateSettings mut;
	float out[4];

	void readStages() {
		using namespace mpx;
		const Effective& eff = core.eff;
		mut.amount = std::min(std::max(p->mutateKnob + eff.mutateOffset, 0.f), 1.f);
		mut.pitchRange = eff.value[F_MUT_PITCH];
		mut.rhythm = eff.value[F_MUT_RHYTHM] != 0;
		mut.slides = eff.value[F_MUT_SLIDES] != 0;
		mut.skips = eff.value[F_MUT_SKIPS] != 0;
		for (int i = 0; i < NS; i++) {
			Stage& s = baseStages[i];
			s.pitch = p->pitch[i];
			s.pulses = p->pulses[i];
			s.gate = p->gate[i];
			s.slide = p->slide[i];
			s.mutable_ = p->mutable_[i];
			s.skip = p->skip[i];
			core.stages[i] = mutateStage(s, i, p->seed, mut);
		}
		core.buildAll();
	}
	void recall(int j) {
		pendingSnap = -1;
		const SnapStore& s = snaps[j];
		if (!s.used) return;
		for (int i = 0; i < NS; i++) {
			p->pitch[i] = s.pitch[i]; p->pulses[i] = s.pulses[i]; p->gate[i] = s.gate[i];
			p->slide[i] = s.slide[i]; p->mutable_[i] = s.mutable_[i]; p->skip[i] = s.skip[i];
		}
		p->field[mpx_old::F_START] = s.start;
		p->field[mpx_old::F_LENGTH] = s.length;
		p->field[mpx_old::F_ORDER] = s.order;
		p->seed = s.seed;
		readStages();
	}
	bool beforeTrack1Pulse(bool startsCycle) override {
		if (startsCycle && pendingSnap >= 0) {
			recall(pendingSnap);
			return true;
		}
		return false;
	}
	void process(float dt, bool clockConnected, bool clockEdge, bool resetEdge, bool running, int snapReq) {
		using namespace mpx;
		// the 2.3.0 fields go in the first block; the rest stay at their defaults
		for (int f = 0; f < NUM_FIELDS; f++)
			core.prog[f] = f < NUM_FIELDS_2_3 ? p->field[f] : FIELDS[f].def;
		ModSource src[NUM_CTRLS + NUM_MODS];
		for (int k = 0; k < NUM_CTRLS; k++) {
			src[k].dest = p->dest[k];
			src[k].target = 0;
			src[k].amount = p->amount[k];
		}
		int n = NUM_CTRLS + core.modSources(src + NUM_CTRLS);
		computeEffectiveFull(core.prog, src, n, p->transpose, &core.eff);
		readStages();
		if (resetEdge)
			core.reset();
		if (snapReq >= 0) {
			if (core.eff.value[F_SNAP_MODE] == 0 || !running) recall(snapReq);
			else pendingSnap = snapReq;
		}
		core.process(dt, clockConnected, clockEdge, running, this);
		out[0] = core.outPitch[0];
		out[1] = core.outGate[0];
		out[2] = core.outEoc;
		out[3] = core.outClock;
	}
};

// ---------------------------------------------------------------- scenarios

static std::mt19937 rng(20261205);
static int ri(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); }
static float rf() { return std::uniform_real_distribution<float>(0.f, 1.f)(rng); }

static void randomPatch(Patch& p) {
	using namespace mpx_old;
	for (int i = 0; i < NS; i++) {
		p.pitch[i] = rf();
		p.pulses[i] = ri(1, 8);
		p.gate[i] = ri(0, 3);
		p.slide[i] = ri(0, 3) == 0;
		p.mutable_[i] = ri(0, 4) != 0;
		p.skip[i] = ri(0, 6) == 0;
	}
	for (int f = 0; f < NUM_FIELDS; f++)
		p.field[f] = ri(FIELDS[f].min, FIELDS[f].max);  // 2.3.0's ranges (Clock div up to /16)
	p.field[F_TEMPO] = ri(100, 300);
	if (ri(0, 9) < 7)
		p.field[F_DIV] = 1;  // mostly undivided, so plenty of stages play
	for (int k = 0; k < 4; k++) {
		p.dest[k] = ri(0, 3) == 0 ? ri(0, NUM_DESTS - 1) : DEST_NONE;
		p.amount[k] = rf();
	}
	p.mutateKnob = ri(0, 2) == 0 ? rf() : 0.f;
	p.seed = (uint32_t)ri(1, 1 << 30);
	p.transpose = ri(0, 3) == 0 ? (rf() - 0.5f) * 2.f : 0.f;
}

static int runScenario(int sc) {
	Patch pa, pb;
	randomPatch(pa);
	pb = pa;
	OldModule a;
	NewModule b;
	a.p = &pa;
	b.p = &pb;
	// a couple of saved snapshots
	for (int j = 0; j < 8; j++) {
		if (ri(0, 2) != 0) continue;
		SnapStore s;
		s.used = true;
		for (int i = 0; i < NS; i++) {
			s.pitch[i] = rf(); s.pulses[i] = ri(1, 8); s.gate[i] = ri(0, 3);
			s.slide[i] = ri(0, 3) == 0; s.mutable_[i] = true; s.skip[i] = ri(0, 7) == 0;
		}
		s.start = ri(1, 16); s.length = ri(1, 16); s.order = ri(0, 7); s.seed = (uint32_t)ri(1, 99999);
		a.snaps[j] = s;
		b.snaps[j] = s;
	}
	const float dt = 1.f / 48000.f;
	bool ext = ri(0, 2) == 0;
	float extPeriod = 0.02f + rf() * 0.1f;
	float extT = 0.f;
	bool running = true;
	int samples = 48000 * 12;
	for (int n = 0; n < samples; n++) {
		bool edge = false;
		if (ext) {
			extT += dt;
			float jitter = 1.f + (rf() - 0.5f) * 0.02f;
			if (extT >= extPeriod * jitter) {
				extT = 0.f;
				edge = true;
			}
		}
		bool reset = ri(0, 48000 * 2) == 0;
		if (ri(0, 48000 * 3) == 0)
			running = !running;
		int snap = (ri(0, 48000) == 0) ? ri(0, 7) : -1;
		// knobs and patch edits while playing
		if (ri(0, 4000) == 0) {
			int k = ri(0, 3);
			pa.amount[k] = pb.amount[k] = rf();
		}
		if (ri(0, 12000) == 0) {
			int i = ri(0, NS - 1);
			pa.pitch[i] = pb.pitch[i] = rf();
			pa.gate[i] = pb.gate[i] = ri(0, 3);
			pa.slide[i] = pb.slide[i] = ri(0, 2) == 0;
			pa.skip[i] = pb.skip[i] = ri(0, 5) == 0;
		}
		if (ri(0, 20000) == 0)
			pa.mutateKnob = pb.mutateKnob = rf();
		if (ri(0, 20000) == 0)
			pa.transpose = pb.transpose = (rf() - 0.5f) * 3.f;
		a.process(dt, ext, edge, reset, running, snap);
		b.process(dt, ext, edge, reset, running, snap);
		for (int o = 0; o < 4; o++) {
			if (a.out[o] != b.out[o]) {
				printf("scenario %d: output %d differs at sample %d: 2.3.0 %.7f, 2.4.0 %.7f\n", sc, o, n, a.out[o], b.out[o]);
				return 1;
			}
		}
	}
	return 0;
}

int main(int argc, char** argv) {
	int count = argc > 1 ? atoi(argv[1]) : 300;
	int fails = 0;
	for (int sc = 0; sc < count; sc++)
		fails += runScenario(sc);
	if (fails) {
		printf("%d of %d scenarios differ from 2.3.0\n", fails, count);
		return 1;
	}
	printf("golden: %d random scenarios (12 s each at 48 kHz) match 2.3.0 sample for sample\n", count);
	return 0;
}
