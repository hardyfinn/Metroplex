// Metroplex: a 16-stage, two-track pulse-count sequencer with a menu display,
// four assignable CTRL knobs, Mutate and snapshots. The sequencing itself is
// in Core.hpp (no Rack code), so the tests can run it.
#include "plugin.hpp"
#include "Core.hpp"
#include "Mutate.hpp"
#include "Layout.hpp"

using namespace mpx;

static const int NUM_PAGE_BUTTONS = 6;  // HOME CLOCK SEQ SCALE SLIDE MUTATE
static const char* const PAGE_BUTTON_NAMES[NUM_PAGE_BUTTONS] = {"Home", "Clock", "Sequence", "Scale", "Slide", "Mutate"};
static const int NUM_PAGE2_BUTTONS = 6;  // 2.4.0: TRK 2, LANE, ACCUM, LOOPY, MOD, OUT
static const char* const PAGE2_BUTTON_NAMES[NUM_PAGE2_BUTTONS] = {"Track 2", "Lanes", "Accumulator", "Loopy", "MOD lanes", "OUT A/B"};
static const int NUM_FIELDS_NEW = NUM_FIELDS - NUM_FIELDS_2_3;
static const int NUM_LANE_PARAMS = NUM_TRACKS * NUM_LANES * NUM_STAGES;

struct Metroplex : Module, CoreHost {
	// 2.3.0 ids first, in their 2.3.0 order. 2.4.0 ids are added after them.
	enum ParamId {
		ENUMS(PITCH_PARAM, NUM_STAGES),
		ENUMS(PULSES_PARAM, NUM_STAGES),
		ENUMS(GATE_PARAM, NUM_STAGES),
		ENUMS(SLIDE_PARAM, NUM_STAGES),
		ENUMS(MUTABLE_PARAM, NUM_STAGES),  // the MUT row (was the accumulator row in 2.0)
		ENUMS(CTRL_PARAM, 2),
		ENUMS(CTRL_DEST_PARAM, 2),
		ENUMS(CTRL_PAGE_PARAM, 2),
		ENUMS(PAGE_PARAM, NUM_PAGE_BUTTONS),
		RUN_PARAM,
		ENUMS(FIELD_PARAM, NUM_FIELDS_2_3),
		ALL_PULSES_PARAM,
		ENUMS(SKIP_PARAM, NUM_STAGES),
		ENUMS(CTRL34_DEST_PARAM, 2),
		ENUMS(CTRL_ATT_PARAM, 2),
		ENUMS(CTRL34_PARAM, 2),
		ENUMS(CTRL34_PAGE_PARAM, 2),
		ENUMS(CTRL34_ATT_PARAM, 2),
		MUTATE_PARAM,
		NEW_SEED_PARAM,
		SAVE_PARAM,
		ENUMS(SNAP_PARAM, NUM_SNAPSHOTS),
		// ---- 2.4.0
		ENUMS(FIELD2_PARAM, NUM_FIELDS_NEW),
		ENUMS(LANE_PARAM, NUM_LANE_PARAMS),        // [track][lane][stage]
		ENUMS(MODV_PARAM, NUM_MODS * MOD_STEPS),   // [lane][step]
		ENUMS(CTRL_TRACK_PARAM, NUM_CTRLS),
		LOOP_PARAM,
		ENUMS(PAGE2_PARAM, NUM_PAGE2_BUTTONS),
		PARAMS_LEN
	};
	enum InputId {
		CLOCK_INPUT,
		RESET_INPUT,
		RUN_INPUT,
		TRANSPOSE_INPUT,
		SEED_INPUT,  // a trigger makes a new seed
		ENUMS(CTRL_CV_INPUT, 2),
		ENUMS(CTRL34_CV_INPUT, 2),
		SNAP_INPUT,
		LOOP_INPUT,  // 2.4.0
		INPUTS_LEN
	};
	enum OutputId {
		CLOCK_OUTPUT,
		EOC_OUTPUT,
		GATE_OUTPUT,
		PITCH_OUTPUT,
		PITCH2_OUTPUT,  // 2.4.0
		GATE2_OUTPUT,
		OUTA_OUTPUT,
		OUTB_OUTPUT,
		OUTPUTS_LEN
	};
	enum LightId {
		ENUMS(STAGE_LIGHT, NUM_STAGES),
		ENUMS(GATE_LIGHT, NUM_STAGES * 3),
		ENUMS(SLIDE_LIGHT, NUM_STAGES),
		ENUMS(MUTABLE_LIGHT, NUM_STAGES),
		ENUMS(SKIP_LIGHT, NUM_STAGES),
		ENUMS(CTRL_PAGE_LIGHT, NUM_CTRLS),
		ENUMS(PAGE_LIGHT, NUM_PAGE_BUTTONS),
		RUN_LIGHT,
		CLOCK_LIGHT,
		ENUMS(SNAP_LIGHT, NUM_SNAPSHOTS),
		SAVE_LIGHT,
		SEED_LIGHT,
		ENUMS(PAGE2_LIGHT, NUM_PAGE2_BUTTONS),
		LOOP_LIGHT,
		ENUMS(STAGE2_LIGHT, NUM_STAGES),
		LIGHTS_LEN
	};

	Core core;
	Stage baseStages[NUM_STAGES];  // as set on the panel
	MutateSettings mut;

	// Mutate seed and snapshots (saved with the patch)
	uint32_t seed = 1;
	Snapshot snapshots[NUM_SNAPSHOTS];
	int curSnap = 0;
	int pendingSnap = -1;
	int lastSnapCv = -1, lastCtrlSnap = -1;
	dsp::BooleanTrigger seedButton, saveButton, snapButton[NUM_SNAPSHOTS];
	bool saveArmed = false;  // SAVE pressed: the next snapshot button stores
	dsp::SchmittTrigger seedTrigger;
	float seedLight = 0.f;
	// snapshot chain
	int chainLink = -1, chainCount = 0;
	bool running = true;

	// display state (written by the UI and by the page buttons)
	int page = PAGE_HOME;
	int selected = 0;  // row on the current page (the stage, on the LANE page)
	int laneView = 0;  // LANE page: which lane (0-9 = track lanes, 10-13 = MOD lanes)

	// clock
	dsp::SchmittTrigger clockTrigger, resetTrigger, runTrigger;
	dsp::BooleanTrigger pageTrigger[NUM_PAGE_BUTTONS], page2Trigger[NUM_PAGE2_BUTTONS], ctrlPageTrigger[NUM_CTRLS];
	int lastAllPulses = -1;  // -1 until the first process(), so loading a patch keeps its stage values
	float clockBlink = 0.f;

	dsp::ClockDivider lightDivider;

	// ---- param ids for fields, lanes and CTRLs

	static int fieldParamId(int f) {
		return f < NUM_FIELDS_2_3 ? FIELD_PARAM + f : FIELD2_PARAM + (f - NUM_FIELDS_2_3);
	}
	static int laneParamId(int t, int lane, int stage) {
		return LANE_PARAM + (t * NUM_LANES + lane) * NUM_STAGES + stage;
	}
	static int modParamId(int m, int step) {
		return MODV_PARAM + m * MOD_STEPS + step;
	}
	// A lane view (LANE page) and step to its param.
	static int laneViewParam(int view, int i) {
		if (view < NUM_LANES * NUM_TRACKS)
			return laneParamId(view / NUM_LANES, view % NUM_LANES, i);
		return modParamId(view - NUM_LANES * NUM_TRACKS, i);
	}
	static int laneViewSteps(int view) {
		return view < NUM_LANES * NUM_TRACKS ? NUM_STAGES : MOD_STEPS;
	}
	static std::string laneViewName(int view) {
		if (view < NUM_LANES * NUM_TRACKS)
			return string::f("%s %d", LANES[view % NUM_LANES].shortName, view / NUM_LANES + 1);
		return string::f("MOD %d", view - NUM_LANES * NUM_TRACKS + 1);
	}
	static LaneInfo laneViewInfo(int view) {
		if (view < NUM_LANES * NUM_TRACKS)
			return LANES[view % NUM_LANES];
		return LaneInfo{"MOD", "MOD", -5.f, 5.f, 0.f, 0.1f};
	}

