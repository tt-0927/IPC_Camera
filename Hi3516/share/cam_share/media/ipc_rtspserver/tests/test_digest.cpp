/**
 * @FilePath     : test_digest.cpp
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-09-10 18:49:34
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-09-16 09:25:00
 * @Description  : Digest 认证测试（MD5 向量与校验流程）
 */

#include "auth/digest.h"

#include "support/md5.h"
#include "support/sha256.h"
#include "support/text.h"

#include "test_support.h"

#include <cstdio>

using namespace ipc_rtsp;
using namespace ipc_rtsp::detail;

namespace
{

/** 构造标准 Digest 鉴权配置。
 *
 * @return 预填 realm/user/password 的鉴权配置。
 */
AuthConfig MakeConfig()
{
    AuthConfig config;
    config.mode = AuthMode::Digest;
    config.realm = "Itc Streaming Server";
    config.user = "admin";
    config.password = "zfrl@168";
    return config;
}

} // namespace

RTSP_TEST_CASE(md5_known_vectors)
{
    /* RFC 1321 附录 A.5 测试向量。 */
    RTSP_CHECK_EQ(Md5Hex(std::string("")), std::string("d41d8cd98f00b204e9800998ecf8427e"));
    RTSP_CHECK_EQ(Md5Hex(std::string("abc")), std::string("900150983cd24fb0d6963f7d28e17f72"));
    RTSP_CHECK_EQ(Md5Hex(std::string("message digest")), std::string("f96b697d7cb7938d525a2f31aaf161d0"));
    RTSP_CHECK_EQ(Md5Hex(std::string("abcdefghijklmnopqrstuvwxyz")), std::string("c3fcd3d76192e4007dfb496cca67e13b"));
    RTSP_CHECK_EQ(Md5Hex(std::string("12345678901234567890123456789012345678901234567890123456789012345678901234567890")),
                  std::string("57edf4a22be3c955ac49da2e2107b67a"));
}

RTSP_TEST_CASE(md5_long_input_across_blocks)
{
    /* 跨越 64 字节块边界（含 padding 分支）。 */
    std::string text(1000, 'a');
    std::string expected = Md5Hex(text);
    RTSP_CHECK_EQ(expected.size(), static_cast<std::size_t>(32));
    /* 与分段更新结果一致。 */
    Md5Context ctx;
    Md5Init(&ctx);
    Md5Update(&ctx, text.data(), 137);
    Md5Update(&ctx, text.data() + 137, text.size() - 137);
    std::uint8_t digest[16];
    Md5Final(&ctx, digest);
    RTSP_CHECK_EQ(HexEncode(digest, sizeof digest), expected);
}

RTSP_TEST_CASE(digest_challenge_and_verify_without_qop)
{
    const AuthConfig config = MakeConfig();
    const std::string challenge = BuildDigestChallenge(config, "abc123");
    RTSP_CHECK(challenge.find("realm=\"Itc Streaming Server\"") != std::string::npos);
    RTSP_CHECK(challenge.find("nonce=\"abc123\"") != std::string::npos);

    /* 按 RFC 2617 计算期望摘要。 */
    const std::string uri = "rtsp://127.0.0.1:554/Streaming/Channels/101";
    const std::string ha1 = Md5Hex(config.user + ":" + config.realm + ":" + config.password);
    const std::string ha2 = Md5Hex(std::string("DESCRIBE") + ":" + uri);
    const std::string response = Md5Hex(ha1 + ":abc123:" + ha2);

    const std::string header = "Digest username=\"admin\", realm=\"" + config.realm + "\", nonce=\"abc123\", uri=\"" + uri +
                               "\", response=\"" + response + "\"";
    RTSP_CHECK(VerifyDigest(config, "DESCRIBE", uri, header, "abc123") == AuthResult::Ok);
}

RTSP_TEST_CASE(digest_verify_with_qop_auth)
{
    /* 场景：qop=auth 的 Digest 应答；预期按 RFC 2617 的 qop 算法拼装并校验通过。 */
    const AuthConfig config = MakeConfig();
    const std::string uri = "/Streaming/Channels/101";
    const std::string nonce = "n0nce";
    const std::string cnonce = "c0ffee";
    const std::string nc = "00000001";

    const std::string ha1 = Md5Hex(config.user + ":" + config.realm + ":" + config.password);
    const std::string ha2 = Md5Hex(std::string("SETUP") + ":" + uri);
    const std::string response = Md5Hex(ha1 + ":" + nonce + ":" + nc + ":" + cnonce + ":auth:" + ha2);

    const std::string header = "Digest username=\"admin\", realm=\"" + config.realm + "\", nonce=\"" + nonce + "\", uri=\"" + uri +
                               "\", qop=auth, nc=" + nc + ", cnonce=\"" + cnonce + "\", response=\"" + response + "\"";
    RTSP_CHECK(VerifyDigest(config, "SETUP", uri, header, nonce) == AuthResult::Ok);
}

