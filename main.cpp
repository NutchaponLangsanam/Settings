#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <ctime>
#include <vector>
#include <sstream>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "shell32.lib")

static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swap = nullptr;
static ID3D11RenderTargetView* g_target = nullptr;
static bool g_running = true;
static std::string g_status = "Ready. Create a restore point before applying changes.";
static std::filesystem::path g_backupDir;

static void MakeTarget() {
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back)))) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}
static void DropTarget() { if (g_target) { g_target->Release(); g_target = nullptr; } }

static std::string Quote(const std::string& s) { return "\"" + s + "\""; }
static int Run(const std::string& cmd, bool hidden = true) {
    STARTUPINFOA si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = hidden ? SW_HIDE : SW_SHOW;
    std::string c = "cmd.exe /c " + cmd;
    std::vector<char> buf(c.begin(), c.end()); buf.push_back(0);
    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return (int)code;
}
static bool IsAdmin() {
    BOOL admin = FALSE; PSID sid = nullptr;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS, 0,0,0,0,0,0, &sid)) {
        CheckTokenMembership(nullptr, sid, &admin); FreeSid(sid);
    }
    return admin == TRUE;
}
static std::filesystem::path GetBackupDir() {
    PWSTR p = nullptr; std::filesystem::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p)) && p) {
        result = std::filesystem::path(p) / "PEEP_Optimizer_Backup";
        CoTaskMemFree(p);
    } else result = std::filesystem::current_path() / "PEEP_Optimizer_Backup";
    std::filesystem::create_directories(result);
    return result;
}
static std::string Stamp() {
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm t{}; localtime_s(&t, &now);
    char b[32]; std::strftime(b, sizeof(b), "%Y%m%d_%H%M%S", &t);
    return b;
}
static bool BackupKey(const char* key, const std::string& file) {
    std::string cmd = "reg export " + Quote(key) + " " + Quote(file) + " /y";
    return Run(cmd) == 0;
}
static void CreateRestorePoint() {
    if (!IsAdmin()) { g_status = "Run as administrator to create a restore point."; return; }
    int rc = Run("powershell -NoProfile -ExecutionPolicy Bypass -Command \"Checkpoint-Computer -Description 'PEEP Optimizer' -RestorePointType 'MODIFY_SETTINGS'\"");
    g_status = rc == 0 ? "Restore point request completed. Check System Protection if Windows reports an error."
                       : "Restore point failed. Enable System Protection and try again.";
}
static void ApplySafeTweaks() {
    g_backupDir = GetBackupDir();
    const std::string stamp = Stamp();
    const std::string gameKey = "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR";
    const std::string captureKey = "HKCU\\System\\GameConfigStore";
    const std::string mouseKey = "HKCU\\Control Panel\\Mouse";
    bool a = BackupKey(gameKey.c_str(), (g_backupDir / ("GameDVR_" + stamp + ".reg")).string());
    bool b = BackupKey(captureKey.c_str(), (g_backupDir / ("GameConfigStore_" + stamp + ".reg")).string());
    bool c = BackupKey(mouseKey.c_str(), (g_backupDir / ("Mouse_" + stamp + ".reg")).string());
    if (!a || !b || !c) {
        g_status = "Backup incomplete. No settings were changed. Check backup folder permissions.";
        return;
    }
    // Current-user capture settings only.
    Run("reg add \"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR\" /v AppCaptureEnabled /t REG_DWORD /d 0 /f");
    Run("reg add \"HKCU\\System\\GameConfigStore\" /v GameDVR_Enabled /t REG_DWORD /d 0 /f");
    // Disable Windows mouse acceleration; sensitivity slider itself is not changed.
    Run("reg add \"HKCU\\Control Panel\\Mouse\" /v MouseSpeed /t REG_SZ /d 0 /f");
    Run("reg add \"HKCU\\Control Panel\\Mouse\" /v MouseThreshold1 /t REG_SZ /d 0 /f");
    Run("reg add \"HKCU\\Control Panel\\Mouse\" /v MouseThreshold2 /t REG_SZ /d 0 /f");
    g_status = "Applied: background capture OFF + mouse acceleration OFF. Registry backups saved in Documents\\PEEP_Optimizer_Backup. Sign out or restart for all changes to take effect.";
}
static void RestoreLatest() {
    if (g_backupDir.empty()) g_backupDir = GetBackupDir();
    if (!std::filesystem::exists(g_backupDir)) { g_status = "No backup folder found."; return; }
    std::vector<std::filesystem::path> regs;
    for (auto& e : std::filesystem::directory_iterator(g_backupDir))
        if (e.path().extension() == ".reg") regs.push_back(e.path());
    if (regs.empty()) { g_status = "No .reg backups found. Nothing restored."; return; }
    // Restore the newest backup for each key family, rather than importing every historical snapshot.
    const char* prefixes[] = {"GameDVR_", "GameConfigStore_", "Mouse_"};
    int restored = 0;
    for (auto prefix : prefixes) {
        std::filesystem::path best;
        for (auto& p : regs) if (p.filename().string().rfind(prefix, 0) == 0)
            if (best.empty() || p.filename().string() > best.filename().string()) best = p;
        if (!best.empty() && Run("reg import " + Quote(best.string())) == 0) restored++;
    }
    g_status = "Restore imported " + std::to_string(restored) + " of 3 available backup groups. Restart/sign out if needed.";
}

