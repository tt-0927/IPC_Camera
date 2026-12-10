# -*- coding: utf-8 -*-
"""
在 AF_SDK标准接口文档_V1.01.docx 的 6.5.1 之后、6.5.2 之前，
按文档既有风格补充平安校园 16 类智能事件的逐项接口说明。

输入：F:\\ITC_Download\\AF_SDK标准接口文档_V1.01.docx
输出：F:\\ITC_Download\\AF_SDK标准接口文档_V1.02.docx
"""

import os

from docx import Document
from docx.oxml.ns import qn
from docx.shared import Cm, Pt
from docx.table import Table
from docx.text.paragraph import Paragraph

SRC = r"F:\ITC_Download\AF_SDK标准接口文档_V1.01.docx"
DST = r"F:\ITC_Download\AF_SDK标准接口文档_V1.02.docx"

SCHED = ("NET_AlarmSchedule_S", "stAlarmSchedule（JSON: AlarmSchedule）", "结构体",
         "见 6.1.1 示例", "布防时间段，字段与报警配置一致")
LINK = ("NET_LinkageList_S", "stLinkageList（JSON: LinkageList）", "结构体",
        "见 6.1.1 示例", "联动配置：报警输出、录像、抓图与传统联动开关")
RESV = ("—", "byReserved（JSON: 不输出）", "BYTE [256]", "长度 256", "保留字段，始终填 0")
CH = ("@", "uChannel（JSON: Channel）", "UINT32", "≥0（0 = D1 合法）", "通道号，IPC 单通道设备填 0")
EN = ("@", "bEnable（JSON: Enable）", "BOOL", "0 / 1", "是否启用该事件检测")

REGION_FIELDS = [
    ("@", "stRegion.uPointCount（JSON: Region.PointCount）", "INT32", "0–32",
     "区域顶点数，0 表示整幅画面参与检测"),
    ("@", "stRegion.afPointX（JSON: Region.PointX）", "FLOAT [32]", "0.0–1.0",
     "顶点 X 坐标数组，按归一化坐标填写"),
    ("@", "stRegion.afPointY（JSON: Region.PointY）", "FLOAT [32]", "0.0–1.0",
     "顶点 Y 坐标数组，与 PointX 一一对应"),
]
RULE_FIELDS = [
    ("@", "uRuleCount（JSON: RuleCount）", "INT32", "0–4", "规则数量，最多 4 条"),
    ("@", "stRule[].bEnable（JSON: Rules.\"n\".Enable）", "BOOL", "0 / 1", "单条规则是否启用"),
    ("@", "stRule[].uPointCount（JSON: Rules.\"n\".PointCount）", "INT32", "0–32", "该规则区域顶点数"),
    ("@", "stRule[].afPointX/Y（JSON: Rules.\"n\".PointX / PointY）", "FLOAT [32]", "0.0–1.0",
     "该规则区域顶点坐标，n 取 \"0\"–\"3\""),
    ("@", "stRule[].nTimeThreshold（JSON: Rules.\"n\".TimeThreshold）", "INT32", "0–100（秒）",
     "行为持续时间阈值"),
    ("@", "stRule[].nSensitivity（JSON: Rules.\"n\".Sensitivity）", "INT32", "1–100", "该规则灵敏度"),
    ("@", "stRule[].auDetectionTarget（JSON: Rules.\"n\".DetectionTarget）", "INT32 [8]", "枚举 NET_DETECTION_TARGET_E",
     "检测目标类型数组，最多 8 个"),
]
SENS = ("@", "nSensitivity（JSON: Sensitivity）", "INT32", "1–100", "检测灵敏度，数值越大越灵敏")

