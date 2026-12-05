#!/usr/bin/env python3
"""Проверка перевода: каждая русская строка в исходниках должна быть в src/lang_en.inc, перевод — без кириллицы
и с теми же спецификаторами printf (%d, %s, %%...) и тем же числом переводов строки.

  python scripts/check_lang.py
"""
import os, re, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CYR = re.compile("[а-яА-ЯёЁ]")
FILES = ["src/ui.cpp", "src/mod.cpp", "src/cfg.h", "src/shared.h"]
ALLOWED = {"Язык / Language", "Русский", "Мой профиль", "# PvZ TBG Mod: прохождения сборок\\n"}   # не переводятся (или проверяются отдельно)


def literals(src):
    """группы соседних строковых литералов вне комментариев: [(строка_в_файле, текст_между_кавычками)]"""
    i, n, toks = 0, len(src), []
    while i < n:
        if src.startswith("//", i):
            j = src.find("\n", i); i = n if j < 0 else j; continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2); i = n if j < 0 else j + 2; continue
        c = src[i]
        if c == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == "\\" else 1
            i = j + 1; continue
        if c == '"':
            j = i + 1
            while src[j] != '"':
                j += 2 if src[j] == "\\" else 1
            toks.append((i, j + 1, src[i + 1:j], i > 0 and src[i - 1] in "LR")); i = j + 1; continue
        i += 1
    groups = []
    for t in toks:
        if groups and not t[3] and not groups[-1][3] and src[groups[-1][1]:t[0]].strip() == "":
            g = groups[-1]; groups[-1] = (g[0], t[1], g[2] + t[2], False)
        else:
            groups.append(t)
    return [(src.count("\n", 0, g[0]) + 1, g[2]) for g in groups]


def specs(s):
    return sorted(re.findall(r"%[-+#0]*\d*(?:\.\d+)?[a-zA-Z%]", s)) + ["\\n"] * s.count("\\n")


def main():
    inc = open(os.path.join(ROOT, "src", "lang_en.inc"), encoding="utf-8").read()
    lits = [t for _, t in literals(inc)]
    table = dict(zip(lits[0::2], lits[1::2]))
    bad = 0
    for k, v in table.items():
        if CYR.search(v): print("перевод с кириллицей:", k[:60]); bad += 1
        if not v.strip(): print("пустой перевод:", k[:60]); bad += 1
        if specs(k) != specs(v): print("не совпадают %-спецификаторы или \\n:", k[:60], "|", v[:60]); bad += 1
    used = set()
    for f in FILES:
        src = open(os.path.join(ROOT, f), encoding="utf-8").read()
        for line, raw in literals(src):
            if not CYR.search(raw): continue
            key = raw.split("##")[0]; used.add(key)
            if key not in table and key not in ALLOWED:
                print("нет перевода: %s:%d  %s" % (f, line, key[:70])); bad += 1
    for k in table:
        if k not in used: print("лишний ключ словаря (в коде не встречается):", k[:70])
    print("словарь: %d строк, проблем: %d" % (len(table), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
