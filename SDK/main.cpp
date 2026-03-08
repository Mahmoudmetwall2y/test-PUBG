#include <Windows.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl2.h"
#include "includes.h"
#include "Esp/Position.h"
#include "Esp/Radius.h"
#include "Esp/Color.h"
#include "GlDraw/glDraw.h"
#include <string>
#include <vector>
#include <cmath>
#include <cfloat>

// Basic vector structures
struct Vector2D {
    float x, y;
    Vector2D(float x = 0, float y = 0) : x(x), y(y) {}
};

struct Vector3D {
    float x, y, z;
    Vector3D(float x = 0, float y = 0, float z = 0) : x(x), y(y), z(z) {}
};

// Color constants
const unsigned char COLOR_WHITE[3] = { 255, 255, 255 };
const unsigned char COLOR_GRAY[3] = { 128, 128, 128 };
const unsigned char COLOR_GREEN[3] = { 0, 255, 0 };
const unsigned char COLOR_RED[3] = { 255, 0, 0 };
const unsigned char COLOR_YELLOW[3] = { 255, 255, 0 };
const unsigned char COLOR_MERO[3] = { 138, 43, 226 };

// ImGui menu colors
ImVec4 espOutlineColor = ImVec4(1.0f, 0.2f, 0.2f, 1.0f);
ImVec4 espFillColor = ImVec4(1.0f, 0.2f, 0.2f, 0.20f);
ImVec4 chestOutlineColor = ImVec4(1.0f, 0.7f, 0.2f, 1.0f);
ImVec4 chestFillColor = ImVec4(1.0f, 0.7f, 0.2f, 0.20f);
ImVec4 tracerColor = ImVec4(1.0f, 1.0f, 1.0f, 0.30f);

// Current rendering colors
static ImVec4 g_currentOutlineColor = espOutlineColor;
static ImVec4 g_currentFillColor = espFillColor;

// Feature toggles
bool showMenu = true;
bool espEnabled = true;
bool xrayEnabled = false;
bool chestEspEnabled = false;
bool tracerEnabled = false;
bool aimTestEnabled = false;
bool aimbotEnabled = false;
bool aimbotKeyMode = false;
bool aimbotKeyPressed = false;
int aimbotKey = VK_LBUTTON;
bool aimNearest = true;
float aimRadiusWorld = 3.0f;
float aimSpeed = 0.6f;
float aimHeightFactor = 0.5f;
float aimFovPx = 300.0f;

// Unload management
static bool g_unloadRequested = false;
static bool g_isUnloading = false;
static HMODULE g_hModule = nullptr;
static HANDLE g_keyDispatcherThread = nullptr;
static DWORD g_keyDispatcherThreadId = 0;

// ImGui state
static bool g_imguiInitialized = false;
static bool g_wndProcHooked = false;
static WNDPROC g_originalWndProc = nullptr;
static HWND g_targetWindow = nullptr;
static bool g_fullscreenDetected = false;
static RECT g_lastWindowRect = { 0 };
static bool g_wasFullscreen = false;
static bool g_cursorCaptured = false;
static POINT g_lastCursorPos = { 0 };
static bool g_blockMouseMovement = false;
static bool g_cursorVisible = false;

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Detection flags
bool wallhacks = false;
bool sInventory = false;
bool sChest = false;
bool sPlayer = false;
bool sNickname = false;

// Position objects for different entity types
Position entity;
Position players;
Position chest;
Position largeChest;

// OpenGL function pointers
typedef void(__stdcall* T_glEnable)(GLenum);
typedef void(__stdcall* T_glDisable)(GLenum);
typedef void(__stdcall* T_glOrtho)(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);
typedef void(__stdcall* T_glScalef)(GLfloat, GLfloat, GLfloat);
typedef void(__stdcall* T_glTranslatef)(GLfloat, GLfloat, GLfloat);
typedef BOOL(__stdcall* T_SwapBuffers)(HDC);

T_glEnable pglEnable = nullptr;
T_glDisable pglDisable = nullptr;
T_glOrtho pglOrtho = nullptr;
T_glScalef pglScalef = nullptr;
T_glTranslatef pglTranslatef = nullptr;
T_SwapBuffers pSwapBuffers = nullptr;

Vector2D screenCenter;
std::vector<Vector2D> entityScreenPositions;

const int FONT_HEIGHT = 14;

// Forward declarations
LRESULT __stdcall keyHandler(int nCode, WPARAM wParam, LPARAM lParam);
BOOL __stdcall mySwapBuffers(HDC hDC);
void __stdcall myglOrtho(double left, double right, double bottom, double top, double zNear, double zFar);
void __stdcall myglTranslatef(float x, float y, float z);
void __stdcall myglScalef(float x, float y, float z);
void __stdcall myglEnable(unsigned int cap);
void __stdcall myglDisable(unsigned int cap);

void CleanupImGui() {
    if (g_imguiInitialized) {
        ImGui_ImplOpenGL2_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imguiInitialized = false;
    }
}

