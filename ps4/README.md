# Nightjar sur PS4

Portage de [Nightjar](https://github.com/RamazanKara/nightjar) (client Moonlight) pour une
**PS4 jailbreakée (GoldHEN)**, avec un menu à la manette.

Le stream vers [Rubylight](https://github.com/RamazanKara/Rubylight) marche sur console (image).
Le menu a été essayé dans l'émulateur shadPS4 contre Rubylight 8.3.0, avec des contournements
réservés au test. La manette envoyée au PC et la fluidité restent à vérifier sur console.

## Utilisation

1. Sur le PC : installer Rubylight, ou [Sunshine](https://github.com/LizardByte/Sunshine).
2. Installer le `.pkg` avec le Package Installer, puis lancer **Nightjar**.
3. Onglet **PC** : saisir l'adresse IP du PC.
4. Au premier lancement, un PIN s'affiche : le taper dans la console web du PC
   (`https://localhost:47990`).
5. Onglet **Jeux** : Croix lance ou reprend, Carré ferme le jeu en cours.
6. Pendant le stream, **OPTIONS + clic du pavé tactile** revient au menu.

Les réglages (résolution, images par seconde, débit, écran streamé, son, manette…) sont dans
l'onglet **Réglages**. Ils sont gardés dans `/data/nightjar/`, avec le journal `log.txt`.

## Limites

H.264 seulement, son stéréo, une manette. Le décodage se fait sur le processeur : les 60 i/s ne
sont pas garanties, surtout en 1080p. Pas encore : jaquettes des jeux, recherche automatique du
PC, décodage matériel, vibrations, clavier et souris.

## Organisation

| Dossier | Contenu |
| --- | --- |
| `../nightjar` | Nightjar d'origine (sous-module, non modifié) |
| `engine` | Pont C vers le moteur Rust `nightjar-core` |
| `app` | Menu, écran, son, manette ; `platform.c` adapte le moteur au noyau de la PS4 |
| `scripts` | Compilation de FFmpeg et Opus pour la PS4, dessin des polices et des logos |

## Compiler

Sous Linux, avec `git`, `make`, `clang`, `lld`, `llvm`, `nasm`, `cmake`, `ninja`, un Rust
nightly avec `rust-src`, et
[OpenOrbis v0.5.4](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/tag/v0.5.4).
`PkgTool.Core` a en plus besoin de `libssl.so.1.1` (au besoin via `LD_LIBRARY_PATH`).

```bash
git submodule update --init nightjar
```

```bash
export OO_PS4_TOOLCHAIN=/chemin/vers/OpenOrbis/PS4Toolchain
```

```bash
make -C ps4
```

Le paquet est dans `ps4/build/app/`.

## Licence

GPL-3.0, comme Nightjar, dont vient le logo. Le texte du menu est dessiné avec la police
[Inter](https://github.com/rsms/inter) (SIL Open Font License).
