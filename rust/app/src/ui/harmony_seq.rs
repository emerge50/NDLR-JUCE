//! Onglet Harmony Seq : Chords Sequencer et Harmonic Engine 2.

use gpui::{AnyElement, Context, IntoElement, Styled};
use ndlr_engine::harmonic;
use ndlr_engine::processor::read_harmony;
use ndlr_engine::sequencer::{
    self, ChordSelection, EMPTY_STEP, MAX_STEPS, NoteSet, PAGE_STEPS, PanelChord, has_own_tonality, is_step_chord,
    step_degree, step_root, step_scale, with_tonality,
};

use super::harmony::{KEY_NAMES, ROMANS};
use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect};
use super::view::View;
use super::widgets::{ButtonStyle, Elements, StartFace, drawing, slot_text};
use super::{Editor, HARMONY_SEQ_TAB, PAD_TAB, Press};

const PREFIX: &str = "LFO Tabs / Harmony Seq /";
const PAGES: usize = MAX_STEPS / PAGE_STEPS;
const ALGORITHMS: [&str; 2] = ["Chords Sequencer", "Harmonic Engine 2"];
const RHYTHM_CONTROLS: [(&str, &str); 4] = [
    ("DIV", "harmonySeq.bars"),
    ("STEPS", "harmonySeq.steps"),
    ("PULSES", "harmonySeq.pulses"),
    ("ROT", "harmonySeq.rotation"),
];
const ENGINE_CONTROLS: [(&str, &str); 13] = [
    ("TENSION", "harmonicEngine.tension"),
    ("CHROMA", "harmonicEngine.chroma"),
    ("COMPLEX", "harmonicEngine.complexity"),
    ("PREDICT", "harmonicEngine.predict"),
    ("VOICE LD", "harmonicEngine.voiceLeading"),
    ("ADAPT", "harmonicEngine.adapt"),
    ("DIVERSITY", "harmonicEngine.diversity"),
    ("PHRASE", "harmonicEngine.phrase"),
    ("INFLUENCE", "harmonicEngine.influence"),
    ("LEARN", "harmonicEngine.learnRate"),
    ("FORGET", "harmonicEngine.forget"),
    ("SEED", "harmonySeq.seed"),
    ("LOOP", "harmonicEngine.loop"),
];

/// Pas en cours d'édition et accords copiés.
#[derive(Default)]
pub struct HarmonySelection {
    /// Pas que la roue et le panneau Harmony modifient.
    pub step: Option<usize>,
    /// Pas dont le clavier du Pad choisit les notes ; il n'est alors pas dans `step`.
    pub entry: Option<usize>,
    /// Notes de ce pas que le moteur tient.
    pub held: Vec<i32>,
    /// Groupe de 16 pas affiché.
    page: usize,
    /// Couleur du panneau lors de la dernière écriture dans le pas.
    written_colour: i32,
    /// Codes et notes exactes.
    clipboard: Vec<(i32, NoteSet)>,
    /// Accords choisis dans Harmonic Engine 2.
    chords: ChordSelection,
    /// Dernier mode joué : 0 majeur, 1 mineur.
    pub mode: usize,
}

impl HarmonySelection {
    pub fn selected_chord(&self, view: &View) -> i32 {
        self.step.map_or(EMPTY_STEP, |step| view.sequencer.chords[step])
    }
    pub fn selected_notes(&self, view: &View) -> NoteSet {
        self.step.map_or(0, |step| view.sequencer.notes[step])
    }
    /// Pas sur lequel agissent COPY, PASTE et CLEAR.
    fn target(&self) -> Option<usize> {
        self.step.or(self.entry)
    }
}

impl Editor {
    /// Accord du panneau Harmony, sans modulation : celui qu'un pas enregistre.
    fn panel_chord(&self) -> PanelChord {
        let params = &self.view.params;
        let kind = if self.view.is_chromatic() { "harmony.chromaticType" } else { "harmony.type" };
        PanelChord {
            degree: (params.int("harmony.degree") - 1).clamp(0, 6),
            colour_mode: params.int("harmony.colourMode"),
            kind: params.int(kind),
            eleventh: params.on("harmony.eleventh"),
        }
    }
    fn panel_colour(&self) -> i32 {
        PanelChord { degree: 0, ..self.panel_chord() }.encode()
    }

