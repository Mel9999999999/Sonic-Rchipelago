"""Client Archipelago pour Sonic R (PC), lancé depuis le Launcher ("Sonic R Client").

Aucune dépendance externe (accès mémoire via winmem.py).
Les adresses sont lues dans sonicr_memory_map.json (généré au 1er lancement).
"""
import asyncio
import collections
import configparser
import copy
import json
import logging
import os
import re
import struct
import subprocess
import time

import Utils
from CommonClient import (ClientCommandProcessor, CommonContext, get_base_parser,
                          gui_enabled, logger, server_loop)
from NetUtils import ClientStatus

from .data import (ADDR_CHAR_STATE, ADDR_COURSE_FLAGS, ADDR_COURSE_NO, ADDR_EMERALDS, ADDR_GAME_MODE,
                   ADDR_P0_BALLOONS, ADDR_P0_FINISH, ADDR_P0_LAP, ADDR_PLAYER0_CHAR, ADDR_PLAYER0_RINGS,
                   ADDR_TATTACK, ADDR_TOKENS, APWORLD_VERSION, BASE_CHARACTERS, CHARACTERS, COURSES, DOOR_COSTS,
                   DOOR_NOTES, DUEL_COURSE, REVERSE_UNLOCKS, EMERALDS, GAME, ID_TO_ITEM, ITEM_IDS, LOCATION_IDS, LOCATIONS,
                   RING_PACK, unlock_name)
from .winmem import ProcessMemory

MAP_FILE = Utils.user_path("sonicr_memory_map.json")
STATE_FILE = Utils.user_path("sonicr_ap_state.json")
FMT = {"u8": "<B", "u16": "<H", "u32": "<I", "i32": "<i"}


MAP_VERSION = 10

# Octets de SonicR.exe (2004, MD5 d8e9ba55...) : vérifiés avant toute écriture en mémoire.
# Ils sont dans des fonctions que le mod ne modifie pas (il ne remplace que des appels).
SIGNATURES = {
    0x42FBE0: bytes.fromhex("83ec185355565768"), 0x430960: bytes.fromhex("5355565768f0f54500"),
    0x41DF10: bytes.fromhex("8b0d3cf17a0083ec"), 0x41DA40: bytes.fromhex("a1249f760083ec10"),
    0x43AA60: bytes.fromhex("83ec08535556576a"), 0x441AF0: bytes.fromhex("8b4424048b0dc031"),
}
ADDR_DUEL_WON = 0x7AF0C9      # octet : bit (2 << (n° de course - 1)) = duel gagné dans cette course
ADDR_DUEL_LOST = 0x7AF0CA
ADDR_RUNTIME_EMERALDS = 0x5018C4


def conn_ini_path() -> str:
    """Réglages écrits par le menu du mod (fenêtre « Archipelago... ») : %APPDATA%\\SonicRArchipelago\\connection.ini"""
    base = os.environ.get("APPDATA") or ""
    return os.path.join(base, "SonicRArchipelago", "connection.ini") if base else ""


def shared_path(name: str) -> str:
    """Fichiers échangés avec la console du jeu : %APPDATA%\\SonicRArchipelago\\<name>."""
    base = os.environ.get("APPDATA") or ""
    if not base:
        return ""
    folder = os.path.join(base, "SonicRArchipelago")
    try:
        os.makedirs(folder, exist_ok=True)
    except OSError:
        return ""
    return os.path.join(folder, name)


_ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")


def trim_console(max_bytes: int = 1_000_000, keep: int = 100_000) -> None:
    path = shared_path("console.txt")
    try:
        if path and os.path.exists(path) and os.path.getsize(path) > max_bytes:
            with open(path, "rb") as f:
                f.seek(-keep, os.SEEK_END)
                tail = f.read()
            tail = tail[tail.find(b"\n") + 1:]
            with open(path, "wb") as f:
                f.write(tail)
    except OSError:
        pass


class ConsoleLogHandler(logging.Handler):
    """Recopie les messages du client (connexion, erreurs...) dans la console du jeu."""

    def __init__(self, ctx):
        super().__init__(level=logging.INFO)
        self.ctx = ctx

    def emit(self, record):
        try:
            self.ctx.console_write(record.getMessage())
        except Exception:
            pass


def split_server(server: str):
    """'ws://hote:port', 'hote:port' ou 'hote' -> (hote, port). Port 38281 par défaut."""
    text = server.strip()
    for scheme in ("wss://", "ws://", "archipelago://"):
        if text.lower().startswith(scheme):
            text = text[len(scheme):]
    text = text.split("/")[0]
    host, sep, port = text.rpartition(":")
    if sep and port.isdigit():
        return host, int(port)
    return text, 38281


async def port_open(host: str, port: int, timeout: float = 3.0) -> bool:
    try:
        _, writer = await asyncio.wait_for(asyncio.open_connection(host, port), timeout)
        writer.close()
        return True
    except (OSError, asyncio.TimeoutError):
        return False


def read_connection() -> dict:
    out = {"server": "", "slot": "", "password": "", "request": "", "refresh": ""}
    path = conn_ini_path()
    if not path or not os.path.exists(path):
        return out
    try:
        ini = configparser.RawConfigParser()
        ini.read(path, encoding="utf-8")
        for key in out:
            out[key] = ini.get("Connection", key, fallback="").strip()
    except Exception as ex:
        logger.debug(f"connection.ini illisible : {ex}")
    return out


