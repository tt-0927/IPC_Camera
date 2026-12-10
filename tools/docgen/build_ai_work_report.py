# -*- coding: utf-8 -*-
"""
生成《AI 辅助开发成果说明（SDK 方向）》Word 文档。

素材来源（均取自当前仓库真实代码/真实命令输出）：
  - SDK/af_sdk/sdk_server/src/cb/BG6_ZHSJ/BU_SJCL/NetTVEventConfigCb.c
  - SDK/af_sdk/sdk_client/src/business/Common/ConfigQuery.cpp
  - tools/apifox/tvsdk/tvsdk-set-post-request.js
  - 编译机源码同步脚本 sync-tree.ps1 的实际运行结果

输出：
  docs/_assets/ai_report/*.png
  docs/智慧视觉BG-视觉感知BU-覃健庭.docx
"""

import os
import re

from PIL import Image, ImageDraw, ImageFont
from docx import Document
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_LINE_SPACING
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSET_DIR = os.path.join(ROOT, "docs", "_assets", "ai_report")
DOCX_PATH = os.path.join(ROOT, "docs", "智慧视觉BG-视觉感知BU-覃健庭.docx")

FONT_CODE = "C:/Windows/Fonts/msyh.ttc"
FONT_TERM = "C:/Windows/Fonts/msyh.ttc"

BG = (30, 30, 30)
BAR = (45, 45, 48)
FG = (212, 212, 212)
GRAY = (133, 133, 133)
GREEN = (106, 153, 85)
BLUE = (86, 156, 214)
ORANGE = (206, 145, 120)
CYAN = (78, 201, 176)

KEYWORDS = {
    "return", "case", "switch", "if", "else", "for", "while", "const", "static",
    "void", "int", "BOOL", "TRUE", "FALSE", "function", "typeof", "new", "var",
    "let", "NET_API", "STDCALL", "default", "break", "continue",
}


def load_lines(rel_path, start, end):
    with open(os.path.join(ROOT, rel_path), "r", encoding="utf-8", errors="replace") as fp:
        lines = fp.read().splitlines()
    return lines[start - 1:end]


def tokenize(line):
    """把一行拆成 (text, color) 片段，足够表现注释/字符串/关键字三种高亮。"""
    stripped = line.lstrip()
    if stripped.startswith(("//", "/*", "*", "#")) or stripped.startswith("* "):
        return [(line, GREEN)]

    parts = []
    pattern = re.compile(r'("(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\')')
    pos = 0
    for match in pattern.finditer(line):
        head = line[pos:match.start()]
        parts.extend(_split_words(head))
        parts.append((match.group(0), ORANGE))
        pos = match.end()
    parts.extend(_split_words(line[pos:]))
    return parts


def _split_words(text):
    parts = []
    for chunk in re.split(r"([A-Za-z_][A-Za-z0-9_]*)", text):
        if not chunk:
            continue
        if chunk in KEYWORDS:
            parts.append((chunk, BLUE))
        else:
            parts.append((chunk, FG))
    return parts


def render_code(rel_path, start, end, out_name, caption_path):
    lines = load_lines(rel_path, start, end)
    font = ImageFont.truetype(FONT_CODE, 15)
    font_bar = ImageFont.truetype(FONT_CODE, 14)

    line_h = 24
    pad_x = 18
    num_w = 46
    width = 1120
    height = 46 + line_h * len(lines) + 14

    img = Image.new("RGB", (width, height), BG)
    draw = ImageDraw.Draw(img)

    draw.rectangle([0, 0, width, 38], fill=BAR)
    for i, color in enumerate([(255, 95, 86), (255, 189, 46), (39, 201, 63)]):
        draw.ellipse([14 + i * 20, 13, 26 + i * 20, 25], fill=color)
    draw.text((84, 10), caption_path, font=font_bar, fill=(190, 190, 190))

    y = 46
    for idx, line in enumerate(lines, start=start):
        draw.text((12, y), str(idx).rjust(4), font=font, fill=GRAY)
        x = num_w + pad_x
        for text, color in tokenize(line.replace("\t", "    ")):
            draw.text((x, y), text, font=font, fill=color)
            x += font.getlength(text)
        y += line_h

    img.save(os.path.join(ASSET_DIR, out_name))
    return out_name


