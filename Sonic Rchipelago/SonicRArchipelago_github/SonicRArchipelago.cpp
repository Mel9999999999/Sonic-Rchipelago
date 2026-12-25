// SonicRArchipelago.cpp : mod pour le Sonic R Mod Loader (SonicR.exe version 2004, MD5 d8e9ba55...).
//
// v0.11 : remplace le menu principal / choix du perso / choix de la course par un tableau
// personnage x course. Un clic lance directement la course avec le bon perso.
//   "Go"   = course normale
//   "Duel" = le défi de déblocage de la course, lancé directement (1 contre 1) :
//            Resort Island -> Metal Sonic, Radical City -> Tails Doll,
//            Reactive Factory -> Metal Knuckles, Regal Ruin -> Egg Robo.
//            Pas de duel sur Radiant Emerald. Gagner le duel débloque le perso (règle du jeu).
//   "Ball." = mode Ballon du contre-la-montre (5 ballons apparaissent, prendre le 5e termine la course).
//   "Rev."  = mode Reverse du contre-la-montre (la course à l'envers).
// Bouton "Options" = écran d'options d'origine du jeu (son, musique, résolution...).
// Langue du menu : Français / English (bouton, mémorisée dans SonicRArchipelago.ini).
// Case "Randomizer" : grise les persos/courses non débloqués (lit l'état du jeu en mémoire).
// Bouton "Archipelago..." : fenêtre de connexion (serveur, joueur, mot de passe) et créateur de YAML.
// Les réglages sont écrits dans %APPDATA%\\SonicRArchipelago\\connection.ini, que le client lit pour se connecter.
// Console Archipelago dans le jeu (touche F9, ou bouton "Console") : fenêtre flottante qui affiche tout ce que
// dit Archipelago (connexion, objets, indices, chat) et envoie ce que tu tapes (/commandes, !hint, chat) au client.
// Échange par fichiers dans %APPDATA%\\SonicRArchipelago : console.txt (client -> jeu), commands.txt (jeu -> client).
// Le client Archipelago écrit dans SonicRArchipelago.ini : Locked=1 (mode randomizer imposé, menus d'origine
// désactivés) et Status=<texte affiché en bas du tableau>. Le menu relit ce fichier à chaque ouverture.
// Maj enfoncée en arrivant au menu = menus d'origine du jeu (multijoueur...).
// Pour le randomizer : chaque porte à rings ouverte est écrite dans ap_events.txt ("gate <course> <n>"),
// que le client Archipelago lit. Le journal indique aussi le nombre de portes à rings de chaque course.
//
// Adresses : analyse de SonicR.exe + SonicRModLoader.h (structure PlayerData, enums).
// Code 32 bits obligatoire. Compilation : voir build_msvc.bat / build_mingw.bat.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <string>

#if !defined(_M_IX86) && !defined(__i386__)
#error "Ce mod doit etre compile en 32 bits (x86)."
#endif

// ------------------------------------------------------------------ API du Mod Loader
struct ModInfo { int LoaderVersion; };

extern "C" {
	__declspec(dllexport) ModInfo SonicRModInfo = { 1 };
	__declspec(dllexport) void __cdecl Init(const char *path);
	__declspec(dllexport) void __cdecl OnFrame();
}

// ------------------------------------------------------------------ outils
static char g_logPath[MAX_PATH];

static void Log(const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	OutputDebugStringA(buf);
	OutputDebugStringA("\n");
	if (g_logPath[0]) {
		FILE *f = fopen(g_logPath, "a");
		if (f) { fprintf(f, "%s\n", buf); fclose(f); }
	}
}

static char g_eventPath[MAX_PATH];

// Ajoute une ligne à ap_events.txt (lu par le client Archipelago).
static void Event(const char *fmt, ...)
{
	if (!g_eventPath[0]) return;
	char buf[128];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	FILE *f = fopen(g_eventPath, "a");
	if (f) { fprintf(f, "%s\n", buf); fclose(f); }
}

template<typename T> static inline T &Mem(uintptr_t address) { return *reinterpret_cast<T *>(address); }

static bool WriteBytes(uintptr_t address, const void *data, size_t size)
{
	DWORD old;
	if (!VirtualProtect(reinterpret_cast<void *>(address), size, PAGE_EXECUTE_READWRITE, &old)) return false;
	memcpy(reinterpret_cast<void *>(address), data, size);
	VirtualProtect(reinterpret_cast<void *>(address), size, old, &old);
	FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(address), size);
	return true;
}

// Remplace un "call rel32" : vérifie d'abord qu'il vise bien la fonction attendue.
static bool CallTarget(uintptr_t site, uintptr_t &target)
{
	const uint8_t *p = reinterpret_cast<const uint8_t *>(site);
	if (p[0] != 0xE8) return false;
	target = site + 5 + *reinterpret_cast<const int32_t *>(p + 1);
	return true;
}

static bool PatchCall(uintptr_t site, void *replacement)
{
	uint8_t code[5];
	code[0] = 0xE8;
	*reinterpret_cast<int32_t *>(code + 1) = static_cast<int32_t>(reinterpret_cast<uintptr_t>(replacement) - (site + 5));
	return WriteBytes(site, code, sizeof(code));
}

// ------------------------------------------------------------------ données du jeu
namespace game {
	// Écrans du jeu (cdecl, sans argument). Chacun n'est appelé qu'à un seul endroit.
	const uintptr_t MainMenu = 0x42E560, MainMenuCall = 0x43AC80;      // menu principal
	const uintptr_t CharSelect = 0x42FBE0, CharSelectCall = 0x43AD90;  // choix du perso
	const uintptr_t CourseSelect = 0x430960, CourseSelectCall = 0x43AE6D; // choix de la course

	// Entrée de la boucle de course : "call 0x43CEE0" juste avant d'y entrer (chemin normal uniquement).
	const uintptr_t RaceInitCall = 0x43B109, RaceInit = 0x43CEE0;
	const uintptr_t ChallengeSetup = 0x41DF10; // prépare le défi : mode 3, challenger = joueur 2
	const uintptr_t DuelSetup = 0x41DE90;      // démarre la course du duel (appelée par le jeu en mode 4)
	const uintptr_t GameMode = 0x769F24;       // 0 course, 3 défi, 4 duel
	const uintptr_t GamePhase = 0x85DF28;      // vaut 2 quand le jeu lance un défi

	// Portes à rings ("Ring Gates") : 0x441AF0(index) ouvre une porte ; appelée depuis 0x441C5D et 0x441C77.
	const uintptr_t GateOpen = 0x441AF0, GateOpenCallA = 0x441C5D, GateOpenCallB = 0x441C77;
	// 0x441B60(joueur) teste les portes pour UN joueur (les adversaires aussi !), appelée en 0x441A36.
	const uintptr_t GateCheck = 0x441B60, GateCheckCall = 0x441A36;
	const uintptr_t NumPlayers = 0x7356EC;     // int : nombre de joueurs humains (1)
	const uintptr_t GateArray = 0x5031C0;      // pointeur vers un tableau de portes de 12 octets (+8 : 1 fermée, 0 ouverte)
	const uintptr_t GateCount = 0x5031C8;      // int : nombre de portes de la course

	const uintptr_t Players = 0x7B7388;        // PlayerData[5]
	const uintptr_t PlayerStride = 0x71C;
	const uintptr_t OffCharacter = 0xF2;       // short : perso du joueur
	const uintptr_t CurrentCourse = 0x7AF13C;  // int : 1 Resort, 2 Radical, 3 Reactive, 4 Regal, 5 Radiant
	const uintptr_t MenuChoice = 0x4B5388;     // int : entrée choisie dans le menu principal
	const uintptr_t ChosenChars = 0x4B5350;    // int[4] : perso choisi par joueur (relu par les écrans)
	const uintptr_t CourseFlags = 0x752BCC;    // int[5] : 0 verrouillée, 1 ouverte (index = n° de course - 1)
	const uintptr_t CharState = 0x752BE0;      // int[10] : 0 verrouillé, 1 défi tenté, 2 débloqué
	const uintptr_t TAttackMode = 0x7BCB80;    // int : 0 = course normale
	const uintptr_t SonicTokens = 0x75356C;    // int : jetons pris dans la course (0..5)
	const uintptr_t OpponentTable = 0x45F0E4;  // int[10] : ordre des adversaires "difficiles"
	const uintptr_t GameWindow = 0x4B53C8;     // HWND

	inline short &PlayerChar(int i) { return Mem<short>(Players + i * PlayerStride + OffCharacter); }
}

typedef int(__cdecl *ScreenFn)(void);
typedef void(__cdecl *VoidFn)(void);
typedef void(__cdecl *IntVoidFn)(int);
typedef void(__cdecl *PtrVoidFn)(void *);
static const ScreenFn Orig_MainMenu = reinterpret_cast<ScreenFn>(game::MainMenu);
static const ScreenFn Orig_CharSelect = reinterpret_cast<ScreenFn>(game::CharSelect);
static const ScreenFn Orig_CourseSelect = reinterpret_cast<ScreenFn>(game::CourseSelect);
static const VoidFn Orig_RaceInit = reinterpret_cast<VoidFn>(game::RaceInit);
static const IntVoidFn Orig_GateOpen = reinterpret_cast<IntVoidFn>(game::GateOpen);
static const PtrVoidFn Orig_GateCheck = reinterpret_cast<PtrVoidFn>(game::GateCheck);
static const VoidFn ChallengeSetup = reinterpret_cast<VoidFn>(game::ChallengeSetup);
static const VoidFn DuelSetup = reinterpret_cast<VoidFn>(game::DuelSetup);

enum { NCHAR = 10, NCOURSE = 5 };

static const char *kCharNames[NCHAR] = {
	"Sonic", "Tails", "Knuckles", "Amy", "Dr. Robotnik",
	"Metal Sonic", "Tails Doll", "Metal Knuckles", "Egg Robo", "Super Sonic"
};
// Index = (valeur de CurrentCourse) - 1.
static const char *kCourseNames[NCOURSE] = {
	"Resort Island", "Radical City", "Reactive Factory", "Regal Ruin", "Radiant Emerald"
};

// Perso à battre pour débloquer, par course (lu dans 0x41DF10 : course 1->5, 2->6, 3->7, 4->8).
static const int kChallenger[NCOURSE] = { 5, 6, 7, 8, -1 };   // -1 : pas de duel

