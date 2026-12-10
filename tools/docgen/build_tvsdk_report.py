# -*- coding: utf-8 -*-
"""生成《IPC 摄像机 TVSDK 项目总结报告 V3》docx（不含任何平安校园事件内容）。

格式要求：
- 正文：中文宋体小四（12pt），英文 Times New Roman 小四（12pt），首行缩进 2 字符
- 一级、二级标题：四号黑体（14pt）
- 三级标题：四号宋体（14pt）
"""
import os
from docx import Document
from docx.shared import Pt, Cm
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
from docx.oxml import OxmlElement

CN_BODY = "宋体"
CN_HEAD1 = "黑体"
CN_HEAD3 = "宋体"
EN_FONT = "Times New Roman"
BODY_PT = 12       # 小四
HEAD_PT = 14       # 四号
TABLE_PT = 10.5    # 五号

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs",
                   "IPC_TVSDK_项目总结报告_V3.docx")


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


def shade(paragraph, hex_fill="F5F5F5"):
    ppr = paragraph._p.get_or_add_pPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), hex_fill)
    ppr.append(shd)


def first_line_indent(paragraph, chars=2):
    ppr = paragraph._p.get_or_add_pPr()
    ind = ppr.find(qn("w:ind"))
    if ind is None:
        ind = OxmlElement("w:ind")
        ppr.append(ind)
    ind.set(qn("w:firstLineChars"), str(chars * 100))
    ind.set(qn("w:firstLine"), str(int(BODY_PT * chars * 20)))


def body(text, indent=True, after=0, line=1.5):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = line
    pf.space_before = Pt(0)
    pf.space_after = Pt(after)
    pf.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    if indent:
        first_line_indent(p)
    set_run(p.add_run(text))
    return p


def bullet(text):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = 1.5
    pf.space_before = Pt(0)
    pf.space_after = Pt(0)
    pf.left_indent = Cm(0.74)
    pf.first_line_indent = Cm(-0.37)
    set_run(p.add_run(text))
    return p


def heading(text, level):
    p = doc.add_paragraph(style="Heading %d" % level)
    pf = p.paragraph_format
    pf.line_spacing = 1.5
    pf.space_before = Pt(12 if level == 1 else (8 if level == 2 else 6))
    pf.space_after = Pt(6 if level == 1 else (4 if level == 2 else 3))
    pf.keep_with_next = True
    pf.alignment = WD_ALIGN_PARAGRAPH.LEFT
    cn = CN_HEAD1 if level in (1, 2) else CN_HEAD3
    set_run(p.add_run(text), cn=cn, size=HEAD_PT, bold=False)
    return p


def code_block(text):
    for line in text.split("\n"):
        p = doc.add_paragraph()
        pf = p.paragraph_format
        pf.line_spacing = 1.25
        pf.space_before = Pt(0)
        pf.space_after = Pt(0)
        pf.left_indent = Cm(0.6)
        set_run(p.add_run(line), size=TABLE_PT)
        shade(p)


def caption(text):
    p = doc.add_paragraph()
    pf = p.paragraph_format
    pf.line_spacing = 1.0
    pf.space_before = Pt(6)
    pf.space_after = Pt(3)
    pf.alignment = WD_ALIGN_PARAGRAPH.CENTER
    pf.keep_with_next = True
    set_run(p.add_run(text), cn=CN_HEAD1, size=TABLE_PT)


def add_table(headers, rows, widths=None):
    table = doc.add_table(rows=1, cols=len(headers))
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    hdr = table.rows[0].cells
    for i, name in enumerate(headers):
        hdr[i].text = ""
        p = hdr[i].paragraphs[0]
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
            p.paragraph_format.space_before = Pt(0)
            p.paragraph_format.space_after = Pt(0)
            p.paragraph_format.line_spacing = 1.0
            p.alignment = WD_ALIGN_PARAGRAPH.LEFT if i == len(row) - 1 else WD_ALIGN_PARAGRAPH.CENTER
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
    footer = section.footer
    p = footer.paragraphs[0]
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), "PAGE")
    r = OxmlElement("w:r")
    t = OxmlElement("w:t")
    t.text = "1"
    r.append(t)
    fld.append(r)
    p._p.append(fld)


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

normal = doc.styles["Normal"]
normal.font.name = EN_FONT
normal.font.size = Pt(BODY_PT)
normal.element.rPr.rFonts.set(qn("w:eastAsia"), CN_BODY)

for lvl in (1, 2, 3):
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
    fonts.set(qn("w:eastAsia"), CN_HEAD1 if lvl in (1, 2) else CN_HEAD3)

# ---------- 封面 ----------
for _ in range(4):
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(0)

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(10)
set_run(p.add_run("IPC 摄像机 TVSDK 项目总结报告"), cn=CN_HEAD1, size=22)

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(40)
set_run(p.add_run("——SDK 三层架构与 IPC 适配层实现"), size=HEAD_PT)

