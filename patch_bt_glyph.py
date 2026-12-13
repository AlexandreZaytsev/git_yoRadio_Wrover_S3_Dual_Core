# -*- coding: utf-8 -*-
# 12.12.2026, Алиса AI: глиф BT (\177) в слот 0x7F — v3
# Ищет ВСЕ glcdfont.c в проекте, включая .pio\libdeps (именно оттуда собирается шрифт),
# проверяет выравнивание по слоту \001 (rssi), патчит 0x7F, бэкапит в *.bak
import os, re, shutil, sys

ROOT  = r"D:\myProjects\Progect_esp32\WiFiRadio\youradio\git_yoRadio_Dual_Core"
#BT    = [0x08, 0x1C, 0x2A, 0x7F, 0x00]   # крестик (бит0 = верхняя строка)
#BT    = [0x00, 0x7F, 0x5A, 0x24, 0x00]   # руна BT (бит0 = верхняя строка)
BT = [0x00, 0x7F, 0x36, 0x14, 0x08]
      # альтернатива — руна ближе к логотипу BT: [0x7F, 0x22, 0x14, 0x08, 0x14]

#BT = [0x7F, 0x22, 0x14, 0x08, 0x00]
#BT = [0x7F, 0x7F, 0x36, 0x14, 0x08]
#BT = [0x7F, 0x2A, 0x14, 0x00, 0x00]


RSSI1 = [0x20, 0x20, 0x00, 0x10, 0x10]   # эталон слота \001 "rssi 00__"

def show(g):
    for r in range(7):
        print("    " + "".join("#" if (g[c] >> r) & 1 else "." for c in range(5)))

def read_text(p):
    raw = open(p, "rb").read()
    for enc in ("utf-8", "cp1251"):
        try: return raw.decode(enc), enc
        except UnicodeDecodeError: pass
    return raw.decode("utf-8", "replace"), "utf-8"

targets = sys.argv[1:]
if not targets:  # без аргументов — весь проект, включая .pio\libdeps
    for dp, dn, fn in os.walk(ROOT):
        dn[:] = [d for d in dn if d not in (".git", "build", ".vscode")]
        targets += [os.path.join(dp, f) for f in fn if f == "glcdfont.c"]
print("файлов найдено:", len(targets))
for t in targets: print("  ", t)

for p in targets:
    src, enc = read_text(p)
    m = re.search(r"font\[\]\s*PROGMEM\s*=\s*\{(.*)\}\s*;", src, re.S)
    if not m: print("(!) массив font[] не найден:", p); continue
    body = m.group(1)
    mask = re.sub(r"//[^\n]*|/\*.*?\*/", lambda mm: " " * len(mm.group(0)), body, flags=re.S)
    toks = list(re.finditer(r"0[xX][0-9a-fA-F]+|\d+", mask))
    n = len(toks) // 5
    if len(toks) % 5 or n <= 0x7F:
        print("(!)", p, "— глифов:", len(toks), "слот 0x7F недоступен"); continue
    g = lambda k: [int(toks[k * 5 + i].group(0), 0) for i in range(5)]
    if g(1) != RSSI1:
        print("(!)", p, "— слот \\001 не совпал с rssi-эталоном, пропущен"); continue
    if g(0x7F) == BT:
        print("=", p, "— уже пропатчен"); continue
    print("===", p, "— глифов:", n)
    print("слот 0x7F ДО:"); show(g(0x7F))
    
   # shutil.copyfile(p, p + ".bak")
    if not os.path.exists(p + ".bak"): shutil.copyfile(p, p + ".bak")

    base, new, shift = m.start(1), src, 0   # ключевая правка: base — смещение массива внутри файла
    for i in range(5):
        t = toks[0x7F * 5 + i]
        s, e = t.start() + base + shift, t.end() + base + shift
        repl = "0x%02X" % BT[i]
        new = new[:s] + repl + new[e:]
        shift += len(repl) - (e - s)
    open(p, "w", encoding=enc).write(new)
    print("слот 0x7F ПОСЛЕ:"); show(BT)
print("\nГотово. Пересобери и прошей.")
