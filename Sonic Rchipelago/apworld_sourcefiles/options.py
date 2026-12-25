from dataclasses import dataclass

from Options import Choice, DeathLink, DefaultOnToggle, PerGameCommonOptions, Range, Toggle


class StartingCharacter(Choice):
    """Personnage jouable au départ."""
    display_name = "Starting Character"
    option_sonic = 0
    option_tails = 1
    option_knuckles = 2
    option_amy = 3
    option_dr_robotnik = 4
    default = 0


class StartingCourse(Choice):
    """Course ouverte au départ (Radiant Emerald est toujours un item à trouver)."""
    display_name = "Starting Course"
    option_resort_island = 0
    option_radical_city = 1
    option_reactive_factory = 2
    option_regal_ruin = 3
    default = 0


class IncludeEmeralds(DefaultOnToggle):
    """Les 7 Chaos Emeralds sont des locations."""
    display_name = "Include Chaos Emeralds"


class IncludeCharacterUnlocks(DefaultOnToggle):
    """Débloquer un perso verrouillé dans le jeu est une location ; le perso devient un item."""
    display_name = "Include Character Unlock Checks"


class IncludeRaceWins(DefaultOnToggle):
    """Finir 1er une course est une location (objectif : toutes les gagner)."""
    display_name = "Include Race Wins"


class RacePerCharacter(Toggle):
    """Avec Include Race Wins : une victoire par perso et par course."""
    display_name = "Race Win Per Character"


class CoinsPerCourse(Range):
    """Nombre de jetons par course qui sont des checks (0 à 5). Plus il y a de checks, plus il y a de Ring Packs
    (objets de remplissage) : avec 0, la plupart des objets sont des persos et des courses."""
    display_name = "Coins Per Course"
    range_start = 0
    range_end = 5
    default = 0


class IncludeRingDoors(DefaultOnToggle):
    """Les 12 portes à rings (20 ou 50 anneaux) sont des locations."""
    display_name = "Include Ring Doors"


class IncludeReverseWins(DefaultOnToggle):
    """Finir 1er chaque course en mode Reverse (à l'envers) est une location : « Reverse Win: <course> » (5 checks)."""
    display_name = "Include Reverse Wins"


class LockReverseCourses(DefaultOnToggle):
    """Le mode Reverse de chaque course est verrouillé : il faut trouver l'objet « Unlock: Reverse - <course> »
    (5 objets de plus à trouver) pour pouvoir le lancer et en gagner le check."""
    display_name = "Lock Reverse Courses"


class BalloonsPerCharacter(Range):
    """Mode Ballon : nombre de ballons par perso qui sont des checks (0 à 25). « Balloon k (perso) » = avoir pris k
    ballons AU TOTAL avec ce perso, toutes parties Ballon confondues (5 ballons par partie : 25 = les 5 courses).
    Chaque unité ajoutée crée 10 checks (un par perso)."""
    display_name = "Balloons Per Character"
    range_start = 0
    range_end = 25
    default = 0


class RingPackRings(Range):
    """Nombre d'anneaux donnés par chaque Ring Pack reçu (au prochain départ de course, 999 au maximum)."""
    display_name = "Rings Per Ring Pack"
    range_start = 1
    range_end = 999
    default = 10


class DeathLinkRingLoss(DefaultOnToggle):
    """Avec DeathLink : perdre TOUS ses anneaux d'un coup en course envoie un DeathLink."""
    display_name = "DeathLink On Ring Loss"


class DeathLinkRaceLoss(DefaultOnToggle):
    """Avec DeathLink : perdre une course (finir autrement que 1er, duel compris) envoie un DeathLink."""
    display_name = "DeathLink On Race Loss"


@dataclass
class SonicROptions(PerGameCommonOptions):
    starting_character: StartingCharacter
    starting_course: StartingCourse
    include_emeralds: IncludeEmeralds
    include_character_unlocks: IncludeCharacterUnlocks
    include_race_wins: IncludeRaceWins
    race_per_character: RacePerCharacter
    coins_per_course: CoinsPerCourse
    include_ring_doors: IncludeRingDoors
    include_reverse_wins: IncludeReverseWins
    lock_reverse_courses: LockReverseCourses
    balloons_per_character: BalloonsPerCharacter
    death_link: DeathLink
    death_link_ring_loss: DeathLinkRingLoss
    death_link_race_loss: DeathLinkRaceLoss
    ring_pack_rings: RingPackRings
