// Metroplex's sample-by-sample core: clock, two tracks, ratchets, swing,
// probability, accumulators, Loopy, CV lanes, MOD lanes and OUT A/B.
// No VCV Rack code here, so test/ can run it and compare track 1 with 2.3.0.
//
// Track 1 with every 2.4.0 setting at its default does exactly what 2.3.0's
// Metroplex.cpp did, in the same order, with the same arithmetic. Every new
// feature sits behind a check that is false at its default.
#pragma once
#include "Program.hpp"
#include <cstring>

namespace mpx {

// Same as Rack's dsp::PulseGenerator.
struct Pulse {
	float remaining = 0.f;
	void trigger(float d = 1e-3f) {
		if (d > remaining)
			remaining = d;
	}
	bool process(float dt) {
		if (remaining > 0.f) {
			remaining -= dt;
			return true;
		}
		return false;
	}
};

struct Rng {
	uint32_t s = 0x9E3779B9u;
	uint32_t next() {
		s ^= s << 13;
		s ^= s >> 17;
		s ^= s << 5;
		return s;
	}
	float uniform() {
		return (next() >> 8) * (1.f / 16777216.f);
	}
};

// Per-stage lane values for one track.
struct LaneValues {
	float v[NUM_LANES][NUM_STAGES];
	LaneValues() {
		for (int l = 0; l < NUM_LANES; l++)
			for (int i = 0; i < NUM_STAGES; i++)
				v[l][i] = LANES[l].def;
	}
};

// The module (or a test) can step in just before track 1 plays a pulse, to
// switch snapshots. Return true if the stages changed.
struct CoreHost {
	virtual ~CoreHost() {}
	virtual bool beforeTrack1Pulse(bool startsCycle) = 0;
};

struct Track {
	int index = 0;
	SeqEngine seq;
	Stage st[NUM_STAGES];  // what this track plays (stages after Mutate, skip/slider invert, slide all)

	// clock
	int divCount = 0;
	int pulseCount = 0;        // pulses since reset (swing pairs)
	int lenCount = 0;          // pulses since the last Pulses-length reset
	float swingWait = -1.f;    // seconds until a swung pulse plays (<0 = none)
	float swingPeriod = 0.f;
	float lastPeriod = 0.125f;

	// output state (2.3.0 names)
	int curStage = -1;
	bool havePrev = false;
	float pitchOut = 0.f;
	bool sliding = false;
	float slideRate = 0.f;
	float gateLeft = 0.f, gapLeft = 0.f;
	bool legato = false;
	Pulse eocPulse;
	float clockOutLeft = 0.f;
	bool gateOut = false;

	// ratchets
	int ratchLeft = 0;
	float ratchTimer = 0.f, ratchInterval = 0.f, ratchLen = 0.f, ratchLastLen = 0.f;
	bool ratchTie = false;
	bool ratchAccum = false;

	// probability
	Rng probRng;
	bool stageOk = true;

	// rest pitch hold
	int pitchStage = -1;

	// accumulators
	int acc[NUM_STAGES] = {};
	int accDir[NUM_STAGES] = {};
	int accTrack = 0, accTrackDir = 0;
	int accNow = 0;            // latched for the note that is playing
	bool accPrimed[NUM_STAGES] = {};  // a stage's step lands the next time it plays (the manual's C D E F | D E F G)
	Rng accRng;

	// Loopy
	bool looping = false;
	SeqEngine shadow;          // where the sequence would be without Loopy
	SeqEngine loopEng;         // plays the loop (gate logic)
	int loopList[NUM_STAGES] = {};
	int loopSize = 0, loopIdx = 0, loopPulse = 0, loopCount = 0;

	// CV lane
	float cvOut = 0.f, cvFrom = 0.f, cvTo = 0.f, cvTime = 0.f, cvElapsed = 0.f;

	// events for OUT A/B (seconds left high)
	float firstLeft = 0.f, lastLeft = 0.f, newStageLeft = 0.f;

	// edge detection for CTRL gates
	bool lastSkipInv = false, lastReset = false, lastAccReset = false;

	Track() {
		accRng.s = 0x2545F491u;
	}