def default_map() -> dict:
    """Carte préremplie avec les adresses trouvées dans SonicR.exe (analyse statique)."""
    hx = lambda a: f"0x{a:X}"
    todo = lambda **k: {"addr": None, "type": "u8", **k}
    locs = {}
    for l in LOCATIONS:
        if l.kind in ("win_char", "win"):
            # Victoire = course normale terminée (tour 3) en 1re position (rang d'arrivée -1) ; la
            # condition reste vraie jusqu'au départ de la course suivante.
            conds = []
            if l.kind == "win_char":
                conds.append({"addr": hx(ADDR_PLAYER0_CHAR), "type": "u16",
                              "eq": CHARACTERS.index(l.req_char), "note": "perso du joueur 1"})
            conds += [
                {"addr": hx(ADDR_COURSE_NO), "type": "u32", "eq": COURSES.index(l.course) + 1,
                 "note": "n° de course (1..5)"},
                {"addr": hx(ADDR_P0_LAP), "type": "u16", "eq": 3, "note": "tour 3 atteint = course finie"},
                {"addr": hx(ADDR_P0_FINISH), "type": "u32", "eq": 0xFFFFFFFF, "note": "arrivé 1er"},
                {"addr": hx(ADDR_GAME_MODE), "type": "u32", "eq": 0, "note": "course normale"},
                {"addr": hx(ADDR_TATTACK), "type": "u32", "eq": 0, "note": "pas contre-la-montre"},
            ]
            locs[l.name] = {"all": conds, "armed": "race"}   # compte seulement si on a vu la course démarrer
        elif l.kind == "emerald":
            i = int(l.name.rsplit(" ", 1)[1]) - 1
            locs[l.name] = {"addr": hx(ADDR_EMERALDS + 4 * i), "type": "u32", "min": 2}
        elif l.kind == "unlock":
            ch = l.name[len("Unlock "):]
            if ch == "Super Sonic":             # les 7 émeraudes de la sauvegarde à 2
                locs[l.name] = {"all": [{"addr": hx(ADDR_EMERALDS + 4 * k), "type": "u32", "min": 2}
                                        for k in range(EMERALDS)]}
            else:                               # duel gagné : bit de la course dans 0x7AF0C9
                cid = COURSES.index(DUEL_COURSE[ch]) + 1
                locs[l.name] = {"addr": hx(ADDR_DUEL_WON), "type": "u8", "mask": 2 << (cid - 1), "min": 1,
                                "note": f"duel de la course {cid}"}
        elif l.kind == "coin":                  # jeton n°k pris pendant une course de cette course
            k = int(l.name.rsplit(" ", 1)[1])
            locs[l.name] = {"all": [
                {"addr": hx(ADDR_COURSE_NO), "type": "u32", "eq": COURSES.index(l.course) + 1,
                 "note": "n° de course"},
                {"addr": hx(ADDR_TOKENS), "type": "u32", "min": k, "note": "jetons pris (0..5)"}],
                "armed": "tokens"}      # compte seulement si on a vu le compteur à 0 au départ de la course
        elif l.kind == "reverse":               # Reverse (TAttack 1) : course terminée 1er, vue depuis son départ
            locs[l.name] = {"all": [
                {"addr": hx(ADDR_TATTACK), "type": "u32", "eq": 1, "note": "mode Reverse"},
                {"addr": hx(ADDR_GAME_MODE), "type": "u32", "eq": 2, "note": "contre-la-montre"},
                {"addr": hx(ADDR_COURSE_NO), "type": "u32", "eq": COURSES.index(l.course) + 1},
                {"addr": hx(ADDR_P0_LAP), "type": "u16", "eq": 3, "note": "course finie"},
                {"addr": hx(ADDR_P0_FINISH), "type": "u32", "eq": 0xFFFFFFFF, "note": "arrivé 1er"}],
                "armed": "reverse"}
        elif l.kind == "balloon":               # mode Ballon (TAttack 3) : k ballons pris avec ce perso
            # total de ballons pris avec ce perso, toutes parties Ballon confondues (compté par le client)
            locs[l.name] = {"balloon_total": [CHARACTERS.index(l.req_char), l.index]}
        elif l.kind == "door":                  # porte n° k de la course, signalée par le mod (ap_events.txt)
            k = int(l.name.rsplit(" ", 1)[1])
            locs[l.name] = {"event": f"gate {COURSES.index(l.course) + 1} {k}"}
        else:
            locs[l.name] = todo(min=1)
    items = {}
    for i, c in enumerate(CHARACTERS):
        items[c] = {"addr": hx(ADDR_CHAR_STATE + 4 * i), "type": "u32", "value": 2, "lock_value": 0}
    for k, c in enumerate(COURSES):
        items[unlock_name(c)] = {"addr": hx(ADDR_COURSE_FLAGS + 4 * k), "type": "u32",
                                 "value": 1, "lock_value": 0}
    items[RING_PACK] = {"addr": hx(ADDR_PLAYER0_RINGS), "type": "u16", "add": 10, "max": 999}
    return {"map_version": MAP_VERSION, "process": "SonicR.exe", "game_path": "", "events_path": "",
            "locations": locs, "items": items}


def load_map() -> dict:
    if os.path.exists(MAP_FILE):
        try:
            with open(MAP_FILE, encoding="utf-8") as f:
                old = json.load(f).get("map_version", 1)
        except Exception:
            old = 0
        if old < MAP_VERSION:
            os.replace(MAP_FILE, MAP_FILE + ".bak")
            logger.info(f"Ancien fichier d'adresses sauvegardé en {MAP_FILE}.bak")
    if not os.path.exists(MAP_FILE):
        with open(MAP_FILE, "w", encoding="utf-8") as f:
            json.dump(default_map(), f, indent=2, ensure_ascii=False)
        logger.info(f"{MAP_FILE} créé : remplis les adresses puis relance.")
    logger.info(f"Fichier d'adresses : {MAP_FILE}")
    with open(MAP_FILE, encoding="utf-8") as f:
        return json.load(f)


class GameMemory:
    def __init__(self, process: str):
        self.process, self.pm, self.base = process, None, 0

    def attach(self) -> bool:
        try:
            self.pm = ProcessMemory(self.process)
            self.base = self.pm.base
            return True
        except Exception:
            self.pm = None
            return False

    def exe_dir(self):
        try:
            return self.pm.exe_dir() if self.pm is not None else None
        except Exception:
            return None

    def detach(self) -> None:
        if self.pm is not None:
            try:
                self.pm.close()
            except Exception:
                pass
        self.pm = None

    def _addr(self, e: dict) -> int:
        a = e["addr"]
        a = int(a, 16) if isinstance(a, str) else int(a)
        return a + (self.base if e.get("relative") else 0)

    def read(self, e: dict) -> int:
        fmt = FMT[e.get("type", "u8")]
        return struct.unpack(fmt, self.pm.read_bytes(self._addr(e), struct.calcsize(fmt)))[0]

    def write(self, e: dict, value: int) -> None:
        data = struct.pack(FMT[e.get("type", "u8")], value)
        self.pm.write_bytes(self._addr(e), data)


def parts(e: dict) -> list:
    return e["all"] if "all" in e else [e]


def configured(e: dict) -> bool:
    if "event" in e or "balloon_total" in e:       # pas lus directement en mémoire
        return True
    return all(p.get("addr") is not None for p in parts(e))


def holds(mem, e: dict) -> bool:
    """Toutes les conditions de l'entrée sont vraies (eq = égal, min = au moins)."""
    for p in parts(e):
        v = mem.read(p)
        if "mask" in p:
            v &= p["mask"]
        if not (v == p["eq"] if "eq" in p else v >= p.get("min", 1)):
            return False
    return True


def check_map(cfg: dict) -> None:
    """Réservé (les déblocages ne lisent plus les flags écrits par le client)."""
    return


def verify_game(mem) -> list:
    """Retourne les adresses dont les octets ne correspondent pas au SonicR.exe 2004 attendu."""
    bad = []
    for addr, expected in SIGNATURES.items():
        try:
            if mem.pm.read_bytes(addr, len(expected)) != expected:
                bad.append(addr)
        except Exception:
            bad.append(addr)
    return bad


