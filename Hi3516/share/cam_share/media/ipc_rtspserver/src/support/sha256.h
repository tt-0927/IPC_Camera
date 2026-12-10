#pragma once

#include "support/string_view.h"
#include <string>

namespace ipc_rtsp
{
namespace detail
{
/** SHA-256 小写十六进制摘要；输入可含零字节，不复制整段输入。 */
std::string Sha256Hex(StringView data);
} // namespace detail
} // namespace ipc_rtsp