    /// À chaque image : le pas sélectionné suit le panneau, et la sélection
    /// d'accords suit la progression.
    pub fn follow_harmony(&mut self) {
        let settings = &self.view.sequencer;
        if settings.use_harmonic_engine || self.harmony.step.is_some_and(|step| step as i32 >= settings.steps) {
            self.harmony.step = None;
        }
        // La saisie s'arrête dès que son pas ou le clavier n'est plus affiché.
        let shown = self.lfo_tab == HARMONY_SEQ_TAB && self.generator_tab == PAD_TAB && !settings.use_harmonic_engine;
        let steps = settings.step_count();
        if self
            .harmony
            .entry
            .is_some_and(|step| !shown || step as i32 >= steps || step / PAGE_STEPS != self.harmony.page)
        {
            self.harmony.entry = None;
        }
        if !settings.use_harmonic_engine {
            self.harmony.page = self.harmony.page.min((settings.step_count() as usize - 1) / PAGE_STEPS);
        }
        if self.harmony.step.is_some() && self.panel_colour() != self.harmony.written_colour {
            let code = self.harmony.selected_chord(&self.view);
            let degree = if is_step_chord(code) { step_degree(code) } else { self.panel_chord().degree };
            self.write_step(degree);
        }

        let view = &self.view;
        let locked = view.loop_position >= 0;
        let plays = view.sequencer.use_harmonic_engine && (locked || view.engine_is_playing());
        let codes = if plays { view.progression().0 } else { Vec::new() };
        let first = if locked { 0 } else { view.chord_counter as i64 };
        self.harmony.chords.update(codes, first, locked);
        if view.engine_is_playing() {
            self.harmony.mode = (view.engine_chord / 64) as usize;
        }
        self.pad_notes = self.pad_voicing().notes;
        self.follow_entry();
    }

    fn write_steps(&mut self, chords: [i32; MAX_STEPS], notes: [NoteSet; MAX_STEPS]) {
        self.view.sequencer.chords = chords;
        self.view.sequencer.notes = notes;
        self.edit(|processor| processor.set_harmony_chords(chords, notes));
    }

    /// Commence la saisie d'un pas au clavier du Pad, ou la termine.
    fn toggle_entry(&mut self, step: usize) {
        if self.harmony.entry == Some(step) {
            self.harmony.entry = None;
            return;
        }
        self.harmony.step = None;
        self.harmony.entry = Some(step);
        self.generator_tab = PAD_TAB;
    }

    /// Écrit les notes du pas en cours de saisie ; sans note, il redevient vide.
    pub fn write_entry(&mut self, notes: NoteSet) {
        let Some(step) = self.harmony.entry else { return };
        let (mut chords, mut all) = (self.view.sequencer.chords, self.view.sequencer.notes);
        chords[step] = if notes == 0 { EMPTY_STEP } else { self.code_of(notes, chords[step]) };
        all[step] = notes;
        self.write_steps(chords, all);
    }
    /// Accord le plus proche de `notes`, dans la tonalité propre du pas `old` s'il en
    /// a une.
    fn code_of(&self, notes: NoteSet, old: i32) -> i32 {
        let mut harmony = read_harmony(&self.view.params);
        if has_own_tonality(old) {
            (harmony.root, harmony.scale) = (step_root(old), step_scale(old));
        }
        let chord = harmony.closest_chord(notes).encode();
        if has_own_tonality(old) { with_tonality(chord, step_root(old), step_scale(old)) } else { chord }
    }

    fn select_step(&mut self, step: Option<usize>) {
        self.harmony.entry = None;
        self.harmony.step = step;
        let code = self.harmony.selected_chord(&self.view);
        // Le panneau prend la couleur du pas : la modifier modifie le pas. La roue
        // ne le suit qu'à l'arrêt, pour ne pas changer l'accord entendu. Les notes
        // saisies au clavier n'ont pas de couleur.
        let exact = self.harmony.selected_notes(&self.view) != 0;
        if let Some(chord) = PanelChord::decode(code).filter(|_| !exact) {
            self.set("harmony.colourMode", chord.colour_mode);
            let chromatic = chord.colour_mode == ndlr_engine::harmony::COLOUR_MODE_CHROMATIC;
            self.set(if chromatic { "harmony.chromaticType" } else { "harmony.type" }, chord.kind);
            self.set("harmony.eleventh", chord.eleventh as i32);
        }
        if is_step_chord(code) && !self.view.running {
            self.set("harmony.degree", step_degree(code) + 1);
        }
        self.view = View::read(&crate::midi::lock(&self.processor));
        self.harmony.written_colour = self.panel_colour();
    }