info_rows = [
    ("文档版本", "V3.0"),
    ("编制日期", "2026 年 11 月"),
    ("适用范围", "AF SDK（sdk_client / sdk_server / sdk_share）与 IPC TVSDK 适配层"),
    ("代码基线", "main 分支的通用架构、协议接口与适配层实现"),
    ("阅读对象", "固件开发、NVR 对接、测试与维护人员"),
]
t = doc.add_table(rows=0, cols=2)
t.style = "Table Grid"
t.alignment = WD_TABLE_ALIGNMENT.CENTER
t.autofit = False
for k, v in info_rows:
    cells = t.add_row().cells
    cells[0].width = Cm(3.2)
    cells[1].width = Cm(11.5)
    p0 = cells[0].paragraphs[0]
    p0.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p0.paragraph_format.space_before = Pt(2)
    p0.paragraph_format.space_after = Pt(2)
    set_run(p0.add_run(k), size=TABLE_PT, bold=True)
    p1 = cells[1].paragraphs[0]
    p1.paragraph_format.space_before = Pt(2)
    p1.paragraph_format.space_after = Pt(2)
    set_run(p1.add_run(v), size=TABLE_PT)

doc.add_page_break()

# ---------- 一、项目概述 ----------
heading("一、项目概述", 1)

heading("1.1 项目背景与目标", 2)
body("本项目为 IPC 摄像机提供设备侧 SDK（以下简称 TVSDK），使 NVR、上位机与第三方平台能够以统一协议完成登录、"
     "能力集查询、参数配置、设备控制、告警订阅、语音对讲与录像回放等操作。整体由 SDK Client、SDK Server 与运行在 "
     "IPC 业务进程内的 TVSDK 适配层三部分组成。")
body("项目目标可以归纳为四点：协议稳定，命令码与结构体一经发布不随意变更；命令可扩展，新增业务配置只需追加命令码、"
     "结构与回调，不修改分发主干；结构体与 JSON 双向可逆，任何配置项都能完成“设置—回读”闭环；接口可测试，能以 HTTP "
     "报文形式被自动化脚本与接口工具覆盖，而不依赖专用客户端。")

heading("1.2 交付范围", 2)
caption("表 1  交付物构成")
add_table(
    ["组成", "目录", "职责"],
    [
        ["SDK Client", "SDK/af_sdk/sdk_client", "对外 C API，封装 HTTP 请求、会话保持、告警长连接与语音/录像帧通道"],
        ["SDK Server", "SDK/af_sdk/sdk_server", "HTTP 服务、路由注册、会话与鉴权、业务分发、回调宿主接口"],
        ["公共层", "SDK/af_sdk/sdk_share", "公共结构体、JSON 双向转换、HTTP 库封装、设备发现协议"],
        ["IPC 适配层", "share/ipc_share/protocols/tvsdk", "命令码到 ActionCode 映射、结构体转换、参数校验、告警推送"],
        ["测试资产", "tools/apifox/tvsdk", "接口前置/后置校验脚本与测试用例集"],
    ],
    widths=[2.4, 6.2, 6.5],
)
body("SDK Server 以预编译动态库 libNetTVSDKServer.so 的形式随 IPC 固件发布，仓库同时保留其完整源码；IPC 侧只编译"
     "适配层，通过头文件与动态库对接。这一“源码 + 预编译库”并存的方式是本项目若干风险讨论的根源，详见第六章与第八章。")

heading("1.3 术语约定", 2)
bullet("ActionCode：IPC 内部命令码，如 AC_SET_TIME_INFO，是控制总线 CTaskManage 的索引键。")
bullet("配置命令码：SDK 对外命令码，如 NET_SET_STREAMCFG，取值定义于 NetTVSDKCommon.h。")
bullet("适配层：位于 protocols/tvsdk 的代码，负责把 SDK 回调翻译成 ActionCode 任务，并把结果翻译回 SDK 结构体。")
bullet("同步桥：适配层把异步的任务回调封装成阻塞等待结果的调用方式，超时 5000 ms。")

# ---------- 二、总体架构 ----------
heading("二、总体架构", 1)

heading("2.1 分层结构", 2)
body("系统自上而下分为调用方、SDK Client、SDK Server、IPC 适配层与 IPC 业务层五段，数据以 HTTP + JSON 承载，"
     "适配层以下则回到 IPC 原生的“命令码 + 任务对象”模型。整体调用关系如图 1 所示。")
