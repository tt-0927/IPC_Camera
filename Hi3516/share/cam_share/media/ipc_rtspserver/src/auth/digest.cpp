/**
 * @FilePath     : digest.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-10 18:49:34
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-09-16 09:25:00
 * @Description  : Digest 认证实现
 */

#include "auth/digest.h"

#include "support/md5.h"
#include "support/sha256.h"
#include "support/text.h"
#include "support/time.h"

#include <cstddef>

namespace ipc_rtsp
{
namespace detail
{
namespace
{

/**
 * @brief 常量时间比较，避免通过响应时间推断摘要。
 *
 * @param lhs 左操作数
 * @param rhs 右操作数
 * @return 逐字节异或累积后判断：长度或任一字节不同返回 false
 */
bool ConstantTimeEquals(StringView lhs, StringView rhs)
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }
    unsigned char diff = 0;
    for (std::size_t i = 0; i < lhs.size(); ++i)
    {
        diff |= static_cast<unsigned char>(lhs[i]) ^ static_cast<unsigned char>(rhs[i]);
    }
    return diff == 0;
}

} // namespace

std::string BuildDigestChallenge(const AuthConfig &config, StringView nonce, bool stale)
{
    /* MD5 不声明 qop，以兼容旧 VLC；SHA256 声明 qop=auth。 */
    std::string out = "Digest realm=\"";
    out += config.realm;
    out += "\", nonce=\"";
    out.append(nonce.data(), nonce.size());
    out += "\"";
    /* live555 2016.11.28 只识别紧跟 nonce、且不带引号的 stale。 */
    if (stale)
    {
        out += ", stale=true";
    }
    out += config.algorithm == DigestAlgorithm::Sha256 ? ", algorithm=SHA-256, qop=\"auth\"" : ", algorithm=MD5";
    return out;
}

bool ValidAuthPolicy(AuthMode mode, DigestAlgorithm algorithm)
{
    return (mode == AuthMode::None || mode == AuthMode::Digest || mode == AuthMode::DigestBasic) &&
           (algorithm == DigestAlgorithm::Md5 || algorithm == DigestAlgorithm::Sha256 || algorithm == DigestAlgorithm::Md5Sha256);
}

StringView DigestField(StringView authorization, StringView name, bool *valid)
{
    if (valid != nullptr)
        *valid = true;
    const auto invalid = [valid]() -> StringView
    {
        if (valid != nullptr)
            *valid = false;
        return {};
    };
    // 从参数边界解析，不能将引号内的 algorithm/nonce 当成另一个字段。
    std::size_t pos = 0;
    if (authorization.size() >= 7 && EqualsIgnoreCase(authorization.substr(0, 7), "Digest "))
    {
        pos = 7;
    }
    StringView result;
    bool matched = false;
    while (pos < authorization.size())
    {
        while (pos < authorization.size() && (authorization[pos] == ' ' || authorization[pos] == '\t' || authorization[pos] == ','))
            ++pos;
        const std::size_t begin = pos;
        while (pos < authorization.size() && authorization[pos] != '=' && authorization[pos] != ' ' && authorization[pos] != '\t')
            ++pos;
        const StringView key = authorization.substr(begin, pos - begin);
        while (pos < authorization.size() && (authorization[pos] == ' ' || authorization[pos] == '\t'))
            ++pos;
        if (pos == authorization.size() || authorization[pos++] != '=')
            return invalid();
        while (pos < authorization.size() && (authorization[pos] == ' ' || authorization[pos] == '\t'))
            ++pos;
        StringView value;
        if (pos < authorization.size() && authorization[pos] == '"')
        {
            const std::size_t start = ++pos;
            while (pos < authorization.size() && authorization[pos] != '"')
            {
                if (authorization[pos] == '\\' && pos + 1 < authorization.size())
                    ++pos;
                ++pos;
            }
            if (pos == authorization.size())
                return invalid();
            value = authorization.substr(start, pos - start);
            ++pos;
        }
        else
        {
            const std::size_t start = pos;
            while (pos < authorization.size() && authorization[pos] != ',' && authorization[pos] != ' ' && authorization[pos] != '\t')
                ++pos;
            value = authorization.substr(start, pos - start);
        }
        if (EqualsIgnoreCase(key, name))
        {
            if (matched)
                return invalid();
            matched = true;
            result = value;
        }
        while (pos < authorization.size() && (authorization[pos] == ' ' || authorization[pos] == '\t'))
            ++pos;
        if (pos < authorization.size() && authorization[pos] != ',')
            return invalid();
    }
    return result;
}

