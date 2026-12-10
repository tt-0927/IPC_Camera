/*
 * @Author: zhengxh
 * @Date: 2026-10-12 15:11:09
 * @LastEditors: zhengxh
 * @LastEditTime: 2026-10-22 09:07:00
 * @Description:
 */

#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include <opencv2/opencv.hpp> /* cv::Mat */

/* ===================== 模型与配置路径 ===================== */

/* 算法模型/配置统一部署目录（与设备 /opt/cam/model/ 一致） */
#define ALGORITHM_MODEL_DIR "/opt/cam/model/"

/* 人车非检测模型配置文件 */
#define PMNM_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "group2.json")
/* 烟火行人检测模型配置文件 */
#define FIRE_PERSON_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FirePersonDetect.json")
/* 厨房检测模型配置文件 */
#define KITCHEN_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "KitchenDetect.json")
/* 人脸表情识别模型配置文件 */
#define FACE_EXPRESSION_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FaceExpressionDetect.json")
/* 人脸检测模型配置文件 */
#define FACE_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FaceDetect.json")
/* 人脸质量评估模型配置文件 */
#define FACE_QUALITY_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FaceEvaluate.json")
/* 人脸属性分析模型配置文件 */
#define FACE_ATTRIBUTE_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FaceAttribute.json")
/* 攀爬检测模型配置文件 */
#define CLIMB_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "ClimbingDetect.json")
/* 打架斗殴分析模型配置文件 */
#define FIGHT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "FightDetection.json")
/* 鼠患识别模型配置文件 */
#define MOUSE_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "Mouse.json")
/* 第四组安防检测（香烟/睡觉/玩手机/摔跤）模型配置文件 */
#define GROUP4_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "group4.json")
/* 行人属性分析模型配置文件 */
#define PERSON_ATTRIBUTE_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "PersonAttribute.json")
/* 机动车属性分析模型配置文件 */
#define VEHICLE_ATTRIBUTE_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "VehicleAttribute.json")
/* 非机动车属性分析模型配置文件 */
#define NON_MOTOR_ATTRIBUTE_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "NonMotorizedAttribute.json")
/* 车牌检测模型配置文件 */
#define LICENSE_PLATE_DETECT_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "LicensePlateDetect.json")
/* 车牌识别模型配置文件 */
#define LICENSE_PLATE_REC_MODEL_CONFIG_PATH (ALGORITHM_MODEL_DIR "LicensePlateRec.json")
/* ===================== 公共数据契约 ===================== */

/* 目标类型（联动/GAT1400 上报契约）：0未知 1人 2机动车 3非机动车 4人脸 */
constexpr int OBJECT_TYPE_UNKNOWN = 0;
constexpr int OBJECT_TYPE_PEOPLE = 1;
constexpr int OBJECT_TYPE_MOTOR_VEHICLE = 2;
constexpr int OBJECT_TYPE_NON_MOTOR_VEHICLE = 3;
constexpr int OBJECT_TYPE_FACE = 4;

/**
 * @brief 通用单目标 检测结果
 */
typedef struct _DetectedTarget_S_
{
    float fX1, fY1, fX2, fY2; /* 左上/右下坐标 */
    float fConfidence;        /* 置信度 */
    int   nLabel;             /* 类别 ID */
    int   nTrackId = -1;      /* 跟踪 ID：-1=无跟踪（走外置tracker），>=0=模型自跟踪ID（业务直接使用） */
    int   nObjectType = 0;    /* 目标类型，取值见 OBJECT_TYPE_* 常量 */
} DetectedTarget_S;

/* 跟踪目标：跟踪→判定（类别由外层向量下标承载） */
typedef struct _TrackedTarget_S_
{
    int   nTrackId = -1;                                  /* per-class 原始 ID，实例内唯一 */
    float fConfidence = 0.0f;
    float fX1 = 0.0f, fY1 = 0.0f, fX2 = 0.0f, fY2 = 0.0f; /* 左上/右下坐标 */
} TrackedTarget_S;

/**
 * @brief 当前检测帧对应的高分辨率特写源
 */
struct CloseupSource_S
{
    bool isValid() const
    {
        return pNv12 &&
               nDataSize > 0 &&
               nWidth > 0 &&
               nHeight > 0 &&
               nVirWidth > 0 &&
               nVirHeight > 0;
    }

    std::shared_ptr<char[]> pNv12;    /* NV12帧数据 */
    std::size_t nDataSize = 0;        /* 数据长度 */
    int nWidth = 0;                   /* 可见宽 */
    int nHeight = 0;                  /* 可见高 */
    int nVirWidth = 0;                /* 虚拟宽 */
    int nVirHeight = 0;               /* 虚拟高 */
};

/**
 * @brief 单帧算法上下文，封装通道、时间戳与算法输入图像
 */
struct FrameContext_S
{
    int nChannelId = 0;               /* 通道号 */
    long long llTimestamp = 0;        /* 毫秒时间戳 */
    cv::Mat matPanoramaImage;         /* RGB全景大图，算法输入 */
    CloseupSource_S stCloseupSource;  /* 同步高分辨率特写源 */
};

/**
 * @brief 通用带帧检测结果：单帧上下文 + 检测目标，检测分发统一负载
 */
struct FrameDetectResult_S
{
    FrameContext_S stFrame;                   /* 帧源信息，含全景图与特写源 */
    std::vector<DetectedTarget_S> vstTargets; /* 检测目标 */
};
