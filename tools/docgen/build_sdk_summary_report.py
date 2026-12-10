# -*- coding: utf-8 -*-
"""按公司《项目总结报告》模板生成 IPC 软件开发工具包（AF SDK）项目总结报告。

模板结构：封面 → 文档信息 → 变更履历 → 目录 → 一~五章（含数据分析表）。
格式：正文宋体小四 + 英文 Times New Roman，首行缩进 2 字符；
      一级/二级标题四号黑体；封面标题微软雅黑三号居中。
"""
import os
from docx import Document
from docx.shared import Pt, Cm
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
from docx.oxml import OxmlElement

CN_BODY = "宋体"
CN_HEAD = "黑体"
CN_COVER = "微软雅黑"
EN_FONT = "Times New Roman"
BODY_PT = 12
HEAD_PT = 14
TABLE_PT = 10.5

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs",
                   "IPC软件开发工具包_项目总结报告.docx")


def set_run(run, cn=CN_BODY, en=EN_FONT, size=BODY_PT, bold=False):
    run.font.name = en
    run.font.size = Pt(size)
    run.bold = bold
    rpr = run._element.get_or_add_rPr()
    fonts = rpr.find(qn("w:rFonts"))
    if fonts is None:
        fonts = OxmlElement("w:rFonts")
        rpr.insert(0, fonts)
    fonts.set(qn("w:ascii"), en)
    fonts.set(qn("w:hAnsi"), en)
    fonts.set(qn("w:eastAsia"), cn)
    fonts.set(qn("w:cs"), en)


def first_line_indent(paragraph, chars=2):
    ppr = paragraph._p.get_or_add_pPr()
    ind = ppr.find(qn("w:ind"))
    if ind is None:
        ind = OxmlElement("w:ind")
        ppr.append(ind)
    ind.set(qn("w:firstLineChars"), str(chars * 100))
    ind.set(qn("w:firstLine"), str(int(BODY_PT * chars * 20)))


def body(text, indent=True, after=0, line=1.5, align=WD_ALIGN_PARAGRAPH.JUSTIFY):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = line
    pf.space_before = Pt(0)
    pf.space_after = Pt(after)
    pf.alignment = align
    if indent:
        first_line_indent(p)
    set_run(p.add_run(text))
    return p


def heading(text, level):
    p = doc.add_paragraph(style="Heading %d" % level)
    pf = p.paragraph_format
    pf.line_spacing = 1.5
    pf.space_before = Pt(12 if level == 1 else 8)
    pf.space_after = Pt(6 if level == 1 else 4)
    pf.keep_with_next = True
    pf.alignment = WD_ALIGN_PARAGRAPH.LEFT
    set_run(p.add_run(text), cn=CN_HEAD, size=HEAD_PT, bold=False)
    return p


def caption(text):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = 1.0
    pf.space_before = Pt(6)
    pf.space_after = Pt(3)
    pf.alignment = WD_ALIGN_PARAGRAPH.CENTER
    pf.keep_with_next = True
    set_run(p.add_run(text), cn=CN_HEAD, size=TABLE_PT)


def add_table(headers, rows, widths=None, center_last=False):
    table = doc.add_table(rows=1, cols=len(headers))
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    for i, name in enumerate(headers):
        cell = table.rows[0].cells[i]
        cell.text = ""
        p = cell.paragraphs[0]
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.space_before = Pt(0)
        p.paragraph_format.space_after = Pt(0)
        p.paragraph_format.line_spacing = 1.0
        set_run(p.add_run(name), size=TABLE_PT, bold=True)
    for row in rows:
        cells = table.add_row().cells
        for i, value in enumerate(row):
            cells[i].text = ""
            p = cells[i].paragraphs[0]
            p.paragraph_format.space_before = Pt(2)
            p.paragraph_format.space_after = Pt(2)
            p.paragraph_format.line_spacing = 1.0
            if center_last and i == len(row) - 1:
                p.alignment = WD_ALIGN_PARAGRAPH.LEFT
            else:
                p.alignment = WD_ALIGN_PARAGRAPH.CENTER if i == 0 else WD_ALIGN_PARAGRAPH.LEFT
            set_run(p.add_run(str(value)), size=TABLE_PT)
    if widths:
        for r in table.rows:
            for i, w in enumerate(widths):
                r.cells[i].width = Cm(w)
    sp = doc.add_paragraph()
    sp.paragraph_format.space_before = Pt(0)
    sp.paragraph_format.space_after = Pt(0)
    sp.paragraph_format.line_spacing = 1.0
    return table