    /// Écrit l'accord du panneau, avec ce degré, dans le pas sélectionné.
    pub fn write_step(&mut self, degree: i32) {
        let Some(step) = self.harmony.step else { return };
        self.harmony.written_colour = self.panel_colour();
        let chord = PanelChord { degree: degree.clamp(0, 6), ..self.panel_chord() }.encode();
        let mut chords = self.view.sequencer.chords;
        let old = chords[step];
        // Le pas garde sa tonalité et sa gamme.
        chords[step] =
            if has_own_tonality(old) { with_tonality(chord, step_root(old), step_scale(old)) } else { chord };
        let mut notes = self.view.sequencer.notes;
        notes[step] = 0;
        self.write_steps(chords, notes);
    }

    /// Tonalité et gamme du pas sélectionné ; `None` : inchangée. Un pas vide
    /// prend d'abord l'accord du panneau.
    pub fn write_step_tonality(&mut self, root: Option<i32>, scale: Option<i32>) {
        let Some(step) = self.harmony.step else { return };
        if !is_step_chord(self.view.sequencer.chords[step]) {
            self.write_step(self.panel_chord().degree);
        }
        let mut chords = self.view.sequencer.chords;
        let code = chords[step];
        let panel = (self.view.params.int("harmony.root"), self.view.params.int("harmony.scale"));
        let current = if has_own_tonality(code) { (step_root(code), step_scale(code)) } else { panel };
        let chosen = (root.unwrap_or(current.0), scale.unwrap_or(current.1));
        // Revenu à la tonalité et à la gamme générales, le pas les suit de nouveau.
        chords[step] =
            if chosen == panel { sequencer::base_chord(code) } else { with_tonality(code, chosen.0, chosen.1) };
        // Des notes saisies au clavier restent les mêmes ; seul leur degré change.
        let notes = self.view.sequencer.notes;
        if notes[step] != 0 {
            chords[step] = self.code_of(notes[step], chords[step]);
        }
        self.write_steps(chords, notes);
    }

    /// Copie le pas sélectionné, sinon tous les accords de la séquence.
    fn copy_steps(&mut self) {
        let settings = &self.view.sequencer;
        let copied = match self.harmony.target() {
            Some(step) => step..step + 1,
            None => 0..settings.steps as usize,
        };
        let copied: Vec<_> = copied
            .map(|step| (settings.chords[step], settings.notes[step]))
            .filter(|&(code, _)| is_step_chord(code))
            .collect();
        if !copied.is_empty() {
            self.harmony.clipboard = copied;
        }
    }

    fn paste_steps(&mut self) {
        let settings = self.view.sequencer.clone();
        let copied = self.harmony.clipboard.clone();
        if copied.is_empty() {
            return;
        }
        let start = self.harmony.target().unwrap_or(0);
        let mut steps = settings.steps as usize;
        // La séquence s'allonge pour contenir les accords. Si Harmonic Engine 2
        // changeait d'accord à chaque pas, il continue.
        if start + copied.len() > steps {
            steps = (start + copied.len()).min(MAX_STEPS);
            self.set("harmonySeq.steps", steps as i32);
            if settings.pulses >= settings.steps {
                self.set("harmonySeq.pulses", steps as i32);
            }
        }
        let mut chords = settings.chords;
        let mut notes = settings.notes;
        for (step, chord) in (start..steps).zip(copied) {
            (chords[step], notes[step]) = chord;
        }
        self.write_steps(chords, notes);
        self.harmony.page = start / PAGE_STEPS;
        if self.harmony.step.is_some() {
            self.select_step(self.harmony.step);
        }
    }