class SonicRCommandProcessor(ClientCommandProcessor):
    def _cmd_status(self):
        """Persos/courses reçus et nombre de checks envoyés."""
        ctx = self.ctx
        got = {ID_TO_ITEM.get(i.item) for i in ctx.items_received}
        logger.info("Persos : " + ", ".join(c for c in CHARACTERS if c in got))
        logger.info("Courses : " + ", ".join(c for c in COURSES if unlock_name(c) in got))
        logger.info(f"Checks : {len(ctx.checked_locations | ctx.locations_checked)}/{len(ctx.missing_locations | ctx.checked_locations)}")
        logger.info("Jeu attaché : " + ("oui" if ctx.mem.pm else "non"))

    def _cmd_map(self):
        """Combien d'adresses sont configurées dans le fichier de mapping."""
        m = self.ctx.cfg
        for part in ("locations", "items"):
            ok = sum(configured(e) for e in m[part].values())
            logger.info(f"{part}: {ok}/{len(m[part])} adresses configurées")
        check_map(m)

    def _cmd_refresh(self):
        """Actualise : reconnecte si besoin, redemande les objets et renvoie les checks détectés."""
        asyncio.create_task(self.ctx.refresh_all(), name="refresh")

    def _cmd_items(self):
        """Objets reçus par type (Ring Packs compris) et anneaux en attente d'être donnés en course."""
        ctx = self.ctx
        counts = collections.Counter(ID_TO_ITEM.get(i.item, f"inconnu {i.item}") for i in ctx.items_received)
        if not counts:
            logger.info("Aucun objet reçu pour l'instant.")
            return
        for name, n in sorted(counts.items(), key=lambda kv: (kv[0] == RING_PACK, kv[0])):
            extra = ""
            if name == RING_PACK:
                add = ctx.ring_pack_amount or ctx.cfg["items"].get(RING_PACK, {}).get("add", 10)
                extra = f" = {n * add} anneaux au total, dont {ctx.pending_rings} en attente du prochain départ de course"
            logger.info(f"{n} x {name}{extra}")

    def _cmd_doors(self):
        """Portes à rings par course : ce que chacune cache, et celles déjà ouvertes."""
        ctx = self.ctx
        for cid, course in enumerate(COURSES, 1):
            notes = DOOR_NOTES.get(course, [])
            if not notes:
                continue
            logger.info(f"{course} :")
            for k, note in enumerate(notes, 1):
                state = "ouverte" if f"gate {cid} {k}" in ctx.events_seen else "fermée"
                logger.info(f"   porte {k} ({state}) - {note}")

    def _cmd_deathlink(self):
        """Active ou coupe le DeathLink (perte de tous les anneaux) pour cette session."""
        ctx = self.ctx
        ctx.death_link = not ctx.death_link
        asyncio.create_task(ctx.set_death_link_tag(ctx.death_link), name="deathlink tag")
        logger.info("DeathLink " + ("activé." if ctx.death_link else "coupé."))

    def _cmd_slot(self, name: str = ""):
        """/slot <nom> : change le nom de joueur utilisé à la connexion (celui du YAML), puis /connect hôte:port."""
        name = name.strip()
        if not name:
            logger.info(f"Nom de joueur actuel : {self.ctx.auth or '(aucun)'}. Utilise /slot <nom>.")
            return
        self.ctx.auth = name
        logger.info(f"Nom de joueur réglé sur « {name} ». Tape /connect hôte:port pour te connecter.")

    def _cmd_diag(self):
        """Résumé de l'état du client : connexion, jeu, identifiants, réglages enregistrés."""
        ctx, saved = self.ctx, read_connection()
        checked = len(ctx.checked_locations | ctx.locations_checked)
        states = {True: "vérifiés (même apworld que la seed)", False: "DIFFÉRENTS (apworld différent)",
                  None: "pas encore vérifiés"}
        for line in (
            f"Client Sonic R, apworld {APWORLD_VERSION}",
            f"Serveur : {'connecté' if ctx.slot is not None else 'non connecté'} "
            f"(adresse {ctx.server_address or '-'}, joueur {ctx.auth or '-'})",
            f"Jeu : {'SonicR.exe attaché' if ctx.mem.pm else 'SonicR.exe non attaché'}",
            f"Identifiants : {states[ctx.tables_ok]}",
            f"Réglages enregistrés dans le menu du mod : serveur {saved['server'] or '-'}, "
            f"joueur {saved['slot'] or '-'}",
            f"Checks envoyés : {checked}, objets reçus : {len(ctx.items_received)} "
            f"(Ring Packs : {ctx.count_item(RING_PACK)}, anneaux en attente : {ctx.pending_rings})",
            f"DeathLink : {'activé' if ctx.death_link else 'coupé'} (anneaux perdus : "
            f"{'oui' if ctx.dl_rings else 'non'}, course perdue : {'oui' if ctx.dl_race else 'non'})",
            self._events_diag(),
        ):
            logger.info(line)

    def _events_diag(self) -> str:
        ctx = self.ctx
        path = ctx.events_file(ctx.mem)
        if not path:
            return "Événements du mod (portes) : chemin introuvable."
        if not os.path.exists(path):
            return f"Événements du mod (portes) : {path} n'existe pas encore (le mod l'écrit à la 1re porte/course)."
        gates = sum(1 for e in ctx.events_seen if e.startswith("gate "))
        return f"Événements du mod (portes) : {path} ({os.path.getsize(path)} octets, {gates} porte(s) vue(s) cette session)."

    def _cmd_hints(self):
        """Liste tes indices (hints) : objets à trouver et déjà trouvés."""
        lines = self.ctx.hint_lines()
        if not lines:
            logger.info("Aucun indice pour l'instant. Tape !hint <objet> pour en demander un.")
        for line in lines:
            logger.info(line)

    def _cmd_connectini(self):
        """Se connecte avec le serveur, le joueur et le mot de passe enregistrés dans le menu du mod."""
        asyncio.create_task(self.ctx.connect_saved(), name="connect saved")

    def _cmd_launch(self):
        """Lance SonicR.exe (game_path du fichier de mapping)."""
        path = self.ctx.cfg.get("game_path", "")
        if not path or not os.path.exists(path):
            logger.info(f"Renseigne game_path dans {MAP_FILE}")
            return
        subprocess.Popen([path], cwd=os.path.dirname(path))
        logger.info("Jeu lancé.")