	void resetAccum() {
		for (int i = 0; i < NUM_STAGES; i++) {
			acc[i] = 0;
			accDir[i] = 0;
		}
		accTrack = 0;
		accTrackDir = 0;
		accNow = 0;
		for (int i = 0; i < NUM_STAGES; i++)
			accPrimed[i] = false;
	}

	// An accumulate event on a stage: the step it owes from last time lands
	// now, then the note takes the value.
	void accEvent(int stage, int amount, const int* v, bool invert) {
		if (accPrimed[stage])
			accStep(stage, amount, v, invert);
		accPrimed[stage] = true;
		accNow = accFor(stage, v);
	}

	// RESET input / button / CTRL: 2.3.0's doReset() for this track, plus the new state.
	void reset(int accResetMode) {
		seq.reset();
		divCount = 0;
		curStage = -1;
		havePrev = false;
		sliding = false;
		legato = false;
		pulseCount = 0;
		lenCount = 0;
		swingWait = -1.f;
		ratchLeft = 0;
		looping = false;
		pitchStage = -1;
		if (accResetMode != ACC_RESET_CTRL)
			resetAccum();
	}

	void startGate(float seconds) {
		bool tied = legato;
		legato = false;
		if (gateLeft > 0.f && gapLeft <= 0.f && !tied) {
			// already high: drop it for 1 ms so the next module sees a new gate
			gapLeft = 0.001f;
		}
		gateLeft = std::max(seconds, 0.002f);
	}

	// ---- accumulator

	void accStep(int stage, int amount, const int* v, bool invert) {
		const TrackFields& tf = TRACK_FIELDS[index];
		if (amount == 0)
			return;
		if (invert)
			amount = -amount;
		bool trackMode = v[tf.accMode] != 0;
		int& a = trackMode ? accTrack : acc[stage];
		int& dir = trackMode ? accTrackDir : accDir[stage];
		if (dir == 0)
			dir = 1;
		int pos = v[tf.accPos], neg = v[tf.accNeg];
		bool uni = v[tf.accPolar] != 0;
		int lo = uni ? (amount > 0 ? 0 : -neg) : -neg;
		int hi = uni ? (amount > 0 ? pos : 0) : pos;
		int mag = std::abs(amount);
		int sgn = amount > 0 ? 1 : -1;
		switch (v[tf.accOrder]) {
			case ACC_WRAP:
				a += amount;
				if (a > hi) a = lo;
				if (a < lo) a = hi;
				break;
			case ACC_PENDULUM:
				a += amount * dir;
				if (a > hi) { a = std::max(lo, 2 * hi - a); dir = -dir; }
				if (a < lo) { a = std::min(hi, 2 * lo - a); dir = -dir; }
				break;
			case ACC_RANDOM: {
				float r = accRng.uniform();
				int step = 1 + (int)(accRng.next() % (uint32_t)mag);
				if (r < 0.5f) a += sgn * step;
				else if (r < 0.8f) a -= sgn * step;
				if (a > hi) a = lo + (a - hi - 1) % (hi - lo + 1);
				if (a < lo) a = hi - (lo - a - 1) % (hi - lo + 1);
				break;
			}
			default:  // hold
				a = std::min(std::max(a + amount, lo), hi);
				break;
		}
		a = std::min(std::max(a, lo), hi);
	}

	int accFor(int stage, const int* v) const {
		return v[TRACK_FIELDS[index].accMode] ? accTrack : acc[stage];
	}

	// ---- pitch

	float stageTarget(int stage, const Settings& s) const {
		Stage x = st[stage];
		x.degreeOffset += accNow;
		return SeqEngine::stageVolts(x, s);
	}

	int pitchSource(const int* v) const {
		if (v[TRACK_FIELDS[index].restPitch] && pitchStage >= 0 && curStage >= 0 && st[curStage].gate == GATE_REST)
			return pitchStage;
		return curStage;
	}

	// ---- Loopy

