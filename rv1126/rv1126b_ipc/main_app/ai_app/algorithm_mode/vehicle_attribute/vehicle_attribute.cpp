/**
 * @FilePath     : rv1126b_ipc/main_app/ai_app/algorithm_mode/vehicle_attribute/vehicle_attribute.cpp
 * @Date         : 2026-11-12
 * @Description  : 机动车属性分析纯组件实现
 */

#include "vehicle_attribute.hpp"

#include <vector>
#include <unistd.h>
#include "Attribute.hpp"
#include "dlog.h"

/* ===================== 模型原始标签段（与 VehicleAttributeV2_0 一致） ===================== */

/* 车型标签 0~8（与 Alarm::VehicleType_E 取值一致，UNKNOW=-1 为协议扩展） */
static constexpr int VEHICLE_LABEL_TYPE_FIRST = 0;  /* HEAVY_TRUCK */
static constexpr int VEHICLE_LABEL_TYPE_LAST  = 8;  /* SMALL_TRUCK */

/* 颜色标签 9~18（BLACK~YELLOW） */
static constexpr int VEHICLE_LABEL_COLOR_FIRST = 9;  /* BLACK */
static constexpr int VEHICLE_LABEL_COLOR_LAST  = 18; /* YELLOW */

/* 品牌标签 19~（ACURA~PICKUP_TRUCK） */
static constexpr int VEHICLE_LABEL_BRAND_FIRST = 19; /* ACURA */

/* 模型颜色标签（9~18） → 协议颜色枚举
   （与旧业务 buildMotorvehicleAlarmInfo 的映射一致） */
static Alarm::PMNAttributeColor_E vehicleColorLabelToEnum(int nLabel)
{
    switch (nLabel)
    {
    case 9:
        return Alarm::PMNAttributeColor_E::BLACK;
    case 10:
        return Alarm::PMNAttributeColor_E::BLUE;
    case 11:
        return Alarm::PMNAttributeColor_E::BROWN;
    case 12:
        return Alarm::PMNAttributeColor_E::CYAN;
    case 13:
        return Alarm::PMNAttributeColor_E::DARK_GRAY;
    case 14:
        return Alarm::PMNAttributeColor_E::GRAY;
    case 15:
        return Alarm::PMNAttributeColor_E::GREEN;
    case 16:
        return Alarm::PMNAttributeColor_E::RED;
    case 17:
        return Alarm::PMNAttributeColor_E::WHITE;
    case 18:
        return Alarm::PMNAttributeColor_E::YELLOW;
    default:
        return Alarm::PMNAttributeColor_E::UNKNOW;
    }
}

/* 当系统中存在 /printAlgoResults 文件时打印分析结果 */
static void printDetectResults(const VehicleAttributeTarget_S &stResult)
{
    if (access("/printAlgoResults", F_OK))
    {
        return;
    }

    dlog_info("VEHICLE_ATTRIBUTE: 车型=%s(%d) 颜色=%s(%d) 品牌=%s",
              CVehicleAttributeModel::typeToString(stResult.eVehicleType),
              static_cast<int>(stResult.eVehicleType),
              CVehicleAttributeModel::colorToString(stResult.eVehicleColor),
              static_cast<int>(stResult.eVehicleColor),
              stResult.strVehicleBrand.empty() ? "未知" : stResult.strVehicleBrand.c_str());
}

CVehicleAttributeModel::CVehicleAttributeModel(const std::string &strJsonConfigPath)
    : m_strJsonConfigPath(strJsonConfigPath)
{
}

CVehicleAttributeModel::~CVehicleAttributeModel()
{
    unInit();
}

bool CVehicleAttributeModel::init()
{
    /* 重复 init 先释放旧句柄，保证可重试 */
    if (m_pInferHandle != nullptr)
    {
        unInit();
    }

    m_pInferHandle = new Inference_NS::CAttribute(m_strJsonConfigPath);
    if (m_pInferHandle == nullptr || !m_pInferHandle->init())
    {
        dlog_error("VEHICLE_ATTRIBUTE: 模型初始化失败 [%s]", m_strJsonConfigPath.c_str());
        unInit();
        return false;
    }

    /* 取模型实际输入尺寸，换模型不改代码 */
    m_pInferHandle->getSizeLimit(0, m_nLimitWidth, m_nLimitHeight, m_nLimitChannel);

    dlog_info("VEHICLE_ATTRIBUTE: 模型初始化成功 [%s] 输入尺寸[%dx%d]",
              m_strJsonConfigPath.c_str(), m_nLimitWidth, m_nLimitHeight);
    return true;
}

bool CVehicleAttributeModel::unInit()
{
    if (m_pInferHandle != nullptr)
    {
        delete m_pInferHandle;
        m_pInferHandle = nullptr;
    }
    return true;
}