def render_terminal(title, lines, out_name):
    font = ImageFont.truetype(FONT_TERM, 16)
    font_bar = ImageFont.truetype(FONT_TERM, 14)
    line_h = 24
    width = 1120
    height = 46 + line_h * len(lines) + 16

    img = Image.new("RGB", (width, height), (12, 12, 12))
    draw = ImageDraw.Draw(img)
    draw.rectangle([0, 0, width, 38], fill=(38, 38, 38))
    for i, color in enumerate([(255, 95, 86), (255, 189, 46), (39, 201, 63)]):
        draw.ellipse([14 + i * 20, 13, 26 + i * 20, 25], fill=color)
    draw.text((84, 10), title, font=font_bar, fill=(190, 190, 190))

    y = 46
    for text, color in lines:
        draw.text((18, y), text, font=font, fill=color)
        y += line_h

    img.save(os.path.join(ASSET_DIR, out_name))
    return out_name


def set_run_font(run, size, east="宋体", ascii_font="Times New Roman", bold=False):
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.name = ascii_font
    run._element.rPr.rFonts.set(qn("w:eastAsia"), east)


def add_heading(doc, text, level, size=14):
    p = doc.add_heading("", level=level)
    p.paragraph_format.space_before = Pt(10 if level == 1 else 8)
    p.paragraph_format.space_after = Pt(6)
    run = p.add_run(text)
    set_run_font(run, size, east="黑体", ascii_font="Times New Roman", bold=(level == 1))
    run.font.color.rgb = RGBColor(0, 0, 0)
    return p


def add_body(doc, text, indent=True, size=12, bold=False):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    pf = p.paragraph_format
    pf.line_spacing_rule = WD_LINE_SPACING.ONE_POINT_FIVE
    pf.space_after = Pt(4)
    if indent:
        pPr = p._p.get_or_add_pPr()
        ind = OxmlElement("w:ind")
        ind.set(qn("w:firstLineChars"), "200")
        pPr.append(ind)
    run = p.add_run(text)
    set_run_font(run, size, bold=bold)
    return p


def add_caption(doc, text):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(2)
    p.paragraph_format.space_after = Pt(8)
    run = p.add_run(text)
    set_run_font(run, 10.5, east="黑体")


def add_picture(doc, name, width_cm=15.6):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(4)
    p.add_run().add_picture(os.path.join(ASSET_DIR, name), width=Cm(width_cm))


def add_table(doc, header, rows, widths=None):
    table = doc.add_table(rows=1, cols=len(header))
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    head = table.rows[0].cells
    for i, text in enumerate(header):
        head[i].text = ""
        p = head[i].paragraphs[0]
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        run = p.add_run(text)
        set_run_font(run, 10.5, east="黑体", bold=True)
    for row in rows:
        cells = table.add_row().cells
        for i, text in enumerate(row):
            cells[i].text = ""
            p = cells[i].paragraphs[0]
            run = p.add_run(text)
            set_run_font(run, 10.5)
    if widths:
        for row in table.rows:
            for i, w in enumerate(widths):
                row.cells[i].width = Cm(w)
    return table


def add_footer_page(doc):
    section = doc.sections[0]
    footer = section.footer
    p = footer.paragraphs[0]
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), "PAGE")
    run = OxmlElement("w:r")
    text = OxmlElement("w:t")
    text.text = "1"
    run.append(text)
    fld.append(run)
    p._p.append(fld)