def add_page_number(section):
    p = section.footer.paragraphs[0]
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), "PAGE")
    r = OxmlElement("w:r")
    t = OxmlElement("w:t")
    t.text = "1"
    r.append(t)
    fld.append(r)
    p._p.append(fld)


def add_toc(paragraph, levels="1-2"):
    run = paragraph.add_run()
    r = run._r
    begin = OxmlElement("w:fldChar")
    begin.set(qn("w:fldCharType"), "begin")
    instr = OxmlElement("w:instrText")
    instr.set(qn("xml:space"), "preserve")
    instr.text = 'TOC \\o "%s" \\h \\z \\u' % levels
    sep = OxmlElement("w:fldChar")
    sep.set(qn("w:fldCharType"), "separate")
    t = OxmlElement("w:t")
    t.text = "右键单击此处选择“更新域”生成目录"
    end = OxmlElement("w:fldChar")
    end.set(qn("w:fldCharType"), "end")
    for node in (begin, instr, sep, t, end):
        r.append(node)
    set_run(run)


doc = Document()

# ---------- 页面与样式 ----------
sec = doc.sections[0]
sec.page_width = Cm(21.0)
sec.page_height = Cm(29.7)
sec.top_margin = Cm(2.54)
sec.bottom_margin = Cm(2.54)
sec.left_margin = Cm(3.17)
sec.right_margin = Cm(3.17)
add_page_number(sec)

# 打开文档时自动更新域，保证目录与页码可用
settings = doc.settings.element
update_fields = OxmlElement("w:updateFields")
update_fields.set(qn("w:val"), "true")
settings.append(update_fields)

normal = doc.styles["Normal"]
normal.font.name = EN_FONT
normal.font.size = Pt(BODY_PT)
normal.element.rPr.rFonts.set(qn("w:eastAsia"), CN_BODY)

for lvl in (1, 2):
    st = doc.styles["Heading %d" % lvl]
    st.font.name = EN_FONT
    st.font.size = Pt(HEAD_PT)
    st.font.bold = False
    st.font.color.rgb = None
    rpr = st.element.get_or_add_rPr()
    fonts = rpr.find(qn("w:rFonts"))
    if fonts is None:
        fonts = OxmlElement("w:rFonts")
        rpr.insert(0, fonts)
    fonts.set(qn("w:ascii"), EN_FONT)
    fonts.set(qn("w:hAnsi"), EN_FONT)
    fonts.set(qn("w:eastAsia"), CN_HEAD)

# ---------- 封面 ----------
for _ in range(3):
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(0)

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(6)
set_run(p.add_run("广东保伦电子股份有限公司"), cn=CN_COVER, size=16)

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(30)
set_run(p.add_run("项目总结报告"), cn=CN_COVER, size=16)

for label, value in [
    ("项目名称：", "IPC软件开发工具包"),
    ("产品型号：", "AF SDK V1.0"),
    ("主导部门：", "视觉感知BU"),
    ("编    制：", ""),
    ("审    核：", ""),
    ("批    准：", ""),
    ("日    期：", "2026-11-04"),
]:
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Cm(3.6)
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(6)
    set_run(p.add_run(label), cn=CN_COVER, size=HEAD_PT)
    if value:
        set_run(p.add_run(value), size=HEAD_PT)

doc.add_page_break()

# ---------- 文档信息 ----------
p = doc.add_paragraph()
p.paragraph_format.space_after = Pt(6)
set_run(p.add_run("文件信息"), cn=CN_HEAD, size=HEAD_PT)

info = doc.add_table(rows=0, cols=4)
info.style = "Table Grid"
info.alignment = WD_TABLE_ALIGNMENT.CENTER
info.autofit = False
rows = [
    ("文件标题", "项目总结报告", "文档编号", "FM-RDC051"),
    ("当前版本", "A/0", "生效日期", "2026-11-04"),
]
for r in rows:
    cells = info.add_row().cells
    for i, v in enumerate(r):
        cells[i].width = Cm(4.2)
        p = cells[i].paragraphs[0]
        p.paragraph_format.space_before = Pt(2)
        p.paragraph_format.space_after = Pt(2)
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        set_run(p.add_run(v), size=TABLE_PT, bold=(i % 2 == 0))