RTSP_TEST_CASE(digest_rejects_wrong_password_and_nonce)
{
    /* 场景：四种非法鉴权输入；预期各自返回对应的失败结果。 */
    const AuthConfig config = MakeConfig();
    const std::string uri = "/Streaming/Channels/101";
    const std::string nonce = "n1";

    const std::string wrong_ha1 = Md5Hex(std::string("admin:") + config.realm + ":wrong");
    const std::string ha2 = Md5Hex(std::string("PLAY") + ":" + uri);
    const std::string response = Md5Hex(wrong_ha1 + ":" + nonce + ":" + ha2);
    const std::string header = "Digest username=\"admin\", nonce=\"" + nonce + "\", uri=\"" + uri + "\", response=\"" + response + "\"";
    /* 密码错误：response 对不上。 */
    RTSP_CHECK(VerifyDigest(config, "PLAY", uri, header, nonce) == AuthResult::BadCredentials);
    /* nonce 与服务端当前值不一致。 */
    RTSP_CHECK(VerifyDigest(config, "PLAY", uri, header, "other-nonce") == AuthResult::BadNonce);
    /* Authorization 头缺失。 */
    RTSP_CHECK(VerifyDigest(config, "PLAY", uri, "", nonce) == AuthResult::Missing);
    /* 非 Digest 方案（Basic）。 */
    RTSP_CHECK(VerifyDigest(config, "PLAY", uri, "Basic YWRtaW46cHdk", nonce) == AuthResult::Malformed);
}

RTSP_TEST_CASE(digest_field_parser_handles_quotes_and_spacing)
{
    /* 场景：字段值带引号/不带引号、逗号与空格混排；预期都能取到正确值，缺失字段返回空。 */
    const std::string header = "Digest username=\"admin\",nonce=abc, uri=\"/a/b\", qop=auth";
    RTSP_CHECK(DigestField(header, "username") == "admin");
    RTSP_CHECK(DigestField(header, "nonce") == "abc");
    RTSP_CHECK(DigestField(header, "uri") == "/a/b");
    RTSP_CHECK(DigestField(header, "qop") == "auth");
    RTSP_CHECK(DigestField(header, "missing").empty());
}

RTSP_TEST_CASE(nonce_store_rotates_and_matches)
{
    NonceStore store;
    /* 注意：Current 返回内部引用，取值时必须拷贝，否则会随轮换一起变化。 */
    const std::string first = store.Current(0, 300);
    RTSP_CHECK(!first.empty());
    RTSP_CHECK(store.Matches(first));
    RTSP_CHECK(store.Matches(store.Current(100 * 1000, 300))); /* TTL 内不轮换 */

    /* 超过 TTL 后轮换：旧 nonce 失效。 */
    const std::string second = store.Current(400 * 1000, 300);
    RTSP_CHECK(second != first);
    RTSP_CHECK(store.Matches(second));
    RTSP_CHECK(!store.Matches(first));
}

RTSP_TEST_CASE(digest_stale_challenge_matches_vlc_2016_parser)
{
    const AuthConfig config = MakeConfig();
    const std::string challenge = BuildDigestChallenge(config, "new-nonce", true);
    char realm[128] = {};
    char nonce[128] = {};
    char stale[16] = {};
    /* 保留 live555 2016.11.28 的参数顺序要求，加宽度限制避免测试缓冲溢出。 */
    RTSP_CHECK_EQ(std::sscanf(challenge.c_str(), "Digest realm=\"%127[^\"]\", nonce=\"%127[^\"]\", stale=%15[a-zA-Z]", realm, nonce, stale),
                  3);
    RTSP_CHECK_EQ(std::string(stale), std::string("true"));
    RTSP_CHECK_EQ(std::string(nonce), std::string("new-nonce"));
    RTSP_CHECK(BuildDigestChallenge(config, "new-nonce").find("stale=") == std::string::npos);
}

RTSP_TEST_CASE(nonce_expiry_boundary_retains_only_one_previous_value)
{
    NonceStore store;
    const std::string first = store.Current(1000, 300);
    RTSP_CHECK_EQ(store.Current(301000, 300), first);
    RTSP_CHECK(!store.MatchesExpired(first));
    const std::string second = store.Current(301001, 300);
    RTSP_CHECK(first != second);
    RTSP_CHECK(store.MatchesExpired(first));
    RTSP_CHECK(!store.Matches(first));
    RTSP_CHECK(!store.MatchesExpired(second));
    RTSP_CHECK(!store.MatchesExpired("unknown"));
    store.Current(601002, 300);
    RTSP_CHECK(!store.MatchesExpired(first));
    RTSP_CHECK(store.MatchesExpired(second));
    store.Rotate();
    RTSP_CHECK(!store.MatchesExpired(second));
}