	void startLoop(const int* v, const TrackMods& mods, const Settings& s) {
		shadow = seq;
		int from = v[F_LOOP_FROM] - 1;
		if (from < 0)
			from = seq.stage >= 0 ? seq.stage : s.start;
		from = floorMod(from + mods.loopOffset, NUM_STAGES);
		int to = v[F_LOOP_TO] - 1;
		if (to < 0)
			to = from;
		int n = floorMod(to - from, NUM_STAGES) + 1;
		loopSize = n;
		for (int k = 0; k < n; k++)
			loopList[k] = floorMod(from + k, NUM_STAGES);
		if (s.direction) {
			for (int k = 0; k < n / 2; k++)
				std::swap(loopList[k], loopList[n - 1 - k]);
		}
		loopIdx = 0;
		loopPulse = 0;
		loopCount = 0;
		loopEng = seq;
		loopEng.stage = -1;
		looping = true;
	}

	PulseEvent loopPulseEvent(const int* v, const Settings& s) {
		PulseEvent ev;
		bool newStage = (loopEng.stage < 0);
		int lp = v[F_LOOP_PULSES];
		if (!newStage && lp > 0 && loopCount >= lp) {
			loopIdx = 0;
			loopCount = 0;
			newStage = true;
		}
		else if (!newStage && loopPulse >= SeqEngine::effectivePulses(st[loopList[loopIdx]], s)) {
			loopIdx = (loopIdx + 1) % loopSize;
			newStage = true;
		}
		if (newStage)
			loopPulse = 0;
		loopEng.stage = loopList[loopIdx];
		loopEng.pulseInStage = loopPulse;
		ev.newStage = newStage;
		loopEng.fillEvent(ev, st, s, false);
		loopPulse++;
		loopCount++;
		return ev;
	}
};

struct ModLane {
	int pos = -1, dir = 1, divCount = 0;
	float out = 0.f, from = 0.f, to = 0.f, time = 0.f, elapsed = 0.f;
	Rng rng;
	void reset() {
		pos = -1;
		dir = 1;
		divCount = 0;
	}
};

struct Core {
	// inputs the module fills in before process()
	int prog[NUM_FIELDS];
	Stage stages[NUM_STAGES];                 // after Mutate
	LaneValues lanes[NUM_TRACKS];
	float modValues[NUM_MODS][MOD_STEPS] = {};
	Effective eff;

	Track tracks[NUM_TRACKS];
	ModLane mods[NUM_MODS];

	// clock
	float phase = 0.f;
	float samplesSinceEdge = 0.f;
	float edgePeriod = 0.125f;
	bool externalClock = false;
	float measuredBpm = 0.f;
	float clockLight = 0.f;

	// outputs
	float outPitch[NUM_TRACKS] = {}, outGate[NUM_TRACKS] = {};
	float outClock = 0.f, outEoc = 0.f, outA = 0.f, outB = 0.f;
	float resetLeft = 0.f, clock2Left = 0.f;
	Pulse eoc2;

	Core() {
		for (int f = 0; f < NUM_FIELDS; f++)
			prog[f] = FIELDS[f].def;
		tracks[1].index = 1;
		tracks[1].probRng.s = 0x6C8E9CF5u;
		tracks[1].accRng.s = 0x1B873593u;
		for (int m = 0; m < NUM_MODS; m++)
			mods[m].rng.s = 0xA511E9B3u + 977u * m;
		int dest[2] = {DEST_NONE, DEST_NONE};
		float amt[2] = {0.5f, 0.5f};
		computeEffective(prog, dest, amt, 0.f, &eff);
	}

	const int* v() const {
		return eff.value;
	}

	// Fill a track's own view of the stages (call after the stages or eff change).
	void buildTrackStages(int t) {
		Track& tr = tracks[t];
		const TrackMods& m = eff.mods[t];
		bool sliderInv = m.sliderInvert != (eff.value[TRACK_FIELDS[t].sliderDir] != 0);
		for (int i = 0; i < NUM_STAGES; i++) {
			Stage s = stages[i];
			if (m.skipInvert)
				s.skip = !s.skip;
			if (sliderInv)
				s.pitch = 1.f - s.pitch;
			if (m.slideAll)
				s.slide = true;
			tr.st[i] = s;
		}
	}

	void buildAll() {
		for (int t = 0; t < NUM_TRACKS; t++)
			buildTrackStages(t);
	}