    pub fn harmony_seq_page(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        let settings = &view.sequencer;
        let place = |name: &str| format!("{PREFIX} {name}");
        let on = view.params.on("harmonySeq.on");
        out.push(self.start_button(&place("On"), StartFace::Words, "harmonySeq.on", (on, on), true, green, cx));
        let algorithm = settings.use_harmonic_engine as i32;
        let id = "harmonySeq.algorithm";
        out.push(self.param_combo(&place("Algorithm"), id, algorithm, 0, &ALGORITHMS, green, true, cx));
        // PULSES et ROT ne servent qu'à Harmonic Engine 2.
        let shown = if settings.use_harmonic_engine { 4 } else { 2 };
        for (name, id) in &RHYTHM_CONTROLS[..shown] {
            let value = if *name == "STEPS" { settings.step_count() } else { view.params.int(id) };
            let text = if *name == "DIV" && !settings.use_harmonic_engine { "DIV (BARS)" } else { name };
            self.named_slider(&place(name), text, id, value.to_string(), out, cx);
        }
        if settings.use_harmonic_engine {
            self.harmonic_engine(out, cx);
        } else {
            self.chords_sequencer(out, cx);
        }
    }

    fn chords_sequencer(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let copied = self.harmony.clipboard.len();
        let paste = if copied > 0 { format!("PASTE {copied}") } else { "PASTE".into() };
        type Click = fn(&mut Editor, Press, &mut gpui::Window, &mut Context<Editor>);
        let buttons: [(&str, &str, bool, Click); 3] = [
            ("Step COPY", "COPY", true, |this, _, _, _| this.copy_steps()),
            ("Step PASTE", &paste, copied > 0, |this, _, _, _| this.paste_steps()),
            ("Step CLEAR", "CLEAR", true, |this, press, window, _| {
                let items = this.clear_items();
                this.open_menu(press.area, colour::GREEN, items, window);
            }),
        ];
        for (name, text, enabled, click) in buttons {
            let place = format!("{PREFIX} {name}");
            out.push(self.button(&place, text, 15.0, ButtonStyle::Action, enabled, colour::GREEN, cx, click));
        }
        let slot = self.view.params.int("harmonySeq.slot");
        let text = self.chord_slots().swap_remove(slot as usize - 1).1;
        out.push(self.combo(&format!("{PREFIX} Slot"), text, colour::GREEN, true, cx, move |this| {
            let entry = |(choice, text): (i32, String)| {
                MenuItem::action(text, move |this, _, _| {
                    this.edit(|processor| processor.load_chord_sequence(choice));
                    (this.harmony.step, this.harmony.entry) = (None, None);
                    this.harmony.page = 0;
                })
                .ticked(choice == slot)
            };
            this.chord_slots().into_iter().map(entry).collect()
        }));
        let place = format!("{PREFIX} Save");
        out.push(self.button(
            &place,
            "SAVE",
            15.0,
            ButtonStyle::Action,
            true,
            colour::GREEN,
            cx,
            |this, press, window, _| {
                let slots = this.chord_slots();
                this.save_menu(press, slots, colour::GREEN, window, |this, slot| {
                    this.edit(|processor| processor.save_chord_sequence(slot))
                });
            },
        ));
        self.page_buttons(out, cx);
        out.push(self.step_grid(cx));
    }

    fn chord_slots(&self) -> Vec<(i32, String)> {
        let saved = self.view.params.int("harmonySeq.slot");
        let text = |(index, &used): (usize, &bool)| {
            let slot = index as i32 + 1;
            (slot, slot_text(slot, used, self.view.chords_edited && slot == saved))
        };
        self.view.chords_used.iter().enumerate().map(text).collect()
    }

    /// Choix des 16 pas affichés, parmi ceux que STEPS fait jouer. Un trait souligne
    /// la page en cours de lecture, qui n'est pas toujours celle affichée.
    fn page_buttons(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let pages = (self.view.sequencer.step_count() as usize).div_ceil(PAGE_STEPS);
        let playing = usize::try_from(self.view.sequencer_step).ok().map(|step| step / PAGE_STEPS);
        for page in 0..PAGES {
            let style =
                ButtonStyle::Choice { selected: page == self.harmony.page, first: page == 0, last: page == PAGES - 1 };
            let place = format!("{PREFIX} Page {}", page + 1);
            let text = format!("{}-{}", page * PAGE_STEPS + 1, (page + 1) * PAGE_STEPS);
            out.push(self.button(&place, &text, 13.0, style, page < pages, colour::GREEN, cx, move |this, _, _, _| {
                if this.harmony.page != page {
                    this.harmony.page = page;
                    // Un pas caché ne doit pas suivre la roue.
                    this.harmony.step = None;
                }
            }));
            if playing == Some(page) {
                let r = self.layout.rect(&place);
                let under = rect(r.x + 4.0, r.bottom() + 1.5, r.w - 8.0, 2.0);
                out.push(drawing(under, |p| p.fill(p.area(), colour::GREEN)).into_any_element());
            }
        }
    }