void RenderBlur(HWND hwnd) {
    struct ACCENTPOLICY {
        int na;
        int nf;
        int nc;
        int nA;
    };
    struct WINCOMPATTRDATA {
        int na;
        PVOID pd;
        ULONG ul;
    };

    const HINSTANCE hm = LoadLibrary(L"user32.dll");
    if (hm) {
        typedef BOOL(WINAPI* pSetWindowCompositionAttribute)(HWND, WINCOMPATTRDATA*);
        const pSetWindowCompositionAttribute SetWindowCompositionAttribute =
            (pSetWindowCompositionAttribute)GetProcAddress(hm, "SetWindowCompositionAttribute");
        if (SetWindowCompositionAttribute) {
            ACCENTPOLICY policy = { 3, 0, 0, 0 };
            WINCOMPATTRDATA data = { 19, &policy, sizeof(ACCENTPOLICY) };
            SetWindowCompositionAttribute(hwnd, &data);
        }
        FreeLibrary(hm);
    }
}

bool IsWindowFullscreen(HWND hWnd) {
    if (!hWnd) return false;

    RECT windowRect;
    GetWindowRect(hWnd, &windowRect);

    HMONITOR monitor = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfo(monitor, &mi);

    return (windowRect.left == mi.rcMonitor.left &&
        windowRect.top == mi.rcMonitor.top &&
        windowRect.right == mi.rcMonitor.right &&
        windowRect.bottom == mi.rcMonitor.bottom);
}

void RestoreWndProc() {
    if (g_wndProcHooked && g_originalWndProc && g_targetWindow) {
        SetWindowLongPtr(g_targetWindow, GWLP_WNDPROC, (LONG_PTR)g_originalWndProc);
        g_wndProcHooked = false;
        g_originalWndProc = nullptr;
        g_targetWindow = nullptr;
    }
}

void StopKeyboardThread() {
    if (g_keyDispatcherThread && g_keyDispatcherThreadId) {
        PostThreadMessage(g_keyDispatcherThreadId, WM_QUIT, 0, 0);
        DWORD waitResult = WaitForSingleObject(g_keyDispatcherThread, 2000);
        if (waitResult == WAIT_TIMEOUT) {
            TerminateThread(g_keyDispatcherThread, 0);
        }
        CloseHandle(g_keyDispatcherThread);
        g_keyDispatcherThread = nullptr;
        g_keyDispatcherThreadId = 0;
    }
}

void DetachAllHooks() {
    if (!pglScalef || !pglTranslatef || !pSwapBuffers || !pglOrtho || !pglDisable || !pglEnable) {
        return;
    }

    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());

    if (pglScalef) DetourDetach(reinterpret_cast<void**>(&pglScalef), myglScalef);
    if (pglTranslatef) DetourDetach(reinterpret_cast<void**>(&pglTranslatef), myglTranslatef);
    if (pSwapBuffers) DetourDetach(reinterpret_cast<void**>(&pSwapBuffers), mySwapBuffers);
    if (pglOrtho) DetourDetach(reinterpret_cast<void**>(&pglOrtho), myglOrtho);
    if (pglDisable) DetourDetach(reinterpret_cast<void**>(&pglDisable), myglDisable);
    if (pglEnable) DetourDetach(reinterpret_cast<void**>(&pglEnable), myglEnable);

    DetourTransactionCommit();
}

void UnloadDLL() {
    if (g_isUnloading) return;
    g_isUnloading = true;

    StopKeyboardThread();
    RestoreWndProc();
    CleanupImGui();
    DetachAllHooks();

    if (g_hModule) {
        HANDLE unloadThread = CreateThread(nullptr, 0, [](LPVOID param) -> DWORD {
            HMODULE hModule = (HMODULE)param;
            Sleep(100);
            FreeLibraryAndExitThread(hModule, 0);
            return 0;
            }, g_hModule, 0, nullptr);

        if (unloadThread) {
            CloseHandle(unloadThread);
        }
    }
}

