// Akeno Gaming Hub - code pages of RPG Maker 2000/2003 games without ICU or iconv.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The PS5's libc has neither ICU nor iconv, so liblcf (liblcf-codepage.patch) converts
// game text through these functions. Decoders and encoders follow the WHATWG Encoding
// Standard (https://encoding.spec.whatwg.org/) with its index tables, which are generated
// into akeno_codepage_tables.inc by native/tools/easyrpg.sh from a pinned commit of
// github.com/whatwg/encoding (BSD-3-Clause for portions in source code):
//   932  Shift_JIS as Windows-31J (CP932: NEC row 13, IBM extensions, ～ as U+FF5E)
//   949  EUC-KR with the Unified Hangul Code extension (CP949)
//   936  GBK (CP936; four-byte GB18030 sequences are not used by RPG Maker games)
//   950  Big5 (CP950, plus HKSCS when decoding)
//   874, 1250-1258  the Windows single-byte code pages
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace akeno_codepage
{

constexpr int utf8 = 65001;

// "932", "ibm-943_P15A-2003", "Shift_JIS", "windows-1251", "cp949", "utf-8" ... -> the code
// page number; 0 when unknown.
int codepage_for(std::string_view encoding);
bool supported(int codepage);

// Invalid input becomes U+FFFD (decoding) or '?' (encoding). Both return how many
// sequences were replaced, 0 for a clean conversion.
std::size_t to_utf8(int codepage, std::string_view in, std::string &out);
std::size_t from_utf8(int codepage, std::string_view in, std::string &out);

// Likely code pages of a game's text, best first, as code page numbers ("932").
// Always ends with "1252", the RPG Maker default.
std::vector<std::string> detect(std::string_view text);

} // namespace akeno_codepage