    fn clear_items(&self) -> Vec<MenuItem> {
        let one = match self.harmony.target() {
            Some(step) => MenuItem::action(format!("Clear step {}", step + 1), move |this, _, _| {
                let mut chords = this.view.sequencer.chords;
                chords[step] = EMPTY_STEP;
                this.write_steps(chords, this.view.sequencer.notes);
            }),
            None => MenuItem::action("Clear selected step", |_, _, _| {}).enabled(false),
        };
        let all = |this: &mut Editor| this.write_steps([EMPTY_STEP; MAX_STEPS], [0; MAX_STEPS]);
        vec![one, MenuItem::action("Clear all steps", move |this, _, _| all(this))]
    }

    /// Nom et degré de l'accord `code`, ou de celui du panneau s'il est vide.
    pub fn describe(&self, code: i32, notes: NoteSet) -> (String, String) {
        let mut harmony = self.view.panel_harmony();
        harmony.apply_step(code, notes);
        let count;
        let degree = if notes != 0 {
            count = format!("{} note{}", notes.count_ones(), if notes.count_ones() > 1 { "s" } else { "" });
            &count
        } else if sequencer::is_engine_chord(code) {
            harmonic::degree_of(sequencer::base_chord(code)).id
        } else {
            ROMANS[harmony.degree.clamp(0, 6) as usize]
        };
        // « G: II » : le pas a sa propre tonalité ou sa propre gamme.
        let key = if has_own_tonality(code) {
            format!("{}: ", KEY_NAMES[harmony.root.clamp(0, 11) as usize])
        } else {
            String::new()
        };
        (harmony.chord_name(), format!("{key}{degree}"))
    }

    fn step_grid(&self, cx: &mut Context<Self>) -> AnyElement {
        let settings = &self.view.sequencer;
        let steps = settings.step_count() as usize;
        let first = (self.harmony.page * PAGE_STEPS).min(steps - 1);
        let shown = first..(first + PAGE_STEPS).min(steps);
        let count = shown.len();
        // Dans une longue séquence, les pas gardent la même place d'une page à l'autre.
        let places = if steps > PAGE_STEPS { PAGE_STEPS } else { count };
        let cells: Vec<Option<(String, String)>> = shown
            .map(|step| (settings.chords[step], settings.notes[step]))
            .map(|(code, notes)| is_step_chord(code).then(|| self.describe(code, notes)))
            .collect();
        let (playing, selected, entry) = (self.view.sequencer_step, self.harmony.step, self.harmony.entry);
        let place = format!("{PREFIX} Step Grid");
        let r = self.layout.rect(&place);
        let paint = move |p: &mut Painter| {
            for (index, cell) in cells.iter().enumerate() {
                let step = first + index;
                let area = step_cell(p.area(), places, index).inset(1.5, 1.5);
                let mark = if Some(step) == selected {
                    Some(colour::ORANGE)
                } else {
                    (Some(step) == entry).then(|| brighter(colour::GREEN, 0.35))
                };
                paint_step(p, area, step, cell.as_ref(), step as i32 == playing, mark);
            }
        };
        self.control(place, r, cx, paint, move |this, press, _, _| {
            let clicked = (0..count).find(|&index| step_cell(press.local(), places, index).contains(press.at));
            // Un second clic désélectionne le pas.
            if let Some(step) = clicked.map(|index| first + index) {
                if press.modifiers.alt {
                    this.toggle_entry(step);
                } else {
                    this.select_step((this.harmony.step != Some(step)).then_some(step));
                }
            }
        })
        .cursor_pointer()
        .into_any_element()
    }