	Metroplex() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int i = 0; i < NUM_STAGES; i++) {
			std::string n = string::f("Stage %d", i + 1);
			configParam<PitchQuantity>(PITCH_PARAM + i, 0.f, 1.f, 0.f, n + " pitch");
			configParam(PULSES_PARAM + i, 1.f, 8.f, 1.f, n + " pulse count")->snapEnabled = true;
			configSwitch(GATE_PARAM + i, 0.f, 3.f, 1.f, n + " gate type", {"Rest", "Single", "Multi", "Hold"});
			configSwitch(SLIDE_PARAM + i, 0.f, 1.f, 0.f, n + " slide", {"Off", "On"});
			configSwitch(MUTABLE_PARAM + i, 0.f, 1.f, 1.f, n + " can mutate", {"Locked", "Can mutate"});
			configSwitch(SKIP_PARAM + i, 0.f, 1.f, 0.f, n + " skip", {"Plays", "Skipped"});
		}
		std::vector<std::string> destNames;
		for (int d = 0; d < NUM_DESTS; d++)
			destNames.push_back(DESTS[d].name);
		const float knobDefault[NUM_CTRLS] = {0.5f, 0.25f, 0.5f, 0.5f};
		const int destDefault[NUM_CTRLS] = {DEST_GATELEN, DEST_SLIDE_AMT, DEST_NONE, DEST_NONE};
		for (int k = 0; k < NUM_CTRLS; k++) {
			auto* q = configParam<CtrlQuantity>(knobId(k), 0.f, 1.f, knobDefault[k], string::f("CTRL %d", k + 1));
			q->k = k;
			configSwitch(destParamId(k), 0.f, NUM_DESTS - 1, destDefault[k], string::f("CTRL %d destination", k + 1), destNames);
			configButton(pageButtonId(k), string::f("CTRL %d menu", k + 1));
			// attenuverter: noon = CV off, right = normal, left = inverted
			configParam(attId(k), -1.f, 1.f, 1.f, string::f("CTRL %d CV amount (noon = off, left = inverted)", k + 1), "%", 0.f, 100.f);
			configInput(cvId(k), string::f("CTRL %d CV (+-5 V moves the whole knob, scaled by CV amount)", k + 1));
			auto* tq = configSwitch(CTRL_TRACK_PARAM + k, 0.f, 2.f, 0.f, string::f("CTRL %d track", k + 1), {"Track 1", "Track 2", "Both"});
			tq->randomizeEnabled = false;
		}
		for (int b = 0; b < NUM_PAGE_BUTTONS; b++)
			configButton(PAGE_PARAM + b, std::string(PAGE_BUTTON_NAMES[b]) + " page (press again for the next row)");
		for (int b = 0; b < NUM_PAGE2_BUTTONS; b++)
			configButton(PAGE2_PARAM + b, std::string(PAGE2_BUTTON_NAMES[b]) + " page (press again for the next " +
				(b == 1 ? "lane)" : "row)"));
		configSwitch(RUN_PARAM, 0.f, 1.f, 1.f, "Run", {"Stopped", "Running"});
		for (int f = 0; f < NUM_FIELDS; f++) {
			const FieldInfo& fi = FIELDS[f];
			ParamQuantity* q;
			if (fieldIsNamed(f)) {
				std::vector<std::string> names;
				for (int v = fi.min; v <= fi.max; v++)
					names.push_back(fieldText(f, v));
				q = configSwitch(fieldParamId(f), fi.min, fi.max, fi.def, fi.name, names);
			}
			else {
				q = configParam(fieldParamId(f), fi.min, fi.max, fi.def, fi.name, fi.unit);
				q->snapEnabled = true;
			}
			if (f >= NUM_FIELDS_2_3)
				q->randomizeEnabled = false;  // Rack's Randomize leaves the 2.4.0 settings alone
		}
		for (int t = 0; t < NUM_TRACKS; t++)
			for (int l = 0; l < NUM_LANES; l++)
				for (int i = 0; i < NUM_STAGES; i++) {
					const LaneInfo& li = LANES[l];
					auto* q = configParam(laneParamId(t, l, i), li.min, li.max, li.def,
						string::f("T%d stage %d %s", t + 1, i + 1, li.name));
					q->snapEnabled = (li.step >= 1.f);
					q->randomizeEnabled = false;
				}
		for (int m = 0; m < NUM_MODS; m++)
			for (int j = 0; j < MOD_STEPS; j++) {
				auto* q = configParam(modParamId(m, j), -5.f, 5.f, 0.f, string::f("MOD %d step %d", m + 1, j + 1), " V");
				q->randomizeEnabled = false;
			}
		configSwitch(LOOP_PARAM, 0.f, 1.f, 0.f, "Loopy", {"Off", "On"})->randomizeEnabled = false;
		configInput(CLOCK_INPUT, "Clock (unpatched = internal clock, 4 pulses per beat)");
		configInput(RESET_INPUT, "Reset");
		configInput(RUN_INPUT, "Run toggle");
		configInput(TRANSPOSE_INPUT, "Transpose (1 V/oct, before the scale)");
		configInput(SEED_INPUT, "New seed (trigger)");
		configInput(SNAP_INPUT, "Snapshot select (0-7 V picks 1-8)");
		configInput(LOOP_INPUT, "Loopy (high = loop)");
		configParam(MUTATE_PARAM, 0.f, 1.f, 0.f, "Mutate (left = as programmed)", "%", 0.f, 100.f);
		configButton(NEW_SEED_PARAM, "New seed");
		configButton(SAVE_PARAM, "Save (press, then press a snapshot button)");
		for (int j = 0; j < NUM_SNAPSHOTS; j++)
			configButton(SNAP_PARAM + j, string::f("Snapshot %d (hold SAVE to store)", j + 1));
		configOutput(CLOCK_OUTPUT, "Clock (after division)");
		configOutput(EOC_OUTPUT, "End of cycle");
		configOutput(GATE_OUTPUT, "Gate");
		configOutput(PITCH_OUTPUT, "Pitch (1 V/oct)");
		configOutput(PITCH2_OUTPUT, "Track 2 pitch (1 V/oct)");
		configOutput(GATE2_OUTPUT, "Track 2 gate");
		configOutput(OUTA_OUTPUT, "OUT A (source set on the OUT page)");
		configOutput(OUTB_OUTPUT, "OUT B (source set on the OUT page)");
		configParam(ALL_PULSES_PARAM, 1.f, 8.f, 1.f, "All pulses (sets every stage's pulse count)")->snapEnabled = true;
		lightDivider.setDivision(64);
	}

	// ---- tooltips that show what the knob is doing

	struct PitchQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			Metroplex* m = dynamic_cast<Metroplex*>(module);
			if (!m)
				return ParamQuantity::getDisplayValueString();
			int i = paramId - PITCH_PARAM;
			char buf[16];
			noteName(SeqEngine::stageVolts(m->core.tracks[0].st[i], m->core.eff.eng), buf, sizeof buf);
			return buf;
		}
	};

	struct CtrlQuantity : ParamQuantity {
		int k = 0;
		std::string getDisplayValueString() override {
			Metroplex* m = dynamic_cast<Metroplex*>(module);
			if (!m)
				return ParamQuantity::getDisplayValueString();
			return m->ctrlReadout(k);
		}
		std::string getLabel() override {
			Metroplex* m = dynamic_cast<Metroplex*>(module);
			if (!m)
				return ParamQuantity::getLabel();
			return string::f("CTRL %d: %s", k + 1, DESTS[m->ctrlDest(k)].name);
		}
	};

	// CTRL 1-2 and CTRL 3-4 live in separate id blocks (3-4 were added in 2.1)
	static int destParamId(int k) {
		return k < 2 ? CTRL_DEST_PARAM + k : CTRL34_DEST_PARAM + (k - 2);
	}
	static int knobId(int k) {
		return k < 2 ? CTRL_PARAM + k : CTRL34_PARAM + (k - 2);
	}
	static int pageButtonId(int k) {
		return k < 2 ? CTRL_PAGE_PARAM + k : CTRL34_PAGE_PARAM + (k - 2);
	}
	static int attId(int k) {
		return k < 2 ? CTRL_ATT_PARAM + k : CTRL34_ATT_PARAM + (k - 2);
	}
	static int cvId(int k) {
		return k < 2 ? CTRL_CV_INPUT + k : CTRL34_CV_INPUT + (k - 2);
	}

	int ctrlDest(int k) {
		return clamp((int)std::round(params[destParamId(k)].getValue()), 0, NUM_DESTS - 1);
	}

	int ctrlTrack(int k) {
		return clamp((int)std::round(params[CTRL_TRACK_PARAM + k].getValue()), 0, 2);
	}

	float ctrlAmountNow(int k) {
		return ctrlAmount(params[knobId(k)].getValue(), inputs[cvId(k)].getVoltage() * params[attId(k)].getValue());
	}

	std::string ctrlReadout(int k) {
		int d = ctrlDest(k);
		const DestInfo& di = DESTS[d];
		float a = ctrlAmountNow(k);
		switch (di.kind) {
			case DEST_KIND_DIRECT: return fieldText(di.field, destDirectValue(d, a));
			case DEST_KIND_OFFSET: {
				int v = offsetValue(di.range, a);
				const char* unit = (d == DEST_OCTAVE) ? " oct" : (d == DEST_PULSES) ? " pulses" : (d == DEST_PROB) ? "%" :
					(d == DEST_RATCH) ? " ratchets" : (d == DEST_LOOP_OFFSET) ? " stages" : " semis";
				return string::f("%+d%s", v, unit);
			}
			case DEST_KIND_MUTATE: return string::f("%+d%%", (int)std::lround((a - 0.5f) * 200.f));
			case DEST_KIND_SNAPSHOT: return string::f("Snapshot %d", std::min((int)(a * 8.f), 7) + 1);
			case DEST_KIND_GATE: return a > 0.5f ? "On" : "Off";
			default: return string::f("%d%%", (int)std::round(a * 100.f));
		}
	}

	// ---- menu editing (called from the UI)

	int pageRows() {
		if (isCtrlPage(page))
			return 2;
		if (page == PAGE_LANE)
			return laneViewSteps(laneView);
		return PAGES[page].count;
	}

	// The param that the selected row edits, or -1.
	int selectedParam() {
		if (isCtrlPage(page)) {
			int k = page - PAGE_CTRL1;
			return selected == 1 ? CTRL_TRACK_PARAM + k : destParamId(k);
		}
		if (page == PAGE_LANE)
			return laneViewParam(laneView, clamp(selected, 0, laneViewSteps(laneView) - 1));
		if (PAGES[page].count == 0)
			return -1;
		int f = PAGES[page].fields[clamp(selected, 0, PAGES[page].count - 1)];
		return fieldParamId(f);
	}

	// Which CTRL knob owns a field param right now, 0 if none.
	int paramOwner(int paramId) {
		for (int f = 0; f < NUM_FIELDS; f++)
			if (fieldParamId(f) == paramId)
				return core.eff.owner[f];
		return 0;
	}

	bool isLaneParam(int pid) {
		return pid >= LANE_PARAM && pid < MODV_PARAM + NUM_MODS * MOD_STEPS;
	}

	void goToPage(int p) {
		if (p == page) {
			if (p == PAGE_LANE) {
				// pressing LANE again moves to the next lane
				laneView = (laneView + 1) % NUM_LANE_VIEWS;
				selected = clamp(selected, 0, laneViewSteps(laneView) - 1);
				return;
			}
			int rows = pageRows();
			selected = rows > 0 ? (selected + 1) % rows : 0;
		}
		else {
			page = p;
			selected = 0;
		}
	}

	void nextRow() {
		int rows = pageRows();
		if (rows > 0)
			selected = (selected + 1) % rows;
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		page = PAGE_HOME;
		selected = 0;
		laneView = 0;
		core.reset();
		chainLink = -1;
	}

	json_t* dataToJson() override {
		json_t* root = json_object();
		json_object_set_new(root, "page", json_integer(page));
		json_object_set_new(root, "laneView", json_integer(laneView));
		json_object_set_new(root, "seed", json_integer(seed));
		json_object_set_new(root, "snapshot", json_integer(curSnap));
		json_t* arr = json_array();
		for (int j = 0; j < NUM_SNAPSHOTS; j++) {
			const Snapshot& sn = snapshots[j];
			json_t* o = json_object();
			json_object_set_new(o, "used", json_boolean(sn.used));
			if (sn.used) {
				json_object_set_new(o, "seed", json_integer(sn.seed));
				json_object_set_new(o, "start", json_integer(sn.start));
				json_object_set_new(o, "length", json_integer(sn.length));
				json_object_set_new(o, "order", json_integer(sn.order));
				json_t* st = json_array();
				for (int i = 0; i < NUM_STAGES; i++) {
					const Stage& g = sn.stages[i];
					json_t* a = json_array();
					json_array_append_new(a, json_real(g.pitch));
					json_array_append_new(a, json_integer(g.pulses));
					json_array_append_new(a, json_integer(g.gate));
					json_array_append_new(a, json_integer(g.slide));
					json_array_append_new(a, json_integer(g.mutable_));
					json_array_append_new(a, json_integer(g.skip));
					json_array_append_new(st, a);
				}
				json_object_set_new(o, "stages", st);
				if (sn.hasTrack2) {
					json_object_set_new(o, "start2", json_integer(sn.start2));
					json_object_set_new(o, "length2", json_integer(sn.length2));
					json_object_set_new(o, "order2", json_integer(sn.order2));
					json_t* ln = json_array();
					for (int t = 0; t < NUM_TRACKS; t++)
						for (int l = 0; l < NUM_LANES; l++)
							for (int i = 0; i < NUM_STAGES; i++)
								json_array_append_new(ln, json_real(sn.lanes[t][l][i]));
					json_object_set_new(o, "lanes", ln);
					json_t* mv = json_array();
					for (int m = 0; m < NUM_MODS; m++)
						for (int s = 0; s < MOD_STEPS; s++)
							json_array_append_new(mv, json_real(sn.modValues[m][s]));
					json_object_set_new(o, "mods", mv);
				}
			}
			json_array_append_new(arr, o);
		}
		json_object_set_new(root, "snapshots", arr);
		return root;
	}

	void dataFromJson(json_t* root) override {
		json_t* p = json_object_get(root, "page");
		if (p)
			page = clamp((int)json_integer_value(p), 0, NUM_PAGES - 1);
		selected = 0;
		json_t* lv = json_object_get(root, "laneView");
		if (lv)
			laneView = clamp((int)json_integer_value(lv), 0, NUM_LANE_VIEWS - 1);
		json_t* sd = json_object_get(root, "seed");
		if (sd)
			seed = (uint32_t)json_integer_value(sd);
		json_t* cs = json_object_get(root, "snapshot");
		if (cs)
			curSnap = clamp((int)json_integer_value(cs), 0, NUM_SNAPSHOTS - 1);
		json_t* arr = json_object_get(root, "snapshots");
		for (int j = 0; j < NUM_SNAPSHOTS; j++)
			snapshots[j] = Snapshot();
		if (arr) {
			for (int j = 0; j < NUM_SNAPSHOTS && j < (int)json_array_size(arr); j++) {
				json_t* o = json_array_get(arr, j);
				Snapshot& sn = snapshots[j];
				sn.used = json_is_true(json_object_get(o, "used"));
				if (!sn.used)
					continue;
				sn.seed = (uint32_t)json_integer_value(json_object_get(o, "seed"));
				sn.start = clamp((int)json_integer_value(json_object_get(o, "start")), 1, 16);
				sn.length = clamp((int)json_integer_value(json_object_get(o, "length")), 1, 16);
				sn.order = clamp((int)json_integer_value(json_object_get(o, "order")), 0, NUM_ORDERS - 1);
				json_t* st = json_object_get(o, "stages");
				for (int i = 0; i < NUM_STAGES && st && i < (int)json_array_size(st); i++) {
					json_t* a = json_array_get(st, i);
					Stage& g = sn.stages[i];
					g.pitch = clamp((float)json_number_value(json_array_get(a, 0)), 0.f, 1.f);
					g.pulses = clamp((int)json_integer_value(json_array_get(a, 1)), 1, 8);
					g.gate = clamp((int)json_integer_value(json_array_get(a, 2)), 0, 3);
					g.slide = json_integer_value(json_array_get(a, 3)) != 0;
					g.mutable_ = json_integer_value(json_array_get(a, 4)) != 0;
					g.skip = json_integer_value(json_array_get(a, 5)) != 0;
				}
				json_t* ln = json_object_get(o, "lanes");
				if (ln && json_array_size(ln) == (size_t)(NUM_TRACKS * NUM_LANES * NUM_STAGES)) {
					sn.hasTrack2 = true;
					sn.start2 = clamp((int)json_integer_value(json_object_get(o, "start2")), 1, 16);
					sn.length2 = clamp((int)json_integer_value(json_object_get(o, "length2")), 1, 16);
					sn.order2 = clamp((int)json_integer_value(json_object_get(o, "order2")), 0, NUM_ORDERS - 1);
					int n = 0;
					for (int t = 0; t < NUM_TRACKS; t++)
						for (int l = 0; l < NUM_LANES; l++)
							for (int i = 0; i < NUM_STAGES; i++)
								sn.lanes[t][l][i] = clamp((float)json_number_value(json_array_get(ln, n++)), LANES[l].min, LANES[l].max);
					json_t* mv = json_object_get(o, "mods");
					for (int m = 0; m < NUM_MODS; m++)
						for (int s = 0; s < MOD_STEPS; s++)
							sn.modValues[m][s] = mv ? clamp((float)json_number_value(json_array_get(mv, m * MOD_STEPS + s)), -5.f, 5.f) : 0.f;
				}
			}
		}
		pendingSnap = -1;
	}

	// ---- snapshots (run on the audio thread)

	void saveSnapshot(int j) {
		Snapshot& sn = snapshots[j];
		sn.used = true;
		for (int i = 0; i < NUM_STAGES; i++)
			sn.stages[i] = baseStages[i];
		sn.start = (int)std::round(params[fieldParamId(F_START)].getValue());
		sn.length = (int)std::round(params[fieldParamId(F_LENGTH)].getValue());
		sn.order = (int)std::round(params[fieldParamId(F_ORDER)].getValue());
		sn.seed = seed;
		sn.hasTrack2 = true;
		sn.start2 = (int)std::round(params[fieldParamId(F2_START)].getValue());
		sn.length2 = (int)std::round(params[fieldParamId(F2_LENGTH)].getValue());
		sn.order2 = (int)std::round(params[fieldParamId(F2_ORDER)].getValue());
		for (int t = 0; t < NUM_TRACKS; t++)
			for (int l = 0; l < NUM_LANES; l++)
				for (int i = 0; i < NUM_STAGES; i++)
					sn.lanes[t][l][i] = params[laneParamId(t, l, i)].getValue();
		for (int m = 0; m < NUM_MODS; m++)
			for (int s = 0; s < MOD_STEPS; s++)
				sn.modValues[m][s] = params[modParamId(m, s)].getValue();
		curSnap = j;
		pendingSnap = -1;
	}

	void recallSnapshot(int j) {
		pendingSnap = -1;
		curSnap = j;
		const Snapshot& sn = snapshots[j];
		if (!sn.used)
			return;  // an empty slot: carry on with what's there
		for (int i = 0; i < NUM_STAGES; i++) {
			const Stage& g = sn.stages[i];
			params[PITCH_PARAM + i].setValue(g.pitch);
			params[PULSES_PARAM + i].setValue((float)g.pulses);
			params[GATE_PARAM + i].setValue((float)g.gate);
			params[SLIDE_PARAM + i].setValue(g.slide ? 1.f : 0.f);
			params[MUTABLE_PARAM + i].setValue(g.mutable_ ? 1.f : 0.f);
			params[SKIP_PARAM + i].setValue(g.skip ? 1.f : 0.f);
		}
		params[fieldParamId(F_START)].setValue((float)sn.start);
		params[fieldParamId(F_LENGTH)].setValue((float)sn.length);
		params[fieldParamId(F_ORDER)].setValue((float)sn.order);
		if (sn.hasTrack2) {
			params[fieldParamId(F2_START)].setValue((float)sn.start2);
			params[fieldParamId(F2_LENGTH)].setValue((float)sn.length2);
			params[fieldParamId(F2_ORDER)].setValue((float)sn.order2);
			for (int t = 0; t < NUM_TRACKS; t++)
				for (int l = 0; l < NUM_LANES; l++)
					for (int i = 0; i < NUM_STAGES; i++)
						params[laneParamId(t, l, i)].setValue(sn.lanes[t][l][i]);
			for (int m = 0; m < NUM_MODS; m++)
				for (int s = 0; s < MOD_STEPS; s++)
					params[modParamId(m, s)].setValue(sn.modValues[m][s]);
		}
		seed = sn.seed;
		readStages();
	}

	void requestSnapshot(int j, bool running) {
		if (core.eff.value[F_SNAP_MODE] == 0 || !running)
			recallSnapshot(j);
		else
			pendingSnap = j;
	}

	// Track 1 is about to play a pulse: a waiting snapshot or the chain lands
	// on the first stage of a new cycle.
	bool beforeTrack1Pulse(bool startsCycle) override {
		if (!startsCycle)
			return false;
		if (pendingSnap >= 0) {
			recallSnapshot(pendingSnap);
			return true;
		}
		const int* v = core.eff.value;
		if (!v[F_CHAIN]) {
			chainLink = -1;
			return false;
		}
		int next = chainLink;
		if (chainLink < 0) {
			next = 0;
			chainCount = 0;
		}
		else {
			chainCount++;
			if (chainCount >= v[linkRepField(chainLink)]) {
				chainCount = 0;
				next = chainLink + 1;
				if (next >= NUM_LINKS || v[linkSnapField(next)] == 0)
					next = 0;
			}
		}
		if (next == chainLink)
			return false;
		chainLink = next;
		int snap = v[linkSnapField(chainLink)] - 1;
		if (snap < 0)
			return false;
		recallSnapshot(snap);
		return true;
	}

	void newSeed() {
		seed = nextSeed(seed, (uint32_t)random::u32());
		seedLight = 1.f;
	}

	// ---- audio thread

	void readStages() {
		const Effective& eff = core.eff;
		mut.amount = clamp(params[MUTATE_PARAM].getValue() + eff.mutateOffset, 0.f, 1.f);
		mut.pitchRange = eff.value[F_MUT_PITCH];
		mut.rhythm = eff.value[F_MUT_RHYTHM] != 0;
		mut.slides = eff.value[F_MUT_SLIDES] != 0;
		mut.skips = eff.value[F_MUT_SKIPS] != 0;
		for (int i = 0; i < NUM_STAGES; i++) {
			Stage& s = baseStages[i];
			s.pitch = params[PITCH_PARAM + i].getValue();
			s.pulses = clamp((int)std::round(params[PULSES_PARAM + i].getValue()), 1, 8);
			s.gate = clamp((int)std::round(params[GATE_PARAM + i].getValue()), 0, 3);
			s.slide = params[SLIDE_PARAM + i].getValue() > 0.5f;
			s.mutable_ = params[MUTABLE_PARAM + i].getValue() > 0.5f;
			s.skip = params[SKIP_PARAM + i].getValue() > 0.5f;
			core.stages[i] = mutateStage(s, i, seed, mut);
		}
		for (int t = 0; t < NUM_TRACKS; t++)
			for (int l = 0; l < NUM_LANES; l++)
				for (int i = 0; i < NUM_STAGES; i++)
					core.lanes[t].v[l][i] = params[laneParamId(t, l, i)].getValue();
		for (int m = 0; m < NUM_MODS; m++)
			for (int s = 0; s < MOD_STEPS; s++)
				core.modValues[m][s] = params[modParamId(m, s)].getValue();
		core.buildAll();
	}

	void process(const ProcessArgs& args) override {
		// master PULSES knob: when it moves, every stage takes its value
		int allPulses = clamp((int)std::round(params[ALL_PULSES_PARAM].getValue()), 1, 8);
		if (lastAllPulses >= 0 && allPulses != lastAllPulses) {
			for (int i = 0; i < NUM_STAGES; i++)
				params[PULSES_PARAM + i].setValue((float)allPulses);
		}
		lastAllPulses = allPulses;

		// menu values plus CTRL knobs and MOD lanes
		for (int f = 0; f < NUM_FIELDS; f++)
			core.prog[f] = clamp((int)std::round(params[fieldParamId(f)].getValue()), FIELDS[f].min, FIELDS[f].max);
		ModSource src[NUM_CTRLS + NUM_MODS];
		for (int k = 0; k < NUM_CTRLS; k++) {
			src[k].dest = ctrlDest(k);
			src[k].target = ctrlTrack(k);
			src[k].amount = ctrlAmountNow(k);
		}
		int n = NUM_CTRLS + core.modSources(src + NUM_CTRLS);
		computeEffectiveFull(core.prog, src, n, inputs[TRANSPOSE_INPUT].getVoltage(), &core.eff);
		core.ctrl1Amount = src[0].amount;
		readStages();

		// page buttons
		for (int b = 0; b < NUM_PAGE_BUTTONS; b++)
			if (pageTrigger[b].process(params[PAGE_PARAM + b].getValue() > 0.f))
				goToPage(b);
		for (int b = 0; b < NUM_PAGE2_BUTTONS; b++)
			if (page2Trigger[b].process(params[PAGE2_PARAM + b].getValue() > 0.f))
				goToPage(PAGE_TRACK2 + b);
		for (int k = 0; k < NUM_CTRLS; k++)
			if (ctrlPageTrigger[k].process(params[pageButtonId(k)].getValue() > 0.f))
				goToPage(PAGE_CTRL1 + k);

		// run
		if (runTrigger.process(inputs[RUN_INPUT].getVoltage(), 0.1f, 1.f))
			params[RUN_PARAM].setValue(params[RUN_PARAM].getValue() > 0.5f ? 0.f : 1.f);
		running = params[RUN_PARAM].getValue() > 0.5f;

		// resets
		if (resetTrigger.process(inputs[RESET_INPUT].getVoltage(), 0.1f, 1.f)) {
			core.reset();
			chainLink = -1;
		}

		// Mutate seed
		if (seedButton.process(params[NEW_SEED_PARAM].getValue() > 0.f))
			newSeed();
		if (seedTrigger.process(inputs[SEED_INPUT].getVoltage(), 0.1f, 1.f))
			newSeed();

		// snapshots: buttons (press SAVE, then a number to store), SNAP input, or a CTRL
		if (saveButton.process(params[SAVE_PARAM].getValue() > 0.f))
			saveArmed = !saveArmed;
		for (int j = 0; j < NUM_SNAPSHOTS; j++)
			if (snapButton[j].process(params[SNAP_PARAM + j].getValue() > 0.f)) {
				if (saveArmed || params[SAVE_PARAM].getValue() > 0.f) {
					saveSnapshot(j);
					saveArmed = false;
				}
				else
					requestSnapshot(j, running);
			}
		if (inputs[SNAP_INPUT].isConnected()) {
			int j = clamp((int)std::floor(inputs[SNAP_INPUT].getVoltage() + 0.02f), 0, NUM_SNAPSHOTS - 1);
			if (j != lastSnapCv && (lastSnapCv >= 0 || j != curSnap))
				requestSnapshot(j, running);
			lastSnapCv = j;
		}
		else {
			lastSnapCv = -1;
		}
		if (core.eff.snapshot >= 0) {
			if (core.eff.snapshot != lastCtrlSnap && (lastCtrlSnap >= 0 || core.eff.snapshot != curSnap))
				requestSnapshot(core.eff.snapshot, running);
			lastCtrlSnap = core.eff.snapshot;
		}
		else {
			lastCtrlSnap = -1;
		}

		// Loopy: button or LOOP input
		bool loop = params[LOOP_PARAM].getValue() > 0.5f || inputs[LOOP_INPUT].getVoltage() > 1.f;
		core.loopRequest[0] = core.loopRequest[1] = loop;

		// clock, both tracks, MOD lanes
		bool extClock = inputs[CLOCK_INPUT].isConnected();
		bool edge = extClock && clockTrigger.process(inputs[CLOCK_INPUT].getVoltage(), 0.1f, 1.f);
		core.process(args.sampleTime, extClock, edge, running, this);

		outputs[PITCH_OUTPUT].setVoltage(core.outPitch[0]);
		outputs[GATE_OUTPUT].setVoltage(core.outGate[0]);
		outputs[EOC_OUTPUT].setVoltage(core.outEoc);
		outputs[CLOCK_OUTPUT].setVoltage(core.outClock);
		outputs[PITCH2_OUTPUT].setVoltage(core.outPitch[1]);
		outputs[GATE2_OUTPUT].setVoltage(core.outGate[1]);
		outputs[OUTA_OUTPUT].setVoltage(core.outA);
		outputs[OUTB_OUTPUT].setVoltage(core.outB);

		if (lightDivider.process())
			updateLights(args.sampleTime * lightDivider.getDivision(), running);
	}

	void updateLights(float dt, bool running) {
		const Track& t1 = core.tracks[0];
		const Track& t2 = core.tracks[1];
		const Stage* stages = core.stages;
		for (int i = 0; i < NUM_STAGES; i++) {
			float b = (i == t1.curStage) ? 1.f : (SeqEngine::inWindow(core.eff.eng, i) ? 0.06f : 0.f);
			lights[STAGE_LIGHT + i].setBrightness(b);
			float r = 0.f, g = 0.f, bl = 0.f;
			switch (stages[i].gate) {
				case GATE_REST: r = 0.18f; break;
				case GATE_SINGLE: g = 1.f; break;
				case GATE_MULTI: r = 1.f; g = 0.75f; break;
				case GATE_HOLD: bl = 1.f; g = 0.35f; break;
			}
			lights[GATE_LIGHT + 3 * i + 0].setBrightness(r);
			lights[GATE_LIGHT + 3 * i + 1].setBrightness(g);
			lights[GATE_LIGHT + 3 * i + 2].setBrightness(bl);
			lights[SLIDE_LIGHT + i].setBrightness(stages[i].slide ? 1.f : 0.f);
			lights[MUTABLE_LIGHT + i].setBrightness(baseStages[i].mutable_ ? 1.f : 0.f);
			lights[SKIP_LIGHT + i].setBrightness(stages[i].skip ? 1.f : 0.f);
			bool t2used = outputs[PITCH2_OUTPUT].isConnected() || outputs[GATE2_OUTPUT].isConnected();
			lights[STAGE2_LIGHT + i].setBrightness((t2used && i == t2.curStage) ? 1.f : 0.f);
		}
		for (int b = 0; b < NUM_PAGE_BUTTONS; b++)
			lights[PAGE_LIGHT + b].setBrightness(page == b ? 1.f : 0.f);
		for (int b = 0; b < NUM_PAGE2_BUTTONS; b++)
			lights[PAGE2_LIGHT + b].setBrightness(page == PAGE_TRACK2 + b ? 1.f : 0.f);
		for (int k = 0; k < NUM_CTRLS; k++)
			lights[CTRL_PAGE_LIGHT + k].setBrightness(page == PAGE_CTRL1 + k ? 1.f : 0.f);
		lights[RUN_LIGHT].setBrightness(running ? 1.f : 0.f);
		lights[CLOCK_LIGHT].setBrightness(core.clockLight);
		core.clockLight = std::max(0.f, core.clockLight - dt * 12.f);
		// snapshot lights: bright = current, dim = has something saved, blinking = waiting
		clockBlink = std::fmod(clockBlink + dt, 0.25f);
		bool blink = clockBlink < 0.125f;
		for (int j = 0; j < NUM_SNAPSHOTS; j++) {
			float b = (j == curSnap) ? 1.f : snapshots[j].used ? 0.2f : 0.f;
			if (j == pendingSnap)
				b = blink ? 1.f : 0.2f;
			lights[SNAP_LIGHT + j].setBrightness(b);
		}
		lights[SAVE_LIGHT].setBrightness(saveArmed ? (blink ? 1.f : 0.3f) : 0.f);
		lights[SEED_LIGHT].setBrightness(seedLight);
		seedLight = std::max(0.f, seedLight - dt * 4.f);
		bool looping = t1.looping || t2.looping;
		bool wanted = params[LOOP_PARAM].getValue() > 0.5f || inputs[LOOP_INPUT].getVoltage() > 1.f;
		lights[LOOP_LIGHT].setBrightness(looping ? 1.f : wanted ? (blink ? 0.8f : 0.2f) : 0.f);
	}
};

