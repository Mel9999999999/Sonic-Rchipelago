"""Données de Sonic R (PC, SonicR.exe MD5 d8e9ba55...). Adresses trouvées par analyse statique.

Les listes de persos et de courses suivent l'ORDRE DU JEU (indices dans la sauvegarde).
Ce qui n'est pas encore localisé dans l'exe (jetons, portes à rings, détection de victoire)
est désactivé par défaut (compteurs à 0 / options à False).
"""
from typing import NamedTuple, Optional, Tuple

GAME = "Sonic R"
BASE_ID = 7_730_000

# Ordre = table des noms de fantômes @0x456F34 = index du tableau d'états @0x752BE0.
CHARACTERS = ["Sonic", "Tails", "Knuckles", "Amy", "Dr. Robotnik", "Metal Sonic",
              "Tails Doll", "Metal Knuckles", "Egg Robo", "Super Sonic"]
# Les 5 premiers sont jouables d'emblée : le jeu ne teste l'état de déblocage que pour les persos 5 à 9
# (choix des adversaires en 0x430143). Dr. Robotnik est donc un perso de départ, pas un perso à débloquer.
BASE_CHARACTERS = CHARACTERS[:5]
LOCKED_CHARACTERS = CHARACTERS[5:]      # à débloquer dans le jeu : 4 duels + 7 émeraudes (Super Sonic)
# Ordre = n° de course du jeu (CurrentCourse = index + 1) = ordre des flags @0x752BCC. Vérifié :
# enum Courses du Mod Loader + table 0x45F1DC de l'exe (Reactive Factory = 3, Regal Ruin = 4).
COURSES = ["Resort Island", "Radical City", "Reactive Factory", "Regal Ruin", "Radiant Emerald"]
START_COURSES = COURSES[:4]             # flag = 1 dans une nouvelle sauvegarde
EMERALDS = 7                            # 7 flags @0x752C08
COINS_PER_COURSE = 5                    # jetons "Sonic Tokens" 0..5 par course (compteur @0x75356C)
NO_COIN_COURSES = {"Radiant Emerald"}   # pas de jetons dans cette course : aucun check "Coin" (sinon injouable)
# Portes à rings ("Ring Gates") par course. Le mod écrit dans son journal "course N : X porte(s) dont Y a
# rings" à chaque départ de course : reporte ici le "Y" de chaque course (0 = pas de porte / non mesuré).
DOOR_COUNTS = {"Resort Island": 0, "Radical City": 0, "Reactive Factory": 0, "Regal Ruin": 0,
               "Radiant Emerald": 0}
# Chaos Emerald k (1..7) -> course où elle se trouve (table 0x460704 de l'exe, vérifiée dans le code) :
# on ne la garde qu'en finissant la course en 1re position.
EMERALD_COURSES = ["Resort Island", "Radical City", "Radical City", "Regal Ruin", "Regal Ruin",
                   "Reactive Factory", "Reactive Factory"]

APWORLD_VERSION = "0.7"                 # vérifié par le client à la connexion (slot_data)

# Duel de déblocage de chaque perso verrouillé (0x41DF10) : adversaire -> course où on le défie.
DUEL_COURSE = {"Metal Sonic": "Resort Island", "Tails Doll": "Radical City",
               "Metal Knuckles": "Reactive Factory", "Egg Robo": "Regal Ruin"}
UNLOCK_REQUIRES: dict = {}              # conditions supplémentaires éventuelles (items), par perso
REQUIRED_CHARACTER: dict = {}           # ex: {"Chaos Emerald 3": "Knuckles"}

