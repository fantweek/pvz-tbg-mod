// Мод-меню на Dear ImGui (DX11), отдельное окно поверх игры. Открывается клавишей Tab.
#ifdef PVZ_SHOT                                  // сборка для скриншотов README на Linux (tools/screenshots): без WinAPI и DX11
#include "../tools/screenshots/stubs.h"
#else
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#endif
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>
#include <algorithm>
#include "imgui.h"
#ifndef PVZ_SHOT
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#endif
#include "shared.h"
#include "version.h"

#ifndef PVZ_SHOT
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static ID3D11Device*           g_dev = nullptr;
static ID3D11DeviceContext*    g_ctx = nullptr;
static IDXGISwapChain*         g_sc  = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
#endif
static HWND  g_menu = nullptr;
static bool  g_visible = false;
static float SC = 1.f;                       // масштаб DPI
static Cfg   ui;                             // рабочая копия настроек
static int   g_tab = 0;
static std::vector<std::string> g_profiles;
static char  g_pname[64] = "Мой профиль";

// ---------------------------------------------------------------- настройки самого мода (не входят в Cfg: профили и сборки их не меняют)
struct UiPrefs {
    float scale = 1.25f;      // свой масштаб интерфейса поверх масштаба Windows
    float step  = 0.5f;       // шаг кнопок − / + у множителей (у процентов шаг в 10 раз больше, 0.5 → 5%)
    int   opacity = 100;      // прозрачность окна, %
    bool  onTop = true;       // окно меню поверх игры
    int   key = 0;            // клавиша открытия меню: индекс в kKeyNames
    int   lang = -1;          // язык меню: -1 — как в Windows, 0 — русский, 1 — English
    int   x = -10000, y = -10000, w = 0, h = 0;      // положение и размер обычного (не полноэкранного) окна
};
static UiPrefs P;
static bool  g_full = false;                         // окно сейчас на весь экран
static float g_scaleWanted = 0.f;                    // новый масштаб применяется между кадрами
static float g_dpiSC = 1.f;                          // масштаб Windows; итоговый SC = g_dpiSC * P.scale
static bool  g_prefsDirty = false;
static const char* kKeyNames[] = {"Tab", "F1", "F9", "Insert", "Home", "~ (тильда)"};
static const int   kKeyCount = 6;
static const float kSteps[] = {0.05f, 0.1f, 0.25f, 0.5f, 1.f};
static const int   kStepCount = 5;

// Язык меню: выбранный в настройках или, если не выбран, по языку Windows (русский — русский, остальные — English).
static int langResolve(int pref) {
    if (pref == 0 || pref == 1) return pref;
#ifndef PVZ_SHOT
    return (GetUserDefaultUILanguage() & 0x3ff) == 0x19 ? LANG_RU : LANG_EN;     // 0x19 — LANG_RUSSIAN
#else
    return LANG_RU;
#endif
}
static void applyLang(const UiPrefs& q) { g_lang = langResolve(q.lang); }

static void prefsSanitize(UiPrefs& q) {
    if (q.lang < -1 || q.lang > 1) q.lang = -1;
    if (!(q.scale >= 0.75f)) q.scale = 0.75f; if (q.scale > 3.f) q.scale = 3.f;
    if (!(q.step >= 0.05f)) q.step = 0.05f; if (q.step > 1.f) q.step = 1.f;
    if (q.opacity < 40) q.opacity = 40; if (q.opacity > 100) q.opacity = 100;
    if (q.key < 0 || q.key >= kKeyCount) q.key = 0;
    if (q.w < 0 || q.h < 0 || q.w > 20000 || q.h > 20000) { q.w = 0; q.h = 0; }
}
static std::string prefsToIni(const UiPrefs& q) {
    char b[512];
    snprintf(b, sizeof b, "scale=%.3f\nstep=%.3f\nopacity=%d\nonTop=%d\nkey=%d\nx=%d\ny=%d\nw=%d\nh=%d\nlang=%s\n", q.scale, q.step, q.opacity, q.onTop ? 1 : 0, q.key, q.x, q.y, q.w, q.h,
             q.lang == 0 ? "ru" : (q.lang == 1 ? "en" : "auto"));
    return b;
}
static void prefsFromIni(UiPrefs& q, const std::string& t) {
    size_t i = 0;
    while (i < t.size()) {
        size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size();
        std::string ln = t.substr(i, e - i); i = e + 1;
        size_t eq = ln.find('='); if (eq == std::string::npos) continue;
        std::string k = ln.substr(0, eq); const char* v = ln.c_str() + eq + 1;
        if (k == "scale") q.scale = (float)atof(v); else if (k == "step") q.step = (float)atof(v);
        else if (k == "opacity") q.opacity = atoi(v); else if (k == "onTop") q.onTop = atoi(v) != 0;
        else if (k == "key") q.key = atoi(v); else if (k == "x") q.x = atoi(v); else if (k == "y") q.y = atoi(v);
        else if (k == "w") q.w = atoi(v); else if (k == "h") q.h = atoi(v);
        else if (k == "lang") q.lang = !strncmp(v, "ru", 2) ? 0 : (!strncmp(v, "en", 2) ? 1 : -1);
    }
    prefsSanitize(q);
}
static void winToggleFull();        // реализованы ниже (в снимках для README — заглушки)
static void winApplyLook();
static void winOpenDataDir();

// ---------------------------------------------------------------- утилиты
static std::wstring W(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); w.resize(n - 1); return w;
}
static std::string U8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr); s.resize(n - 1); return s;
}
static bool writeFile(const std::wstring& p, const std::string& d) {       // через временный файл: обрыв записи не оставит пустой ini
    std::wstring tmp = p + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n; bool ok = WriteFile(h, d.data(), (DWORD)d.size(), &n, nullptr) && n == d.size();
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
static std::string readFile(const std::wstring& p) {
    std::string out; HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    char b[4096]; DWORD n; while (ReadFile(h, b, sizeof b, &n, nullptr) && n) out.append(b, n);
    CloseHandle(h); return out;
}
static std::string safeName(std::string s) {
    for (auto& ch : s) if (strchr("\\/:*?\"<>|", ch)) ch = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    return s;
}
static void refreshProfiles() {
    g_profiles.clear();
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((g_dataDir + L"\\profiles\\*.ini").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { std::wstring n = fd.cFileName; g_profiles.push_back(U8(n.substr(0, n.size() - 4))); } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(g_profiles.begin(), g_profiles.end());
}
static void pushCfg() {
    cfgSanitize(ui);
    EnterCriticalSection(&S.lock); S.cfg = ui; LeaveCriticalSection(&S.lock);
}
static void sendCmd(Cmd k) { pushCfg(); InterlockedExchange(&S.cmd[k], 1); }

// ---------------------------------------------------------------- оформление
static void applyStyle() {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowRounding = 10; s.ChildRounding = 10; s.FrameRounding = 6; s.GrabRounding = 6; s.PopupRounding = 8;
    s.ScrollbarRounding = 8; s.FramePadding = ImVec2(10, 6); s.ItemSpacing = ImVec2(10, 9);
    s.WindowPadding = ImVec2(16, 14); s.WindowBorderSize = 1; s.ChildBorderSize = 1; s.FrameBorderSize = 1;
    ImVec4* c = s.Colors;
    const ImVec4 bg(0.067f, 0.086f, 0.110f, 1), panel(0.102f, 0.133f, 0.173f, 1), panel2(0.133f, 0.173f, 0.224f, 1);
    const ImVec4 acc(0.435f, 0.812f, 0.290f, 1), accH(0.52f, 0.88f, 0.36f, 1), accD(0.31f, 0.62f, 0.20f, 1);
    c[ImGuiCol_Text] = ImVec4(0.90f, 0.93f, 0.95f, 1); c[ImGuiCol_TextDisabled] = ImVec4(0.52f, 0.58f, 0.64f, 1);
    c[ImGuiCol_WindowBg] = bg; c[ImGuiCol_ChildBg] = panel; c[ImGuiCol_PopupBg] = panel;
    c[ImGuiCol_Border] = ImVec4(0.27f, 0.34f, 0.43f, 1);
    c[ImGuiCol_FrameBg] = panel2; c[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.22f, 0.29f, 1); c[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.27f, 0.35f, 1);
    c[ImGuiCol_CheckMark] = acc; c[ImGuiCol_SliderGrab] = accD; c[ImGuiCol_SliderGrabActive] = acc;
    c[ImGuiCol_Button] = ImVec4(0.18f, 0.24f, 0.31f, 1); c[ImGuiCol_ButtonHovered] = accD; c[ImGuiCol_ButtonActive] = acc;
    c[ImGuiCol_Header] = accD; c[ImGuiCol_HeaderHovered] = accD; c[ImGuiCol_HeaderActive] = acc;
    c[ImGuiCol_ScrollbarBg] = bg; c[ImGuiCol_ScrollbarGrab] = ImVec4(0.25f, 0.32f, 0.40f, 1);
    c[ImGuiCol_Separator] = ImVec4(0.20f, 0.26f, 0.33f, 1);
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.435f, 0.812f, 0.290f, 0.35f);
    s.ScaleAllSizes(SC);
}
static const ImVec4 kAcc(0.435f, 0.812f, 0.290f, 1);

static void Hint(const char* t) {
    ImGui::SameLine(); ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) { ImGui::BeginTooltip(); ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26); ImGui::TextUnformatted(t); ImGui::PopTextWrapPos(); ImGui::EndTooltip(); }
}
static void Note(const char* fmt, ...) {         // серый поясняющий текст с переносом строк (не обрезается по ширине окна)
    va_list ap; va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrappedV(fmt, ap);
    ImGui::PopStyleColor(); va_end(ap);
}
static bool Card(const char* id, const char* title) {
    ImGui::PushID(id);
    // BeginChild возвращает false, когда карточка вне видимой области (прокрутка); но EndChild/PopID вызывать всё равно надо,
    // поэтому тело карточки выполняется всегда (невидимые виджеты ImGui просто не рисует).
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(kAcc, "%s", title);
    ImGui::Separator();
    return true;
}
static void EndCard() { ImGui::EndChild(); ImGui::PopID(); ImGui::Dummy(ImVec2(0, 4 * SC)); }
static float COL2() { return 340.f * SC; }

static float stepRound(float v, float lo, float hi) { v = roundf(v * 100.f) / 100.f; return v < lo ? lo : (v > hi ? hi : v); }