// ---------------------------------------------------------------- display

static const NVGcolor AMBER = nvgRGB(0xff, 0xb3, 0x47);
static const NVGcolor AMBER_DIM = nvgRGB(0x6a, 0x48, 0x1c);
static const NVGcolor CYAN = nvgRGB(0x5f, 0xd0, 0xe4);
static const NVGcolor SCREEN = nvgRGB(0x0b, 0x0c, 0x0e);

// Shared drag/scroll editing for the encoder and the display.
struct EditWidget : OpaqueWidget {
	Metroplex* module = nullptr;
	float dragAccum = 0.f;
	float dragMoved = 0.f;
	Vec pressPos;
	int editParam = -1;
	float oldValue = 0.f;

	void beginEdit() {
		editParam = module ? module->selectedParam() : -1;
		if (editParam >= 0)
			oldValue = module->params[editParam].getValue();
	}

	void endEdit() {
		if (editParam < 0 || !module)
			return;
		float nv = module->params[editParam].getValue();
		if (nv != oldValue) {
			auto* h = new history::ParamChange;
			h->name = "change " + module->paramQuantities[editParam]->name;
			h->moduleId = module->id;
			h->paramId = editParam;
			h->oldValue = oldValue;
			h->newValue = nv;
			APP->history->push(h);
		}
		editParam = -1;
	}

