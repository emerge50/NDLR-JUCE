//! En-tête : lecture, tempo, horloge et canaux d'entrée.

use gpui::{Context, IntoElement, Styled, div, px, rgb};

use super::painter::{Align, Rect, colour, rect};
use super::widgets::{Elements, StartFace, drawing};
use super::{Editor, layout};

const PANIC: u32 = 0x8f1818;

/// Le bouton prend la place de LAYOUT, qui n'existe que dans la version JUCE.
const OPTIONS: Rect = rect(548.0, 40.0, 80.0, 24.0);

impl Editor {
    pub fn header(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        let external = view.params.on("transport.clockSource");
        out.push(
            drawing(self.layout.rect("Header / Title"), |p| p.title("NDLR", p.area(), colour::GREEN))
                .into_any_element(),
        );
        out.push(
            div()
                .absolute()
                .left(px(24.0))
                .top(px(76.0))
                .w(px(layout::WIDTH - 48.0))
                .h(px(1.0))
                .bg(rgb(colour::EDGE))
                .into_any_element(),
        );
        // Avec l'horloge externe, le bouton montre seulement si elle tourne.
        let on = if external { view.running } else { view.params.on("transport.play") };
        out.push(self.start_button("Header / Play", StartFace::Icon, "transport.play", (on, on), !external, green, cx));
        let mut tempo = self.param_knob("transport.tempo", green);
        tempo.value = view.params.get("transport.tempo");
        tempo.text = format!("{:.1} BPM", tempo.value);
        tempo.enabled = !external;
        out.push(self.knob("Header / Tempo", tempo, cx));
        let source = external as i32;
        let names = ["INT", "EXT"];
        out.push(self.param_combo(
            "Header / Clock Source",
            "transport.clockSource",
            source,
            0,
            &names,
            green,
            true,
            cx,
        ));
        let on = view.params.on("transport.clockOut");
        out.push(self.toggle("Header / Clock Out", "CLOCK OUT", "transport.clockOut", on, !external, green, cx));
        out.push(self.options_button(OPTIONS, cx));

        out.push(self.label("Header / Key MIDI Label", "KEY MIDI CH", 10.5, Align::Centre, colour::MUTED));
        out.push(self.label("Header / Degree MIDI Label", "DEG MIDI CH", 10.5, Align::Centre, colour::MUTED));
        out.push(self.channel_combo("Header / Key MIDI Channel", "harmony.keyMidiChannel", 1, green, cx));
        out.push(self.channel_combo("Header / Degree MIDI Channel", "harmony.degreeMidiChannel", 1, green, cx));

        out.push(self.solid_button("Header / All Notes Off", "ALL NOTES OFF", PANIC, cx, |this| {
            this.edit(|processor| processor.request_panic())
        }));
        let status = self.status();
        out.push(
            drawing(self.layout.rect("Header / Status"), move |p| p.paragraph(&status, p.area(), 15.0, colour::WHITE))
                .into_any_element(),
        );
    }

    fn status(&self) -> String {
        let view = &self.view;
        // Compteur au format d'Ableton Live : mesure . temps . double-croche.
        let position = &view.position;
        let mut text = format!("{} . {} . {} | ", position.bar, position.beat, position.sixteenth);
        let external = view.params.on("transport.clockSource");
        if external && !view.external_clock_detected {
            text += "EXT WAIT";
        } else {
            text += if external { "EXT " } else { "INT " };
            text += if view.running { "PLAY" } else { "STOP" };
        }
        for (index, motif) in view.motifs.iter().enumerate().filter(|(_, motif)| motif.pattern_step >= 0) {
            text += &format!(" | M{} {:02}/{:02}", index + 1, motif.pattern_step + 1, motif.length);
        }
        text
    }
}
