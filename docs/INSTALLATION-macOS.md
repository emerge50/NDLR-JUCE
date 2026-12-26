# Installation sur macOS

Cette archive contient une version Universal 2 compatible avec les Mac Apple
Silicon et Intel, à partir de macOS 11.

## Standalone

Copier `Standalone/NDLR.app` dans le dossier `/Applications`, puis ouvrir
l’application.

NDLR ne produit pas de son : choisir une sortie MIDI dans `Options` >
`Audio/MIDI Settings...`.

NDLR est désormais une application autonome. Les plug-ins AU et VST3 de la
version 0.1.1 ne sont plus fournis ni mis à jour.

## Première ouverture

Ce build est signé localement de façon ad hoc et n’est pas notarisé par Apple.
macOS peut donc bloquer sa première ouverture. Dans ce cas :

1. Essayer d’ouvrir NDLR, puis fermer le message.
2. Ouvrir `Réglages Système` > `Confidentialité et sécurité`.
3. Cliquer sur `Ouvrir quand même` à côté de NDLR, puis confirmer.