	// Move the selected row by delta steps.
	void step(int delta) {
		if (!module)
			return;
		if (module->page == PAGE_HOME) {
			// on HOME, turning browses the pages
			module->page = (module->page + (delta > 0 ? 1 : NUM_PAGES - 1)) % NUM_PAGES;
			module->selected = 0;
			return;
		}
		int pid = module->selectedParam();
		if (pid < 0 || module->paramOwner(pid))
			return;  // a CTRL knob has this one
		ParamQuantity* q = module->paramQuantities[pid];
		if (module->isLaneParam(pid)) {
			float stp = Metroplex::laneViewInfo(module->laneView).step;
			float v = clamp(std::round(q->getValue() / stp + delta) * stp, q->getMinValue(), q->getMaxValue());
			q->setValue(v);
			return;
		}
		float v = clamp(std::round(q->getValue()) + delta, q->getMinValue(), q->getMaxValue());
		q->setValue(v);
	}

	void onButton(const ButtonEvent& e) override {
		if (e.action == GLFW_PRESS)
			pressPos = e.pos;
		if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT) {
			openMenu();
			e.consume(this);
			return;
		}
		OpaqueWidget::onButton(e);
		if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT)
			e.consume(this);
	}

	void onDragStart(const DragStartEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT)
			return;
		dragAccum = 0.f;
		dragMoved = 0.f;
		if (module && module->page != PAGE_HOME)
			beginEdit();
	}

	void onDragMove(const DragMoveEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT)
			return;
		float dy = -e.mouseDelta.y;
		dragMoved += std::fabs(e.mouseDelta.x) + std::fabs(e.mouseDelta.y);
		dragAccum += dy;
		const float pixelsPerStep = 7.f;
		int mult = (APP->window->getMods() & GLFW_MOD_SHIFT) ? 10 : 1;
		while (dragAccum >= pixelsPerStep) {
			step(mult);
			dragAccum -= pixelsPerStep;
		}
		while (dragAccum <= -pixelsPerStep) {
			step(-mult);
			dragAccum += pixelsPerStep;
		}
	}

	void onDragEnd(const DragEndEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT)
			return;
		endEdit();
		if (dragMoved < 2.f)
			click(e);
	}

	virtual void click(const DragEndEvent& e) {
		if (module)
			module->nextRow();
	}

	void onHoverScroll(const HoverScrollEvent& e) override {
		if (!module)
			return;
		int d = (e.scrollDelta.y > 0.f) ? 1 : (e.scrollDelta.y < 0.f) ? -1 : 0;
		if (d != 0) {
			beginEdit();
			step(d);
			endEdit();
		}
		e.consume(this);
	}

	// Right-click: every setting on this page, plus a page chooser.
	void openMenu() {
		if (!module)
			return;
		Metroplex* m = module;
		ui::Menu* menu = rack::createMenu();
		menu->addChild(createMenuLabel("Metroplex menus"));
		menu->addChild(createIndexSubmenuItem("Page",
			{"Home", "Clock", "Sequence", "Scale", "Slide", "Mutate", "CTRL 1", "CTRL 2", "CTRL 3", "CTRL 4",
				"Track 2", "Lanes", "Accumulator", "Loopy", "MOD lanes", "OUT A/B"},
			[=]() { return m->page; },
			[=](int p) { m->page = p; m->selected = 0; }));
		appendPageMenu(menu, m, m->page);
	}

	static void appendFieldItem(ui::Menu* menu, Metroplex* m, int f) {
		int pid = Metroplex::fieldParamId(f);
		ParamQuantity* q = m->paramQuantities[pid];
		if (fieldIsNamed(f)) {
			std::vector<std::string> names;
			for (int v = FIELDS[f].min; v <= FIELDS[f].max; v++)
				names.push_back(fieldText(f, v));
			int mn = FIELDS[f].min;
			menu->addChild(createIndexSubmenuItem(FIELDS[f].name, names,
				[=]() { return (int)std::round(q->getValue()) - mn; },
				[=](int i) { q->setValue(i + mn); }));
		}
		else {
			auto* s = new ui::Slider;
			s->quantity = q;
			s->box.size.x = 220.f;
			menu->addChild(s);
		}
	}

	static void appendPageMenu(ui::Menu* menu, Metroplex* m, int page) {
		if (isCtrlPage(page)) {
			int k = page - PAGE_CTRL1;
			appendDestMenu(menu, m, k);
			return;
		}
		if (page == PAGE_LANE) {
			appendLaneMenu(menu, m);
			return;
		}
		for (int r = 0; r < PAGES[page].count; r++)
			appendFieldItem(menu, m, PAGES[page].fields[r]);
	}

	static void appendDestMenu(ui::Menu* menu, Metroplex* m, int k) {
		std::vector<std::string> names;
		for (int d = 0; d < NUM_DESTS; d++)
			names.push_back(DESTS[d].name);
		ParamQuantity* q = m->paramQuantities[Metroplex::destParamId(k)];
		menu->addChild(createIndexSubmenuItem(string::f("CTRL %d destination", k + 1), names,
			[=]() { return (int)std::round(q->getValue()); },
			[=](int d) { q->setValue(d); }));
		ParamQuantity* tq = m->paramQuantities[Metroplex::CTRL_TRACK_PARAM + k];
		menu->addChild(createIndexSubmenuItem(string::f("CTRL %d track", k + 1), {"Track 1", "Track 2", "Both"},
			[=]() { return (int)std::round(tq->getValue()); },
			[=](int t) { tq->setValue(t); }));
	}

	// LANE page: pick the lane, a slider for every step, and quick fills.
	static void appendLaneMenu(ui::Menu* menu, Metroplex* m) {
		std::vector<std::string> names;
		for (int v = 0; v < NUM_LANE_VIEWS; v++)
			names.push_back(Metroplex::laneViewName(v));
		menu->addChild(createIndexSubmenuItem("Lane", names,
			[=]() { return m->laneView; },
			[=](int v) { m->laneView = v; m->selected = 0; }));
		int view = m->laneView;
		int steps = Metroplex::laneViewSteps(view);
		LaneInfo li = Metroplex::laneViewInfo(view);
		menu->addChild(createMenuItem("Reset this lane", "", [=]() {
			for (int i = 0; i < steps; i++)
				m->paramQuantities[Metroplex::laneViewParam(view, i)]->setValue(li.def);
		}));
		menu->addChild(createMenuItem("Copy the selected step to every step", "", [=]() {
			float v = m->paramQuantities[Metroplex::laneViewParam(view, clamp(m->selected, 0, steps - 1))]->getValue();
			for (int i = 0; i < steps; i++)
				m->paramQuantities[Metroplex::laneViewParam(view, i)]->setValue(v);
		}));
		if (view < NUM_LANES * NUM_TRACKS) {
			int t = view / NUM_LANES, l = view % NUM_LANES;
			menu->addChild(createMenuItem(string::f("Copy to track %d", 2 - t), "", [=]() {
				for (int i = 0; i < NUM_STAGES; i++)
					m->paramQuantities[Metroplex::laneParamId(1 - t, l, i)]->setValue(
						m->paramQuantities[Metroplex::laneParamId(t, l, i)]->getValue());
			}));
		}
		menu->addChild(new ui::MenuSeparator);
		for (int i = 0; i < steps; i++) {
			auto* s = new ui::Slider;
			s->quantity = m->paramQuantities[Metroplex::laneViewParam(view, i)];
			s->box.size.x = 220.f;
			menu->addChild(s);
		}
	}
};