caption("图 1  TVSDK 分层与调用关系")
code_block("NVR / 上位机\n"
           "   │  C API（NET_client*）\n"
           "   ▼\n"
           "SDK Client  ──HTTP/JSON(9008)──►  SDK Server（libNetTVSDKServer.so）\n"
           "   │                                   │ 注册回调（NET_serverRegister*Cb）\n"
           "   │                                   ▼\n"
           "   │                            IPC TVSDK 适配层（protocols/tvsdk）\n"
           "   │                                   │ ActionCode + JSON\n"
           "   │                                   ▼\n"
           "   └────────── 告警/对讲/录像帧 ◄── CTaskManage → Task → Business → 媒体/配置/存储")
body("该结构的关键约束是：SDK Server 不实现业务规则，只做协议解析、会话管理与回调分发；适配层不直接操作媒体与配置，"
     "一律经 CTaskManage 转交业务层。遵守这条约束，新增配置命令只需追加命令码、结构体、转换函数与回调四类代码，"
     "主流程无需改动。")

heading("2.2 进程与线程模型", 2)
body("SDK Server 以动态库方式链接进 IPC 的 stream 主进程，不单独占用进程。HTTP 服务由一个监听线程加固定大小线程池处理，"
     "线程池容量为 16；每个告警长连接（AlarmListen）在连接存续期间独占一个工作线程；语音对讲走独立 TCP 通道，不与 HTTP 复用。")
caption("表 2  主要对外端口与通道")
add_table(
    ["端口/通道", "用途", "说明"],
    [
        ["9008/TCP", "TVSDK HTTP 服务", "配置接口、登录与告警订阅"],
        ["9006/TCP", "语音对讲（VoiceCom）", "NVR 下发音频经 AO 播放，设备侧上行音频经该通道回传"],
        ["554/TCP", "RTSP 预览", "配置接口只返回地址，媒体不经过 SDK HTTP"],
        ["10001/TCP", "录像数据通道", "stream 向 record 进程送帧，与 SDK 无关"],
        ["/TVAPI/V1.0/Event/AlarmListen", "告警长连接", "空闲每 8 秒心跳，服务端写超时 30 秒"],
    ],
    widths=[4.6, 5.0, 5.5],
)
body("线程模型上有一处必须注意的耦合：HTTP 线程池为多线程并发，而 IPC 控制总线对每个 ActionCode 只维护一个任务实例，"
     "因此同一条命令的并发请求会在任务对象内部竞争。这一点在第八章作为首要风险展开。")

heading("2.3 请求生命周期", 2)
body("一次典型配置请求的生命周期为：调用方先以 HTTP 鉴权方式登录并取得会话标识；随后在 URL 上携带 channel、command 与"
     "session_id 调用 GetDevConfig 或 SetDevConfig；SDK Server 完成会话校验后按命令码查到业务域处理函数，再调用宿主注册的"
     "回调；适配层把结构体转换为 IPC 内部结构，包装成任务投递给 CTaskManage；业务层读写配置文件并返回结果；结果沿原路回传，"
     "由 SDK Server 组装成统一响应信封返回调用方。")

# ---------- 三、SDK 侧实现 ----------
heading("三、SDK 侧实现要点", 1)

heading("3.1 对外接口形态", 2)
body("SDK Client 对外是一组 C 接口，声明于 NetTVSDKClientInterface.h，采用 NET_API 与 NET_STDCALL 约定，包含版本查询、"
     "初始化清理、登录注销、配置读写、设备控制、告警订阅与回放等函数，便于 NVR 侧以动态库方式集成，不受调用方编译器与"
     "语言限制。SDK Server 对宿主暴露的是另一组接口，声明于 NetTVSDKServerInterface.h，以 NET_serverInit、"
     "NET_serverCleanup 以及大量 NET_serverRegister*Cb 为主，宿主通过注册回调把设备能力注入给 SDK。")
body("两组接口的职责边界清晰：Client 面向使用者，Server 面向被集成者。这一划分使得同一份 SDK Server 既能被 IPC 集成，"
     "也能被 NVR、解码器等具备设备侧能力的宿主复用。")

heading("3.2 路由与接口族", 2)
body("HTTP 路径统一以 /TVAPI/V1.0 为前缀，集中在 NetTVSDKHttpUrl.h 中定义，避免各业务模块硬编码字符串。主要接口族见表 3。")
caption("表 3  主要接口族")
add_table(
    ["接口族", "典型路径", "用途"],
    [
        ["会话", "/Basic/Login、/Logout、/KeepLive", "登录、注销与会话保活"],
        ["设备", "/Device/GetInfo、/Capability", "设备信息与能力集"],
        ["配置", "/Device/GetDevConfig、/SetDevConfig", "按 command 参数区分具体配置项"],
        ["控制", "/DeviceControl", "重启、格式化、云台等设备动作"],
        ["事件", "/Event/Subscribe、/UnSubscribe、/AlarmListen", "告警订阅与长连接推送"],
        ["回放", "/Replay/GetUrl、/Control、/GetRecordList", "回放地址、播放控制与录像段查询"],
        ["录像帧", "/RecordFrameStream/Start、/Stop", "按 taskId 建立的录像帧 TCP 通道"],
        ["下载", "/download/replay/、/download/sdk-replay/", "网页下载与 SDK 异步下载"],
        ["升级", "/Upgrade/Upload", "升级包上传"],
    ],
    widths=[2.6, 7.0, 5.5],
)