	// The whole module's reset (RESET input).
	void reset() {
		for (int t = 0; t < NUM_TRACKS; t++)
			tracks[t].reset(eff.value[TRACK_FIELDS[t].accReset]);
		phase = 0.f;
		for (int m = 0; m < NUM_MODS; m++)
			mods[m].reset();
		resetLeft = 0.005f;
	}

	bool track1StartsCycle() const {
		const Track& tr = tracks[0];
		int pl = eff.value[F_PULSES_LEN];
		if (pl > 0 && tr.lenCount >= pl)
			return true;
		if (tr.looping)
			return tr.shadow.nextPulseStartsCycle(tr.st, eff.eng);
		return tr.seq.nextPulseStartsCycle(tr.st, eff.eng);
	}

	// ---- one pulse of one track (2.3.0's playPulse, extended)

	void playPulse(int t, float pulsePeriod) {
		Track& tr = tracks[t];
		const int* v = eff.value;
		const TrackFields& tf = TRACK_FIELDS[t];
		const Settings& s = eff.track(t);
		const TrackMods& tm = eff.mods[t];
		LaneValues& lv = lanes[t];
		tr.lastPeriod = pulsePeriod;

		// Pulses length: start the track again after N pulses
		int pl = v[tf.pulsesLen];
		if (pl > 0 && tr.lenCount >= pl) {
			tr.seq.reset();
			if (tr.looping)
				tr.shadow.reset();
			tr.lenCount = 0;
			if (v[tf.accReset] == ACC_RESET_AUTO)
				tr.resetAccum();
		}
		tr.lenCount++;
		tr.pulseCount++;

		// Loopy on/off (lands on this pulse)
		int lt = v[F_LOOP_TARGET];
		bool loopWanted = loopRequest[t] && (lt == 2 || lt == t);
		loopWanted = loopWanted || tm.loopy;
		if (loopWanted && !tr.looping)
			tr.startLoop(v, tm, s);
		else if (!loopWanted && tr.looping) {
			tr.seq = tr.shadow;
			tr.looping = false;
		}

		PulseEvent ev;
		if (tr.looping) {
			PulseEvent sh = tr.shadow.pulse(tr.st, s);
			ev = tr.loopPulseEvent(v, s);
			ev.endOfCycle = sh.endOfCycle;
		}
		else {
			ev = tr.seq.pulse(tr.st, s);
		}
		tr.curStage = ev.stage;
		const Stage& stg = tr.st[ev.stage];
		int gateType = stg.gate;
		if (s.slideType == SLIDE_ACID && stg.slide)
			gateType = GATE_HOLD;

		// probability (only rolled below 100%, so the default never draws a number)
		int prob = std::min(std::max((int)std::lround(lv.v[L_PROB][ev.stage]) + tm.probOffset, 0), 100);
		bool pulseTarget = v[tf.probTarget] != 0;
		if (ev.newStage)
			tr.stageOk = (prob >= 100 || pulseTarget) ? true : (int)(tr.probRng.next() % 100u) < prob;
		bool ok = tr.stageOk;
		if (ok && pulseTarget && ev.gate && prob < 100)
			ok = (int)(tr.probRng.next() % 100u) < prob;
		if (!ok) {
			ev.gate = false;
			ev.holdGate = false;
			ev.tie = false;
		}

		// Pulse count div: Multi stages gate every Nth pulse
		int pdiv = v[tf.pulseDiv];
		if (pdiv > 1 && gateType == GATE_MULTI && ev.gate && (ev.pulseIndex % pdiv) != 0)
			ev.gate = false;

		// Hold ties
		if (v[tf.holdTie] && gateType == GATE_HOLD && ev.gate)
			ev.tie = true;

		// accumulator: latch the value for this note, then step for next time
		int accAmt = (int)std::lround(lv.v[L_ACCUM][ev.stage]);
		bool accOn = accAmt != 0 || tr.accTrack != 0 || tr.acc[ev.stage] != 0;
		if (accOn) {
			tr.accNow = tr.accFor(ev.stage, v);
			int trig = v[tf.accTrig];
			bool step = false;
			if (gateType != GATE_REST && ok) {
				if (trig == ACC_TRIG_STAGE || gateType == GATE_HOLD)
					step = ev.newStage;
				else if (trig == ACC_TRIG_PULSE)
					step = ev.gate;
			}
			if (step)
				tr.accEvent(ev.stage, accAmt, v, tm.accInvert);
		}
		else {
			tr.accNow = 0;
		}

		// rest pitch hold: remember the last stage that sounded
		if (ev.newStage && ev.gate)
			tr.pitchStage = ev.stage;

		// the 2.3.0 pitch and gate logic
		float target = tr.stageTarget(tr.pitchSource(v), s);
		float slideAmt = v[F_SLIDE_AMT] / 100.f;
		if (ev.slide && tr.havePrev && slideAmt > 0.f && target != tr.pitchOut) {
			float dist = std::fabs(target - tr.pitchOut);
			if (v[F_SLIDE_TYPE] == SLIDE_TEMPO) {
				// the same time for every interval: a share of one pulse
				float tt = std::max(slideAmt * pulsePeriod, 1e-4f);
				tr.slideRate = dist / tt;
			}
			else {
				// constant speed: 100% = 2 seconds per octave, so big jumps take longer
				tr.slideRate = 1.f / std::max(slideAmt * 2.f, 1e-4f);
			}
			tr.sliding = true;
		}
		else if (ev.newStage) {
			tr.sliding = false;
		}
		float gl = v[tf.gatelen] / 100.f;
		int glane = (int)std::lround(lv.v[L_GLEN][ev.stage]);
		bool laneTie = false;
		if (glane > 0) {
			gl = std::min(glane, 99) / 100.f;
			if (glane >= 100) {
				gl = 1.f;
				laneTie = true;
			}
		}
		int gscale = v[tf.gateScale];
		if (gscale != 100)
			gl = std::min(std::max(gl * gscale / 100.f, 0.01f), 1.f);
		if (tm.mute) {
			ev.gate = false;
			ev.tie = false;
		}
		tr.ratchLeft = 0;
		if (ev.gate) {
			float len;
			if (ev.holdGate)
				len = (ev.stagePulses - 1 + gl) * pulsePeriod;
			else if (pdiv > 1 && gateType == GATE_MULTI)
				len = gl * std::min(pdiv, ev.stagePulses - ev.pulseIndex) * pulsePeriod;
			else if (v[tf.gateStretch] && gateType == GATE_SINGLE)
				len = gl * ev.stagePulses * pulsePeriod;
			else
				len = gl * pulsePeriod;
			bool tie = ev.tie || laneTie;
			if (ev.tie)
				len = (ev.stagePulses + 0.5f) * pulsePeriod;  // runs past the next pulse
			else if (laneTie)
				len = (ev.holdGate ? ev.stagePulses : 1) * pulsePeriod + 0.5f * pulsePeriod;
			int ratch = std::min(std::max((int)std::lround(lv.v[L_RATCH][ev.stage]) + tm.ratchOffset, 1), 8);
			if (ratch > 1 && !(gateType == GATE_HOLD && !ev.newStage)) {
				// Pulse ratchets: N gates inside this pulse; the last one carries
				// on as a hold or tie would.
				float iv = pulsePeriod / ratch;
				float rl = std::max(gl * iv, 0.001f);
				tr.ratchInterval = iv;
				tr.ratchTimer = iv;
				tr.ratchLen = rl;
				tr.ratchLastLen = (ev.holdGate || tie) ? std::max(len - (ratch - 1) * iv, rl) : rl;
				tr.ratchTie = tie;
				tr.ratchLeft = ratch - 1;
				tr.ratchAccum = accOn && v[tf.accTrig] == ACC_TRIG_RATCHET && gateType != GATE_HOLD && ok;
				if (tr.ratchAccum)
					tr.accEvent(ev.stage, accAmt, v, tm.accInvert);
				tr.startGate(rl);
			}
			else {
				if (accOn && v[tf.accTrig] == ACC_TRIG_RATCHET && gateType != GATE_HOLD && ok)
					tr.accEvent(ev.stage, accAmt, v, tm.accInvert);
				tr.startGate(len);
				tr.legato = tie;
			}
		}
		if (t == 0) {
			if (ev.endOfCycle && tr.havePrev)
				tr.eocPulse.trigger(1e-3f);
			tr.clockOutLeft = std::max(0.5f * pulsePeriod, 0.001f);
			clockLight = 1.f;
		}
		else {
			if (ev.endOfCycle && tr.havePrev)
				eoc2.trigger(1e-3f);
			clock2Left = std::max(0.5f * pulsePeriod, 0.001f);
		}
		tr.havePrev = true;

		// CV lane
		if (ev.newStage) {
			float cv = lv.v[L_CV][ev.stage];
			int type = v[tf.cvType];
			tr.cvFrom = tr.cvOut;
			tr.cvTo = (type == CV_GATE) ? (cv > 0.f ? 5.f : 0.f) : cv;
			tr.cvElapsed = 0.f;
			tr.cvTime = (type == CV_SRAMP) ? ev.stagePulses * pulsePeriod : (type == CV_PRAMP) ? pulsePeriod : 0.f;
			if (tr.cvTime <= 0.f)
				tr.cvOut = tr.cvTo;
			tr.newStageLeft = std::max(0.5f * pulsePeriod, 0.001f);
		}
		if (ev.pulseIndex == 0)
			tr.firstLeft = std::max(0.5f * pulsePeriod, 0.001f);
		if (ev.pulseIndex == ev.stagePulses - 1)
			tr.lastLeft = std::max(0.5f * pulsePeriod, 0.001f);
	}