// ------------------------------------------------------------------ réglages et textes
enum { LANG_EN_ = 0, LANG_FR_ = 1 };
static int g_lang = LANG_EN_;
static bool g_gate;                  // case "Randomizer" : respecter les déblocages du jeu
static bool g_locked;                // imposé par le client Archipelago (Locked=1 dans l'ini)
static wchar_t g_status[160];        // texte d'état écrit par le client (Status=...)
static bool g_revLock;               // le mode Reverse est verrouillé par des objets Archipelago
static int g_revMask;                // bit c = Reverse de la course c débloqué
static char g_iniPath[MAX_PATH];
static char g_modDir[MAX_PATH];      // dossier du mod
static char g_statePath[MAX_PATH];   // %APPDATA%\\SonicRArchipelago\\menu_state.ini (Locked / Status, écrit par le client)
static char g_connPath[MAX_PATH];    // %APPDATA%\\SonicRArchipelago\\connection.ini (lu par le client)

struct Text { const wchar_t *title, *noDuel, *duelOf, *options, *otherLang, *gate, *hint, *apButton, *conButton,
	*balloonBtn, *refresh, *refreshing, *reverseBtn; };
static const Text kText[2] = {
	{ L"Sonic R Archipelago - pick a character and a course", L"(no duel)", L"(duel: ",
	  L"Options (sound...)", L"Fran\u00e7ais", L"Randomizer: unlocked only",
	  L"Duel = the course's unlock challenge (1 vs 1). Winning it unlocks the opponent. "
	  L"Ball. = Balloon mode (pop 5 balloons). Rev. = Reverse mode (the course backwards, finish 1st). "
	  L"Hold Shift at the menu = original game menus.",
	  L"Archipelago...", L"Console (F9)", L"Ball.", L"Refresh", L"...", L"Rev." },
	{ L"Sonic R Archipelago - choisis un perso et une course", L"(pas de duel)", L"(duel : ",
	  L"Options (son...)", L"English", L"Randomizer : d\u00e9bloqu\u00e9s seulement",
	  L"Duel = le d\u00e9fi de d\u00e9blocage de la course (1 contre 1). Le gagner d\u00e9bloque l'adversaire. "
	  L"Ball. = mode Ballon (prendre 5 ballons). Rev. = mode Reverse (la course \u00e0 l'envers, finir 1er). "
	  L"Maj enfonc\u00e9e au menu = menus d'origine du jeu.",
	  L"Archipelago...", L"Console (F9)", L"Ball.", L"Actualiser", L"...", L"Rev." },
};

static void SaveSettings()
{
	if (!g_iniPath[0]) return;
	WritePrivateProfileStringA("Menu", "Language", g_lang == LANG_FR_ ? "fr" : "en", g_iniPath);
	WritePrivateProfileStringA("Menu", "Randomizer", g_gate ? "1" : "0", g_iniPath);
}

static void LoadSettings(const char *dir)
{
	// Langue par défaut = celle de Windows.
	g_lang = ((GetUserDefaultUILanguage() & 0xFF) == 0x0C) ? LANG_FR_ : LANG_EN_;
	g_gate = false;
	if (!dir || !*dir) return;
	snprintf(g_iniPath, sizeof(g_iniPath), "%s\\SonicRArchipelago.ini", dir);
	char buf[16];
	GetPrivateProfileStringA("Menu", "Language", "", buf, sizeof(buf), g_iniPath);
	if (buf[0] == 'f' || buf[0] == 'F') g_lang = LANG_FR_;
	else if (buf[0] == 'e' || buf[0] == 'E') g_lang = LANG_EN_;
	g_gate = GetPrivateProfileIntA("Menu", "Randomizer", 0, g_iniPath) != 0;
}

static void Widen(const char *src, wchar_t *dst, int max);

// Relit les clés écrites par le client Archipelago (changent pendant que le jeu tourne).
static void ReloadLive()
{
	g_locked = false;
	g_status[0] = 0;
	const char *state = g_statePath[0] ? g_statePath : g_iniPath;
	if (!state[0]) return;
	g_locked = GetPrivateProfileIntA("Menu", "Locked", 0, state) != 0;
	g_revLock = GetPrivateProfileIntA("Menu", "ReverseLock", 0, state) != 0;
	g_revMask = static_cast<int>(GetPrivateProfileIntA("Menu", "ReverseMask", 0, state));
	char buf[160];
	GetPrivateProfileStringA("Menu", "Status", "", buf, sizeof(buf), state);
	if (buf[0]) MultiByteToWideChar(CP_UTF8, 0, buf, -1, g_status, 160);
}

// Reverse d'une course : libre sauf en mode Archipelago avec verrouillage (il faut l'objet reçu).
static bool ReverseOpen(int c) { return !(g_locked && g_revLock) || ((g_revMask >> c) & 1) != 0; }

static void Widen(const char *src, wchar_t *dst, int max)
{
	if (MultiByteToWideChar(CP_ACP, 0, src, -1, dst, max) == 0) dst[0] = 0;
}

// Les persos 0..4 (Sonic, Tails, Knuckles, Amy, Dr. Robotnik) sont jouables d'emblée dans le jeu : le jeu ne
// teste l'état que pour les persos 5..9. 0 = verrouillé (mis par le client), 1 = état d'origine, 2 = débloqué.
static bool CharUnlocked(int ch)
{
	const int st = Mem<int>(game::CharState + 4 * ch);
	return ch <= 4 ? st >= 1 : st == 2;
}
static bool CourseOpen(int c) { return Mem<int>(game::CourseFlags + 4 * c) != 0; }

// ------------------------------------------------------------------ état du lancement
struct Request {
	volatile LONG pending;   // 1 = une course est demandée
	int character;           // 0..9
	int course;              // 0..4
	int kind;                // 0 = course, 1 = duel de la course, 2 = mode Ballon
};
static Request g_req;
static bool g_vanilla;       // menus d'origine (Maj au menu)
static bool g_duelPending;   // le prochain démarrage de course doit être un duel
static int g_duelWait;       // diagnostic : images écoulées depuis la demande de duel

// Reproduit le choix des adversaires de l'écran d'origine (0x4300E1 - 0x43018F).
static void PickOpponents(int p1, short *out)
{
	out[0] = static_cast<short>(p1);
	int slot = 1;
	if (p1 < 5) {                                  // perso de base : les 4 autres persos de base
		for (int c = 0; c < 5 && slot < 5; c++)
			if (c != p1) out[slot++] = static_cast<short>(c);
		return;
	}
	const int *table = reinterpret_cast<const int *>(game::OpponentTable);
	const int mode = Mem<int>(game::TAttackMode);
	int flag = 0, i = 0;
	while (slot < 5 && i < 10) {
		int c = table[i];
		if (c == p1) { i++; continue; }
		if (c > 4 && Mem<int>(game::CharState + 4 * c) != 2) { i++; continue; }   // verrouillé
		if (c == 0 && flag == 1) { i++; continue; }
		if (p1 == 9 && c == 0) { i++; if (i >= 10) break; c = table[i]; }
		out[slot++] = static_cast<short>(c);
		if (mode == 2 && c == 9) flag = 1;
		i++;
	}
	for (int c = 0; slot < 5 && c < 5; c++) {      // filet de sécurité
		bool used = false;
		for (int s = 0; s < slot; s++) if (out[s] == c) used = true;
		if (!used) out[slot++] = static_cast<short>(c);
	}
}

// ------------------------------------------------------------------ fenêtre du menu
enum { ID_BASE = 1000, ID_OPTIONS = 2000, ID_LANG = 2001, ID_GATE = 2002, ID_AP = 2003, ID_CON = 2004,
	ID_REFRESH = 2005 };
enum { KIND_RACE = 0, KIND_DUEL = 1, KIND_BALLOON = 2, KIND_REVERSE = 3, NKIND = 4 };
static void RequestRefresh(HWND button);
static void ShowApDialog(HWND owner);
static void ConRequest(LONG cmd);    // 1 afficher, 2 masquer, 3 basculer la console
static void RefreshMenu();           // met à jour le tableau ouvert (état du jeu, statut Archipelago)
static void TrimW(wchar_t *s);
enum { ACT_NONE = 0, ACT_LAUNCH = 1, ACT_OPTIONS = 2, ACT_REBUILD = 3 };
static volatile int g_done;
static volatile int g_action;
static HWND g_btnGo[NCHAR][NCOURSE], g_btnDuel[NCHAR][NCOURSE], g_btnBal[NCHAR][NCOURSE], g_btnRev[NCHAR][NCOURSE],
	g_statCtl, g_gateChk,
	g_refreshBtn;
static DWORD g_refreshAt;
static wchar_t g_statShown[160];
static bool g_classRegistered;

static LRESULT CALLBACK MenuProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_COMMAND: {
		const int id = static_cast<int>(LOWORD(wp));
		if (id >= ID_BASE && id < ID_BASE + NCHAR * NCOURSE * NKIND) {
			const int n = id - ID_BASE;
			g_req.character = n / (NCOURSE * NKIND);
			g_req.course = (n / NKIND) % NCOURSE;
			g_req.kind = n % NKIND;
			InterlockedExchange(&g_req.pending, 1);
			g_action = ACT_LAUNCH;
			g_done = 1;
		} else if (id == ID_OPTIONS) {
			g_action = ACT_OPTIONS;
			g_done = 1;
		} else if (id == ID_LANG) {
			g_lang = (g_lang == LANG_FR_) ? LANG_EN_ : LANG_FR_;
			SaveSettings();
			g_action = ACT_REBUILD;
			g_done = 1;
		} else if (id == ID_REFRESH) {
			RequestRefresh(reinterpret_cast<HWND>(lp));
		} else if (id == ID_AP) {
			ShowApDialog(h);
		} else if (id == ID_CON) {
			ConRequest(1);
		} else if (id == ID_GATE) {
			g_gate = !g_gate;
			SaveSettings();
			g_action = ACT_REBUILD;
			g_done = 1;
		}
		return 0;
	}
	case WM_TIMER:
		RefreshMenu();
		return 0;
	case WM_CLOSE:
		g_done = 1;     // fermer = retour à l'écran titre
		return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static HWND MakeControl(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
	int x, int y, int w, int hgt, int id)
{
	HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, hgt, parent,
		reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleA(NULL), NULL);
	if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
	return c;
}