    /// Curseur avec son nom et sa valeur juste au-dessus.
    /// Un clic sur ce texte ouvre la saisie au clavier, pour les valeurs précises.
    fn named_slider(
        &self,
        place: &str,
        name: &str,
        id: &str,
        value: String,
        out: &mut Elements,
        cx: &mut Context<Self>,
    ) {
        out.push(self.slider(place, id, self.view.params.get(id), true, colour::GREEN, cx));
        let r = self.layout.rect(place);
        // Un peu plus large que le curseur, pour les noms les plus longs.
        let above = rect(r.x - 4.0, r.y - 13.0, r.w + 8.0, 14.0);
        let text = format!("{name}  {value}");
        // Les choix de LOOP ne sont pas des nombres à saisir.
        if name == "LOOP" {
            let paint = move |p: &mut Painter| p.text(&text, p.area(), 10.5, true, Align::Centre, colour::MUTED);
            out.push(drawing(above, paint).into_any_element());
            return;
        }
        out.push(self.typed_value(place, above, r, id, text, colour::GREEN, cx));
    }

    fn harmonic_engine(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        let on = view.params.on("harmonySeq.hold");
        out.push(self.toggle(&format!("{PREFIX} Hold"), "HOLD", "harmonySeq.hold", on, true, green, cx));
        for (name, id) in ENGINE_CONTROLS {
            let value = view.params.int(id);
            let text = match (name, value) {
                // 0 : pas de boucle ; ensuite, de 2 à 8 accords.
                ("LOOP", 0) => "Off".into(),
                ("LOOP", _) => (value + 1).to_string(),
                _ => value.to_string(),
            };
            self.named_slider(&format!("{PREFIX} HE2 {name}"), name, id, text, out, cx);
        }
        let can_rate = view.can_rate && view.params.int("harmonicEngine.learnRate") > 0;
        for (name, liked) in [("LIKE", true), ("DISLIKE", false)] {
            let place = format!("{PREFIX} HE2 {name}");
            out.push(self.button(
                &place,
                name,
                15.0,
                ButtonStyle::Action,
                can_rate,
                green,
                cx,
                move |this, _, _, _| {
                    this.edit(|processor| processor.rate_harmonic_transition(liked));
                },
            ));
        }
        let place = format!("{PREFIX} HE2 MEMORY");
        out.push(self.button(
            &place,
            "MEMORY",
            15.0,
            ButtonStyle::Action,
            true,
            green,
            cx,
            |this, press, window, _| {
                let items = this.memory_items();
                this.open_menu(press.area, colour::GREEN, items, window);
            },
        ));
        out.push(self.progression_view(cx));
    }

    fn progression_view(&self, cx: &mut Context<Self>) -> AnyElement {
        let settings = &self.view.sequencer;
        let (codes, current) = self.view.progression();
        let progression = ProgressionView {
            pulses: (0..settings.step_count()).map(|step| settings.is_pulse(step as i64)).collect(),
            step: self.view.sequencer_step,
            chords: codes.iter().map(|&code| self.describe(code, 0)).collect(),
            selected: (0..codes.len()).map(|index| self.harmony.chords.contains(index)).collect(),
            current,
            active: settings.enabled,
        };
        let count = codes.len();
        let place = format!("{PREFIX} Display");
        let r = self.layout.rect(&place);
        self.control(
            place,
            r,
            cx,
            move |p| progression.paint(p),
            move |this, press, _, _| {
                // Maj+clic copie l'accord, ou le retire de la copie ; un clic simple
                // efface tout. Sans sélection, il garde ce qui a été copié ailleurs.
                let clicked = (0..count).find(|&index| chord_cell(press.local(), count, index).contains(press.at));
                let had_selection = !this.harmony.chords.is_empty();
                if !press.modifiers.shift {
                    this.harmony.chords.clear();
                } else if let Some(index) = clicked {
                    this.harmony.chords.toggle(index);
                }
                if had_selection || !this.harmony.chords.is_empty() {
                    this.harmony.clipboard = this.harmony.chords.codes().into_iter().map(|code| (code, 0)).collect();
                }
            },
        )
        .cursor_pointer()
        .into_any_element()
    }
}

fn step_cell(area: Rect, count: usize, step: usize) -> Rect {
    let rows = if count > 8 { 2 } else { 1 };
    let columns = count.div_ceil(rows);
    let (w, h) = (area.w / columns as f32, area.h / rows as f32);
    rect((step % columns) as f32 * w, (step / columns) as f32 * h, w, h)
}