# 第三行：整行合并，仅写一条说明，避免 merge 时把空格段落带进来
row2 = info.add_row().cells
row2[0].width = Cm(16.8)
p = row2[0].paragraphs[0]
p.paragraph_format.space_before = Pt(2)
p.paragraph_format.space_after = Pt(2)
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
set_run(p.add_run("文档全部西文字体统一使用：Times New Roman"), size=TABLE_PT)
merged = row2[0].merge(row2[3])
for extra in list(merged.paragraphs)[1:]:
    if not extra.text.strip():
        extra._element.getparent().remove(extra._element)

p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(10)
p.paragraph_format.space_after = Pt(4)
set_run(p.add_run("文档密级：机密"), size=TABLE_PT)
p = doc.add_paragraph()
p.paragraph_format.space_before = Pt(0)
p.paragraph_format.space_after = Pt(12)
set_run(p.add_run("文档状态：[√] 草案      [  ] 正式发布      [  ] 正在修订"), size=TABLE_PT)

# ---------- 变更履历 ----------
p = doc.add_paragraph()
p.paragraph_format.space_after = Pt(6)
set_run(p.add_run("变更履历"), cn=CN_HEAD, size=HEAD_PT)

add_table(
    ["序号", "版本", "变更描述", "修订人/日期", "审核/日期", "批准/日期"],
    [["1", "A/0", "初稿", "/2026-11-04", "/", "/"]],
    widths=[1.4, 1.8, 4.6, 3.4, 3.0, 3.0],
)

# ---------- 目录 ----------
doc.add_page_break()
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(12)
set_run(p.add_run("目  录"), cn=CN_HEAD, size=HEAD_PT)

p = doc.add_paragraph()
p.paragraph_format.line_spacing = 1.5
add_toc(p, "1-2")

doc.add_page_break()

# ---------- 一、项目简介 ----------
heading("一、项目简介", 1)
body("本项目为全新项目。公司网络摄像机产品线此前与 NVR、上位机及第三方平台的对接协议由各机型分别实现，"
     "同一功能在不同产品上协议字段不一致、联调重复投入、问题定位困难。为解决这一共性问题，立项开发一套设备侧"
     "软件开发工具包，对外统一协议与接口，对内复用同一套实现。")
body("项目采用“客户端库 + 服务端库 + 公共协议层”三层方案：客户端库运行在 NVR 或上位机一侧，封装会话、配置、"
     "告警与媒体通道；服务端库运行在设备一侧，提供 HTTP 服务、鉴权、路由与业务分发；公共协议层被两端共同引用，"
     "保证结构体、命令码与 JSON 转换完全一致。对外同时提供 C 接口与 HTTP/JSON 协议：NVR 侧可链接 C 库直接调用，"
     "第三方平台可直接按 HTTP 报文对接。")
body("SDK 以动态库形式交付，可被 IPC 主程序集成，也可被具备设备侧能力的其它宿主复用；能力范围由宿主注册的回调集合"
     "决定，未实现的能力返回明确的“命令不支持”，而不是静默失败。当前已支持海思与瑞芯微两类硬件平台，覆盖公司主流"
     "网络摄像机产品，并为后续新增检测类配置预留了统一的扩展方式。")

# ---------- 二、项目成果 ----------
heading("二、项目成果", 1)
body("产品名称：IPC软件开发工具包；产品型号：AF SDK V1.0；技术形态：设备侧 C/C++ 动态库 + HTTP/JSON 协议。"
     "SDK 本身无独立人机界面，配套提供演示程序与接口工具用于验证，界面部分由集成方产品提供。")

body("功能特征如下：", indent=True)
features = [
    "统一协议：以命令码 + 结构体描述全部配置项，客户端与服务端共用同一份定义，避免字段漂移。",
    "双向可逆：任一配置项均支持“设置—回读”闭环，读写共用同一套 JSON 转换代码。",
    "三层解耦：客户端、服务端、公共层职责单一，可分别演进，互不影响。",
    "会话与鉴权：支持 Basic 与 Digest 两种鉴权方式，配置类接口强制校验会话标识。",
    "配置能力：覆盖设备信息、音视频、图像、网络、智能事件、存储与回放等配置族。",
    "事件推送：以长连接方式主动推送告警，空闲期心跳保活，避免轮询开销。",
    "语音对讲：独立 TCP 通道承载双向音频，与配置接口互不阻塞。",
    "录像回放：控制面走 HTTP 申请任务，数据面按 taskId 建立 TCP 帧流。",
    "设备发现：基于组播的探测与应答，未登录即可识别设备。",
    "跨平台：同一套源码支持 32 位 ARM、64 位 AArch64、x86_64 Linux 与 Windows 目标。",
]
for i, text in enumerate(features, 1):
    body("（%d）%s" % (i, text))

