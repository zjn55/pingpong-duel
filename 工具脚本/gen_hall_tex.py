# -*- coding: utf-8 -*-
"""
gen_hall_tex.py —— 生成「深圳大学北区乒乓球馆」场景要用的贴图，以及球馆模式的 UI 文字贴图。
运行：python 工具脚本\gen_hall_tex.py

输出目录：
  源代码/assets/*.png          场景贴图（地面、墙、窗帘、挡板、球台裙边、海报、横幅、灯晕、选中光圈）
  源代码/assets/ui/m_hall*.png 球馆模式菜单文字（白字黑底，和 gen_ui.ps1 的 New-UiText 同一格式）
"""
import math
import os
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageOps

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "源代码", "assets")
UI = os.path.join(ASSETS, "ui")
os.makedirs(UI, exist_ok=True)

FONT = "C:/Windows/Fonts/simhei.ttf"
random.seed(20261220)


def font(size):
    return ImageFont.truetype(FONT, size)


def add_noise(img, sigma=10, alpha=0.5):
    """叠一层灰度噪点，让纯色表面不那么塑料"""
    n = Image.effect_noise(img.size, sigma).convert("RGB")
    return Image.blend(img, n, alpha)


def szu_seal_white(size):
    """把 assets/szu_logo_sign.png（镜像过的酒红色校徽）翻正并改成纯白剪影，返回 RGBA"""
    src = Image.open(os.path.join(ASSETS, "szu_logo_sign.png")).convert("RGB")
    src = ImageOps.mirror(src)
    gray = ImageOps.grayscale(src)
    # 白底 → alpha 0，酒红图案 → alpha 255
    alpha = ImageOps.invert(gray)
    alpha = alpha.point(lambda v: 0 if v < 40 else (255 if v > 130 else int((v - 40) * 255 / 90)))
    white = Image.new("RGB", src.size, (255, 255, 255))
    out = Image.merge("RGBA", (*white.split(), alpha))
    return out.resize((size, size), Image.LANCZOS)


# ---------------------------------------------------------------------------
# 1. 紫色地胶（乒乓球馆标志性的紫色 PVC 地面）
# ---------------------------------------------------------------------------
def gen_floor():
    W = H = 1024
    img = Image.new("RGB", (W, H), (147, 121, 187))  # 淡紫
    img = add_noise(img, 16, 0.10)
    d = ImageDraw.Draw(img, "RGBA")
    # 大块深浅斑驳（PVC 卷材的哑光不均）
    for _ in range(70):
        x = random.randint(-150, W)
        y = random.randint(-150, H)
        r = random.randint(80, 260)
        c = random.choice([(120, 96, 160), (170, 146, 206), (135, 108, 172)])
        d.ellipse((x, y, x + r, y + r * 0.7), fill=(*c, 18))
    # 卷材接缝：每 256 像素一道很淡的暗线（真实球馆地胶的焊缝）
    for i in range(1, 4):
        x = i * 256
        d.line((x, 0, x, H), fill=(95, 74, 130, 70), width=2)
    d.line((0, 512, W, 512), fill=(95, 74, 130, 55), width=2)
    # 轻微磨痕
    for _ in range(160):
        x = random.randint(0, W)
        y = random.randint(0, H)
        ln = random.randint(20, 90)
        a = random.uniform(0, math.pi)
        d.line((x, y, x + math.cos(a) * ln, y + math.sin(a) * ln), fill=(205, 190, 230, 16), width=1)
    img = img.filter(ImageFilter.GaussianBlur(0.6))
    img.save(os.path.join(ASSETS, "hall_floor.png"))
    print("hall_floor.png", img.size)


# ---------------------------------------------------------------------------
# 2. 墙面（白色刷漆墙 + 灰色墙裙 + 板缝）
# ---------------------------------------------------------------------------
def gen_wall():
    W, H = 1024, 512
    img = Image.new("RGB", (W, H), (224, 226, 230))
    img = add_noise(img, 12, 0.06)
    d = ImageDraw.Draw(img, "RGBA")
    # 板缝：每 128 像素一道竖缝
    for x in range(0, W + 1, 128):
        d.line((x, 0, x, H), fill=(190, 194, 200, 150), width=2)
    # 上部浅灰、下部深一点的墙裙
    d.rectangle((0, int(H * 0.62), W, H), fill=(176, 182, 194, 120))
    d.line((0, int(H * 0.62), W, int(H * 0.62)), fill=(120, 128, 145, 170), width=4)
    # 一些水渍 / 磨损
    for _ in range(40):
        x = random.randint(0, W)
        y = random.randint(0, H)
        r = random.randint(10, 60)
        d.ellipse((x, y, x + r, y + r), fill=(200, 203, 210, 18))
    img.save(os.path.join(ASSETS, "hall_wall.png"))
    print("hall_wall.png", img.size)


# ---------------------------------------------------------------------------
# 3. 天花板（深灰裸顶 + 桥架分格）
# ---------------------------------------------------------------------------
def gen_ceiling():
    W, H = 1024, 512
    img = Image.new("RGB", (W, H), (62, 65, 72))
    img = add_noise(img, 14, 0.12)
    d = ImageDraw.Draw(img, "RGBA")
    for x in range(0, W + 1, 128):
        d.line((x, 0, x, H), fill=(34, 36, 42, 200), width=4)
    for y in range(0, H + 1, 128):
        d.line((0, y, W, y), fill=(34, 36, 42, 140), width=3)
    for _ in range(60):
        x = random.randint(0, W)
        y = random.randint(0, H)
        d.rectangle((x, y, x + random.randint(10, 40), y + 3), fill=(90, 94, 102, 60))
    img.save(os.path.join(ASSETS, "hall_ceiling.png"))
    print("hall_ceiling.png", img.size)


