/**
 * @FilePath     : audio_wav_check.h
 * @Date         : 2026-11-10
 * @Description  : 自定义报警音频的 WAV 格式校验
 */

#pragma once

#include <cstdint>
#include <string>

/**
 * @brief WAV 文件校验结果
 * @note  只描述格式问题，业务错误码由调用方决定
 */
namespace WavCheck_NS
{
enum WavCheck_E
{
    WAV_CHECK_OK = 0,      /* 符合要求 */
    WAV_CHECK_OPEN,        /* 打不开或不是普通文件 */
    WAV_CHECK_SIZE_MIN,    /* 没有音频数据 */
    WAV_CHECK_SIZE_MAX,    /* 文件超过大小上限 */
    WAV_CHECK_RIFF,        /* 不是 RIFF/WAVE 文件 */
    WAV_CHECK_FMT,         /* 格式块缺失或参数不全 */
    WAV_CHECK_FORMAT_PCM,  /* 编码不是 PCM */
    WAV_CHECK_CHANNELS,    /* 声道数不符 */
    WAV_CHECK_SAMPLE_RATE, /* 采样率不符 */
    WAV_CHECK_BITS,        /* 位深不符 */
    WAV_CHECK_DATA,        /* 缺少音频数据块 */
    WAV_CHECK_DATA_SIZE,   /* 数据长度为 0、为奇数或超过实际剩余字节 */
};

/**
 * @brief  校验文件是否为指定参数的 PCM WAV
 * @param  strPath      文件路径
 * @param  nSampleRate  要求的采样率，如 16000
 * @param  nChannels    要求的声道数，如 1
 * @param  nBits        要求的位深，如 16
 * @param  nMaxBytes    文件大小上限（字节），文件需严格小于该值
 * @return WAV_CHECK_OK 表示通过，其余为具体失败原因
 * @note   按 RIFF 块遍历，允许 fmt 之后带 LIST/fact 等附加块；也接受
 *         WAVE_FORMAT_EXTENSIBLE 中声明为 PCM 的文件。
 */
WavCheck_E check_pcm_wav(const std::string &strPath, uint32_t nSampleRate, uint16_t nChannels, uint16_t nBits, uint32_t nMaxBytes);

/**
 * @brief  把 WAV 重写成标准 44 字节头
 * @param  strPath 已通过 check_pcm_wav 校验的文件路径
 * @return true:成功或本来就是标准头 false:重写失败
 * @note   报警音频播放链路固定从偏移 40 读数据长度、从偏移 44 读 PCM，
 *         带附加块的文件会播成噪音，因此归档前统一规整成标准头。
 *         重写先写临时文件再改名，失败不影响原文件。
 */
bool normalize_pcm_wav(const std::string &strPath);

/** 校验结果转中文说明，用于日志 */
const char *to_string(WavCheck_E enResult);
} // namespace WavCheck_NS