struct Display : EditWidget {
	std::string fontPath;
	int scrollTop = 0;   // first row shown on long pages
	Vec dragPos;
	bool laneDrag = false;

	static constexpr int MAX_ROWS = 6;

	Display() {
		fontPath = asset::system("res/fonts/ShareTechMono-Regular.ttf");
	}

	// LANE page: the bar under a point on the screen.
	int laneStepAt(float x) {
		int steps = Metroplex::laneViewSteps(module->laneView);
		const float pad = 5.f;
		float colW = (box.size.x - 2 * pad) / steps;
		return clamp((int)std::floor((x - pad) / colW), 0, steps - 1);
	}

	void setLaneAt(Vec p) {
		Metroplex* m = module;
		int i = laneStepAt(p.x);
		m->selected = i;
		LaneInfo li = Metroplex::laneViewInfo(m->laneView);
		float top = LANE_TOP, bottom = box.size.y - LANE_BOTTOM;
		float a = clamp((bottom - p.y) / (bottom - top), 0.f, 1.f);
		float v = li.min + a * (li.max - li.min);
		v = std::round(v / li.step) * li.step;
		m->paramQuantities[Metroplex::laneViewParam(m->laneView, i)]->setValue(clamp(v, li.min, li.max));
	}

	void onButton(const ButtonEvent& e) override {
		if (module && module->page == PAGE_LANE && e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
			dragPos = e.pos;
			setLaneAt(e.pos);
			laneDrag = true;
		}
		EditWidget::onButton(e);
	}