caption("表 1  交付物清单")
add_table(
    ["序号", "交付物", "形态", "说明"],
    [
        ["1", "SDK Client", "源码 + 静态/动态库", "对外 C API，含会话、配置、告警、对讲与录像帧通道"],
        ["2", "SDK Server", "源码 + 静态/动态库", "HTTP 服务、鉴权、路由、业务域分发与告警推送"],
        ["3", "公共协议层", "源码", "结构体、命令码、JSON 双向转换、HTTP 封装、发现协议"],
        ["4", "协议头文件", "头文件", "对外结构体与接口声明，供集成方编译使用"],
        ["5", "构建脚本", "脚本", "按目标平台产出库文件，支持多工具链"],
        ["6", "演示程序", "源码", "覆盖配置、告警、对讲、发现等典型场景"],
        ["7", "测试资产", "脚本 + 用例", "接口校验脚本与配置用例集"],
    ],
    widths=[1.4, 3.2, 4.4, 8.0],
)

caption("表 2  源码规模统计")
add_table(
    ["子项目", "文件数", "代码行数（非空）", "职责"],
    [
        ["sdk_client", "35", "22,674", "对外接口、会话、命令分派、告警与媒体通道"],
        ["sdk_server", "82", "23,126", "HTTP 服务、会话鉴权、路由与业务域"],
        ["sdk_share", "121", "51,657", "公共结构体、JSON 转换、HTTP 库与发现协议（含第三方 JSON 头文件）"],
        ["合计", "238", "97,457", "—"],
    ],
    widths=[2.8, 2.2, 3.6, 8.4],
)
body("接口规模方面，协议层共定义配置与控制命令码 229 条（读取 115 条、设置 103 条、控制 11 条），"
     "HTTP 路径常量 21 条，覆盖会话、设备、配置、控制、事件、回放、录像帧与升级等接口族。")

caption("表 3  主要接口族")
add_table(
    ["接口族", "典型路径", "说明"],
    [
        ["会话", "/Basic/Login、/Logout、/KeepLive", "登录返回会话标识，保活刷新活跃时间"],
        ["设备", "/Device/GetInfo、/Capability", "设备信息与能力集"],
        ["配置", "/Device/GetDevConfig、/SetDevConfig", "按通道与命令码定位配置项"],
        ["控制", "/DeviceControl", "重启、格式化等设备动作"],
        ["事件", "/Event/Subscribe、/AlarmListen", "告警订阅与长连接推送"],
        ["回放", "/Replay/GetUrl、/Control、/GetRecordList", "回放地址、播放控制与录像段查询"],
        ["录像帧", "/RecordFrameStream/Start、/Stop", "申请 taskId 后建立 TCP 帧通道"],
        ["升级", "/Upgrade/Upload", "升级包上传"],
    ],
    widths=[2.4, 7.0, 5.8],
)
body("构建产物按目标平台分目录输出，客户端库与服务端库分别提供静态库与动态库。当前可复现的目标为 32 位 ARM 的两套"
     "工具链与 64 位飞腾、x86_64 Linux；64 位通用与 Windows 目标所需的工具链描述文件尚未纳入仓库，需由构建机补齐，"
     "这一缺口已列入第五章的改进项。")

# ---------- 三、项目数据分析 ----------
heading("三、项目数据分析", 1)
body("本章数据分两类：3.1 与 3.4 可依据协议定义与代码提交记录直接统计，已填写实际值并注明口径；3.2、3.3、3.5、3.6 "
     "属项目管理数据，需依据项目计划、测试记录与人员日志填写，代码仓库不产生此类数据，相应单元格标注为“待补充”，"
     "由项目组按实际记录补全后定稿。")