DWORD __stdcall keyDispatcher(LPVOID thread) {
    keyHookHandle = SetWindowsHookEx(WH_KEYBOARD, keyHandler, GetModuleHandle(nullptr),
        *reinterpret_cast<DWORD*>(thread));

    if (!keyHookHandle) {
        return GetLastError();
    }

    MSG message{};
    while (!g_isUnloading && GetMessage(&message, 0, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    if (keyHookHandle) {
        UnhookWindowsHookEx(keyHookHandle);
        keyHookHandle = nullptr;
    }

    return 0;
}

bool IsCursorVisible() {
    CURSORINFO ci{ sizeof(CURSORINFO) };
    if (!GetCursorInfo(&ci))
        return false;

    const auto handle = ci.hCursor;
    if ((handle > (HCURSOR)50000) && (handle < (HCURSOR)100000))
        return true;

    return false;
}

void UpdateCursorState() {
    static bool lastState = false;
    bool currentState = IsCursorVisible();

    if (currentState != lastState) {
        g_cursorVisible = currentState;
        lastState = currentState;
    }
}

void UpdateAimbotKeyState() {
    if (aimbotKeyMode) {
        aimbotKeyPressed = (GetAsyncKeyState(aimbotKey) & 0x8000) != 0;
    }
}

void draw(Position& position, Radius radius, Color boxColor, bool drawESP, bool drawTracer) {
    if (position.modelview.empty() || position.projection.empty()) {
        return;
    }

    for (int i = 0; i < position.modelview.size(); i += 16) {
        if (i + 15 >= position.modelview.size() || i + 15 >= position.projection.size()) {
            break;
        }

        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(position.projection.data() + i);

        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(position.modelview.data() + i);

        if (drawESP) {
            glLineWidth(2.0F);
            glColor4f(g_currentOutlineColor.x, g_currentOutlineColor.y,
                g_currentOutlineColor.z, g_currentOutlineColor.w);

            // Draw box outline
            glBegin(GL_LINES);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glEnd();

            glColor4f(g_currentFillColor.x, g_currentFillColor.y,
                g_currentFillColor.z, g_currentFillColor.w);

            // Draw filled faces
            glBegin(GL_POLYGON);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glEnd();

            glBegin(GL_POLYGON);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glEnd();

            glBegin(GL_POLYGON);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glEnd();

            glBegin(GL_POLYGON);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glEnd();

            glBegin(GL_POLYGON);
            glVertex3f(radius.x / 2, -radius.y / 2, radius.z / 2);
            glVertex3f(radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, -radius.z / 2);
            glVertex3f(-radius.x / 2, -radius.y / 2, radius.z / 2);
            glEnd();

            glBegin(GL_POLYGON);
            glVertex3f(radius.x / 2, radius.y / 2, -radius.z / 2);
            glVertex3f(radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, radius.z / 2);
            glVertex3f(-radius.x / 2, radius.y / 2, -radius.z / 2);
            glEnd();
        }

        if (drawTracer) {
            glLoadIdentity();
            glColor4f(tracerColor.x, tracerColor.y, tracerColor.z, tracerColor.w);
            glBegin(GL_LINES);
            glVertex3f(0, 0, -0.1F);
            if (i + 14 < position.modelview.size()) {
                glVertex3f((position.modelview.data() + i)[12],
                    (position.modelview.data() + i)[13],
                    (position.modelview.data() + i)[14]);
            }
            glEnd();
        }
    }
}

void savePosition(Position& position, float offsetX, float offsetY, float offsetZ) {
    float projection[16]{};
    glGetFloatv(GL_PROJECTION_MATRIX, projection);

    float modelview[16]{};
    glGetFloatv(GL_MODELVIEW_MATRIX, modelview);

    float m3[4]{};
    for (int i = 0; i < 4; ++i) {
        m3[i] = modelview[i] * offsetX + modelview[i + 4] * offsetY +
            modelview[i + 8] * offsetZ + modelview[i + 12];
    }

    memcpy(modelview + 12, m3, sizeof(m3));

    position.projection.insert(position.projection.end(), begin(projection), end(projection));
    position.modelview.insert(position.modelview.end(), begin(modelview), end(modelview));
}

LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_isUnloading || !g_originalWndProc) {
        return DefWindowProc(hWnd, msg, wParam, lParam);
    }

    switch (msg) {
    case WM_SIZE:
    case WM_DISPLAYCHANGE:
    case WM_WINDOWPOSCHANGED:
        g_fullscreenDetected = true;
        break;

    case WM_SETCURSOR:
        if (showMenu && g_imguiInitialized) {
            SetCursor(LoadCursor(NULL, IDC_ARROW));
            return TRUE;
        }
        break;
    }

    if (g_imguiInitialized && showMenu) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);

        switch (msg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            return 0;

        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_CHAR:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (wParam != VK_INSERT) {
                return 0;
            }
            break;
        }
    }

    return CallWindowProc(g_originalWndProc, hWnd, msg, wParam, lParam);
}

