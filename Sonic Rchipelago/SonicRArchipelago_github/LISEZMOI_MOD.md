# Mod « Sonic R Archipelago » (v0.11) : menu tableau perso × course

Remplace le menu principal du jeu par un tableau : 10 persos en lignes, 5 courses en colonnes.
Chaque case a deux boutons :
- **Go** : lance la course avec ce perso.
- **Duel** : lance directement le **défi de déblocage de la course** (1 contre 1), avec ce perso :

| Course | Adversaire du duel (perso débloqué si tu gagnes) |
|---|---|
| Resort Island | Metal Sonic |
| Radical City | Tails Doll |
| Reactive Factory | Metal Knuckles |
| Regal Ruin | Egg Robo |
| Radiant Emerald | pas de duel (bouton grisé) |

Le bouton Duel est aussi grisé si le perso choisi est l'adversaire de la course. Les règles du duel et
le déblocage sont ceux du jeu (je ne les ai pas réécrits : je lance le défi comme le jeu le fait quand
tu l'acceptes). Pour les courses normales, les adversaires sont choisis comme dans le jeu.
La sauvegarde n'est pas touchée. Maj enfoncée en arrivant au menu = menus d'origine du jeu.
Fermer la fenêtre = retour à l'écran titre. Mieux vaut le mode **fenêtré** (case « Windowed »).

## Nouveautés v0.3
- **Options** : le bouton « Options (son...) » ouvre l'écran d'options d'origine du jeu (son, musique,
  résolution...), puis revient au tableau.
- **Langue** : bouton Français / English (mémorisé dans `SonicRArchipelago.ini`, par défaut la langue de Windows).
- **Randomizer** : la case « Randomizer » grise les persos et les courses non débloqués (lus dans l'état du
  jeu). Utile avec le client Archipelago, et aussi seule : tu débloques les persos en gagnant les duels.
- Duel : le journal détaille maintenant chaque étape (`SonicRArchipelago.log`), pour comprendre un échec.

## Nouveautés v0.4 (randomizer)
- Chaque **porte à rings** ouverte est écrite dans `ap_events.txt` (dossier du mod) : le client Archipelago
  la lit pour envoyer le check « Ring Door ».
- À chaque départ de course, le journal indique le nombre de portes : `course N : X porte(s) dont Y a rings`.
  Lance chaque course une fois et envoie-moi ces lignes (voir `RANDOMIZER_SOLO.md`).