void CVehicleAttributeModel::getInputSize(int &nWidth, int &nHeight) const
{
    nWidth  = m_nLimitWidth;
    nHeight = m_nLimitHeight;
}

int CVehicleAttributeModel::process(const InData_S &stInData, VehicleAttributeTarget_S &stResult)
{
    stResult = VehicleAttributeTarget_S();

    if (m_pInferHandle == nullptr)
    {
        dlog_error("VEHICLE_ATTRIBUTE: 模型未初始化，无法分析");
        return -1;
    }

    /* 旧实现调用方固定先缩放到模型输入尺寸，内部 resize 仅为兜底；
       此处对齐属性组件约定：提前拦截便于定位 */
    if (stInData.inMat.empty() || stInData.inMat.type() != CV_8UC3 ||
        stInData.inMat.cols != m_nLimitWidth || stInData.inMat.rows != m_nLimitHeight)
    {
        dlog_error("VEHICLE_ATTRIBUTE: 输入为空/非 CV_8UC3/尺寸不符[%dx%d]，要求[%dx%d]",
                   stInData.inMat.cols, stInData.inMat.rows,
                   m_nLimitWidth, m_nLimitHeight);
        return -2;
    }

    /* 组装推理输入：
       pData 实为 uint8 RGB 数据，强转 float* 与 nDataSize 乘 sizeof(float)
       是推理库内部校验的历史约定（对照 VehicleAttributeV2_0.cpp），照抄勿改 */
    Inference_NS::InputData_S stInputData;
    stInputData.pData     = (float *)stInData.inMat.data;
    stInputData.nDataSize = static_cast<int>(stInData.inMat.total() * stInData.inMat.elemSize() * sizeof(float));

    /* 推理（内部完成 rknn 推理 + 多分类头解码） */
    std::vector<Inference_NS::ClsData_S> vClsDatas;
    if (!m_pInferHandle->inference(stInputData, vClsDatas) || vClsDatas.empty())
    {
        dlog_error("VEHICLE_ATTRIBUTE: 推理失败");
        return -4;
    }

    /* 单输入单输出，取首组分类头，按标签区间映射属性字段（与旧 VehicleAttributeV2_0 一致） */
    const std::vector<Inference_NS::Cls_S> &vCls = vClsDatas[0].vCls;
    for (size_t j = 0; j < vCls.size(); ++j)
    {
        const int nLabel = vCls[j].nLabel;
        if (nLabel >= VEHICLE_LABEL_TYPE_FIRST && nLabel <= VEHICLE_LABEL_TYPE_LAST)
        {
            /* 模型车型标签与协议枚举取值一致，直接转换 */
            stResult.eVehicleType = static_cast<Alarm::VehicleType_E>(nLabel);
        }
        else if (nLabel >= VEHICLE_LABEL_COLOR_FIRST && nLabel <= VEHICLE_LABEL_COLOR_LAST)
        {
            stResult.eVehicleColor = vehicleColorLabelToEnum(nLabel);
        }
        else if (nLabel >= VEHICLE_LABEL_BRAND_FIRST)
        {
            stResult.strVehicleBrand = brandToString(nLabel);
        }
    }

    printDetectResults(stResult);
    return 0;
}