	bool loopRequest[NUM_TRACKS] = {false, false};

	// A divided pulse for track t is due: swing may hold it back.
	void pulseDue(int t, float period, CoreHost* host) {
		Track& tr = tracks[t];
		int swing = eff.value[TRACK_FIELDS[t].swing];
		if (swing > 50 && (tr.pulseCount % 2) == 1) {
			tr.swingWait = (swing / 50.f - 1.f) * period;
			tr.swingPeriod = period;
			return;
		}
		firePulse(t, period, host);
	}

	void firePulse(int t, float period, CoreHost* host) {
		if (t == 0 && host) {
			if (host->beforeTrack1Pulse(track1StartsCycle()))
				buildTrackStages(0), buildTrackStages(1);
		}
		playPulse(t, period);
	}

	void advanceMods(float period) {
		for (int m = 0; m < NUM_MODS; m++) {
			ModLane& ml = mods[m];
			int div = std::max(1, eff.value[modField(m, MF_DIV)]);
			if (ml.divCount % div == 0) {
				int len = std::min(std::max(eff.value[modField(m, MF_LENGTH)], 1), MOD_STEPS);
				int order = eff.value[modField(m, MF_ORDER)];
				if (ml.pos < 0) {
					ml.pos = (order == 1) ? len - 1 : 0;
				}
				else if (order == 0) {
					ml.pos = (ml.pos + 1) % len;
				}
				else if (order == 1) {
					ml.pos = floorMod(ml.pos - 1, len);
				}
				else if (order == 2) {
					if (len <= 1) ml.pos = 0;
					else {
						if (ml.pos + ml.dir >= len || ml.pos + ml.dir < 0)
							ml.dir = -ml.dir;
						ml.pos += ml.dir;
					}
				}
				else {
					ml.pos = (int)(ml.rng.next() % (uint32_t)len);
				}
				ml.pos = std::min(std::max(ml.pos, 0), len - 1);
				ml.from = ml.out;
				ml.to = modValues[m][ml.pos];
				ml.elapsed = 0.f;
				ml.time = eff.value[modField(m, MF_SHAPE)] ? period * div : 0.f;
				if (ml.time <= 0.f)
					ml.out = ml.to;
			}
			ml.divCount = (ml.divCount + 1) % div;
		}
	}