// ------------------------------------------------------------------ console Archipelago (fenêtre flottante)
// Vit sur son propre thread : elle ne bloque jamais le jeu et reste utilisable pendant une course
// (jeu en mode fenêtré). Elle affiche console.txt (écrit par le client) et écrit commands.txt.
static char g_sharedDir[MAX_PATH];
static HWND g_conWnd, g_conLog, g_conInput;
static volatile LONG g_conCmd;       // 1 afficher, 2 masquer, 3 basculer (posé par le jeu, lu par le thread)
static long g_conPos;                // octets déjà lus dans console.txt
static bool g_conFirst = true;
enum { IDC_CON_LOG = 4001, IDC_CON_INPUT = 4002, IDC_CON_HINTS = 4003 };

struct ConText { const wchar_t *title, *send, *hints; };
static const ConText kCon[2] = {
	{ L"Archipelago console (F9 = show / hide)", L"Send", L"Hints" },
	{ L"Console Archipelago (F9 = afficher / masquer)", L"Envoyer", L"Indices" },
};

static void ConRequest(LONG cmd) { InterlockedExchange(&g_conCmd, cmd); }

static bool SharedFile(const char *name, char *out, size_t n)
{
	if (!g_sharedDir[0]) { out[0] = 0; return false; }
	snprintf(out, n, "%s\\%s", g_sharedDir, name);
	return true;
}

static void ConAppend(const wchar_t *text)
{
	int len = GetWindowTextLengthW(g_conLog);
	if (len > 200000) {                  // garde la fin du journal
		SendMessageW(g_conLog, EM_SETSEL, 0, 80000);
		SendMessageW(g_conLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
		len = GetWindowTextLengthW(g_conLog);
	}
	SendMessageW(g_conLog, EM_SETSEL, len, len);
	SendMessageW(g_conLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text));
	SendMessageW(g_conLog, EM_SCROLLCARET, 0, 0);
}

// Lit les nouvelles lignes complètes de console.txt (UTF-8) et les ajoute au journal.
static void ConPoll()
{
	char path[MAX_PATH];
	if (!SharedFile("console.txt", path, sizeof(path))) return;
	FILE *f = fopen(path, "rb");
	if (!f) return;
	fseek(f, 0, SEEK_END);
	const long size = ftell(f);
	if (size < g_conPos) g_conPos = 0;                     // fichier recréé
	if (g_conFirst) {                                      // historique : les dernières lignes seulement
		g_conFirst = false;
		g_conPos = size > 6000 ? size - 6000 : 0;
		if (g_conPos > 0) {                                // repart au début d'une ligne
			fseek(f, g_conPos, SEEK_SET);
			int c;
			while ((c = fgetc(f)) != EOF) { g_conPos++; if (c == '\n') break; }
		}
	}
	if (size > g_conPos) {
		static char buf[16385];
		static wchar_t wide[16385 * 2];
		fseek(f, g_conPos, SEEK_SET);
		const size_t n = fread(buf, 1, 16384, f);
		size_t used = n;
		while (used > 0 && buf[used - 1] != '\n') used--;
		if (used == 0 && n == 16384) used = n;               // ligne démesurée : on la consomme quand même
		if (used > 0) {
			const int w = MultiByteToWideChar(CP_UTF8, 0, buf, static_cast<int>(used), wide, 16384);
			wchar_t out[16385 * 2];
			int o = 0;
			for (int i = 0; i < w && o < 16385 * 2 - 3; i++) {   // LF -> CRLF pour la zone de texte
				if (wide[i] == L'\r') continue;
				if (wide[i] == L'\n') out[o++] = L'\r';
				out[o++] = wide[i];
			}
			out[o] = 0;
			g_conPos += static_cast<long>(used);
			ConAppend(out);
		}
	}
	fclose(f);
}

// Envoie une ligne au client (commands.txt).
// Ligne « [mod] ... » écrite directement dans console.txt : visible dans la console du jeu même si le client
// ne réagit pas (permet de savoir si une porte est bien vue par le mod). ASCII seulement.
static void ConNote(const char *fmt, ...)
{
	char path[MAX_PATH];
	if (!SharedFile("console.txt", path, sizeof(path))) return;
	char buf[300];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	FILE *f = fopen(path, "ab");
	if (!f) return;
	fprintf(f, "[mod] %s\n", buf);
	fclose(f);
}

static void ConPush(const char *utf8)
{
	char path[MAX_PATH];
	if (!SharedFile("commands.txt", path, sizeof(path))) return;
	FILE *f = fopen(path, "ab");
	if (!f) return;
	fprintf(f, "%s\n", utf8);
	fclose(f);
}

static void ConSend()
{
	wchar_t text[600];
	GetWindowTextW(g_conInput, text, 600);
	TrimW(text);
	if (!text[0]) return;
	char utf8[2400];
	if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), NULL, NULL) > 0) ConPush(utf8);
	SetWindowTextW(g_conInput, L"");
}

static void ConLayout(HWND h)
{
	RECT rc;
	GetClientRect(h, &rc);
	const int w = rc.right, hh = rc.bottom, ih = 24, bw = 74;
	MoveWindow(g_conLog, 4, 4, w - 8, hh - ih - 14, TRUE);
	MoveWindow(g_conInput, 4, hh - ih - 4, w - 8 - bw * 2 - 8, ih, TRUE);
	MoveWindow(GetDlgItem(h, IDOK), w - 4 - bw * 2 - 4, hh - ih - 4, bw, ih, TRUE);
	MoveWindow(GetDlgItem(h, IDC_CON_HINTS), w - 4 - bw, hh - ih - 4, bw, ih, TRUE);
}

static void ConApplyLang(HWND h)
{
	const ConText &T = kCon[g_lang];
	SetWindowTextW(h, T.title);
	SetWindowTextW(GetDlgItem(h, IDOK), T.send);
	SetWindowTextW(GetDlgItem(h, IDC_CON_HINTS), T.hints);
}

static LRESULT CALLBACK ConProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_SIZE:
		if (g_conLog) ConLayout(h);
		return 0;
	case WM_TIMER: {
		const LONG cmd = InterlockedExchange(&g_conCmd, 0);
		if (cmd == 1) ShowWindow(h, SW_SHOWNOACTIVATE);
		else if (cmd == 2) ShowWindow(h, SW_HIDE);
		else if (cmd == 3) ShowWindow(h, IsWindowVisible(h) ? SW_HIDE : SW_SHOWNOACTIVATE);
		if (cmd) ConApplyLang(h);
		ConPoll();
		// Ouverture automatique quand le client Archipelago impose le mode randomizer (= connecté).
		static int tick = 0;
		static bool wasLocked = false;
		if (++tick % 8 == 0 && (g_statePath[0] || g_iniPath[0])) {
			const bool locked = GetPrivateProfileIntA("Menu", "Locked", 0, g_statePath[0] ? g_statePath : g_iniPath) != 0;
			if (locked && !wasLocked) ShowWindow(h, SW_SHOWNOACTIVATE);
			wasLocked = locked;
		}
		return 0;
	}
	case WM_COMMAND:
		if (LOWORD(wp) == IDOK) ConSend();
		else if (LOWORD(wp) == IDC_CON_HINTS) ConPush("/hints");
		return 0;
	case WM_CLOSE:
		ShowWindow(h, SW_HIDE);          // fermer = masquer (F9 la rouvre)
		return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static DWORD WINAPI ConsoleThread(LPVOID)
{
	WNDCLASSW wc;
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = ConProc;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
	wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"SonicRArchipelagoConsole";
	if (!RegisterClassW(&wc)) { Log("console : RegisterClass a echoue (%lu)", GetLastError()); return 0; }
	const ConText &T = kCon[g_lang];
	g_conWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"SonicRArchipelagoConsole", T.title,
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME, 12, 12, 580, 340, NULL, NULL, GetModuleHandleA(NULL), NULL);
	if (!g_conWnd) { Log("console : CreateWindow a echoue (%lu)", GetLastError()); return 0; }
	SetLayeredWindowAttributes(g_conWnd, 0, 228, LWA_ALPHA);
	g_conLog = MakeControl(g_conWnd, L"EDIT", L"", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
		0, 0, 10, 10, IDC_CON_LOG);
	SendMessageW(g_conLog, EM_SETLIMITTEXT, 300000, 0);
	g_conInput = MakeControl(g_conWnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, IDC_CON_INPUT);
	MakeControl(g_conWnd, L"BUTTON", T.send, BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 0, 10, 10, IDOK);
	MakeControl(g_conWnd, L"BUTTON", T.hints, BS_PUSHBUTTON | WS_TABSTOP, 0, 0, 10, 10, IDC_CON_HINTS);
	ConLayout(g_conWnd);
	SetTimer(g_conWnd, 1, 250, NULL);
	ConPoll();
	MSG m;
	while (GetMessageW(&m, NULL, 0, 0) > 0) {
		if (!IsDialogMessageW(g_conWnd, &m)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
	}
	return 0;
}

// ------------------------------------------------------------------ Archipelago : connexion + création du YAML
struct ApSettings {
	wchar_t server[128], slot[40], password[64], playersDir[MAX_PATH];
	int startChar, startCourse;
	bool emeralds, unlocks, coins, wins, winsPerChar, doors, deathLink, dlRing, dlRace, reverseWins, lockReverse;
	int balloonsN, ringPack;          // ballons par perso (0..25), anneaux par Ring Pack (1..999)
};
static ApSettings g_ap;

static const char *kYamlChars[5] = { "sonic", "tails", "knuckles", "amy", "dr_robotnik" };
static const char *kYamlCourses[4] = { "resort_island", "radical_city", "reactive_factory", "regal_ruin" };

