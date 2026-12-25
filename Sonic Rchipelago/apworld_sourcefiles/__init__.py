from typing import Any, Dict

from BaseClasses import Item, ItemClassification, Location, Region
from worlds.AutoWorld import WebWorld, World
from worlds.generic.Rules import add_rule

from .data import (APWORLD_VERSION, BASE_CHARACTERS, CHARACTERS, COURSE_UNLOCKS, COURSES, GAME,
                   ITEM_IDS, LOCATION_IDS, LOCATIONS, REQUIRED_CHARACTER,
                   RING_PACK, START_COURSES, UNLOCK_REQUIRES, unlock_name,
                   REVERSE_UNLOCKS, reverse_unlock_name)
from .options import SonicROptions


class SonicRItem(Item):
    game = GAME


class SonicRLocation(Location):
    game = GAME


class SonicRWebWorld(WebWorld):
    theme = "grass"
    tutorials = []


class SonicRWorld(World):
    """Sonic R (PC) : courses, pièces, émeraudes et portes à rings."""
    game = GAME
    web = SonicRWebWorld()
    options_dataclass = SonicROptions
    options: SonicROptions
    item_name_to_id = dict(ITEM_IDS)
    location_name_to_id = dict(LOCATION_IDS)
    topology_present = False

    # ---------------------------------------------------------------- helpers
    def _active_kinds(self):
        o, kinds = self.options, set()
        if o.include_emeralds:
            kinds.add("emerald")
        if o.include_character_unlocks:
            kinds.add("unlock")
        if o.include_race_wins:
            kinds.add("win_char" if o.race_per_character else "win")
        if o.coins_per_course.value > 0:
            kinds.add("coin")
        if o.include_ring_doors:
            kinds.add("door")
        if o.balloons_per_character.value > 0:
            kinds.add("balloon")
        if o.include_reverse_wins:
            kinds.add("reverse")
        return kinds

    def _active_locations(self):
        kinds = self._active_kinds()
        coins, balloons = self.options.coins_per_course.value, self.options.balloons_per_character.value
        return [l for l in LOCATIONS if l.kind in kinds and (l.kind != "coin" or l.index <= coins)
                and (l.kind != "balloon" or l.index <= balloons)]

    def _goal_locations(self):
        """Objectif : toutes les victoires si actives, sinon les 7 émeraudes, sinon Super Sonic."""
        act = self._active_locations()
        for kind in ("win_char", "win", "emerald"):
            g = [l for l in act if l.kind == kind]
            if g:
                return g
        return [l for l in act if l.name == "Unlock Super Sonic"]

    def _classification(self, name: str) -> ItemClassification:
        if name in COURSE_UNLOCKS:
            return ItemClassification.progression
        if name in REVERSE_UNLOCKS:                           # ne bloque quelque chose que s'il y a des checks Reverse
            return (ItemClassification.progression if self.options.include_reverse_wins
                    else ItemClassification.useful)
        if name in CHARACTERS:
            needed = (bool(self.options.include_race_wins and self.options.race_per_character)
                      or self.options.balloons_per_character.value > 0
                      or name in set(REQUIRED_CHARACTER.values())
                      or any(name in r for r in UNLOCK_REQUIRES.values()))
            return ItemClassification.progression if needed else ItemClassification.useful
        return ItemClassification.filler

    def create_item(self, name: str) -> SonicRItem:
        return SonicRItem(name, self._classification(name), ITEM_IDS[name], self.player)

    def get_filler_item_name(self) -> str:
        return RING_PACK

    # ------------------------------------------------------------- generation
    def generate_early(self) -> None:
        self.start_char = BASE_CHARACTERS[self.options.starting_character.value]
        self.start_course = START_COURSES[self.options.starting_course.value]
        self.multiworld.push_precollected(self.create_item(self.start_char))
        self.multiworld.push_precollected(self.create_item(unlock_name(self.start_course)))

    def create_regions(self) -> None:
        menu = Region("Menu", self.player, self.multiworld)
        self.multiworld.regions.append(menu)
        active = self._active_locations()
        for course in ["Menu"] + COURSES:
            region = menu if course == "Menu" else Region(course, self.player, self.multiworld)
            for data in (l for l in active if l.course == course):
                loc = SonicRLocation(self.player, data.name, LOCATION_IDS[data.name], region)
                if data.req_char:
                    add_rule(loc, lambda s, c=data.req_char: s.has(c, self.player))
                if data.requires:
                    add_rule(loc, lambda s, r=data.requires: s.has_all(set(r), self.player))
                if data.kind == "reverse" and self.options.lock_reverse_courses:
                    add_rule(loc, lambda s, n=reverse_unlock_name(course): s.has(n, self.player))
                region.locations.append(loc)
            if course == "Menu":
                continue
            self.multiworld.regions.append(region)
            menu.connect(region, f"Menu -> {course}",
                         lambda s, c=course: s.has(unlock_name(c), self.player))

    def create_items(self) -> None:
        pool = [self.create_item(c) for c in CHARACTERS if c != self.start_char]
        pool += [self.create_item(unlock_name(c)) for c in COURSES if c != self.start_course]
        if self.options.lock_reverse_courses:                 # aucun mode Reverse débloqué au départ
            pool += [self.create_item(n) for n in REVERSE_UNLOCKS]
        n_locations = len(self._active_locations())
        if not n_locations:
            raise Exception("Sonic R: active au moins un type de location.")
        # On démarre toujours avec exactement 1 perso et 1 course : s'il y a trop peu de checks pour placer tous les
        # autres items, on refuse de générer plutôt que d'offrir des persos ou des courses en plus.
        if len(pool) > n_locations:
            raise Exception(
                f"Sonic R : {len(pool)} items (persos et courses à trouver) mais seulement {n_locations} checks. "
                "Active d'autres types de checks (jetons, victoires de course...) : il en faut au moins "
                f"{len(pool)}.")
        pool += [self.create_item(RING_PACK) for _ in range(n_locations - len(pool))]
        self.multiworld.itempool += pool

    def set_rules(self) -> None:
        goal = [self.multiworld.get_location(l.name, self.player) for l in self._goal_locations()]
        self.multiworld.completion_condition[self.player] = \
            lambda state: all(loc.can_reach(state) for loc in goal)

    def fill_slot_data(self) -> Dict[str, Any]:
        return {
            "start_character": self.start_char,
            "start_course": self.start_course,
            "win_locations": [LOCATION_IDS[l.name] for l in self._goal_locations()],  # = objectif
            "apworld_version": APWORLD_VERSION,
            "death_link": bool(self.options.death_link),
            "lock_reverse": bool(self.options.lock_reverse_courses),
            "death_link_ring_loss": bool(self.options.death_link_ring_loss),
            "death_link_race_loss": bool(self.options.death_link_race_loss),
            "ring_pack_rings": self.options.ring_pack_rings.value,
        }


def _register_launcher_component() -> None:
    """Ajoute "Sonic R Client" au Launcher (versions installée et source)."""
    try:
        from worlds.LauncherComponents import Component, Type, components, launch_subprocess

        def launch_client(*args):
            from .client import launch
            launch_subprocess(launch, name="SonicRClient")

        components.append(Component("Sonic R Client", func=launch_client,
                                    component_type=Type.CLIENT))
    except Exception:
        pass   # ne jamais casser la génération si le Launcher change d'API


_register_launcher_component()