const char *CVehicleAttributeModel::brandToString(int nBrand)
{
    switch (nBrand)
    {
    case 19:
        return "阿库拉";
    case 20:
        return "安凯";
    case 21:
        return "奥迪";
    case 22:
        return "北汽";
    case 23:
        return "宝马";
    case 24:
        return "比亚迪";
    case 25:
        return "宝骏";
    case 26:
        return "奔腾";
    case 27:
        return "别克";
    case 28:
        return "凯迪拉克";
    case 29:
        return "长安";
    case 30:
        return "长河";
    case 31:
        return "奇瑞";
    case 32:
        return "雪佛兰";
    case 33:
        return "克莱斯勒";
    case 34:
        return "雪铁龙";
    case 35:
        return "凯翼";
    case 36:
        return "道奇";
    case 37:
        return "DS";
    case 38:
        return "东风";
    case 39:
        return "一汽";
    case 40:
        return "一汽解放";
    case 41:
        return "菲亚特";
    case 42:
        return "福特";
    case 43:
        return "时代汽车";
    case 44:
        return "福田";
    case 45:
        return "广汽传祺";
    case 46:
        return "吉利";
    case 47:
        return "长城";
    case 48:
        return "海格";
    case 49:
        return "哈飞";
    case 50:
        return "海马";
    case 51:
        return "哈弗";
    case 52:
        return "华泰";
    case 53:
        return "黑豹汽车";
    case 54:
        return "恒通";
    case 55:
        return "本田";
    case 56:
        return "红旗";
    case 57:
        return "黄海";
    case 58:
        return "英菲尼迪";
    case 59:
        return "五十铃";
    case 60:
        return "依维柯";
    case 61:
        return "江淮";
    case 62:
        return "捷豹";
    case 63:
        return "Jeep";
    case 64:
        return "江铃";
    case 65:
        return "金杯";
    case 66:
        return "金龙";
    case 67:
        return "起亚";
    case 68:
        return "凯马";
    case 69:
        return "开瑞";
    case 70:
        return "纳智捷";
    case 71:
        return "路虎";
    case 72:
        return "陆风";
    case 73:
        return "猎豹";
    case 74:
        return "雷克萨斯";
    case 75:
        return "力帆";
    case 76:
        return "林肯";
    case 77:
        return "名爵";
    case 78:
        return "MINI";
    case 79:
        return "玛莎拉蒂";
    case 80:
        return "马自达";
    case 81:
        return "梅赛德斯-奔驰";
    case 82:
        return "小型卡车";
    case 83:
        return "三菱";
    case 84:
        return "现代";
    case 85:
        return "野马";
    case 86:
        return "日产";
    case 87:
        return "老年代步车";
    case 88:
        return "标致";
    case 89:
        return "保时捷";
    case 90:
        return "雷诺";
    case 91:
        return "荣威";
    case 92:
        return "上汽大通";
    case 93:
        return "中国重汽";
    case 94:
        return "申沃";
    case 95:
        return "陕汽通佳";
    case 96:
        return "斯柯达";
    case 97:
        return "Smart";
    case 98:
        return "东南";
    case 99:
        return "双龙";
    case 100:
        return "斯巴鲁";
    case 101:
        return "铃木";
    case 102:
        return "唐骏";
    case 103:
        return "特斯拉";
    case 104:
        return "丰田";
    case 105:
        return "卡车";
    case 106:
        return "启辰";
    case 107:
        return "大众";
    case 108:
        return "沃尔沃";
    case 109:
        return "五菱";
    case 110:
        return "五征";
    case 111:
        return "跃进";
    case 112:
        return "宇通";
    case 113:
        return "中华";
    case 114:
        return "中通";
    case 115:
        return "中兴";
    case 116:
        return "众泰";
    case 117:
        return "散货车";
    case 118:
        return "皮卡";
    default:
        return "";
    }
}

const char *CVehicleAttributeModel::typeToString(Alarm::VehicleType_E eType)
{
    switch (eType)
    {
    case Alarm::VehicleType_E::HEAVY_TRUCK:
        return "重型货车";
    case Alarm::VehicleType_E::SUV:
        return "SUV";
    case Alarm::VehicleType_E::MPV_BUSINESS:
        return "商务车/多用途车";
    case Alarm::VehicleType_E::LARGE_BUS:
        return "大型巴士";
    case Alarm::VehicleType_E::LIGHT_PASSENGER:
        return "轻型客车";
    case Alarm::VehicleType_E::SMALL_MPV:
        return "小型多用途车";
    case Alarm::VehicleType_E::PICKUP:
        return "皮卡";
    case Alarm::VehicleType_E::SEDAN:
        return "轿车";
    case Alarm::VehicleType_E::SMALL_TRUCK:
        return "小型卡车";
    default:
        return "未知车辆类型";
    }
}

const char *CVehicleAttributeModel::colorToString(Alarm::PMNAttributeColor_E eColor)
{
    switch (eColor)
    {
    case Alarm::PMNAttributeColor_E::BLACK:
        return "黑色";
    case Alarm::PMNAttributeColor_E::BLUE:
        return "蓝色";
    case Alarm::PMNAttributeColor_E::BROWN:
        return "棕色";
    case Alarm::PMNAttributeColor_E::CYAN:
        return "青色";
    case Alarm::PMNAttributeColor_E::DARK_GRAY:
        return "深灰色";
    case Alarm::PMNAttributeColor_E::GRAY:
        return "灰色";
    case Alarm::PMNAttributeColor_E::GREEN:
        return "绿色";
    case Alarm::PMNAttributeColor_E::RED:
        return "红色";
    case Alarm::PMNAttributeColor_E::WHITE:
        return "白色";
    case Alarm::PMNAttributeColor_E::YELLOW:
        return "黄色";
    case Alarm::PMNAttributeColor_E::ORANGE:
        return "橙色";
    case Alarm::PMNAttributeColor_E::PINK:
        return "粉色";
    case Alarm::PMNAttributeColor_E::PURPLE:
        return "紫色";
    default:
        return "未知颜色";
    }
}