## Nouveautés v0.11
- **Bouton Rev.** (4e bouton de chaque course) : lance le mode **Reverse** (la course à l'envers) avec le perso
  choisi. En mode Archipelago avec verrouillage, il reste grisé tant que l'objet « Unlock: Reverse - <course> »
  n'est pas reçu. Les boutons sont plus étroits (Go, Duel, Ball., Rev.) : le tableau est plus large.
- **Créateur de YAML** : cases « Reverse = checks » et « Reverse verrouillé ».

## Nouveautés v0.10
- **Portes** : les événements passent maintenant par `%APPDATA%\\SonicRArchipelago\\ap_events.txt` (même dossier que la
  console), et non plus par le dossier du mod. L'ancien chemin pouvait ne pas coïncider avec celui que le client
  cherchait : aucune porte n'était alors vue. Chaque porte (et chaque départ de course) écrit une ligne `[mod] ...`
  directement dans la console du jeu pour savoir tout de suite si le mod la voit.
- L'état du menu (mode Archipelago, statut) passe aussi par ce dossier partagé.
- **Créateur de YAML** : ballons par perso (0 à 25), anneaux par Ring Pack (1 à 999), DeathLink sur anneaux perdus
  et/ou course perdue.

## Nouveautés v0.9
- **Bouton Ballon** (3e bouton de chaque course) : lance le mode Ballon (5 ballons à prendre). Il est grisé comme
  les autres si le perso ou la course n'est pas débloqué.
- **Bouton Actualiser** : le client se reconnecte si besoin, redemande les objets et renvoie les checks détectés.
  Le bouton affiche « ... » pendant 1,5 s.
- **Portes à rings** : seules les portes ouvertes par le joueur 1 sont signalées (le jeu fait aussi ouvrir des
  portes aux adversaires). Chaque porte est numérotée et son coût est écrit dans `ap_events.txt`
  (`gate <course> <n> <coût>`), et `racegates` donne le nombre et les coûts au départ de chaque course.
- **Créateur de YAML** : cases portes à rings, mode Ballon (5 par perso) et DeathLink.
- Le tableau est plus large (3 boutons par course).

## Nouveautés v0.8
- **Le tableau se met à jour tout seul** (toutes les 0,4 s) : persos et courses grisés selon l'état du jeu, case
  Randomizer verrouillée et statut Archipelago, même si le tableau était déjà ouvert avant la connexion.
- Créateur de YAML : `coins_per_course` (2 par course si la case est cochée, **pas à Radiant Emerald**) ; décoché par
  défaut. Moins de checks = moins de Ring Packs.

## Nouveautés v0.7 : console Archipelago dans le jeu
Touche **F9** (ou bouton **Console (F9)** du tableau) : une fenêtre flottante, toujours au premier plan, qui
affiche tout ce que dit Archipelago : connexion, objets envoyés et reçus, **indices (hints)**, chat, erreurs.
- **Saisie** : tape en bas puis Entrée (ou *Envoyer*). Les `/commandes` du client (`/connect`, `/missing`,
  `/received`, `/hints`...) et les commandes serveur (`!hint <objet>`, `!getitem`...) marchent comme dans la
  console d'Archipelago ; le reste est envoyé comme message de chat.
- Le bouton **Indices** liste tes hints (à trouver / trouvés), via `/hints`.
- Elle s'ouvre toute seule quand le client se connecte. Fermer la fenêtre la masque (F9 la rouvre).
- Elle vit sur son propre thread : elle ne ralentit pas le jeu et reste utilisable pendant une course.
  **Mode fenêtré obligatoire** : en plein écran, une fenêtre Windows ne peut pas s'afficher par-dessus le jeu.
  Ce n'est pas un texte dessiné dans l'image du jeu (je n'ai pas pu le faire sans pouvoir tester).
- Échange par fichiers dans `%APPDATA%\\SonicRArchipelago` : `console.txt` (client -> jeu), `commands.txt`
  (jeu -> client).
- Le créateur de YAML vérifie qu'il y a au moins 13 checks (1 perso et 1 course au départ, 13 objets à trouver).

## Nouveautés v0.6 : fenêtre « Archipelago... »
Le bouton **Archipelago...** (en bas du tableau) ouvre une fenêtre avec :
- **Connexion** : serveur (`hôte:port`), nom du joueur (slot) et mot de passe. « Enregistrer et connecter »
  écrit ces réglages dans `%APPDATA%\\SonicRArchipelago\\connection.ini`. Le **Sonic R Client** les lit :
  il se connecte tout seul à son lancement, et aussi quand tu cliques sur ce bouton alors qu'il est ouvert
  (sinon tape `/connectini` dans le client).
- **Créer un YAML** : perso et course de départ, types de checks (émeraudes, déblocages, jetons, victoires,
  une victoire par perso), dossier `Players` d'Archipelago (facultatif). Le bouton écrit
  `SonicR_<nom>.yaml` dans ce dossier, ou dans le dossier du mod si tu n'en indiques pas.
  Le nom du joueur : 1 à 16 lettres, chiffres, `_` ou `-` (il sert aussi de nom de slot).
  Les portes à rings restent désactivées dans le YAML tant que leur nombre n'est pas renseigné.
- Les réglages sont mémorisés. Le mot de passe est stocké en clair dans ce fichier, sur ton PC.

## Nouveautés v0.5 (mode Archipelago)
- Le client Archipelago écrit `Locked=1` et `Status=...` dans `SonicRArchipelago.ini` : le tableau passe en mode
  randomizer imposé (persos et courses non reçus grisés, menus d'origine désactivés) et affiche
  « Archipelago : n/total checks » en bas. Quand le client se ferme, `Locked=0` et tout redevient libre.
  Si le client plante et laisse `Locked=1`, mets `Locked=0` dans ce fichier.
- Les 5 premiers persos (dont Dr. Robotnik) ne dépendent plus de l'état de déblocage du jeu (c'est la règle
  du jeu d'origine), seuls Metal Sonic, Tails Doll, Metal Knuckles, Egg Robo et Super Sonic en dépendent.

## 1. Compiler la DLL (obligatoire, je n'ai pas de compilateur Windows)
La DLL doit être en **32 bits**. Trois façons, de la plus simple à la plus lourde :
1. **GitHub Actions** (rien à installer) : voir `build-on-github.yml`.
2. **Visual Studio Community** (charge de travail « Développement Desktop en C++ »), puis ouvrir
   « x86 Native Tools Command Prompt for VS » et lancer `build_msvc.bat`.
3. **MinGW-w64 32 bits (i686)** dans le PATH, puis `build_mingw.bat`.

## 2. Installer
1. Copie ce dossier `SonicRArchipelago` (avec la DLL compilée à côté de `mod.ini`) dans `<Sonic R>\mods\`.
2. Lance le Sonic R Mod Manager, coche **Sonic R Archipelago**, puis *Save & Play*.
3. Au menu principal du jeu, le tableau s'affiche.

## En cas de problème
Le fichier `SonicRArchipelago.log` (dans le dossier du mod) dit si les 3 hooks se sont installés.
Si on y lit « ABANDON », ce n'est pas le SonicR.exe 2004 attendu : rien n'a été modifié.
Si le jeu plante, envoie-moi ce fichier et dis-moi quel bouton (Go ou Duel), quel perso et quelle course.

## Limites de la v0.2 (à tester en jeu : je n'ai pas pu le lancer)
- Les 10 persos sont jouables même s'ils sont verrouillés dans la sauvegarde.
- Pas encore relié au client Archipelago (étape suivante : griser les cases selon les items reçus).

## Mettre à jour la DLL déjà compilée par GitHub
Dans ton dépôt : ouvre `SonicRArchipelago.cpp`, clique sur le crayon, remplace tout par le nouveau fichier,
« Commit changes ». L'onglet Actions recompile tout seul : télécharge le nouvel artefact et remplace
`SonicRArchipelago.dll` dans `mods\SonicRArchipelago\` (jeu fermé). Mets aussi le nouveau `mod.ini`.