// множитель: [−] ползунок [+] поле ввода и быстрые значения; кнопки меняют на P.step, число можно просто набрать
static bool SpeedBar(const char* id, float* v, float lo, float hi) {
    bool ch = false; ImGui::PushID(id);
    float bw = ImGui::GetFrameHeight();
    if (ImGui::Button("-", ImVec2(bw, 0))) { *v = stepRound(*v - P.step, lo, hi); ch = true; }
    ImGui::SameLine(0, 3 * SC); ImGui::SetNextItemWidth(150 * SC);
    ch |= ImGui::SliderFloat("##s", v, lo, hi, "×%.2f", ImGuiSliderFlags_Logarithmic);
    ImGui::SameLine(0, 3 * SC);
    if (ImGui::Button("+", ImVec2(bw, 0))) { *v = stepRound(*v + P.step, lo, hi); ch = true; }
    ImGui::SameLine(0, 6 * SC); ImGui::SetNextItemWidth(70 * SC);
    float t = *v;
    if (ImGui::InputFloat("##i", &t, 0.f, 0.f, "%.2f")) { *v = t < lo ? lo : (t > hi ? hi : t); ch = true; }
    static const float q[] = {0.5f, 1.f, 2.f, 4.f};
    for (float f : q) {
        ImGui::SameLine(0, 4 * SC);
        char b[32]; snprintf(b, sizeof b, "×%g##q%g", f, f);
        if (ImGui::SmallButton(b) && f >= lo && f <= hi) { *v = f; ch = true; }
    }
    ImGui::PopID();
    return ch;
}
static bool PctBar(const char* id, int* v, int lo, int hi, const char* fmt = "%d%%") {
    bool ch = false; ImGui::PushID(id);
    int st = std::max(1, (int)lroundf(P.step * 10.f)); float bw = ImGui::GetFrameHeight();
    if (ImGui::Button("-", ImVec2(bw, 0))) { *v = std::max(lo, *v - st); ch = true; }
    ImGui::SameLine(0, 3 * SC); ImGui::SetNextItemWidth(150 * SC);
    ch |= ImGui::SliderInt("##s", v, lo, hi, fmt);
    ImGui::SameLine(0, 3 * SC);
    if (ImGui::Button("+", ImVec2(bw, 0))) { *v = std::min(hi, *v + st); ch = true; }
    ImGui::SameLine(0, 6 * SC); ImGui::SetNextItemWidth(70 * SC);
    int t = *v;
    if (ImGui::InputInt("##i", &t, 0, 0)) { *v = t < lo ? lo : (t > hi ? hi : t); ch = true; }
    ImGui::PopID();
    return ch;
}