	// Modulators for computeEffectiveFull: the 4 MOD lanes (CTRLs are added by the module).
	int modSources(ModSource* out) const {
		int n = 0;
		for (int m = 0; m < NUM_MODS; m++) {
			int d = prog[modField(m, MF_DEST)];
			if (d <= DEST_NONE)
				continue;
			ModSource& s = out[n++];
			s.dest = d;
			s.target = prog[modField(m, MF_TRACK)];
			s.isLane = true;
			s.volts = mods[m].out;
		}
		return n;
	}

	// One sample. clockConnected/clockEdge: the CLOCK input and a rising edge on it.
	void process(float dt, bool clockConnected, bool clockEdge, bool running, CoreHost* host) {
		const int* v = eff.value;

		// CTRL/MOD gates: skip invert flips and resets
		for (int t = 0; t < NUM_TRACKS; t++) {
			Track& tr = tracks[t];
			const TrackMods& tm = eff.mods[t];
			if (tm.skipInvert != tr.lastSkipInv) {
				tr.lastSkipInv = tm.skipInvert;
				tr.reset(ACC_RESET_CTRL);
			}
			if (tm.reset && !tr.lastReset)
				tr.reset(v[TRACK_FIELDS[t].accReset]);
			tr.lastReset = tm.reset;
			if (tm.accReset && !tr.lastAccReset)
				tr.resetAccum();
			tr.lastAccReset = tm.accReset;
		}

		// clock (2.3.0)
		bool edge = false;
		externalClock = clockConnected;
		if (externalClock) {
			samplesSinceEdge += 1.f;
			if (clockEdge) {
				float period = samplesSinceEdge * dt;
				if (period > 0.002f && period < 4.f) {
					edgePeriod = period;
					measuredBpm = 60.f / (period * 4.f);
				}
				samplesSinceEdge = 0.f;
				edge = true;
			}
		}
		else {
			edgePeriod = 60.f / (v[F_TEMPO] * 4.f);
			if (running) {
				phase += dt / edgePeriod;
				if (phase >= 1.f) {
					phase -= 1.f;
					edge = true;
				}
			}
		}
		if (edge && running) {
			for (int t = 0; t < NUM_TRACKS; t++) {
				Track& tr = tracks[t];
				// a swung pulse still waiting plays now, before the next one
				if (tr.swingWait >= 0.f) {
					tr.swingWait = -1.f;
					firePulse(t, tr.swingPeriod, host);
				}
				int div = std::max(1, v[TRACK_FIELDS[t].div]);
				if (tr.divCount % div == 0)
					pulseDue(t, edgePeriod * div, host);
				tr.divCount = (tr.divCount + 1) % div;
			}
			advanceMods(edgePeriod);
		}

		for (int t = 0; t < NUM_TRACKS; t++) {
			Track& tr = tracks[t];
			const Settings& s = eff.track(t);
			// swing
			if (tr.swingWait >= 0.f) {
				tr.swingWait -= dt;
				if (tr.swingWait < 0.f && running)
					firePulse(t, tr.swingPeriod, host);
			}
			// ratchets
			if (tr.ratchLeft > 0) {
				tr.ratchTimer -= dt;
				if (tr.ratchTimer <= 0.f) {
					tr.ratchTimer += tr.ratchInterval;
					tr.ratchLeft--;
					if (tr.ratchAccum && tr.curStage >= 0)
						tr.accEvent(tr.curStage, (int)std::lround(lanes[t].v[L_ACCUM][tr.curStage]), v, eff.mods[t].accInvert);
					bool last = tr.ratchLeft == 0;
					tr.startGate(last ? tr.ratchLastLen : tr.ratchLen);
					if (last)
						tr.legato = tr.ratchTie;
				}
			}

			// pitch: follow the stage live, gliding when a slide is on
			if (tr.curStage >= 0) {
				float target = tr.stageTarget(tr.pitchSource(v), s);
				if (tr.sliding) {
					float step = tr.slideRate * dt;
					if (std::fabs(target - tr.pitchOut) <= step) {
						tr.pitchOut = target;
						tr.sliding = false;
					}
					else {
						tr.pitchOut += (target > tr.pitchOut) ? step : -step;
					}
				}
				else {
					tr.pitchOut = target;
				}
			}

			// gates
			bool gate = false;
			if (tr.gapLeft > 0.f) {
				tr.gapLeft -= dt;
			}
			else if (tr.gateLeft > 0.f) {
				gate = true;
				tr.gateLeft -= dt;
			}
			tr.gateOut = gate;

			// CV lane ramp
			if (tr.cvTime > 0.f && tr.cvElapsed < tr.cvTime) {
				tr.cvElapsed += dt;
				float a = std::min(tr.cvElapsed / tr.cvTime, 1.f);
				tr.cvOut = tr.cvFrom + (tr.cvTo - tr.cvFrom) * a;
			}
		}
		Track& t1 = tracks[0];
		bool clockHigh = t1.clockOutLeft > 0.f;
		if (clockHigh)
			t1.clockOutLeft -= dt;

		// MOD lane ramps
		for (int m = 0; m < NUM_MODS; m++) {
			ModLane& ml = mods[m];
			if (ml.time > 0.f && ml.elapsed < ml.time) {
				ml.elapsed += dt;
				float a = std::min(ml.elapsed / ml.time, 1.f);
				ml.out = ml.from + (ml.to - ml.from) * a;
			}
		}

		int a = eff.trackSwap ? 1 : 0;
		outPitch[0] = tracks[a].pitchOut;
		outGate[0] = tracks[a].gateOut ? 10.f : 0.f;
		outPitch[1] = tracks[1 - a].pitchOut;
		outGate[1] = tracks[1 - a].gateOut ? 10.f : 0.f;
		outEoc = t1.eocPulse.process(dt) ? 10.f : 0.f;
		outClock = clockHigh ? 10.f : 0.f;

		outA = outSource(v[F_OUTA], running);
		outB = outSource(v[F_OUTB], running);
		bool e2 = eoc2.process(dt);
		eocTwo = e2;
		for (int t = 0; t < NUM_TRACKS; t++) {
			Track& tr = tracks[t];
			tr.firstLeft -= dt;
			tr.lastLeft -= dt;
			tr.newStageLeft -= dt;
		}
		clock2Left -= dt;
		resetLeft -= dt;
	}