heading("3.3 会话与鉴权", 2)
body("鉴权同时支持 Basic 与 Digest 两种方式：服务端在收到未携带凭证的请求时返回 401，并在 WWW-Authenticate 中给出质询；"
     "Digest 摘要按 HA1:nonce:nc:cnonce:qop:HA2 计算，nonce 有效期 5 分钟并随请求刷新活跃时间。登录成功后返回 "
     "data.SessionId，此后所有配置类请求都必须携带 session_id：路由注册时使用了带会话校验的封装，未登录或会话失效将直接"
     "返回会话无效，而不会进入业务回调。")
body("这条约束对测试有直接影响：接口工具中若只配置了鉴权而没有先调用 Login 并把 SessionId 写入变量，配置请求会稳定失败，"
     "且失败发生在业务层之前，日志中看不到任何回调记录。")

heading("3.4 序列化与错误码", 2)
body("所有响应遵循统一信封，包含 device_name、actioncode、channel、data、return、message 六个字段，其中 data 为业务数据，"
     "channel 仅在带通道语义的响应中出现。结构体与 JSON 的互转由一组模板化的 deal 重载完成，同一份代码通过方向标志同时支持"
     "“结构体到 JSON”和“JSON 到结构体”，从而保证设置与回读使用同一套字段定义。")
caption("表 4  常用返回码")
add_table(
    ["返回码", "含义", "典型触发场景"],
    [
        ["0", "成功", "配置已下发并持久化"],
        ["101", "空指针", "宿主回调收到空缓冲区"],
        ["102", "参数错误", "枚举越界、点数不足、坐标越界、布防时间非法"],
        ["112", "命令不支持", "命令码未注册，或机型未开启对应能力宏"],
        ["124", "获取配置失败", "回读旧配置失败，常见于规则回退流程"],
        ["125", "设置配置失败", "业务层返回失败，如智能事件资源互斥"],
    ],
    widths=[2.0, 3.4, 9.5],
)

heading("3.5 客户端命令分派", 2)
body("SDK Client 的配置读写并非完全泛化：ConfigQuery.cpp 中存在两处按命令码硬分派的 switch（GET 与 SET 各一处），"
     "只有命中 case 才会把缓冲区按对应结构体模板序列化并发出请求，未命中则直接返回命令不支持且服务端无任何日志。"
     "因此新增一条配置命令时，除服务端路由与回调注册外，客户端这两处 switch 必须同步补齐，这是实践中最容易遗漏的一环。")

# ---------- 四、IPC 侧适配层 ----------
heading("四、IPC 侧 TVSDK 适配层", 1)

heading("4.1 职责边界", 2)
body("适配层由三个文件族构成：tvsdk_server 负责服务生命周期，tvsdk_callbacks 负责回调实现与注册，tvsdk_convert 负责结构体转换。"
     "其应做的事包括：命令码与 ActionCode 的对应、SDK 结构体与 IPC 结构体的双向转换、SDK 错误码与 IPC 返回码的映射、"
     "告警结构体的组装与推送。其不应做的事包括：重新实现业务规则、绕过 CTaskManage 直接修改媒体或配置。")
body("这条边界带来的好处是职责单一、易于定位问题：若回读值与设置值不一致，问题通常落在转换层；若设置被拒绝，问题通常落在"
     "校验层；若设置成功但设备行为未变化，问题通常落在业务层或媒体层。")

heading("4.2 初始化与回调注册", 2)
body("服务初始化集中在 CTvSdkServer::init()，顺序为：确定监听端口（默认取 IN_CONTROL_SDK_PROT，即 9008）；从用户管理模块"
     "取出管理员账号与密码；读取设备名称；调用 NET_serverInit 启动服务；注册全部回调；启动语音对讲服务；准备默认告警设备"
     "信息缓存；启动设备发现；订阅录像下载进度。任一环节失败都会记录日志并返回错误，由 ControlManage 决定是否整体回退。")
body("回调注册集中在 TvSdkCallbacks::register_all()，当前行首匹配的注册调用为 200 余个（全文出现 216 处，差值来自注释与"
     "非注册上下文），覆盖用户、系统、网络、音视频、智能事件、存储与回放等域。注册并非无条件执行：智能事件类回调按能力宏"
     "分组，只有定义了对应宏的机型才编入并注册，未定义该宏的机型上相关命令会返回 112（命令不支持），而不是参数错误。")