RTSP_TEST_CASE(sha256_fips_and_block_boundary_vectors)
{
    RTSP_CHECK_EQ(Sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    RTSP_CHECK_EQ(Sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(1000000, 'a')), std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(55, 'a')), std::string("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(56, 'a')), std::string("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(63, 'a')), std::string("7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(64, 'a')), std::string("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(65, 'a')), std::string("635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(119, 'a')), std::string("31eba51c313a5c08226adf18d4a359cfdfd8d2e816b13f4af952f7ea6584dcfb"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(120, 'a')), std::string("2f3d335432c70b580af0e8e1b3674a7c020d683aa5f73aaaedfdc55af904c21c"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(127, 'a')), std::string("c57e9278af78fa3cab38667bef4ce29d783787a2f731d4e12200270f0c32320a"));
    RTSP_CHECK_EQ(Sha256Hex(std::string(128, 'a')), std::string("6836cf13bac400e9105071cd6af47084dfacad4e5e302c94bfed24e013afb73e"));
    std::string binary;
    for (unsigned i = 0; i < 256; ++i)
        binary.push_back(static_cast<char>(i));
    RTSP_CHECK_EQ(Sha256Hex(binary), std::string("40aff2e9d2d8922e47afd4648e6967497158785fbd1da870e7110266bf944880"));
}

RTSP_TEST_CASE(auth_algorithms_and_modes_use_independent_digest_vectors)
{
    // 固定响应由 Python hashlib 独立计算，不能以被测 hash 同时构造和验证。
    AuthConfig config;
    config.user = "camera";
    config.realm = "test realm";
    config.password = "test password";
    const std::string prefix = "Digest username=\"camera\", realm=\"test realm\", nonce=\"nonce1\", uri=\"/live\", ";
    const std::string md5 = prefix + "algorithm=MD5, response=\"a0b9fd29b20286998291b0c35e802ece\"";
    const std::string sha = prefix + "algorithm=SHA-256, response=\"9965c4846b3a446339a6d32c54e9b6a0672eaafa872cd97ad1cf23f0476e8dfe\"";
    const std::string sha_qop = prefix + "algorithm=SHA-256, qop=auth, nc=00000001, cnonce=\"client1\", "
                                         "response=\"69b2cfd9abdd85b7c2af5487fdfd30fee593b3d6f88c0158ce9b570504515b50\"";
    const std::string basic = "Basic Y2FtZXJhOnRlc3QgcGFzc3dvcmQ=";
    for (AuthMode mode : { AuthMode::Digest, AuthMode::DigestBasic })
    {
        config.mode = mode;
        for (DigestAlgorithm algorithm : { DigestAlgorithm::Md5, DigestAlgorithm::Sha256, DigestAlgorithm::Md5Sha256 })
        {
            config.algorithm = algorithm;
            RTSP_CHECK((VerifyDigest(config, "PLAY", "/live", md5, "nonce1") == AuthResult::Ok) == (algorithm != DigestAlgorithm::Sha256));
            RTSP_CHECK((VerifyDigest(config, "PLAY", "/live", sha, "nonce1") == AuthResult::Ok) == (algorithm != DigestAlgorithm::Md5));
            RTSP_CHECK((VerifyDigest(config, "PLAY", "/live", sha_qop, "nonce1") == AuthResult::Ok) == (algorithm != DigestAlgorithm::Md5));
            RTSP_CHECK((VerifyDigest(config, "PLAY", "/live", basic, "nonce1") == AuthResult::Ok) == (mode == AuthMode::DigestBasic));
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", basic + "x", "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5 + ", algorithm=unknown", "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5 + ", qop=auth-int", "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5 + ", qop=auth, qop=auth", "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5 + ", qop=auth", "nonce1") != AuthResult::Ok);
            config.password = "wrong";
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5, "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", sha_qop, "nonce1") != AuthResult::Ok);
            RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", basic, "nonce1") != AuthResult::Ok);
            config.password = "test password";
        }
    }
    config.mode = AuthMode::Digest;
    config.algorithm = DigestAlgorithm::Sha256;
    RTSP_CHECK(VerifyDigest(config, "PLAY", "/live", md5.substr(0, prefix.size()) + md5.substr(prefix.size() + 15), "nonce1") !=
               AuthResult::Ok);
    RTSP_CHECK(BuildDigestChallenge(config, "new", true).find("stale=true, algorithm=SHA-256") != std::string::npos);
    RTSP_CHECK(DigestField("Digest username=\"x, algorithm=SHA-256\", algorithm=MD5", "algorithm") == "MD5");
}