void ReinitializeImGuiIfNeeded(HWND window) {
    if (g_isUnloading) return;

    bool isFullscreen = IsWindowFullscreen(window);

    if (isFullscreen != g_wasFullscreen) {
        g_wasFullscreen = isFullscreen;

        if (g_imguiInitialized) {
            ImGui_ImplOpenGL2_Shutdown();
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();

            if (g_wndProcHooked && g_originalWndProc) {
                SetWindowLongPtr(window, GWLP_WNDPROC, (LONG_PTR)g_originalWndProc);
                g_wndProcHooked = false;
            }

            ImGui::CreateContext();
            ImGui_ImplWin32_Init(window);
            ImGui_ImplOpenGL2_Init();

            if (!g_wndProcHooked) {
                g_originalWndProc = (WNDPROC)SetWindowLongPtr(window, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
                g_wndProcHooked = true;
            }
        }
    }
}

// Keybind system
struct KeyBind {
    int virtualKey;
    const char* name;
    bool* targetVariable;
    bool isWaitingForKey;
    std::string displayName;
};

std::vector<KeyBind> g_keybinds;
bool g_isCapturingKey = false;
int g_capturingIndex = -1;

void InitializeKeyBinds() {
    g_keybinds.clear();
    g_keybinds.push_back({ 0, "ESP", &espEnabled, false, "ESP Toggle" });
    g_keybinds.push_back({ 0, "XRay", &xrayEnabled, false, "XRay Toggle" });
    g_keybinds.push_back({ 0, "Chest ESP", &chestEspEnabled, false, "Chest ESP Toggle" });
    g_keybinds.push_back({ 0, "Tracer", &tracerEnabled, false, "Tracer Toggle" });
    g_keybinds.push_back({ 0, "Aim Test", &aimTestEnabled, false, "Aim Test Toggle" });
    g_keybinds.push_back({ 0, "Aimbot", &aimbotEnabled, false, "Aimbot Toggle" });
}

std::string VirtualKeyToString(int vk) {
    if (vk == 0) return "Not Set";

    switch (vk) {
    case VK_NUMPAD0: return "Numpad 0";
    case VK_NUMPAD1: return "Numpad 1";
    case VK_NUMPAD2: return "Numpad 2";
    case VK_NUMPAD3: return "Numpad 3";
    case VK_NUMPAD4: return "Numpad 4";
    case VK_NUMPAD5: return "Numpad 5";
    case VK_NUMPAD6: return "Numpad 6";
    case VK_NUMPAD7: return "Numpad 7";
    case VK_NUMPAD8: return "Numpad 8";
    case VK_NUMPAD9: return "Numpad 9";
    case VK_F1: return "F1";
    case VK_F2: return "F2";
    case VK_F3: return "F3";
    case VK_F4: return "F4";
    case VK_F5: return "F5";
    case VK_F6: return "F6";
    case VK_F7: return "F7";
    case VK_F8: return "F8";
    case VK_F9: return "F9";
    case VK_F10: return "F10";
    case VK_F11: return "F11";
    case VK_F12: return "F12";
    case VK_SPACE: return "Space";
    case VK_RETURN: return "Enter";
    case VK_ESCAPE: return "Escape";
    case VK_TAB: return "Tab";
    case VK_LSHIFT: return "Left Shift";
    case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl";
    case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt";
    case VK_RMENU: return "Right Alt";
    default:
        if (vk >= 0x41 && vk <= 0x5A) {
            return std::string(1, (char)vk);
        }
        return "Key " + std::to_string(vk);
    }
}

void DrawHud() {
    if (g_isUnloading) return;

    HDC currentHDC = wglGetCurrentDC();
    if (!currentHDC) return;

    if (!glFont.bBuilt || currentHDC != glFont.hdc) {
        glFont.Build(FONT_HEIGHT);
    }

    int viewport[4]{};
    glGetIntegerv(GL_VIEWPORT, viewport);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(viewport[0], viewport[2], viewport[3], viewport[1], -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    GL::SetupOrtho();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    int yPos = 35;
    yPos += 5;
    glFont.Print(5, yPos, rgb::yellow, "Press INSERT to toggle menu");
    yPos += 18;

    auto keySuffixFor = [&](const char* moduleName) -> std::string {
        for (const auto& kb : g_keybinds) {
            if (strcmp(kb.name, moduleName) == 0) {
                if (kb.virtualKey != 0) {
                    return std::string(" [") + VirtualKeyToString(kb.virtualKey) + "]";
                }
                break;
            }
        }
        return std::string(" [None]");
        };

    std::string line;
    line = std::string("ESP") + keySuffixFor("ESP");
    glFont.Print(5, yPos, espEnabled ? COLOR_GREEN : COLOR_GRAY, line.c_str()); yPos += 18;
    line = std::string("Tracer") + keySuffixFor("Tracer");
    glFont.Print(5, yPos, tracerEnabled ? COLOR_GREEN : COLOR_GRAY, line.c_str()); yPos += 18;
    line = std::string("XRay") + keySuffixFor("XRay");
    glFont.Print(5, yPos, xrayEnabled ? COLOR_GREEN : COLOR_GRAY, line.c_str()); yPos += 18;
    line = std::string("Chest ESP") + keySuffixFor("Chest ESP");
    glFont.Print(5, yPos, chestEspEnabled ? COLOR_GREEN : COLOR_GRAY, line.c_str()); yPos += 18;
    line = std::string("Aimbot") + keySuffixFor("Aimbot");
    glFont.Print(5, yPos, aimbotEnabled ? COLOR_GREEN : COLOR_GRAY, line.c_str()); yPos += 18;

    GL::RestoreGL();
}
LRESULT __stdcall keyHandler(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0 || g_isUnloading) {
        return CallNextHookEx(keyHookHandle, nCode, wParam, lParam);
    }

    if (g_isCapturingKey && g_capturingIndex >= 0 && g_capturingIndex < g_keybinds.size()) {
        if (!(lParam & 0x80000000)) {
            if (wParam != VK_ESCAPE && wParam != VK_RETURN && wParam != VK_INSERT) {
                g_keybinds[g_capturingIndex].virtualKey = (int)wParam;
                g_keybinds[g_capturingIndex].isWaitingForKey = false;
                g_isCapturingKey = false;
                g_capturingIndex = -1;
                return CallNextHookEx(keyHookHandle, nCode, wParam, lParam);
            }
            else if (wParam == VK_ESCAPE) {
                g_keybinds[g_capturingIndex].isWaitingForKey = false;
                g_isCapturingKey = false;
                g_capturingIndex = -1;
                return CallNextHookEx(keyHookHandle, nCode, wParam, lParam);
            }
        }
    }

    if (lParam & 0x80000000) {
        for (auto& keybind : g_keybinds) {
            if (keybind.virtualKey != 0 && keybind.virtualKey == (int)wParam && keybind.targetVariable) {
                *(keybind.targetVariable) = !*(keybind.targetVariable);
                break;
            }
        }
    }

    // Aimbot key detection
    if (aimbotKeyMode && wParam == aimbotKey) {
        aimbotKeyPressed = !(lParam & 0x80000000);
    }

    return CallNextHookEx(keyHookHandle, nCode, wParam, lParam);
}

void RenderKeybindMenu() {
    if (ImGui::CollapsingHeader("Keybinds")) {
        ImGui::Text("Click 'Set' to change a key");
        ImGui::Separator();

        for (size_t i = 0; i < g_keybinds.size(); i++) {
            KeyBind& keybind = g_keybinds[i];

            ImGui::Text("%s:", keybind.displayName.c_str());
            ImGui::SameLine();

            if (keybind.isWaitingForKey) {
                ImGui::Text("Press any key... (ESC to cancel)");
            }
            else {
                std::string keyText = VirtualKeyToString(keybind.virtualKey);
                if (keybind.virtualKey == 0) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                    ImGui::Text("[%s]", keyText.c_str());
                    ImGui::PopStyleColor();
                }
                else {
                    ImGui::Text("[%s]", keyText.c_str());
                }
            }

            ImGui::SameLine();

            std::string buttonId = "Set##" + std::to_string(i);
            if (ImGui::Button(buttonId.c_str())) {
                for (auto& kb : g_keybinds) {
                    kb.isWaitingForKey = false;
                }
                g_isCapturingKey = false;

                keybind.isWaitingForKey = true;
                g_isCapturingKey = true;
                g_capturingIndex = i;
            }

            if (keybind.virtualKey != 0) {
                ImGui::SameLine();
                std::string clearId = "Clear##" + std::to_string(i);
                if (ImGui::Button(clearId.c_str())) {
                    keybind.virtualKey = 0;
                }
            }

            if (keybind.targetVariable) {
                ImGui::SameLine();
                ImGui::Text("(%s)", *(keybind.targetVariable) ? "ON" : "OFF");
            }
        }

        ImGui::Separator();

        if (ImGui::Button("Reset All Keybinds")) {
            for (auto& keybind : g_keybinds) {
                keybind.virtualKey = 0;
                keybind.isWaitingForKey = false;
            }
            g_isCapturingKey = false;
            g_capturingIndex = -1;
        }

        ImGui::SameLine();

        if (ImGui::Button("Clear All")) {
            InitializeKeyBinds();
            g_isCapturingKey = false;
            g_capturingIndex = -1;
        }
    }
}

