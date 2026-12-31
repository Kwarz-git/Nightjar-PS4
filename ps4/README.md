# Nightjar sur PS4

Portage de [Nightjar](https://github.com/RamazanKara/nightjar) (client Moonlight) pour une
**PS4 jailbreakée (GoldHEN)**. Première version d'essai : **pas encore testée sur une console**.

Dans l'émulateur shadPS4 0.22.5, l'appli démarre, crée son identité et cherche le PC. shadPS4
n'implémentant pas `poll()`, la suite n'y a été essayée qu'avec un contournement réservé au test :
le PIN s'affiche et la demande d'appairage part (vers un faux PC). La vidéo, le son et la manette
n'ont jamais été essayés.

## Utilisation

1. Sur le PC : installer [Sunshine](https://github.com/LizardByte/Sunshine).
2. Sur la PS4 : créer le fichier `/data/nightjar/host.txt` (par FTP) avec l'adresse IPv4 du PC.
3. Installer le `.pkg` avec le Package Installer, puis lancer **Nightjar**.
4. Au premier lancement, une notification affiche un PIN : le taper sur `https://<pc>:47990/pin`.
5. Pour quitter : **OPTIONS + clic du pavé tactile**.

En cas de problème, le journal est dans `/data/nightjar/log.txt`.

## Ce que fait cette version

Diffuse « Desktop » en 1280×720, 60 i/s demandées, H.264 à 10 Mbit/s, son stéréo, une manette.

Pas encore fait : interface et réglages de Nightjar, décodage vidéo matériel (le décodage se fait
sur le processeur, les 60 i/s ne sont pas garanties), vibrations, clavier et souris, noms d'hôte.

## Organisation

| Dossier | Contenu |
| --- | --- |
| `../nightjar` | Nightjar d'origine (sous-module, non modifié) |
| `engine` | Pont C vers le moteur Rust `nightjar-core` |
| `app` | Écran, son, manette ; `platform.c` adapte le moteur au noyau de la PS4 |
| `scripts` | Compilation de FFmpeg et Opus pour la PS4 |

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

GPL-3.0, comme Nightjar.
