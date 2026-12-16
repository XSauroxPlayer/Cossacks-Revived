/* Cossacks.exe: picks the game (European Wars, or an expansion in a folder of its own) and the language, then starts
   the game's dmcr.exe (each keeps that name), which our ddraw.dll then plays in it.

   Cossacks.exe [--game ew|aow|btw] [--lang en|it|de|ru|uk] [--ask] [game arguments...]
   The choices go to CossacksRevived.ini next to it: [launcher] game, [game] language; the language also goes to the
   ini of the game started, English when that game lacks it (the expansions have English and Italian): ddraw.dll
   then gives the game the files of <its folder>\lang\<code>\. Only the games and languages whose folders are there
   are offered (European Wars and English always). The window is shown while [launcher] ask=1; its "don't ask again" box sets ask=0 (--ask
   shows it anyway; ask=1 in the ini brings it back). Arguments it does not know are passed to the game. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <string.h>

#define ID_GAME 100        /* + index in g_games */
#define ID_LANG 110        /* + index in g_langs */
#define ID_DONT_ASK 130

static const struct { const char *code; const wchar_t *name, *dir; } g_games[] = {
    { "ew", L"European Wars", L"" }, { "aow", L"The Art of War", L"ArtOfWar" }, { "btw", L"Back to War", L"BackToWar" },
};
static const struct { const char *code; const wchar_t *name; } g_langs[] = {
    { "en", L"English" }, { "it", L"Italiano" }, { "de", L"Deutsch" }, { "ru", L"Русский" }, { "uk", L"Українська" },
};
static BOOL g_have_game[ARRAYSIZE(g_games)];  /* <dir>\dmcr.exe is there */
static BOOL g_have_lang[ARRAYSIZE(g_langs)];  /* <a game's dir>\lang\<code> is there */
static wchar_t g_dir[MAX_PATH], g_ini[MAX_PATH];
static int g_choice = -1, g_lang = 0;
static BOOL g_dont_ask;
static HFONT g_font, g_title, g_big;

static int game_index(const char *code)
{
    for (int i = 0; i < ARRAYSIZE(g_games); i++)
        if (g_have_game[i] && !lstrcmpiA(code, g_games[i].code)) return i;
    return -1;
}

static int lang_index(const char *code)
{
    for (int i = 0; i < ARRAYSIZE(g_langs); i++)
        if (g_have_lang[i] && !lstrcmpiA(code, g_langs[i].code)) return i;
    return -1;
}

static BOOL exists(const wchar_t *path, BOOL dir)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) == !dir;
}

static void game_dir(int i, wchar_t *out)
{
    wsprintfW(out, *g_games[i].dir ? L"%s\\%s" : L"%s%s", g_dir, g_games[i].dir);
}

static void game_exe(int i, wchar_t *out)
{
    game_dir(i, out);
    lstrcatW(out, L"\\dmcr.exe");
}

/* the game has the language: English, or <its folder>\lang\<code> */
static BOOL game_has_lang(int game, int lang)
{
    wchar_t path[MAX_PATH];
    game_dir(game, path);
    wsprintfW(path + lstrlenW(path), L"\\lang\\%S", g_langs[lang].code);
    return lang == 0 || exists(path, TRUE);
}

static void find_choices(void)
{
    wchar_t path[MAX_PATH];
    for (int i = 0; i < ARRAYSIZE(g_games); i++) {
        game_exe(i, path);
        g_have_game[i] = i == 0 || exists(path, FALSE);
    }
    /* a language some game has: the patch alone brings Italian for the expansions only */
    for (int i = 0; i < ARRAYSIZE(g_langs); i++)
        for (int g = 0; g < ARRAYSIZE(g_games); g++)
            g_have_lang[i] |= g_have_game[g] && game_has_lang(g, i);
}