EVENTS = [
    dict(no=1, name="通道占用检测", get=600, set=601, struct="NET_ChannelOccupationInfo_S",
         fields=[CH, EN, ("@", "nSensitivity（JSON: Sensitivity）", "INT32", "0–2",
                          "灵敏度三档：0-低 1-中 2-高（与其他事件 1–100 的刻度不同）"),
                 ] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["灵敏度为三档枚举（0/1/2），不是 1–100 区间；越界值按 0 处理。",
                "区域点数为 0 时整幅画面参与检测；点数 ≥3 时按多边形判定。"]),
    dict(no=2, name="攀爬识别", get=602, set=603, struct="NET_ClimbDetectionInfo_S",
         fields=[CH, EN] + RULE_FIELDS + [SCHED, LINK, RESV],
         json_rules=True,
         notes=["攀爬识别无独立时间阈值，结构体中的 TimeThreshold 保留但业务侧忽略。",
                "规则最多 4 条，超出部分不参与检测。"]),
    dict(no=3, name="危险区域靠近", get=604, set=605, struct="NET_DangerZoneApproachInfo_S",
         fields=[CH, EN] + RULE_FIELDS + [SCHED, LINK, RESV],
         json_rules=True,
         notes=["每条规则独立配置区域、灵敏度与目标类型，规则之间互不影响。"]),
    dict(no=4, name="长时间滞留", get=606, set=607, struct="NET_LongTimeStayInfo_S",
         fields=[CH, EN] + RULE_FIELDS + [SCHED, LINK, RESV],
         json_rules=True,
         notes=["TimeThreshold 表示触发报警的最短滞留秒数，取值范围 0–100。"]),
    dict(no=5, name="危险区域滞留", get=608, set=609, struct="NET_DangerZoneStayInfo_S",
         fields=[CH, EN] + RULE_FIELDS + [SCHED, LINK, RESV],
         json_rules=True,
         notes=["与“危险区域靠近”的区别：本事件要求目标在区域内持续停留超过阈值才触发。"]),
    dict(no=6, name="重点区域异常滞留", get=610, set=611, struct="NET_KeyAreaAbnormalStayInfo_S",
         fields=[CH, EN] + RULE_FIELDS + [SCHED, LINK, RESV],
         json_rules=True,
         notes=["规则区域用于圈定重点区域，异常判定以规则内的目标停留时长为准。"]),
    dict(no=7, name="明火离人", get=612, set=613, struct="NET_OpenFlameLeaveInfo_S",
         fields=[CH, EN,
                 ("@", "stRule.bEnable（JSON: Rule.Enable）", "BOOL", "0 / 1", "单条规则是否启用"),
                 ("@", "stRule.uPointCount（JSON: Rule.PointCount）", "INT32", "0–32", "规则区域顶点数"),
                 ("@", "stRule.afPointX/Y（JSON: Rule.PointX / PointY）", "FLOAT [32]", "0.0–1.0",
                  "规则区域顶点坐标"),
                 ("@", "stRule.nTimeThreshold（JSON: Rule.TimeThreshold）", "INT32", "0–100（秒）",
                  "明火无人看管的持续时间阈值"),
                 ("@", "stRule.nSensitivity（JSON: Rule.Sensitivity）", "INT32", "1–100", "规则灵敏度"),
                 SCHED, LINK, RESV],
         json_single_rule=True,
         notes=["单区域规则（stRule 不是数组），与“明火识别”（NET_OpenFlameCfg_S）是两个不同事件。"]),
    dict(no=8, name="排队拥挤", get=614, set=615, struct="NET_QueueCrowdingInfo_S",
         fields=[CH, EN, SENS] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["区域点数为 0 时对整幅画面统计人群密度。"]),
    dict(no=9, name="后厨无关人员进入", get=616, set=617, struct="NET_KitchenUnrelatedPersonInfo_S",
         fields=[CH, EN, SENS, SCHED, LINK, RESV],
         json_flat=True,
         notes=["结构体不含区域字段，检测范围固定为整幅画面。",
                "灵敏度 1–100，数值越大越容易触发。"]),
    dict(no=10, name="门禁异常通行", get=618, set=619, struct="NET_AccessControlAbnormalInfo_S",
         fields=[CH, EN, SENS] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["区域用于圈定门禁通道范围，点数为 0 表示整幅画面。"]),
    dict(no=11, name="社交关系分析", get=620, set=621, struct="NET_SocialRelationshipInfo_S",
         fields=[CH, EN, SENS, SCHED, LINK, RESV],
         json_flat=True,
         notes=["结构体不含区域字段；报警上报走抓拍段 0x6105（NET_ALARM_CAPTURE_SOCIAL），"
                "载荷为 NET_AlarmCaptureInfo_S，配置命令码与上报命令码不是同一套编号。"]),
    dict(no=12, name="后厨穿戴规范", get=622, set=623, struct="NET_KitchenClothingInfo_S",
         fields=[CH, EN, SENS] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["用于检测后厨人员是否按规范穿戴工帽、口罩等，区域点数为 0 时整幅画面参与检测。"]),
    dict(no=13, name="消防设施异常", get=624, set=625, struct="NET_FireEquipmentAbnormalInfo_S",
         fields=[CH, EN, SENS] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["区域用于圈定消防设施所在位置，避免背景干扰。"]),
    dict(no=14, name="打架斗殴", get=626, set=627, struct="NET_FightDetectionInfo_S",
         fields=[CH, EN, SENS,
                 ("@", "nTimeThreshold（JSON: TimeThreshold）", "INT32", "0–100（秒）",
                  "判定为打架斗殴的最短持续时间")] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["本事件在区域类结构上额外带 nTimeThreshold，SET 时需一并下发。"]),
    dict(no=15, name="鼠患识别", get=628, set=629, struct="NET_MouseDetectionInfo_S",
         fields=[CH, EN, ("@", "nSensitivity（JSON: Sensitivity）", "INT32", "1–100",
                          "灵敏度反向映射置信度门槛，数值越大越灵敏")] + REGION_FIELDS + [SCHED, LINK, RESV],
         json_region=True,
         notes=["灵敏度在业务侧反向映射为置信度门槛，接口语义与其他事件一致（越大越灵敏）。"]),
    dict(no=16, name="天台滞留", get=630, set=631, struct="NET_RooftopStayInfo_S",
         fields=[CH, EN,
                 ("@", "stRule.bEnable（JSON: Rule.Enable）", "BOOL", "0 / 1", "单条规则是否启用"),
                 ("@", "stRule.uPointCount（JSON: Rule.PointCount）", "INT32", "0–32", "规则区域顶点数"),
                 ("@", "stRule.afPointX/Y（JSON: Rule.PointX / PointY）", "FLOAT [32]", "0.0–1.0",
                  "规则区域顶点坐标"),
                 ("@", "stRule.nTimeThreshold（JSON: Rule.TimeThreshold）", "INT32", "0–100（秒）",
                  "天台停留时间阈值"),
                 ("@", "stRule.nSensitivity（JSON: Rule.Sensitivity）", "INT32", "1–100", "规则灵敏度"),
                 SCHED, LINK, RESV],
         json_single_rule=True,
         notes=["单区域规则（stRule 不是数组）；命令码 630/631 为平安校园系列最后一对。"]),
]