// ---------------------------------------------------------------- вкладки
static void cardPlantTypes();
static void cardZombieTypes();
static void tabPlants() {
    if (Card("p1", TR("Солнце"))) {
        ImGui::Checkbox(TR("Все растения бесплатны"), &ui.freePlants);
        Hint(TR("Включает встроенный «лёгкий режим посадки» игры: растения не стоят солнца, семена всегда готовы."));
        ImGui::Checkbox(TR("Стартовое солнце уровня"), &ui.startSunOn);
        Hint(TR("Сколько солнца будет в начале каждого боя — меньше обычных 50 (труднее) или больше (легче). Кратно 25: число округляется до 25. Ставится один раз при старте нового уровня (продолженная сохранёнка и уровни со стартом выше 500, например «Последний рубеж», не меняются), только там, где в бою есть солнце (не на конвейерных уровнях)."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.startSunOn); ImGui::SetNextItemWidth(130 * SC); ImGui::InputInt("##ss0", &ui.startSun, 25, 250); ImGui::EndDisabled();
        ImGui::Text(TR("Выдать солнце сейчас")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(130 * SC); ImGui::InputInt("##sg", &ui.sunGive, 100, 1000);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать"))) sendCmd(CMD_GIVE_SUN);

        ImGui::Checkbox(TR("Ценность одного солнца"), &ui.sunValOn);
        Hint(TR("Множитель к каждому собранному солнцу: ×2 — шарик на 25 даёт 50, ×0.5 — даёт 12–13. Работает в обе стороны и для солнца с неба, и от растений, и от зомби не действует (то задаётся отдельно). Итоговое солнце всегда кратно 25: остаток переносится на следующий сбор (×1.5 даёт 25 и 50 по очереди). В режиме «Я, зомби» не используется."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.sunValOn); SpeedBar("##sv", &ui.sunVal, 0.1f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Скорость солнца с неба"), &ui.skySunOn);
        Hint(TR("Больше 1 — солнце падает чаще, меньше 1 — реже. Только на дневных уровнях, где солнце вообще падает."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.skySunOn); SpeedBar("##ss", &ui.skySun, 0.1f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Скорость солнечных растений"), &ui.plantSunOn);
        Hint(TR("Подсолнух, двойной подсолнух и солнце-гриб вырабатывают солнце быстрее (больше 1) или медленнее (меньше 1)."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.plantSunOn); SpeedBar("##sp", &ui.plantSun, 0.1f, 10.f); ImGui::EndDisabled();

        ImGui::Checkbox(TR("Бонус солнц после посадки"), &ui.sunBonusOn);
        Hint(TR("После каждой посадки выбранного растения добавляется заданный процент его стоимости. 100% — растение окупается сразу."));
        ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(210 * SC);
        if (ui.sunBonusSeed < -1 || ui.sunBonusSeed > 47) ui.sunBonusSeed = -1;
        const char* cur = ui.sunBonusSeed < 0 ? TR("Любое растение") : tr(kPlantNames[ui.sunBonusSeed]);
        if (ImGui::BeginCombo("##sbseed", cur)) {
            if (ImGui::Selectable(TR("Любое растение"), ui.sunBonusSeed < 0)) ui.sunBonusSeed = -1;
            for (int i = 0; i < 48; i++) if (ImGui::Selectable(tr(kPlantNames[i]), ui.sunBonusSeed == i)) ui.sunBonusSeed = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine(); PctBar("##sbpct", &ui.sunBonusPct, 0, 500);

        ImGui::Checkbox(TR("Автосбор солнца и монет"), &ui.autoCollect); ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Без лимита солнца (до 99 990)"), &ui.noSunCap);
        EndCard();
    }
    if (Card("p5", TR("Потолок солнца и цены"))) {
        ImGui::Checkbox(TR("Свой потолок солнца"), &ui.sunCapOn);
        Hint(TR("Солнце не накапливается выше потолка (то, что уже есть сверх него, остаётся, пока вы не потратите). Меньше 9990 — трудно (копить нельзя), больше — игра сама держит максимум 9990, поэтому выше него мод снимает ограничение, как «Без лимита солнца»."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.sunCapOn); ImGui::SetNextItemWidth(130 * SC); ImGui::InputInt("##sc0", &ui.sunCapVal, 50, 500); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Цена всех растений"), &ui.costOn);
        Hint(TR("Процент от обычной цены: 50% — вдвое дешевле, 200% — вдвое дороже. Игра сама списывает обычную цену, мод возвращает или доплачивает разницу сразу после посадки. Дешевле обычного — солнца для самой посадки всё равно должно хватать на полную цену (проверку делает игра). Дороже — если солнца не хватает на новую цену, посадка отменяется. Цену отдельных растений можно задать внизу этой вкладки, в блоке «Растения по типам». На конвейерных уровнях и в «Я, зомби» не действует."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.costOn); PctBar("##cp0", &ui.costPct, 0, 300); ImGui::EndDisabled();
        EndCard();
    }
    if (Card("p2", TR("Скорость атаки и перезарядка"))) {
        ImGui::Checkbox(TR("Скорость атаки растений"), &ui.atkOn);
        Hint(TR("Больше 1 — быстрее, меньше 1 — медленнее. Работает на стрелках, мортирах, кактусе, гороху-гатлинге и т.д."));
        ImGui::SameLine(COL2()); SpeedBar("##atk", &ui.atkSpeed, 0.2f, 8.f);
        ImGui::Checkbox(TR("Мгновенная перезарядка: Чомпер"), &ui.chomperInstant);
        ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Картофельная мина (взвод)"), &ui.mineInstant);
        ImGui::Checkbox(TR("Скорость пережёвывания чомпера"), &ui.chomperSpeedOn);
        Hint(TR("Во сколько раз быстрее (больше 1) или медленнее (меньше 1) чомпер переваривает зомби. Если включена «Мгновенная перезарядка: Чомпер», она главнее."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.chomperSpeedOn || ui.chomperInstant); SpeedBar("##chs", &ui.chomperSpeed, 0.2f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Скорость взвода мины"), &ui.mineSpeedOn);
        Hint(TR("Во сколько раз быстрее (больше 1) или медленнее (меньше 1) картофельная мина становится готовой. Если включена «Картофельная мина (взвод)» — мгновенно."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.mineSpeedOn || ui.mineInstant); SpeedBar("##mns", &ui.mineSpeed, 0.2f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Перезарядка гриба-магнита"), &ui.magnetSpeedOn);
        Hint(TR("Во сколько раз быстрее (больше 1) или медленнее (меньше 1) гриб-магнит снова готов тянуть металл после срабатывания."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.magnetSpeedOn); SpeedBar("##mgs", &ui.magnetSpeed, 0.2f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Перезарядка кукурузной пушки"), &ui.cobSpeedOn);
        Hint(TR("Во сколько раз быстрее (больше 1) или медленнее (меньше 1) кукурузная пушка заряжается после выстрела."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.cobSpeedOn); SpeedBar("##cbs", &ui.cobSpeed, 0.2f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Таймер взрыва"), &ui.fuseOn);
        Hint(TR("Скорость запала у вишни, халапеньо, ледяного гриба и гриба судьбы. ×2 — взрываются вдвое быстрее после посадки, ×0.5 — вдвое дольше."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.fuseOn); SpeedBar("##fus", &ui.fuse, 0.2f, 10.f); ImGui::EndDisabled();

        ImGui::Checkbox(TR("Перезарядка семян: без задержек"), &ui.seedInstant);
        ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Свой множитель"), &ui.seedSpeedOn);
        ImGui::SetCursorPosX(COL2());                                // ползунок на своей строке: рядом с флажком кнопки ×0.5…×3 не помещались в ширину окна
        ImGui::BeginDisabled(!ui.seedSpeedOn || ui.seedInstant); SpeedBar("##seed", &ui.seedSpeed, 0.2f, 10.f); ImGui::EndDisabled();
        EndCard();
    }
    if (Card("p3", TR("Посадка и премиум-растения"))) {
        ImGui::Checkbox(TR("Ставить премиум без носителя"), &ui.premiumNoBase);
        Hint(TR("Гатлинг, двойной подсолнух, глум, рогоз, зимний арбузомёт, золотой магнит, шиповая скала и кукурузная пушка ставятся на пустую клетку. Солнце списывается как обычно, а если его не хватает — посадка отменяется (если не включены бесплатные растения). Побочный эффект режима игры: семена всегда готовы. На конвейерных уровнях солнце не списывается."));
        ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Бонус солнц за посадку"), &ui.premiumBonusOn);
        ImGui::SameLine(); ImGui::BeginDisabled(!ui.premiumBonusOn); PctBar("##pbp", &ui.premiumBonusPct, 0, 500); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Растения где угодно"), &ui.placeAnywhere);
        Hint(TR("Растения можно ставить на любую клетку, в том числе занятую."));
        EndCard();
    }
    if (Card("p4", TR("Здоровье и защита"))) {
        ImGui::Checkbox(TR("Изменять здоровье новых растений на"), &ui.hpOn);
        ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(130 * SC); ImGui::InputInt("##hp", &ui.hpDelta, 10, 100);
        ImGui::SameLine(); if (ImGui::SmallButton("−100")) ui.hpDelta = -100;
        ImGui::SameLine(); if (ImGui::SmallButton("+100")) ui.hpDelta = 100;
        ImGui::SameLine(); if (ImGui::SmallButton("+500")) ui.hpDelta = 500;
        ImGui::SetCursorPosX(COL2()); if (ImGui::Button(TR("Применить к уже посаженным"))) sendCmd(CMD_HP_EXISTING);
        Note(TR("Число прибавляется к здоровью (в минус — отнимается, минимум 1). Обычное здоровье растения — 300 единиц."));
        ImGui::Checkbox(TR("Неуязвимые растения"), &ui.invPlants); ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Грибы не засыпают днём"), &ui.mushAwake);
        EndCard();
    }
    if (Card("p6", TR("Особые способности растений"))) {
        ImGui::Checkbox(TR("Без кратеров"), &ui.noCrater);
        Hint(TR("Гриб судьбы не оставляет кратер на клетке: туда можно сразу сажать."));
        ImGui::SameLine(COL2()); ImGui::Checkbox(TR("Гриб судьбы взрывает всё поле"), &ui.doomField);
        Hint(TR("Когда гриб судьбы взрывается, мод сразу сажает по «халапеньо» на каждую линию (5, на бассейне — 6) с мгновенным запалом: игра сама сжигает зомби на всём поле, со звуком и вспышками. Если гриб убрать лопатой незадолго до взрыва, мод это тоже сочтёт взрывом."));
        ImGui::Text(TR("Взрыв картофельной мины")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(210 * SC);
        static const char* kMine[] = {"Обычный", "«1×2» (и клетка правее)", "«3×3»"};
        if (ui.mineArea < 0 || ui.mineArea > 2) ui.mineArea = 0;
        if (ImGui::BeginCombo("##mnarea", tr(kMine[ui.mineArea]))) { for (int i = 0; i < 3; i++) if (ImGui::Selectable(tr(kMine[i]), ui.mineArea == i)) ui.mineArea = i; ImGui::EndCombo(); }
        Hint(TR("Когда взведённая мина сработала, мод сажает на её месте «вишню» с мгновенным запалом. «3×3» — всегда. «1×2» — только если на клетке правее есть зомби (взрыв вишни при этом чуть шире, чем строго 1×2). Мина, которую съели, не срабатывает."));
        ImGui::Checkbox(TR("Шипы замедляют зомби"), &ui.spikeSlowOn);
        Hint(TR("Зомби, идущие по клетке с колючкой или шиповой скалой, замедляются на заданный процент."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.spikeSlowOn); PctBar("##spk", &ui.spikeSlow, 0, 90); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Ветродуй сдувает зомби назад"), &ui.windOn);
        Hint(TR("Когда ветродуй сработал, все зомби на поле отбрасываются назад на заданное число клеток (но не дальше края газона). Перезарядку самого ветродуя можно задать в блоке «Растения по типам»."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.windOn); ImGui::SetNextItemWidth(200 * SC); ImGui::SliderInt("##wnd", &ui.windCells, 0, 9, TR("%d клеток")); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Ромашка заряжает случайное семя"), &ui.marigoldOn);
        Hint(TR("Раз в несколько секунд каждая ромашка мгновенно перезаряжает одно случайное семя колоды (из тех, что сейчас на перезарядке), помимо обычных монет."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.marigoldOn); ImGui::SetNextItemWidth(200 * SC); ImGui::SliderInt("##mar", &ui.marigoldSecs, 1, 60, TR("раз в %d с")); ImGui::EndDisabled();
        Note(TR("Прошивание кактуса, сплеш ледяного гороха, водоросли на трёх зомби и подобное в этой версии не реализованы: им нужны адреса игры, которых пока нет."));
        EndCard();
    }
    cardPlantTypes();
}

static void tabZombies() {
    if (Card("z1", TR("Состав и количество"))) {
        ImGui::Checkbox(TR("Количество зомби в волнах"), &ui.zCountOn);
        Hint(TR("Множитель числа зомби в каждой волне. ×2 — вдвое больше, ×0.5 — вдвое меньше."));
        ImGui::SameLine(COL2()); SpeedBar("##zc", &ui.zCount, 0.1f, 6.f);
        ImGui::Checkbox(TR("Одинаковая «цена» зомби"), &ui.zEqual);
        Hint(TR("Игра набирает волны на очки: ведроголовый «стоит» дороже обычного, поэтому встречается реже. С этой галочкой все типы уровня выпадают равновероятно: ведро, конус, футболист и обычный — одинаково часто."));
        ImGui::SameLine(COL2()); if (ImGui::Button(TR("Пересобрать оставшиеся волны"))) sendCmd(CMD_REROLL_WAVES);
        ImGui::Checkbox(TR("Остановить появление зомби"), &ui.stopSpawn);
        Hint(TR("Новые зомби перестают выходить — удобно, чтобы спокойно расставить растения."));
        Note(TR("Состав волн меняется при старте боя, а при смене настроек посреди уровня пересобирается сам (кнопка справа — перебросить жребий заново)."));
        Note(TR("Сейчас состав волн: %s"), ui.randZombies ? TR("случайные зомби") : ui.zEqual ? TR("равновероятные типы") : ui.zCountOn ? TR("оригинал, другое количество") : TR("оригинальный"));
        EndCard();
    }
    if (Card("z2", TR("Скорость"))) {
        ImGui::Checkbox(TR("Скорость выхода волн"), &ui.zWaveOn);
        Hint(TR("Таймер до следующей волны идёт быстрее (×2 — волны вдвое чаще) или медленнее."));
        ImGui::SameLine(COL2()); SpeedBar("##zw", &ui.zWave, 0.2f, 6.f);
        ImGui::Checkbox(TR("Скорость ходьбы зомби"), &ui.zSpeedOn);
        Hint(TR("Множитель скорости движения. Анимация ног остаётся прежней, поэтому при больших значениях зомби слегка «скользят»."));
        ImGui::SameLine(COL2()); SpeedBar("##zs", &ui.zSpeed, 0.2f, 4.f);
        ImGui::Checkbox(TR("Ожидание первой волны"), &ui.zFirstOn);
        Hint(TR("×2 — до первой волны ждать вдвое дольше (успеть расставить растения), ×0.5 — волна придёт вдвое раньше. Работает только пока первая волна не вышла."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.zFirstOn); SpeedBar("##zf", &ui.zFirst, 0.1f, 10.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Число волн"), &ui.waveCountOn);
        Hint(TR("×2 — на уровне вдвое больше волн: каждая прежняя волна растягивается на две новые, а большие флаговые волны встают на каждую десятую. Зомби в волнах остаются прежними, их количество задаётся отдельно выше. Работает только в режиме «Приключение» и только в новом бою (волны собираются при старте уровня)."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.waveCountOn); SpeedBar("##wc", &ui.waveCount, 0.25f, 4.f); ImGui::EndDisabled();
        Note(TR("Скорость и здоровье отдельных типов зомби — внизу этой вкладки, в блоке «Зомби по типам»."));
        EndCard();
    }
    if (Card("z3", TR("Здоровье"))) {
        ImGui::Checkbox(TR("Здоровье зомби и броня"), &ui.zHpOn);
        Hint(TR("Применяется к каждому новому зомби. Броня — это конус, ведро, футбольный шлем, дверь, газета и т.д."));
        ImGui::SameLine(COL2()); ImGui::Text(TR("Тело")); ImGui::SameLine(COL2() + 70 * SC); PctBar("##zhp", &ui.zHpPct, 10, 1000);
        ImGui::Dummy(ImVec2(0, 0)); ImGui::SameLine(COL2()); ImGui::Text(TR("Броня")); ImGui::SameLine(COL2() + 70 * SC); PctBar("##zar", &ui.zArmorPct, 10, 1000);
        ImGui::SameLine(); if (ImGui::SmallButton("×5")) ui.zArmorPct = 500;
        ImGui::SameLine(); if (ImGui::Button(TR("Убить всех зомби"))) sendCmd(CMD_KILL_ZOMBIES);
        EndCard();
    }
    if (Card("z5", TR("Солнце с зомби"))) {
        ImGui::Checkbox(TR("С убитых зомби приходит солнце"), &ui.zSunOn);
        Hint(TR("Когда зомби погибает, с шансом ниже вам сразу зачисляется солнце. Это не «шарик, который нужно кликнуть»: настоящий шарик в игре создаёт функция, адреса которой для вашей сборки у меня нет, поэтому солнце приходит прямо в банк. Не работает в «Я, зомби»."));
        ImGui::BeginDisabled(!ui.zSunOn);
        ImGui::Text(TR("Шанс за каждого зомби")); ImGui::SameLine(COL2()); PctBar("##zsc", &ui.zSunChance, 0, 100);
        ImGui::Text(TR("Сколько солнца")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(130 * SC); ImGui::InputInt("##zsa", &ui.zSunAmount, 5, 25);
        ImGui::SameLine(); if (ImGui::SmallButton("25")) ui.zSunAmount = 25;
        ImGui::SameLine(); if (ImGui::SmallButton("50")) ui.zSunAmount = 50;
        ImGui::SameLine(); if (ImGui::SmallButton("100")) ui.zSunAmount = 100;
        ImGui::EndDisabled();
        ImGui::TextDisabled(TR("Принесли зомби за этот бой: %d"), (int)S.zSunTotal);
        EndCard();
    }
    if (Card("z4", TR("Режим «Я, зомби»"))) {
        ImGui::Checkbox(TR("Стоимость зомби в солнцах"), &ui.izCostOn);
        Hint(TR("Цена списывается игрой, а мод корректирует её сразу после покупки. Процент от обычной цены или одна цена для всех."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.izCostOn || ui.izCostEqual); PctBar("##izp", &ui.izCostPct, 0, 300); ImGui::EndDisabled();
        ImGui::Dummy(ImVec2(0, 0)); ImGui::SameLine(COL2());
        ImGui::BeginDisabled(!ui.izCostOn); ImGui::Checkbox(TR("Одна цена для всех"), &ui.izCostEqual);
        ImGui::SameLine(); ImGui::SetNextItemWidth(110 * SC); ImGui::InputInt("##ize", &ui.izCostEqualValue, 5, 25); ImGui::EndDisabled();
        EndCard();
    }
    cardZombieTypes();
}


// ---------------------------------------------------------------- тонкая настройка по типам
static const char* kZombieNames[33] = {
    "Обычный", "Флаговый", "С конусом", "Прыгун с шестом", "С ведром", "Газетчик", "С дверью", "Футболист", "Танцор",
    "Танцор (подтанцовка)", "Утка в круге", "Ныряльщик", "Зомбони", "Бобслей", "Дельфин", "Шут (Jack-in-the-box)",
    "Шарик", "Шахтёр", "Попрыгун (пого)", "Йети", "Банджи", "Лестничник", "Катапульта", "Гаргантюа", "Бес",
    "Доктор Зомбосс", "Зомби-горохострел", "Зомби-орех", "Зомби-халапеньо", "Зомби-гатлинг", "Зомби-тыква",
    "Зомби-высокий орех", "Гига-гаргантюа"};

static void PctCell(const char* id, int* v, int lo, int hi) {            // ячейка таблицы: % от обычного значения; изменённые подсвечены
    bool ch = *v != 100;
    if (ch) ImGui::PushStyleColor(ImGuiCol_Text, kAcc);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::DragInt(id, v, 1.f, lo, hi, "%d%%");
    if (ch) ImGui::PopStyleColor();
}
// строка «Всем»: значение применяется ко всему столбцу после ввода
static void BulkCell(const char* id, int* col, int n, int lo, int hi, int* bulk) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::DragInt(id, bulk, 1.f, lo, hi, "%d%%");
    if (ImGui::IsItemDeactivatedAfterEdit()) for (int i = 0; i < n; i++) col[i] = *bulk;
}

static void cardPlantTypes() {
    if (Card("t1", TR("Растения по типам (каждое растение отдельно)"))) {
        ImGui::Checkbox(TR("Включить настройку по типам"), &ui.plantTblOn);
        Hint(TR("Значения — проценты от обычных (100% = как в игре). Всё работает вместе с общими настройками: общий множитель и множитель типа перемножаются. Применяется к растениям, посаженным после изменения, и к семенам/атаке сразу."));
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Сбросить всё к 100%##rp"))) {
            for (int i = 0; i < 48; i++) ui.plHp[i] = ui.plAtk[i] = ui.plSeed[i] = ui.plCost[i] = 100;
        }
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.18f, 0.24f, 0.31f, 1));
        bool tblOpen = ImGui::CollapsingHeader(TR("Таблица: 48 растений"), ui.plantTblOn ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        ImGui::PopStyleColor();
        if (tblOpen) {
        ImGui::BeginDisabled(!ui.plantTblOn);
        static int bulk[4] = {100, 100, 100, 100};
        if (ImGui::BeginTable("##tp", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 400 * SC))) {
            ImGui::TableSetupScrollFreeze(0, 2);
            ImGui::TableSetupColumn(TR("Растение"), ImGuiTableColumnFlags_WidthFixed, 230 * SC);
            for (const char* h : {TR("Здоровье"), TR("Атака"), TR("Перезарядка"), TR("Цена")}) ImGui::TableSetupColumn(h, ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0); ImGui::TextColored(kAcc, TR("Всем растениям"));
            ImGui::TableSetColumnIndex(1); BulkCell("##b0", ui.plHp, 48, 10, 2000, &bulk[0]);
            ImGui::TableSetColumnIndex(2); BulkCell("##b1", ui.plAtk, 48, 20, 800, &bulk[1]);
            ImGui::TableSetColumnIndex(3); BulkCell("##b2", ui.plSeed, 48, 20, 1000, &bulk[2]);
            ImGui::TableSetColumnIndex(4); BulkCell("##b3", ui.plCost, 48, 0, 500, &bulk[3]);
            for (int i = 0; i < 48; i++) {
                ImGui::PushID(i); ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::Text("%s%s", i >= 40 ? "★ " : "", tr(kPlantNames[i]));
                ImGui::TableSetColumnIndex(1); PctCell("##h", &ui.plHp[i], 10, 2000);
                ImGui::TableSetColumnIndex(2); PctCell("##a", &ui.plAtk[i], 20, 800);
                ImGui::TableSetColumnIndex(3); PctCell("##s", &ui.plSeed[i], 20, 1000);
                ImGui::TableSetColumnIndex(4); PctCell("##c", &ui.plCost[i], 0, 500);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled(TR("100%% = как в игре · значения перемножаются с общими настройками · зелёным отмечены изменённые"));
        }
        Hint(TR("Здоровье — новые растения. Скорость атаки — стрелки, мортиры и т.п.: 200% = вдвое быстрее. Перезарядка — скорость возврата семени в слот: 200% = вдвое быстрее. Цена — мод возвращает или доплачивает разницу сразу после посадки (см. подсказку у «Цена всех растений» во вкладке «Растения»)."));
        EndCard();
    }
}
static void cardZombieTypes() {
    if (Card("t2", TR("Зомби по типам (каждый тип отдельно)"))) {
        ImGui::Checkbox(TR("Включить настройку по типам"), &ui.zombTblOn);
        Hint(TR("Проценты от обычных значений (100% = как в игре), перемножаются с общими настройками вкладки «Зомби». Действует на зомби, которые вышли после изменения."));
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Сбросить всё к 100%##rz"))) {
            for (int i = 0; i < 33; i++) ui.zSpd[i] = ui.zBody[i] = ui.zArm[i] = 100;
        }
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.18f, 0.24f, 0.31f, 1));
        bool tblOpen = ImGui::CollapsingHeader(TR("Таблица: 33 зомби"), ui.zombTblOn ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        ImGui::PopStyleColor();
        if (tblOpen) {
        ImGui::BeginDisabled(!ui.zombTblOn);
        static int bulkZ[3] = {100, 100, 100};
        if (ImGui::BeginTable("##tz", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 400 * SC))) {
            ImGui::TableSetupScrollFreeze(0, 2);
            ImGui::TableSetupColumn(TR("Зомби"), ImGuiTableColumnFlags_WidthFixed, 230 * SC);
            for (const char* h : {TR("Скорость"), TR("Тело"), TR("Броня")}) ImGui::TableSetupColumn(h, ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0); ImGui::TextColored(kAcc, TR("Всем зомби"));
            ImGui::TableSetColumnIndex(1); BulkCell("##z0", ui.zSpd, 33, 10, 400, &bulkZ[0]);
            ImGui::TableSetColumnIndex(2); BulkCell("##z1", ui.zBody, 33, 1, 2000, &bulkZ[1]);
            ImGui::TableSetColumnIndex(3); BulkCell("##z2", ui.zArm, 33, 1, 2000, &bulkZ[2]);
            for (int i = 0; i < 33; i++) {
                ImGui::PushID(i); ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(tr(kZombieNames[i]));
                ImGui::TableSetColumnIndex(1); PctCell("##v", &ui.zSpd[i], 10, 400);
                ImGui::TableSetColumnIndex(2); PctCell("##b", &ui.zBody[i], 1, 2000);
                ImGui::TableSetColumnIndex(3); PctCell("##r", &ui.zArm[i], 1, 2000);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled(TR("100%% = как в игре · значения перемножаются с общими настройками · зелёным отмечены изменённые"));
        }
        Hint(TR("Скорость — множитель ходьбы (анимация ног прежняя, при больших значениях зомби слегка «скользят»). Броня — конус, ведро, дверь, шлем, газета. Действует на зомби, вышедших после изменения."));
        EndCard();
    }
}

static void tabConveyor();
static void tabLevel() {
    if (Card("l1", TR("Случайные события после волн"))) {
        ImGui::Checkbox(TR("Могилы"), &ui.evGraves); ImGui::SameLine(); ImGui::Checkbox(TR("Туман"), &ui.evFog);
        ImGui::SameLine(); ImGui::Checkbox(TR("Смена суток"), &ui.evDayNight);
        Hint(TR("Могилы: появляются на свободных клетках справа. Туман: на ночных уровнях с туманом ветер на время сдувает его. Смена суток: день ⇄ ночь на обычных газонах; при наступлении дня грибы засыпают, ночью просыпаются."));
        ImGui::Text(TR("Шанс каждого события после волны")); ImGui::SameLine(COL2()); PctBar("##evc", &ui.evChance, 0, 100);
        ImGui::Text(TR("Могил за раз")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(210 * SC); ImGui::SliderInt("##evg", &ui.evGraveCount, 1, 12);
        EndCard();
    }
    if (Card("l2", TR("Случайные растения"))) {
        ImGui::Checkbox(TR("После использования семя меняется на случайное"), &ui.randPlants);
        Hint(TR("Растение, которое уже лежит в других слотах, не выпадет. Премиум-растения выпадают только если включено «Ставить премиум без носителя»."));
        EndCard();
    }
    if (Card("l3", TR("Случайный бой"))) {
        ImGui::Checkbox(TR("Случайные зомби"), &ui.randZombies);
        Hint(TR("Состав волн собирается из случайных зомби, подходящих к типу уровня. Если выключить галочку посреди уровня — оригинальный состав возвращается сразу."));
        ImGui::Text(TR("Размер набора растений")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(210 * SC); ImGui::SliderInt("##rsc", &ui.randSetCount, 1, 10);
        ImGui::Checkbox(TR("Обязательно класть растение, дающее солнце"), &ui.randKeepSun);
        Hint(TR("Подсолнух (или солнце-гриб ночью). Снимите галочку — набор будет полностью случайным."));
        if (ImGui::Button(TR("Случайный набор растений и запустить бой"))) sendCmd(CMD_RANDOM_SET_AND_START);
        ImGui::SameLine(); if (ImGui::Button(TR("Только выдать набор сейчас"))) sendCmd(CMD_RANDOM_SET);
        Note(TR("Из главного меню: мод выбирает уровень из вкладки «Инструменты», вам останется нажать «В бой!» — набор подставится сам."));
        EndCard();
    }
    tabConveyor();
    if (Card("l4", TR("Игра: монеты, скорость, система"))) {
        ImGui::Checkbox(TR("Ценность монет"), &ui.coinValOn);
        Hint(TR("Множитель к деньгам, которые вы подбираете в бою: ×2 — серебряная монета даёт вдвое больше, ×0.5 — вдвое меньше. Работает в обе стороны."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.coinValOn); SpeedBar("##cv", &ui.coinVal, 0.1f, 10.f); ImGui::EndDisabled();
        ImGui::TextDisabled(TR("Денежные суммы округляются до десятков (в игре монета = 10)."));
        ImGui::Checkbox(TR("Игра идёт при свёрнутом окне / в меню мода"), &ui.bgRun);
        Hint(TR("Без этого игра ставится на паузу, когда окно теряет фокус (а при открытом меню фокус у меню)."));
        ImGui::Checkbox(TR("Скорость игры"), &ui.gameSpeedOn); ImGui::SameLine(COL2()); SpeedBar("##gs", &ui.gameSpeed, 0.25f, 5.f);
        Note(TR("Горячие клавиши (когда окно игры в фокусе): F6 — выдать солнце, F7 — убить всех зомби, F8 — скорость ×2 вкл/выкл. Tab — меню."));
        ImGui::Spacing();
        ImGui::TextWrapped(TR("Расширенный экран 16:10 без чёрных полос в эту сборку не входит: для него нужно переписывать геометрию игрового поля, а готовых адресов для Steam-версии 1.2.0.1096 я не нашёл, и проверить их без самого exe нельзя. Подробности и как это доделать — в README."));
        EndCard();
    }
}

static void convSetMask(unsigned long long m) { ui.convLo = (int)(unsigned)(m & 0xffffffffull); ui.convHi = (int)(unsigned)((m >> 32) & 0xffffull); }
static unsigned long long maskOf(std::initializer_list<int> l) { unsigned long long m = 0; for (int t : l) m |= 1ull << t; return m; }

static void tabConveyor() {
    if (Card("c1", TR("Конвейер"))) {
        Note(TR("Уровни, где семена приезжают по ленте (боулинг с орехами и др.). На обычных уровнях эти настройки ничего не меняют."));
        ImGui::Checkbox(TR("Скорость подачи семян"), &ui.convSpeedOn);
        Hint(TR("Больше 1 — семена приезжают на ленту чаще, меньше 1 — реже. Мод сначала наблюдает за счётчиком подачи несколько секунд и включается, только если счётчик ведёт себя как ожидается."));
        ImGui::SameLine(COL2()); ImGui::BeginDisabled(!ui.convSpeedOn); SpeedBar("##cvs", &ui.convSpeed, 0.2f, 6.f); ImGui::EndDisabled();
        ImGui::Checkbox(TR("Лента стоит (пауза подачи)"), &ui.convPause);
        Hint(TR("Новые семена не приезжают, пока галочка стоит. Снимите — подача продолжится с того же места."));
        ImGui::Checkbox(TR("Только выбранные растения на ленте"), &ui.convSetOn);
        Hint(TR("Каждое новое семя на ленте заменяется случайным из отмеченного списка. Если в списке пусто — настройка не работает. Учтите: на уровнях с особой механикой (боулинг) нужны именно те семена, которые задумала игра."));
        ImGui::BeginDisabled(!ui.convSetOn);
        ImGui::Text(TR("Выбор семени")); ImGui::SameLine(COL2()); ImGui::SetNextItemWidth(210 * SC);
        ImGui::SetNextWindowSizeConstraints(ImVec2(260 * SC, 0), ImVec2(FLT_MAX, FLT_MAX));
        if (ImGui::BeginCombo("##cvp", ui.convPick == 1 ? TR("По кругу") : TR("Случайно"))) {
            if (ImGui::Selectable(TR("Случайно"), ui.convPick == 0)) ui.convPick = 0;
            if (ImGui::Selectable(TR("По кругу (по порядку списка)"), ui.convPick == 1)) ui.convPick = 1;
            ImGui::EndCombo();
        }
        ImGui::SameLine(); ImGui::BeginDisabled(ui.convPick == 1); ImGui::Checkbox(TR("Без повторов подряд"), &ui.convNoRepeat); ImGui::EndDisabled();
        unsigned long long m = ui.convMask();
        if (ImGui::SmallButton(TR("Все"))) convSetMask((1ull << 48) - 1);
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Никого"))) convSetMask(0);
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Атакующие"))) convSetMask(maskOf({0,5,7,8,10,13,18,24,26,28,29,32,34,39,40,42,43,44}));
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Защитные"))) convSetMask(maskOf({3,21,23,30,36,37,46}));
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Взрывные"))) convSetMask(maskOf({2,4,14,15,17,20}));
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Солнечные"))) convSetMask(maskOf({1,9,41}));
        ImGui::BeginChild("##cvgrid", ImVec2(0, 200 * SC), ImGuiChildFlags_Borders);
        for (int i = 0; i < 48; i++) {
            bool on = (m >> i) & 1ull;
            char lab[96]; snprintf(lab, sizeof lab, "%s%s##cv%d", i >= 40 ? "★ " : "", tr(kPlantNames[i]), i);
            if (ImGui::Checkbox(lab, &on)) { m = on ? (m | (1ull << i)) : (m & ~(1ull << i)); convSetMask(m); }
            if (i % 3 != 2) ImGui::SameLine(((i % 3) + 1) * 290 * SC);
        }
        ImGui::EndChild();
        ImGui::EndDisabled();
        EndCard();
    }
}

static void levelLabel(int lvl, char* b, size_t n) { snprintf(b, n, "%d-%d", (lvl - 1) / 10 + 1, (lvl - 1) % 10 + 1); }

static unsigned long long g_plantSel = 0;      // выбранные растения (бит = тип семени, 48 = имитатор)
static unsigned             g_achSel   = 0;     // выбранные достижения
static const char* kAchNames[21] = {
    "Home Lawn Security", "Nobel Peas Prize", "Better Off Dead", "China Shop", "Spudow!", "Explodonator",
    "Morticulturalist", "Don't Pea in the Pool", "Roll Some Heads", "Grounded", "Zombologist", "Penny Pincher",
    "Sunny Days", "Popcorn Party", "Good Morning", "No Fungus Among Us", "Beyond the Grave", "Immortal",
    "Towering Wisdom", "Mustache Mode", "Disco is Undead"};
static const unsigned kAchAll = (1u << 21) - 1;
static void sendMasks() {
    S.achMask = (LONG)g_achSel; S.plantLo = (LONG)(unsigned)(g_plantSel & 0xffffffffull); S.plantHi = (LONG)(unsigned)(g_plantSel >> 32);
}
static void sendCmdSel(Cmd k) { sendMasks(); sendCmd(k); }

static void tabTools() {
    if (Card("g1", TR("Разблокировать"))) {
        ImGui::Checkbox(TR("Магазин"), &ui.ulStore); ImGui::SameLine(); ImGui::Checkbox(TR("Альманах"), &ui.ulAlmanac);
        ImGui::SameLine(); ImGui::Checkbox(TR("Мини-игры, головоломки, выживание"), &ui.ulModes);
        ImGui::SameLine(); ImGui::Checkbox(TR("Всё в магазине куплено"), &ui.ulBuyAll);
        Hint(TR("Магазин и альманах в игре открываются флагом «приключение пройдено» — вместе с ним открывается всё, что к этому флагу привязано. Резервная копия профиля сохраняется в папке PvZMod\\backup при первом запуске."));
        if (ImGui::Button(TR("Применить разблокировку"))) sendCmd(CMD_UNLOCK);
        EndCard();
    }
    if (Card("g2", TR("Запуск уровня"))) {
        char lab[16]; levelLabel(ui.startLevel, lab, sizeof lab);
        ImGui::SetNextItemWidth(120 * SC);
        if (ImGui::BeginCombo("##lvl", lab)) {
            for (int i = 1; i <= 50; i++) { char l[16]; levelLabel(i, l, sizeof l); if (ImGui::Selectable(l, ui.startLevel == i)) ui.startLevel = i; }
            ImGui::EndCombo();
        }
        ImGui::SameLine(); if (ImGui::Button(TR("Запустить выбранный"))) sendCmd(CMD_START);
        ImGui::SameLine(); if (ImGui::Button(TR("Случайный уровень"))) sendCmd(CMD_START_RANDOM);
        Note(TR("Работает из главного меню игры. Мод выставляет уровень в профиле и нажимает «Приключение»; если клик не попал — нажмите кнопку сами."));
        Note(TR("Внимание: пройденный уровень сдвигает прогресс профиля. Копия профиля лежит в PvZMod\\backup."));
        EndCard();
    }
    if (Card("g3", TR("Выдача денег и предметов сада"))) {
        ImGui::Text(TR("Деньги")); ImGui::SameLine(160 * SC); ImGui::SetNextItemWidth(150 * SC); ImGui::InputInt("##mg", &ui.moneyGive, 1000, 10000);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать##m"))) sendCmd(CMD_GIVE_MONEY);
        ImGui::Text(TR("Удобрение")); ImGui::SameLine(160 * SC); ImGui::SetNextItemWidth(150 * SC); ImGui::InputInt("##fg", &ui.fertGive);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать##f"))) sendCmd(CMD_GIVE_FERT);
        ImGui::Text(TR("Спрей от жуков")); ImGui::SameLine(160 * SC); ImGui::SetNextItemWidth(150 * SC); ImGui::InputInt("##bg", &ui.bugGive);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать##b"))) sendCmd(CMD_GIVE_BUG);
        ImGui::Text(TR("Шоколад")); ImGui::SameLine(160 * SC); ImGui::SetNextItemWidth(150 * SC); ImGui::InputInt("##cg", &ui.chocGive);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать##c"))) sendCmd(CMD_GIVE_CHOC);
        ImGui::Text(TR("Еда для дерева")); ImGui::SameLine(160 * SC); ImGui::SetNextItemWidth(150 * SC); ImGui::InputInt("##tg", &ui.treeGive);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать##t"))) sendCmd(CMD_GIVE_TREE);
        EndCard();
    }
    if (Card("g4", TR("Выдача растений"))) {
        ImGui::TextDisabled(TR("Отметьте одно, несколько или все растения:"));
        ImGui::BeginChild("##plgrid", ImVec2(0, 190 * SC), ImGuiChildFlags_Borders);
        for (int i = 0; i < 49; i++) {
            bool on = (g_plantSel >> i) & 1ull;
            char lab[96]; snprintf(lab, sizeof lab, "%s%s##pl%d", i >= 40 ? "★ " : "", i < 48 ? tr(kPlantNames[i]) : TR("Имитатор"), i);
            if (ImGui::Checkbox(lab, &on)) g_plantSel = on ? (g_plantSel | (1ull << i)) : (g_plantSel & ~(1ull << i));
            if (i % 3 != 2 && i != 48) ImGui::SameLine(((i % 3) + 1) * 290 * SC);
        }
        ImGui::EndChild();
        if (ImGui::SmallButton(TR("Выбрать все"))) g_plantSel = (1ull << 49) - 1;
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Снять выбор"))) g_plantSel = 0;
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Только премиум ★"))) g_plantSel = ((1ull << 49) - 1) & ~((1ull << 40) - 1);
        if (ImGui::Button(TR("Положить в слоты боя"))) sendCmdSel(CMD_PLANTS_SLOTS);
        Hint(TR("В бою кладёт выбранные растения в слоты семян (первые N слотов), любые из 48 — независимо от того, открыты ли они. Нужен начавшийся бой."));
        ImGui::SameLine(); if (ImGui::Button(TR("Открыть премиум ★ навсегда"))) sendCmdSel(CMD_PLANTS_PERMA);
        Hint(TR("Премиум-растения (★) игра открывает покупкой в магазине — мод ставит флаг покупки только для отмеченных. Бесплатно и навсегда в этом профиле."));
        ImGui::SameLine(); if (ImGui::Button(TR("Открыть все обычные"))) sendCmd(CMD_PLANTS_ALLBASE);
        Hint(TR("Обычные растения игра открывает строго по порядку прохождения приключения, поэтому поштучно их открыть нельзя. Эта кнопка открывает все сразу (флаг «приключение пройдено», как в «Разблокировать»). Поштучно любое растение можно выдать кнопкой «Положить в слоты боя»."));
        EndCard();
    }
    if (Card("g5", TR("Достижения"))) {
        Note(TR("Достижения профиля игры (список — «Достижения» в главном меню). Steam-достижения не затрагиваются."));
        for (int i = 0; i < 21; i++) {
            bool on = (g_achSel >> i) & 1u;
            char lab[64]; snprintf(lab, sizeof lab, "%s##ac%d", kAchNames[i], i);
            if (ImGui::Checkbox(lab, &on)) g_achSel = on ? (g_achSel | (1u << i)) : (g_achSel & ~(1u << i));
            if (i % 3 != 2 && i != 20) ImGui::SameLine(((i % 3) + 1) * 290 * SC);
        }
        if (ImGui::SmallButton(TR("Выбрать все"))) g_achSel = kAchAll;
        ImGui::SameLine(); if (ImGui::SmallButton(TR("Снять выбор"))) g_achSel = 0;
        if (ImGui::Button(TR("Выдать отмеченные"))) sendCmdSel(CMD_ACH_GIVE);
        ImGui::SameLine(); if (ImGui::Button(TR("Выдать все 21"))) { g_achSel = kAchAll; sendCmdSel(CMD_ACH_GIVE); }
        ImGui::SameLine(); if (ImGui::Button(TR("Забрать отмеченные"))) sendCmdSel(CMD_ACH_REVOKE);
        Note(TR("Выданные достижения игра покажет в окне наград и сохранит вместе с профилем при выходе в меню или из игры."));
        EndCard();
    }
}

static void buildRow(int i, int frozen, const RunState& r, const char* curPlayer) {
    ImGui::PushID(i);
    bool running = r.active && !r.done;
    bool here = curPlayer[0] && buildByProfile(curPlayer) == i;
    ImGui::BeginChild("##b", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(running ? ImVec4(1.f, 0.8f, 0.3f, 1) : (r.done ? kAcc : ImVec4(0.9f, 0.93f, 0.95f, 1)), "%s", tr(kBuilds[i].name));
    ImGui::SameLine(); ImGui::TextDisabled(TR("  профиль: «%s»"), kBuilds[i].profile);
    if (frozen == i) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1), TR("  ● идёт, мод заморожен")); }
    else if (r.done) { ImGui::SameLine(); ImGui::TextColored(kAcc, TR("  ✓ пройдена")); }
    else if (here && !running) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.6f, 0.85f, 1.f, 1), TR("  выбран в игре")); }
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); ImGui::TextWrapped("%s", tr(kBuilds[i].desc)); ImGui::PopStyleColor();
    if (r.active) {
        char ov[128]; snprintf(ov, sizeof ov, TR("%d%%  ·  %d:%02d:%02d в боях  ·  игрок «%s»"), r.pct, r.secs / 3600, r.secs / 60 % 60, r.secs % 60, r.player[0] ? r.player : "?");
        ImGui::ProgressBar(r.pct / 100.f, ImVec2(500 * SC, 0), ov);
        ImGui::Text(TR("Победы: %d  ·  Поражения: %d  ·  Рестарты: %d"), r.wins, r.losses, r.restarts);
    } else {
        ImGui::TextDisabled(TR("Не начата — создайте игрока «%s» и выберите его в игре"), kBuilds[i].profile);
    }
    ImGui::EndChild();
    ImGui::PopID();
}

static void tabBuilds(int frozen) {
    RunState rs[kMaxRuns]; char cur[sizeof S.curPlayer];
    EnterCriticalSection(&S.lock); for (int i = 0; i < kMaxRuns; i++) rs[i] = S.runs[i]; memcpy(cur, S.curPlayer, sizeof cur); LeaveCriticalSection(&S.lock);
    cur[sizeof cur - 1] = 0;

    ImGui::BeginDisabled(frozen >= 0);
    if (Card("b0", TR("Сброс до обычной игры"))) {
        if (ImGui::Button(TR("Сбросить все настройки до ванильных"))) { presetVanilla(ui); pushCfg(); ModSay(TR("Все настройки сброшены — игра как в оригинале.")); }
        ImGui::SameLine(); ImGui::TextDisabled(TR("без сборки, просто всё как в оригинале"));
        EndCard();
    }
    ImGui::EndDisabled();

    if (Card("b1", TR("Сборки TBG"))) {
        ImGui::TextWrapped(TR("Сборка — это набор настроек на всё приключение. У каждой есть свой профиль игрока с точным именем. Создайте его в игре («Сменить игрока» → «Новый игрок») и выберите — как только мод увидит игрока с таким именем и без прогресса, сборка начнётся сама, а мод заморозится: действуют только настройки сборки."));
        Note(TR("Заморозка снимается, когда приключение пройдено или когда вы выбираете в игре другого игрока. Чтобы пройти сборку заново, удалите игрока и создайте нового с тем же именем. Прогресс — по уровням приключения (50 уровней)."));
        char who[96]; snprintf(who, sizeof who, TR("Сейчас в игре выбран игрок: %s"), cur[0] ? cur : "—");
        ImGui::TextDisabled("%s", who);
        ImGui::Spacing();
        ImGui::TextColored(kAcc, TR("Сложности"));
        for (int i = 0; i < kTierCount; i++) buildRow(i, frozen, rs[i], cur);
        ImGui::Spacing();
        ImGui::TextColored(kAcc, TR("Особые сборки"));
        for (int i = kTierCount; i < kBuildCount; i++) buildRow(i, frozen, rs[i], cur);
        EndCard();
    }
    ImGui::BeginDisabled(frozen >= 0);
    if (Card("f1", TR("Мои конфигурации"))) {
        ImGui::SetNextItemWidth(260 * SC); ImGui::InputText("##pn", g_pname, sizeof g_pname);
        ImGui::SameLine();
        if (ImGui::Button(TR("Сохранить"))) {
            std::string n = safeName(g_pname);
            if (!n.empty()) { pushCfg(); writeFile(g_dataDir + L"\\profiles\\" + W(n) + L".ini", cfgToIni(ui)); refreshProfiles(); ModSay(TR("Конфигурация сохранена.")); }
        }
        ImGui::SameLine(); if (ImGui::Button(TR("Обновить список"))) refreshProfiles();
        ImGui::Spacing();
        std::string del;
        for (auto& n : g_profiles) {
            ImGui::PushID(n.c_str());
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(n.c_str());
            ImGui::SameLine(340 * SC);
            if (ImGui::Button(TR("Загрузить"))) {
                std::string t = readFile(g_dataDir + L"\\profiles\\" + W(n) + L".ini");
                if (t.empty()) ModSay(TR("Не удалось прочитать файл конфигурации."));
                else { Cfg fresh; cfgFromIni(fresh, t); ui = fresh; pushCfg(); ModSay(TR("Конфигурация загружена.")); }     // поля, которых нет в файле, берутся по умолчанию
            }
            ImGui::SameLine(); if (ImGui::Button(TR("Удалить"))) del = n;
            ImGui::PopID();
        }
        if (!del.empty()) { DeleteFileW((g_dataDir + L"\\profiles\\" + W(del) + L".ini").c_str()); refreshProfiles(); }
        if (g_profiles.empty()) ImGui::TextDisabled(TR("Сохранённых конфигураций пока нет."));
        Note(TR("Текущие настройки автоматически сохраняются и подхватываются при следующем запуске."));
        EndCard();
    }
    ImGui::EndDisabled();
}

static void tabSettings() {
    static int pct = 0; if (pct == 0) pct = (int)lroundf(P.scale * 100.f);
    if (Card("s0", "Язык / Language")) {                                          // название намеренно на двух языках
        ImGui::Text(TR("Язык меню")); ImGui::SameLine(COL2());
        const char* names[3] = {"Русский", "English", nullptr};
        for (int i = 0; i < 2; i++) {
            bool sel = g_lang == i;
            if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.31f, 0.62f, 0.20f, 1));
            char b[24]; snprintf(b, sizeof b, "%s##lg%d", names[i], i);
            if (ImGui::Button(b)) { P.lang = i; applyLang(P); g_prefsDirty = true; }
            if (sel) ImGui::PopStyleColor();
            ImGui::SameLine(0, 4 * SC);
        }
        ImGui::NewLine();
        Note(TR("Переключается сразу и запоминается в ui.ini. Если язык не выбирали, меню берёт язык Windows. Имена растений и зомби — как в английской версии игры."));
        EndCard();
    }
    if (Card("s1", TR("Размер и вид окна"))) {
        ImGui::Text(TR("Масштаб интерфейса")); ImGui::SameLine(COL2());
        ImGui::SetNextItemWidth(220 * SC); ImGui::SliderInt("##sc", &pct, 75, 300, "%d%%");
        if (ImGui::IsItemDeactivatedAfterEdit()) g_scaleWanted = pct / 100.f;
        ImGui::SameLine(); ImGui::TextDisabled(TR("применится, когда отпустите"));
        ImGui::Dummy(ImVec2(0, 0)); ImGui::SameLine(COL2());
        static const int presets[] = {100, 125, 150, 175, 200, 250};
        for (int v : presets) {
            char b[16]; snprintf(b, sizeof b, "%d%%##sp%d", v, v);
            if (ImGui::Button(b)) { pct = v; g_scaleWanted = v / 100.f; }
            ImGui::SameLine(0, 4 * SC);
        }
        ImGui::NewLine();
        Note(TR("Масштаб считается поверх масштаба Windows: если кнопки мелкие, поставьте 150–200%%. Размер окна можно тянуть за край, а кнопка «Во весь экран» вверху растягивает его на весь монитор."));
        ImGui::Spacing();
        ImGui::Text(TR("Прозрачность окна")); ImGui::SameLine(COL2());
        ImGui::SetNextItemWidth(220 * SC);
        if (ImGui::SliderInt("##op", &P.opacity, 40, 100, "%d%%")) { prefsSanitize(P); winApplyLook(); g_prefsDirty = true; }
        ImGui::Text(TR("Окно поверх игры")); ImGui::SameLine(COL2());
        if (ImGui::Checkbox("##top", &P.onTop)) { winApplyLook(); g_prefsDirty = true; }
        ImGui::SameLine(); ImGui::TextDisabled(TR("выключите, чтобы окно можно было спрятать за игру"));
        ImGui::Dummy(ImVec2(0, 0));
        if (ImGui::Button(g_full ? TR("Вернуть оконный режим") : TR("Развернуть на весь экран"))) winToggleFull();
        EndCard();
    }
    if (Card("s2", TR("Поля ввода"))) {
        ImGui::Text(TR("Шаг кнопок «−» и «+»")); ImGui::SameLine(COL2());
        for (int i = 0; i < kStepCount; i++) {
            char b[16]; snprintf(b, sizeof b, "%g##st%d", kSteps[i], i);
            bool sel = fabsf(P.step - kSteps[i]) < 0.001f;
            if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.31f, 0.62f, 0.20f, 1));
            if (ImGui::Button(b)) { P.step = kSteps[i]; g_prefsDirty = true; }
            if (sel) ImGui::PopStyleColor();
            ImGui::SameLine(0, 4 * SC);
        }
        ImGui::NewLine();
        Note(TR("Множители меняются кнопками на выбранный шаг (по умолчанию 0.5: ×1 → ×1.5 → ×2). У процентов шаг в 10 раз больше (0.5 → 5%%). Число можно и просто набрать в поле справа от ползунка."));
        EndCard();
    }
    if (Card("s3", TR("Клавиши"))) {
        ImGui::Text(TR("Открыть и закрыть меню")); ImGui::SameLine(COL2());
        ImGui::SetNextItemWidth(160 * SC);
        if (ImGui::BeginCombo("##key", tr(kKeyNames[P.key]))) {
            for (int i = 0; i < kKeyCount; i++) if (ImGui::Selectable(tr(kKeyNames[i]), i == P.key)) { P.key = i; g_prefsDirty = true; }
            ImGui::EndCombo();
        }
        Note(TR("Остальные клавиши: F6 — выдать солнце, F7 — убрать зомби, F8 — скорость ×2, Esc — закрыть меню, F11 — во весь экран."));
        EndCard();
    }
    if (Card("s4", TR("О моде"))) {
        ImGui::Text(TR("Версия %s"), TBG_VERSION);
        if (ImGui::Button(TR("Открыть папку с настройками"))) winOpenDataDir();
        ImGui::SameLine(); if (ImGui::Button(TR("Сбросить настройки мода"))) { P = UiPrefs(); pct = (int)lroundf(P.scale * 100.f); g_scaleWanted = P.scale; g_prefsDirty = true; applyLang(P); winApplyLook(); ModSay(TR("Настройки интерфейса сброшены.")); }
        Note(TR("Язык, масштаб, прозрачность, шаг кнопок, клавиша и положение окна хранятся в файле ui.ini и не входят в профили и сборки."));
        EndCard();
    }
}

// ---------------------------------------------------------------- отрисовка кадра
static void drawUi() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // заголовок (перетаскивание окна)
    ImGui::TextColored(kAcc, "PvZ TBG MOD"); ImGui::SameLine(); ImGui::TextDisabled(TR("v%s · Plants vs. Zombies GOTY · %s — закрыть"), TBG_VERSION, tr(kKeyNames[P.key]));
    const int fzNow = (int)S.frozenBuild;
    Cfg shown = fzNow >= 0 ? buildCfg(fzNow) : ui;                 // что реально действует: настройки сборки при заморозке, иначе ваши
    int activeTotal = cfgActiveTotal(shown);
    ImGui::SameLine(); ImGui::TextColored(activeTotal ? kAcc : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), TR("  ·  включено настроек: %d"), activeTotal);
    const char* fullLbl = g_full ? TR("Оконный режим") : TR("Во весь экран");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * SC, 4 * SC));
    float xW = ImGui::CalcTextSize("X").x + 24 * SC, fW = ImGui::CalcTextSize(fullLbl).x + 24 * SC;
    ImVec2 tp = ImGui::GetWindowPos(); float titleH = ImGui::GetFrameHeight() + 8 * SC;
    float rightEdge = io.DisplaySize.x - ImGui::GetStyle().WindowPadding.x;
    if (ImGui::IsMouseClicked(0) && !g_full && ImGui::GetMousePos().y < tp.y + titleH && ImGui::GetMousePos().x < tp.x + rightEdge - xW - fW - 24 * SC) {
        ReleaseCapture(); SendMessageW(g_menu, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
    ImGui::SameLine(rightEdge - xW - fW - 8 * SC);
    if (ImGui::Button(fullLbl)) winToggleFull();
    ImGui::SameLine(rightEdge - xW);
    if (ImGui::Button("X")) { g_visible = false; ShowWindow(g_menu, SW_HIDE); }
    ImGui::PopStyleVar();
    ImGui::Separator();

    float sideW = 190 * SC;
    ImGui::BeginChild("##side", ImVec2(sideW, -ImGui::GetFrameHeightWithSpacing() * 1.6f), ImGuiChildFlags_None);
    static const char* tabs[] = {"Растения", "Зомби", "Уровень", "Инструменты", "Сборки TBG", "Настройки мода"};
    for (int i = 0; i < 6; i++) {
        bool sel = g_tab == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.31f, 0.62f, 0.20f, 1));
        if (ImGui::Button(tr(tabs[i]), ImVec2(-1, 46 * SC))) { g_tab = i; if (i == 4) refreshProfiles(); }
        if (sel) ImGui::PopStyleColor();
        if (i < GRP_COUNT) {                                         // значок «сколько настроек включено» на вкладке
            int n = cfgActiveCount(shown, i);
            if (n > 0) {
                char b[16]; snprintf(b, sizeof b, "%d", n);
                ImVec2 mx = ImGui::GetItemRectMax(), mn = ImGui::GetItemRectMin(), ts = ImGui::CalcTextSize(b);
                float r = (ts.x > ts.y ? ts.x : ts.y) * 0.5f + 5 * SC; ImVec2 ctr(mx.x - r - 8 * SC, (mn.y + mx.y) * 0.5f);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddCircleFilled(ctr, r, ImGui::GetColorU32(sel ? ImVec4(0.07f, 0.09f, 0.11f, 1) : ImVec4(0.31f, 0.62f, 0.20f, 1)));
                dl->AddText(ImVec2(ctr.x - ts.x * 0.5f, ctr.y - ts.y * 0.5f), ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), b);
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##content", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.6f), ImGuiChildFlags_None);
    int fz = (int)S.frozenBuild;
    if (fz >= 0) {                                   // мод заморожен сборкой: показываем её настройки, менять нельзя
        RunState r; EnterCriticalSection(&S.lock); r = S.runs[fz]; LeaveCriticalSection(&S.lock);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.8f, 0.3f, 1));
        ImGui::TextWrapped(TR("Мод заморожен сборкой «%s» — %d%%. Настройки ниже включены сборкой и не меняются до конца приключения."), tr(kBuilds[fz].name), r.pct);
        ImGui::PopStyleColor();
        ImGui::Separator();
    }
    Cfg savedCfg = ui;
    bool lock = fz >= 0 && g_tab != 4 && g_tab != 5;
    if (fz < 0 && g_tab < GRP_COUNT) {                               // строка вкладки: сколько включено и сброс только этой вкладки
        int n = cfgActiveCount(ui, g_tab);
        if (n > 0) ImGui::TextColored(kAcc, TR("Включено на этой вкладке: %d"), n); else ImGui::TextDisabled(TR("На этой вкладке всё как в оригинальной игре"));
        ImGui::SameLine(); ImGui::BeginDisabled(!cfgGroupChanged(ui, g_tab));
        if (ImGui::SmallButton(TR("Сбросить вкладку"))) { cfgResetGroup(ui, g_tab); pushCfg(); ModSay(TR("Настройки вкладки сброшены к оригинальным.")); }
        ImGui::EndDisabled();
        ImGui::Spacing();
    }
    if (lock) { ui = buildCfg(fz); ImGui::BeginDisabled(); }
    switch (g_tab) { case 0: tabPlants(); break; case 1: tabZombies(); break; case 2: tabLevel(); break;
                     case 3: tabTools(); break; case 5: tabSettings(); break; default: tabBuilds(fz); }
    if (lock) { ImGui::EndDisabled(); ui = savedCfg; }
    ImGui::EndChild();

    // статус-строка
    ImGui::Separator();
    if (!S.versionOk) ImGui::TextColored(ImVec4(1, 0.45f, 0.35f, 1), TR("Версия игры не поддерживается"));
    else if (S.hacksBad) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), TR("Часть патчей отключена (не совпали байты): %d"), (int)S.hacksBad);
    else ImGui::TextColored(kAcc, TR("Подключено"));
    ImGui::SameLine();
    if (S.ui >= 2) ImGui::TextDisabled(TR("  |  Бой: волна %d/%d · солнце %d"), (int)S.wave, (int)S.numWaves, (int)S.sun);
    else ImGui::TextDisabled(TR("  |  Главное меню"));
    char m[sizeof S.msg]; EnterCriticalSection(&S.lock); memcpy(m, S.msg, sizeof m); LeaveCriticalSection(&S.lock);
    ImGui::SameLine(); ImGui::TextDisabled("  |  %s", m);
    ImGui::End();
}

#ifndef PVZ_SHOT
// ---------------------------------------------------------------- DX11 и окно
static void createRtv() {
    ID3D11Texture2D* bb = nullptr;
    g_sc->GetBuffer(0, IID_PPV_ARGS(&bb));
    if (bb) { g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv); bb->Release(); }
}
static bool createDevice(HWND hw) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = hw; sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl; const D3D_FEATURE_LEVEL lv[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, lv, 2, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &fl, &g_ctx);
    if (FAILED(hr)) hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, lv, 2, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &fl, &g_ctx);
    if (FAILED(hr)) return false;
    createRtv(); return true;
}
static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return true;
    switch (m) {
        case WM_SIZE:
            if (g_dev && w != SIZE_MINIMIZED) {
                if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
                g_sc->ResizeBuffers(0, LOWORD(l), HIWORD(l), DXGI_FORMAT_UNKNOWN, 0); createRtv();
            }
            return 0;
        case WM_CLOSE: g_visible = false; ShowWindow(h, SW_HIDE); return 0;     // закрытие только прячет меню
        case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break;
        case WM_KEYDOWN: if (w == VK_ESCAPE) { g_visible = false; ShowWindow(h, SW_HIDE); return 0; } break;
    }
    return DefWindowProcW(h, m, w, l);
}

static RECT g_restore = {0, 0, 0, 0};
static void winApplyLook() {
    if (!g_menu) return;
    LONG ex = GetWindowLongW(g_menu, GWL_EXSTYLE);
    if (P.opacity < 100) { SetWindowLongW(g_menu, GWL_EXSTYLE, ex | WS_EX_LAYERED); SetLayeredWindowAttributes(g_menu, 0, (BYTE)(P.opacity * 255 / 100), LWA_ALPHA); }
    else if (ex & WS_EX_LAYERED) SetWindowLongW(g_menu, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
    SetWindowPos(g_menu, P.onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
static void winToggleFull() {
    if (!g_menu) return;
    HWND z = P.onTop ? HWND_TOPMOST : HWND_NOTOPMOST;
    if (!g_full) {
        GetWindowRect(g_menu, &g_restore);
        MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(MonitorFromWindow(g_menu, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowPos(g_menu, z, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOACTIVATE);
        g_full = true;
    } else {
        SetWindowPos(g_menu, z, g_restore.left, g_restore.top, g_restore.right - g_restore.left, g_restore.bottom - g_restore.top, SWP_NOACTIVATE);
        g_full = false;
    }
}
static void winOpenDataDir() { ShellExecuteW(nullptr, L"open", g_dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
static const int kKeyVk[] = {VK_TAB, VK_F1, VK_F9, VK_INSERT, VK_HOME, VK_OEM_3};

static void imguiInit() {
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImFont* font = nullptr;
    for (const char* p : {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf", "C:\\Windows\\Fonts\\tahoma.ttf"})
        if (!font && GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) font = io.Fonts->AddFontFromFileTTF(p, 17.f * SC, nullptr, io.Fonts->GetGlyphRangesCyrillic());
    if (!font) io.Fonts->AddFontDefault();
    applyStyle();
    ImGui_ImplWin32_Init(g_menu); ImGui_ImplDX11_Init(g_dev, g_ctx);
}
static void imguiShutdown() { ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); }

static HWND findGame() {
    return findOwnGameWindow();
}

static DWORD WINAPI uiThread(LPVOID) {
    typedef BOOL (WINAPI* SetCtx)(HANDLE);
    typedef UINT (WINAPI* GetDpi)(HWND);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (auto f = (SetCtx)GetProcAddress(u32, "SetThreadDpiAwarenessContext")) f((HANDLE)-4);   // per-monitor v2

    HMODULE selfMod = nullptr;                                   // иконка лежит в ресурсах самой DLL (id 1)
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&UiStart, &selfMod);
    HICON icoBig = selfMod ? LoadIconW(selfMod, MAKEINTRESOURCEW(1)) : nullptr;
    HICON icoSmall = selfMod ? (HICON)LoadImageW(selfMod, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0) : nullptr;
    WNDCLASSEXW wc = {sizeof wc, CS_CLASSDC, wndProc, 0, 0, GetModuleHandleW(nullptr), icoBig, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"PvZModMenu", icoSmall};
    RegisterClassExW(&wc);
    { std::string t = readFile(g_dataDir + L"\\ui.ini"); if (!t.empty()) prefsFromIni(P, t); }
    applyLang(P);
    if (!strcmp(g_pname, "Мой профиль")) snprintf(g_pname, sizeof g_pname, "%s", TR("Мой профиль"));     // имя для сохранения конфигурации по умолчанию
    HDC dc = GetDC(nullptr); int dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc);
    g_dpiSC = std::max(1.f, dpi / 96.f); SC = g_dpiSC * P.scale;
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int W0 = P.w > 0 ? P.w : (int)(1120 * SC), H0 = P.h > 0 ? P.h : (int)(780 * SC);
    W0 = std::max(420, std::min<int>(W0, wa.right - wa.left)); H0 = std::max(320, std::min<int>(H0, wa.bottom - wa.top));
    int X0 = wa.left + (wa.right - wa.left - W0) / 2, Y0 = wa.top + (wa.bottom - wa.top - H0) / 2;
    if (P.x > -10000 && P.y > -10000) {                               // прошлое положение — только если окно целиком видно хотя бы наполовину
        int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN), vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (P.x + W0 / 2 > vx && P.x + W0 / 2 < vx + vw && P.y + 40 > vy && P.y + 40 < vy + vh) { X0 = P.x; Y0 = P.y; }
    }
    g_menu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"PvZModMenu", L"PvZ TBG Mod", WS_POPUP | WS_THICKFRAME, X0, Y0, W0, H0,
                             nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_menu || !createDevice(g_menu)) { ModSay(TR("Не удалось создать окно меню (DX11).")); return 1; }
    if (auto gd = (GetDpi)GetProcAddress(u32, "GetDpiForWindow")) { g_dpiSC = std::max(1.f, gd(g_menu) / 96.f); SC = g_dpiSC * P.scale; }
    winApplyLook();
    imguiInit();

    EnterCriticalSection(&S.lock); ui = S.cfg; LeaveCriticalSection(&S.lock);
    refreshProfiles();

    LONG runSaved = S.runSeq; bool prevTab = false, running = true; DWORD lastSave = GetTickCount(); std::string lastSaved;
    Cfg prev = ui;
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); if (msg.message == WM_QUIT) running = false; }

        bool down = (GetAsyncKeyState(kKeyVk[P.key]) & 0x8000) != 0;
        if (down && !prevTab) {
            HWND fg = GetForegroundWindow(); HWND game = findGame();
            bool typing = g_visible && ImGui::GetIO().WantTextInput;
            if (!typing && (fg == game || fg == g_menu)) {
                g_visible = !g_visible;
                if (g_visible) { ShowWindow(g_menu, SW_SHOW); SetForegroundWindow(g_menu); }
                else { ShowWindow(g_menu, SW_HIDE); if (game) SetForegroundWindow(game); }
            }
        }
        prevTab = down;

        {   // горячие клавиши (только когда окно игры/меню в фокусе): F6 — солнце, F7 — убить зомби, F8 — скорость ×2
            static bool hk[3] = {false, false, false}; static const int vk[3] = {VK_F6, VK_F7, VK_F8};
            HWND f = GetForegroundWindow(); DWORD fpid = 0; if (f) GetWindowThreadProcessId(f, &fpid);
            bool ours = fpid == GetCurrentProcessId() && !(g_visible && ImGui::GetIO().WantTextInput);
            for (int i = 0; i < 3; i++) {
                bool d = ours && (GetAsyncKeyState(vk[i]) & 0x8000) != 0;
                if (d && !hk[i]) {
                    if (i == 0) sendCmd(CMD_GIVE_SUN);
                    else if (i == 1) sendCmd(CMD_KILL_ZOMBIES);
                    else { ui.gameSpeedOn = !ui.gameSpeedOn; if (ui.gameSpeedOn) ui.gameSpeed = 2.f; pushCfg(); ModSay(ui.gameSpeedOn ? TR("Скорость игры ×2 (F8).") : TR("Скорость игры обычная (F8).")); }
                }
                hk[i] = d;
            }
        }

        {   // F11 — меню на весь экран и обратно (когда меню в фокусе)
            static bool f11 = false; bool d = g_visible && GetForegroundWindow() == g_menu && (GetAsyncKeyState(VK_F11) & 0x8000) != 0;
            if (d && !f11) winToggleFull(); f11 = d;
        }
        if (g_visible && !g_full && !IsIconic(g_menu)) {     // запоминаем положение и размер окна
            RECT r; GetWindowRect(g_menu, &r);
            if (r.left != P.x || r.top != P.y || r.right - r.left != P.w || r.bottom - r.top != P.h) { P.x = r.left; P.y = r.top; P.w = r.right - r.left; P.h = r.bottom - r.top; g_prefsDirty = true; }
        }

        if (S.runSeq != runSaved) {                      // прохождения сборок: сохраняем даже при закрытом меню
            runSaved = S.runSeq;
            RunState tmp[kMaxRuns]; EnterCriticalSection(&S.lock); for (int i = 0; i < kMaxRuns; i++) tmp[i] = S.runs[i]; LeaveCriticalSection(&S.lock);
            writeFile(g_dataDir + L"\\runs.ini", runsToIni(tmp));
        }
        if (GetTickCount() - lastSave > 1500) {          // автосохранение last.ini
            lastSave = GetTickCount();
            std::string t = cfgToIni(ui);
            if (t != lastSaved) { writeFile(g_dataDir + L"\\last.ini", t); lastSaved = t; }
            if (g_prefsDirty) { g_prefsDirty = false; prefsSanitize(P); writeFile(g_dataDir + L"\\ui.ini", prefsToIni(P)); }
        }
        if (!g_visible) { Sleep(25); continue; }

        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        drawUi();
        ImGui::Render();
        const float clear[4] = {0.067f, 0.086f, 0.110f, 1.f};
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr); g_ctx->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_sc->Present(1, 0);

        if (memcmp(&ui, &prev, sizeof(Cfg)) != 0) { pushCfg(); prev = ui; }
        if (g_scaleWanted > 0.f) {                       // новый масштаб: пересоздаём ImGui (шрифт и размеры считаются от SC)
            P.scale = g_scaleWanted; g_scaleWanted = 0.f; prefsSanitize(P); g_prefsDirty = true;
            if (fabsf(SC - g_dpiSC * P.scale) > 0.001f) { imguiShutdown(); SC = g_dpiSC * P.scale; imguiInit(); }
        }
    }
    if (g_prefsDirty) writeFile(g_dataDir + L"\\ui.ini", prefsToIni(P));
    imguiShutdown();
    return 0;
}

void UiStart() { CreateThread(nullptr, 0, uiThread, nullptr, 0, nullptr); }
#else
static void winToggleFull() {}
static void winApplyLook() {}
static void winOpenDataDir() {}
#endif   // PVZ_SHOT
