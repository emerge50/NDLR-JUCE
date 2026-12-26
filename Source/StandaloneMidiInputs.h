#pragma once

namespace ndlr::standalone
{
// À appeler pendant la création du processeur : l'application autonome n'a pas
// encore ouvert ses ports MIDI, mais ses réglages sont déjà disponibles.
void prepareMidiInputs();
}
