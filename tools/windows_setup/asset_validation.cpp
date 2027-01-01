#include "asset_validation.h"
#include "retail_variants.h"
#include "xmf_compat.h"
#include <cstring>
#include <algorithm>
namespace wotw_setup {
namespace {
std::uint32_t u32(const Bytes& b, std::size_t p) {
    if (p > b.size() || b.size() - p < 4) throw std::runtime_error("header is incomplete");
    return std::uint32_t(b[p]) | (std::uint32_t(b[p+1]) << 8) |
        (std::uint32_t(b[p+2]) << 16) | (std::uint32_t(b[p+3]) << 24);
}
}
std::string unknown_structure(const Bytes& b, bool xbe) {
    try {
        if (xbe) {
            if (b.size() < 0x178 || std::memcmp(b.data(), "XBEH", 4))
                return "corrupt: missing or incomplete Xbox executable header";
            auto base = u32(b, 0x104), cert = u32(b, 0x118);
            auto count = u32(b, 0x11c), table = u32(b, 0x120);
            if (table < base || cert < base || std::uint64_t(table-base) + std::uint64_t(count)*56 > b.size() ||
                std::uint64_t(cert-base) + 0x1d0 > b.size())
                return "corrupt: executable section table or certificate is out of bounds";
            for (unsigned i=0; i<count; ++i) {
                auto off = table-base + i*56;
                if (std::uint64_t(u32(b,off+12)) + u32(b,off+16) > b.size())
                    return "corrupt: executable section data is incomplete";
            }
            return "unsupported: structurally valid Xbox executable; address-specific runtime and prompt patches require a verified code revision";
        }
        if (b.size() < 4) return "corrupt: file header is incomplete";
        if (std::memcmp(b.data(), "XMF", 3)) return "unknown: content does not match the verified asset; it may be modified, from another platform, or damaged";
        if (b[3] != '1') return "unsupported: unrecognized XMF container version";
        if (b.size() < 48) return "corrupt: XMF1 header is incomplete";
        std::uint64_t end = 48;
        const unsigned fields[] = {28,32,36,40,24,44};
        const char* tags[] = {"IXMF","OXMF","RXMF","TXMF","IDSF","FXMF"};
        for (unsigned i=0;i<6;++i) {
            auto n = i==4 && u32(b,20)==0xabcd ? 0 : u32(b,fields[i]);
            if (!n && i==4) continue;
            if (n<4 || end+n>b.size() || std::memcmp(b.data()+end,tags[i],4))
                return "corrupt: XMF section tag or declared length is invalid";
            end += n;
        }
        if (end != b.size()) return "corrupt: XMF declared lengths do not match file length";
        return "unsupported: structurally valid XMF1 container with unverified content; its revision and integrity are not established";
    } catch (const std::exception&) { return "corrupt: incomplete format header"; }
}
FileDiagnostic check_asset(const GameFile& e, const Bytes& data) {
    FileDiagnostic r;
    r.path=e.path; r.bytes=data.size(); r.sha256=sha256(data);
    r.expected_bytes=e.bytes; r.expected_sha256=e.sha256;
    if (r.bytes==e.bytes && r.sha256==e.sha256) { r.status="supported"; r.detail="Canonical working asset"; return r; }
    if (r.path=="GFX/SFX/FONT.xmf" && r.sha256=="e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e") {
        r.status="supported"; r.detail="Previously prepared Switch font"; return r;
    }
    for (const auto& v : RETAIL_VARIANTS)
        if (r.path==v.path && r.bytes==v.bytes && r.sha256==v.sha256) {
            inspect_xmf(data);
            r.status="retail_needs_conversion"; r.detail="Verified Xbox retail arena; normalize to canonical working asset";
            return r;
        }
    r.detail=unknown_structure(data);
    r.status=r.detail.rfind("corrupt:",0)==0 ? "corrupted_or_incomplete" : "unsupported_revision";
    // Arena containers permit a deeper graph/mip check. An unfamiliar graph is not
    // evidence that an arbitrary retail revision is corrupt.
    for (const auto& v : RETAIL_VARIANTS) if (r.path==v.path && r.status=="unsupported_revision") {
        try { inspect_xmf(data); r.detail="Structurally valid arena including mesh references and texture mip extents; unknown content is not accepted"; }
        catch (const std::exception&) {}
    }
    return r;
}
}