class SonicRContext(CommonContext):
    game = GAME
    command_processor = SonicRCommandProcessor
    items_handling = 0b111          # reçoit tout, y compris items de départ

    def __init__(self, server_address, password):
        super().__init__(server_address, password)
        self.cfg = load_map()
        check_map(self.cfg)
        self.mem = GameMemory(self.cfg["process"])
        self.win_ids, self.applied, self.goal_sent = set(), 0, False
        self.events_offset, self.pending_rings, self.events_seen = None, 0, set()
        self.needs_baseline, self.last_status, self.connected_info = True, "", ""
        self.last_request, self.next_conn_poll = read_connection()["request"], 0.0
        self.cmd_offset, self.next_cmd_poll = None, 0.0
        self.hints, self.hint_key, self._recent = [], "", {}
        self.race_course, self.race_armed, self.tokens_armed = None, False, False
        self.race_tattack, self.race_char, self.balloon_armed = None, None, False
        self.reverse_armed, self.lock_reverse = False, False
        self.balloon_totals, self._bal_last = {}, None
        self.dl_rings, self.dl_race, self.ring_pack_amount = True, True, 0
        self._result_armed, self._result_course, self._race_loss_at = False, None, 0.0
        self._gate_seen_at, self._gates_checked = 0.0, set()
        self.death_link, self.pending_death, self._prev_rings = False, None, None
        self._death_cooldown, self._last_death_time, self._ring_course = 0.0, None, None
        self.last_refresh = read_connection()["refresh"]
        self.tables_ok, self.tables_checked, self.tables_tries = None, False, 0
        self._connecting_saved, self._warned_wait, self._refused_exe, self._last_error = False, False, False, 0.0
        logger.addHandler(ConsoleLogHandler(self))

    async def connect(self, address=None):
        """Connexion à une autre salle que celle enregistrée : on oublie l'ancien nom de joueur pour que le
        nom soit redemandé, sinon on réutiliserait celui d'une autre partie (« Invalid Slot »)."""
        if address and not self._connecting_saved:
            saved = read_connection()
            if saved["server"] and split_server(address) != split_server(saved["server"]) and self.auth:
                logger.info("Autre serveur que celui enregistré : le nom de joueur sera redemandé "
                            "(ou tape /slot <nom> avant de te connecter).")
                self.auth = None
        await super().connect(address)

    def event_invalid_slot(self):
        logger.error("Ce nom de joueur n'existe pas dans cette salle (« Invalid Slot »). Vérifie qu'il est "
                     "identique à celui du YAML (majuscules comprises) et que tu es sur la bonne salle. "
                     "Corrige-le avec /slot <nom> puis /connect hôte:port, ou dans « Archipelago... » du menu du jeu.")
        self.auth = None

    def event_invalid_game(self):
        logger.error("Ce slot n'est pas un slot Sonic R : vérifie le nom du joueur (/slot <nom>).")
        self.auth = None

    async def server_auth(self, password_requested: bool = False):
        if password_requested and not self.password:
            await super().server_auth(password_requested)
        await self.get_username()
        await self.send_connect()

    def on_package(self, cmd: str, args: dict):
        if cmd == "Connected":
            slot = args.get("slot_data", {})
            self.win_ids = set(slot.get("win_locations", []))
            self.goal_sent = False
            self._load_progress()
            self.needs_baseline = True
            self.tables_ok, self.tables_checked, self.tables_tries = None, False, 0
            self.death_link = bool(slot.get("death_link"))
            self.lock_reverse = bool(slot.get("lock_reverse", False))
            self.dl_rings = bool(slot.get("death_link_ring_loss", True))
            self.dl_race = bool(slot.get("death_link_race_loss", True))
            self.ring_pack_amount = int(slot.get("ring_pack_rings") or 0)
            if self.ring_pack_amount:
                logger.info(f"Chaque Ring Pack donne {self.ring_pack_amount} anneaux.")
            if self.death_link:
                logger.info("DeathLink activé : si un joueur lié perd tous ses anneaux, tu perds les tiens "
                            "(et inversement).")
                try:
                    asyncio.create_task(self.set_death_link_tag(True))
                except RuntimeError:
                    pass
            mine, theirs = APWORLD_VERSION, slot.get("apworld_version")
            if theirs != mine:
                logger.error(f"Version différente : cette seed vient de l'apworld {theirs}, ce client est en "
                             f"{mine}. Installe le même sonic_r.apworld des deux côtés.")
            logger.info(f"Connecté. Persos de départ : {slot.get('start_character')}, course : {slot.get('start_course')}.")
            if args.get("team") is not None and args.get("slot") is not None:
                self.hint_key = f"_read_hints_{args['team']}_{args['slot']}"
                try:       # liste d'indices du serveur, tenue à jour
                    asyncio.create_task(self.send_msgs([{"cmd": "Get", "keys": [self.hint_key]},
                                                        {"cmd": "SetNotify", "keys": [self.hint_key]}]))
                except RuntimeError:
                    pass
        elif cmd == "Bounced":
            if "DeathLink" in (args.get("tags") or []) and self.death_link:
                data = args.get("data") or {}
                source = str(data.get("source", "?"))
                if source != str(self.auth) and data.get("time") != self._last_death_time:
                    self._last_death_time = data.get("time")
                    logger.info(f"DeathLink : {data.get('cause') or source + ' a perdu tous ses anneaux'}")
                    self.pending_death = time.time()
        elif cmd in ("Retrieved", "SetReply"):
            values = args.get("keys") if cmd == "Retrieved" else {args.get("key"): args.get("value")}
            for key, value in (values or {}).items():
                if key and key == self.hint_key and isinstance(value, list):
                    self.hints = value
        elif cmd == "ConnectionRefused":
            logger.error(f"Connexion refusée : {args.get('errors')}. Vérifie le nom du joueur (celui du YAML), "
                         "le mot de passe et que le serveur héberge bien cette seed.")

    async def disconnect(self, *args, **kwargs):
        await super().disconnect(*args, **kwargs)
        self.write_menu_ini(locked=False, status="Archipelago : deconnecte", extra={"ReverseLock": 0})

    async def shutdown(self):
        self.write_menu_ini(locked=False, status="", extra={"ReverseLock": 0})
        await super().shutdown()

    # ------------------------------------------- DeathLink : tous les anneaux
    async def set_death_link_tag(self, on: bool) -> None:
        try:
            update = getattr(self, "update_death_link", None)
            if update:
                await update(on)
                return
        except Exception:
            pass
        tags = set(getattr(self, "tags", None) or set())
        tags.add("DeathLink") if on else tags.discard("DeathLink")
        self.tags = tags
        await self.send_msgs([{"cmd": "ConnectUpdate", "tags": sorted(tags)}])

    def _in_race(self, mem) -> bool:
        rd = lambda a, t: mem.read({"addr": a, "type": t})
        return 1 <= rd(ADDR_COURSE_NO, "u32") <= 5 and rd(ADDR_P0_LAP, "u16") < 3 \
            and rd(ADDR_GAME_MODE, "u32") in (0, 2)

    def apply_death(self, mem) -> None:
        """DeathLink reçu : le joueur 1 perd tous ses anneaux (en course ; sinon on attend 30 s au plus)."""
        if self.pending_death is None:
            return
        if time.time() - self.pending_death > 30:
            self.pending_death = None
            logger.info("DeathLink reçu hors course : ignoré.")
            return
        if self._in_race(mem):
            mem.write({"addr": ADDR_PLAYER0_RINGS, "type": "u16"}, 0)
            self.pending_death, self._prev_rings = None, 0
            self._death_cooldown = time.time()
            logger.info("DeathLink : tu perds tous tes anneaux.")

    async def watch_rings(self, mem) -> None:
        """Envoie un DeathLink quand le joueur 1 perd TOUS ses anneaux d'un coup en course (coup reçu : le jeu met
        les anneaux à 0 s'il en a moins de 50). Pas d'envoi pour une porte, un DeathLink reçu ou un départ."""
        if not (self.death_link and self.dl_rings):
            return
        rd = lambda a, t: mem.read({"addr": a, "type": t})
        course, rings = rd(ADDR_COURSE_NO, "u32"), rd(ADDR_PLAYER0_RINGS, "u16")
        if course != self._ring_course:
            self._ring_course, self._prev_rings = course, None
        if not self._in_race(mem):
            self._prev_rings = None
            return
        prev, self._prev_rings = self._prev_rings, rings
        if prev is None or prev <= 0 or rings != 0:
            return
        now = time.time()
        if now - self._gate_seen_at < 1.5 or now - self._death_cooldown < 15.0:
            return                              # anneaux dépensés pour une porte, ou envoi trop rapproché
        self._death_cooldown = now
        cause = f"{self.auth or 'Un joueur'} a perdu tous ses anneaux"
        await self.send_msgs([{"cmd": "Bounce", "tags": ["DeathLink"],
                               "data": {"time": now, "source": self.auth, "cause": cause}}])
        logger.info(f"DeathLink envoyé : {cause}.")

    async def watch_race_result(self, mem) -> None:
        """Envoie un DeathLink quand le joueur 1 perd une course : il la termine (tour 3) autrement que 1er.
        Compte pour les courses normales (mode 0) et les duels (mode 4) vus depuis leur départ."""
        if not (self.death_link and self.dl_race):
            return
        rd = lambda a, t: mem.read({"addr": a, "type": t})
        course, lap, mode = rd(ADDR_COURSE_NO, "u32"), rd(ADDR_P0_LAP, "u16"), rd(ADDR_GAME_MODE, "u32")
        if not (1 <= course <= 5 and mode in (0, 4)):
            self._result_armed = False
            return
        if course != self._result_course:
            self._result_course, self._result_armed = course, False
        if lap < 3:
            self._result_armed = True
            return
        if not self._result_armed:                       # valeurs de la course d'avant, encore en mémoire
            return
        self._result_armed = False
        rank = rd(ADDR_P0_FINISH, "u32")
        position = (1 << 32) - rank if rank >= 0xFFFFFFFB else 0     # -1 = 1er, -2 = 2e ... -5 = 5e
        now = time.time()
        if position < 2 or now - self._race_loss_at < 5.0:
            return
        self._race_loss_at = now
        cause = f"{self.auth or 'Un joueur'} a perdu la course (place {position})"
        await self.send_msgs([{"cmd": "Bounce", "tags": ["DeathLink"],
                               "data": {"time": now, "source": self.auth, "cause": cause}}])
        logger.info(f"DeathLink envoyé : {cause}.")

    # ------------------------------------------- console affichée dans le jeu
    def console_write(self, text) -> None:
        """Ajoute des lignes à console.txt (affiché par la console du mod). Une même ligne écrite deux fois
        en moins d'une demi-seconde (journal + impression JSON) n'est gardée qu'une fois."""
        path = shared_path("console.txt")
        if not path or not text:
            return
        now, lines = time.time(), []
        for line in _ANSI.sub("", str(text)).splitlines():
            line = line.rstrip()
            if line and now - self._recent.get(line, 0.0) > 0.5:
                lines.append(line)
            if line:
                self._recent[line] = now
        if len(self._recent) > 200:
            self._recent = {k: v for k, v in self._recent.items() if now - v < 2.0}
        if lines:
            try:
                with open(path, "a", encoding="utf-8") as f:
                    f.write("\n".join(lines) + "\n")
            except OSError:
                pass

    def on_print_json(self, args: dict):
        """Objets envoyés/reçus, indices, chat, connexions : tout ce qu'Archipelago affiche."""
        try:
            parser = getattr(self, "rawjsontotextparser", None) or self.jsontotextparser
            self.console_write(parser(copy.deepcopy(args["data"])))
        except Exception:
            pass
        parent = getattr(super(), "on_print_json", None)
        if parent:
            parent(args)

    async def poll_commands(self) -> None:
        """Exécute les lignes tapées dans la console du jeu (commands.txt) : /commandes du client, ou chat
        et commandes serveur (!hint, !getitem...) envoyés comme dans la console d'Archipelago."""
        now = time.time()
        if now < self.next_cmd_poll:
            return
        self.next_cmd_poll = now + 0.3
        path = shared_path("commands.txt")
        if not path:
            return
        if not os.path.exists(path):
            self.cmd_offset = self.cmd_offset or 0
            return
        size = os.path.getsize(path)
        if self.cmd_offset is None:             # les anciennes commandes ne sont pas rejouées
            self.cmd_offset = size
            return
        if size < self.cmd_offset:
            self.cmd_offset = 0
        if size == self.cmd_offset:
            return
        with open(path, "rb") as f:
            f.seek(self.cmd_offset)
            data = f.read(size - self.cmd_offset)
        end = data.rfind(b"\n")
        if end < 0:
            return
        self.cmd_offset += end + 1
        for line in data[:end].decode("utf-8", "ignore").splitlines():
            line = line.strip()
            if not line:
                continue
            self.console_write("> " + line)
            try:
                self.command_processor(self)(line)
            except Exception as ex:
                self.console_write(f"Erreur : {ex}")

    def _name(self, table, code, slot) -> str:
        for getter in (lambda: table.lookup_in_slot(code, slot), lambda: table[code]):
            try:
                return str(getter())
            except Exception:
                continue
        return str(code)

    def hint_lines(self) -> list:
        lines = []
        for h in sorted(self.hints, key=lambda h: (bool(h.get("found")), h.get("location", 0))):
            finder, receiver = h.get("finding_player"), h.get("receiving_player")
            item = self._name(getattr(self, "item_names", {}), h.get("item"), receiver)
            where = self._name(getattr(self, "location_names", {}), h.get("location"), finder)
            who = lambda n: getattr(self, "player_names", {}).get(n, f"Joueur {n}")
            state = "trouvé" if h.get("found") else "à trouver"
            lines.append(f"[{state}] {item} -> {who(receiver)} (chez {who(finder)} : {where})")
        return lines

    # ------------------------------------------- connexion enregistrée dans le menu du mod
    def apply_saved_connection(self) -> str:
        saved = read_connection()
        if saved["slot"]:
            self.auth = saved["slot"]
        self.password = saved["password"] or None
        return saved["server"]

    async def connect_saved(self) -> None:
        server = self.apply_saved_connection()
        if not server:
            logger.info("Aucune connexion enregistrée : ouvre « Archipelago... » dans le menu du jeu, "
                        "ou tape /connect adresse:port.")
            return
        logger.info(f"Connexion à {server} (joueur {self.auth or '?'})...")
        self._connecting_saved = True
        host, port = split_server(server)
        if not await port_open(host, port):
            if host.lower() in ("localhost", "127.0.0.1", "::1"):
                logger.error(f"Aucun serveur Archipelago n'écoute sur {host}:{port}. Vérifie que la fenêtre du "
                             "serveur est ouverte (Launcher > Host Game) et utilise le port qu'elle affiche "
                             "(38281 par défaut). Si la partie est hébergée sur archipelago.gg, mets "
                             f"« archipelago.gg:{port} » comme serveur dans « Archipelago... ».")
                if port != 38281 and await port_open(host, 38281, 1.0):
                    logger.info(f"Un serveur répond sur {host}:38281 : essaie ce port.")
                self.write_menu_ini(locked=False, status=f"Archipelago : serveur introuvable ({host}:{port})")
                return
            logger.warning(f"{host}:{port} ne répond pas pour l'instant. Vérifie l'adresse, le port et que la "
                           "salle est toujours ouverte ; j'essaie quand même.")
        try:
            await self.connect(server)
        except Exception as ex:
            logger.error(f"Connexion impossible : {ex}")
        finally:
            self._connecting_saved = False

    async def poll_connection_request(self) -> None:
        """Le bouton « Enregistrer et connecter » du jeu change Request dans connection.ini."""
        now = time.time()
        if now < self.next_conn_poll:
            return
        self.next_conn_poll = now + 1.0
        saved = read_connection()
        if saved["request"] and saved["request"] != self.last_request:
            self.last_request = saved["request"]
            await self.connect_saved()
        if saved["refresh"] and saved["refresh"] != self.last_refresh:     # bouton « Actualiser » du menu
            self.last_refresh = saved["refresh"]
            await self.refresh_all()

    async def refresh_all(self) -> None:
        """Reconnecte si besoin, redemande les objets au serveur, renvoie les checks déjà détectés et refait
        les vérifications (identifiants, statut)."""
        logger.info("Actualisation demandée...")
        if self.slot is None:
            await self.connect_saved()
            return
        ids = sorted(self.locations_checked | self.checked_locations)
        try:
            await self.send_msgs([{"cmd": "Sync"}])
            if ids:
                await self.send_msgs([{"cmd": "LocationChecks", "locations": ids}])
        except Exception as ex:
            logger.error(f"Actualisation impossible : {ex}")
            return
        self.tables_ok, self.tables_checked, self.tables_tries = None, False, 0
        self.last_status = ""
        logger.info(f"Actualisé : {len(self.items_received)} objets reçus (Ring Packs : "
                    f"{self.count_item(RING_PACK)}), {len(ids)} checks renvoyés au serveur.")

    # ------------------------------------------- liaison avec le menu du mod (SonicRArchipelago.ini)
    def menu_ini_path(self) -> str:
        shared = shared_path("menu_state.ini")        # lu par le mod (Locked / Status)
        if shared:
            return shared
        folder = self.mem.exe_dir()
        if not folder and self.cfg.get("events_path"):
            return os.path.join(os.path.dirname(self.cfg["events_path"]), "SonicRArchipelago.ini")
        return os.path.join(folder, "mods", "SonicRArchipelago", "SonicRArchipelago.ini") if folder else ""

    def reverse_mask(self) -> int:
        """Bit c = 1 si le mode Reverse de la course c (n° de course - 1) est débloqué par un objet reçu."""
        got = {ID_TO_ITEM.get(i.item) for i in self.items_received}
        return sum(1 << c for c in range(len(COURSES)) if REVERSE_UNLOCKS[c] in got)

    def write_menu_ini(self, locked: bool, status: str, extra=None) -> None:
        """Le menu relit ce fichier à chaque ouverture : Locked=1 force le mode randomizer (pas de
        menus d'origine, persos/courses non reçus grisés) et Status s'affiche en bas du tableau."""
        path = self.menu_ini_path()
        if not path:
            return
        try:
            ini = configparser.RawConfigParser()
            ini.optionxform = str
            ini.read(path, encoding="utf-8")
            if not ini.has_section("Menu"):
                ini.add_section("Menu")
            ini.set("Menu", "Locked", "1" if locked else "0")
            ini.set("Menu", "Status", status)
            for key, value in (extra or {}).items():
                ini.set("Menu", key, str(value))
            with open(path, "w", encoding="utf-8") as f:
                ini.write(f)
        except Exception as ex:
            logger.debug(f"ini du menu non écrit : {ex}")

    def count_item(self, name: str) -> int:
        code = ITEM_IDS.get(name)
        return sum(1 for i in self.items_received if i.item == code)

    def update_status(self) -> None:
        total = len(self.missing_locations | self.checked_locations | self.locations_checked)
        done = len(self.checked_locations | self.locations_checked)
        text = f"Archipelago : {done}/{total} checks" if total else "Archipelago : connecte"
        rings = self.count_item(RING_PACK)
        if rings:
            text += f" | Ring Packs : {rings}"
        mask = self.reverse_mask()
        signature = f"{text}|{mask}|{int(self.lock_reverse)}"
        if signature != self.last_status:
            self.last_status = signature
            self.write_menu_ini(locked=True, status=text,
                                extra={"ReverseLock": int(self.lock_reverse), "ReverseMask": mask})

    def reset_profile(self, mem) -> None:
        """Repart d'un profil neuf à chaque lancement du jeu : seuls les items reçus comptent.
        Sinon une ancienne sauvegarde enverrait d'un coup des checks (émeraudes, persos débloqués...)."""
        w = lambda addr, typ, v: mem.write({"addr": addr, "type": typ}, v)
        for i, c in enumerate(CHARACTERS):                 # états des persos : 5 de départ à 2 puis 0
            w(ADDR_CHAR_STATE + 4 * i, "u32", 0)
        for k in range(len(COURSES)):
            w(ADDR_COURSE_FLAGS + 4 * k, "u32", 0)
        for k in range(EMERALDS):
            w(ADDR_EMERALDS + 4 * k, "u32", 0)
            w(ADDR_RUNTIME_EMERALDS + 4 * k, "u32", 0)
        w(ADDR_DUEL_WON, "u8", 0)
        w(ADDR_DUEL_LOST, "u8", 0)
        self.race_course, self.race_armed, self.tokens_armed = None, False, False
        self.race_tattack, self.race_char, self.balloon_armed, self._prev_rings = None, None, False, None
        self.reverse_armed = False
        logger.info("Profil du jeu remis à zéro : seuls les items Archipelago reçus sont actifs.")

    def make_gui(self):
        ui = super().make_gui()

        class SonicRManager(ui):
            base_title = "Archipelago Sonic R Client"
        return SonicRManager

    # ------------------------------------------------------------ persistance
    def _key(self) -> str:
        return f"{self.seed_name}_{self.slot}"

    @staticmethod
    def _load_state() -> dict:
        try:
            with open(STATE_FILE, encoding="utf-8") as f:
                return json.load(f)
        except Exception:
            return {}

    def _load_progress(self) -> None:
        st = self._load_state().get(self._key(), {})
        if isinstance(st, int):               # ancien format : seulement le nombre d'items appliqués
            st = {"applied": st}
        self.applied = st.get("applied", 0)
        self.events_offset = st.get("ev")     # None = fichier d'événements pas encore initialisé
        self.pending_rings = st.get("rings", 0)
        self.balloon_totals = {int(k): int(v) for k, v in (st.get("balloons") or {}).items()}

    def _save_state(self) -> None:
        st = self._load_state()
        st[self._key()] = {"applied": self.applied, "ev": self.events_offset, "rings": self.pending_rings,
                           "balloons": {str(k): v for k, v in self.balloon_totals.items()}}
        with open(STATE_FILE, "w", encoding="utf-8") as f:
            json.dump(st, f)

    # ------------------------------------------------- événements du mod (portes à rings)
    def events_file(self, mem) -> str:
        """ap_events.txt est écrit par le mod dans %APPDATA%\\SonicRArchipelago (même dossier que la console) : ça ne
        dépend ni du dossier du jeu ni du nom du dossier du mod."""
        path = self.cfg.get("events_path") or ""
        if path:
            return path
        shared = shared_path("ap_events.txt")
        if shared:
            return shared
        folder = mem.exe_dir()
        return os.path.join(folder, "mods", "SonicRArchipelago", "ap_events.txt") if folder else ""

    def read_events(self, mem) -> None:
        """Lit les nouvelles lignes de ap_events.txt. Pour une nouvelle seed, le passé est ignoré."""
        path = self.events_file(mem)
        if not path:
            return
        if not os.path.exists(path):
            if self.events_offset is None:
                self.events_offset = 0
                self._save_state()
            return
        size = os.path.getsize(path)
        if self.events_offset is None:
            self.events_offset = size
            self._save_state()
            return
        if size < self.events_offset:         # fichier recréé
            self.events_offset = 0
        if size == self.events_offset:
            return
        with open(path, "rb") as f:
            f.seek(self.events_offset)
            data = f.read(size - self.events_offset)
        end = data.rfind(b"\n")               # uniquement les lignes complètes
        if end < 0:
            return
        for line in data[:end].decode("utf-8", "ignore").splitlines():
            if line.strip():
                self._handle_event(line.strip())
        self.events_offset += end + 1
        self._save_state()

    def _handle_event(self, line: str) -> None:
        """gate <course> <n> <coût> : le joueur 1 a ouvert la porte n. racegates <course> <nb> <coûts> : portes de la
        course qui démarre (vérifiées avec DOOR_COSTS)."""
        parts = line.split()
        if parts[0] == "gate" and len(parts) >= 3:
            self.events_seen.add(" ".join(parts[:3]))
            self._gate_seen_at = time.time()
            cid = int(parts[1]) if parts[1].isdigit() else 0
            course = COURSES[cid - 1] if 1 <= cid <= len(COURSES) else f"course {parts[1]}"
            cost = f"{parts[3]} anneaux" if len(parts) > 3 else "?"
            logger.info(f"Porte à rings n°{parts[2]} de {course} ouverte ({cost}).")
        elif parts[0] == "racegates" and len(parts) >= 4:
            cid = int(parts[1]) if parts[1].isdigit() else 0
            if not 1 <= cid <= len(COURSES):
                return
            course = COURSES[cid - 1]
            costs = sorted(int(c) for c in parts[3].split(",") if c.isdigit())
            if course not in self._gates_checked:
                self._gates_checked.add(course)
                want = DOOR_COSTS.get(course, [])
                if costs == want:
                    logger.info(f"{course} : {len(costs)} porte(s) à rings ({', '.join(map(str, costs))} anneaux), "
                                "comme prévu.")
                else:
                    logger.warning(f"{course} : le jeu annonce des portes à {costs} anneaux, j'attendais {want}. "
                                   "Les numéros de portes peuvent ne pas correspondre aux checks.")
        else:
            self.events_seen.add(line)

    # --------------------------------------------------------------- vérifications
    def _lookup(self, table, code):
        for getter in (lambda: table.lookup_in_slot(code, self.slot), lambda: table[code]):
            try:
                return str(getter())
            except Exception:
                continue
        return None

    def verify_tables(self) -> None:
        """Compare les noms d'objets et de checks du serveur avec ceux de ce client. S'ils diffèrent, la seed
        vient d'un autre apworld : on n'applique rien et on n'envoie rien plutôt que d'interpréter de travers."""
        try:
            item_names = getattr(self, "item_names", None)
            location_names = getattr(self, "location_names", None)
            if item_names is None or location_names is None:
                return
            if self._lookup(item_names, ITEM_IDS[RING_PACK]) is None:      # table pas encore chargée
                self.tables_tries += 1
                if self.tables_tries >= 25:
                    self.tables_checked = True
                    logger.warning("Impossible de comparer les identifiants avec le serveur (version d'Archipelago "
                                   "différente) : je continue avec ma propre table.")
                return
            self.tables_checked = True
            bad_items = [(n, self._lookup(item_names, i)) for n, i in ITEM_IDS.items()
                         if self._lookup(item_names, i) != n]
            bad_locs = [(n, self._lookup(location_names, i)) for n, i in LOCATION_IDS.items()
                        if self._lookup(location_names, i) != n]
            if not bad_items and not bad_locs:
                self.tables_ok = True
                logger.info("Identifiants vérifiés : ce client et la seed utilisent le même apworld.")
                return
            self.tables_ok = False
            ex = (bad_items + bad_locs)[0]
            logger.error(f"L'apworld de cette seed n'est PAS le même que celui de ce client "
                         f"({len(bad_items)} objets et {len(bad_locs)} checks ont un autre identifiant ; par "
                         f"exemple ici « {ex[0]} » est « {ex[1]} » pour le serveur). Pour ne pas donner de "
                         "mauvais objets, je n'applique rien et n'envoie aucun check. Tous les joueurs doivent "
                         "installer le même sonic_r.apworld, puis la seed doit être regénérée avec.")
        except Exception as ex:
            self.tables_checked = True
            logger.warning(f"Vérification des identifiants impossible ({type(ex).__name__}: {ex}) : "
                           "je continue avec ma propre table.")

    def update_race_state(self, mem) -> None:
        """Les valeurs « course finie » et « jetons » restent en mémoire après une course : on ne les compte
        qu'après avoir vu la course démarrer (tour < 3, jetons à 0), sinon elles seraient comptées pour la
        course suivante avant que le jeu ne les remette à zéro."""
        rd = lambda a, t: mem.read({"addr": a, "type": t})
        course, lap, mode = rd(ADDR_COURSE_NO, "u32"), rd(ADDR_P0_LAP, "u16"), rd(ADDR_GAME_MODE, "u32")
        tattack, char = rd(ADDR_TATTACK, "u32"), rd(ADDR_PLAYER0_CHAR, "u16")
        if (course, tattack, char) != (self.race_course, self.race_tattack, self.race_char):
            self.race_course, self.race_tattack, self.race_char = course, tattack, char
            self.race_armed = self.tokens_armed = self.balloon_armed = self.reverse_armed = False
        if 1 <= course <= 5 and mode == 2 and tattack == 1 and lap < 3:
            self.reverse_armed = True                  # partie Reverse vue depuis son départ
        if 1 <= course <= 5 and mode == 0 and lap < 3:
            self.race_armed = True
            if rd(ADDR_TOKENS, "u32") == 0:
                self.tokens_armed = True
        # Mode Ballon : le compteur de ballons repart de 0 au départ ; avant ça il garde la valeur de la partie d'avant.
        if 1 <= course <= 5 and mode == 2 and tattack == 3 and lap < 3 and rd(ADDR_P0_BALLOONS, "u16") == 0:
            self.balloon_armed = True

    def update_balloons(self, mem) -> None:
        """Ajoute au total du perso chaque ballon pris pendant une partie Ballon vue depuis son départ."""
        rd = lambda a, t: mem.read({"addr": a, "type": t})
        if not self.balloon_armed:
            self._bal_last = None
            return
        count, char = rd(ADDR_P0_BALLOONS, "u16"), rd(ADDR_PLAYER0_CHAR, "u16")
        if self._bal_last is not None and count > self._bal_last:
            self.balloon_totals[char] = self.balloon_totals.get(char, 0) + (count - self._bal_last)
            self._save_state()
        self._bal_last = count

    # --------------------------------------------------------------- logique
    async def poll_locations(self, mem) -> None:
        if self.tables_ok is False:
            return
        self.update_race_state(mem)
        self.update_balloons(mem)
        self.read_events(mem)
        done = self.checked_locations | self.locations_checked
        got = {ID_TO_ITEM.get(i.item) for i in self.items_received}
        new = []
        for name, e in self.cfg["locations"].items():
            lid = LOCATION_IDS.get(name)
            if lid is None or lid in done or not configured(e):
                continue
            if e.get("unless_item") in got:     # flag écrit par nous : pas un vrai déblocage
                continue
            if "event" in e:
                if e["event"] in self.events_seen:
                    new.append(lid)
                continue
            if "balloon_total" in e:
                ch, k = e["balloon_total"]
                if self.balloon_totals.get(ch, 0) >= k:
                    new.append(lid)
                continue
            arm = e.get("armed")
            if ((arm == "race" and not self.race_armed) or (arm == "tokens" and not self.tokens_armed)
                    or (arm == "balloon" and not self.balloon_armed)
                    or (arm == "reverse" and not self.reverse_armed)):
                continue
            if holds(mem, e):
                new.append(lid)
                if "on_check_write" in e:       # remet l'état vanilla (le perso reste verrouillé)
                    mem.write(e, e["on_check_write"])
        if new:
            self.locations_checked.update(new)
            await self.send_msgs([{"cmd": "LocationChecks", "locations": new}])
            logger.info(f"{len(new)} check(s) envoyé(s).")
        if self.win_ids and not self.goal_sent and self.win_ids <= (done | set(new)):
            self.goal_sent = True
            await self.send_msgs([{"cmd": "StatusUpdate", "status": ClientStatus.CLIENT_GOAL}])

    def apply_items(self, mem) -> None:
        if self.tables_ok is False:
            return
        names = [ID_TO_ITEM.get(i.item) for i in self.items_received]
        # Flags (persos / courses) : réécrits à chaque tour, idempotent.
        for name in set(n for n in names if n):
            e = self.cfg["items"].get(name)
            if e and configured(e) and "value" in e and mem.read(e) != e["value"]:
                mem.write(e, e["value"])
        # Items non reçus : remis à leur valeur verrouillée (persos de base, courses).
        got = {n for n in names if n}
        if self.items_received:
            for name, e in self.cfg["items"].items():
                if name in got or not configured(e) or e.get("lock_value") is None:
                    continue
                if mem.read(e) != e["lock_value"]:
                    mem.write(e, e["lock_value"])
        # Ring Pack : cumulés, puis ajoutés pendant une course (les rings repartent à 0 à chaque départ).
        e = self.cfg["items"].get(RING_PACK)
        if e and configured(e) and "add" in e:
            fresh = sum(1 for n in names[self.applied:] if n == RING_PACK)
            if len(names) != self.applied:
                self.pending_rings += (self.ring_pack_amount or e["add"]) * fresh
                self.applied = len(names)
                self._save_state()
            course = mem.read({"addr": f"0x{ADDR_COURSE_NO:X}", "type": "u32"})
            if self.pending_rings > 0 and 1 <= course <= 5:
                mem.write(e, min(mem.read(e) + self.pending_rings, e.get("max", 999)))
                self.pending_rings = 0
                self._save_state()


