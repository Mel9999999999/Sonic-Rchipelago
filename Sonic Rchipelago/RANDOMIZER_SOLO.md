# Sonic R × Archipelago : mode d'emploi (solo ou multiworld)

## Ce que fait le randomizer
Les **items** sont mélangés dans les **checks** du jeu :
- Items : les 10 persos, les 5 courses (Radiant Emerald comprise) et des **Ring Packs** (rings donnés en course).
  Les Ring Packs sont le remplissage : plus il y a de checks, plus il y en a. Avec les réglages par défaut
  (17 checks) ils font 4 objets sur 17 ; avec 2 jetons par course (25 checks) 12 sur 25 ; avec 5 jetons
  par course (37 checks) 24 sur 37. Garde `coins_per_course` bas si tu veux surtout des persos et des courses.
- Checks : victoires de course (finir 1er), Chaos Emeralds (7), déblocages de persos (les 4 duels + Super Sonic),
  jetons (0 à 5 par course, **pas à Radiant Emerald** qui n'en a pas) et portes à rings (dès que leur nombre est renseigné, voir plus bas).
- **Tu commences toujours avec exactement 1 perso et 1 course** (ceux de ton YAML). Les 9 autres persos et les
  4 autres courses sont des items à trouver, Radiant Emerald comprise. La génération refuse un YAML qui n'a pas
  assez de checks (il en faut au moins 13) plutôt que de t'offrir des persos ou des courses en plus.
- Objectif : gagner toutes les courses (ou les 7 émeraudes si les victoires sont désactivées).

## Lancer une partie (solo) : tout depuis le mod
1. Installe `sonic_r.apworld` (double-clic) et la DLL du mod v0.6 (`mods\SonicRArchipelago`), puis lance le jeu
   via le Mod Manager (jeu en mode fenêtré).
2. Au menu, clique sur **Archipelago...**. Remplis le **nom du joueur**, choisis tes options, indique le dossier
   `Players` d'Archipelago (facultatif) et clique sur **Créer le YAML**. Le fichier `SonicR_<nom>.yaml` est écrit.
   (À défaut, copie-le toi-même dans le dossier `Players`.)
3. Launcher d'Archipelago : **Generate** (un `AP_....zip` apparaît dans `output`), puis **Host Game** sur ce
   fichier (serveur sur le port 38281).
4. Dans la fenêtre **Archipelago...** du mod : serveur `localhost:38281`, même nom de joueur, puis
   **Enregistrer et connecter**.
5. Launcher : **Sonic R Client**. Il se connecte tout seul avec ces réglages (ou tape `/connectini`). Il affiche
   « SonicR.exe détecté et vérifié » puis « Profil du jeu remis à zéro ».
6. La **console** s'ouvre (touche **F9** pour l'afficher ou la masquer) : tu y vois la connexion, les objets, les
   indices et le chat, et tu peux y taper `/commandes`, `!hint <objet>` ou du chat, sans quitter le jeu.
7. Au menu, le tableau passe en **mode Archipelago** : seuls les persos et courses reçus sont jouables, les menus
   d'origine sont désactivés, et l'état « Archipelago : n/total checks » s'affiche.
   Bouton **Duel** = défi de déblocage de la course ; le gagner envoie le check « Unlock <perso> ».

## La console dans le jeu
- **F9** ou bouton *Console (F9)* du tableau : affiche ou masque la fenêtre (jeu en **mode fenêtré**).
- Elle montre tout ce que dit Archipelago : connexion, objets envoyés/reçus, indices, chat.
- Saisie : `/connect hôte:port`, `/connectini` (réglages enregistrés), `/missing`, `/received`, `/hints`,
  `!hint <objet>`, `!getitem`, ou n'importe quel message de chat. Le bouton **Indices** liste tes hints.
- Ce n'est pas du texte dessiné dans l'image du jeu mais une fenêtre flottante au premier plan.

## Multiworld (avec des amis)
Chacun crée son YAML avec la fenêtre **Archipelago...** du mod (un nom de joueur différent). L'hôte met tous les YAML dans `Players`, fait **Generate**,
**Host Game** (ou héberge sur archipelago.gg), et chacun fait `/connect adresse:port` avec son nom.
Chacun doit installer le **même** `sonic_r.apworld` (le client le vérifie à la connexion).

## Ce que le client vérifie et empêche
- **Version du jeu** : il compare 6 séquences d'octets de `SonicR.exe` avec la version 2004 attendue et
  n'écrit **rien** en mémoire si elles diffèrent.
- **Version de l'apworld** : une seed générée avec un autre apworld est signalée à la connexion.
- **Profil neuf** à chaque lancement du jeu : persos, courses, émeraudes et duels remis à zéro, puis seuls les
  items reçus sont activés. Une ancienne sauvegarde ne peut donc pas envoyer de faux checks.