fn paint_step(
    p: &mut Painter,
    area: Rect,
    step: usize,
    chord: Option<&(String, String)>,
    is_playing: bool,
    // Couleur du pas sélectionné, ou de celui que le clavier remplit.
    mark: Option<u32>,
) {
    p.round(area, 3.0, colour::FIELD);
    if is_playing {
        p.round(area, 3.0, alpha(colour::GREEN, 0.28));
    }
    let edge = mark.unwrap_or(if is_playing { colour::GREEN } else { colour::EDGE });
    p.outline(area, 3.0, if mark.is_some() { 2.0 } else { 1.0 }, edge);
    let mut content = area.inset(4.0, 2.0);
    let number = content.take_top((content.h * 0.4).min(11.0));
    let tint = mark.unwrap_or(colour::MUTED);
    p.text(&(step + 1).to_string(), number, 9.5, true, Align::Left, tint);
    let Some((name, degree)) = chord else {
        p.text("-", content, 9.5, true, Align::Centre, alpha(colour::MUTED, 0.6));
        return;
    };
    if content.h >= 30.0 {
        let row = content.take_bottom(14.0);
        p.text(degree, row, 12.0, true, Align::Centre, colour::TEXT);
    }
    p.chord_name(name, content, if area.h > 90.0 { 19.0 } else { 15.0 }, colour::TEXT);
}

/// Rythme euclidien, accord joué et accords à venir.
struct ProgressionView {
    pulses: Vec<bool>,
    step: i32,
    chords: Vec<(String, String)>,
    selected: Vec<bool>,
    current: usize,
    active: bool,
}

fn rhythm_row(area: &mut Rect) -> Rect {
    area.take_top((area.h * 0.3).min(18.0))
}
fn chord_cell(area: Rect, count: usize, index: usize) -> Rect {
    const GAP: f32 = 4.0;
    let mut area = area.inset(8.0, 7.0);
    rhythm_row(&mut area);
    area.take_top(5.0);
    let count = count.max(1) as f32;
    let width = (area.w - GAP * (count - 1.0)) / count;
    rect(area.x + index as f32 * (width + GAP), area.y, width, area.h)
}

impl ProgressionView {
    fn paint(&self, p: &mut Painter) {
        let green = colour::GREEN;
        p.outline(p.area().inset(2.0, 2.0), 4.0, 1.0, colour::EDGE);
        let row = rhythm_row(&mut p.area().inset(8.0, 7.0));
        let width = row.w / self.pulses.len() as f32;
        let diameter = (width - 3.0).min(row.h - 4.0);
        for (step, &pulse) in self.pulses.iter().enumerate() {
            let (x, y) = (row.x + width * (step as f32 + 0.5), row.centre().1);
            let tint = if self.active && step as i32 == self.step {
                alpha(colour::TEXT, 1.0)
            } else {
                alpha(green, if self.active { 1.0 } else { 0.45 })
            };
            // Plein pour une impulsion.
            if pulse {
                p.disc(x, y, diameter, tint);
            } else {
                p.circle(x, y, diameter * 0.5, 1.2, tint);
            }
        }
        for (index, (name, degree)) in self.chords.iter().enumerate() {
            let area = chord_cell(p.area(), self.chords.len(), index);
            let (is_now, is_selected) = (index == self.current, self.selected[index]);
            if is_now {
                p.round(area, 3.0, alpha(green, if self.active { 0.28 } else { 0.12 }));
            } else {
                p.round(area, 3.0, brighter(colour::PANEL, 0.08));
            }
            let edge = if is_selected {
                colour::ORANGE
            } else if is_now {
                green
            } else {
                colour::EDGE
            };
            p.outline(area, 3.0, if is_selected { 2.0 } else { 1.0 }, edge);
            let tint = if is_now || is_selected { colour::TEXT } else { colour::MUTED };
            let mut content = area.inset(3.0, 2.0);
            let row = content.take_bottom(content.h * 0.45);
            p.text(degree, row, 10.5, true, Align::Centre, tint);
            p.chord_name(name, content, if is_now { 12.0 } else { 10.5 }, tint);
        }
    }
}