async def game_tick(ctx: SonicRContext) -> None:
    await ctx.poll_connection_request()
    await ctx.poll_commands()
    if ctx.slot is None:
        return
    if ctx.mem.pm is None:
        if not ctx.mem.attach():
            if not ctx._warned_wait:
                logger.info("En attente de SonicR.exe (utilise /launch ou lance le jeu via le Mod Manager)...")
                ctx._warned_wait = True
            return
        ctx._warned_wait = False
        bad = verify_game(ctx.mem)
        if bad:
            if not ctx._refused_exe:
                logger.error("Ce SonicR.exe n'est pas la version 2004 attendue (octets différents en "
                             + ", ".join(f"0x{a:X}" for a in bad) + "). Je n'écris rien en mémoire.")
                ctx._refused_exe = True
            ctx.mem.detach()
            await asyncio.sleep(2.0)
            return
        ctx._refused_exe = False
        ctx.needs_baseline = True
        logger.info("SonicR.exe détecté et vérifié.")
        logger.info(f"Fichier d'événements du mod (portes) : {ctx.events_file(ctx.mem) or 'introuvable'}")
    if not ctx.tables_checked:
        ctx.verify_tables()
    try:
        if ctx.needs_baseline:
            ctx.reset_profile(ctx.mem)
            ctx.needs_baseline = False
            ctx.last_status = ""
        await ctx.poll_locations(ctx.mem)
        ctx.apply_items(ctx.mem)
        await ctx.watch_rings(ctx.mem)
        await ctx.watch_race_result(ctx.mem)
        ctx.apply_death(ctx.mem)
        ctx.update_status()
    except Exception as ex:
        logger.warning(f"Lecture/écriture mémoire échouée ({ex}), je réattache.")
        ctx.mem.detach()