BOOL __stdcall mySwapBuffers(HDC hDC) {
    if (g_isUnloading) {
        return pSwapBuffers(hDC);
    }

    if (!hDC) {
        return FALSE;
    }

    static bool initialized = false;
    if (!initialized) {
        InitializeKeyBinds();
        initialized = true;
    }

    HWND window = WindowFromDC(hDC);

    if (!window || !IsWindow(window)) {
        return pSwapBuffers(hDC);
    }

    g_targetWindow = window;

    if (g_fullscreenDetected || window != g_targetWindow) {
        ReinitializeImGuiIfNeeded(window);
        g_fullscreenDetected = false;
    }

    static bool insertPressed = false;
    if (GetAsyncKeyState(VK_INSERT) & 0x8000) {
        if (!insertPressed) {
            showMenu = !showMenu;
            insertPressed = true;
        }
    }
    else {
        insertPressed = false;
    }

    DrawHud();

    UpdateCursorState();
    UpdateAimbotKeyState();

    if (!showMenu && g_imguiInitialized) {
        RestoreWndProc();
        CleanupImGui();
    }

    if (showMenu && !g_imguiInitialized) {
        ImGui::CreateContext();

        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        io.ConfigWindowsMoveFromTitleBarOnly = false;
        io.IniFilename = nullptr;

        ImGui_ImplWin32_Init(window);
        ImGui_ImplOpenGL2_Init();
        g_imguiInitialized = true;

        if (!g_wndProcHooked) {
            g_originalWndProc = (WNDPROC)SetWindowLongPtr(window, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
            g_wndProcHooked = true;
        }
    }

    if (showMenu && g_imguiInitialized) {
        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImVec2 displaySize = ImGui::GetIO().DisplaySize;

        // Dim background overlay
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(displaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0.30f));
        ImGui::Begin("##dim", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);

        ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        ImGui::Begin("Minecraft Internal Menu", &showMenu, ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::Text("Mode: %s", IsWindowFullscreen(window) ? "Fullscreen" : "Windowed");
        ImGui::Text("Drag this window to move it");
        ImGui::Separator();

        if (ImGui::BeginTabBar("##main", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
            if (ImGui::BeginTabItem("ESP")) {
                ImGui::Checkbox("Enabled", &espEnabled);
                if (ImGui::ColorEdit4("Outline", (float*)&espOutlineColor)) {
                    g_currentOutlineColor = espOutlineColor;
                }
                if (ImGui::ColorEdit4("Fill", (float*)&espFillColor)) {
                    g_currentFillColor = espFillColor;
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Tracer")) {
                ImGui::Checkbox("Enabled", &tracerEnabled);
                ImGui::ColorEdit4("Color", (float*)&tracerColor);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("XRay")) {
                ImGui::Checkbox("Enabled", &xrayEnabled);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Chest ESP")) {
                ImGui::Checkbox("Enabled", &chestEspEnabled);
                ImGui::ColorEdit4("Outline", (float*)&chestOutlineColor);
                ImGui::ColorEdit4("Fill", (float*)&chestFillColor);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Aimbot")) {
                ImGui::Checkbox("Enabled", &aimbotEnabled);
                ImGui::Separator();
                ImGui::Checkbox("Key Mode (hold key to aim)", &aimbotKeyMode);
                if (aimbotKeyMode) {
                    ImGui::Text("Aimbot Key: %s", VirtualKeyToString(aimbotKey).c_str());
                    if (ImGui::Button("Change Key")) {
                        // TODO: Implement key change
                    }
                }
                ImGui::Separator();
                ImGui::Checkbox("Aim nearest (world)", &aimNearest);
                ImGui::SliderFloat("Aim radius (world)", &aimRadiusWorld, 1.0f, 200.0f, "%.1f");
                ImGui::SliderFloat("Aim speed", &aimSpeed, 0.1f, 2.0f, "%.2f");
                ImGui::SliderFloat("Aim height", &aimHeightFactor, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Aim FOV (px)", &aimFovPx, 50.0f, 800.0f, "%.0f");
                ImGui::Checkbox("Aim Test (debug)", &aimTestEnabled);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("Keybinds")) {
                RenderKeybindMenu();
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("About")) {
                ImGui::Text("Minecraft Internal - OpenGL Overlay");
                ImGui::Text("Press INSERT to toggle menu");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.6f, 0.1f, 0.1f, 1.0f));

        if (ImGui::Button("Unload DLL", ImVec2(120, 30))) {
            g_unloadRequested = true;
        }

        ImGui::PopStyleColor(3);

        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Completely removes the DLL from memory");
        }

        ImGui::End();

        ImGui::Render();
        ImDrawData* draw_data = ImGui::GetDrawData();
        if (draw_data) {
            ImGui_ImplOpenGL2_RenderDrawData(draw_data);
        }
    }

    if (g_unloadRequested) {
        UnloadDLL();
        return pSwapBuffers(hDC);
    }

    static DWORD windowThread = 0;
    if (!windowThread && !g_isUnloading) {
        windowThread = GetWindowThreadProcessId(window, nullptr);
        if (windowThread) {
            g_keyDispatcherThread = CreateThread(nullptr, 0, keyDispatcher,
                reinterpret_cast<LPVOID>(&windowThread), 0, &g_keyDispatcherThreadId);
        }
    }

    if (wallhacks) {
        glDepthFunc(GL_ALWAYS);
    }
    sInventory = false;

    glDepthFunc(GL_LEQUAL);
    if (xrayEnabled) {
        glDepthFunc(GL_ALWAYS);
    }

    return pSwapBuffers(hDC);
}

void __stdcall myglOrtho(double left, double right, double bottom, double top, double zNear, double zFar) {
    if (g_isUnloading) {
        if (pglOrtho) pglOrtho(left, right, bottom, top, zNear, zFar);
        return;
    }

    if (zNear == 1000 && zFar == 3000) {
        sInventory = true;

        GLint currentMatrixMode;
        glGetIntegerv(GL_MATRIX_MODE, &currentMatrixMode);

        glPushAttrib(GL_ALL_ATTRIB_BITS);

        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();

        glDisable(GL_TEXTURE_2D);
        glDisable(GL_CULL_FACE);
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_LINE_SMOOTH);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        if (espEnabled || tracerEnabled) {
            g_currentOutlineColor = espOutlineColor;
            g_currentFillColor = espFillColor;
            draw(players, Radius(0.8F, 2.0F, 0.8F), Color(0, 0, 0), espEnabled, tracerEnabled);
        }
        if (chestEspEnabled) {
            g_currentOutlineColor = chestOutlineColor;
            g_currentFillColor = chestFillColor;
            draw(chest, Radius(1.0F, 1.0F, 1.0F), Color(0, 0, 0), true, false);
            draw(largeChest, Radius(2.0F, 1.0F, 1.0F), Color(0, 0, 0), true, false);
        }

        UpdateCursorState();

        // Aimbot logic with cursor and key checks
        bool shouldAim = aimbotEnabled &&
            !entity.modelview.empty() &&
            !entity.projection.empty() &&
            !g_cursorVisible &&
            !g_isUnloading &&
            g_targetWindow &&
            IsWindow(g_targetWindow) &&
            GetForegroundWindow() == g_targetWindow &&
            (!aimbotKeyMode || aimbotKeyPressed);

        if (shouldAim) {
            auto projectToScreen = [](const float* modelview, const float* projection, const int viewport[4], float objx, float objy, float objz, float& outX, float& outY) -> bool {
                float vx = modelview[0] * objx + modelview[4] * objy + modelview[8] * objz + modelview[12];
                float vy = modelview[1] * objx + modelview[5] * objy + modelview[9] * objz + modelview[13];
                float vz = modelview[2] * objx + modelview[6] * objy + modelview[10] * objz + modelview[14];
                float vw = modelview[3] * objx + modelview[7] * objy + modelview[11] * objz + modelview[15];

                float cx = projection[0] * vx + projection[4] * vy + projection[8] * vz + projection[12] * vw;
                float cy = projection[1] * vx + projection[5] * vy + projection[9] * vz + projection[13] * vw;
                float cz = projection[2] * vx + projection[6] * vy + projection[10] * vz + projection[14] * vw;
                float cw = projection[3] * vx + projection[7] * vy + projection[11] * vz + projection[15] * vw;

                if (cw <= 0.00001f) return false;

                float ndcX = cx / cw;
                float ndcY = cy / cw;

                float winX = viewport[0] + (ndcX + 1.0f) * 0.5f * viewport[2];
                float winYBottom = viewport[1] + (ndcY + 1.0f) * 0.5f * viewport[3];
                float winYTop = viewport[1] + (float)viewport[3] - winYBottom;

                outX = winX;
                outY = winYTop;
                return true;
                };

            int viewport[4]{};
            glGetIntegerv(GL_VIEWPORT, viewport);

            float bestDistWorld2 = FLT_MAX;
            bool found = false;
            float targetX = -1.0f, targetY = -1.0f;
            float centerX = viewport[0] + viewport[2] * 0.5f;
            float centerY = viewport[1] + viewport[3] * 0.5f;

            // Target only players to avoid false positives
            const std::vector<float>* mvSource = &players.modelview;
            const std::vector<float>* prSource = &players.projection;

            if (!mvSource->empty() && !prSource->empty()) {
                for (size_t i = 0; i + 15 < mvSource->size() && i + 15 < prSource->size(); i += 16) {
                    const float* mv = mvSource->data() + i;
                    const float* pr = prSource->data() + i;

                    float ex = mv[12];
                    float ey = mv[13];
                    float ez = mv[14];
                    float worldDist2 = ex * ex + ey * ey + ez * ez;

                    float targetObjY = 1.0f - (aimHeightFactor * 2.0f);
                    float sx, sy;
                    if (projectToScreen(mv, pr, viewport, 0.0f, targetObjY, 0.0f, sx, sy)) {
                        float worldDist = sqrtf(worldDist2);
                        if (worldDist > aimRadiusWorld) {
                            continue;
                        }

                        // FOV check in pixels
                        float dx = sx - centerX;
                        float dy = sy - centerY;
                        float screenDist2 = dx * dx + dy * dy;
                        if (screenDist2 > (aimFovPx * aimFovPx)) {
                            continue;
                        }

                        if (aimNearest) {
                            if (worldDist2 < bestDistWorld2) {
                                bestDistWorld2 = worldDist2;
                                targetX = sx;
                                targetY = sy;
                                found = true;
                            }
                        }
                        else if (!found) {
                            targetX = sx;
                            targetY = sy;
                            found = true;
                        }
                    }
                }

                if (found && targetX >= 0.0f && targetY >= 0.0f) {
                    float deltaX = (targetX - centerX);
                    float deltaY = (targetY - centerY);

                    if (fabsf(deltaX) > 0.5f || fabsf(deltaY) > 0.5f) {
                        const float gain = aimSpeed;
                        int moveX = (int)lround(deltaX * gain);
                        int moveY = (int)lround(deltaY * gain);

                        const int maxStep = 50;
                        if (moveX > maxStep) moveX = maxStep;
                        else if (moveX < -maxStep) moveX = -maxStep;
                        if (moveY > maxStep) moveY = maxStep;
                        else if (moveY < -maxStep) moveY = -maxStep;

                        if (moveX == 0 && fabsf(deltaX) > 0.5f) moveX = (deltaX > 0.0f) ? 1 : -1;
                        if (moveY == 0 && fabsf(deltaY) > 0.5f) moveY = (deltaY > 0.0f) ? 1 : -1;

                        if (moveX != 0 || moveY != 0) {
                            mouse_event(MOUSEEVENTF_MOVE, moveX, moveY, 0, 0);
                        }
                    }
                }
            }
        }

        // Clear data after use
        entity.modelview.clear();
        entity.projection.clear();
        players.modelview.clear();
        players.projection.clear();
        chest.modelview.clear();
        chest.projection.clear();
        largeChest.modelview.clear();
        largeChest.projection.clear();

        glMatrixMode(GL_MODELVIEW);
        glPopMatrix();
        glMatrixMode(GL_PROJECTION);
        glPopMatrix();
        glPopAttrib();

        glMatrixMode(currentMatrixMode);
    }

    if (pglOrtho) pglOrtho(left, right, bottom, top, zNear, zFar);
}

void __stdcall myglTranslatef(float x, float y, float z) {
    if (pglTranslatef) pglTranslatef(x, y, z);

    if (sInventory || g_isUnloading) {
        return;
    }

    if (x == 0.5 && y == 0.4375 && z == 0.9375) {
        savePosition(chest, 0.0F, 0.0625F, -0.4375F);
    }

    if (x == 1 && y == 0.4375 && z == 0.9375) {
        savePosition(largeChest, 0.0F, 0.0625F, -0.4375F);
    }
}

void __stdcall myglScalef(float x, float y, float z) {
    if (pglScalef) pglScalef(x, y, z);

    if (sInventory || g_isUnloading) {
        return;
    }

    // Chest detection with tolerance
    if (fabsf(x - 1.0f) < 0.01f && fabsf(y - (-1.0f)) < 0.01f && fabsf(z - (-1.0f)) < 0.01f) {
        sChest = true;
    }

    // Player detection
    if (x == 0.9375 && y == 0.9375 && z == 0.9375) {
        sPlayer = true;
        savePosition(players, 0.0F, -1.0F, 0.0F);
        savePosition(entity, 0.0F, -1.0F, 0.0F);
    }
    // Save other entities for aimbot
    else if (x > 0.1f && y > 0.1f && z > 0.1f) {
        savePosition(entity, 0.0F, -1.0F, 0.0F);
    }
}

void __stdcall myglEnable(unsigned int cap) {
    if (g_isUnloading) {
        if (pglEnable) pglEnable(cap);
        return;
    }

    if (pglEnable) pglEnable(cap);

    if (cap == GL_LIGHTING && sNickname) {
        glDisable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1, 1100000);
        sNickname = false;
    }
}

void __stdcall myglDisable(unsigned int cap) {
    if (g_isUnloading) {
        if (pglDisable) pglDisable(cap);
        return;
    }

    if (pglDisable) pglDisable(cap);

    if (cap == 0x0000803A) {
        if (sChest || sPlayer) {
            if (sChest) {
                sChest = false;
            }
            if (sPlayer) {
                sPlayer = false;
            }
            glDisable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1, 1100000);
        }
    }
}