def json_body(ev):
    ch = '    "Channel": 0,\n    "Enable": 1,\n'
    if ev.get("json_rules"):
        body = ch + ('    "RuleCount": 1,\n'
                     '    "Rules": {\n'
                     '        "0": {\n'
                     '            "Enable": 1,\n'
                     '            "PointCount": 4,\n'
                     '            "PointX": [0.2, 0.8, 0.8, 0.2],\n'
                     '            "PointY": [0.2, 0.2, 0.8, 0.8],\n'
                     '            "TimeThreshold": 10,\n'
                     '            "Sensitivity": 50,\n'
                     '            "DetectionTargetCount": 0,\n'
                     '            "DetectionTarget": []\n'
                     '        }\n'
                     '    },\n')
    elif ev.get("json_single_rule"):
        body = ch + ('    "Rule": {\n'
                     '        "Enable": 1,\n'
                     '        "PointCount": 4,\n'
                     '        "PointX": [0.2, 0.8, 0.8, 0.2],\n'
                     '        "PointY": [0.2, 0.2, 0.8, 0.8],\n'
                     '        "TimeThreshold": 10,\n'
                     '        "Sensitivity": 50,\n'
                     '        "DetectionTargetCount": 0,\n'
                     '        "DetectionTarget": []\n'
                     '    },\n')
    elif ev.get("json_region"):
        if ev["no"] == 14:
            body = ch + '    "Sensitivity": 50,\n    "TimeThreshold": 5,\n'
        elif ev["no"] == 1:
            body = ch + '    "Sensitivity": 1,\n'
        else:
            body = ch + '    "Sensitivity": 50,\n'
        body += ('    "Region": {\n'
                 '        "PointCount": 4,\n'
                 '        "PointX": [0.2, 0.8, 0.8, 0.2],\n'
                 '        "PointY": [0.2, 0.2, 0.8, 0.8]\n'
                 '    },\n')
    else:
        body = ch + '    "Sensitivity": 50,\n'
    body += ('    "AlarmSchedule": {\n'
             '        "TimeSectionCount": {"0": 0, "1": 0, "2": 0, "3": 0, "4": 0, "5": 0, "6": 0},\n'
             '        "TimeSections": {}\n'
             '    },\n'
             '    "LinkageList": {\n'
             '        "AlarmOutputCount": 0, "AlarmOutput": [],\n'
             '        "RecordChannelCount": 0, "RecordChannel": [],\n'
             '        "SnapshotChannelCount": 0, "SnapshotChannel": [],\n'
             '        "Tradition": {\n'
             '            "SendEmail": 0,\n'
             '            "UploadToCenter": 0,\n'
             '            "UploadSdCard": 0,\n'
             '            "Sound": 0,\n'
             '            "FlashingLight": 0\n'
             '        }\n'
             '    }')
    return body