	void onDragStart(const DragStartEvent& e) override {
		if (module && module->page == PAGE_LANE && laneDrag)
			return;
		EditWidget::onDragStart(e);
	}

	void onDragMove(const DragMoveEvent& e) override {
		if (module && module->page == PAGE_LANE && laneDrag) {
			dragPos = dragPos.plus(e.mouseDelta.div(getAbsoluteZoom()));
			setLaneAt(dragPos);
			return;
		}
		EditWidget::onDragMove(e);
	}

	void onDragEnd(const DragEndEvent& e) override {
		if (laneDrag) {
			laneDrag = false;
			return;
		}
		EditWidget::onDragEnd(e);
	}

	void click(const DragEndEvent& e) override {
		// a click picks the row under the mouse
		if (!module)
			return;
		int rows = module->pageRows();
		if (module->page == PAGE_HOME || module->page == PAGE_LANE || rows == 0)
			return;
		if (isCtrlPage(module->page)) {
			module->selected = (pressPos.y > ROWS_TOP + 12.f && pressPos.y < ROWS_TOP + 24.f) ? 1 : 0;
			return;
		}
		float rowH = rowHeight(rows);
		int r = (int)std::floor((pressPos.y - ROWS_TOP) / rowH) + scrollTop;
		if (r >= scrollTop && r < rows)
			module->selected = r;
	}

	void draw(const DrawArgs& args) override {
		nvgBeginPath(args.vg);
		nvgRoundedRect(args.vg, 0, 0, box.size.x, box.size.y, 3.f);
		nvgFillColor(args.vg, SCREEN);
		nvgFill(args.vg);
		OpaqueWidget::draw(args);
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer == 1)
			drawScreen(args);
		OpaqueWidget::drawLayer(args, layer);
	}

	void text(NVGcontext* vg, float x, float y, const std::string& s, NVGcolor c, float size, int align = NVG_ALIGN_LEFT) {
		nvgFontSize(vg, size);
		nvgFillColor(vg, c);
		nvgTextAlign(vg, align | NVG_ALIGN_BASELINE);
		nvgText(vg, x, y, s.c_str(), NULL);
	}

	void drawScreen(const DrawArgs& args) {
		std::shared_ptr<window::Font> font = APP->window->loadFont(fontPath);
		if (!font || font->handle < 0)
			return;
		NVGcontext* vg = args.vg;
		nvgFontFaceId(vg, font->handle);
		nvgTextLetterSpacing(vg, 0.f);
		float W = box.size.x, H = box.size.y;
		nvgScissor(vg, 0, 0, W, H);

		if (!module) {
			text(vg, W / 2, H / 2 + 4, "METROPLEX", AMBER, 14.f, NVG_ALIGN_CENTER);
			nvgResetScissor(vg);
			return;
		}
		Metroplex* m = module;
		const Core& c = m->core;
		const Effective& ef = c.eff;
		const float pad = 5.f;

		// header: page title on the left, clock on the right
		std::string title = PAGES[m->page].title;
		if (m->page == PAGE_HOME) {
			// HOME shows the snapshot and how much Mutate is in
			title = string::f("SNAP %d", m->curSnap + 1);
			if (m->pendingSnap >= 0)
				title += string::f(">%d", m->pendingSnap + 1);
			if (m->chainLink >= 0)
				title += string::f(" CH%d", m->chainLink + 1);
			int mp = (int)std::lround(m->mut.amount * 100.f);
			if (mp > 0)
				title += string::f("  MUT %d%%", mp);
			if (c.tracks[0].looping || c.tracks[1].looping)
				title += "  LOOP";
		}
		else if (m->page == PAGE_MUTATE) {
			title = string::f("MUTATE %d%%", (int)std::lround(m->mut.amount * 100.f));
		}
		else if (m->page == PAGE_LANE) {
			title = "LANE " + Metroplex::laneViewName(m->laneView);
		}
		text(vg, pad, 11.f, title, AMBER, 10.f);
		std::string clk;
		if (c.externalClock)
			clk = c.measuredBpm > 0.f ? string::f("EXT %.0f", c.measuredBpm) : "EXT";
		else
			clk = string::f("%d BPM", ef.value[F_TEMPO]);
		if (ef.value[F_DIV] > 1)
			clk += string::f(" /%d", ef.value[F_DIV]);
		text(vg, W - pad, 11.f, m->running ? clk : "STOPPED", m->running ? CYAN : AMBER_DIM, 9.f, NVG_ALIGN_RIGHT);
		nvgBeginPath(vg);
		nvgMoveTo(vg, pad, 14.f);
		nvgLineTo(vg, W - pad, 14.f);
		nvgStrokeColor(vg, AMBER_DIM);
		nvgStrokeWidth(vg, 0.8f);
		nvgStroke(vg);

		if (m->page == PAGE_HOME)
			drawHome(vg, m, W, H, pad);
		else if (isCtrlPage(m->page))
			drawCtrl(vg, m, m->page - PAGE_CTRL1, W, H, pad);
		else if (m->page == PAGE_LANE)
			drawLane(vg, m, W, H, pad);
		else
			drawFields(vg, m, W, H, pad);
		nvgResetScissor(vg);
	}

	void drawHome(NVGcontext* vg, Metroplex* m, float W, float H, float pad) {
		const Core& c = m->core;
		const Effective& ef = c.eff;
		const Track& t1 = c.tracks[0];
		float top = 18.f, bottom = H - 14.f;
		float colW = (W - 2 * pad) / NUM_STAGES;
		int len = ef.eng.length;  // for the footer
		for (int i = 0; i < NUM_STAGES; i++) {
			const Stage& st = t1.st[i];
			float x = pad + i * colW;
			float semis = (float)SeqEngine::stageSemis(st, ef.eng);
			float span = 12.f * std::max(1, ef.eng.range);
			float h = clamp((semis + 1.f) / (span + 1.f), 0.05f, 1.f) * (bottom - top);
			bool cur = (i == t1.curStage);
			bool inside = SeqEngine::inWindow(ef.eng, i);
			NVGcolor col = cur ? CYAN : AMBER;
			if (!inside || st.skip)
				col = nvgRGB(0x2a, 0x22, 0x18);
			nvgBeginPath(vg);
			nvgRect(vg, x + 1.f, bottom - h, colW - 2.f, h);
			if (st.gate == GATE_REST) {
				nvgStrokeColor(vg, col);
				nvgStrokeWidth(vg, 0.8f);
				nvgStroke(vg);
			}
			else {
				nvgFillColor(vg, col);
				nvgFill(vg);
			}
			// a cyan tick above the bar: Mutate has changed this stage
			const Stage& b = m->baseStages[i];
			const Stage& mu = c.stages[i];
			bool changed = mu.degreeOffset != 0 || mu.pulses != b.pulses || mu.gate != b.gate || mu.slide != b.slide || mu.skip != b.skip;
			if (changed) {
				nvgBeginPath(vg);
				nvgRect(vg, x + 1.f, bottom - h - 2.5f, colW - 2.f, 1.2f);
				nvgFillColor(vg, CYAN);
				nvgFill(vg);
			}
			// track 2's stage: a small dot under the bar
			if (i == c.tracks[1].curStage && (m->outputs[Metroplex::PITCH2_OUTPUT].isConnected() || m->outputs[Metroplex::GATE2_OUTPUT].isConnected())) {
				nvgBeginPath(vg);
				nvgCircle(vg, x + colW / 2, bottom + 1.6f, 1.1f);
				nvgFillColor(vg, nvgRGB(0xe4, 0x6f, 0xc8));
				nvgFill(vg);
			}
		}
		// footer
		std::string left = string::f("%s %s", NOTE_NAMES[floorMod(ef.eng.root, 12)], SCALES[ef.eng.scale].shortName);
		std::string mid = string::f("%d-%d %s%s", ef.eng.start + 1, (ef.eng.start + len - 1) % NUM_STAGES + 1,
			ORDER_SHORT[ef.eng.order], ef.eng.direction ? "<" : "");
		std::string right;
		if (t1.curStage >= 0) {
			char nb[16];
			noteName(t1.pitchOut, nb, sizeof nb);
			right = string::f("S%d %s", t1.curStage + 1, nb);
		}
		text(vg, pad, H - 4.f, left, AMBER, 9.f);
		text(vg, W / 2, H - 4.f, mid, AMBER, 9.f, NVG_ALIGN_CENTER);
		text(vg, W - pad, H - 4.f, right, CYAN, 9.f, NVG_ALIGN_RIGHT);
	}

	static constexpr float ROWS_TOP = 17.f;
	static constexpr float LANE_TOP = 20.f, LANE_BOTTOM = 13.f;

	float rowHeight(int rows) {
		return std::min(12.f, (box.size.y - ROWS_TOP - 2.f) / std::max(std::min(rows, MAX_ROWS), 1));
	}

	void drawFields(NVGcontext* vg, Metroplex* m, float W, float H, float pad) {
		const PageInfo& pg = PAGES[m->page];
		int rows = pg.count;
		int shown = std::min(rows, MAX_ROWS);
		// keep the selected row in view
		int sel = clamp(m->selected, 0, std::max(rows - 1, 0));
		if (sel < scrollTop)
			scrollTop = sel;
		if (sel >= scrollTop + shown)
			scrollTop = sel - shown + 1;
		scrollTop = clamp(scrollTop, 0, std::max(rows - shown, 0));
		float top = ROWS_TOP;
		float rowH = rowHeight(rows);
		float fs = std::min(9.5f, rowH * 0.85f);
		for (int k = 0; k < shown; k++) {
			int r = scrollTop + k;
			int f = pg.fields[r];
			float y = top + k * rowH;
			bool selRow = (r == m->selected);
			int owner = m->core.eff.owner[f];
			if (selRow) {
				nvgBeginPath(vg);
				nvgRect(vg, pad - 2.f, y, W - 2 * pad + 4.f, rowH);
				nvgFillColor(vg, AMBER);
				nvgFill(vg);
			}
			NVGcolor c = selRow ? SCREEN : AMBER;
			std::string name = FIELDS[f].name;
			if (m->page == PAGE_TRACK2 && name.compare(0, 3, "T2 ") == 0)
				name = name.substr(3);
			text(vg, pad, y + rowH * 0.78f, name, c, fs);
			std::string v = fieldText(f, m->core.eff.value[f]);
			text(vg, W - pad - (owner ? 16.f : 0.f), y + rowH * 0.78f, v, selRow ? SCREEN : (owner ? CYAN : AMBER), fs, NVG_ALIGN_RIGHT);
			if (owner) {
				// "C1" / "C2" badge: this row follows a CTRL knob
				float bx = W - pad - 13.f, by = y + 1.5f;
				nvgBeginPath(vg);
				nvgRoundedRect(vg, bx, by, 13.f, rowH - 3.f, 2.f);
				nvgFillColor(vg, CYAN);
				nvgFill(vg);
				text(vg, bx + 6.5f, y + rowH * 0.76f, string::f("C%d", owner), SCREEN, fs * 0.85f, NVG_ALIGN_CENTER);
			}
		}
		// scroll bar
		if (rows > shown) {
			float barH = (H - top - 2.f);
			float th = barH * shown / rows;
			float ty = top + barH * scrollTop / rows;
			nvgBeginPath(vg);
			nvgRect(vg, W - 2.2f, ty, 1.4f, th);
			nvgFillColor(vg, AMBER_DIM);
			nvgFill(vg);
		}
		if (m->page == PAGE_MUTATE)
			text(vg, pad, H - 3.f, string::f("Seed %08X", (unsigned)m->seed), CYAN, 8.f);
	}

	void drawLane(NVGcontext* vg, Metroplex* m, float W, float H, float pad) {
		const Core& c = m->core;
		int view = m->laneView;
		int steps = Metroplex::laneViewSteps(view);
		LaneInfo li = Metroplex::laneViewInfo(view);
		bool bipolar = li.min < 0.f;
		float top = LANE_TOP, bottom = H - LANE_BOTTOM;
		float colW = (W - 2 * pad) / steps;
		int playing = -1;
		if (view < NUM_LANES * NUM_TRACKS)
			playing = c.tracks[view / NUM_LANES].curStage;
		else
			playing = c.mods[view - NUM_LANES * NUM_TRACKS].pos;
		float zeroY = bipolar ? top + (bottom - top) * (li.max / (li.max - li.min)) : bottom;
		for (int i = 0; i < steps; i++) {
			float v = m->params[Metroplex::laneViewParam(view, i)].getValue();
			float a = (v - li.min) / (li.max - li.min);
			float y = bottom - a * (bottom - top);
			float x = pad + i * colW;
			bool sel = (i == m->selected);
			bool isDef = std::fabs(v - li.def) < 1e-4f;
			NVGcolor col = (i == playing) ? CYAN : (isDef ? AMBER_DIM : AMBER);
			nvgBeginPath(vg);
			float y0 = std::min(y, zeroY), y1 = std::max(y, zeroY);
			if (y1 - y0 < 1.f) {
				y0 -= 0.5f;
				y1 += 0.5f;
			}
			nvgRect(vg, x + 1.f, y0, colW - 2.f, y1 - y0);
			nvgFillColor(vg, col);
			nvgFill(vg);
			if (sel) {
				nvgBeginPath(vg);
				nvgRect(vg, x + 0.5f, top - 2.5f, colW - 1.f, 1.4f);
				nvgFillColor(vg, nvgRGB(0xff, 0xff, 0xff));
				nvgFill(vg);
			}
		}
		if (bipolar) {
			nvgBeginPath(vg);
			nvgMoveTo(vg, pad, zeroY);
			nvgLineTo(vg, W - pad, zeroY);
			nvgStrokeColor(vg, AMBER_DIM);
			nvgStrokeWidth(vg, 0.5f);
			nvgStroke(vg);
		}
		int sel = clamp(m->selected, 0, steps - 1);
		float v = m->params[Metroplex::laneViewParam(view, sel)].getValue();
		std::string vs;
		int lane = view < NUM_LANES * NUM_TRACKS ? view % NUM_LANES : -1;
		if (lane == L_RATCH) vs = string::f("x%d", (int)std::lround(v));
		else if (lane == L_PROB) vs = string::f("%d%%", (int)std::lround(v));
		else if (lane == L_ACCUM) vs = string::f("%+d deg", (int)std::lround(v));
		else if (lane == L_GLEN) vs = std::lround(v) == 0 ? "track" : std::lround(v) >= 100 ? "tie" : string::f("%d%%", (int)std::lround(v));
		else vs = string::f("%+.1f V", v);
		text(vg, pad, H - 3.f, string::f("%s %d: %s", view < NUM_LANES * NUM_TRACKS ? "Stage" : "Step", sel + 1, vs.c_str()), AMBER, 8.5f);
		text(vg, W - pad, H - 3.f, "LANE = next", AMBER_DIM, 7.5f, NVG_ALIGN_RIGHT);
	}

	void drawCtrl(NVGcontext* vg, Metroplex* m, int k, float W, float H, float pad) {
		int d = m->ctrlDest(k);
		const DestInfo& di = DESTS[d];
		float y = 17.f, rowH = 11.f;
		const char* names[2] = {"Destination", "Track"};
		std::string vals[2] = {di.name, TRACK_TARGET_NAMES[m->ctrlTrack(k)]};
		for (int r = 0; r < 2; r++) {
			bool sel = (m->selected == r);
			float yy = y + r * rowH;
			if (sel) {
				nvgBeginPath(vg);
				nvgRect(vg, pad - 2.f, yy, W - 2 * pad + 4.f, rowH);
				nvgFillColor(vg, AMBER);
				nvgFill(vg);
			}
			text(vg, pad, yy + 8.5f, names[r], sel ? SCREEN : AMBER, 9.f);
			text(vg, W - pad, yy + 8.5f, vals[r], sel ? SCREEN : AMBER, 9.f, NVG_ALIGN_RIGHT);
		}
		// help text
		nvgFontSize(vg, 7.f);
		nvgFillColor(vg, AMBER_DIM);
		nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
		nvgTextBox(vg, pad, y + 2 * rowH + 2.f, W - 2 * pad, di.help, NULL);
		// gauge
		float a = m->ctrlAmountNow(k);
		float gy = H - 10.f, gw = W - 2 * pad - 60.f;
		nvgBeginPath(vg);
		nvgRect(vg, pad, gy, gw, 5.f);
		nvgStrokeColor(vg, AMBER_DIM);
		nvgStrokeWidth(vg, 0.8f);
		nvgStroke(vg);
		nvgBeginPath(vg);
		if (di.kind == DEST_KIND_OFFSET || di.kind == DEST_KIND_MUTATE) {
			float mid = pad + gw / 2;
			float x = pad + gw * a;
			nvgRect(vg, std::min(mid, x), gy, std::fabs(x - mid), 5.f);
		}
		else {
			nvgRect(vg, pad, gy, gw * a, 5.f);
		}
		nvgFillColor(vg, CYAN);
		nvgFill(vg);
		text(vg, W - pad, gy + 5.f, m->ctrlReadout(k), CYAN, 9.f, NVG_ALIGN_RIGHT);
	}
};