static void ini_get(const wchar_t *sec, const wchar_t *key, const wchar_t *def, char *out, int size)
{
    wchar_t w[32];
    GetPrivateProfileStringW(sec, key, def, w, ARRAYSIZE(w), g_ini);
    WideCharToMultiByte(CP_ACP, 0, w, -1, out, size, NULL, NULL);
    char *c = strchr(out, ';');       /* a comment after the value */
    if (c) *c = 0;
    for (int i = lstrlenA(out) - 1; i >= 0 && (out[i] == ' ' || out[i] == '\t'); i--) out[i] = 0;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) >= ID_GAME && LOWORD(wp) < ID_GAME + ARRAYSIZE(g_games)) {
            g_choice = LOWORD(wp) - ID_GAME;
            for (int i = 0; i < ARRAYSIZE(g_langs); i++)
                if (IsDlgButtonChecked(hwnd, ID_LANG + i) == BST_CHECKED) g_lang = i;
            g_dont_ask = IsDlgButtonChecked(hwnd, ID_DONT_ASK) == BST_CHECKED;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CTLCOLORSTATIC:           /* labels, radio buttons and the check box on the window's colour */
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND child(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id,
                  HFONT font, UINT dpi)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96),
                             MulDiv(w, dpi, 96), MulDiv(h, dpi, 96), parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

/* The window: a button for each game (it starts it), the language of European Wars, "don't ask again".
   Returns the game's index, -1 if closed; g_lang gets the language. */