body("这一点在排障时极易误判：同一份源码、同一套命令码，在不同机型上表现不同，根因不是协议实现缺失，而是能力宏未开启。"
     "因此排查命令不支持时应先确认目标机型画像，再检查注册表。")

heading("4.3 同步桥与返回码语义", 2)
body("IPC 控制总线本身是“投递任务 + 回调结果”的异步模型，而 SDK 回调是同步返回的，两者之间由同步桥衔接：适配层构造一个"
     "共享状态对象，把结果回调注册进任务信息，投递任务后阻塞等待条件变量，最长 5000 ms；超时后置位过期标志，迟到结果被丢弃，"
     "避免访问已释放的栈对象。该设计在并发与超时两种异常下都是安全的。")
body("返回值语义上有一处历史差异需要说明：早期实现直接用 CTaskManage::execute 的返回值判断成败，而该函数在任务找到后恒定"
     "返回 0，导致业务失败被吞掉、上层看到设置成功。较新的实现改为解析任务响应 JSON 中的 Return 字段，并把参数类、区域类"
     "错误映射为 102，其余失败映射为 125，从而使设置失败能够真实上报。存量接口仍存在旧写法，需在后续版本逐步收敛。")

heading("4.4 结构体转换约定", 2)
body("转换层为每个事件提供一对函数：Fill* 把 IPC 结构体填充为 SDK 结构体，To* 执行反向转换。约定有三条：数组类字段必须先判断"
     "容量再拷贝，SDK 侧数组容量大于 IPC 实际支持数量时以 IPC 上限为准；坐标类字段不做缩放，SDK 与 IPC 使用同一套坐标系，"
     "转换即赋值；布尔字段统一转换为 0 或 1，避免不同编译器对 bool 宽度的处理差异。")
body("需要特别指出的是，IPC 侧的区域合法性判断使用固定上限 1920×1080（PosF_S::IsValid 的默认参数），而 SDK 头文件对区域坐标"
     "的注释写的是 0.0~1.0，两者语义并不一致。转换层不做缩放，因此实际以校验器为准：按真实像素坐标下发时不得超过 1920×1080。")

# ---------- 五、配置类命令的扩展方法 ----------
heading("五、配置类命令的扩展方法", 1)

heading("5.1 一条配置命令的完整落点", 2)
body("TVSDK 的一条配置命令从客户端调用到设备落盘，需要同时命中多处登记点。落点并非集中在一张表里，而是分散在客户端分派、"
     "服务端路由与宿主回调三侧；任何一处遗漏都会表现为“前面都成功、最后没生效”或“本地直接报不支持”，因此把落点固化为"
     "清单是扩展工作的第一步。完整清单见表 5。")
caption("表 5  新增一条配置命令需要同步的落点")
add_table(
    ["侧", "文件", "职责"],
    [
        ["SDK", "sdk_share/include/NetTVSDKCommon.h", "定义命令码与配置结构体"],
        ["SDK", "sdk_server/include/NetTVSDKServerInterface.h", "声明成对的注册接口"],
        ["SDK", "sdk_server/src/cb/.../NetTVEventConfigCb.c", "实现注册函数，写入命令码回调表"],
        ["SDK", "sdk_server/src/business/.../SjclDomain.cpp", "把命令码登记到读取表与设置表"],
        ["SDK", "sdk_share/tools/convert/.../NvrInfoConvert.h/.cpp", "实现结构体与 JSON 的双向转换"],
        ["SDK", "sdk_client/src/business/Common/ConfigQuery.cpp", "在 GET/SET 两处 switch 中补 case"],
        ["IPC", "protocols/tvsdk/include/NetTVSDKServer.h", "合并头同步命令码、结构与注册原型"],
        ["IPC", "protocols/tvsdk/src/convert/tvsdk_convert.h/.cpp", "实现 Fill* 与 To* 成对转换"],
        ["IPC", "protocols/tvsdk/src/callbacks/tvsdk_callbacks.cpp", "实现回调、校验并在 register_all 中注册"],
    ],
    widths=[1.4, 7.6, 8.0],
)
body("这九处可归为三类职责：协议定义（命令码与结构体）、分发登记（注册表、路由表、客户端 switch）、数据搬运（JSON 转换与 "
     "Fill/To 转换）。评审时按这三类逐项打勾，比按文件逐个翻看更可靠。")

heading("5.2 结构体与 JSON 设计约定", 2)
body("新增配置结构体时，字段顺序与嵌套层次直接决定后续转换、用例与文档的组织成本。项目内已形成一套稳定约定，"
     "可归纳为规则复用与字段顺序两条。")

heading("5.2.1 规则结构复用", 3)
body("同一类检测事件往往共享规则形态：有的只需灵敏度，有的需要检测区域加灵敏度，还有的在区域与灵敏度之外再带一个最小"
     "持续时间。把这三种形态抽成独立的规则结构，事件配置结构只引用对应规则类型，既能避免每个事件重复定义字段，也能让"
     "校验函数按规则形态复用，而不是按事件逐个实现。")