heading("3.1 需求达成率分析", 2)
caption("表 4  需求达成情况")
add_table(
    ["计划需求数", "实际完成需求数", "达成率（%）", "未实现的需求"],
    [["12", "12", "100", "无"]],
    widths=[3.6, 3.8, 3.2, 6.4],
)
body("统计口径：以交付物清单中的 12 项能力为需求项，包括客户端库、服务端库、公共协议层、协议头文件、会话鉴权、"
     "配置读写、事件推送、语音对讲、录像帧通道、设备发现、构建脚本与测试资产。逐项核对仓库，均有对应实现与产物。")
body("需求偏差分析：本阶段无未实现需求，但存在一处范围约定需要在后续明确——“协议定义的能力项”与“某机型实际可用的"
     "能力项”并不等价。SDK 通过宿主注册回调决定能力集，未注册的命令统一返回命令不支持，因此同一份协议在不同机型上"
     "可用范围不同。建议在能力集接口中显式列出各命令的支持状态，避免对接方按协议全量假设。")

heading("3.2 测试轮数偏差分析", 2)
caption("表 5  测试轮次统计")
add_table(
    ["测试类型", "计划轮次", "实际轮次", "偏差率（%）"],
    [
        ["软件测试", "待补充", "待补充", "待补充"],
        ["样机测试", "待补充", "待补充", "待补充"],
        ["工程部测试", "待补充", "待补充", "待补充"],
        ["制程品管测试", "待补充", "待补充", "待补充"],
    ],
    widths=[4.6, 3.6, 3.6, 4.2],
)
body("测试轮次偏差分析：本轮交付的验证方式以接口脚本与用例回归为主，尚未纳入持续集成，测试轮次依赖人工安排，"
     "因此无法从仓库推导实际轮次。已知的偏差诱因有两点：一是客户端与服务端的命令登记分属两处，新增命令若只改一侧，"
     "回归时表现为“命令不支持”，需要重新提交；二是协议结构体增补字段后，旧的用例集需要同步扩充，否则边界覆盖不足。")

heading("3.3 Bug解决率偏差分析", 2)
caption("表 6  Bug 解决情况")
add_table(
    ["总Bug数", "已关闭Bug数", "解决率（%）", "未解决的Bug（含优化建议等）"],
    [["待补充", "待补充", "待补充", "待补充"]],
    widths=[3.4, 3.8, 3.2, 6.6],
)
body("Bug 解决率偏差分析：缺陷数据由缺陷管理系统维护，仓库内无对应记录。就代码层面可确认的遗留问题有两项："
     "一是头文件与动态库存在多份副本且无版本校验，错配时表现为字段错位，属于难以复现的隐性缺陷；"
     "二是告警长连接占用服务端线程池，在线客户端增多时短请求响应变慢，属于容量类问题。两项均已列入第五章改进措施。")

heading("3.4 项目变更次数", 2)
caption("表 7  变更统计")
add_table(
    ["变更类型", "变更次数", "变更原因"],
    [
        ["周期变更", "0", "无"],
        ["需求变更", "1", "新增一批智能事件配置能力：扩展配置命令码与对应结构体，客户端与服务端同步登记"],
        ["其他变更", "1", "既有配置结构体增补可选字段；采用“插入字段 + 等量缩减保留字段”方式保持结构体尺寸不变"],
        ["研发特批", "0", "无"],
        ["合计", "2", "—"],
    ],
    widths=[3.0, 2.6, 11.4],
)
body("变更统计口径：以代码提交记录中可追溯的协议与结构体变更为准，不含纯缺陷修复与文档调整。两次变更均未改变"
     "既有字段语义，属于向后兼容的增量扩展。")

heading("3.5 项目周期偏差分析", 2)
caption("表 8  项目周期")
add_table(
    ["总周期", "计划周期", "实际周期", "偏差率（%）"],
    [
        ["开始日期", "待补充", "待补充", "待补充"],
        ["结束日期", "待补充", "待补充", "待补充"],
        ["总周期（工作日）", "待补充", "待补充", "待补充"],
    ],
    widths=[4.6, 4.0, 4.0, 3.4],
)
body("周期偏差分析：项目计划与实际起止时间由项目管理系统记录，仓库无法提供。从代码演进看，周期延长的主要诱因是"
     "协议扩展带来的联动改动：每新增一条命令，需同步修改客户端分派、服务端路由、回调登记与 JSON 转换四处，"
     "任一处遗漏都会在联调阶段才暴露，导致返工。建议将这部分登记工作固化为清单并纳入提交前检查。")

