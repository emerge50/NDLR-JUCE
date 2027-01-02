# Installation sur macOS

NDLR Rust fonctionne sur les Mac Apple Silicon et Intel, à partir de macOS 11.

1. Télécharger `NDLR-Rust-…-macOS-Universal2.zip` dans les
   [releases GitHub](https://github.com/emerge50/NDLR-JUCE/releases) et l'ouvrir.
2. Si NDLR Rust est déjà ouvert, le quitter.
3. Copier `NDLR Rust.app` dans `/Applications`, en remplaçant l'ancienne version.
4. Ouvrir l'application. Si macOS la bloque, voir ci-dessous.
5. Choisir une sortie MIDI dans `OPTIONS` > `MIDI output` : NDLR ne produit pas de
   son.

Une mise à jour conserve les réglages, enregistrés dans
`~/Library/Application Support/NDLR Rust`.

## Première ouverture

L'application est signée de façon ad hoc et n'est pas notarisée par Apple. macOS peut
donc bloquer sa première ouverture. Dans ce cas :

1. Essayer d'ouvrir NDLR Rust, puis fermer le message.
2. Ouvrir `Réglages Système` > `Confidentialité et sécurité`.
3. Cliquer sur `Ouvrir quand même` à côté de NDLR Rust, puis confirmer.

## Version JUCE

NDLR Rust s'installe à côté de la version JUCE, sans la remplacer. Pour installer la
version JUCE ou reprendre ses projets, voir [Version JUCE](VERSION-JUCE.md).