BOOL InitializeHooks() {
    // Wait for OpenGL to be fully loaded
    HMODULE openglHandle = nullptr;
    int attempts = 0;
    while (!openglHandle && attempts < 50) {
        openglHandle = GetModuleHandleW(L"opengl32.dll");
        if (!openglHandle) {
            Sleep(100);
            attempts++;
        }
    }

    if (!openglHandle) {
        return FALSE;
    }

    // Get function addresses
    pglEnable = reinterpret_cast<T_glEnable>(GetProcAddress(openglHandle, "glEnable"));
    pglDisable = reinterpret_cast<T_glDisable>(GetProcAddress(openglHandle, "glDisable"));
    pSwapBuffers = reinterpret_cast<T_SwapBuffers>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SwapBuffers"));
    pglOrtho = reinterpret_cast<T_glOrtho>(GetProcAddress(openglHandle, "glOrtho"));
    pglScalef = reinterpret_cast<T_glScalef>(GetProcAddress(openglHandle, "glScalef"));
    pglTranslatef = reinterpret_cast<T_glTranslatef>(GetProcAddress(openglHandle, "glTranslatef"));

    if (!pglEnable || !pglDisable || !pSwapBuffers || !pglOrtho || !pglScalef || !pglTranslatef) {
        return FALSE;
    }

    DetourRestoreAfterWith();

    if (DetourTransactionBegin() != NO_ERROR) {
        return FALSE;
    }

    if (DetourUpdateThread(GetCurrentThread()) != NO_ERROR) {
        DetourTransactionAbort();
        return FALSE;
    }

    LONG error = NO_ERROR;
    error |= DetourAttach(reinterpret_cast<void**>(&pglEnable), myglEnable);
    error |= DetourAttach(reinterpret_cast<void**>(&pglDisable), myglDisable);
    error |= DetourAttach(reinterpret_cast<void**>(&pglOrtho), myglOrtho);
    error |= DetourAttach(reinterpret_cast<void**>(&pSwapBuffers), mySwapBuffers);
    error |= DetourAttach(reinterpret_cast<void**>(&pglTranslatef), myglTranslatef);
    error |= DetourAttach(reinterpret_cast<void**>(&pglScalef), myglScalef);

    if (error != NO_ERROR) {
        DetourTransactionAbort();
        return FALSE;
    }

    return DetourTransactionCommit() == NO_ERROR;
}

BOOL __stdcall DllMain(HINSTANCE handle, DWORD reason, LPVOID reserved) {
    switch (reason) {
    case DLL_PROCESS_ATTACH: {
        g_hModule = handle;
        DisableThreadLibraryCalls(handle);

        // Initialize in separate thread to avoid DLL deadlocks
        HANDLE initThread = CreateThread(nullptr, 0, [](LPVOID param) -> DWORD {
            Sleep(1000);
            return InitializeHooks() ? 0 : 1;
            }, nullptr, 0, nullptr);

        if (initThread) {
            CloseHandle(initThread);
        }

        return TRUE;
    }

    case DLL_PROCESS_DETACH: {
        if (!reserved) {
            g_isUnloading = true;
            StopKeyboardThread();
            RestoreWndProc();
            CleanupImGui();
            DetachAllHooks();
        }
        return TRUE;
    }
    }

    return TRUE;
}