- **Persos et courses non reçus** : verrouillés en permanence (réécrits toutes les 0,2 s).
- **Déblocages** : un duel gagné compte même si le perso a déjà été reçu (bit de la course dans `0x7AF0C9`).
- **Connexion refusée** (mauvais nom, mot de passe, mauvaise seed) : le message explique quoi vérifier.
- **Contournements fermés** : en mode Archipelago, pas de menus d'origine (Maj ignorée) et la case Randomizer
  est imposée. En quittant le client, le menu repasse en mode libre.

## Compter les portes à rings (une seule fois)
À chaque départ de course, le mod écrit dans `SonicRArchipelago.log` : `course N : X porte(s) dont Y a rings`.
Lance chaque course une fois et envoie-moi le log (ou les 5 valeurs « Y ») : je renseigne `DOOR_COUNTS`, et
tu pourras activer `include_ring_doors`. Courses : 1 Resort Island, 2 Radical City, 3 Reactive Factory,
4 Regal Ruin, 5 Radiant Emerald.

## Premier test conseillé (10 minutes)
1. Génère la seed du YAML d'exemple, connecte le client, lance le jeu. Vérifie : persos grisés sauf le tien.
2. Gagne une course avec ton perso : le client doit afficher « 1 check(s) envoyé(s) » (la victoire).
3. Lance un duel : à la victoire, « Unlock Metal Sonic » (ou autre) part, et le perso ne devient jouable que
   si son item est arrivé.
4. Ramasse un jeton : un « Coin » part. Ferme et relance le client : rien ne doit être renvoyé deux fois.

## Ring Packs : pourquoi il y en a autant ?
Les **Ring Packs** (10 anneaux, donnés au prochain départ de course) sont le remplissage : il faut autant d'objets
que de checks, et il n'y a que 13 objets utiles (9 persos, 4 courses). Plus tu actives de checks, plus la part de
Ring Packs monte (objets de ton monde, répartis entre tous les joueurs) :

| Réglages | Checks | Ring Packs |
|---|---|---|
| par défaut (émeraudes, déblocages, victoires, 12 portes, Reverse verrouillé + 5 victoires Reverse) | 34 | 16 (47 %) |
| Reverse non verrouillé | 34 | 21 (61 %) |
| sans portes ni Reverse | 17 | 4 (23 %) |
| + 5 ballons par perso | 84 | 66 (78 %) |
| + 25 ballons par perso (les 5 courses) | 284 | 266 (93 %) |

Le tableau du jeu et `/items` affichent le nombre de Ring Packs **reçus** et les anneaux **en attente** (donnés au
prochain départ de course, 999 au maximum). Si un tracker affiche un autre nombre, compare avec `/items`.

## Portes à rings (12 checks)
Chaque porte est un check « Ring Door n » de sa course : Resort Island 2 (20 et 50 anneaux), Radical City 3
(20, 50, 20), Reactive Factory 3 (50, 50, 20), Regal Ruin 2 (20, 50), Radiant Emerald 2 (50, 50 : les raccourcis).
- Seules les portes ouvertes **par toi** comptent (le jeu fait aussi ouvrir des portes aux adversaires : ignorées).
- Les numéros suivent l'ordre du tableau de portes du jeu ; la console écrit « Porte à rings n°2 de Resort Island
  ouverte (50 anneaux) ». `/doors` liste ce que cache chaque porte et celles déjà ouvertes.
- Au départ de chaque course, le client compare les coûts annoncés par le jeu avec ceux attendus et avertit si
  ça ne correspond pas.

## Si les portes ne se déclenchent pas
Les événements passent par `%APPDATA%\\SonicRArchipelago\\ap_events.txt` (plus par le dossier du jeu).
1. Ouvre une porte : la console du jeu (F9) doit afficher **`[mod] Resort Island : porte a rings n.2 (50 anneaux)
   ouverte par toi`**. Si elle n'apparaît pas, le mod ne voit pas la porte : envoie-moi `SonicRArchipelago.log`
   (lignes contenant « porte »).
2. Si la ligne `[mod]` apparaît mais pas le check côté client : tape `/diag` (chemin du fichier, portes vues).
   Une porte ouverte par un adversaire est signalée `[mod] un adversaire a ouvert la porte ... (ignoree)`.
3. Au départ de chaque course, `[mod] course N : X porte(s) a rings detectee(s) (couts : ...)` confirme que le mod
   lit bien le tableau de portes.