AuthResult VerifyDigest(const AuthConfig &config, StringView method, StringView uri, StringView authorization, StringView expected_nonce)
{
    if (authorization.empty())
    {
        return AuthResult::Missing;
    }

    const std::size_t scheme_end = authorization.find(' ');
    if (scheme_end == StringView::npos)
    {
        return AuthResult::Malformed;
    }
    if (!ValidAuthPolicy(config.mode, config.algorithm))
    {
        return AuthResult::Malformed;
    }
    if (EqualsIgnoreCase(authorization.substr(0, scheme_end), "Basic"))
    {
        if (config.mode != AuthMode::DigestBasic)
        {
            return AuthResult::Malformed;
        }
        const std::string credentials = config.user + ":" + config.password;
        const std::string expected = Base64Encode(reinterpret_cast<const std::uint8_t *>(credentials.data()), credentials.size());
        return ConstantTimeEquals(authorization.substr(scheme_end + 1), expected) ? AuthResult::Ok : AuthResult::BadCredentials;
    }
    if (!EqualsIgnoreCase(authorization.substr(0, scheme_end), "Digest") || config.mode == AuthMode::None)
    {
        return AuthResult::Malformed;
    }

    const StringView params = authorization.substr(scheme_end + 1);
    const StringView user = DigestField(params, "username");
    const StringView realm = DigestField(params, "realm");
    const StringView nonce = DigestField(params, "nonce");
    const StringView uri_field = DigestField(params, "uri");
    const StringView response = DigestField(params, "response");
    bool qop_valid = true;
    const StringView qop = DigestField(params, "qop", &qop_valid);
    const StringView nc = DigestField(params, "nc");
    const StringView cnonce = DigestField(params, "cnonce");
    bool algorithm_valid = true;
    const StringView algorithm = DigestField(params, "algorithm", &algorithm_valid);
    if (!qop_valid || !algorithm_valid)
        return AuthResult::Malformed;
    const bool sha256 = EqualsIgnoreCase(algorithm, "SHA-256");
    const bool md5 = algorithm.empty() || EqualsIgnoreCase(algorithm, "MD5");
    if ((!sha256 && !md5) || (sha256 && config.algorithm == DigestAlgorithm::Md5) || (md5 && config.algorithm == DigestAlgorithm::Sha256))
    {
        return AuthResult::BadCredentials;
    }
    if (!qop.empty())
    {
        if (qop != "auth" || nc.size() != 8 || cnonce.empty())
            return AuthResult::Malformed;
        for (std::size_t i = 0; i < nc.size(); ++i)
        {
            if (!((nc[i] >= '0' && nc[i] <= '9') || (nc[i] >= 'a' && nc[i] <= 'f') || (nc[i] >= 'A' && nc[i] <= 'F')))
                return AuthResult::Malformed;
        }
    }
    // live555 2016 用聚合 URL 计算 SETUP 摘要，请求行则带 trackID；沿用客户端摘要 URI。
    const StringView effective_uri = uri_field.empty() ? uri : uri_field;
    const auto hash = [sha256](const std::string &text)
    {
        return sha256 ? Sha256Hex(text) : Md5Hex(text);
    };

    if (user.empty() || nonce.empty() || response.empty())
    {
        return AuthResult::Malformed;
    }
    if (!ConstantTimeEquals(nonce, expected_nonce))
    {
        return AuthResult::BadNonce;
    }
    if (!ConstantTimeEquals(user, config.user))
    {
        return AuthResult::BadCredentials;
    }
    if (!realm.empty() && !ConstantTimeEquals(realm, config.realm))
    {
        return AuthResult::BadCredentials;
    }

    const std::string ha1 = hash(config.user + ":" + config.realm + ":" + config.password);
    const std::string ha2 = hash(std::string(method.data(), method.size()) + ":" + std::string(effective_uri.data(), effective_uri.size()));

    std::string expected;
    if (!qop.empty())
    {
        /* auth-int 需要请求正文摘要，此实现明确拒绝，不能按 auth 误验。 */
        expected = hash(ha1 + ":" + std::string(nonce.data(), nonce.size()) + ":" + std::string(nc.data(), nc.size()) + ":" +
                        std::string(cnonce.data(), cnonce.size()) + ":" + std::string(qop.data(), qop.size()) + ":" + ha2);
    }
    else
    {
        expected = hash(ha1 + ":" + std::string(nonce.data(), nonce.size()) + ":" + ha2);
    }

    return ConstantTimeEquals(expected, response) ? AuthResult::Ok : AuthResult::BadCredentials;
}

const std::string &NonceStore::Current(std::int64_t now_ms, std::uint32_t ttl_s)
{
    if (nonce_.empty() || (now_ms - created_ms_) > static_cast<std::int64_t>(ttl_s) * 1000)
    {
        const std::string expired = nonce_;
        Rotate();
        expired_nonce_ = expired;
        created_ms_ = now_ms;
    }
    return nonce_;
}

bool NonceStore::Matches(StringView nonce) const
{
    return !nonce_.empty() && ConstantTimeEquals(nonce_, nonce);
}

bool NonceStore::MatchesExpired(StringView nonce) const
{
    return !expired_nonce_.empty() && ConstantTimeEquals(expired_nonce_, nonce);
}

void NonceStore::Rotate()
{
    expired_nonce_.clear();
    /* 单次随机数只有 64 位熵，取两次拼成 128 位随机字节再转 32 字符十六进制。 */
    const std::uint64_t random = RandomU64();
    std::uint8_t bytes[16];
    for (int i = 0; i < 8; ++i)
    {
        bytes[i] = static_cast<std::uint8_t>((random >> (8 * i)) & 0xffu);
    }
    const std::uint64_t second = RandomU64();
    for (int i = 0; i < 8; ++i)
    {
        bytes[8 + i] = static_cast<std::uint8_t>((second >> (8 * i)) & 0xffu);
    }
    nonce_ = HexEncode(bytes, sizeof bytes);
}

} // namespace detail
} // namespace ipc_rtsp
