/**
 * @FilePath     : audio_wav_check.cpp
 * @Date         : 2026-11-10
 * @Description  : 自定义报警音频的 WAV 格式校验
 */

#include "audio_wav_check.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstring>

namespace
{
const off_t WAV_HEADER_SIZE = 44;
/* 头部块遍历上限，防止异常文件把整份数据当块头逐个扫描 */
const off_t WAV_CHUNK_SCAN_LIMIT = 4096;
/* fmt 块至少 16 字节；WAVE_FORMAT_EXTENSIBLE 要读到扩展字段 */
const uint32_t WAV_FMT_MIN_SIZE = 16;
const uint32_t WAV_FMT_EXT_SIZE = 40;
const uint16_t WAV_FORMAT_PCM = 1;
const uint16_t WAV_FORMAT_EXTENSIBLE = 0xFFFE;

/* 解析出来的音频参数与 data 块位置 */
struct WavInfo
{
    uint16_t nFormat;
    uint16_t nChannels;
    uint32_t nSampleRate;
    uint16_t nBits;
    off_t nFmtOffset;
    uint32_t nFmtSize;
    off_t nDataOffset;
    uint32_t nDataSize;
};

enum ParseResult_E
{
    PARSE_OK = 0,
    PARSE_NO_RIFF,
    PARSE_NO_FMT,
    PARSE_NO_DATA,
};

uint16_t read_le16(const unsigned char *pData)
{
    return static_cast<uint16_t>(pData[0] | (pData[1] << 8));
}

uint32_t read_le32(const unsigned char *pData)
{
    return static_cast<uint32_t>(pData[0]) | (static_cast<uint32_t>(pData[1]) << 8) | (static_cast<uint32_t>(pData[2]) << 16) |
           (static_cast<uint32_t>(pData[3]) << 24);
}

void write_le16(unsigned char *pData, uint16_t nValue)
{
    pData[0] = static_cast<unsigned char>(nValue & 0xFF);
    pData[1] = static_cast<unsigned char>((nValue >> 8) & 0xFF);
}

void write_le32(unsigned char *pData, uint32_t nValue)
{
    pData[0] = static_cast<unsigned char>(nValue & 0xFF);
    pData[1] = static_cast<unsigned char>((nValue >> 8) & 0xFF);
    pData[2] = static_cast<unsigned char>((nValue >> 16) & 0xFF);
    pData[3] = static_cast<unsigned char>((nValue >> 24) & 0xFF);
}

/* 从指定偏移读满指定字节数 */
bool read_at(int fd, off_t nOffset, void *pBuf, size_t nLen)
{
    unsigned char *pDst = static_cast<unsigned char *>(pBuf);
    size_t nDone = 0;
    while (nDone < nLen)
    {
        ssize_t nRead = pread(fd, pDst + nDone, nLen - nDone, nOffset + static_cast<off_t>(nDone));
        if (nRead <= 0)
        {
            return false;
        }
        nDone += static_cast<size_t>(nRead);
    }
    return true;
}

bool read_fmt_chunk(int fd, off_t nOffset, uint32_t nSize, WavInfo &stInfo)
{
    unsigned char fmt[WAV_FMT_EXT_SIZE] = { 0 };
    uint32_t nReadSize = (nSize < WAV_FMT_EXT_SIZE) ? nSize : WAV_FMT_EXT_SIZE;
    if (nReadSize < WAV_FMT_MIN_SIZE || !read_at(fd, nOffset, fmt, nReadSize))
    {
        return false;
    }

    stInfo.nFormat = read_le16(fmt);
    stInfo.nChannels = read_le16(fmt + 2);
    stInfo.nSampleRate = read_le32(fmt + 4);
    stInfo.nBits = read_le16(fmt + 14);
    stInfo.nFmtOffset = nOffset;
    stInfo.nFmtSize = nSize;

    if (stInfo.nFormat == WAV_FORMAT_EXTENSIBLE)
    {
        /* SubFormat GUID 前两字节是实际编码格式，只认 PCM */
        if (nReadSize < WAV_FMT_EXT_SIZE)
        {
            return false;
        }
        stInfo.nFormat = read_le16(fmt + 24);
    }

    return true;
}

/**
 * @brief  遍历 RIFF 块取出音频参数和 data 块位置
 */
ParseResult_E parse_riff(int fd, off_t nFileSize, WavInfo &stInfo)
{
    unsigned char riff[12] = { 0 };
    if (nFileSize < 12 || !read_at(fd, 0, riff, sizeof(riff)))
    {
        return PARSE_NO_RIFF;
    }
    if ((memcmp(riff, "RIFF", 4) != 0) || (memcmp(riff + 8, "WAVE", 4) != 0))
    {
        return PARSE_NO_RIFF;
    }

    bool bFmtFound = false;
    bool bDataFound = false;
    off_t nChunkPos = 12;
    while ((nChunkPos + 8 <= nFileSize) && (nChunkPos - 12 <= WAV_CHUNK_SCAN_LIMIT))
    {
        unsigned char chunk[8] = { 0 };
        if (!read_at(fd, nChunkPos, chunk, sizeof(chunk)))
        {
            break;
        }
        uint32_t nChunkSize = read_le32(chunk + 4);
        off_t nChunkDataPos = nChunkPos + 8;

        if (!bFmtFound && (memcmp(chunk, "fmt ", 4) == 0))
        {
            if (!read_fmt_chunk(fd, nChunkDataPos, nChunkSize, stInfo))
            {
                return PARSE_NO_FMT;
            }
            bFmtFound = true;
        }
        else if (memcmp(chunk, "data", 4) == 0)
        {
            stInfo.nDataOffset = nChunkDataPos;
            stInfo.nDataSize = nChunkSize;
            bDataFound = true;
            break;
        }

        /* 块长度按偶数对齐，奇数长度带一个填充字节 */
        nChunkPos = nChunkDataPos + nChunkSize + (nChunkSize & 1);
    }

    if (!bFmtFound)
    {
        return PARSE_NO_FMT;
    }
    return bDataFound ? PARSE_OK : PARSE_NO_DATA;
}

/* 写 44 字节标准 PCM 头：RIFF(12) + fmt(24) + data 标识与长度(8) */
void fill_standard_header(unsigned char *pHeader, const WavInfo &stInfo, uint32_t nDataSize)
{
    memset(pHeader, 0, WAV_HEADER_SIZE);
    memcpy(pHeader, "RIFF", 4);
    write_le32(pHeader + 4, static_cast<uint32_t>(WAV_HEADER_SIZE - 8) + nDataSize);
    memcpy(pHeader + 8, "WAVE", 4);
    memcpy(pHeader + 12, "fmt ", 4);
    write_le32(pHeader + 16, 16);
    write_le16(pHeader + 20, WAV_FORMAT_PCM);
    write_le16(pHeader + 22, stInfo.nChannels);
    write_le32(pHeader + 24, stInfo.nSampleRate);
    write_le32(pHeader + 28, stInfo.nSampleRate * stInfo.nChannels * (stInfo.nBits / 8));
    write_le16(pHeader + 32, static_cast<uint16_t>(stInfo.nChannels * (stInfo.nBits / 8)));
    write_le16(pHeader + 34, stInfo.nBits);
    memcpy(pHeader + 36, "data", 4);
    write_le32(pHeader + 40, nDataSize);
}
} // namespace