	bool eocTwo = false;
	float ctrl1Amount = 0.5f;  // set by the module, for OUT A/B

	float outSource(int src, bool running) const {
		switch (src) {
			case OUT_CV1: return tracks[0].cvOut;
			case OUT_CV2: return tracks[1].cvOut;
			case OUT_MOD1: case OUT_MOD2: case OUT_MOD3: case OUT_MOD4: return mods[src - OUT_MOD1].out;
			case OUT_FIRST1: return tracks[0].firstLeft > 0.f ? 10.f : 0.f;
			case OUT_LAST1: return tracks[0].lastLeft > 0.f ? 10.f : 0.f;
			case OUT_NEWSTAGE1: return tracks[0].newStageLeft > 0.f ? 10.f : 0.f;
			case OUT_FIRST2: return tracks[1].firstLeft > 0.f ? 10.f : 0.f;
			case OUT_LAST2: return tracks[1].lastLeft > 0.f ? 10.f : 0.f;
			case OUT_NEWSTAGE2: return tracks[1].newStageLeft > 0.f ? 10.f : 0.f;
			case OUT_CLOCK2: return clock2Left > 0.f ? 10.f : 0.f;
			case OUT_EOC2: return eocTwo ? 10.f : 0.f;
			case OUT_RESET: return resetLeft > 0.f ? 10.f : 0.f;
			case OUT_RUN: return running ? 10.f : 0.f;
			case OUT_ROOT: return floorMod(eff.value[F_ROOT], 12) / 12.f;
			case OUT_SLIDER1: return tracks[0].curStage >= 0 ? tracks[0].st[tracks[0].curStage].pitch * 5.f : 0.f;
			case OUT_SLIDER2: return tracks[1].curStage >= 0 ? tracks[1].st[tracks[1].curStage].pitch * 5.f : 0.f;
			case OUT_CTRL1_BI: return (ctrl1Amount - 0.5f) * 10.f;
			case OUT_CTRL1_UNI: return ctrl1Amount * 10.f;
			case OUT_LOOPY: return (tracks[0].looping || tracks[1].looping) ? 10.f : 0.f;
			case OUT_ACCUM1: {
				const Settings& s = eff.eng;
				const Scale& sc = SCALES[std::min(std::max(s.scale, 0), NUM_SCALES - 1)];
				return degreeToSemis(sc, tracks[0].accNow) / 12.f;
			}
			default: return 0.f;
		}
	}
};

}  // namespace mpx