body("向既有结构体追加字段时遵循一条隐含约定：新字段插在语义相邻位置，并等量缩减尾部保留字段，使结构体总尺寸保持不变。"
     "在头文件与动态库存在多份副本的现状下，尺寸不变可以显著降低偏移错位风险。")

heading("5.2.2 字段顺序与 JSON 布局", 3)
body("事件配置结构的字段顺序统一为：通道号、开关、规则、布防时间、联动配置、保留字段。统一顺序的意义在于 JSON 转换、"
     "测试用例与文档表格可以按同一模板组织，评审时字段遗漏一眼可见。")
body("JSON 序列化采用扁平布局：通道、开关、灵敏度、区域、时间阈值、布防时间、联动配置均位于同一层，不额外嵌套规则对象。"
     "扁平布局与既有事件配置的 JSON 风格一致，也避免为规则辅助结构再实现一轮嵌套转换。")

heading("5.3 端到端链路", 2)
body("一条设置请求自客户端发起后，依次经过客户端分派、HTTP 传输、服务端路由、适配层校验与转换、业务层校验与落盘五个阶段，"
     "任一阶段的失败都会以明确的返回码回传。")

heading("5.3.1 客户端分派", 3)
body("客户端在 ConfigQuery.cpp 的 GET 与 SET 两处 switch 中按命令码选择结构体模板，把调用方传入的缓冲区序列化为 JSON 并"
     "通过 HTTP 发出。若漏补 case，即使服务端路由与回调全部就绪，客户端仍会在本地直接返回命令不支持，且设备侧不产生任何"
     "日志，属于典型的“看起来没生效”故障。")

heading("5.3.2 服务端路由与回调", 3)
body("服务端在 SjclDomain 构造时把命令码登记到读取表与设置表，请求命中后先完成会话校验，再按命令码取到对应的模板化处理"
     "函数，把 JSON 反序列化为 SDK 结构体并调用宿主注册的回调。适配层的回调先做参数校验，再转换为 IPC 结构体，经 "
     "tvsdk_set_event_config 投递对应 ActionCode；业务层完成区域与资源校验后写入配置文件；结果经同步桥回传，适配层解析"
     "Return 字段并映射为 SDK 错误码。")

heading("5.4 参数校验的分层原则", 2)
body("参数校验分两层：适配层拦截协议层非法值，业务层拦截与设备语义相关的非法值。两层的边界应尽量对齐，否则会出现"
     "“协议层放行、业务层拒绝”的分层不一致，使调用方难以判断问题来源。常用校验项与取值见表 6，失败统一返回 102。")
caption("表 6  适配层常用校验项")
add_table(
    ["校验项", "取值范围", "说明"],
    [
        ["开关字段", "0 或 1", "布尔语义统一，拒绝其它整数"],
        ["灵敏度", "1~100", "部分事件为三档（0~2），需按事件单独确认"],
        ["区域点数", "≥3 且 ≤32", "下界与业务层 Region_S::IsValid 对齐"],
        ["区域坐标", "0~1920 与 0~1080", "以校验器为准，头文件注释的 0~1 语义不可用"],
        ["时间阈值", "0~100 秒", "仅部分事件具备该字段"],
        ["布防时间", "每天 ≤8 段，结束不早于开始", "起始 0~23 时、结束 0~24 时"],
        ["联动计数", "报警输出 ≤64，录像通道 ≤512", "以数组容量为上界"],
    ],
    widths=[3.0, 5.4, 9.0],
)
body("区域点数下界取 3 是刻意与业务层对齐：若适配层放行 0 点或 2 点，业务层仍会以区域异常拒绝，表现为设置失败但错误来源"
     "不清晰。提前在适配层拦截，可以让调用方直接得到参数错误。")

heading("5.5 验证与局限", 2)
body("扩展完成后应做静态一致性核对：注册名在接口声明、服务端实现、合并头与适配层注册四处各出现一次；转换函数在头文件与"
     "实现文件中成对齐全；新命令码与既有区间无重复；新增类型在各头文件中仅定义一次且位于所依赖结构之后；被修改源文件"
     "花括号配平。这些检查不能替代编译，但能在无交叉工具链的环境下提前发现绝大多数遗漏。")
body("局限同样明确：本机没有目标平台交叉工具链，未执行编译；路由表、JSON 转换与命令分派都编译进预编译库 "
     "libNetTVSDKServer.so，仅更新源码与 IPC 侧程序不会让新命令生效，必须在编译机重编 SDK 服务端库并同步替换平台库目录；"
     "设备侧回归（设置、回读与非法值拒绝）需在真机执行。")

# ---------- 六、构建、集成与发布 ----------
heading("六、构建、集成与发布", 1)