// The DATA encoder: drag up/down to change the selected row, click for the next row.
struct Encoder : EditWidget {
	float angle = 0.f;

	void onDragMove(const DragMoveEvent& e) override {
		angle += -e.mouseDelta.y * 0.04f;
		EditWidget::onDragMove(e);
	}

	void onHoverScroll(const HoverScrollEvent& e) override {
		angle += (e.scrollDelta.y > 0.f ? 0.3f : -0.3f);
		EditWidget::onHoverScroll(e);
	}

	void draw(const DrawArgs& args) override {
		NVGcontext* vg = args.vg;
		float r = box.size.x / 2;
		Vec c(r, r);
		// knurled skirt
		nvgBeginPath(vg);
		nvgCircle(vg, c.x, c.y, r);
		nvgFillColor(vg, nvgRGB(0x14, 0x15, 0x18));
		nvgFill(vg);
		for (int i = 0; i < 24; i++) {
			float t = angle + i * (2 * M_PI / 24);
			nvgBeginPath(vg);
			nvgMoveTo(vg, c.x + std::cos(t) * r * 0.84f, c.y + std::sin(t) * r * 0.84f);
			nvgLineTo(vg, c.x + std::cos(t) * r * 0.98f, c.y + std::sin(t) * r * 0.98f);
			nvgStrokeColor(vg, nvgRGB(0x3a, 0x3d, 0x44));
			nvgStrokeWidth(vg, 1.f);
			nvgStroke(vg);
		}
		// cap
		nvgBeginPath(vg);
		nvgCircle(vg, c.x, c.y, r * 0.72f);
		NVGpaint p = nvgLinearGradient(vg, 0, 0, 0, 2 * r, nvgRGB(0x4a, 0x4e, 0x56), nvgRGB(0x22, 0x24, 0x28));
		nvgFillPaint(vg, p);
		nvgFill(vg);
		// dimple
		nvgBeginPath(vg);
		nvgCircle(vg, c.x + std::cos(angle - M_PI / 2) * r * 0.48f, c.y + std::sin(angle - M_PI / 2) * r * 0.48f, r * 0.08f);
		nvgFillColor(vg, AMBER);
		nvgFill(vg);
		OpaqueWidget::draw(args);
	}
};

// CTRL knobs: right-click to pick a destination.
struct CtrlKnob : RoundLargeBlackKnob {
	int k = 0;
	void appendContextMenu(ui::Menu* menu) override {
		Metroplex* m = dynamic_cast<Metroplex*>(module);
		if (!m)
			return;
		menu->addChild(new ui::MenuSeparator);
		EditWidget::appendDestMenu(menu, m, k);
		menu->addChild(createMenuItem("Centre knob (noon)", "", [=]() {
			m->paramQuantities[Metroplex::knobId(k)]->setValue(0.5f);
		}));
	}
};

// The gate button cycles Rest > Single > Multi > Hold and lights up in colour.
struct GateButton : VCVLightButton<MediumSimpleLight<RedGreenBlueLight>> {
	GateButton() {
		momentary = false;
		latch = true;  // looks the same whatever the value; the light shows the type
	}
};

using Toggle = VCVLightLatch<MediumSimpleLight<WhiteLight>>;

