// Язык интерфейса: русский (исходный) и английский. Все видимые пользователю строки в коде написаны по-русски
// и обёрнуты в TR("..."); при английском языке TR берёт перевод из lang_en.inc, иначе возвращает строку как есть.
// Суффикс ImGui «##id» отделяется и сохраняется: "Текст##id" -> "Text##id".
#pragma once
#include <string>
#include <unordered_map>
#include <cstring>

enum { LANG_RU = 0, LANG_EN = 1 };
inline volatile int g_lang = LANG_RU;                 // выбранный язык (пишет меню, читают меню и поток игры)

struct LangPair { const char* ru; const char* en; };
inline const std::unordered_map<std::string, const char*>& langMap() {
    static const LangPair kTable[] = {
#include "lang_en.inc"
    };
    static const std::unordered_map<std::string, const char*> m = [] {
        std::unordered_map<std::string, const char*> r;
        for (const LangPair& p : kTable) r[p.ru] = p.en;
        return r;
    }();
    return m;
}
inline int langPairCount() { return (int)langMap().size(); }

// Перевод строки; незнакомая строка возвращается без изменений.
inline const char* tr(const char* ru) {
    if (g_lang != LANG_EN || !ru || !*ru) return ru;
    const auto& m = langMap();
    const char* h = strstr(ru, "##");
    if (!h) { auto it = m.find(ru); return it == m.end() ? ru : it->second; }
    auto it = m.find(std::string(ru, (size_t)(h - ru)));
    if (it == m.end()) return ru;
    static thread_local std::string ring[64]; static thread_local unsigned pos = 0;
    std::string& s = ring[pos++ & 63]; s = it->second; s += h;
    return s.c_str();
}
#define TR(s) tr(s)

// Язык по умолчанию: русский, если Windows на русском, иначе английский (задаётся при запуске меню).