heading("6.1 SDK 构建", 2)
body("SDK 源码使用独立构建脚本，按目标平台产出静态库与动态库，支持 32 位 ARM（两套工具链）、64 位 AArch64（通用与飞腾）、"
     "x86_64 Linux 与 Windows MinGW，另提供多个演示程序目标便于对接方验证。")
body("构建配置存在一处已知缺口：脚本引用的 64 位通用工具链文件与 Windows 工具链文件在仓库中并不存在，因此 64 位与 Windows"
     "目标无法直接复现，需要由构建机补齐工具链描述文件。这一点在跨团队交付时应提前说明。")

heading("6.2 IPC 集成方式", 2)
body("IPC 侧不编译 SDK Server 源码，而是链接 ipc_platform 下的预编译动态库。适配层源码通过目录收集参与编译，编译期依赖"
     "protocols/tvsdk/include 下的合并头文件；该头文件把公共定义内联进来并主动屏蔽再包含，从而与 SDK 源码侧使用的 "
     "NetTVSDKCommon.h 形成两套独立维护的同名结构体定义。")
body("这种布局的优点是集成简单、构建快；缺点是头与库、库与库之间没有版本约束。仓库中同时存在多份字节数不同的 "
     "libNetTVSDKServer.so 与两份内容不同的合并头文件，且没有任何构建期校验能发现不一致，详见第八章。")

heading("6.3 升级包与落盘", 2)
body("以 rv1126 为例，应用升级包内含 opt/cam/bin 下的全部可执行文件（daemon、operation、record、stream、upgrade）以及 "
     "opt/cam/lib 下的 libNetTVSDKServer.so；其余第三方库不进入应用包，只能随整包固件更新。模型包只包含 opt/cam/model 下的"
     "模型文件，不含任何库或可执行文件。")
body("设备端升级程序按包头类型选择落点：应用包解压到根目录，模型包解压到模型目录；解压采用覆盖同名文件的方式，不删除包内"
     "未包含的旧文件；升级过程不停止业务进程，成功后执行 sync 与重启。由此可以确认：适配层代码（编入 stream）与 SDK 动态库"
     "在同一次应用包升级中同步替换，不会出现只更新其一的中间态。")

# ---------- 七、质量保障 ----------
heading("七、质量保障", 1)

heading("7.1 现有资产", 2)
bullet("接口脚本：SET 前置脚本负责字段必填、类型、枚举与数值范围校验，并在设置前保存基线；SET 后置脚本在设置后重新读取，"
       "逐个字段比对，判定配置是否真正持久化。")
bullet("规则配置：以 JSON 描述各命令的校验规则，可在接口工具的环境变量中扩展，新增命令时补规则即可复用同一套脚本。")
bullet("测试用例：以完整请求体形式固化正向、边界与异常用例，并标注每条用例的期望返回码。")
bullet("验证程序：自动完成登录、鉴权协商、逐命令闭环与并发探测，输出可直接定位失败项的报表。")

heading("7.2 测试分层", 2)
body("测试分为三层。协议层验证响应信封、返回码与字段完整性，不涉及设备语义；语义层验证边界值与两层校验的拦截位置，重点"
     "确认非法请求不落盘；集成层在真机上验证设置后设备行为是否改变，以及告警、对讲、回放等跨模块链路。前两层已可由脚本"
     "自动化，第三层仍依赖真机与人工观察。")

heading("7.3 覆盖缺口", 2)
body("当前缺口主要有三：产品代码没有工程级单元测试，转换层与校验层的回归依赖接口测试；测试脚本尚未纳入持续集成，依赖人工"
     "执行；跨平台差异（C++11 与 C++17 两套标准、两套 RTSP 后端）没有专门的编译期门禁，同一份共享代码在两侧的编译结果只能"
     "靠构建发现。")