// Texte du YAML : mêmes clés que options.py du monde Archipelago.
static std::string BuildYaml(const char *name, int startChar, int startCourse, bool emeralds, bool unlocks,
	bool coins, bool wins, bool winsPerChar, bool doors, int balloonsN, bool deathLink, bool dlRing, bool dlRace,
	int ringPack, bool reverseWins, bool lockReverse)
{
	const char *tf[2] = { "false", "true" };
	std::string y;
	y += "# Genere par le mod Sonic R Archipelago.\n";
	y += "# A placer dans le dossier Players d'Archipelago, puis Generate dans le Launcher.\n";
	y += std::string("name: ") + name + "\n";
	y += "game: Sonic R\n\n";
	y += "Sonic R:\n";
	y += std::string("  starting_character: ") + kYamlChars[startChar] + "\n";
	y += std::string("  starting_course: ") + kYamlCourses[startCourse] + "\n";
	y += std::string("  include_emeralds: ") + tf[emeralds] + "\n";
	y += std::string("  include_character_unlocks: ") + tf[unlocks] + "\n";
	y += std::string("  coins_per_course: ") + (coins ? "2" : "0") + "\n";
	y += std::string("  include_race_wins: ") + tf[wins] + "\n";
	y += std::string("  race_per_character: ") + tf[wins && winsPerChar] + "\n";
	y += std::string("  include_ring_doors: ") + tf[doors] + "\n";
	y += std::string("  include_reverse_wins: ") + tf[reverseWins] + "\n";
	y += std::string("  lock_reverse_courses: ") + tf[lockReverse] + "\n";
	y += std::string("  balloons_per_character: ") + std::to_string(balloonsN) + "\n";
	y += std::string("  ring_pack_rings: ") + std::to_string(ringPack) + "\n";
	y += std::string("  death_link: ") + tf[deathLink] + "\n";
	y += std::string("  death_link_ring_loss: ") + tf[dlRing] + "\n";
	y += std::string("  death_link_race_loss: ") + tf[dlRace] + "\n";
	return y;
}

// Nom de joueur Archipelago : 1 à 16 caractères, lettres, chiffres, "_" ou "-" (sûr pour le YAML).
// Items à placer : 9 persos (tous sauf celui de départ) + 4 courses = 13. Il faut au moins autant de checks.
static const int kItemsToPlace = 13;
static int CountChecks(bool emeralds, bool unlocks, bool coins, bool wins, bool winsPerChar, bool doors, int balloonsN,
	bool reverseWins)
{
	return (emeralds ? 7 : 0) + (unlocks ? 5 : 0) + (coins ? 8 : 0) + (wins ? (winsPerChar ? 50 : 5) : 0) +
		(doors ? 12 : 0) + balloonsN * 10 + (reverseWins ? 5 : 0);
}

// Objets à placer : 13, plus les 5 objets « Reverse » quand le mode Reverse est verrouillé.
static int ItemsNeeded(bool lockReverse) { return kItemsToPlace + (lockReverse ? 5 : 0); }

static int ParseInt(const wchar_t *t, int def, int lo, int hi)
{
	int v = 0;
	bool any = false;
	for (; *t >= L'0' && *t <= L'9'; t++) { v = v * 10 + (*t - L'0'); any = true; if (v > 100000) break; }
	if (!any) return def;
	return v < lo ? lo : (v > hi ? hi : v);
}

static void IntToWide(int v, wchar_t *out)
{
	wchar_t tmp[12];
	int n = 0;
	if (v <= 0) { out[0] = L'0'; out[1] = 0; return; }
	while (v > 0 && n < 11) { tmp[n++] = static_cast<wchar_t>(L'0' + v % 10); v /= 10; }
	for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
	out[n] = 0;
}

static bool ValidSlot(const wchar_t *n)
{
	const int len = lstrlenW(n);
	if (len < 1 || len > 16) return false;
	for (int i = 0; i < len; i++) {
		const wchar_t c = n[i];
		const bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
			c == L'_' || c == L'-';
		if (!ok) return false;
	}
	return true;
}

static void TrimW(wchar_t *s)
{
	int n = lstrlenW(s), a = 0;
	while (n > 0 && s[n - 1] == L' ') s[--n] = 0;
	while (s[a] == L' ') a++;
	if (a) memmove(s, s + a, (n - a + 1) * sizeof(wchar_t));
}

static void ApGetStr(const char *key, const wchar_t *def, wchar_t *out, int max)
{
	char buf[1024];
	GetPrivateProfileStringA("Connection", key, "", buf, sizeof(buf), g_connPath);
	if (buf[0] && MultiByteToWideChar(CP_UTF8, 0, buf, -1, out, max)) return;
	lstrcpynW(out, def, max);
}

static void ApPutStr(const char *key, const wchar_t *val)
{
	char buf[1024];
	if (WideCharToMultiByte(CP_UTF8, 0, val, -1, buf, sizeof(buf), NULL, NULL) == 0) buf[0] = 0;
	WritePrivateProfileStringA("Connection", key, buf, g_connPath);
}

static int ApGetInt(const char *key, int def) { return static_cast<int>(GetPrivateProfileIntA("Yaml", key, def, g_connPath)); }
static void ApPutInt(const char *key, int v)
{
	char b[16];
	snprintf(b, sizeof(b), "%d", v);
	WritePrivateProfileStringA("Yaml", key, b, g_connPath);
}

static void LoadAp()
{
	memset(&g_ap, 0, sizeof(g_ap));
	if (!g_connPath[0]) { lstrcpyW(g_ap.server, L"localhost:38281"); g_ap.emeralds = g_ap.unlocks = g_ap.wins = g_ap.doors = g_ap.dlRing = g_ap.dlRace = g_ap.reverseWins =
			g_ap.lockReverse = true;
		g_ap.coins = false; g_ap.balloonsN = 0; g_ap.ringPack = 10; return; }
	ApGetStr("Server", L"localhost:38281", g_ap.server, 128);
	ApGetStr("Slot", L"", g_ap.slot, 40);
	ApGetStr("Password", L"", g_ap.password, 64);
	ApGetStr("PlayersDir", L"", g_ap.playersDir, MAX_PATH);
	g_ap.startChar = ApGetInt("StartChar", 0);
	g_ap.startCourse = ApGetInt("StartCourse", 0);
	if (g_ap.startChar < 0 || g_ap.startChar > 4) g_ap.startChar = 0;
	if (g_ap.startCourse < 0 || g_ap.startCourse > 3) g_ap.startCourse = 0;
	g_ap.emeralds = ApGetInt("Emeralds", 1) != 0;
	g_ap.unlocks = ApGetInt("Unlocks", 1) != 0;
	g_ap.coins = ApGetInt("Coins", 0) != 0;
	g_ap.wins = ApGetInt("Wins", 1) != 0;
	g_ap.winsPerChar = ApGetInt("WinsPerChar", 0) != 0;
	g_ap.doors = ApGetInt("Doors", 1) != 0;
	g_ap.balloonsN = ApGetInt("Balloons", 0);
	if (g_ap.balloonsN < 0 || g_ap.balloonsN > 25) g_ap.balloonsN = 0;
	g_ap.ringPack = ApGetInt("RingPack", 10);
	if (g_ap.ringPack < 1 || g_ap.ringPack > 999) g_ap.ringPack = 10;
	g_ap.deathLink = ApGetInt("DeathLink", 0) != 0;
	g_ap.dlRing = ApGetInt("DLRing", 1) != 0;
	g_ap.dlRace = ApGetInt("DLRace", 1) != 0;
	g_ap.reverseWins = ApGetInt("RevWins", 1) != 0;
	g_ap.lockReverse = ApGetInt("RevLock", 1) != 0;
}

// request = true : demande au client de (re)lire la connexion et de s'y connecter.
// Bouton « Actualiser » : demande au client Archipelago de se reconnecter si besoin, de redemander les objets et de
// renvoyer les checks détectés (il surveille la clé Refresh de connection.ini).
static void RequestRefresh(HWND button)
{
	if (g_connPath[0]) {
		char b[16];
		snprintf(b, sizeof(b), "%lu", static_cast<unsigned long>(GetTickCount()));
		WritePrivateProfileStringA("Connection", "Refresh", b, g_connPath);
	}
	if (button) {
		SetWindowTextW(button, kText[g_lang].refreshing);
		g_refreshAt = GetTickCount();
	}
}

static void SaveAp(bool request)
{
	if (!g_connPath[0]) return;
	ApPutStr("Server", g_ap.server);
	ApPutStr("Slot", g_ap.slot);
	ApPutStr("Password", g_ap.password);
	ApPutStr("PlayersDir", g_ap.playersDir);
	ApPutInt("StartChar", g_ap.startChar);
	ApPutInt("StartCourse", g_ap.startCourse);
	ApPutInt("Emeralds", g_ap.emeralds);
	ApPutInt("Unlocks", g_ap.unlocks);
	ApPutInt("Coins", g_ap.coins);
	ApPutInt("Wins", g_ap.wins);
	ApPutInt("WinsPerChar", g_ap.winsPerChar);
	ApPutInt("Doors", g_ap.doors);
	ApPutInt("Balloons", g_ap.balloonsN);
	ApPutInt("RingPack", g_ap.ringPack);
	ApPutInt("DeathLink", g_ap.deathLink);
	ApPutInt("DLRing", g_ap.dlRing);
	ApPutInt("DLRace", g_ap.dlRace);
	ApPutInt("RevWins", g_ap.reverseWins);
	ApPutInt("RevLock", g_ap.lockReverse);
	if (request) {
		char b[16];
		snprintf(b, sizeof(b), "%lu", static_cast<unsigned long>(GetTickCount()));
		WritePrivateProfileStringA("Connection", "Request", b, g_connPath);
	}
}