namespace WavCheck_NS
{
WavCheck_E check_pcm_wav(const std::string &strPath, uint32_t nSampleRate, uint16_t nChannels, uint16_t nBits, uint32_t nMaxBytes)
{
    struct stat stFile;
    if ((stat(strPath.c_str(), &stFile) != 0) || !S_ISREG(stFile.st_mode))
    {
        return WAV_CHECK_OPEN;
    }
    if (stFile.st_size <= WAV_HEADER_SIZE)
    {
        return WAV_CHECK_SIZE_MIN;
    }
    if (static_cast<uint64_t>(stFile.st_size) >= nMaxBytes)
    {
        return WAV_CHECK_SIZE_MAX;
    }

    int fd = open(strPath.c_str(), O_RDONLY);
    if (fd < 0)
    {
        return WAV_CHECK_OPEN;
    }

    WavInfo stInfo;
    memset(&stInfo, 0, sizeof(stInfo));
    ParseResult_E enParse = parse_riff(fd, stFile.st_size, stInfo);
    close(fd);

    if (enParse == PARSE_NO_RIFF)
    {
        return WAV_CHECK_RIFF;
    }
    if (enParse == PARSE_NO_FMT)
    {
        return WAV_CHECK_FMT;
    }
    if (enParse == PARSE_NO_DATA)
    {
        return WAV_CHECK_DATA;
    }
    if (stInfo.nFormat != WAV_FORMAT_PCM)
    {
        return WAV_CHECK_FORMAT_PCM;
    }
    if (stInfo.nChannels != nChannels)
    {
        return WAV_CHECK_CHANNELS;
    }
    if (stInfo.nSampleRate != nSampleRate)
    {
        return WAV_CHECK_SAMPLE_RATE;
    }
    if (stInfo.nBits != nBits)
    {
        return WAV_CHECK_BITS;
    }

    /* data 长度大于实际剩余时会提前读到文件尾，只能播出半段 */
    if ((stInfo.nDataSize == 0) || ((stInfo.nDataSize % 2) != 0) ||
        (static_cast<uint64_t>(stInfo.nDataSize) > static_cast<uint64_t>(stFile.st_size) - static_cast<uint64_t>(stInfo.nDataOffset)))
    {
        return WAV_CHECK_DATA_SIZE;
    }

    return WAV_CHECK_OK;
}

bool normalize_pcm_wav(const std::string &strPath)
{
    struct stat stFile;
    if ((stat(strPath.c_str(), &stFile) != 0) || !S_ISREG(stFile.st_mode))
    {
        return false;
    }

    int fdIn = open(strPath.c_str(), O_RDONLY);
    if (fdIn < 0)
    {
        return false;
    }

    WavInfo stInfo;
    memset(&stInfo, 0, sizeof(stInfo));
    ParseResult_E enParse = parse_riff(fdIn, stFile.st_size, stInfo);
    /* 已是标准 44 字节头时不重写，避免无谓的擦写 */
    if ((enParse == PARSE_OK) && (stInfo.nFmtOffset == 12) && (stInfo.nFmtSize == WAV_FMT_MIN_SIZE) &&
        (stInfo.nDataOffset == WAV_HEADER_SIZE))
    {
        close(fdIn);
        return true;
    }
    if (enParse != PARSE_OK)
    {
        close(fdIn);
        return false;
    }

    std::string strTempPath = strPath + ".norm";
    int fdOut = open(strTempPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fdOut < 0)
    {
        close(fdIn);
        return false;
    }

    unsigned char header[WAV_HEADER_SIZE] = { 0 };
    fill_standard_header(header, stInfo, stInfo.nDataSize);

    bool bOk = (write(fdOut, header, WAV_HEADER_SIZE) == static_cast<ssize_t>(WAV_HEADER_SIZE));
    unsigned char buffer[4096] = { 0 };
    uint32_t nRemain = stInfo.nDataSize;
    off_t nReadOffset = stInfo.nDataOffset;
    while (bOk && (nRemain > 0))
    {
        size_t nWant = (nRemain > sizeof(buffer)) ? sizeof(buffer) : nRemain;
        if (!read_at(fdIn, nReadOffset, buffer, nWant) || (write(fdOut, buffer, nWant) != static_cast<ssize_t>(nWant)))
        {
            bOk = false;
            break;
        }
        nReadOffset += static_cast<off_t>(nWant);
        nRemain -= nWant;
    }

    close(fdIn);
    fsync(fdOut);
    close(fdOut);

    /* 先写临时文件再改名，重写失败时原文件保持不变 */
    if (bOk && (rename(strTempPath.c_str(), strPath.c_str()) == 0))
    {
        return true;
    }
    remove(strTempPath.c_str());
    return false;
}

const char *to_string(WavCheck_E enResult)
{
    switch (enResult)
    {
    case WAV_CHECK_OK:
        return "格式正确";
    case WAV_CHECK_OPEN:
        return "文件打不开或不是普通文件";
    case WAV_CHECK_SIZE_MIN:
        return "文件缺少音频数据";
    case WAV_CHECK_SIZE_MAX:
        return "文件超过大小上限";
    case WAV_CHECK_RIFF:
        return "不是 WAV 文件";
    case WAV_CHECK_FMT:
        return "WAV 文件格式块异常";
    case WAV_CHECK_FORMAT_PCM:
        return "音频编码不是 PCM";
    case WAV_CHECK_CHANNELS:
        return "声道数不是单声道";
    case WAV_CHECK_SAMPLE_RATE:
        return "采样率不是 16KHz";
    case WAV_CHECK_BITS:
        return "位深不是 16bit";
    case WAV_CHECK_DATA:
        return "WAV 文件缺少音频数据块";
    case WAV_CHECK_DATA_SIZE:
        return "音频数据长度异常";
    default:
        return "未知校验结果";
    }
}
} // namespace WavCheck_NS