def find_paragraph(doc, prefix):
    for p in doc.paragraphs:
        if p.text.strip().startswith(prefix):
            return p
    raise RuntimeError("not found: " + prefix)


def set_cell(cell, text, bold=False, size=10.5):
    cell.text = ""
    p = cell.paragraphs[0]
    run = p.add_run(text)
    run.font.size = Pt(size)
    run.font.bold = bold
    run.font.name = "Times New Roman"
    run._element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")


def main():
    doc = Document(SRC)
    anchor = find_paragraph(doc, "6.5.2 报警事件类型")

    def add_heading(text, level):
        p = anchor.insert_paragraph_before(text, style="Heading %d" % level)
        return p

    def add_text(text):
        p = anchor.insert_paragraph_before(text, style="Normal")
        return p

    def add_code_block(text):
        for line in text.split("\n"):
            anchor.insert_paragraph_before(line, style="Code Block")

    def add_table(ev):
        rows = [("结构体", "字段（JSON 键）", "类型", "取值范围 / 长度", "说明")]
        for f in ev["fields"]:
            owner = ev["struct"] if f[0] == "@" else f[0]
            rows.append((owner,) + tuple(f[1:]))
        tbl = doc.add_table(rows=len(rows), cols=5)
        tbl.style = "Table Grid"
        widths = [Cm(3.4), Cm(4.6), Cm(2.2), Cm(2.6), Cm(3.9)]
        for r, row in enumerate(rows):
            for c, val in enumerate(row):
                cell = tbl.cell(r, c)
                set_cell(cell, val, bold=(r == 0))
                cell.width = widths[c]
        anchor._p.addprevious(tbl._tbl)

    for ev in EVENTS:
        add_heading("6.5.1.%d %s（%d / %d）" % (ev["no"], ev["name"], ev["get"], ev["set"]), 5)
        add_text(
            "请求接口：GET  http://ip:9019/TVAPI/V1.0/Device/GetDevConfig?session_id=session_xxx&channel=0&command=%d\n"
            "POST http://ip:9019/TVAPI/V1.0/Device/SetDevConfig?session_id=session_xxx&channel=0&command=%d\n"
            "实际调用：NET_clientGetDevConfig(dwCommand=%d) / NET_clientSetDevConfig(dwCommand=%d) → "
            "CConfigQuery::GetDevConfig / SetDevConfig → HTTP GET/POST Device/GetDevConfig / Device/SetDevConfig"
            "?command=%d/%d → 服务端 SJCL 域路由分发\n"
            "结构体：%s\n"
            "实现状态：通用兜底（SDK 路由与命令码已登记，NVR 应用层未注册专用回调；GET 返回零值结构体、"
            "SET 返回成功但不落盘。IPC 侧 TV-3881T / TV-3882TI 已实现真实业务，"
            "接入 NVR 时需在 NvrDeviceCallback 补注册对应回调）"
            % (ev["get"], ev["set"], ev["get"], ev["set"], ev["get"], ev["set"], ev["struct"])
        )
        add_text("输出参数（GET）：")
        add_code_block(
            '{\n'
            '    "device_name": "TV-38N464",\n'
            '    "actioncode": %d,\n'
            '    "channel": 0,\n'
            '    "data": {\n%s\n    },\n'
            '    "return": 0,\n'
            '    "message": "Succeeded"\n'
            '}' % (ev["get"], json_body(ev))
        )
        add_text("输入参数（SET）：")
        add_code_block(json_body(ev))
        add_heading("字段说明（%s）：" % ev["struct"], 4)
        add_table(ev)
        add_text("说明：")
        for n in ev["notes"]:
            add_text("•  " + n)
        add_text("•  字段的枚举取值与全局上限见 附录 D 宏定义与全局值域表；命令码与结构体索引见 附录 C 结构体索引。")

    # 修订记录加一行
    rev = doc.tables[0]
    new_row = rev.add_row()
    vals = ["2026-11-21", "qinjt",
            "6.5.1 补充平安校园 16 类智能事件（600–631）逐项接口说明：命令码、请求/响应 JSON、"
            "结构体字段表与实现状态；原 6.5.1 汇总表与 6.5.2/6.5.3 保持不变"]
    for i, v in enumerate(vals):
        set_cell(new_row.cells[i], v)
    # 移到表头之后（第二行）
    rev._tbl.remove(new_row._tr)
    rev.rows[0]._tr.addnext(new_row._tr)

    doc.save(DST)
    print("saved", DST, os.path.getsize(DST))


if __name__ == "__main__":
    main()
