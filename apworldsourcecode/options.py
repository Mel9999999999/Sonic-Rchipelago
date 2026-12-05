from dataclasses import dataclass

from Options import Choice, DefaultOnToggle, PerGameCommonOptions, Range, Toggle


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


class IncludeRingDoors(Toggle):
    """Les portes à rings sont des locations (nécessite DOOR_COUNTS renseigné dans data.py)."""
    display_name = "Include Ring Doors"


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