LRESULT WINAPI WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, msg, w, l)) return 1;
    switch (msg) {
    case WM_SIZE:
        if (g_device && w != SIZE_MINIMIZED) {
            DropTarget(); g_swap->ResizeBuffers(0, (UINT)LOWORD(l), (UINT)HIWORD(l), DXGI_FORMAT_UNKNOWN, 0); MakeTarget();
        } return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProc(h, msg, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEX wc{sizeof(WNDCLASSEX), CS_CLASSDC, WndProc, 0, 0, inst, nullptr, nullptr, nullptr, nullptr, L"PEEP_IMGUI", nullptr};
    RegisterClassEx(&wc);
    HWND hwnd = CreateWindow(wc.lpszClassName, L"PEEP Ultimate Optimizer", WS_OVERLAPPEDWINDOW,
        100, 100, 980, 680, nullptr, nullptr, wc.hInstance, nullptr);
    DXGI_SWAP_CHAIN_DESC sd{}; sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl;
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &sd, &g_swap, &g_device, &fl, &g_context) != S_OK) return 1;
    MakeTarget(); ShowWindow(hwnd, SW_SHOWDEFAULT); UpdateWindow(hwnd);
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle(); st.WindowRounding = 10; st.FrameRounding = 6; st.GrabRounding = 6;
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0.055f,0.060f,0.050f,1);
    st.Colors[ImGuiCol_Header] = ImVec4(0.22f,0.28f,0.15f,1);
    st.Colors[ImGuiCol_Button] = ImVec4(0.22f,0.30f,0.16f,1);
    st.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.32f,0.42f,0.22f,1);
    ImGui_ImplWin32_Init(hwnd); ImGui_ImplDX11_Init(g_device, g_context);
    g_backupDir = GetBackupDir();

    MSG msg{};
    while (g_running) {
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); if (msg.message == WM_QUIT) g_running = false; }
        if (!g_running) break;
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0,0)); ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("PEEP | ULTIMATE OPTIMIZER", nullptr, ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoCollapse);
        ImGui::TextColored(ImVec4(0.72f,0.82f,0.48f,1), "GAMING PERFORMANCE TOOLKIT");
        ImGui::SameLine(); ImGui::TextDisabled("  Windows 10 / 11 x64");
        ImGui::Separator();
        ImGui::TextWrapped("Safe profile for FiveM and Valorant: prioritize stable frametimes and reliable networking. No lag switch, packet loss, bandwidth sabotage, or opponent-disruption features.");
        ImGui::Spacing();
        ImGui::Columns(3, "cards", false);
        auto card = [](const char* title, const char* desc, const char* state) {
            ImGui::BeginChild(title, ImVec2(0,118), true);
            ImGui::TextColored(ImVec4(0.78f,0.86f,0.58f,1), "%s", title);
            ImGui::TextWrapped("%s", desc); ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.55f,0.78f,0.42f,1), "%s", state);
            ImGui::EndChild();
        };
        card("Safety & Backup", "Restore point + Registry snapshots", "READY"); ImGui::NextColumn();
        card("Windows Core", "Keep essential Windows services default", "SAFE DEFAULT"); ImGui::NextColumn();
        card("Network & QoS", "Keep TCP / RSS / QoS reliable", "NO DEGRADATION"); ImGui::NextColumn();
        card("Input Response", "Disable pointer acceleration", "AVAILABLE"); ImGui::NextColumn();
        card("Game Engine", "Disable background game capture", "AVAILABLE"); ImGui::NextColumn();
        card("System Policy", "No risky priority / service overrides", "SAFE DEFAULT");
        ImGui::Columns(1); ImGui::Spacing(); ImGui::Separator();
        ImGui::Text("ACTIONS");
        if (ImGui::Button("CREATE RESTORE POINT", ImVec2(220,42))) CreateRestorePoint();
        ImGui::SameLine();
        if (ImGui::Button("OPTIMIZE ALL (SAFE)", ImVec2(220,42))) ApplySafeTweaks();
        ImGui::SameLine();
        if (ImGui::Button("RESTORE BACKUP", ImVec2(220,42))) RestoreLatest();
        ImGui::Spacing(); ImGui::Text("STATUS");
        ImGui::BeginChild("status", ImVec2(0,80), true); ImGui::TextWrapped("%s", g_status.c_str()); ImGui::EndChild();
        ImGui::TextDisabled("Registry backups: Documents\\PEEP_Optimizer_Backup | Run as administrator for restore point.");
        ImGui::End();
        ImGui::Render();
        const float clear[4] = {0.035f,0.04f,0.03f,1};
        g_context->OMSetRenderTargets(1, &g_target, nullptr); g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData()); g_swap->Present(1,0);
    }
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    DropTarget(); if (g_swap) g_swap->Release(); if (g_context) g_context->Release(); if (g_device) g_device->Release();
    DestroyWindow(hwnd); UnregisterClass(wc.lpszClassName, wc.hInstance); CoUninitialize(); return 0;
}