// Track 2's playing stage: a small pink light beside each stage number.
struct Track2Light : GrayModuleLightWidget {
	Track2Light() {
		addBaseColor(nvgRGB(0xe4, 0x6f, 0xc8));
	}
};

// A wider pitch slider, easier to grab. Sizes match res/make_panel.py.
struct WideSlider : app::SvgSlider {
	WideSlider() {
		setBackgroundSvg(Svg::load(asset::plugin(pluginInstance, "res/Slider.svg")));
		setHandleSvg(Svg::load(asset::plugin(pluginInstance, "res/SliderHandle.svg")));
		Vec bg = mm2px(Vec(9.6f, 26.0f));
		float hh = mm2px(4.6f);
		setHandlePosCentered(Vec(bg.x / 2, bg.y - hh / 2), Vec(bg.x / 2, hh / 2));
	}
};

// The playing-stage light: a bar across the handle.
struct HandleLight : RectangleLight<YellowLight> {
	HandleLight() {
		box.size = mm2px(Vec(7.2f, 0.9f));
	}
};

using PitchSlider = LightSlider<WideSlider, HandleLight>;

struct MetroplexWidget : ModuleWidget {
	MetroplexWidget(Metroplex* module) {
		using namespace layout;
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Metroplex.svg")));

		addChild(createWidget<ScrewBlack>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewBlack>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewBlack>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewBlack>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		Display* disp = createWidget<Display>(mm2px(Vec(DISP_X, DISP_Y)));
		disp->box.size = mm2px(Vec(DISP_W, DISP_H));
		disp->module = module;
		addChild(disp);

		Encoder* enc = createWidget<Encoder>(mm2px(Vec(ENC_X - ENC_SIZE / 2, ENC_Y - ENC_SIZE / 2)));
		enc->box.size = mm2px(Vec(ENC_SIZE, ENC_SIZE));
		enc->module = module;
		addChild(enc);

		for (int b = 0; b < NUM_PAGE_BUTTONS; b++) {
			Vec p = mm2px(Vec(PAGE_X[b % 3], PAGE_Y[b / 3]));
			addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(p, module,
				Metroplex::PAGE_PARAM + b, Metroplex::PAGE_LIGHT + b));
		}
		for (int k = 0; k < NUM_CTRLS; k++) {
			CtrlKnob* knob = createParamCentered<CtrlKnob>(mm2px(Vec(CTRL_X[k], CTRL_Y)), module, Metroplex::knobId(k));
			knob->k = k;
			addParam(knob);
			addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(CTRL_X[k] + CTRL_BTN_DX, CTRL_BTN_Y)),
				module, Metroplex::pageButtonId(k), Metroplex::CTRL_PAGE_LIGHT + k));
			addParam(createParamCentered<Trimpot>(mm2px(Vec(CTRL_X[k] + CTRL_ATT_DX, CTRL_BTN_Y)), module, Metroplex::attId(k)));
		}
		addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(ALL_PULSES_X, ALL_PULSES_Y)), module, Metroplex::ALL_PULSES_PARAM));
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<GreenLight>>>(mm2px(Vec(RUN_X, RUN_Y)), module,
			Metroplex::RUN_PARAM, Metroplex::RUN_LIGHT));
		addChild(createLightCentered<MediumLight<YellowLight>>(mm2px(Vec(RUN_X, CLK_LIGHT_Y)), module, Metroplex::CLOCK_LIGHT));

		for (int i = 0; i < NUM_STAGES; i++) {
			float x = STAGE_X0 + STAGE_DX * i;
			addParam(createLightParamCentered<PitchSlider>(mm2px(Vec(x, SLIDER_Y)), module,
				Metroplex::PITCH_PARAM + i, Metroplex::STAGE_LIGHT + i));
			addParam(createParamCentered<Trimpot>(mm2px(Vec(x, PULSE_Y)), module, Metroplex::PULSES_PARAM + i));
			addParam(createLightParamCentered<GateButton>(mm2px(Vec(x, GATE_Y)), module,
				Metroplex::GATE_PARAM + i, Metroplex::GATE_LIGHT + 3 * i));
			addParam(createLightParamCentered<Toggle>(mm2px(Vec(x, SLIDE_Y)), module,
				Metroplex::SLIDE_PARAM + i, Metroplex::SLIDE_LIGHT + i));
			addParam(createLightParamCentered<Toggle>(mm2px(Vec(x, MUT_Y)), module,
				Metroplex::MUTABLE_PARAM + i, Metroplex::MUTABLE_LIGHT + i));
			addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<RedLight>>>(mm2px(Vec(x, SKIP_Y)), module,
				Metroplex::SKIP_PARAM + i, Metroplex::SKIP_LIGHT + i));
		}

		int ins[10] = {Metroplex::CLOCK_INPUT, Metroplex::RESET_INPUT, Metroplex::RUN_INPUT, Metroplex::TRANSPOSE_INPUT,
			Metroplex::SEED_INPUT, Metroplex::SNAP_INPUT, Metroplex::CTRL_CV_INPUT + 0, Metroplex::CTRL_CV_INPUT + 1,
			Metroplex::CTRL34_CV_INPUT + 0, Metroplex::CTRL34_CV_INPUT + 1};
		for (int j = 0; j < 10; j++)
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(IN_X0 + IN_DX * j, JACK_Y)), module, ins[j]));
		// Mutate and snapshots
		addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(MUTATE_X, JACK_Y)), module, Metroplex::MUTATE_PARAM));
		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<YellowLight>>>(mm2px(Vec(SEED_X, JACK_Y)), module,
			Metroplex::NEW_SEED_PARAM, Metroplex::SEED_LIGHT));
		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<RedLight>>>(mm2px(Vec(SAVE_X, JACK_Y)), module,
			Metroplex::SAVE_PARAM, Metroplex::SAVE_LIGHT));
		for (int j = 0; j < NUM_SNAPSHOTS; j++)
			addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(mm2px(Vec(SNAP_X0 + SNAP_DX * j, JACK_Y)),
				module, Metroplex::SNAP_PARAM + j, Metroplex::SNAP_LIGHT + j));
		int outs[4] = {Metroplex::CLOCK_OUTPUT, Metroplex::EOC_OUTPUT, Metroplex::GATE_OUTPUT, Metroplex::PITCH_OUTPUT};
		for (int j = 0; j < 4; j++)
			addOutput(createOutputCentered<DarkPJ301MPort>(mm2px(Vec(OUT_X[j], JACK_Y)), module, outs[j]));

		// ---- 2.4.0 column
		for (int b = 0; b < NUM_PAGE2_BUTTONS; b++) {
			Vec p = mm2px(Vec(PAGE2_X[b % 3], PAGE2_Y[b / 3]));
			addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(p, module,
				Metroplex::PAGE2_PARAM + b, Metroplex::PAGE2_LIGHT + b));
		}
		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<BlueLight>>>(mm2px(Vec(LOOP_X, LOOP_Y)), module,
			Metroplex::LOOP_PARAM, Metroplex::LOOP_LIGHT));
		addInput(createInputCentered<PJ301MPort>(mm2px(Vec(LOOP_IN_X, LOOP_Y)), module, Metroplex::LOOP_INPUT));
		for (int i = 0; i < NUM_STAGES; i++)
			addChild(createLightCentered<SmallLight<Track2Light>>(mm2px(Vec(STAGE_X0 + STAGE_DX * i + STAGE2_DX, NUM_Y)), module,
				Metroplex::STAGE2_LIGHT + i));
		int outs2[4] = {Metroplex::PITCH2_OUTPUT, Metroplex::GATE2_OUTPUT, Metroplex::OUTA_OUTPUT, Metroplex::OUTB_OUTPUT};
		for (int j = 0; j < 4; j++)
			addOutput(createOutputCentered<DarkPJ301MPort>(mm2px(Vec(OUT2_X[j], JACK_Y)), module, outs2[j]));
	}

	void appendContextMenu(Menu* menu) override {
		Metroplex* m = dynamic_cast<Metroplex*>(module);
		if (!m)
			return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Settings"));
		const char* names[] = {"Clock", "Sequence", "Scale", "Slide", "Mutate"};
		for (int p = PAGE_CLOCK; p <= PAGE_MUTATE; p++) {
			int page = p;
			menu->addChild(createSubmenuItem(names[p - PAGE_CLOCK], "", [=](Menu* sub) {
				EditWidget::appendPageMenu(sub, m, page);
			}));
		}
		for (int b = 0; b < NUM_PAGE2_BUTTONS; b++) {
			int page = PAGE_TRACK2 + b;
			if (page == PAGE_LANE)
				continue;
			menu->addChild(createSubmenuItem(PAGE2_BUTTON_NAMES[b], "", [=](Menu* sub) {
				EditWidget::appendPageMenu(sub, m, page);
			}));
		}
		for (int k = 0; k < NUM_CTRLS; k++)
			EditWidget::appendDestMenu(menu, m, k);
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("New Mutate seed", "", [=]() { m->newSeed(); }));
		menu->addChild(createMenuItem("Copy track 1 settings to track 2", "", [=]() {
			const int* a = (const int*)&TRACK_FIELDS[0];
			const int* b = (const int*)&TRACK_FIELDS[1];
			for (int i = 0; i < (int)(sizeof(TrackFields) / sizeof(int)); i++)
				m->paramQuantities[Metroplex::fieldParamId(b[i])]->setValue(m->params[Metroplex::fieldParamId(a[i])].getValue());
			for (int l = 0; l < NUM_LANES; l++)
				for (int i = 0; i < NUM_STAGES; i++)
					m->paramQuantities[Metroplex::laneParamId(1, l, i)]->setValue(m->params[Metroplex::laneParamId(0, l, i)].getValue());
		}));
		menu->addChild(createMenuItem("Clear all snapshots", "", [=]() {
			for (int j = 0; j < NUM_SNAPSHOTS; j++)
				m->snapshots[j] = Snapshot();
		}));
		menu->addChild(createMenuItem("Randomise pitches", "", [=]() {
			for (int i = 0; i < NUM_STAGES; i++)
				m->paramQuantities[Metroplex::PITCH_PARAM + i]->setValue(random::uniform());
		}));
	}
};

Model* modelMetroplex = createModel<Metroplex, MetroplexWidget>("Metroplex");
