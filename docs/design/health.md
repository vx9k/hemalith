# Health

How the body should work: a real one, organ by organ, whose failures
chain the way they do in life, balanced so the game stays playable
(planned 2026-11-23, issue #122, which holds the full list in §1–§16).

What is done and what is next lives in [TODO.md](../../TODO.md); this
page holds the reasoning and the detail.

## Where it stands

`src/health/health.c` is a lumped model: no hit points, injuries change
tissues and organs, and the vitals come out of the model. Stage 1 is in
(#124): the circulation is a pulsing four-chamber heart and vessel
circuit (`circulation.c`), fired by conduction timing (`conduction.c`)
and held by a delayed baroreflex (`autonomic.c`), so blood pressure
builds over tens of seconds of running instead of jumping, and the
monitor traces are the circuit's own pressures. Each body draws its own
constitution, including its fastest heart rate (185–215 bpm).

Death is the brain's (2026-11-29): a stopped heart, cold, heat and
hunger kill by starving it, at the pace of its metabolism (a Q10 of
2.3, so a cold brain lasts far longer), and no timer calls an arrest.
Untreated VF ends after about five minutes at 37 °C. The one line of its
own is bleeding out, below half the body's own volume, since the game has
no transfusion. A dying player (unresponsive, with the heart stopped or
the brain failing) can hold Space for five seconds to give up; nothing
forces it.

An electric shock (`health_electrocute`, #189) passes a current through
a path of the body: the impedance of the skin and tissue (a body's own
draw), the share of it through the heart by path, a chance of VF from a
threshold fitted to open literature when the shock spans the beat's
vulnerable moment, tetany of the grip and the chest above the let-go
current, and Joule burns at each contact through the usual burn
integral. A lightning-class impulse instead stops the heart in asystole
that restarts by itself within a minute and holds breathing off for
minutes, so that apnoea without help ends in a hypoxic arrest. IEC
60479-1 itself was not available: the numbers approximate its curves
from open papers (`CREDITS.md`). Still open: the muscle damage along
the current's path, which waits for the muscles' energy model (B3).

The defibrillator vest also paces (#189): on PACE its pads send a pulse
whenever no ventricular beat has come for the set interval, and a pulse
past the body's capture threshold (`pacer.c`) fires the ventricles as a
wide beat. That carries a complete heart block at the chosen rate. Every
pulse twitches the chest and hurts, and nothing captures in VF or
asystole.

About one rib-torn lung in five tears into a flap that lets air into the
chest and none back out (#189). Each breath then takes the lung further
down, to half of what the lungs do, and after that raises the pressure
in the chest by about 1 mmHg per resting minute of breathing, faster for
a body breathing hard. The pressure squeezes the heart's filling and the
other lung. As in patients who breathe on their own, distress and falling
oxygen come first: the neck veins fill past 6 mmHg, the windpipe is
pushed aside past 15, and the pressure falls only late. Untreated, the
heart stops after about twenty minutes. A needle through the chest wall
(V in the panel) vents it within seconds, unless it misses (about a
third of chests are thicker than the needle is long). Into a sound chest
it lets air in.

A hole in the right ventricle, from a deep cut over the heart (about one
in four) or a blow hard enough to bruise it, bleeds into the pericardial
sac as hard as the ventricle squeezes. The sac is slack for about the
first 150 mL and stiff after that. Around 250-300 mL the heart can't
fill: the neck veins fill, the heart sounds go muffled, and the pressure
falls with a narrow pulse. Untreated, the heart stops after about half an
hour. A small hole clots before that. The needle (V) on the belly, under
the breastbone, draws 80-150 mL and brings the pressure straight back,
but a hole still bleeding fills the sac again. One blind tap in five
misses, and on an empty sac one in five nicks the heart.

A heart attack shuts one coronary artery (`infarct.c`): the LAD feeds
45% of the left ventricle (the front wall and septum), the RCA 30% (the
bottom wall, most of the right ventricle and, in most hearts, the AV
node) and the circumflex 25% (the side wall). The shut territory stops
squeezing at once. After twenty minutes it starts dying from the inside
out (Reimer's wavefront: 38% at 40 minutes, 71% at six hours), and what
has died is scar for good. The ST segment rises in the leads facing the
wall and falls opposite: II, III and aVF for the RCA, V1-V4 for the LAD,
I, aVL, V5 and V6 for the circumflex. The monitor shows lead II, and
`health_st_leads` gives all twelve. The pain is crushing, down the left
arm and to the jaw, or into the upper belly for the bottom wall. VF
strikes about one in ten in the first hour, and the RCA's node often
slows or blocks. Without a hospital, the artery only opens again when
the body dissolves the clot itself, about one in eight by four hours.
The opened muscle is stunned and recovers over hours. A hard blow to the
chest can tear the LAD shut. The debug menu has one of each.

With the vest on and its knob on, Q in the panel prints a twelve-lead
ECG (`ecg12.c`). It shows one representative beat per lead, as monitors
print them, built from each lead's normal P, QRS and T (lead II's tall
R, aVR all negative, the R growing from V1 to V5), plus what disease
adds: the ST offset from the J point, a deep Q and a smaller R over dead
wall (as the wall dies through, over hours), a T turned over in the
hours after the artery opens, and a wide QRS for a ventricular beat. The
lead II rhythm strip runs under them. The machine's reading names the
wall of an acute infarct from ST elevation in two neighbouring leads, or
an old one from Q waves. The header carries troponin T: damage to heart
muscle from any cause spills it into the tissue fluid, and the lymph
carries it to the blood, so the level passes 14 ng/L about an hour
after an infarct, reaches hundreds within hours and clears over days.

A leg's deep veins clot where blood stands still, the wall is injured
or the blood is thick (Virchow's triad). In the game those are a broken
leg, hours without walking and dehydration (`vte.c`; rates per game
hour). About half of broken legs clot within a week. A clot grows while
its cause lasts and throws pieces, three times as often while the calf
muscles pump. Most pieces are small, and about one in ten from a full
clot blocks more than half of the lungs' arteries.

In the circuit the blocked share raises the pulmonary resistance
(`pulm_block`): hardly at all up to a third, steeply past half. The
right ventricle pushes harder, and past a systolic of about 30–48 mmHg
it starves (`rv_isch`) and weakens. That lowers the pressure that feeds
it, the spiral of a massive embolism, ending in PEA once the heart runs
empty. The blocked lung adds V/Q mismatch (oxygen falls) and dead space
(end-tidal CO2 falls), and the breathing quickens. The twelve-lead
shows the strain as S1 Q3 T3, with T inverted in V1 to V3, and a
starved right ventricle leaks troponin. The body clears the lungs' clot
over about five game days.

A pressure past 180 mmHg can tear the aorta's lining (`aorta.c`): type
A in the ascending aorta (62%, IRAD), type B past the arm arteries. The
tear spreads along the wall over minutes, faster at a higher pressure.
Its flap narrows one arm's artery in 40% of type A and 15% of type B,
and that arm's pressure reads up to 40% lower (`health_arm_bp`, shown
on both arms' status lines). A type B raises the kidneys' and gut's
bed resistances, a type A the brain's a little, and a type A can shut
the RCA as it starts.

The wall bursts at about 1% an hour at an ordinary pressure, matching
the untreated course (Hirst, Johns and Kime: a fifth dead in a day,
over a third in two). That is 0.3× at a low pressure and 1.5× at a high
one, and a fifth of that once the wall has scarred for two days. A
burst type A goes into the pericardium in 70% of cases (the tamponade
leak at its fullest, fatal within a minute), otherwise into the chest
(1.5 L/min). Treatment that lowers the pressure waits for the drug
engine. Until then, rest and painkillers are what the player has.

Shivering (`shiver`, W) is the cold drive capped at 400 W, times
ramp(core, 31.5, 33.5), and zero out cold. `health_shivering` maps
40–300 W onto 0..1. It feeds the senses' tremor (the view model shakes)
and the figure (`avatar_anim.shiver`): a hunch, forearms across the
chest, and 8–11 Hz shakes out of step across joints. Other players see
it through the `F_SHIVER` avatar flag, set above 0.3. Spent muscles
(W′ under 30%) add up to 0.6 of tremor.

Fainting on getting up:

- **Trigger.** `upright_s` counts seconds on the feet since the legs
  were last raised: lying, sitting or a crouch. It starts at 600, so
  new bodies count as long upright. For the first 60 s, a brain short of
  oxygen (`brain_o2` under 0.85) feeds a summed hazard,
  0.6·ramp(0.85 − b, 0, 0.2) per second, which sets off the vasovagal
  faint (`start_faint`).
- **What results.** A healthy rise dips the MAP to about 83 and never
  faints. After 18% blood loss, or with a core of 38.8 °C in 42 °C air,
  the brain's oxygen falls to about 0.3 and the body goes down 15–30 s
  after rising.
- **Coming round.** While the reflex's vagal tone stays above 0.08,
  consciousness is held below 0.3. Flat, a faint lasts about 12 s.
- **Getting up is not a timer.** A body that came round stays down
  `down` seconds (`DOWN_S`, 25, the last `SIT_S` of them sitting), but
  that clock only runs while the brain is not losing ground: `brain_o2`
  at or above `brain_ref` × `STAND_MARGIN` (0.98), where `brain_ref` is
  a 20 s lag of the delivery itself. A body holding its own dips below
  its own reference only in passing — a few per cent at the beat, at
  worst about a twentieth where the circulation swings slowly, as a
  failing heart's does — so the margin only delays it: knocked out, it
  is up in about a minute, or two and a half with a damaged lung or a
  failing heart. A body still bleeding never stops losing ground and so
  stays where it fell. Before this it rose on the timer whatever its
  blood volume, lost its pressure as the column of blood came back,
  went down again, and cycled that way until it died. The haze of
  surfacing has its own clock, `woke_s`, since it measures time since
  coming round rather than fitness to stand.
- **View.** Tunnel vision also follows the brain's oxygen:
  ramp(0.82 − b, 0, 0.2).

Spinal cord injury (`spine_level`, `spine_complete`, `spine_shock`) is a
neurological level from C1 to S5 and whether the lesion is complete. The
muscles below it lose their voluntary drive by myotome: a C5 lesion leaves
the arms at 0.40 and the legs at 0, T4 leaves the arms at 1 and the legs at
0, and L2 leaves the legs at 0.35. An incomplete lesion keeps 35% of the
pathways plus 65% of the level's strength. `health_get_limits` scales
walking by the legs' strength, so a complete thoracic lesion stops it
outright, and `can_act` needs at least 0.30 in an arm; the ragdoll's
`muscle_cmd.strength` uses the same numbers when a struck body reacts.
A complete lesion at T6 or above also cuts the sympathetic outflow:
`spine_shock` starts at 1 (0.55 incomplete), silences most of `fs` in
`autonomic.c`, adds vagal tone and venous pooling, and lowers every bed's
resistance but the brain's. It eases with a six-game-hour time constant to
a floor of 0.25, the chronic orthostatic intolerance of a high injury.
The level and completeness are permanent; no treatment restores the cord.
`--hurt spine` is a complete C5 lesion, `spine-t` T4, `spine-l` L2. A fall
from about 16 m or a very heavy blow to the head, chest or abdomen causes
one directly.

Valve disease: `valve[CV_*]`, 0..1, for aortic and mitral stenosis and
regurgitation. A stenosed valve passes the lesser of its healthy linear
flow and the Gorlin orifice flow, 44.3 (aortic) or 37.7 (mitral) times
the area times √ΔP. The area is 3.5 or 5 cm² times (1 − s), so s 0.8 is
severe. A leaking valve passes Gorlin flow backward through 0.5 cm²
(aortic) or 1 cm² (mitral) times s. Healthy valves (s 0) take the old
code path exactly.

At s 0.8, compared with a healthy heart:

- **AS:** the LV peaks 25+ mmHg over the aorta at rest and 50+ running, and the run's CO falls.
- **AR:** 142/51 against 116/81, with EDV +65 mL.
- **MS:** `ppv` is 9.8 at rest and 43 running.
- **MR:** EDV +50 mL, and `ppv` +5 at rest.

Two other conditions cause valve lesions:

- Half of type A tears give AR 0.5.
- An RCA or LCx infarct's dead wall gives MR up to 0.6 (the posteromedial papillary muscle).

Any left-heart disease lets `ppv` past 12 mmHg wet the lungs. The
murmurs are sounds and wait on `docs/design/sound.md` (#110).

The heart view (`heart_view.c`, #189) draws the simulated heart as a
frontal cutaway whenever the heart has stopped (beside the alarm while
awake) and whenever the player is out cold. The right and left blood
spaces are continuous through their atrioventricular valves, and their
areas follow the mean of each side's atrial and ventricular volumes; the
four valves open with the flow over the last step (`cv.q_tv`, `q_pv`,
`q_mv`, `q_ao`); the conduction system lights
from `cond`'s activation times; VF shimmers with `vf_coarse`;
compressions squeeze with the device's phase and depth; and ischaemia,
stun and scar tint the wall. It is quads in the `ui` batch, so it costs
the renderer nothing and its geometry is tested headless. The chamber
and rhythm labels show until the help level of the resuscitation guide
(step 5) exists.

Heart failure (`hf`, 0..1) scales LV Emax by 1 − 0.5·hf. A dead wall
remodels toward 1.2·share·dead at 1% of the gap per game hour. The
volume the kidneys defend in `account_blood` grows by 20%·hf, and they
fill it at the plasma refill rate. `ppv`, the pulmonary venous pressure
smoothed over 20 s, drives breathlessness (up to 10 more breaths a
minute between 10 and 20 mmHg). Past 12 mmHg, which is about 17 in a
real chest (this model runs about 5 mmHg low there), lung water rises
at 0.03 L per mmHg per game hour against the lymph's 0.04 L per game
hour.

At hf 0.75 with the volume held, `ppv` is about 11 mmHg upright, 15
lying flat and 18 walking. Lying flat wets the lungs over game hours,
and sitting up clears them. Healthy bodies (hf 0) never seep.

Training (`fitness`, 0..1) builds at 0.1·ramp(ex, 0.45, 0.8)·(1−f)
per game hour and fades at 0.002·f per game hour, a half-life of about
two weeks. `ex` is the exertion relative to the current ceiling, so a
fixed pace gives less as fitness rises. Full fitness slows the
intrinsic resting cycle by a fifth (`ans.t0`), raises left-ventricular
Emax by a fifth, and raises VO2max and critical power by 15%
(`aero_gain`). At rest the pulse goes from 72 to 59 bpm and the stroke
volume from 58 to 67 mL.

Potassium and magnesium fall with diarrhoea (0.05 and 0.008 mmol/L
per game hour), vomiting (0.15 mmol/L of potassium each time) and drink
(magnesium through the kidneys). A meal restores them over hours, and
the kidneys clear an injection's extra magnesium. Low levels stretch
the action potential (`qt_stretch`: up to +35% for potassium and +15%
for magnesium). The QTc (Bazett) is about 400 ms at normal levels and
about 540 ms at 2.5 and 0.35 mmol/L.

Past 500 ms, torsades de pointes becomes possible: a summed hazard,
quadratic in how far the QTc is past 500 ms. It is modelled as
pulseless VT with a `tdp` flag, so the arrest, the AED and the shock
need nothing new. The trace's complexes swell, shrink and flip about
the baseline, and the heart's status reads TORSADES. An episode ends by
itself at 1/12 per second, or decays to VF at 1/90 per second, and
recurs while the QT stays long.

Magnesium (2 g; `mg_given` lasts 8 game hours) cuts the onset hazard
tenfold and makes an episode end five times faster. A body in arrest
can't inject itself, so for the player it is prevention.

Rare onsets (a leg clot, a tear, torsades) sum their hazard over time until it
passes an exponential threshold drawn from the body's seed, rather
than drawing every step. A body that never becomes at risk keeps
exactly the random stream it had, so seeded tests and replays don't
shift when a new rare event is added.

Creative and spectator freeze the body as it was: no step, no falls,
no creatures hunting it, until a mode with a body resumes it where it
stood. Adrenaline speeds the heart only into the headroom left below
its top rate, so a fright on a run adds about 20 bpm rather than
pinning the maximum. A vessel drained below its unstressed volume
flattens instead of sucking (#125): its pressure levels off a tuned
2 mmHg below the pressure around it, and its resistance grows as its
section shrinks, so a collapsed vena cava chokes the return. That is
not only a drained circuit's: standing at rest the vena cava already
sits at about 0.94 of its unstressed volume, so it passes about an
eighth less on every beat, which the reflex absorbs (the resting
pressure is unchanged). Lying down, no vessel gets that empty before
class IV, and the classes are unchanged.
Standing, the collapse is not what empties the heart after a fifth of
the blood is gone: the gut's veins sit 20 cm below it with nothing
around them, so they must hold about 16 mmHg (half a litre more) to
send blood up, and once the bleeding leaves too little for that the
vena cava drains back down and the output stops. A real abdomen's
contents press on those veins with their own column (about 20 mmHg
at the bladder standing, Cobb et al. 2005), which the circuit doesn't
have yet; adding it removes the cliff but takes away most of the
standing pooling the faint, the head rush and the exercise checks are
tuned on, so it waits for a decision.

## Clocks

Two clocks run the body and the world. **Real time** is the player's:
anything they feel from moment to moment, or act against within
seconds, runs at the speed it does in life. The **survival clock**
(`HEALTH_CLOCK`, 24× real time, so a day is an hour of play) runs
what takes hours or days in life, so that it happens within a session
(the maintainer's choice, 2026-11-24). A step's `dt` is real seconds;
`gh` is the survival-clock hours in it.

| Process | Clock | Why |
|---|---|---|
| Heartbeat, circulation, baroreflex | real | felt beat by beat |
| Breathing, O₂ and CO₂, drowning | real | held breath is seconds |
| Bleeding flow and clotting | real | a wound is pressed within seconds |
| Plasma refill | survival, capped at 0.25 mL/kg/min real | hours in life; the cap keeps the capillaries' real limit so an open artery still empties the body |
| Fainting, consciousness, the brain's oxygen | real | |
| Spinal cord injury and neurogenic shock | real for the lesion; neurogenic shock eases on the game clock | |
| Getting used to the sight of blood | real, 25 s | a reflex of the moment |
| Fear, adrenaline, pain | real | |
| Stamina | real | |
| Heat exchange of skin and core, evaporative cooling | real | the chill is felt at once |
| Wet clothes drying | survival | an hour in life by a fire; drying in real time would leave the player wet for a whole session |
| Fever rise | survival | hours in life |
| Digestion, thirst, hunger, insensible water loss | survival | |
| Red-cell regrowth | survival | weeks in life |
| Wound healing, infection, sepsis | survival | days in life |
| Fractures, burns deepening and leaking, crush muscle death | survival | |
| Organ recovery | survival | |
| Morphine, alcohol, painkillers, antibiotics | survival | absorbed and cleared over hours |
| Day and sun | survival | a day is an hour |
| An electric shock's current, its jolt, tetany and the arrest it starts | real | milliseconds to seconds, felt as it happens |
| Burns from a current at the contacts, and their later progression | real for the heating (a second or two); survival for what follows | the skin heats in the shock itself; the burn then deepens and heals as any other |
| Fire fuel, the heat field, melting, freezing, catching fire | survival | `thermo.c` steps the world's heat in survival-clock seconds |

Before #125 the clock ran at 72× (a 20-minute day), and the
habituation to blood ran on it by mistake: 0.5 survival hours, which
was 25 real seconds only at that speed.

## Principles (the maintainer's, 2026-11-23)

- **As little synthetic behaviour as possible.** Prefer a mechanism that
  produces an effect over a rule that states it. Pressures, pulses and
  waveforms should come from simulated chambers, valves and vessels.
- **Unpredictable the way bodies are**:
  - every body differs (constitution drawn from the seed within real
    population ranges);
  - natural variation emerges from the model (beat-to-beat changes,
    breathing-linked heart-rate swings, slow pressure waves) instead of
    being added as noise on outputs;
  - outcomes are chancy at **real-world odds**: practically never in a
    healthy body, climbing steeply and realistically with real risk
    (a damaged heart, potassium, cold, drugs).
- **Real time constants.** Fast responses use published kinetics.
  Difficulty scales severity and speed, never which mechanisms exist.
- **No vitals on the HUD.** The player learns their state from the body
  (heartbeat, breathing, vision, voice) and reads numbers only from
  devices: a pulse check, a cuff, an oximeter, the defibrillator's
  monitor. The F3 debug panel keeps every number.
- **The inner voice speaks only for serious or new sensations, and only
  as feelings.** "My heart's fluttering", "everything's going grey";
  never "my blood pressure is low" or "I'm in shock". Hidden states stay
  silent until they cause a feeling. Mild states show only as body cues.
- **The player only**, for now. Mobs keep their simple health until the
  animals work; the model is written so a reduced copy can run them.
- Deterministic as ever: fixed 60 Hz step, seeded randomness, exact
  replay.

## Order

As in #122 §12, one stage at a time:

1. **Cardiovascular core** (below, in full).
2. Gas exchange and acid–base: PaO2, PaCO2, lactate, pH.
3. Consciousness levels and the screen effects that replace the black
   screen.
4. The rhythm engine with every arrhythmia, then the new defibrillator
   (now the vest, and resuscitation: [resuscitation.md](resuscitation.md)).
5. Kidneys, liver and gut, with glycogen, food and hydration. The
   quantities come first and the illnesses push them afterwards, so
   nothing has to be faked twice: see **Stage 5** below.
6. Drugs on the new physiology.
7. Illnesses.
8. The automatic life-support unit.
9. A balance pass with play-testing.

Then the voxel body (§14) and the §15/§16 additions. §13 waits for full
multiplayer. Postures (sitting, crawling, lying down, a realistic
crouch) are their own series, issue #123; until it lands the
circulation takes posture from crouching.

## Stage 1: the cardiovascular core

The maintainer chose (2026-11-23) a pulsatile model with four chambers
over a ventricles-only one (atrial rhythms and blocks would then need
hand-made effects again) and over embedding the Pulse engine (C++, a
large dependency, not built for exact replay). It lands as **one pull
request**.

### The circuit

A lumped (0-D) circuit of elastic compartments, in the line of Guyton,
Heldt et al. (2002) and Ursino (1998). Each compartment holds a blood
volume V; its pressure is `(V - V0) / C` plus the pressure outside it
(chest or abdomen). Flow between neighbours is pressure difference over
resistance, with a hydrostatic term `rho g dh` from each segment's height
above the heart.

- **Heart**: right and left atria and ventricles, inside a pericardium
  whose pressure rises steeply with total heart volume and any blood in
  the sac (so the two sides interact, and tamponade happens there).
- **Pulmonary**: arteries, and veins with capillaries.
- **Systemic arteries**: the thoracic aorta, the abdominal aorta.
- **Beds**, each an arterial resistance into a venous compartment:
  brain, upper body (arms, skin), splanchnic (gut, liver), kidneys, legs
  (the exercising muscle). Plus a coronary path from the aortic root to
  the right atrium, so coronary flow (mostly in diastole) is computed,
  not estimated.
- **Veins**: the abdominal vena cava; the thoracic great veins into the
  right atrium.
- **Valves**: the four heart valves close against back-flow and open
  with pressure (ideal diodes with a small resistance, or Mynard et al.
  2012's valve dynamics if diodes prove too stiff). Leg veins have venous
  valves.
- **External pressures**: intrathoracic pressure from breathing
  (around -4 to -8 mmHg on a breath in) acts on everything in the chest;
  straining against a closed throat (Valsalva) raises chest and
  abdominal pressure. A pneumothorax later raises it on its side.
- **Gravity**: each segment's height comes from posture (standing,
  crouched; lying later via #123). Standing pools blood in the legs and
  splanchnic veins.
- **Muscle pump**: walking and running squeeze the leg veins with each
  stride (an external pressure pulse at the step cadence). With the
  venous valves this pumps blood back up by itself.

Blood is the circuit's volume: the sum of the compartments is the blood
volume, and red cells and plasma are tracked so haemoglobin dilutes as
plasma refills.

### The heart's pump and its timing

- Each chamber's elastance varies over its own cycle (Sagawa's
  time-varying elastance, shaped by Stergiopulos et al. 1996's double
  Hill function): stiff in systole, compliant in diastole. Frank–Starling
  and the pressure–volume loop come out of this. Contractility (peak
  elastance) is set by heart function, sympathetic tone and adrenaline.
  Systole shortens less than diastole as the rate rises, so filling time
  falls at high rates.
- **Conduction timing** fires the chambers: an SA node whose rate the
  autonomic nerves set, atrial activation, an AV-node delay that
  sympathetic tone shortens and vagal tone lengthens, refractory
  periods, then ventricular activation. A slow ventricular escape
  pacemaker fires if no conducted beat arrives. This is the skeleton
  stage 4 grows every arrhythmia on. In stage 1 today's rhythms map onto
  it: AF means no atrial contraction and an irregular conducted rate; VT
  is a fast ventricular focus; VF is uncoordinated activation (no
  effective elastance rise); complete block cuts AV conduction and lets
  the escape rhythm run; PEA is electrical activity with no effective
  contraction; asystole is nothing. Ectopic beats come from a stochastic
  focus whose rate follows irritability, at real base rates: occasional
  in a healthy heart, frequent in a stressed one.
- **The monitor traces become real**: the ECG is drawn from the actual
  activation events (a P wave when the atria fire, QRS when the
  ventricles do); the arterial trace is the simulated arterial pressure;
  the pleth follows finger (upper-body) arterial flow; a pulse at the
  finger exists only if pressure gets there.

### Control

- **The baroreflex** follows Ursino (1998): carotid-sinus pressure
  (aortic pressure minus the column up to the neck) sets an afferent
  firing rate through a sigmoid with rate sensitivity. Efferent
  sympathetic and vagal activity act on each effector after a pure delay
  and through a first-order lag: heart period (vagal ~0.2 s delay,
  sympathetic ~2 s), contractility, each bed's resistance, and venous
  unstressed volume (slowest, tens of seconds). Low-pressure receptors
  in the atria add sympathetic tone early in blood loss. The values are
  Ursino's, scaled to this body.
- **Chemoreflex**: low oxygen and high CO2 (from today's gas model until
  stage 2) drive sympathetic tone.
- **Adrenaline**: today's plasma model (`catechol`, 2–3 min half-life)
  stays and acts on the same effectors. Release now follows sympathetic
  drive (blood loss, exercise, pain, fear, low sugar) instead of separate
  rules.
- **Exercise** follows Magosso and Ursino (2002) and Fresiello et al.
  (2016). Central command rises within seconds of the effort, withdraws
  vagal tone (the fast first heart-rate rise) and resets the
  baroreflex. Muscle beds widen with local metabolic demand over tens of
  seconds. The muscle metaboreflex adds sympathetic tone as metabolites
  build. Together, heart rate jumps a little in the first seconds, then
  climbs over one to two minutes. Blood pressure rises gradually, then
  eases back over minutes after stopping. **The jump is gone because
  nothing is wired straight to demand any more.**
- **The vasovagal reflex** and the diving reflex become vagal surges and
  sympathetic withdrawal in the same framework.
- **Natural variation** comes from the loops themselves. Vagal outflow is
  gated by breathing (the heart speeds on a breath in), and chest
  pressure swings venous return. Small band-limited fluctuations in
  sympathetic outflow (seeded) ring through the baroreflex's delay into
  slow ~0.1 Hz pressure waves (Mayer waves, Julien 2006). Today's
  `wander()` noise on heart rate and pressure goes.
- **Bleeding becomes pressure-driven.** A wound drains the compartment
  it opens (an arm artery the upper-body bed, the abdomen the splanchnic
  one) through a wound resistance, so bleeding slows as pressure falls,
  as it does in life. Clotting, dressings and tourniquets act on that
  resistance. Plasma refills from the tissues over hours (Starling
  forces), which dilutes haemoglobin. The refill runs on the survival
  clock (`HEALTH_CLOCK`), like thirst and healing, so most of it happens
  within real minutes to an hour of play. The fast responses stay in
  real time (the maintainer's choice, 2026-11-23).
- **Straining** (Valsalva) comes from what the player already does, not
  a new control: hard block-breaking, pushing against a weight that
  crushes the body, and exertion while holding the breath under water.
  A `health_env` field carries it from `survival.c`. Lifting and pushing
  heavy things join when items and machines exist.

### Every body differs

`health_baseline` grows from today's six numbers to the circulation's
real spread, each drawn from the seed within healthy adult ranges:
- heart size and contractility;
- arterial stiffness;
- blood volume per kilogram;
- baroreflex gain;
- resting vagal tone (resting heart rate);
- venous tone;
- the size of the sympathetic fluctuations;
- fitness (VO2max, critical power).

`health_init` keeps the population mean, so reference tests stay exact.

### What the player feels (no numbers)

- **A heartbeat you hear and feel**, timed to the real ventricular
  beats. It is heard when the heart pounds (hard effort, fear, a big
  stroke) or in silence, and felt as a faint pulse in the view and
  hands. A skipped or early beat is felt as one. It uses the existing
  heartbeat sound; the sound overhaul (#110) remakes the sound itself
  later, not this timing.
- **Vision**: a faint pulse at the edge of vision on a pounding heart.
  Greying and dimming as brain blood flow (the brain bed's real flow)
  falls: a head rush on standing up, worse dehydrated or after blood
  loss. Crouching or lying helps. Straining then letting go greys the
  view for a moment. Standing still long in heat makes you
  light-headed. These extend the post pass `health_senses` already
  drives, with its Vulkan 1.2 fallback.
- **The inner voice rebalance** (principles above) covers all of
  `thoughts.c`, not only the heart and faint lines, and lands in this
  pull request because the new circulation changes when those lines
  trigger.
  - Mild lines go.
  - Lines that name hidden causes are rewritten as feelings.
  - Mild hunger, thirst and tiredness keep one line the first time they
    appear (the "new" rule), so they keep a cue until body cues for them
    exist.

### What stays for later stages

Gas exchange keeps today's model, now fed real cardiac output and
pulmonary flow (stage 2). Consciousness keeps its three levels but reads
brain-bed flow until stage 3 replaces them with a continuous scale. The defibrillator stays as it is (stage 4).
Kidneys, the renin–angiotensin system and ADH come with stage 5;
stage 1's slow volume control is only the plasma refill.

### Limits

- **Cost**: the circuit runs at a fixed sub-step (about 1 ms) inside the
  60 Hz tick, within ~50 µs a tick for one body on the baseline machine.
- **Determinism**: a fixed sub-step count per tick, seeded noise from
  `vrng`, exact-replay tests.
- **Networking**: clients don't run `health_step`; they show what the
  authority sends. The table gains what a client displays:
  - the vitals;
  - the monitor traces, as today;
  - the time of each ventricular beat, so a client's heartbeat and
    vision pulse land on the real beats.

  The baroreflex's delay lines and the compartment volumes stay on the
  authority. All of it fits within `HEALTH_NET_MAX`
  (docs/design/multiplayer.md, "until then").

### Checks

Unit tests, each deterministic:
- **Rest**: values in normal ranges.
  - heart rate 55–85
  - blood pressure about 120/80, MAP 85–100
  - cardiac output 4.5–6 L/min, stroke volume 60–100 mL
  - left ventricular end-diastolic volume 110–150 mL, ejection fraction
    55–70 %
  - central venous pressure 2–8 mmHg, pulmonary artery pressure about
    25/10
  - coronary flow mostly in diastole
- **Running starts**: no blood pressure jump. Systolic changes by under
  10 mmHg in the first second. Heart rate rises fast in the first ~10 s,
  then slowly. Systolic is 160–190 after a minute or two of hard
  running. Recovery after stopping takes minutes, not seconds.
- **Blood loss classes**: I–IV produce the textbook compensation in
  order. Heart rate rises first and pulse pressure narrows; pressure
  holds until about 30 % is lost.
- **Bleeding slows as pressure falls**: the same wound drains less once
  the body is hypotensive.
- **Standing up after crouching**: a brief dip in brain flow that the
  baroreflex corrects within seconds. It is deeper and longer after
  blood loss or dehydration.
- **Valsalva**: the four classic phases of pressure and heart rate.
- **Breathing**: heart rate swings with breathing (respiratory sinus
  arrhythmia), and pressure shows ~0.1 Hz waves in a varied body.
- **Today's rhythms**: each still has its effect. AF lowers output by
  losing the atrial kick, and complete block runs at the escape rate.
- **Exact replay**; and the existing health tests still pass, with
  numbers updated only where the old ones were the formula's artefacts.

By running the game:
- the F3 health panel with the new values and a left ventricular
  pressure–volume loop;
- screenshots of rest, a sprint and a head rush;
- `--validate` at the default API and `HM_VK_API=1.2` for the post-pass
  change.

## Stage 5: the chemistry the organs work through

`chem.c` holds the numbers every illness of the kidneys, the liver and
the gut acts on. Each is a real quantity in its own unit, and none is a
score. They are integrated a second at a time rather than every frame:
creatinine moves so slowly that a single 60 Hz step changes it by less
than the last bit of the float holding it, and the whole change would
round away (the body's water has the same trouble with a step's sweat).

- **Glucose**, mmol/L. The liver holds it near 5 out of its glycogen,
  and from fat once that is gone, which leaves a starving body at about
  3.75: weak, not unconscious. The liver has great reserve, so losing
  half of one costs nothing and only a liver nearly gone lets the sugar
  fall. The brain keeps almost no sugar by it, so the blood's glucose is
  what it has: confused in the threes, out below about 1.5. Work past
  resting pulls it down, measured against that same body's resting burn
  so the world's clock speed does not enter into it.
- **Bicarbonate**, mmol/L, with PaCO2 the other half of the acid–base
  balance; the pH follows by Henderson–Hasselbalch, 24 against 40 mmHg
  giving 7.40. Lactate eats the base as it rises and the kidneys take
  hours to make it back, and kidneys that have failed hold on to the
  day's own acid as well, which is the other half of a renal acidosis.
- **Urine**, mL/h. Filtration needs pressure and stops below about
  50 mmHg, so a body in shock stops passing water long before its
  kidneys are hurt; a dry body holds on to what it has. It is the
  earliest thing a player can notice.
- **Creatinine** and **bilirubin**, cleared in proportion to the organ
  that clears them, so half a kidney settles at twice the creatinine
  and no kidney climbs without stopping. It takes days to get there,
  which is why a creatinine taken the morning after an injury still
  reads almost normal.
- **Clotting factors**, which the liver makes rather than clears, so
  they run down over hours: a liver that fails now bleeds badly later,
  and yellows before it bleeds.

Everything in `chem.c` runs on the **survival clock** (`HEALTH_CLOCK`,
one in-game day to an hour of play), as hunger, thirst, healing and
drug clearance do. Creatinine, bilirubin and the clotting factors
belong to the same hours as the rest of the body, not to the wall
clock. Measured against it, creatinine at half kidney function reaches
111 by half a game day, 130 by one and settles near 159 over three or
four: the real lag that makes a creatinine taken the morning after an
injury read almost normal.

### The kidneys

Most of what hurts a kidney was already here: shock, dehydration,
sepsis, burns, and the myoglobin a crushed limb releases. What stage 5
adds is the rest of the picture.

- **A stone** gives renal colic: waves of pain two or three minutes
  apart, as bad as anything a body produces, from a thing that does no
  lasting harm as long as it moves. The waves are the point — that
  pattern is how colic is told from everything else that hurts in a
  flank. While it sits there that one kidney is blocked, so the pair do
  half the work, but blocking is not harm: the organ is untouched and
  everything returns when it passes. Water pushes it along, which is why
  drinking is the whole of the treatment for a small one and a dry body
  cannot shift it at all.
- **Infection risen into a kidney** is the other way about. It barely
  hurts at first, burns the kidney away while it lasts, and seeds the
  blood: it drives sepsis as readily as an infected wound does, and more
  quietly, because there is nothing to look at. Antibiotics turn it
  round, and the kidney does not all come back.
- **Heat stroke** takes the tubules above about 40 °C, which is why heat
  stroke and kidney failure arrive together.
- **Morphine outlives its own half-life** in a body whose kidneys have
  failed. The liver turns it into a metabolite stronger than the drug
  itself, and that metabolite is the kidneys' to clear, so the body goes
  on being dosed by its last dose. It is the ordinary way a careful
  amount becomes an overdose, and it is the first place the organs'
  clearance reaches back into something the player did.

### The liver

- **Amatoxin**, from the mushrooms that look like the good ones, is not
  modelled as a dose that does harm at once, because that is not what
  kills people. It does nothing for the better part of a day, brings
  violent sickness for a day, then appears to let go — and only after
  that does the liver fail. The gap is the whole danger: someone feels
  well again on the second day and believes it is over while the liver
  is already going. Enough fluid goes in the sickness that a body that
  cannot drink is in danger from that alone, well before the liver is
  the problem.
- **Hepatic encephalopathy.** The gut makes ammonia out of protein and
  the liver turns it into urea, so a failed liver lets it into the
  blood and from there into the brain. That is how liver failure
  actually takes someone: confused, then asleep, then not wakeable,
  with nothing else obviously wrong. It sits beside the blood sugar as
  a second thing the liver holds the brain up with.
- **The clotting factors are the liver's**, and this is now the only
  notion of clotting in the body: bleeding reads the factors in the
  blood rather than the liver that made them. They are used up over
  hours, so a liver that fails now bleeds badly later, and one that is
  mended still bleeds until it has made more.
- **Yellow is bilirubin**, likewise: the tint reads the pigment in the
  blood rather than the organ, so jaundice arrives hours after the
  injury and stays for days after the liver is better.
- **A torn liver** bleeds into the abdomen, which the blunt-trauma path
  already does; `--hurt liver-tear` reaches it directly.

### The gut

Four illnesses with two shared endings: **peritonitis**, from anything
that bursts or any length of bowel that dies, and the water a sick gut
loses. Peritonitis is what actually kills, seeding the blood the way an
infected kidney does.

- **Appendicitis** is a clock. It swells whatever anyone does and
  either it comes out or it bursts, and the pain moves while it swells:
  a vague ache around the navel at first, sharp and low on the right by
  the end. That movement is the sign that tells it from everything else
  in an abdomen. The trap is that bursting *eases* the pain — measured,
  7.0 falling to 3.6 — just as the thing that will kill begins.
- **An obstruction** stops everything passing, so nothing is absorbed
  however much is drunk, and the body's own water pours into the bowel
  above the blockage and is lost to it: an obstruction dries a body out
  while it drinks. The bowel above keeps filling and tightens, and held
  tight long enough it loses its blood supply and dies. Measured: the
  bowel is failing by 16 hours, dead and leaking by 24, septic and
  febrile by 32.
- **Food poisoning** does nothing for six hours, then everything at
  once, then lets go within a day or two. It leaves the gut itself
  undamaged; what has to be survived is the water, not the bug.
- **Dead gut from any cause leaks**, not only from a blockage, so the
  shock and burns that already damage it reach the same ending.

### Potassium and heat

The two that finish stage 5 are one story told twice, because heat
reaches the heart through the potassium that cooked muscle lets go.

**Potassium rewrites the ECG in a fixed order**, from the outside in,
and the order is the whole point: the strip says what is happening well
before a number could. Measured on lead II, holding the potassium where
it is put:

| K (mmol/L) | T/R | QRS | P |
|---|---|---|---|
| 4.2 | 0.30 | 37 ms | 0.195 mV |
| 6.5 | 0.40 | 37 ms | 0.192 mV |
| 7.5 | 0.59 | 54 ms | 0.087 mV |
| 8.5 | 0.74 | 83 ms | 0.048 mV |
| 10.0 | 0.77 | 108 ms | — |

The T wave peaks first, alone; then the atria go quiet and the P wave
flattens; then conduction slows and the QRS widens until it and the T
are a single sine wave. At 4.2 every factor is exactly one, so a body
with normal chemistry draws the same strip it always did. The ECG is a
poor guide to the actual number, which is why showing it is worth
more than printing the value.

**Heat stroke is a loop, not a temperature.** Sweating is water the body
has to have, so it falls away as the body dries, and past about 41 °C
the glands fail with the hypothalamus driving them: the hotter it gets,
the more it sweats, the less is left to sweat with, and the less it can
cool itself. Hot *dry* skin is what separates heat stroke from the
exhaustion before it, and it is the moment nothing is holding the core
down any more.

What kills is the organ failure, not the heat. Measured in 44 °C air
from the `heat-stroke` entry: sweating 244 W at 2 hours and nothing by
10, the kidneys gone by 20, the liver falling behind them, the
bicarbonate down from 22 to 6.6 as the dead kidneys stop holding the
acid back, and the pressure collapsing at 22 hours. The potassium
climbs the whole way — cooked muscle washing out through the same path
a crush uses, with nothing crushed — but in a body this hot the
acidosis and the kidneys usually get there first, which is what the
real illness does too.

The `--hurt` entries `starve`, `dehydrate`, `low-sugar` and `acidosis`
each start a process rather than setting its end, so the body walks into
the state and can be caught on the way. `low-sugar` is an insulin excess
that wears off over the hour, which is the one way a body with full
stores still runs out of sugar, and it is survivable: the liver puts it
back and the body comes round.

## Credit

Each method gets its full entry in [CREDITS.md](../../CREDITS.md) in the
pull request that implements it. Expected for stage 1:
- Ursino (1998): the baroreflex with a pulsating heart.
- Heldt, Shim, Kamm and Mark (2002): the circuit and gravity.
- Stergiopulos, Meister and Westerhof (1996): elastance.
- Magosso and Ursino (2002): exercise.
- Fresiello, Meyns, Di Molfetta and Ferrari (2016): exercise, with
  atria.
- Julien (2006): Mayer waves.
- Mynard et al. (2012): valves, if used.
- The Pulse Physiology Engine's methodology, consulted for its circuit
  and validation targets.

## References kept for later stages

Downloaded to `build/health-refs/` (not committed):
- Pulse's methodology documents for every system.
- Fresiello et al. (2016) and Kana's thesis on autonomic models.
- MIT's cardiovascular simulator course notes.
- BodyParts3D 4.0 organ meshes (CC BY 4.0), the source the voxel
  body's tissue grid will be voxelised from (§14, the maintainer's
  choice).
- Visible Human colour cryosections (NLM, free since 2019), for real
  tissue colours in wounds and gore.