## Mode Reverse (options `include_reverse_wins` et `lock_reverse_courses`)
Bouton **Rev.** de chaque course : mode Reverse du contre-la-montre (la course à l'envers, seul).
- **Checks** (`include_reverse_wins`, 5) : **« Reverse Win: <course> »** = finir 1er la course en Reverse. La partie
  doit avoir été vue depuis son départ (une victoire restée en mémoire ne compte pas).
- **Verrouillage** (`lock_reverse_courses`) : le Reverse de chaque course est un **objet** à trouver
  (**« Unlock: Reverse - <course> »**, 5 objets). Tant qu'il n'est pas reçu, le bouton **Rev.** de cette course est
  grisé dans le tableau et le check est inaccessible dans la logique. Au départ, aucun Reverse n'est débloqué.
  Ces objets remplacent des Ring Packs : c'est un bon moyen d'avoir moins de remplissage.
- Les deux options sont indépendantes (on peut verrouiller sans checks, ou l'inverse).

## Mode Ballon (option `balloons_per_character`, 0 à 25)
Bouton **Ballon** de chaque course : mode contre-la-montre Ballon (5 ballons apparaissent parmi 17, prendre le
5e termine la course). Les checks sont **« Balloon k (perso) »** : avoir pris **k ballons au total** avec ce perso,
toutes parties Ballon et toutes courses confondues (le client additionne les ballons de chaque partie et garde le
total, même si tu fermes le jeu). `balloons_per_character: 5` = une partie complète par perso ; `25` = les 5 courses
(5 ballons x 5). Chaque unité ajoute 10 checks (un par perso). Une partie ne compte que si le client l'a vue
démarrer (compteur à 0).

## DeathLink (option `death_link`)
Sonic R n'a pas de mort : le DeathLink porte sur les **anneaux** et les **courses**.
- **Reçu** : tu perds tous tes anneaux (si tu es en course ; sinon dans les 30 s après le départ).
- **Envoyé** (chaque déclencheur se règle) :
  - `death_link_ring_loss` : tu perds **tous** tes anneaux d'un coup en course (un coup reçu avec moins de 50
    anneaux les met à 0). Pas d'envoi pour une porte ouverte, un DeathLink reçu ou un départ de course.
  - `death_link_race_loss` : tu **perds une course** = tu la termines autrement que 1er (duel compris).
  15 s entre deux envois pour les anneaux, 5 s pour les courses.
- `/deathlink` l'active ou le coupe pour la session.

## Anneaux par Ring Pack (option `ring_pack_rings`, 1 à 999)
Chaque Ring Pack reçu donne ce nombre d'anneaux (par défaut 10), au prochain départ de course ; 999 au maximum.
`/items` affiche le total et ce qui est en attente.

## Bouton Actualiser
Bouton **Actualiser** du tableau (ou `/refresh`) : reconnecte si le client n'est plus connecté, redemande tous les
objets au serveur, **renvoie** au serveur tous les checks déjà détectés et refait la vérification des identifiants.
À utiliser si un objet semble manquant ou si un check n'apparaît pas sur le tracker.

## Même apworld pour tout le monde (important en multiworld)
L'apworld actuel est la **version 0.10** : elle a changé les identifiants des checks (jetons de Radiant Emerald
retirés). **Tous les joueurs** doivent installer le même `sonic_r.apworld` et la seed doit être **regénérée**
avec. Si ce n'est pas le cas, le client le détecte à la connexion (« L'apworld de cette seed n'est PAS le même »)
et n'applique rien, pour ne pas te donner de mauvais objets (par exemple des Ring Packs à la place de persos).
`/diag` dans la console affiche si les identifiants sont vérifiés.

## Le tableau se met à jour tout seul
Le tableau du jeu relit l'état toutes les 0,4 s : après la connexion, il ne montre plus que le perso et la
course reçus, grise le reste, verrouille la case Randomizer et affiche « Archipelago : n/total checks ».
(Avant la v0.8, il restait figé sur l'état d'avant la connexion.)

## Connexion : nom du joueur et commandes de secours
- Le client utilise le serveur et le nom de joueur enregistrés dans « Archipelago... ». Si tu te connectes à
  **une autre salle**, il oublie l'ancien nom et te le redemande ; tu peux aussi taper `/slot <nom>` puis
  `/connect hôte:port`.
- « Invalid Slot » = le nom n'existe pas dans cette salle : il doit être identique à celui du YAML
  (majuscules comprises). Le client explique l'erreur au lieu de s'arrêter.
- `/diag` : état de la connexion, du jeu, des identifiants et des réglages enregistrés.
- Une erreur interne n'arrête plus le client : elle est écrite dans la console et il continue.

## « Connection refused » / serveur introuvable
Le client teste le port avant de se connecter et l'écrit dans la console. Message « Aucun serveur Archipelago
n'écoute sur localhost:XXXXX » = rien ne tourne sur ce port :
- La fenêtre du **serveur** (Launcher > Host Game) doit rester ouverte pendant la partie ; elle affiche le port
  utilisé (38281 par défaut). Mets exactement ce port dans « Archipelago... ».
- Si la partie est hébergée sur **archipelago.gg**, le serveur n'est pas `localhost` : mets `archipelago.gg:XXXXX`.
- Le nom du joueur doit être exactement celui du YAML (majuscules comprises).

## Si quelque chose ne marche pas
- `sonic_r.apworld` ne génère pas : copie-moi l'erreur de Generate (je n'ai pas pu le tester avec le vrai
  Archipelago).
- Rien ne part quand tu gagnes : dis-moi la course, le perso et ce que le client affiche.
- Portes : le client lit `mods\SonicRArchipelago\ap_events.txt` (retrouvé via le chemin du jeu) ; sinon,
  renseigne `events_path` dans `sonicr_memory_map.json`.