# ---------------------------------------------------------------------------
# 4. 米色窗帘（竖褶明暗）
# ---------------------------------------------------------------------------
def gen_curtain():
    W, H = 512, 512
    img = Image.new("RGB", (W, H), (214, 201, 175))
    px = img.load()
    for x in range(W):
        s = 0.5 + 0.5 * math.sin(x * 2 * math.pi / 32.0)
        s2 = 0.5 + 0.5 * math.sin(x * 2 * math.pi / 96.0 + 1.3)
        k = 0.72 + 0.22 * s + 0.10 * s2
        for y in range(H):
            shade = k * (1.0 - 0.10 * (y / H))
            r = min(255, int(224 * shade))
            g = min(255, int(212 * shade))
            b = min(255, int(186 * shade))
            px[x, y] = (r, g, b)
    img = add_noise(img, 6, 0.04)
    img.save(os.path.join(ASSETS, "curtain.png"))
    print("curtain.png", img.size)


# ---------------------------------------------------------------------------
# 5. 窗（白天光从大窗照进来，自发光）
# ---------------------------------------------------------------------------
def gen_window():
    W, H = 512, 512
    img = Image.new("RGB", (W, H), (232, 242, 252))
    d = ImageDraw.Draw(img)
    # 顶部亮、底部略灰
    for y in range(H):
        t = y / H
        c = (int(244 - 26 * t), int(250 - 20 * t), int(255 - 12 * t))
        d.line((0, y, W, y), fill=c)
    # 窗框：外框 + 竖梃 + 横梃
    f = (118, 128, 142)
    for x in (0, W - 18):
        d.rectangle((x, 0, x + 18, H), fill=f)
    for y in (0, H - 16):
        d.rectangle((0, y, W, y + 16), fill=f)
    for x in (W // 3, W * 2 // 3):
        d.rectangle((x - 7, 0, x + 7, H), fill=f)
    d.rectangle((0, H // 2 - 6, W, H // 2 + 6), fill=f)
    img.save(os.path.join(ASSETS, "hall_window.png"))
    print("hall_window.png", img.size)


# ---------------------------------------------------------------------------
# 6. 深大蓝色挡板（球场围挡）：蓝底 + 校徽 + 白字
# ---------------------------------------------------------------------------
def gen_barrier():
    W, H = 1024, 384
    img = Image.new("RGB", (W, H), (16, 58, 150))
    d = ImageDraw.Draw(img)
    # 蓝色渐变（上亮下暗）
    for y in range(H):
        t = y / H
        c = (int(26 - 12 * t), int(84 - 42 * t), int(188 - 66 * t))
        d.line((0, y, W, y), fill=c)
    # 顶部白色细条
    d.rectangle((0, 0, W, 14), fill=(240, 244, 250))
    # 校徽
    seal = szu_seal_white(230)
    img.paste(seal, (56, 78), seal)
    # 文字
    f1 = font(118)
    f2 = font(44)
    d.text((330, 74), "深圳大学", font=f1, fill=(250, 252, 255))
    d.text((338, 228), "深大乒乓球俱乐部", font=f2, fill=(228, 238, 255))
    # 右下小标
    f3 = font(30)
    d.text((700, 300), "SZU TABLE TENNIS", font=f3, fill=(190, 212, 250))
    img.save(os.path.join(ASSETS, "barrier.png"))
    print("barrier.png", img.size)


# ---------------------------------------------------------------------------
# 7. 球台裙边（双鱼球台的侧板：深色 + DOUBLE FISH）
# ---------------------------------------------------------------------------
def gen_table_apron():
    W, H = 512, 96
    img = Image.new("RGB", (W, H), (16, 18, 26))
    d = ImageDraw.Draw(img)
    # 顶部一条亮边
    d.rectangle((0, 0, W, 6), fill=(40, 46, 62))
    # 黄色小色块 + DOUBLE FISH
    d.rectangle((18, 26, 96, 72), fill=(245, 196, 36))
    d.text((30, 32), "双鱼", font=font(30), fill=(20, 20, 24))
    d.text((116, 22), "DOUBLE FISH", font=font(48), fill=(240, 242, 246))
    # 右侧红色小标
    d.rectangle((420, 30, 494, 68), fill=(196, 36, 40))
    d.text((430, 36), "SZU", font=font(28), fill=(255, 240, 236))
    img.save(os.path.join(ASSETS, "table_apron.png"))
    print("table_apron.png", img.size)


# ---------------------------------------------------------------------------
# 8. 墙面海报两张
# ---------------------------------------------------------------------------
def gen_poster(name, title, sub, base, accent):
    W, H = 256, 384
    img = Image.new("RGB", (W, H), base)
    d = ImageDraw.Draw(img)
    for y in range(H):
        t = y / H
        c = (int(base[0] * (1.15 - 0.35 * t)), int(base[1] * (1.15 - 0.35 * t)), int(base[2] * (1.15 - 0.35 * t)))
        d.line((0, y, W, y), fill=tuple(min(255, v) for v in c))
    # 斜切色带
    d.polygon([(0, 250), (W, 170), (W, 200), (0, 280)], fill=accent)
    seal = szu_seal_white(112)
    img.paste(seal, (72, 26), seal)
    f1 = font(38 if len(title) <= 4 else 30)
    d.text((W // 2, 176), title, font=f1, fill=(255, 255, 255), anchor="mm")
    f2 = font(20)
    d.text((W // 2, 218), sub, font=f2, fill=(224, 236, 255), anchor="mm")
    # 球拍剪影（简单几何）
    d.ellipse((86, 286, 150, 350), outline=(255, 255, 255), width=6)
    d.line((118, 350, 132, 380), fill=(255, 255, 255), width=8)
    d.rectangle((150, 296, 172, 320), fill=(255, 255, 255))
    img.save(os.path.join(ASSETS, name))
    print(name, img.size)


# ---------------------------------------------------------------------------
# 9. 横幅
# ---------------------------------------------------------------------------
def gen_banner():
    W, H = 1024, 128
    img = Image.new("RGB", (W, H), (18, 72, 168))
    d = ImageDraw.Draw(img)
    for y in range(H):
        t = y / H
        c = (int(24 - 8 * t), int(88 - 30 * t), int(196 - 50 * t))
        d.line((0, y, W, y), fill=c)
    d.rectangle((0, 0, W, 8), fill=(250, 210, 60))
    d.rectangle((0, H - 8, W, H), fill=(250, 210, 60))
    d.text((W // 2, H // 2), "深圳大学北区乒乓球馆", font=font(72), fill=(252, 252, 255), anchor="mm")
    img.save(os.path.join(ASSETS, "banner.png"))
    print("banner.png", img.size)


# ---------------------------------------------------------------------------
# 10. 灯晕（加色混合的圆形光晕）
# ---------------------------------------------------------------------------
def gen_glow():
    S = 128
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    px = img.load()
    cx = cy = (S - 1) * 0.5
    for y in range(S):
        for x in range(S):
            d = math.hypot(x - cx, y - cy) / (S * 0.5)
            if d >= 1.0:
                a = 0.0
            else:
                a = (1.0 - d) ** 2.2
            v = int(min(255, 255 * a))
            px[x, y] = (v, int(v * 0.96), int(v * 0.82), v)
    img.save(os.path.join(ASSETS, "lamp_glow.png"))
    print("lamp_glow.png", img.size)


# ---------------------------------------------------------------------------
# 11. 球台选中光圈（圆角矩形发光描边，加色混合）
# ---------------------------------------------------------------------------
def gen_highlight():
    W, H = 384, 512
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    mask = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(mask)
    d.rounded_rectangle((10, 10, W - 10, H - 10), radius=40, outline=255, width=16)
    glow = mask.filter(ImageFilter.GaussianBlur(10))
    sharp = mask.filter(ImageFilter.GaussianBlur(1.5))
    px = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    g = glow.load()
    s = sharp.load()
    p = px.load()
    for y in range(H):
        for x in range(W):
            a = min(255, int(g[x, y] * 0.9 + s[x, y] * 0.9))
            if a > 0:
                # 暖金色描边
                p[x, y] = (255, 226, 120, a)
    px.save(os.path.join(ASSETS, "table_highlight.png"))
    print("table_highlight.png", px.size)


# ---------------------------------------------------------------------------
# 12. 球馆模式 UI 文字（白字黑底，和 gen_ui.ps1 的 New-UiText 一样，程序里加色混合）
# ---------------------------------------------------------------------------
def ui_text(text, filename, fontsize=56, pad=4):
    f = font(fontsize)
    probe = Image.new("L", (1, 1))
    d0 = ImageDraw.Draw(probe)
    box = d0.textbbox((0, 0), text, font=f)
    w = (box[2] - box[0]) + pad * 2 + 4
    h = (box[3] - box[1]) + 10
    bmp = Image.new("RGB", (w, h), (0, 0, 0))
    d = ImageDraw.Draw(bmp)
    d.text((pad - box[0], 4 - box[1]), text, font=f, fill=(255, 255, 255))
    bmp.save(os.path.join(UI, filename))
    print(filename, (w, h))


def gen_ui():
    ui_text("进入球馆", "m_hall.png", 48)
    ui_text("深圳大学北区乒乓球馆", "m_hall_title.png", 30)
    ui_text("WASD 走动 · 拖动鼠标转视角 · 点击球台开始比赛 · 走出大门到馆外看全景 · Esc 返回", "m_hall_hint.png", 24)
    ui_text("对准球台，点击开始比赛", "m_hall_pick.png", 34)
    # 主菜单底部提示换成球馆版（原来写的是「Enter 快速开始 / 比赛中按 Tab 回菜单」）
    ui_text("Enter 进入球馆 · Esc 退出 · 馆内点击球台开局", "m_hint.png", 24)


# ===========================================================================
# 13. 球馆外部（夜景）：外立面三面 + 门头招牌 + 雨棚底面/檐口 + 广场 + 屋顶天窗 + 远景楼群
#     全部做成「已经打好光」的贴图，程序里用 unlit 直接显示，夜景效果稳定可控
# ===========================================================================
FONT_BOLD = "C:/Windows/Fonts/msyhbd.ttc"


def font_b(size):
    return ImageFont.truetype(FONT_BOLD, size)


def add_glow(arr, cx, cy, r, color, strength):
    """在 float32 图像数组 arr(H,W,3) 上叠加一个径向衰减的加色光斑"""
    H, W = arr.shape[:2]
    x0 = max(0, int(cx - r)); x1 = min(W, int(cx + r) + 1)
    y0 = max(0, int(cy - r)); y1 = min(H, int(cy + r) + 1)
    if x1 <= x0 or y1 <= y0:
        return
    yy, xx = np.ogrid[y0:y1, x0:x1]
    d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / float(r)
    k = (np.clip(1.0 - d, 0.0, 1.0) ** 2) * strength
    for c in range(3):
        arr[y0:y1, x0:x1, c] += k * color[c]


def warm_window(w_px, h_px, seed=0, tables=True, cool=False, lamp_rows=2):
    """一扇亮着灯的窗：室内暖光渐变 + 吊灯亮点 + 底部紫色地胶 + 球台剪影，返回 RGB Image"""
    rnd = random.Random(seed)
    gw, gh = max(4, int(w_px)), max(4, int(h_px))
    v = np.linspace(0.0, 1.0, gh)[:, None]
    if cool:
        top = np.array([216, 230, 250], np.float32)
        mid = np.array([186, 200, 230], np.float32)
        bot = np.array([140, 150, 184], np.float32)
    else:
        top = np.array([255, 246, 214], np.float32)
        mid = np.array([255, 212, 136], np.float32)
        bot = np.array([226, 150, 82], np.float32)
    t = np.clip(v / 0.55, 0.0, 1.0)[..., None]
    col = top[None, None, :] * (1.0 - t) + mid[None, None, :] * t
    t2 = np.clip((v - 0.55) / 0.45, 0.0, 1.0)[..., None]
    col = col * (1.0 - t2) + bot[None, None, :] * t2
    arr = np.repeat(col, gw, axis=1).astype(np.float32)
    # 吊灯亮点（一排横贯整扇窗）
    cols = max(2, int(round(gw / 70.0)))
    for row in range(lamp_rows):
        ry = gh * (0.16 + 0.24 * row)
        rr = min(gh * 0.42, 90.0) * (1.0 if row == 0 else 0.75)
        for i in range(cols):
            cx = gw * (i + 0.5) / cols + rnd.uniform(-6, 6)
            add_glow(arr, cx, ry, rr, (255, 250, 226), 0.95 if row == 0 else 0.40)
    # 底部紫色地胶
    if tables:
        band = np.clip((v - 0.80) / 0.20, 0.0, 1.0)[..., None] * 0.62
        purple = np.array([150, 118, 188], np.float32)
        arr = arr * (1.0 - band) + purple * band
    # 顶部天花暗带
    ceil = np.clip((0.10 - v) / 0.10, 0.0, 1.0)[..., None] * 0.35
    arr = arr * (1.0 - ceil) + np.array([120, 84, 52], np.float32) * ceil
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")
    if tables:
        # 几张小球台剪影：深蓝台面 + 白球网
        n = max(2, int(gw / 95))
        for i in range(n):
            tw = int(gw / n * 0.52)
            th = max(4, int(gh * 0.07))
            tx = int((i + 0.22) * gw / n) + rnd.randint(-8, 8)
            ty = int(gh * (0.84 + 0.05 * rnd.random()))
            d.rectangle((tx, ty, tx + tw, ty + th), fill=(18, 38, 92, 190))
            d.line((tx, ty, tx + tw, ty), fill=(240, 240, 250, 170), width=2)
            nx = tx + tw // 2
            d.line((nx, ty - max(3, th // 2), nx, ty + th), fill=(245, 245, 250, 210), width=2)
    # 玻璃反光斜纹
    d2 = ImageDraw.Draw(img, "RGBA")
    for k in range(-2, gw // 140 + 2):
        x = k * 140
        d2.polygon([(x, 0), (x + 46, 0), (x + 46 + gh * 0.5, gh), (x + gh * 0.5, gh)], fill=(255, 255, 255, 12))
    return img


def draw_window_frame(d, x, y, w, h, cols=1, rows=1, frame=10):
    color = (34, 38, 48)
    d.rectangle((x - frame, y - frame, x + w + frame, y + h + frame), outline=color, width=frame)
    for i in range(1, cols + 1):
        bx = x + int(w * i / (cols + 1))
        d.rectangle((bx - frame // 2, y, bx + frame // 2, y + h), fill=color)
        d.line((bx - frame // 2 + 2, y, bx - frame // 2 + 2, y + h), fill=(104, 110, 126, 200), width=2)
    for j in range(1, rows + 1):
        by = y + int(h * j / (rows + 1))
        d.rectangle((x, by - frame // 2 + 1, x + w, by + frame // 2 - 1), fill=color)
    d.rectangle((x, y, x + w, y + h), outline=(140, 104, 66), width=2)


def facade_base(W, H, top_k=0.84, bot_k=1.08):
    """外墙石材底：上暗下亮（被地面泛光灯打上来），带噪点"""
    arr = np.full((H, W, 3), (176, 172, 164), dtype=np.float32)
    gy = np.linspace(0.0, 1.0, H)[:, None, None]
    arr = arr * (top_k + (bot_k - top_k) * gy) + np.array([10, 5, -8], np.float32) * gy
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    return add_noise(img, 10, 0.07)


def draw_joints(d, W, H, ppm, top_skip_m=0.0):
    """石材分缝：横缝每 0.8m、竖缝错缝每 1.6m"""
    rnd = random.Random(7)
    y_m = 0.95
    row = 0
    while y_m < 6.2 - top_skip_m:
        py = int((6.2 - y_m) * ppm)
        d.line((0, py, W, py), fill=(112, 110, 108, 95), width=2)
        off = 0.8 if row % 2 == 0 else 0.0
        x_m = off
        while x_m < W / ppm:
            px = int(x_m * ppm)
            d.line((px, py, px, int((6.2 - (y_m - 0.8)) * ppm)), fill=(112, 110, 108, 62), width=1)
            x_m += 1.6
        y_m += 0.8
        row += 1
    # 板面轻微色差
    for _ in range(26):
        x = rnd.randint(0, W); y = rnd.randint(0, H)
        w = rnd.randint(50, 120); h = rnd.randint(40, 90)
        d.rectangle((x, y, x + w, y + h), fill=(200 - rnd.randint(0, 30), 198, 192, 12))


def draw_plinth(d, W, H, ppm):
    """深色花岗岩勒脚（0.95m 高）+ 顶部倒角亮线 + 竖向石缝"""
    ph = int(0.95 * ppm)
    d.rectangle((0, H - ph, W, H), fill=(50, 54, 64, 255))
    d.rectangle((0, H - ph - 4, W, H - ph), fill=(128, 130, 138, 255))
    x = 0
    while x < W:
        d.line((x, H - ph, x, H), fill=(26, 28, 36, 210), width=3)
        x += int(1.3 * ppm)
    # 墙根一点点泛绿的水渍
    d.rectangle((0, H - ph - 10, W, H - ph), fill=(40, 60, 48, 40))


# --- 13.1 正立面两翼（15.9m × 6.2m，左右各一）---
def gen_ext_front():
    W, H = 1600, 624
    ppm = W / 15.9
    img = facade_base(W, H)
    d = ImageDraw.Draw(img, "RGBA")
    draw_joints(d, W, H, ppm)
    # 窗带：x 0.85~15.05m，y 1.95~4.55m
    x0 = int(0.88 * ppm); x1 = W - x0
    y0 = int((6.2 - 4.55) * ppm); y1 = int((6.2 - 1.95) * ppm)
    glass = warm_window(x1 - x0, y1 - y0, seed=11, tables=True, lamp_rows=2)
    img.paste(glass, (x0, y0))
    d = ImageDraw.Draw(img, "RGBA")
    draw_window_frame(d, x0, y0, x1 - x0, y1 - y0, cols=6, rows=1, frame=12)
    # 窗台 / 窗楣石线
    y_top = int((6.2 - 4.68) * ppm)
    y_bot = int((6.2 - 1.78) * ppm)
    d.rectangle((x0 - 26, y_top, x1 + 26, y0 - 12), fill=(196, 192, 184, 255))
    d.rectangle((x0 - 26, y1 + 12, x1 + 26, y_bot), fill=(204, 200, 192, 255))
    d.line((x0 - 26, y_bot, x1 + 26, y_bot), fill=(96, 94, 92, 220), width=3)
    # 校色蓝腰线（深大蓝）
    yb0 = int((6.2 - 5.86) * ppm); yb1 = int((6.2 - 5.74) * ppm)
    d.rectangle((0, yb0, W, yb1), fill=(20, 66, 154, 235))
    d.line((0, yb1, W, yb1), fill=(226, 186, 78, 220), width=3)
    # 檐口阴影
    yc = int((6.2 - 6.02) * ppm)
    d.rectangle((0, 0, W, yc), fill=(118, 116, 114, 150))
    draw_plinth(d, W, H, ppm)
    # 地面泛光灯打在墙根上的暖光
    arr = np.asarray(img).astype(np.float32)
    add_glow(arr, W * 0.30, H + 30, 420, (70, 52, 30), 0.55)
    add_glow(arr, W * 0.72, H + 30, 420, (70, 52, 30), 0.55)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_ext_front.png"))
    print("hall_ext_front.png", img.size)


# --- 13.1b 正立面门洞上方小条（2.9m × 3.5m）---
def gen_ext_front_top():
    W, H = 232, 280
    ppm = W / 2.9
    img = facade_base(W, H, 0.82, 1.0)
    d = ImageDraw.Draw(img, "RGBA")
    for y in range(0, H, int(0.8 * ppm)):
        d.line((0, y, W, y), fill=(112, 110, 108, 95), width=2)
    for x in (0, W // 2):
        d.line((x, 0, x, H), fill=(112, 110, 108, 62), width=1)
    arr = np.asarray(img).astype(np.float32)
    add_glow(arr, W * 0.5, H + 20, 160, (80, 58, 30), 0.5)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_ext_front_top.png"))
    print("hall_ext_front_top.png", img.size)


# --- 13.2 侧立面（23.7m × 6.2m）---
def gen_ext_side():
    W, H = 1536, 402
    ppm = W / 23.7
    img = facade_base(W, H)
    d = ImageDraw.Draw(img, "RGBA")
    draw_joints(d, W, H, ppm)
    # 顶部深大蓝横带 + 金线 + 英文校名
    yb0 = int((6.2 - 5.86) * ppm); yb1 = int((6.2 - 5.20) * ppm)
    d.rectangle((0, yb0, W, yb1), fill=(20, 66, 154, 240))
    d.line((0, yb0, W, yb0), fill=(226, 186, 78, 200), width=3)
    d.line((0, yb1, W, yb1), fill=(226, 186, 78, 220), width=4)
    ft = font_b(30)
    txt = "SHENZHEN  UNIVERSITY  ·  TABLE  TENNIS  HALL"
    tw = d.textlength(txt, font=ft)
    d.text(((W - tw) * 0.5, (yb0 + yb1) * 0.5), txt, font=ft, fill=(232, 238, 250, 235), anchor="lm")
    # 4 扇高窗
    for i in range(4):
        cx = 3.05 + i * 5.85
        ww = 2.6; wh = 3.0
        x0 = int((cx - ww * 0.5) * ppm); y0 = int((6.2 - 4.75) * ppm)
        wpx = int(ww * ppm); hpx = int(wh * ppm)
        glass = warm_window(wpx, hpx, seed=20 + i, tables=(i % 2 == 0), lamp_rows=2)
        img.paste(glass, (x0, y0))
        d = ImageDraw.Draw(img, "RGBA")
        draw_window_frame(d, x0, y0, wpx, hpx, cols=1, rows=2, frame=9)
        d.rectangle((x0 - 16, y0 + hpx + 8, x0 + wpx + 16, y0 + hpx + 20), fill=(202, 198, 190, 255))
        d.line((x0 - 16, y0 + hpx + 20, x0 + wpx + 16, y0 + hpx + 20), fill=(96, 94, 92, 220), width=3)
        d.rectangle((x0 - 16, y0 - 18, x0 + wpx + 16, y0 - 9), fill=(194, 190, 182, 255))
    # 窗间竖向壁柱（微凸的浅色条）
    for i in range(5):
        px = int((0.25 + i * 5.85) * ppm)
        d.rectangle((px - 14, int((6.2 - 5.2) * ppm), px + 14, H - int(0.95 * ppm)), fill=(190, 186, 178, 70))
        d.line((px + 14, int((6.2 - 5.2) * ppm), px + 14, H - int(0.95 * ppm)), fill=(96, 94, 92, 120), width=2)
    yc = int((6.2 - 6.02) * ppm)
    d.rectangle((0, 0, W, yc), fill=(118, 116, 114, 150))
    draw_plinth(d, W, H, ppm)
    arr = np.asarray(img).astype(np.float32)
    for cx in (0.22, 0.5, 0.78):
        add_glow(arr, W * cx, H + 26, 330, (66, 50, 28), 0.50)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_ext_side.png"))
    print("hall_ext_side.png", img.size)


# --- 13.3 后立面（34.7m × 6.2m）：3 扇大窗 + 后勤门 ---
def gen_ext_back():
    W, H = 2048, 368
    ppm = W / 34.7
    img = facade_base(W, H)
    d = ImageDraw.Draw(img, "RGBA")
    draw_joints(d, W, H, ppm)
    for i, wx in enumerate((-9.4, 0.0, 9.4)):
        cx = wx + 17.35
        ww = 5.4; wh = 2.9
        x0 = int((cx - ww * 0.5) * ppm); y0 = int((6.2 - 4.9) * ppm)
        wpx = int(ww * ppm); hpx = int(wh * ppm)
        glass = warm_window(wpx, hpx, seed=40 + i, tables=True, lamp_rows=2)
        img.paste(glass, (x0, y0))
        d = ImageDraw.Draw(img, "RGBA")
        draw_window_frame(d, x0, y0, wpx, hpx, cols=3, rows=1, frame=10)
        d.rectangle((x0 - 18, y0 + hpx + 10, x0 + wpx + 18, y0 + hpx + 24), fill=(202, 198, 190, 255))
        d.line((x0 - 18, y0 + hpx + 24, x0 + wpx + 18, y0 + hpx + 24), fill=(96, 94, 92, 220), width=3)
    # 后勤门：放在左窗和中窗之间的墙段上（深色双开门 + 绿色安全出口灯）
    dcx = int(12.6 * ppm)
    dw = int(1.5 * ppm); dh = int(2.25 * ppm)
    d.rectangle((dcx - dw // 2, H - dh, dcx + dw // 2, H), fill=(38, 42, 52, 255))
    d.line((dcx, H - dh, dcx, H), fill=(16, 18, 24, 220), width=4)
    d.rectangle((dcx - 14, H - dh // 2, dcx - 8, H - dh // 2 + 34), fill=(190, 170, 96, 255))
    d.rectangle((dcx + 8, H - dh // 2, dcx + 14, H - dh // 2 + 34), fill=(190, 170, 96, 255))
    # 出口灯箱
    ex = dcx; ey = H - dh - 34
    d.rectangle((ex - 52, ey - 15, ex + 52, ey + 15), fill=(10, 88, 48, 255), outline=(150, 240, 180, 255), width=2)
    d.text((ex, ey), "安全出口", font=font_b(19), fill=(190, 255, 214, 255), anchor="mm")
    arr = np.asarray(img).astype(np.float32)
    add_glow(arr, ex, ey, 110, (30, 120, 60), 0.8)
    add_glow(arr, W * 0.16, H + 24, 360, (60, 46, 26), 0.45)
    add_glow(arr, W * 0.84, H + 24, 360, (60, 46, 26), 0.45)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_ext_back.png"))
    print("hall_ext_back.png", img.size)


# --- 13.4 门头招牌（12.4m × 1.45m）---
def gen_sign():
    W, H = 2048, 240
    img = Image.new("RGB", (W, H), (8, 22, 52))
    arr = np.zeros((H, W, 3), dtype=np.float32)
    gy = np.linspace(0.0, 1.0, H)[:, None, None]
    arr += np.array([10, 24, 58], np.float32) * (1.0 - 0.35 * gy)
    arr += np.array([4, 8, 18], np.float32) * gy
    # 底色均匀 + 轻微扫描线质感
    arr += np.sin(np.arange(H)[:, None, None] * 1.6) * 2.0
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    # 金色双线边框
    d.rectangle((10, 10, W - 11, H - 11), outline=(232, 192, 86), width=5)
    d.rectangle((22, 22, W - 23, H - 23), outline=(120, 96, 40), width=2)
    # 左侧校徽（白）
    seal = szu_seal_white(150)
    img.paste(seal, (70, (H - 150) // 2), seal)
    d = ImageDraw.Draw(img)
    # 主标题
    main = "深圳大学北区乒乓球馆"
    f1 = font_b(104)
    mcx = 270 + (W - 270 - 70) * 0.5
    # 发光字：先描一层暖色光晕再写白字
    glow_layer = Image.new("RGB", (W, H), (0, 0, 0))
    dg = ImageDraw.Draw(glow_layer)
    dg.text((mcx, 104), main, font=f1, fill=(255, 176, 70), anchor="mm")
    glow_layer = glow_layer.filter(ImageFilter.GaussianBlur(9))
    ga = np.asarray(img).astype(np.float32) + np.asarray(glow_layer).astype(np.float32) * 0.75
    img = Image.fromarray(np.clip(ga, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    d.text((mcx, 104), main, font=f1, fill=(252, 250, 242), anchor="mm")
    # 英文副标题
    sub = "S H E N Z H E N   U N I V E R S I T Y   ·   N O R T H   C A M P U S   T A B L E   T E N N I S   H A L L"
    f2 = font(22)
    d.text((mcx, 196), sub, font=f2, fill=(240, 206, 128), anchor="mm")
    img.save(os.path.join(ASSETS, "hall_sign.png"))
    print("hall_sign.png", img.size)


# --- 13.5 雨棚底面（9.6m × 3.3m）：木格栅 + 8 盏筒灯 ---
def gen_canopy_under():
    W, H = 1160, 400
    img = Image.new("RGB", (W, H), (92, 70, 52))
    arr = np.asarray(img).astype(np.float32)
    arr += (np.random.RandomState(3).randn(H, W, 1) * 5.0)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")
    for x in range(0, W, 26):
        d.rectangle((x, 0, x + 10, H), fill=(64, 46, 34, 200))
        d.line((x + 11, 0, x + 11, H), fill=(126, 98, 74, 120), width=2)
    # 钢框
    d.rectangle((0, 0, W - 1, H - 1), outline=(34, 38, 48), width=22)
    # 筒灯 + 光晕
    arr = np.asarray(img).astype(np.float32)
    for r in range(2):
        cy = H * (0.30 + 0.40 * r)
        for c in range(4):
            cx = W * (0.5 + (c - 1.5) * 0.225)
            add_glow(arr, cx, cy, 105, (255, 214, 150), 0.95)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")
    for r in range(2):
        cy = H * (0.30 + 0.40 * r)
        for c in range(4):
            cx = W * (0.5 + (c - 1.5) * 0.225)
            d.ellipse((cx - 26, cy - 26, cx + 26, cy + 26), fill=(196, 188, 170))
            d.ellipse((cx - 19, cy - 19, cx + 19, cy + 19), fill=(255, 250, 232))
    img.save(os.path.join(ASSETS, "hall_canopy_under.png"))
    print("hall_canopy_under.png", img.size)


# --- 13.6 雨棚檐口（9.6m × 0.44m）---
def gen_canopy_fascia():
    W, H = 1160, 54
    img = Image.new("RGB", (W, H), (14, 40, 104))
    arr = np.zeros((H, W, 3), dtype=np.float32)
    gy = np.linspace(0.0, 1.0, H)[:, None, None]
    arr += np.array([16, 46, 116], np.float32) * (1.0 - 0.3 * gy)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W, 4), fill=(232, 192, 86))
    d.rectangle((0, H - 5, W, H), fill=(232, 192, 86))
    txt = "S Z U   ·   深 圳 大 学 北 区 乒 乓 球 馆   ·   T A B L E   T E N N I S"
    f = font_b(30)
    d.text((W // 2, H // 2), txt, font=f, fill=(236, 240, 250), anchor="mm")
    img.save(os.path.join(ASSETS, "hall_canopy_fascia.png"))
    print("hall_canopy_fascia.png", img.size)


# --- 13.7 室外广场夜景（140m × 130m，中心 (0, 15)）---
def plaza_xy(x, z, W, H):
    return ((x + 70.0) / 140.0 * W, (80.0 - z) / 130.0 * H)


def gen_plaza():
    W, H = 1024, 951
    # 底色：深蓝灰沥青
    arr = np.full((H, W, 3), (46, 50, 62), dtype=np.float32)
    arr += (np.random.RandomState(5).randn(H, W, 1) * 4.0)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")

    def rect_w(x0, z0, x1, z1, **kw):
        px0, py1 = plaza_xy(x0, z0, W, H)
        px1, py0 = plaza_xy(x1, z1, W, H)
        d.rectangle((px0, py0, px1, py1), **kw)

    def poly_w(pts, **kw):
        d.polygon([plaza_xy(x, z, W, H) for x, z in pts], **kw)

    def line_w(x0, z0, x1, z1, **kw):
        a = plaza_xy(x0, z0, W, H); b = plaza_xy(x1, z1, W, H)
        d.line((a[0], a[1], b[0], b[1]), **kw)

    # 远侧马路（z 52~62）+ 黄色虚线 + 白色边线
    rect_w(-70, 52, 70, 62, fill=(32, 34, 44, 255))
    line_w(-70, 52.3, 70, 52.3, fill=(170, 172, 184, 190), width=2)
    line_w(-70, 61.7, 70, 61.7, fill=(170, 172, 184, 190), width=2)
    x = -68.0
    while x < 68.0:
        line_w(x, 57.0, x + 3.2, 57.0, fill=(226, 182, 62, 230), width=3)
        x += 6.4
    # 广场铺装（|x|<=32, z 11.85~50）
    rect_w(-32, 11.85, 32, 50, fill=(78, 82, 98, 255))
    # 2.4m 方砖网格
    gx = -32.0
    while gx <= 33.0:
        line_w(gx, 11.85, gx, 50, fill=(38, 42, 52, 120), width=1)
        gx += 2.4
    gz = 11.85
    while gz <= 50.5:
        line_w(-32, gz, 32, gz, fill=(38, 42, 52, 120), width=1)
        gz += 2.4
    # 两侧绿化带（深绿）
    for sx in (-1, 1):
        x0 = 32.0 * sx; x1 = 44.0 * sx
        rect_w(min(x0, x1), 12.0, max(x0, x1), 46.0, fill=(18, 38, 30, 255))
        rect_w(min(x0, x1) - 0.25, 11.8, max(x0, x1) + 0.25, 12.25, fill=(96, 98, 106, 255))
        # 灌木团
        rnd = random.Random(30 + sx)
        for k in range(26):
            cx = rnd.uniform(min(x0, x1) + 1.2, max(x0, x1) - 1.2)
            cz = rnd.uniform(13.0, 45.0)
            rr = rnd.uniform(0.8, 1.6)
            px, py = plaza_xy(cx, cz, W, H)
            d.ellipse((px - rr * 7.3, py - rr * 7.3, px + rr * 7.3, py + rr * 7.3), fill=(26, 56, 40, 150))

    # 广场中轴铺一条稍浅的景观带（x -3.4~3.4, z 11.85~46）
    rect_w(-3.4, 11.85, 3.4, 46.0, fill=(92, 96, 114, 220))
    for z in range(12, 46, 2):
        line_w(-3.4, z, 3.4, z, fill=(50, 54, 66, 150), width=1)

    # 广场中央校徽地标圆盘（圆心 (0, 21)，半径 4.9m）——13.4px/m 比例下的 40 像素圆盘
    cx, cy = plaza_xy(0, 21, W, H)
    r = 4.9 * 7.31
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(92, 96, 114, 255), outline=(196, 164, 86, 255), width=4)
    d.ellipse((cx - r * 0.80, cy - r * 0.80, cx + r * 0.80, cy + r * 0.80), outline=(196, 164, 86, 170), width=2)
    f1 = font_b(28)
    f2 = font_b(8)
    tmp = Image.new("RGBA", (120, 60), (0, 0, 0, 0))
    dt = ImageDraw.Draw(tmp)
    dt.text((60, 24), "SZU", font=f1, fill=(236, 238, 246, 240), anchor="mm")
    dt.text((60, 45), "1 9 8 3", font=f2, fill=(216, 188, 112, 240), anchor="mm")
    # 地贴贴图「上边」= 广场正前方（大 z），而玩家站在广场上看是「上下颠倒」的透视，
    # 所以只把字「上下翻转」（不能左右翻），正面看过去才读得正：SZU / 1983
    tmp = tmp.transpose(Image.FLIP_TOP_BOTTOM)
    img.paste(tmp, (int(cx - 60), int(cy - 30)), tmp)
    d = ImageDraw.Draw(img, "RGBA")

    # 入口红地毯（x ±2.1, z 11.9~15.6）+ 金边
    rect_w(-2.1, 11.9, 2.1, 15.6, fill=(132, 34, 40, 255))
    rect_w(-1.95, 11.95, 1.95, 15.45, outline=(210, 174, 88, 255), width=2)

    # 建筑周边 AO 暗角和接地阴影
    rect_w(-22.0, -13.0, 22.0, 16.6, fill=(10, 11, 16, 110))
    rect_w(-17.7, -12.2, 17.7, 12.2, fill=(6, 7, 11, 240))
    # 入口雨棚投影（往 +z 略偏）
    poly_w([(-5.0, 11.85), (5.0, 11.85), (5.6, 15.5), (-4.4, 15.5)], fill=(10, 11, 16, 120))

    # 暖光光池（叠加在铺装上，半径按 7.31px/m 换算成米）
    arr = np.asarray(img).astype(np.float32)
    # 雨棚下前照灯
    px, py = plaza_xy(0, 14.2, W, H)
    add_glow(arr, px, py, 78, (120, 90, 52), 0.90)
    # 正立面窗光洒地（两翼窗带 x 覆盖 ±2.4 ~ ±16.5）
    for wx in (-13.5, -9.4, -5.2, 5.2, 9.4, 13.5):
        px, py = plaza_xy(wx, 13.4, W, H)
        add_glow(arr, px, py, 46, (96, 70, 38), 0.55)
    # 侧立面
    for sx in (-1, 1):
        for wz in (-8.8, -2.95, 2.9, 8.75):
            px, py = plaza_xy(sx * 20.0, wz, W, H)
            add_glow(arr, px, py, 56, (72, 54, 30), 0.50)
    # 广场灯（4 盏灯杆：±21,24 与 ±30,42，摆在广场两侧不挡正门）
    for lx, lz in ((-21.0, 24.0), (21.0, 24.0), (-30.0, 42.0), (30.0, 42.0)):
        px, py = plaza_xy(lx, lz, W, H)
        add_glow(arr, px, py, 82, (160, 120, 66), 1.0)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    # 轻微暗角（远处更暗，融进夜空）
    arr = np.asarray(img).astype(np.float32)
    yy = np.linspace(0.0, 1.0, H)[:, None, None]       # 0 最远(图上) → 1 最近(图下)
    arr *= 0.62 + 0.38 * yy
    xx = np.abs(np.linspace(-1.0, 1.0, W))[None, :, None]
    arr *= 1.0 - 0.25 * (xx ** 3)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img = img.filter(ImageFilter.GaussianBlur(0.5))
    img.save(os.path.join(ASSETS, "hall_plaza.png"))
    print("hall_plaza.png", img.size)


# --- 13.8 屋顶天窗（20m × 1.3m）：暖光玻璃 + 横向分格 ---
def gen_skylight():
    W, H = 512, 48
    v = np.linspace(0.0, 1.0, H)[:, None]
    top = np.array([255, 226, 160], np.float32); bot = np.array([214, 170, 104], np.float32)
    col = top[None, None, :] * (1 - v[..., None]) + bot[None, None, :] * v[..., None]
    arr = np.repeat(col, W, axis=1).astype(np.float32)
    for i in range(0, W, 32):
        arr[:, i:i + 4, :] *= 0.35
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_skylight.png"))
    print("hall_skylight.png", img.size)


# --- 13.9 屋顶防水层 ---
def gen_roof():
    W = H = 512
    arr = np.full((H, W, 3), (44, 48, 58), dtype=np.float32)
    arr += (np.random.RandomState(9).randn(H, W, 1) * 6.0)
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")
    for x in range(0, W, 64):
        d.line((x, 0, x, H), fill=(26, 28, 36, 170), width=3)
    for y in range(0, H, 128):
        d.line((0, y, W, y), fill=(26, 28, 36, 120), width=2)
    for _ in range(24):
        x = random.randint(0, W); y = random.randint(0, H)
        d.ellipse((x, y, x + random.randint(30, 90), y + random.randint(20, 60)), fill=(70, 74, 86, 40))
    img.save(os.path.join(ASSETS, "hall_roof.png"))
    print("hall_roof.png", img.size)


# --- 13.10 远景楼群（夜景窗格，贴在大方块上）---
def gen_distant():
    W = H = 512
    arr = np.full((H, W, 3), (20, 24, 36), dtype=np.float32)
    img = Image.fromarray(arr.astype(np.uint8))
    d = ImageDraw.Draw(img)
    rnd = random.Random(77)
    cols, rows = 30, 38
    cw, ch = W / cols, H / rows
    for r in range(rows):
        for c in range(cols):
            if rnd.random() < 0.46:
                continue
            x0 = c * cw + cw * 0.26; y0 = r * ch + ch * 0.26
            x1 = (c + 1) * cw - cw * 0.26; y1 = (r + 1) * ch - ch * 0.26
            k = rnd.random()
            if k < 0.62:
                col = (rnd.randint(215, 250), rnd.randint(180, 216), rnd.randint(104, 142))
            elif k < 0.85:
                col = (rnd.randint(184, 218), rnd.randint(202, 230), rnd.randint(218, 244))
            else:
                col = (rnd.randint(232, 250), rnd.randint(152, 182), rnd.randint(86, 114))
            d.rectangle((x0, y0, x1, y1), fill=col)
    img.save(os.path.join(ASSETS, "hall_distant.png"))
    print("hall_distant.png", img.size)


# --- 13.11 立柱 / 灯杆用的竖向渐变（假的圆柱明暗）---
def gen_column():
    W = H = 64
    u = np.linspace(0.0, 1.0, W)[None, :]
    shade = 0.42 + 0.58 * np.exp(-((u - 0.36) / 0.26) ** 2)
    arr = np.zeros((H, W, 3), dtype=np.float32)
    base = np.array([196, 198, 208], np.float32)
    arr += shade[:, :, None] * base[None, None, :]
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    img.save(os.path.join(ASSETS, "hall_column.png"))
    print("hall_column.png", img.size)


if __name__ == "__main__":
    gen_ext_front()
    gen_ext_front_top()
    gen_ext_side()
    gen_ext_back()
    gen_sign()
    gen_canopy_under()
    gen_canopy_fascia()
    gen_plaza()
    gen_skylight()
    gen_roof()
    gen_distant()
    gen_column()
    gen_floor()
    gen_wall()
    gen_ceiling()
    gen_curtain()
    gen_window()
    gen_barrier()
    gen_table_apron()
    gen_poster("poster1.png", "乒乓球", "TABLE TENNIS", (22, 70, 160), (240, 190, 40))
    gen_poster("poster2.png", "深大体育", "SZU SPORTS", (36, 44, 110), (220, 70, 60))
    gen_banner()
    gen_glow()
    gen_highlight()
    gen_ui()
    print("done")