struct DlgText {
	const wchar_t *title, *secConn, *server, *slot, *pass, *connect, *connHint, *secYaml, *startChar, *startCourse,
		*emeralds, *unlocks, *coins, *wins, *winsPerChar, *dir, *makeYaml, *close, *saved, *yamlOk, *yamlNext,
		*errName, *errNothing, *errWrite, *errFew, *doors, *balloons, *deathLink, *ringPack, *dlRing, *dlRace, *reverseWins, *lockReverse;
};
static const DlgText kDlg[2] = {
	{ L"Archipelago", L"Server connection", L"Server (host:port):", L"Player name (slot):", L"Password (if any):",
	  L"Save and connect",
	  L"The Archipelago client (Launcher > Sonic R Client) reads these settings and connects by itself. "
	  L"The player name must match the name in the YAML.",
	  L"Create a YAML", L"Starting character:", L"Starting course:", L"Chaos Emeralds are checks",
	  L"Character unlocks (4 duels + Super Sonic) are checks", L"Tokens (2 per course, not Radiant Emerald) are checks (more checks = more Ring Packs)",
	  L"Winning a race is a check (goal: win them all)", L"One win per character and per course",
	  L"Archipelago 'Players' folder (optional):", L"Create the YAML", L"Close",
	  L"Settings saved. If the Sonic R Client is open it connects now; otherwise open it from the Archipelago Launcher.",
	  L"YAML created:\n", L"\n\nCopy it to the Players folder of Archipelago if it is not there yet, then click Generate in the Launcher.",
	  L"The player name must be 1 to 16 letters, digits, '_' or '-'.",
	  L"Select at least one kind of check (emeralds, unlocks, tokens or race wins).",
	  L"Could not write the file:\n",
	  L"Not enough checks: you start with 1 character and 1 course, and the 13 others must be found, so at least "
	  L"13 checks are needed (18 if Reverse is locked). Enable tokens, balloons or race wins.",
	  L"The 12 ring doors (20 or 50 rings) are checks",
	  L"Balloons per character that are checks (0-25, 5 per course):",
	  L"DeathLink: losing all your rings makes linked players lose theirs",
	  L"Rings given by each Ring Pack (1-999):", L"... DeathLink when you lose ALL your rings",
	  L"... DeathLink when you lose a race (not 1st)",
	  L"Winning each course in Reverse mode is a check (5)",
	  L"Reverse mode is locked: find the 'Unlock: Reverse - course' items first (5 more items)" },
	{ L"Archipelago", L"Connexion au serveur", L"Serveur (h\u00f4te:port) :", L"Nom du joueur (slot) :",
	  L"Mot de passe (si besoin) :", L"Enregistrer et connecter",
	  L"Le client Archipelago (Launcher > Sonic R Client) lit ces r\u00e9glages et se connecte tout seul. "
	  L"Le nom du joueur doit \u00eatre celui du YAML.",
	  L"Cr\u00e9er un YAML", L"Perso de d\u00e9part :", L"Course de d\u00e9part :", L"Les Chaos Emeralds sont des checks",
	  L"Les d\u00e9blocages de persos (4 duels + Super Sonic) sont des checks", L"Les jetons (2 par course, sauf Radiant Emerald) sont des checks (plus de checks = plus de Ring Packs)",
	  L"Gagner une course est un check (objectif : toutes les gagner)", L"Une victoire par perso et par course",
	  L"Dossier \u00ab Players \u00bb d'Archipelago (facultatif) :", L"Cr\u00e9er le YAML", L"Fermer",
	  L"R\u00e9glages enregistr\u00e9s. Si le Sonic R Client est ouvert, il se connecte maintenant ; sinon ouvre-le depuis le Launcher d'Archipelago.",
	  L"YAML cr\u00e9\u00e9 :\n", L"\n\nCopie-le dans le dossier Players d'Archipelago s'il n'y est pas d\u00e9j\u00e0, puis clique sur Generate dans le Launcher.",
	  L"Le nom du joueur doit faire 1 \u00e0 16 caract\u00e8res : lettres, chiffres, \u00ab _ \u00bb ou \u00ab - \u00bb.",
	  L"Coche au moins un type de check (\u00e9meraudes, d\u00e9blocages, jetons ou victoires).",
	  L"Impossible d'\u00e9crire le fichier :\n",
	  L"Pas assez de checks : tu commences avec 1 perso et 1 course, et les 13 autres sont \u00e0 trouver, donc il faut "
	  L"au moins 13 checks (18 si le Reverse est verrouill\u00e9). Active les jetons, les ballons ou les victoires de course.",
	  L"Les 12 portes \u00e0 rings (20 ou 50 anneaux) sont des checks",
	  L"Ballons par perso qui sont des checks (0 \u00e0 25, 5 par course) :",
	  L"DeathLink : perdre tous ses anneaux fait perdre les leurs aux joueurs li\u00e9s",
	  L"Anneaux donn\u00e9s par chaque Ring Pack (1 \u00e0 999) :", L"... DeathLink quand tu perds TOUS tes anneaux",
	  L"... DeathLink quand tu perds une course (pas 1er)",
	  L"Gagner chaque course en mode Reverse est un check (5)",
	  L"Mode Reverse verrouill\u00e9 : il faut trouver les objets \u00ab Unlock: Reverse - course \u00bb (5 objets de plus)" },
};

enum { IDC_SERVER = 3001, IDC_SLOT, IDC_PASS, IDC_CHAR, IDC_COURSE, IDC_EMER, IDC_UNLK, IDC_COIN, IDC_WINS,
	IDC_WINC, IDC_DOOR, IDC_DEATH, IDC_DLRING, IDC_DLRACE, IDC_REVW, IDC_REVL, IDC_BALL, IDC_RINGS, IDC_DIR, IDB_CONNECT, IDB_YAML, IDB_CLOSE };
static volatile int g_dlgDone;
static bool g_dlgClassRegistered;