async def game_loop(ctx: SonicRContext) -> None:
    """Ne s'arrête jamais sur une erreur : elle est écrite (au plus une fois toutes les 5 s) et la boucle continue."""
    while not ctx.exit_event.is_set():
        await asyncio.sleep(0.2)
        try:
            await game_tick(ctx)
        except Exception as ex:
            now = time.time()
            if now - ctx._last_error > 5.0:
                ctx._last_error = now
                logger.error(f"Erreur interne du client ({type(ex).__name__}: {ex}). Je continue ; "
                             "si le problème persiste, tape /diag et envoie-moi ce message.")


def launch(*launch_args):
    async def main(args):
        saved = read_connection()
        if not args.connect and saved["server"]:        # connexion enregistrée dans le menu du mod
            args.connect = saved["server"]
            if not getattr(args, "name", None):
                args.name = saved["slot"]
            if not args.password:
                args.password = saved["password"] or None
        ctx = SonicRContext(args.connect, args.password)
        if getattr(args, "name", None):
            ctx.auth = args.name
        if args.connect and saved["server"] and args.connect == saved["server"]:
            logger.info(f"Connexion enregistrée utilisée : {saved['server']} (joueur {saved['slot'] or '?'}). "
                        "Autre salle ? Change-la dans « Archipelago... » du menu du jeu, ou tape /slot <nom> "
                        "puis /connect hôte:port.")
        trim_console()
        ctx.console_write("=== Sonic R Client démarré. /connect hôte:port, ou « Archipelago... » dans le menu du jeu. "
                          "!hint <objet> demande un indice, /hints les liste. ===")
        ctx.server_task = asyncio.create_task(server_loop(ctx), name="server loop")
        if gui_enabled:
            ctx.run_gui()
        ctx.run_cli()
        ctx.game_task = asyncio.create_task(game_loop(ctx), name="game loop")
        await ctx.exit_event.wait()
        ctx.server_address = None
        await ctx.shutdown()

    import colorama
    Utils.init_logging("SonicRClient")
    parser = get_base_parser(description="Client Archipelago Sonic R")
    args = parser.parse_args(launch_args)
    colorama.init()
    asyncio.run(main(args))
    colorama.deinit()


if __name__ == "__main__":
    import sys
    launch(*sys.argv[1:])