# Adresses (SonicR.exe : base 0x400000, sans ASLR). Bloc de sauvegarde actif = 0x8A8 octets @0x752BC8.
SAVE_BASE = 0x752BC8
ADDR_COURSE_FLAGS = 0x752BCC            # 5 dwords : 0 verrouillé, 1 ouvert
ADDR_CHAR_STATE = 0x752BE0              # 10 dwords : 0 verrouillé, 1 duel tenté, 2 débloqué
ADDR_EMERALDS = 0x752C08                # 7 dwords : 2 = émeraude obtenue
ADDR_PLAYER0_CHAR = 0x7B747A            # WORD : perso du joueur 1 en course
ADDR_COURSE_NO = 0x7AF13C               # DWORD : n° de course en cours (1..5), confirmé par le Mod Loader
ADDR_TOKENS = 0x75356C                  # DWORD : jetons pris dans la course en cours (0..5)
ADDR_PLAYER0_RINGS = 0x7B73A0           # WORD : rings du joueur 1 (PlayerData.RingCount)
ADDR_P0_FINISH = 0x7B73D4               # DWORD : rang d'arrivée du joueur 1 quand il a fini (-1 = 1er, -2 = 2e...)
ADDR_P0_LAP = 0x7B73E6                  # WORD : tour du joueur 1 (3 = course terminée)
ADDR_GAME_MODE = 0x769F24               # DWORD : 0 course normale, 3 défi, 4 duel
ADDR_TATTACK = 0x7BCB80                 # DWORD : 0 = pas de contre-la-montre
ADDR_PLAYER0_POSITION = 0x7B73E4        # WORD : classement du joueur 1 (1 = premier)

RING_PACK = "Ring Pack"                 # filler : rings ajoutés au joueur 1 (utile seulement en course)


class LocationData(NamedTuple):
    name: str
    course: str                         # nom de course, ou "Menu"
    kind: str                           # win_char | win | coin | door | emerald | unlock
    req_char: Optional[str] = None
    requires: Tuple[str, ...] = ()
    index: int = 0                       # n° du jeton dans la course (kind "coin")


def unlock_name(course: str) -> str:
    return f"Unlock: {course}"


def emerald_name(i: int) -> str:
    return f"Chaos Emerald {i}"


COURSE_UNLOCKS = [unlock_name(c) for c in COURSES]


EMERALD_COURSE_SET = sorted(set(EMERALD_COURSES), key=COURSES.index)


def _build_locations():
    out = []
    for c in COURSES:
        out.append(LocationData(f"{c} - Race Win", c, "win"))
        for ch in CHARACTERS:
            out.append(LocationData(f"{c} - Race Win ({ch})", c, "win_char", ch))
        for i in range(1, (0 if c in NO_COIN_COURSES else COINS_PER_COURSE) + 1):
            out.append(LocationData(f"{c} - Coin {i}", c, "coin", None, (), i))
        for i in range(1, DOOR_COUNTS.get(c, 0) + 1):
            out.append(LocationData(f"{c} - Ring Door {i}", c, "door"))
    for i in range(1, EMERALDS + 1):
        n = emerald_name(i)
        out.append(LocationData(n, EMERALD_COURSES[i - 1], "emerald", REQUIRED_CHARACTER.get(n)))
    for ch in LOCKED_CHARACTERS:
        # Duel : se joue dans la course de l'adversaire (région de course = course débloquée).
        # Super Sonic : les 7 émeraudes, donc les 4 courses qui en contiennent.
        if ch == "Super Sonic":
            course, req = "Menu", tuple(unlock_name(c) for c in EMERALD_COURSE_SET)
        else:
            course, req = DUEL_COURSE.get(ch, "Menu"), ()
        out.append(LocationData(f"Unlock {ch}", course, "unlock", None,
                                req + tuple(UNLOCK_REQUIRES.get(ch, []))))
    return out


LOCATIONS = _build_locations()
ITEM_NAMES = CHARACTERS + COURSE_UNLOCKS + [RING_PACK]
ITEM_IDS = {n: BASE_ID + i for i, n in enumerate(ITEM_NAMES)}
LOCATION_IDS = {l.name: BASE_ID + i for i, l in enumerate(LOCATIONS)}
ID_TO_ITEM = {v: k for k, v in ITEM_IDS.items()}