# ---------- 八、风险与改进 ----------
heading("八、风险与改进建议", 1)
body("以下风险均可在当前代码中找到依据，按影响面排序。表中“影响”描述可观测后果，而非理论可能性。")
caption("表 7  主要风险与建议")
add_table(
    ["级别", "风险", "依据与影响", "建议"],
    [
        ["P0", "同一 ActionCode 并发请求共享任务状态",
         "控制总线对每个命令码只保留一个任务实例，任务数据为成员变量，请求信息集合按请求来源去重；HTTP 为 16 线程并发，"
         "同一命令并发时可能互相覆盖或丢失回调",
         "改为每请求独立任务实例，或按请求标识分桶；并发用例纳入回归"],
        ["P0", "头文件与动态库缺少版本约束",
         "仓库存在多份互不相同的 SDK 动态库与两份合并头；构建期无一致性校验；新增命令若不重编库，设备侧恒返回命令不支持",
         "为头与库引入版本号并在启动时打印；构建期比对结构体尺寸与偏移；升级包强制同批更新"],
        ["P1", "区域坐标语义文档与实现冲突",
         "头文件注释声明坐标取值 0.0~1.0，适配层校验按 0~1920 与 0~1080 判定，按注释构造的请求会被拒绝",
         "统一为一套语义并写入协议文档；如保留像素坐标，注释同步修正"],
        ["P1", "点数为 0 的两层语义不一致",
         "SDK 的多边形校验允许 0 点表示未配置，而业务层要求至少 3 点；部分存量回调按前者放行，最终由业务层拒绝",
         "在适配层统一要求至少 3 点，与新增命令的实现对齐"],
        ["P2", "客户端命令分派白名单易漏",
         "客户端两处 switch 按命令码硬分派，漏补时本地直接返回命令不支持且设备无日志，排查成本高",
         "把命令码与结构体的映射收敛为一张注册表，避免双份 switch 维护"],
        ["P2", "存量 SET 接口以任务返回值判定成败",
         "任务执行函数恒定返回成功，业务失败被吞掉；新接口已改为解析响应中的返回字段",
         "按新路径逐步收敛存量接口，并补充失败用例"],
    ],
    widths=[1.4, 4.4, 7.8, 4.4],
)
body("上述风险中，前两项属于架构级问题，建议在下个版本优先处理；其余属于语义与流程问题，可在需求确认后按需修复。"
     "需要强调的是，风险清单不是对现有实现的否定：分层清晰、回调可扩展、同步桥的超时与过期保护、规则保留机制，都是本项目中"
     "质量较高的设计，问题主要集中在并发与版本治理两个横切面。")

# ---------- 九、结论 ----------
heading("九、结论", 1)
body("本项目完成了 IPC 设备侧 TVSDK 的完整落地：对外提供以 HTTP 与 JSON 为载体的稳定协议，对内建立“回调—转换—任务—业务”"
     "的清晰链路，并通过能力宏实现按机型裁剪。按第五章的落点清单扩展配置命令时，只需追加命令码、结构体、转换与回调，"
     "主流程无需改动，扩展成本可控。")
body("与此同时，项目在并发模型与版本治理上仍有明显提升空间：控制总线的单任务实例模型与 HTTP 多线程之间存在结构性矛盾，"
     "SDK 头文件与动态库之间缺少构建期一致性校验。建议将这两项纳入下一阶段的架构改造，并把已有的接口脚本与用例集接入"
     "持续集成，使“设置—回读—拒绝非法值”的闭环成为每次提交的自动门禁。")

# ---------- 附录 ----------
heading("附录 A  关键文件索引", 1)
caption("表 8  关键文件与职责")
add_table(
    ["文件", "职责"],
    [
        ["SDK/af_sdk/sdk_share/include/NetTVSDKCommon.h", "公共结构体、配置命令码与错误码定义"],
        ["SDK/af_sdk/sdk_share/include/NetTVSDKHttpUrl.h", "HTTP 路径、参数名与响应码常量"],
        ["SDK/af_sdk/sdk_server/src/service/http/SdkHttpServer.cpp", "HTTP 服务启动、超时与线程池配置"],
        ["SDK/af_sdk/sdk_server/src/service/session/SessionManager.cpp", "登录、注销、保活与告警长连接"],
        ["SDK/af_sdk/sdk_server/src/service/http/HttpAuthHandler.cpp", "Basic 与 Digest 鉴权及摘要校验"],
        ["SDK/af_sdk/sdk_server/src/business/Common/DeviceConfigBusiness.cpp", "配置读写入口与业务域分发"],
        ["SDK/af_sdk/sdk_client/src/business/Common/ConfigQuery.cpp", "客户端按命令码分派与结构体序列化"],
        ["IPC: protocols/tvsdk/src/tvsdk_server.cpp", "服务初始化、告警推送、客户端计数"],
        ["IPC: protocols/tvsdk/src/callbacks/tvsdk_callbacks.cpp", "回调实现与注册、参数校验、同步桥"],
        ["IPC: protocols/tvsdk/src/convert/tvsdk_convert.cpp", "SDK 与 IPC 结构体双向转换"],
        ["tools/apifox/tvsdk/", "接口校验脚本与测试用例集"],
    ],
    widths=[9.0, 8.0],
)

heading("附录 B  验证命令", 1)
body("以下命令用于日常自检，不依赖设备即可执行：", indent=True)
code_block("node tools/apifox/tvsdk/test-tvsdk-scripts.mjs        # 校验接口脚本逻辑\n"
           "node tools/apifox/tvsdk/test-tvsdk-scripts.mjs        # 用例编排回归（本地执行）")

out_dir = os.path.dirname(os.path.abspath(OUT))
os.makedirs(out_dir, exist_ok=True)
doc.save(os.path.abspath(OUT))
print("saved:", os.path.abspath(OUT))