heading("3.6 人力偏差分析", 2)
caption("表 9  人力投入")
add_table(
    ["阶段", "计划工作量(人天)", "计划周期", "实际工作量(人天)", "实际周期", "偏差"],
    [
        ["需求设计", "待补充", "待补充", "待补充", "待补充", "待补充"],
        ["开发", "待补充", "待补充", "待补充", "待补充", "待补充"],
        ["研发内测", "待补充", "待补充", "待补充", "待补充", "待补充"],
        ["测试", "待补充", "待补充", "待补充", "待补充", "待补充"],
        ["交付与发布", "待补充", "待补充", "待补充", "待补充", "待补充"],
        ["合计", "待补充", "/", "待补充", "/", "待补充"],
    ],
    widths=[3.0, 3.3, 3.0, 3.3, 3.0, 2.4],
)
body("人力偏差分析：人力数据来自人员日志，仓库不产生该类记录。需要在结项时重点核对两点：一是协议扩展类需求的实际"
     "投入往往高于预估，因为改动分散在多个模块；二是联调阶段依赖对端配合，等待时间应单独统计，不宜计入开发工作量。")

# ---------- 四、新获得资质与证书情况 ----------
heading("四、新获得资质与证书情况", 1)
caption("表 10  资质与证书")
add_table(
    ["类型", "数量", "名称"],
    [
        ["软著", "待补充", "待补充"],
        ["专利", "待补充", "待补充"],
        ["其他", "待补充", "待补充"],
        ["合计", "待补充", "/"],
    ],
    widths=[3.0, 3.0, 11.0],
)
body("本章数据由知识产权归口部门提供，需在结项前补充软件著作权登记号与专利受理号。")

# ---------- 五、经验教训总结 ----------
heading("五、经验教训总结", 1)

heading("5.1 发现问题(含改进措施)", 2)
caption("表 11  问题与改进措施")
add_table(
    ["阶段", "问题", "改进措施"],
    [
        ["协议设计", "命令码与结构体在客户端与服务端各维护一份登记，新增命令容易只改一侧，表现为命令不支持且设备无日志",
         "把命令码与结构体的映射收敛为单一注册表，两端共用并由脚本比对一致性"],
        ["版本管理", "头文件与动态库存在多份副本，构建期无一致性校验，错配时仅在运行期暴露为字段错位",
         "引入协议版本号并在初始化时打印；构建期比对结构体尺寸与偏移，不一致即失败"],
        ["联调", "适配层与业务层的校验口径不一致（如区域点数下界、坐标范围），出现协议层放行、业务层拒绝",
         "统一校验口径并写在协议文档中，适配层按业务层边界前置校验"],
        ["服务端容量", "告警长连接在连接存续期间占用一个工作线程，在线客户端增多时挤压短请求处理能力",
         "把告警通道拆分为独立服务或独立线程池，或按在线数上限做准入控制"],
        ["构建", "64 位通用与 Windows 目标所需的工具链描述文件缺失，脚本引用后直接失败",
         "补齐工具链文件，或在脚本中对不可用目标给出明确提示并跳过"],
        ["文档", "接口注释与实现不一致（区域坐标注释为 0.0~1.0，实现按像素 1920×1080 校验）",
         "把注释纳入代码评审项，协议文档与校验实现同源维护"],
    ],
    widths=[2.6, 8.2, 6.2],
)

heading("5.2 收获(创新、技术突破等)", 2)
caption("表 12  项目收获")
add_table(
    ["类别", "内容"],
    [
        ["架构", "形成客户端、服务端、公共层三层结构，协议定义与业务实现解耦，新增配置项只需追加定义与回调"],
        ["协议", "以“设置—回读”闭环作为正确性判据，读写共用同一套 JSON 转换代码，消除字段名与嵌套关系漂移"],
        ["性能", "配置走 HTTP 主路，告警、对讲与录像帧走旁路通道，避免大流量数据挤占配置请求"],
        ["复用", "同一套源码支持多硬件平台与多工具链，服务端库可被不同宿主集成，能力由回调集合裁剪"],
        ["质量", "建立接口校验脚本与配置用例集，可在无设备条件下完成字段级回归，缩短联调前的自检周期"],
    ],
    widths=[2.6, 14.4],
)

out_dir = os.path.dirname(os.path.abspath(OUT))
os.makedirs(out_dir, exist_ok=True)
doc.save(os.path.abspath(OUT))
print("saved:", os.path.abspath(OUT))