static int ask(HINSTANCE inst, int last_game, int last_lang)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    UINT dpi = GetDpiForSystem();
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(10, dpi, 72);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    ncm.lfMessageFont.lfWeight = FW_SEMIBOLD;
    ncm.lfMessageFont.lfHeight = -MulDiv(11, dpi, 72);
    g_title = CreateFontIndirectW(&ncm.lfMessageFont);
    ncm.lfMessageFont.lfHeight = -MulDiv(12, dpi, 72);
    g_big = CreateFontIndirectW(&ncm.lfMessageFont);

    wchar_t exe[MAX_PATH];
    game_exe(0, exe);
    HICON icon = ExtractIconW(inst, exe, 0);
    WNDCLASSEXW wc = { sizeof wc, 0, wnd_proc, 0, 0, inst, icon, LoadCursor(NULL, IDC_ARROW),
                       GetSysColorBrush(COLOR_WINDOW), NULL, L"CossacksLauncher", icon };
    RegisterClassExW(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, MulDiv(530, dpi, 96), MulDiv(236, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Cossacks", style,
                                (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h,
                                NULL, NULL, inst, NULL);

    child(hwnd, L"STATIC", L"Game · Gioco", SS_CENTER, 10, 14, 510, 24, 0, g_title, dpi);
    int n = 0, shown[ARRAYSIZE(g_games) > ARRAYSIZE(g_langs) ? ARRAYSIZE(g_games) : ARRAYSIZE(g_langs)];
    for (int i = 0; i < ARRAYSIZE(g_games); i++)
        if (g_have_game[i]) shown[n++] = i;
    for (int k = 0; k < n; k++)
        child(hwnd, L"BUTTON", g_games[shown[k]].name,
              (shown[k] == last_game ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON) | WS_TABSTOP,
              (530 - (n * 166 - 10)) / 2 + k * 166, 44, 156, 46, ID_GAME + shown[k], g_big, dpi);

    child(hwnd, L"STATIC", L"Language · Lingua  (The Art of War, Back to War: English, Italiano)", SS_CENTER, 10, 110,
          510, 22, 0, g_font, dpi);
    n = 0;
    for (int i = 0; i < ARRAYSIZE(g_langs); i++)
        if (g_have_lang[i]) shown[n++] = i;
    for (int k = 0; k < n; k++)
        child(hwnd, L"BUTTON", g_langs[shown[k]].name, BS_AUTORADIOBUTTON | (k == 0 ? WS_GROUP | WS_TABSTOP : 0),
              (530 - n * 100) / 2 + k * 100, 136, 98, 24, ID_LANG + shown[k], g_font, dpi);
    CheckDlgButton(hwnd, ID_LANG + (last_lang >= 0 ? last_lang : 0), BST_CHECKED);

    child(hwnd, L"BUTTON", L"Don't ask again · Non chiedere più", BS_AUTOCHECKBOX | WS_GROUP | WS_TABSTOP,
          45, 190, 440, 24, ID_DONT_ASK, g_font, dpi);
    SetFocus(GetDlgItem(hwnd, ID_GAME + (last_game >= 0 ? last_game : 0)));
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return g_choice;
}

static void ini_put(const wchar_t *sec, const wchar_t *key, const char *value)
{
    wchar_t w[16];
    MultiByteToWideChar(CP_ACP, 0, value, -1, w, ARRAYSIZE(w));
    WritePrivateProfileStringW(sec, key, w, g_ini);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    wchar_t *slash = wcsrchr(g_dir, L'\\');
    if (slash) *slash = 0;
    wsprintfW(g_ini, L"%s\\CossacksRevived.ini", g_dir);
    find_choices();

    /* our options; the rest goes to the game */
    int game = -1, lang = -1;
    BOOL force_ask = FALSE;
    wchar_t game_args[1024] = L"";
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        char a[16];
        if ((!lstrcmpiW(argv[i], L"--lang") || !lstrcmpiW(argv[i], L"--game")) && i + 1 < argc) {
            BOOL is_lang = !lstrcmpiW(argv[i], L"--lang");
            WideCharToMultiByte(CP_ACP, 0, argv[++i], -1, a, sizeof a, NULL, NULL);
            if (is_lang) lang = lang_index(a);
            else game = game_index(a);
        } else if (!lstrcmpiW(argv[i], L"--ask")) {
            force_ask = TRUE;
        } else if (lstrlenW(game_args) + lstrlenW(argv[i]) + 4 < ARRAYSIZE(game_args)) {
            lstrcatW(game_args, L" \"");
            lstrcatW(game_args, argv[i]);
            lstrcatW(game_args, L"\"");
        }
    }
    LocalFree(argv);

    char saved_game[16], saved_lang[16], asking[8];
    ini_get(L"launcher", L"game", L"ew", saved_game, sizeof saved_game);
    ini_get(L"game", L"language", L"en", saved_lang, sizeof saved_lang);
    ini_get(L"launcher", L"ask", L"1", asking, sizeof asking);
    if (lang < 0) lang = max(0, lang_index(saved_lang));
    if (game < 0 && (force_ask || lstrcmpA(asking, "0"))) {
        game = ask(inst, game_index(saved_game), lang);
        if (game < 0) return 0;
        lang = g_lang;
        if (g_dont_ask) WritePrivateProfileStringW(L"launcher", L"ask", L"0", g_ini);
    }
    if (game < 0) game = max(0, game_index(saved_game));
    ini_put(L"launcher", L"game", g_games[game].code);
    ini_put(L"game", L"language", g_langs[lang].code);

    wchar_t exe[MAX_PATH], dir[MAX_PATH], line[MAX_PATH + 1100], ini[MAX_PATH];
    game_exe(game, exe);
    game_dir(game, dir);
    if (game != 0) {                          /* the expansion's own ini: its ddraw.dll reads that one */
        wsprintfW(ini, L"%s\\CossacksRevived.ini", dir);
        wchar_t code[8];
        MultiByteToWideChar(CP_ACP, 0, g_langs[game_has_lang(game, lang) ? lang : 0].code, -1, code, ARRAYSIZE(code));
        WritePrivateProfileStringW(L"game", L"language", code, ini);
    }
    wsprintfW(line, L"\"%s\"%s", exe, game_args);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    AllowSetForegroundWindow(ASFW_ANY);       /* the game window may take the front */
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        wchar_t msg[MAX_PATH + 128];
        wsprintfW(msg, L"Cannot start %s (error %lu).", exe, GetLastError());
        MessageBoxW(NULL, msg, L"Cossacks", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
