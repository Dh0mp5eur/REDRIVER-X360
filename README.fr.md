# REDRIVER-X360

[English](README.md) | **Français**

Portage natif sur Xbox 360 de **Driver** (PC, 1999), basé sur [REDRIVER](https://github.com/OpenDriver2/REDRIVER), le code du jeu retraduit en C. Ce n'est pas un émulateur : le jeu est compilé pour la console avec des outils libres, [xSDK](https://github.com/xenosworks/xsdk) et [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon), sans le SDK de Microsoft.

**Le jeu n'est pas fourni :** il faut votre propre exemplaire de la version PC. Portage non officiel, fait avec une IA (voir [Crédits](#crédits)). Le README d'origine est dans [README.REDRIVER.md](README.REDRIVER.md).

## État

| | |
| --- | --- |
| Menus, entraînement, Take A Ride, jeux de conduite | Essayés sur la console |
| Miami, San Francisco, Los Angeles | Essayées sur la console ; 50 images par seconde, avec de courtes baisses vers 48 |
| New York | **Essayée sur PC seulement** |
| Vidéos, musique, sons, vibrations, replays | Essayés sur la console |
| Records avec saisie du nom, écho des tunnels | Essayés sur la console |
| Sauvegarde au motel | **Essayée sur PC seulement** |
| Mode histoire | Le début sur la console ; les premières secondes de 28 missions sur PC. Pas joué jusqu'au bout |
| Version du jeu | PC anglaise. Française ajoutée à côté : **essayée sur PC seulement**. Les autres n'ont pas été essayées |
| Consoles | Une seule, lancée par ABadAvatar, en 16:9. RGH, JTAG et 4:3 **pas essayés** |

## Installation

Il n'y a pas d'installateur : les fichiers du jeu se préparent à la main.

1. Prenez les fichiers de votre jeu PC, tels que l'original les installe (`Data_Files` : `Levels`, `Audio`, `data`, `Scripts`, `ReplayData`, `*.DAT`, `*.map`...). Sur le disque, ils sont dans `DATA1.CAB`, que `unshield` ouvre sous Linux.
2. Ajoutez le dossier `FMVDATA` du disque pour les vidéos.
3. Pour la musique, ajoutez les pistes audio du disque sous les noms `Music/Track02.wav` à `Track10.wav` (44,1 kHz, 16 bits, stéréo). Sans elles, il n'y a que les bruitages.
4. Copiez le tout dans un même dossier du disque dur de la console, avec `default.xex`, puis lancez `default.xex`.

`deploy.py` fait la copie par FTP et n'envoie que ce qui manque. `new` crée le dossier, `xex` n'envoie que le programme, `packs` le programme et les autres langues :

```bash
DRIVER_DATA=/chemin/vers/Data_Files XBOX_HOST=<adresse> XBOX_USER=<nom> XBOX_PASS=<mot de passe> \
  XBOX_DIR=<dossier sur la console> port/xbox360/deploy.py new
```

### Ajouter le français au jeu anglais

Le jeu prend la langue de ses fichiers. Avec les fichiers des deux versions, la console peut choisir :

```bash
python3 -I port/tools/language_pack.py <Data_Files anglais> <Data_Files français> ../game/packs
```

Le dossier `FRE` obtenu (textes, voix, messages du motel, vidéos ; environ 260 Mo) se copie à côté de `default.xex`. Le jeu l'utilise quand la console est en français ; sinon il reste en anglais. Sauvegardes et records sont communs.

## Commandes

| Manette | En voiture |
| --- | --- |
| RT / LT | Accélérer / freiner, reculer |
| Stick gauche | Tourner |
| A | Braquage rapide |
| X | Frein à main |
| B | Burnout |
| LB / RB | Regarder à gauche / à droite |
| Y | Regarder derrière |
| Clic du stick droit | Caméra fixe |
| Croix haut / gauche | Klaxon / changer de vue |
| Back | Régulateur |
| Start | Pause |

Dans les menus : A valide, Y revient, B efface. Pour écrire un nom : haut et bas choisissent la lettre, A l'ajoute, B efface, **Start valide**, Y annule. Tout peut se changer dans les options.

## À savoir

- **Graphismes.** Lampes, brouillard, rétroviseur et soleil sont coupés au départ : montez le niveau dans les options.
- **Records.** À la fin d'un jeu de conduite, choisir **« Enter Score »**, puis **« Yes »** (« No » est choisi au départ). « Exit » n'enregistre rien. Aucun record n'est gardé avec les cheats qui facilitent le jeu.
- **Sauvegardes.** Dans le mode histoire, au motel : la télévision. L'histoire commence par l'épreuve du garage.
- **Los Angeles et New York** s'ouvrent avec l'histoire, ou avec le cheat « Open all cities ».
- **Les tunnels** ont un écho : Clay St au-dessus de Nob Hill à San Francisco, le Brooklyn-Battery Tunnel à New York. Il n'y en a pas à Miami ni à Los Angeles, seulement des toits et des garages.
- `config.dat`, `SAVES/` et `REPLAYDATA/USER/`, à côté de `default.xex`, sont ce que le joueur a fait : gardez-les lors d'une mise à jour. `deploy.py` n'y touche pas.
- `default.log`, à côté de `default.xex`, décrit la dernière partie.

## Compiler et continuer

[docs/PORTING.md](docs/PORTING.md) (en anglais) explique comment compiler, comment le portage fonctionne et comment le tester.

## Crédits

- [REDRIVER](https://github.com/OpenDriver2/REDRIVER), par les contributeurs d'OpenDriver2 : le jeu lui-même. Ses crédits sont dans [README.REDRIVER.md](README.REDRIVER.md).
- [ctr360](https://github.com/dougieprishpreed/ctr360), par dougieprishpreed : des parties du rendu et du code de la console.
- [REDRIVER2-X360](https://github.com/Dh0mp5eur/REDRIVER2-X360) : le portage de Driver 2 que celui-ci suit.
- [xSDK](https://github.com/xenosworks/xsdk), [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon) et [glslang-xenon](https://github.com/xenosworks/glslang-xenon), par xenosworks.
- [QEMU](https://www.qemu.org/) et [Mesa](https://www.mesa3d.org/), pour lancer et voir le jeu sur PC.

Portage fait par Dh0mp5eur avec [Claude](https://claude.com/claude-code) (Anthropic), qui en a écrit le code.

Licence : GPL-3.0, voir [LICENSE](LICENSE). *Driver* et ses fichiers appartiennent à leurs propriétaires. Ce projet n'est lié ni à eux ni à Microsoft, et ne contient aucun fichier du jeu.