static void ReadDialog(HWND d)
{
	GetWindowTextW(GetDlgItem(d, IDC_SERVER), g_ap.server, 128);
	GetWindowTextW(GetDlgItem(d, IDC_SLOT), g_ap.slot, 40);
	GetWindowTextW(GetDlgItem(d, IDC_PASS), g_ap.password, 64);
	GetWindowTextW(GetDlgItem(d, IDC_DIR), g_ap.playersDir, MAX_PATH);
	TrimW(g_ap.server); TrimW(g_ap.slot); TrimW(g_ap.playersDir);
	int v = static_cast<int>(SendMessageW(GetDlgItem(d, IDC_CHAR), CB_GETCURSEL, 0, 0));
	g_ap.startChar = (v < 0 || v > 4) ? 0 : v;
	v = static_cast<int>(SendMessageW(GetDlgItem(d, IDC_COURSE), CB_GETCURSEL, 0, 0));
	g_ap.startCourse = (v < 0 || v > 3) ? 0 : v;
	g_ap.emeralds = SendMessageW(GetDlgItem(d, IDC_EMER), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.unlocks = SendMessageW(GetDlgItem(d, IDC_UNLK), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.coins = SendMessageW(GetDlgItem(d, IDC_COIN), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.wins = SendMessageW(GetDlgItem(d, IDC_WINS), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.winsPerChar = SendMessageW(GetDlgItem(d, IDC_WINC), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.doors = SendMessageW(GetDlgItem(d, IDC_DOOR), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.deathLink = SendMessageW(GetDlgItem(d, IDC_DEATH), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.dlRing = SendMessageW(GetDlgItem(d, IDC_DLRING), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.dlRace = SendMessageW(GetDlgItem(d, IDC_DLRACE), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.reverseWins = SendMessageW(GetDlgItem(d, IDC_REVW), BM_GETCHECK, 0, 0) == BST_CHECKED;
	g_ap.lockReverse = SendMessageW(GetDlgItem(d, IDC_REVL), BM_GETCHECK, 0, 0) == BST_CHECKED;
	wchar_t num[16];
	GetWindowTextW(GetDlgItem(d, IDC_BALL), num, 16);
	g_ap.balloonsN = ParseInt(num, 0, 0, 25);
	GetWindowTextW(GetDlgItem(d, IDC_RINGS), num, 16);
	g_ap.ringPack = ParseInt(num, 10, 1, 999);
}

static void CreateYamlFile(HWND d)
{
	const DlgText &T = kDlg[g_lang];
	if (!ValidSlot(g_ap.slot)) { MessageBoxW(d, T.errName, T.title, MB_OK | MB_ICONERROR); return; }
	if (!g_ap.emeralds && !g_ap.unlocks && !g_ap.coins && !g_ap.wins) {
		MessageBoxW(d, T.errNothing, T.title, MB_OK | MB_ICONERROR);
		return;
	}
	if (CountChecks(g_ap.emeralds, g_ap.unlocks, g_ap.coins, g_ap.wins, g_ap.winsPerChar, g_ap.doors,
			g_ap.balloonsN, g_ap.reverseWins) < ItemsNeeded(g_ap.lockReverse)) {
		MessageBoxW(d, T.errFew, T.title, MB_OK | MB_ICONERROR);
		return;
	}
	char name[48];
	WideCharToMultiByte(CP_UTF8, 0, g_ap.slot, -1, name, sizeof(name), NULL, NULL);
	const std::string yaml = BuildYaml(name, g_ap.startChar, g_ap.startCourse, g_ap.emeralds, g_ap.unlocks,
		g_ap.coins, g_ap.wins, g_ap.winsPerChar, g_ap.doors, g_ap.balloonsN, g_ap.deathLink, g_ap.dlRing, g_ap.dlRace,
		g_ap.ringPack, g_ap.reverseWins, g_ap.lockReverse);

	wchar_t file[MAX_PATH + 80];
	if (g_ap.playersDir[0] && GetFileAttributesW(g_ap.playersDir) != INVALID_FILE_ATTRIBUTES)
		lstrcpynW(file, g_ap.playersDir, MAX_PATH);
	else
		MultiByteToWideChar(CP_ACP, 0, g_modDir, -1, file, MAX_PATH);
	const int n = lstrlenW(file);
	if (n > 0 && file[n - 1] != L'\\' && file[n - 1] != L'/') lstrcatW(file, L"\\");
	lstrcatW(file, L"SonicR_");
	lstrcatW(file, g_ap.slot);
	lstrcatW(file, L".yaml");

	FILE *f = _wfopen(file, L"wb");
	if (!f) {
		wchar_t msg[MAX_PATH + 160];
		lstrcpyW(msg, T.errWrite);
		lstrcatW(msg, file);
		MessageBoxW(d, msg, T.title, MB_OK | MB_ICONERROR);
		return;
	}
	fwrite(yaml.data(), 1, yaml.size(), f);
	fclose(f);
	Log("YAML cree (%u octets)", static_cast<unsigned>(yaml.size()));

	wchar_t msg[MAX_PATH + 400];
	lstrcpyW(msg, T.yamlOk);
	lstrcatW(msg, file);
	lstrcatW(msg, T.yamlNext);
	MessageBoxW(d, msg, T.title, MB_OK | MB_ICONINFORMATION);
}

static LRESULT CALLBACK ApDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	const DlgText &T = kDlg[g_lang];
	switch (msg) {
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case IDB_CONNECT:
			ReadDialog(h);
			if (!ValidSlot(g_ap.slot)) { MessageBoxW(h, T.errName, T.title, MB_OK | MB_ICONERROR); return 0; }
			SaveAp(true);
			MessageBoxW(h, T.saved, T.title, MB_OK | MB_ICONINFORMATION);
			return 0;
		case IDB_YAML:
			ReadDialog(h);
			CreateYamlFile(h);
			SaveAp(false);
			return 0;
		case IDB_CLOSE:
			ReadDialog(h);
			SaveAp(false);
			g_dlgDone = 1;
			return 0;
		}
		return 0;
	case WM_CLOSE:
		ReadDialog(h);
		SaveAp(false);
		g_dlgDone = 1;
		return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static void ShowApDialog(HWND owner)
{
	const DlgText &T = kDlg[g_lang];
	LoadAp();
	if (!g_dlgClassRegistered) {
		WNDCLASSW wc;
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = ApDlgProc;
		wc.hInstance = GetModuleHandleA(NULL);
		wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
		wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
		wc.lpszClassName = L"SonicRArchipelagoDlg";
		if (!RegisterClassW(&wc)) { Log("RegisterClass (dialogue) a echoue (%lu)", GetLastError()); return; }
		g_dlgClassRegistered = true;
	}
	const int pad = 10, labelW = 190, inW = 330, rowH = 26;
	const int clientW = pad * 2 + labelW + inW, clientH = 688;
	RECT rc = { 0, 0, clientW, clientH };
	const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
	AdjustWindowRect(&rc, style, FALSE);
	const int w = rc.right - rc.left, hgt = rc.bottom - rc.top;
	const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - hgt) / 2;
	HWND dlg = CreateWindowExW(WS_EX_TOPMOST, L"SonicRArchipelagoDlg", T.title, style, x, y, w, hgt, owner, NULL,
		GetModuleHandleA(NULL), NULL);
	if (!dlg) { Log("CreateWindow (dialogue) a echoue (%lu)", GetLastError()); return; }

	int cy = pad;
	MakeControl(dlg, L"STATIC", T.secConn, SS_LEFT, pad, cy, clientW - pad * 2, 18, 0);
	cy += 24;
	MakeControl(dlg, L"STATIC", T.server, SS_LEFT, pad, cy + 4, labelW, 18, 0);
	HWND e1 = MakeControl(dlg, L"EDIT", g_ap.server, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, pad + labelW, cy, inW, 22, IDC_SERVER);
	cy += rowH + 2;
	MakeControl(dlg, L"STATIC", T.slot, SS_LEFT, pad, cy + 4, labelW, 18, 0);
	MakeControl(dlg, L"EDIT", g_ap.slot, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, pad + labelW, cy, inW, 22, IDC_SLOT);
	cy += rowH + 2;
	MakeControl(dlg, L"STATIC", T.pass, SS_LEFT, pad, cy + 4, labelW, 18, 0);
	MakeControl(dlg, L"EDIT", g_ap.password, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, pad + labelW, cy, inW, 22, IDC_PASS);
	cy += rowH + 6;
	MakeControl(dlg, L"BUTTON", T.connect, BS_PUSHBUTTON | WS_TABSTOP, pad + labelW, cy, 220, 26, IDB_CONNECT);
	cy += 32;
	MakeControl(dlg, L"STATIC", T.connHint, SS_LEFT, pad, cy, clientW - pad * 2, 34, 0);
	cy += 44;
	MakeControl(dlg, L"STATIC", T.secYaml, SS_LEFT, pad, cy, clientW - pad * 2, 18, 0);
	cy += 24;
	MakeControl(dlg, L"STATIC", T.startChar, SS_LEFT, pad, cy + 4, labelW, 18, 0);
	HWND cc = MakeControl(dlg, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, pad + labelW, cy, 200, 160, IDC_CHAR);
	cy += rowH + 2;
	MakeControl(dlg, L"STATIC", T.startCourse, SS_LEFT, pad, cy + 4, labelW, 18, 0);
	HWND cr = MakeControl(dlg, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, pad + labelW, cy, 200, 160, IDC_COURSE);
	cy += rowH + 4;
	const wchar_t *chk[11] = { T.emeralds, T.unlocks, T.coins, T.wins, T.winsPerChar, T.doors, T.deathLink, T.dlRing,
		T.dlRace, T.reverseWins, T.lockReverse };
	const bool val[11] = { g_ap.emeralds, g_ap.unlocks, g_ap.coins, g_ap.wins, g_ap.winsPerChar, g_ap.doors,
		g_ap.deathLink, g_ap.dlRing, g_ap.dlRace, g_ap.reverseWins, g_ap.lockReverse };
	for (int i = 0; i < 11; i++) {
		HWND b = MakeControl(dlg, L"BUTTON", chk[i], BS_AUTOCHECKBOX | WS_TABSTOP, pad, cy, clientW - pad * 2, 20, IDC_EMER + i);
		if (b) SendMessageW(b, BM_SETCHECK, val[i] ? BST_CHECKED : BST_UNCHECKED, 0);
		cy += 24;
	}
	cy += 4;
	{   // valeurs numériques : ballons par perso (0-25) et anneaux par Ring Pack (1-999)
		wchar_t num[16];
		IntToWide(g_ap.balloonsN, num);
		MakeControl(dlg, L"STATIC", T.balloons, SS_LEFT, pad, cy + 4, clientW - pad * 2 - 80, 18, 0);
		MakeControl(dlg, L"EDIT", num, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, clientW - pad - 70, cy, 70, 22,
			IDC_BALL);
		cy += rowH + 2;
		IntToWide(g_ap.ringPack, num);
		MakeControl(dlg, L"STATIC", T.ringPack, SS_LEFT, pad, cy + 4, clientW - pad * 2 - 80, 18, 0);
		MakeControl(dlg, L"EDIT", num, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, clientW - pad - 70, cy, 70, 22,
			IDC_RINGS);
		cy += rowH + 6;
	}
	MakeControl(dlg, L"STATIC", T.dir, SS_LEFT, pad, cy, clientW - pad * 2, 18, 0);
	cy += 20;
	MakeControl(dlg, L"EDIT", g_ap.playersDir, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, pad, cy, clientW - pad * 2, 22, IDC_DIR);
	cy += 34;
	MakeControl(dlg, L"BUTTON", T.makeYaml, BS_PUSHBUTTON | WS_TABSTOP, pad, cy, 200, 28, IDB_YAML);
	MakeControl(dlg, L"BUTTON", T.close, BS_PUSHBUTTON | WS_TABSTOP, clientW - pad - 120, cy, 120, 28, IDB_CLOSE);
	(void)e1;

	for (int i = 0; i < NCHAR && i < 5; i++) {
		wchar_t nm[64];
		Widen(kCharNames[i], nm, 64);
		SendMessageW(cc, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(nm));
	}
	for (int i = 0; i < 4; i++) {
		wchar_t nm[64];
		const int cidx = (i == 0) ? 0 : (i == 1) ? 1 : (i == 2) ? 2 : 3;   // Resort, Radical, Reactive, Regal
		Widen(kCourseNames[cidx], nm, 64);
		SendMessageW(cr, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(nm));
	}
	SendMessageW(cc, CB_SETCURSEL, g_ap.startChar, 0);
	SendMessageW(cr, CB_SETCURSEL, g_ap.startCourse, 0);

	g_dlgDone = 0;
	EnableWindow(owner, FALSE);
	ShowWindow(dlg, SW_SHOW);
	SetForegroundWindow(dlg);
	while (!g_dlgDone) {
		MSG m;
		while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
			if (m.message == WM_QUIT) {
				PostQuitMessage(static_cast<int>(m.wParam));
				g_dlgDone = 1;
				break;
			}
			if (!IsDialogMessageW(dlg, &m)) {
				TranslateMessage(&m);
				DispatchMessageW(&m);
			}
		}
		if (!g_dlgDone) MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
	}
	EnableWindow(owner, TRUE);
	DestroyWindow(dlg);
	SetForegroundWindow(owner);
}

// Pendant que le tableau est ouvert, le client Archipelago remet le profil à zéro, applique les objets reçus et
// écrit Locked/Status : on relit tout toutes les 0,4 s pour que les boutons, la case Randomizer et le statut suivent.
static void RefreshMenu()
{
	ReloadLive();
	const bool gate = g_gate || g_locked;
	for (int ch = 0; ch < NCHAR; ch++) {
		for (int c = 0; c < NCOURSE; c++) {
			const bool allowed = !gate || (CharUnlocked(ch) && CourseOpen(c));
			const bool canDuel = allowed && kChallenger[c] >= 0 && kChallenger[c] != ch;
			if (g_btnGo[ch][c] && (IsWindowEnabled(g_btnGo[ch][c]) != 0) != allowed)
				EnableWindow(g_btnGo[ch][c], allowed);
			if (g_btnDuel[ch][c] && (IsWindowEnabled(g_btnDuel[ch][c]) != 0) != canDuel)
				EnableWindow(g_btnDuel[ch][c], canDuel);
			if (g_btnBal[ch][c] && (IsWindowEnabled(g_btnBal[ch][c]) != 0) != allowed)
				EnableWindow(g_btnBal[ch][c], allowed);
			const bool canRev = allowed && ReverseOpen(c);
			if (g_btnRev[ch][c] && (IsWindowEnabled(g_btnRev[ch][c]) != 0) != canRev)
				EnableWindow(g_btnRev[ch][c], canRev);
		}
	}
	if (g_refreshBtn && g_refreshAt && GetTickCount() - g_refreshAt > 1500) {     // fin du retour visuel du bouton
		g_refreshAt = 0;
		SetWindowTextW(g_refreshBtn, kText[g_lang].refresh);
	}
	if (g_statCtl && lstrcmpW(g_statShown, g_status) != 0) {
		lstrcpynW(g_statShown, g_status, 160);
		SetWindowTextW(g_statCtl, g_status);
	}
	if (g_gateChk) {
		const bool wantEnabled = !g_locked;
		if ((IsWindowEnabled(g_gateChk) != 0) != wantEnabled) EnableWindow(g_gateChk, wantEnabled);
		const LRESULT want = gate ? BST_CHECKED : BST_UNCHECKED;
		if (SendMessageW(g_gateChk, BM_GETCHECK, 0, 0) != want) SendMessageW(g_gateChk, BM_SETCHECK, want, 0);
	}
}

// Construit la fenêtre, tourne jusqu'au clic, la détruit. Le résultat est dans g_action.
static void RunMenuOnce()
{
	const Text &T = kText[g_lang];
	const int labelW = 110, cellW = 44, headH = 36, rowH = 26, pad = 8, hintH = 34, footH = 58, statH = 18;
	const int clientW = pad * 2 + labelW + NCOURSE * cellW * NKIND;
	const int clientH = pad * 2 + headH + NCHAR * rowH + hintH + statH + footH;
	const bool gate = g_gate || g_locked;
	RECT rc = { 0, 0, clientW, clientH };
	const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
	AdjustWindowRect(&rc, style, FALSE);
	const int w = rc.right - rc.left, hgt = rc.bottom - rc.top;
	const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - hgt) / 2;

	HWND owner = Mem<HWND>(game::GameWindow);
	HWND wnd = CreateWindowExW(WS_EX_TOPMOST, L"SonicRArchipelagoMenu", T.title, style, x, y, w, hgt,
		IsWindow(owner) ? owner : NULL, NULL, GetModuleHandleA(NULL), NULL);
	if (!wnd) { Log("CreateWindow a echoue (%lu)", GetLastError()); g_action = ACT_NONE; return; }
	memset(g_btnGo, 0, sizeof(g_btnGo));
	memset(g_btnDuel, 0, sizeof(g_btnDuel));
	memset(g_btnBal, 0, sizeof(g_btnBal));
	memset(g_btnRev, 0, sizeof(g_btnRev));
	g_statCtl = g_gateChk = g_refreshBtn = NULL;
	g_refreshAt = 0;

	// en-têtes : nom de la course + adversaire du duel
	for (int c = 0; c < NCOURSE; c++) {
		wchar_t head[160], tmp[64];
		Widen(kCourseNames[c], head, 64);
		lstrcatW(head, L"\n");
		if (kChallenger[c] >= 0) {
			Widen(kCharNames[kChallenger[c]], tmp, 64);
			lstrcatW(head, T.duelOf);
			lstrcatW(head, tmp);
			lstrcatW(head, L")");
		} else {
			lstrcatW(head, T.noDuel);
		}
		MakeControl(wnd, L"STATIC", head, SS_CENTER, pad + labelW + c * cellW * NKIND, pad, cellW * NKIND, headH - 2, 0);
	}
	// tableau perso x course
	for (int ch = 0; ch < NCHAR; ch++) {
		const int ry = pad + headH + ch * rowH;
		wchar_t name[64];
		Widen(kCharNames[ch], name, 64);
		MakeControl(wnd, L"STATIC", name, SS_LEFT, pad, ry + 5, labelW - 4, rowH - 6, 0);
		for (int c = 0; c < NCOURSE; c++) {
			const int bx = pad + labelW + c * cellW * NKIND;
			const int id = ID_BASE + (ch * NCOURSE + c) * NKIND;
			const bool allowed = !gate || (CharUnlocked(ch) && CourseOpen(c));
			const bool canDuel = allowed && kChallenger[c] >= 0 && kChallenger[c] != ch;
			g_btnGo[ch][c] = MakeControl(wnd, L"BUTTON", L"Go", BS_PUSHBUTTON | (allowed ? 0 : WS_DISABLED),
				bx + 2, ry, cellW - 4, rowH - 2, id);
			g_btnDuel[ch][c] = MakeControl(wnd, L"BUTTON", L"Duel", BS_PUSHBUTTON | (canDuel ? 0 : WS_DISABLED),
				bx + cellW + 2, ry, cellW - 4, rowH - 2, id + KIND_DUEL);
			g_btnBal[ch][c] = MakeControl(wnd, L"BUTTON", T.balloonBtn, BS_PUSHBUTTON | (allowed ? 0 : WS_DISABLED),
				bx + cellW * 2 + 2, ry, cellW - 4, rowH - 2, id + KIND_BALLOON);
			g_btnRev[ch][c] = MakeControl(wnd, L"BUTTON", T.reverseBtn,
				BS_PUSHBUTTON | ((allowed && ReverseOpen(c)) ? 0 : WS_DISABLED),
				bx + cellW * 3 + 2, ry, cellW - 4, rowH - 2, id + KIND_REVERSE);
		}
	}
	const int hy = pad + headH + NCHAR * rowH + 2;
	MakeControl(wnd, L"STATIC", T.hint, SS_LEFT, pad, hy, clientW - pad * 2, hintH - 4, 0);
	g_statCtl = MakeControl(wnd, L"STATIC", g_status, SS_LEFT, pad, hy + hintH, clientW - pad * 2, statH - 2, 0);
	lstrcpynW(g_statShown, g_status, 160);
	const int fy = hy + hintH + statH;
	MakeControl(wnd, L"BUTTON", T.options, BS_PUSHBUTTON, pad, fy, 150, 26, ID_OPTIONS);
	MakeControl(wnd, L"BUTTON", T.otherLang, BS_PUSHBUTTON, pad + 158, fy, 100, 26, ID_LANG);
	MakeControl(wnd, L"BUTTON", T.apButton, BS_PUSHBUTTON, pad + 266, fy, 130, 26, ID_AP);
	MakeControl(wnd, L"BUTTON", T.conButton, BS_PUSHBUTTON, pad + 404, fy, 110, 26, ID_CON);
	g_refreshBtn = MakeControl(wnd, L"BUTTON", T.refresh, BS_PUSHBUTTON, pad + 522, fy, 120, 26, ID_REFRESH);
	HWND chk = MakeControl(wnd, L"BUTTON", T.gate, BS_AUTOCHECKBOX | (g_locked ? WS_DISABLED : 0), pad, fy + 32,
		clientW - pad * 2, 20, ID_GATE);
	if (chk) SendMessageW(chk, BM_SETCHECK, gate ? BST_CHECKED : BST_UNCHECKED, 0);
	g_gateChk = chk;

	g_done = 0;
	g_action = ACT_NONE;
	ShowWindow(wnd, SW_SHOW);
	SetForegroundWindow(wnd);
	SetTimer(wnd, 1, 400, NULL);                 // rafraîchissement (voir RefreshMenu)
	while (!g_done) {
		MSG m;
		while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
			if (m.message == WM_QUIT) {          // le jeu veut quitter : on laisse passer
				PostQuitMessage(static_cast<int>(m.wParam));
				g_done = 1;
				break;
			}
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
		if (!g_done) MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
	}
	DestroyWindow(wnd);
	memset(g_btnGo, 0, sizeof(g_btnGo));
	memset(g_btnDuel, 0, sizeof(g_btnDuel));
	memset(g_btnBal, 0, sizeof(g_btnBal));
	memset(g_btnRev, 0, sizeof(g_btnRev));
	g_statCtl = g_gateChk = g_refreshBtn = NULL;
	if (IsWindow(owner)) SetForegroundWindow(owner);
}

// Affiche le tableau (modal, sur le thread du jeu). Retourne ACT_LAUNCH, ACT_OPTIONS ou ACT_NONE.
static int ShowMenu()
{
	if (!g_classRegistered) {
		WNDCLASSW wc;
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = MenuProc;
		wc.hInstance = GetModuleHandleA(NULL);
		wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
		wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
		wc.lpszClassName = L"SonicRArchipelagoMenu";
		if (!RegisterClassW(&wc)) { Log("RegisterClass a echoue (%lu)", GetLastError()); return ACT_NONE; }
		g_classRegistered = true;
	}
	do { ReloadLive(); RunMenuOnce(); } while (g_action == ACT_REBUILD);    // changement de langue / case randomizer
	return g_action;
}

// ------------------------------------------------------------------ remplacements des écrans
static void SnapshotGates();   // défini plus bas
static bool g_gateSnap;        // instantané des portes pris pour la course en cours
static int __cdecl MainMenu_r()
{
	g_duelPending = false;
	Mem<int>(game::MenuChoice) = 0;                    // ni "contre la montre" (6) ni autre mode
	ReloadLive();
	if (!g_locked && (GetAsyncKeyState(VK_SHIFT) & 0x8000)) {   // menus d'origine (interdits en mode Archipelago)
		g_vanilla = true;
		Log("menu principal d'origine");
		return Orig_MainMenu();
	}
	g_vanilla = false;
	InterlockedExchange(&g_req.pending, 0);
	const int act = ShowMenu();
	if (act == ACT_LAUNCH) {
		Log("demande : %s sur %s%s", kCharNames[g_req.character], kCourseNames[g_req.course],
			g_req.kind == KIND_DUEL ? " (duel)" : g_req.kind == KIND_BALLOON ? " (ballon)"
			: g_req.kind == KIND_REVERSE ? " (reverse)" : "");
		return 1;        // mode course normale
	}
	if (act == ACT_OPTIONS) {
		Log("options du jeu");
		return 5;        // le jeu ouvre son écran d'options (0x4335D0), puis revient au menu principal
	}
	return 0;            // retour à l'écran titre
}

static int __cdecl CharSelect_r()
{
	if (g_vanilla) return Orig_CharSelect();
	if (!g_req.pending) return 0;                      // retour au menu principal (le nôtre)
	if (g_req.kind == KIND_BALLOON || g_req.kind == KIND_REVERSE) {
		// Réglages du contre-la-montre tels que la boucle principale les pose avant l'écran des persos (0x43ADC2) :
		// mode 2, un joueur, 0x85DF28 = 1, et TAttack = 3 (Ballon) ou 1 (Reverse).
		Mem<int>(game::GameMode) = 2;
		Mem<int>(game::TAttackMode) = (g_req.kind == KIND_BALLOON) ? 3 : 1;
		Mem<int>(game::NumPlayers) = 1;
		Mem<int>(game::GamePhase) = 1;
	}
	short chars[5];
	PickOpponents(g_req.character, chars);
	for (int i = 0; i < 5; i++) game::PlayerChar(i) = chars[i];
	for (int i = 0; i < 4; i++) Mem<int>(game::ChosenChars + 4 * i) = chars[i];
	Log("persos : joueur=%d adversaires=%d,%d,%d,%d", chars[0], chars[1], chars[2], chars[3], chars[4]);
	return 1;
}

static int __cdecl CourseSelect_r()
{
	if (g_vanilla) return Orig_CourseSelect();
	if (!g_req.pending) return 0;                      // retour (vers le choix du perso, puis menu)
	Mem<int>(game::CurrentCourse) = g_req.course + 1;
	g_duelPending = g_req.kind == KIND_DUEL && kChallenger[g_req.course] >= 0;
	InterlockedExchange(&g_req.pending, 0);
	Log("course %d lancee", g_req.course + 1);
	return 1;
}

// Appelé à la place de "call 0x43CEE0", juste avant la boucle de course. Pour un duel, on refait ce que
// fait le jeu quand le joueur accepte un défi : 0x41DF10 (mode 3, challenger = joueur 2), puis mode 4 et
// 0x41DE90 (voir 0x43BE7D). On revient ensuite dans la boucle avec ebx=1, esi=0 comme le jeu.
static void __cdecl RaceInit_r()
{
	Orig_RaceInit();
	g_duelWait = 0;
	g_gateSnap = false;
	SnapshotGates();
	if (!g_duelPending) return;
	g_duelPending = false;
	Log("duel : avant  mode=%d course=%d joueur=%d adversaire=%d", Mem<int>(game::GameMode),
		Mem<int>(game::CurrentCourse), game::PlayerChar(0), game::PlayerChar(1));
	ChallengeSetup();
	Log("duel : apres 0x41DF10  mode=%d adversaire=%d", Mem<int>(game::GameMode), game::PlayerChar(1));
	Mem<int>(game::GamePhase) = 2;
	Mem<int>(game::GameMode) = 4;
	DuelSetup();
	Log("duel lance : mode=%d joueur=%d adversaire=%d", Mem<int>(game::GameMode), game::PlayerChar(0),
		game::PlayerChar(1));
}

// Le jeu teste les portes pour chaque joueur, adversaires compris : on retient quel joueur est en cours de test,
// pour ne signaler que les portes ouvertes par le joueur 1.
static void *g_gateOwner;
static int g_gateOrd[64];    // numéro de chaque porte à rings (1, 2, ...) dans l'ordre du tableau ; 0 = pas une porte à rings
static int g_gateCost[64];   // coût en anneaux

static void __cdecl GateCheck_r(void *player)
{
	g_gateOwner = player;
	Orig_GateCheck(player);
	g_gateOwner = NULL;
}

// Remplace "call 0x441AF0" : ouvre la porte comme le jeu, puis note l'événement pour Archipelago.
static void __cdecl GateOpen_r(int index)
{
	const bool human = g_gateOwner == reinterpret_cast<void *>(game::Players);
	Orig_GateOpen(index);
	const int course = Mem<int>(game::CurrentCourse);
	if (!human) {                                  // un adversaire (ordinateur) a ouvert la porte : pas un check
		Log("porte %d de la course %d ouverte par un adversaire (ignoree)", index + 1, course);
		ConNote("un adversaire a ouvert la porte %d (ignoree, pas un check)", index + 1);
		return;
	}
	const bool known = g_gateSnap && index >= 0 && index < 64 && g_gateOrd[index] > 0;
	const int ord = known ? g_gateOrd[index] : index + 1;
	const int cost = known ? g_gateCost[index] : 0;
	Event("gate %d %d %d", course, ord, cost);
	Log("porte a rings ouverte par le joueur 1 : course %d, porte %d (%d anneaux)", course, ord, cost);
	ConNote("%s : porte a rings n.%d (%d anneaux) ouverte par toi", kCourseNames[(course >= 1 && course <= 5) ? course - 1 : 0],
		ord, cost);
}

// Instantané des portes à rings de la course (état 1 = fermée) : numéro et coût. Écrit "racegates" pour que le client
// vérifie le nombre et les coûts attendus. Sans effet si le tableau n'est pas encore chargé.
static void SnapshotGates()
{
	const int total = Mem<int>(game::GateCount);
	const uint8_t *arr = reinterpret_cast<const uint8_t *>(Mem<uintptr_t>(game::GateArray));
	if (!arr || total <= 0 || total > 64 || IsBadReadPtr(arr, total * 12)) return;
	memset(g_gateOrd, 0, sizeof(g_gateOrd));
	memset(g_gateCost, 0, sizeof(g_gateCost));
	int ring = 0;
	char costs[256];
	costs[0] = 0;
	size_t used = 0;
	for (int i = 0; i < total; i++) {
		const short state = *reinterpret_cast<const short *>(arr + i * 12 + 8);
		const short cost = *reinterpret_cast<const short *>(arr + i * 12 + 10);
		g_gateCost[i] = cost;
		if (state == 1 && used + 8 < sizeof(costs)) {
			g_gateOrd[i] = ++ring;
			used += static_cast<size_t>(snprintf(costs + used, sizeof(costs) - used, "%s%d", ring > 1 ? "," : "", cost));
		}
	}
	g_gateSnap = true;
	const int course = Mem<int>(game::CurrentCourse);
	Log("course %d : %d porte(s) dont %d a rings (couts : %s)", course, total, ring, ring ? costs : "-");
	ConNote("course %d : %d porte(s) a rings detectee(s) (couts : %s)", course, ring, ring ? costs : "-");
	Event("racegates %d %d %s", course, ring, ring ? costs : "-");
}

// ------------------------------------------------------------------ événements du loader
extern "C" __declspec(dllexport) void __cdecl OnFrame()
{
	// F9 : affiche / masque la console Archipelago (seulement si le jeu ou la console a le focus).
	static bool f9 = false;
	const bool down = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
	if (down && !f9) {
		HWND fg = GetForegroundWindow();
		if (fg == Mem<HWND>(game::GameWindow) || fg == g_conWnd) ConRequest(3);
	}
	f9 = down;
	// Portes : instantané tardif si le tableau n'était pas encore chargé au départ de la course.
	if (!g_gateSnap) {
		const int course = Mem<int>(game::CurrentCourse);
		if (course >= 1 && course <= 5) SnapshotGates();
	}
	// Diagnostic : un duel demandé qui ne démarre jamais (le hook d'entrée de course n'est pas atteint).
	if (g_duelPending) {
		if (++g_duelWait == 900) Log("ATTENTION : duel demande, mais le demarrage de course n'a pas ete atteint apres ~15 s");
	} else {
		g_duelWait = 0;
	}
}

extern "C" __declspec(dllexport) void __cdecl Init(const char *path)
{
	g_logPath[0] = 0;
	if (path && *path) {
		snprintf(g_logPath, sizeof(g_logPath), "%s\\SonicRArchipelago.log", path);
		FILE *f = fopen(g_logPath, "w");     // repart d'un journal vide à chaque lancement
		if (f) fclose(f);
	}
	Log("SonicRArchipelago 0.11 : Init");
	if (path && *path) snprintf(g_modDir, sizeof(g_modDir), "%s", path);
	{   // réglages Archipelago : %APPDATA%\\SonicRArchipelago\\connection.ini (sinon dans le dossier du mod)
		char appdata[MAX_PATH];
		const DWORD n = GetEnvironmentVariableA("APPDATA", appdata, sizeof(appdata));
		if (n > 0 && n < sizeof(appdata) - 40) {
			char dir[MAX_PATH];
			snprintf(dir, sizeof(dir), "%s\\SonicRArchipelago", appdata);
			CreateDirectoryA(dir, NULL);
			snprintf(g_connPath, sizeof(g_connPath), "%s\\connection.ini", dir);
		} else if (g_modDir[0]) {
			snprintf(g_connPath, sizeof(g_connPath), "%s\\connection.ini", g_modDir);
		}
		LoadAp();
		const char *slash = strrchr(g_connPath, '\\');                 // dossier de connection.ini
		if (slash) {
			const size_t len = static_cast<size_t>(slash - g_connPath);
			if (len < sizeof(g_sharedDir)) { memcpy(g_sharedDir, g_connPath, len); g_sharedDir[len] = 0; }
		}
		// Événements des portes et état du menu : dossier partagé avec le client (indépendant du dossier du jeu).
		if (g_sharedDir[0]) {
			snprintf(g_eventPath, sizeof(g_eventPath), "%s\\ap_events.txt", g_sharedDir);
			snprintf(g_statePath, sizeof(g_statePath), "%s\\menu_state.ini", g_sharedDir);
		}
		Log("evenements des portes : %s", g_eventPath[0] ? g_eventPath : "(aucun chemin)");
	}
	CreateThread(NULL, 0, ConsoleThread, NULL, 0, NULL);          // console Archipelago (fenêtre flottante)
	if (!g_eventPath[0] && path && *path) snprintf(g_eventPath, sizeof(g_eventPath), "%s\\ap_events.txt", path);
	LoadSettings(path);
	Log("langue=%s randomizer=%d", g_lang == LANG_FR_ ? "fr" : "en", g_gate ? 1 : 0);

	// On n'installe rien si le jeu n'est pas exactement celui analysé.
	struct Hook { uintptr_t site, target; void *replacement; const char *name; };
	const Hook hooks[] = {
		{ game::MainMenuCall, game::MainMenu, reinterpret_cast<void *>(MainMenu_r), "menu principal" },
		{ game::CharSelectCall, game::CharSelect, reinterpret_cast<void *>(CharSelect_r), "choix du perso" },
		{ game::CourseSelectCall, game::CourseSelect, reinterpret_cast<void *>(CourseSelect_r), "choix de la course" },
		{ game::RaceInitCall, game::RaceInit, reinterpret_cast<void *>(RaceInit_r), "entree de la course (duel)" },
		{ game::GateCheckCall, game::GateCheck, reinterpret_cast<void *>(GateCheck_r), "test des portes (joueur)" },
		{ game::GateOpenCallA, game::GateOpen, reinterpret_cast<void *>(GateOpen_r), "porte a rings (A)" },
		{ game::GateOpenCallB, game::GateOpen, reinterpret_cast<void *>(GateOpen_r), "porte a rings (B)" },
	};
	for (const Hook &h : hooks) {
		uintptr_t target = 0;
		if (!CallTarget(h.site, target) || target != h.target) {
			Log("ABANDON : %s : l'instruction en 0x%X n'est pas un appel vers 0x%X (trouve 0x%X). "
				"Ce n'est pas le SonicR.exe 2004 attendu.", h.name, (unsigned)h.site, (unsigned)h.target, (unsigned)target);
			return;
		}
	}
	for (const Hook &h : hooks) {
		if (PatchCall(h.site, h.replacement)) Log("hook installe : %s", h.name);
		else Log("ERREUR : impossible d'ecrire le hook : %s", h.name);
	}
}