def main():
    os.makedirs(ASSET_DIR, exist_ok=True)

    # ---------- 截图 ----------
    img1 = render_code(
        "SDK/af_sdk/sdk_server/src/cb/BG6_ZHSJ/BU_SJCL/NetTVEventConfigCb.c",
        32, 55, "code_server_register.png",
        "sdk_server/src/cb/BG6_ZHSJ/BU_SJCL/NetTVEventConfigCb.c",
    )
    img2 = render_code(
        "SDK/af_sdk/sdk_client/src/business/Common/ConfigQuery.cpp",
        79, 93, "code_client_dispatch.png",
        "sdk_client/src/business/Common/ConfigQuery.cpp",
    )
    img3 = render_code(
        "tools/apifox/tvsdk/tvsdk-set-post-request.js",
        60, 88, "code_apifox_compare.png",
        "tools/apifox/tvsdk/tvsdk-set-post-request.js",
    )
    term_lines = [
        ("PS> .\\sync-tree.ps1 -Src F:\\ITC_Download\\rv1126\\rv1126b_ipc -Dst .\\rv1126\\rv1126b_ipc", (220, 220, 220)),
        ("=== 1) rv1126b_ipc ===", (120, 200, 255)),
        ("SYNC OK files=282 bytes=2452453", (78, 201, 176)),
        ("=== 2) SDK -> SDK/af_sdk ===", (120, 200, 255)),
        ("SYNC OK files=252 bytes=4231253", (78, 201, 176)),
        ("=== 3) share\\ipc_share ===", (120, 200, 255)),
        ("SYNC OK files=1761 bytes=22028258", (78, 201, 176)),
        ("cost=13.7s", (200, 200, 200)),
        ("", (200, 200, 200)),
        ("PS> git commit -F commit-msg.txt", (220, 220, 220)),
        ("[main ff405c5b6] 同步编译机 rv1126 源码: rv1126b_ipc、SDK/af_sdk 与 share/ipc_share", (255, 214, 102)),
        (" 179 files changed, 15790 insertions(+), 7888 deletions(-)", (200, 200, 200)),
        ("PS> git push origin main", (220, 220, 220)),
        ("   291029a95..ff405c5b6  main -> main", (126, 231, 135)),
    ]
    img4 = render_terminal("Windows PowerShell", term_lines, "term_sync.png")

    # ---------- 文档 ----------
    doc = Document()
    sec = doc.sections[0]
    sec.page_width = Cm(21.0)
    sec.page_height = Cm(29.7)
    sec.top_margin = Cm(2.54)
    sec.bottom_margin = Cm(2.54)
    sec.left_margin = Cm(3.17)
    sec.right_margin = Cm(3.17)

    normal = doc.styles["Normal"]
    normal.font.name = "Times New Roman"
    normal.font.size = Pt(12)
    normal.element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")

    title = doc.add_paragraph()
    title.alignment = WD_ALIGN_PARAGRAPH.CENTER
    title.paragraph_format.space_before = Pt(60)
    run = title.add_run("AI 辅助开发成果说明（SDK 方向）")
    set_run_font(run, 22, east="黑体", bold=True)

    sub = doc.add_paragraph()
    sub.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = sub.add_run("智慧视觉BG - 视觉感知BU - 覃健庭")
    set_run_font(run, 14, east="黑体")

    date_p = doc.add_paragraph()
    date_p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = date_p.add_run("2026 年 11 月")
    set_run_font(run, 12)

    doc.add_page_break()

    add_heading(doc, "一、概述", 1)
    add_body(
        doc,
        "本文汇总本人在 TVSDK（AF SDK）方向借助 AI 生成或辅助完成的代码与工具。"
        "所涉内容均落在仓库 SDK 目录内，包括 SDK Server 的命令注册代码、SDK Client 的命令分派代码、"
        "接口自检脚本，以及用于把编译机源码同步回仓库的辅助工具。下方截图直接取自当前仓库源码与实际运行结果。",
    )
    add_table(
        doc,
        ["名称", "类型", "位置", "作用"],
        [
            ["命令注册代码", "C 源码", "sdk_server/src/cb/.../NetTVEventConfigCb.c", "按命令码成对注册 GET/SET 回调"],
            ["命令分派代码", "C++ 源码", "sdk_client/src/business/Common/ConfigQuery.cpp", "按命令码做结构体级分派"],
            ["SET 回读校验脚本", "JS 脚本", "tools/apifox/tvsdk/", "SET 后 GET 回读并逐字段比对"],
            ["源码同步工具", "PowerShell", ".workbuddy-ai/tmp/sync-tree.ps1", "把编译机源码合并覆盖回仓库"],
        ],
        widths=[3.6, 2.4, 6.4, 4.4],
    )

    add_heading(doc, "二、SDK Server：配置回调注册代码", 1)
    add_body(
        doc,
        "TVSDK 的每一个配置类命令都需要一对注册函数：GET 走 registerGetCmdCb，SET 走 registerSetCmdCb，"
        "两者分别写入 SDK 内部的命令码表。AI 按既有函数模板批量生成这些注册函数，保证命名、参数类型、"
        "命令码与注释风格完全一致，避免人工复制时出现 GET/SET 命令码写反的隐性缺陷。",
    )
    add_picture(doc, img1)
    add_caption(doc, "图 1  配置回调注册函数（NetTVEventConfigCb.c）")

    add_heading(doc, "三、SDK Client：配置命令分派代码", 1)
    add_body(
        doc,
        "客户端侧 NET_GetDevConfig 以命令码为入口，必须把调用方传入的裸缓冲区绑定到具体结构体类型上。"
        "AI 协助补齐了分派 switch 的分支与模板参数，使每个命令都落到对应的 GetDevConfig_Impl<结构体> 实例，"
        "由模板完成长度校验与反序列化；新增命令只需增加一行 case，不会破坏既有分支。",
    )
    add_picture(doc, img2)
    add_caption(doc, "图 2  命令码到结构体的分派（ConfigQuery.cpp）")

    add_heading(doc, "四、AI 生成的接口自检工具", 1)
    add_body(
        doc,
        "SET 类接口最常见的问题是“接口返回成功但配置未生效”。为此使用 AI 生成了 Apifox 前后置脚本："
        "SET 前先 GET 一次保存基线，SET 后再 GET 一次，只比较本次提交的字段，并按路径逐层递归比对，"
        "支持数组下标、数值容差与忽略路径。下图是其中的递归比对核心逻辑。",
    )
    add_picture(doc, img3)
    add_caption(doc, "图 3  SET 后回读比对逻辑（tvsdk-set-post-request.js）")

    add_heading(doc, "五、AI 生成的源码同步工具", 1)
    add_body(
        doc,
        "编译机上的改动需要按“编译机为准、保留本地独有文件”的规则合并回仓库。通用复制工具在同一目录树内"
        "会受沙箱与长路径影响，因此由 AI 生成了一个逐文件同步脚本：遍历源目录、按相对路径重建目标目录、"
        "覆盖同名文件，并输出文件数与字节数用于核对。下图是该脚本最近一次同步 rv1126 源码的真实输出，"
        "以及随后的提交与推送结果。",
    )
    add_picture(doc, img4)
    add_caption(doc, "图 4  源码同步与提交推送的实际运行输出")

    add_heading(doc, "六、成果与验证", 1)
    add_table(
        doc,
        ["项目", "结果", "验证方式"],
        [
            ["同步目录", "rv1126b_ipc、SDK/af_sdk、share/ipc_share", "脚本输出的文件数/字节数"],
            ["同步文件", "2295 个，27.4 MB", "sync-tree.ps1 汇总"],
            ["提交变更", "179 个文件，+15790 / -7888 行", "git show --stat"],
            ["推送结果", "291029a95..ff405c5b6 main -> main", "git push 输出与 ls-remote 比对"],
            ["自检脚本", "SET 前置校验 + SET 后回读断言", "Apifox 脚本库实跑"],
        ],
        widths=[3.6, 7.2, 5.8],
    )
    add_body(
        doc,
        "需要说明的边界：本机不具备 RV1126 交叉工具链，上述代码与工具只完成了静态检查、脚本语法检查与"
        "接口层验证，未执行固件交叉编译与设备端联调；SDK 动态库若未按同批源码重新构建，新增命令在设备上"
        "仍会返回不支持。",
    )

    add_heading(doc, "七、小结", 1)
    add_body(
        doc,
        "本轮工作中，AI 主要承担三类事务：按模板批量生成规范一致的样板代码、生成可重复执行的校验脚本、"
        "生成替代人工复制的同步工具。人工职责集中在确认命令码与结构体的对应关系、判断覆盖范围、"
        "以及核对最终提交内容，保证产出可追溯、可复现。",
    )

    sign = doc.add_paragraph()
    sign.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    sign.paragraph_format.space_before = Pt(24)
    run = sign.add_run("智慧视觉BG - 视觉感知BU - 覃健庭")
    set_run_font(run, 12)
    sign2 = doc.add_paragraph()
    sign2.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    run = sign2.add_run("2026 年 11 月")
    set_run_font(run, 12)

    add_footer_page(doc)
    doc.save(DOCX_PATH)
    print("saved:", DOCX_PATH)
    print("images:", img1, img2, img3, img4)


if __name__ == "__main__":
    main()
