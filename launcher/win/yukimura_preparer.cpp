#include "yukimura_preparer.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>

namespace yukimura {
namespace {

using Bytes = std::vector<uint8_t>;

bool read_file_bytes(const std::filesystem::path& p, Bytes& out, std::string& err) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) {
        err = "Cannot open file: " + p.filename().string();
        return false;
    }
    auto sz = f.tellg();
    if (sz <= 0) {
        err = "Empty file: " + p.filename().string();
        return false;
    }
    if (sz > 512LL * 1024 * 1024) {
        err = "File exceeds 512 MiB limit: " + p.filename().string();
        return false;
    }
    out.resize(static_cast<size_t>(sz));
    f.seekg(0, std::ios::beg);
    if (!f.read(reinterpret_cast<char*>(out.data()), sz)) {
        err = "Read error: " + p.filename().string();
        return false;
    }
    return true;
}

bool write_file_bytes(const std::filesystem::path& p, const void* data, size_t size, std::string& err) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size))) {
        err = "Cannot write file: " + p.filename().string();
        return false;
    }
    return true;
}

template <typename T>
bool read_le(const Bytes& b, size_t off, T& v) {
    if (off > b.size() || sizeof(T) > b.size() - off) return false;
    std::memcpy(&v, b.data() + off, sizeof(T));
    return true;
}

template <typename T>
void append_le(Bytes& b, T v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    b.insert(b.end(), p, p + sizeof(T));
}

template <typename T>
void put_le(Bytes& b, size_t off, T v) {
    std::memcpy(b.data() + off, &v, sizeof(T));
}

// Compact standalone SHA-256 (for eboot.bin cache validation)
std::string sha256_hex(const uint8_t* data, size_t len) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t h[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };
    auto process = [&](const uint8_t block[64]) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (uint32_t(block[i*4]) << 24) | (uint32_t(block[i*4+1]) << 16) |
                   (uint32_t(block[i*4+2]) << 8) | uint32_t(block[i*4+3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    };
    size_t i = 0;
    for (; i + 64 <= len; i += 64) process(data + i);
    uint8_t tail[128] = {0};
    size_t rem = len - i;
    if (rem) std::memcpy(tail, data + i, rem);
    tail[rem] = 0x80;
    size_t pad_len = (rem < 56) ? 64 : 128;
    uint64_t bits = uint64_t(len) * 8;
    for (int j = 0; j < 8; ++j) tail[pad_len - 1 - j] = uint8_t((bits >> (j * 8)) & 0xff);
    process(tail);
    if (pad_len == 128) process(tail + 64);
    char hex[65];
    for (int j = 0; j < 8; ++j) std::snprintf(hex + j * 8, 9, "%08x", h[j]);
    return std::string(hex, 64);
}

struct Phdr {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
};

struct ElfModule {
    Bytes elf;
    uint64_t entry = 0;
    std::vector<Phdr> ph;
    std::map<uint64_t, uint64_t> tags;
    std::map<std::string, std::pair<std::string, uint16_t>> libraries;
    std::map<std::string, std::pair<std::string, uint16_t>> modules;

    struct SymId {
        std::string nid;
        std::string lib_name;
        uint16_t lib_ver = 0;
        std::string mod_name;
        uint16_t mod_ver = 0;
        bool valid = false;
        bool operator==(const SymId& o) const {
            return valid == o.valid && nid == o.nid && lib_name == o.lib_name &&
                   lib_ver == o.lib_ver && mod_name == o.mod_name && mod_ver == o.mod_ver;
        }
        bool operator<(const SymId& o) const {
            return std::tie(valid, nid, lib_name, lib_ver, mod_name, mod_ver) <
                   std::tie(o.valid, o.nid, o.lib_name, o.lib_ver, o.mod_name, o.mod_ver);
        }
    };

    struct Symbol {
        std::string name;
        uint8_t type = 0;
        uint8_t binding = 0;
        uint16_t section = 0;
        uint64_t value = 0;
        uint64_t size = 0;
        SymId id;
    };

    struct Reloc {
        uint64_t target;
        uint32_t kind;
        uint32_t sym;
        int64_t addend;
    };

    std::vector<Symbol> symbols;
    std::vector<Reloc> relocs;
};

std::string encode_id(uint64_t value) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
    std::string res(1, alphabet[value & 63]);
    value >>= 6;
    while (value) {
        res.insert(res.begin(), alphabet[value & 63]);
        value >>= 6;
    }
    return res;
}

bool parse_self_bytes(const Bytes& data, Bytes& elf_out, uint64_t& entry_out,
                      std::vector<Phdr>& ph_out, std::string& err) {
    if (data.size() < 64) {
        err = "SELF/ELF file too small";
        return false;
    }
    bool plain_elf = (data[0] == 0x7f && data[1] == 'E' && data[2] == 'L' && data[3] == 'F');
    bool is_self = (data[0] == 0x4f && data[1] == 0x15 && data[2] == 0x3d && data[3] == 0x1d);
    if (!plain_elf && !is_self) {
        err = "Expected PS4 SELF or ELF";
        return false;
    }
    uint16_t seg_count = 0;
    size_t base = 0;
    if (is_self) {
        if (!read_le(data, 24, seg_count)) { err = "Truncated SELF header"; return false; }
        base = 32 + size_t(seg_count) * 32;
    }
    if (base + 64 > data.size()) { err = "Truncated ELF header"; return false; }
    if (std::memcmp(data.data() + base, "\x7f""ELF\x02\x01\x01", 7) != 0) {
        err = "Expected little-endian 64-bit ELF";
        return false;
    }
    uint16_t e_machine = 0, e_phentsize = 0, e_phnum = 0;
    uint64_t e_entry = 0, e_phoff = 0;
    read_le(data, base + 18, e_machine);
    read_le(data, base + 24, e_entry);
    read_le(data, base + 32, e_phoff);
    read_le(data, base + 54, e_phentsize);
    read_le(data, base + 56, e_phnum);
    if (e_machine != 62 || e_phentsize != 56 || e_phnum == 0 || e_phnum >= 256) {
        err = "Unsupported x86-64 ELF program headers";
        return false;
    }
    ph_out.resize(e_phnum);
    size_t header_end = size_t(e_phoff) + size_t(e_phnum) * 56;
    size_t end = header_end;
    for (uint16_t i = 0; i < e_phnum; ++i) {
        size_t o = base + size_t(e_phoff) + size_t(i) * 56;
        Phdr& p = ph_out[i];
        if (!read_le(data, o, p.type) || !read_le(data, o + 4, p.flags) ||
            !read_le(data, o + 8, p.offset) || !read_le(data, o + 16, p.vaddr) ||
            !read_le(data, o + 24, p.paddr) || !read_le(data, o + 32, p.filesz) ||
            !read_le(data, o + 40, p.memsz) || !read_le(data, o + 48, p.align)) {
            err = "Truncated program header";
            return false;
        }
        if (p.offset + p.filesz > end) end = size_t(p.offset + p.filesz);
    }
    if (end > 512ULL * 1024 * 1024) {
        err = "ELF image exceeds 512 MiB limit";
        return false;
    }
    entry_out = e_entry;
    if (plain_elf) {
        if (end > data.size()) { err = "Truncated ELF data"; return false; }
        elf_out.assign(data.begin(), data.begin() + static_cast<ptrdiff_t>(end));
        return true;
    }
    elf_out.assign(end, 0);
    if (base + header_end > data.size()) { err = "Truncated SELF ELF headers"; return false; }
    std::memcpy(elf_out.data(), data.data() + base, header_end);
    std::vector<std::pair<uint64_t, uint64_t>> covered;
    covered.push_back({0, header_end});
    for (uint16_t i = 0; i < seg_count; ++i) {
        uint64_t flags=0, off=0, sz=0, mem=0;
        size_t so = 32 + size_t(i) * 32;
        read_le(data, so, flags);
        read_le(data, so + 8, off);
        read_le(data, so + 16, sz);
        read_le(data, so + 24, mem);
        if (!(flags & 0x800)) continue;
        if (flags & 10) {
            err = "Encrypted or compressed SELF segment is not supported (need decrypted fSELF dump)";
            return false;
        }
        uint64_t idx = (flags >> 20) & 4095;
        if (idx >= ph_out.size()) { err = "Invalid SELF segment index"; return false; }
        const Phdr& p = ph_out[idx];
        if (sz != p.filesz || sz != mem || off + sz > data.size()) {
            err = "Unsupported blocked SELF segment layout";
            return false;
        }
        std::memcpy(elf_out.data() + p.offset, data.data() + off, size_t(sz));
        covered.push_back({p.offset, p.offset + sz});
    }
    for (const auto& p : ph_out) {
        if (!p.filesz) continue;
        bool ok = false;
        for (auto [a, z] : covered) {
            if (a <= p.offset && p.offset + p.filesz <= z) { ok = true; break; }
        }
        if (!ok && (p.type == 1 || p.type == 2 || p.type == 0x61000000 || p.type == 0x61000010)) {
            err = "Required ELF segment missing from SELF";
            return false;
        }
    }
    return true;
}

bool load_module(const std::filesystem::path& path, ElfModule& m, std::string& err) {
    Bytes src;
    if (!read_file_bytes(path, src, err)) return false;
    if (!parse_self_bytes(src, m.elf, m.entry, m.ph, err)) return false;

    const Phdr* dp = nullptr;
    const Phdr* lp = nullptr;
    for (const auto& p : m.ph) {
        if (p.type == 2 && !dp) dp = &p;
        if (p.type == 0x61000000 && !lp) lp = &p;
    }
    if (!dp || !lp) { err = "Missing PT_DYNAMIC or PT_SCE_DYNLIBDATA"; return false; }

    std::vector<std::pair<uint64_t, uint64_t>> dyn;
    for (uint64_t pos = dp->offset; pos + 16 <= dp->offset + dp->filesz; pos += 16) {
        uint64_t tag = 0, val = 0;
        read_le(m.elf, size_t(pos), tag);
        read_le(m.elf, size_t(pos + 8), val);
        if (tag == 0) break;
        dyn.push_back({tag, val});
        m.tags[tag] = val;
    }
    size_t blob_off = size_t(lp->offset);
    size_t blob_sz = size_t(lp->filesz);
    if (blob_off + blob_sz > m.elf.size()) { err = "Out-of-bounds dynlibdata"; return false; }

    auto get_str = [&](uint64_t off) -> std::string {
        size_t str_base = blob_off + size_t(m.tags[0x61000035]);
        size_t str_sz = size_t(m.tags[0x61000037]);
        if (off >= str_sz) return {};
        const char* s = reinterpret_cast<const char*>(m.elf.data() + str_base + off);
        size_t max_len = str_sz - size_t(off);
        size_t len = 0;
        while (len < max_len && s[len] != '\0') ++len;
        return std::string(s, len);
    };

    for (auto [tag, val] : dyn) {
        if (tag == 0x61000013 || tag == 0x61000015 || tag == 0x6100000d || tag == 0x6100000f) {
            auto& tbl = (tag == 0x61000013 || tag == 0x61000015) ? m.libraries : m.modules;
            std::string key = encode_id(val >> 48);
            tbl[key] = {get_str(val & 0xffffffffULL), uint16_t((val >> 32) & 0xffff)};
        }
    }

    auto make_id = [&](const std::string& name) -> ElfModule::SymId {
        ElfModule::SymId id;
        auto p1 = name.find('#');
        if (p1 == std::string::npos) return id;
        auto p2 = name.find('#', p1 + 1);
        if (p2 == std::string::npos || name.find('#', p2 + 1) != std::string::npos) return id;
        std::string n = name.substr(0, p1);
        std::string l = name.substr(p1 + 1, p2 - p1 - 1);
        std::string mod = name.substr(p2 + 1);
        auto lit = m.libraries.find(l);
        auto mit = m.modules.find(mod);
        if (lit == m.libraries.end() || mit == m.modules.end()) return id;
        id.nid = n;
        id.lib_name = lit->second.first;
        id.lib_ver = lit->second.second;
        id.mod_name = mit->second.first;
        id.mod_ver = mit->second.second;
        id.valid = true;
        return id;
    };

    size_t sym_off = blob_off + size_t(m.tags[0x61000039]);
    size_t sym_sz = size_t(m.tags[0x6100003f]);
    if (sym_sz % 24 != 0 || sym_off + sym_sz > m.elf.size()) {
        err = "Bad symbol table";
        return false;
    }
    m.symbols.reserve(sym_sz / 24);
    for (size_t pos = 0; pos < sym_sz; pos += 24) {
        uint32_t name_off = 0;
        uint8_t info = 0, other = 0;
        uint16_t shndx = 0;
        uint64_t val = 0, sz = 0;
        read_le(m.elf, sym_off + pos, name_off);
        read_le(m.elf, sym_off + pos + 4, info);
        read_le(m.elf, sym_off + pos + 5, other);
        read_le(m.elf, sym_off + pos + 6, shndx);
        read_le(m.elf, sym_off + pos + 8, val);
        read_le(m.elf, sym_off + pos + 16, sz);
        ElfModule::Symbol sym;
        sym.name = get_str(name_off);
        sym.type = info & 15;
        sym.binding = info >> 4;
        sym.section = shndx;
        sym.value = val;
        sym.size = sz;
        if (!sym.name.empty()) sym.id = make_id(sym.name);
        m.symbols.push_back(std::move(sym));
    }

    const std::pair<uint64_t, uint64_t> rtables[2] = {
        {0x61000029, 0x6100002d},
        {0x6100002f, 0x61000031}
    };
    for (auto [ot, st] : rtables) {
        size_t roff = blob_off + size_t(m.tags[ot]);
        size_t rsz = size_t(m.tags[st]);
        if (rsz % 24 != 0 || roff + rsz > m.elf.size()) {
            err = "Bad relocation table";
            return false;
        }
        for (size_t pos = 0; pos < rsz; pos += 24) {
            uint64_t target = 0, info = 0;
            int64_t addend = 0;
            read_le(m.elf, roff + pos, target);
            read_le(m.elf, roff + pos + 8, info);
            read_le(m.elf, roff + pos + 16, addend);
            m.relocs.push_back({target, uint32_t(info & 0xffffffffULL), uint32_t(info >> 32), addend});
        }
    }
    return true;
}

std::string canonical_name(const ElfModule::SymId& id, const std::string& fallback) {
    return id.valid ? (id.nid + "#" + id.lib_name) : fallback;
}

void patch_fs_loads(Bytes& image, const std::vector<Phdr>& ph, uint64_t base) {
    static const uint8_t fs_load[9] = {0x64, 0x48, 0x8b, 0x04, 0x25, 0x00, 0x00, 0x00, 0x00};
    for (const auto& p : ph) {
        if (p.type != 1 || !(p.flags & 1)) continue;
        size_t start = size_t(base + p.vaddr);
        size_t end = size_t(base + p.vaddr + p.filesz);
        for (size_t pos = start; pos + 9 <= end; ++pos) {
            if (std::memcmp(image.data() + pos, fs_load, 9) == 0) {
                image[pos] = 0x65;
                pos += 8;
            }
        }
    }
}

bool check_libc_init_env_is_ret(const ElfModule& libc) {
    // NID of "_init_env" is "bzQExy189ZI"
    for (const auto& s : libc.symbols) {
        if (!s.section || s.type != 2 || !s.id.valid) continue;
        if (s.id.nid == "bzQExy189ZI") {
            for (const auto& p : libc.ph) {
                if (p.type == 1 && (p.flags & 1) && p.vaddr <= s.value && s.value < p.vaddr + p.filesz) {
                    size_t off = size_t(p.offset + s.value - p.vaddr);
                    return s.size == 1 && off < libc.elf.size() && libc.elf[off] == 0xc3;
                }
            }
        }
    }
    return false;
}

// ---- Pattern finder & patches (matches launcher/basara4_patches.py 1:1) ----

struct Pattern {
    std::vector<int> bytes; // -1 = wildcard
};

Pattern parse_pattern(const char* text) {
    Pattern p;
    std::istringstream iss(text);
    std::string tok;
    while (iss >> tok) {
        if (tok == "??") p.bytes.push_back(-1);
        else p.bytes.push_back(std::stoi(tok, nullptr, 16));
    }
    return p;
}

std::vector<size_t> find_pattern(const Bytes& image, const char* text) {
    Pattern pat = parse_pattern(text);
    std::vector<size_t> res;
    if (pat.bytes.empty() || pat.bytes.size() > image.size()) return res;
    // Find longest fixed anchor
    size_t best_a = 0, best_b = 0, run_start = 0;
    bool in_run = false;
    for (size_t i = 0; i <= pat.bytes.size(); ++i) {
        if (i < pat.bytes.size() && pat.bytes[i] >= 0) {
            if (!in_run) { run_start = i; in_run = true; }
        } else if (in_run) {
            if (i - run_start > best_b - best_a) { best_a = run_start; best_b = i; }
            in_run = false;
        }
    }
    Bytes anchor;
    for (size_t i = best_a; i < best_b; ++i) anchor.push_back(uint8_t(pat.bytes[i]));
    const uint8_t* begin = image.data();
    const uint8_t* end = image.data() + image.size();
    const uint8_t* cur = begin;
    while (cur < end) {
        auto it = std::search(cur, end, anchor.begin(), anchor.end());
        if (it == end) break;
        size_t at = size_t(it - begin);
        if (at >= best_a) {
            size_t s = at - best_a;
            if (s + pat.bytes.size() <= image.size()) {
                bool ok = true;
                for (size_t i = 0; i < pat.bytes.size(); ++i) {
                    if (pat.bytes[i] >= 0 && image[s + i] != uint8_t(pat.bytes[i])) { ok = false; break; }
                }
                if (ok) res.push_back(s);
            }
        }
        cur = it + 1;
    }
    return res;
}

} // namespace

bool read_sfo(const std::filesystem::path& sfo_path, SfoInfo& out, std::string& err) {
    Bytes data;
    if (!read_file_bytes(sfo_path, data, err)) return false;
    if (data.size() < 20 || std::memcmp(data.data(), "\0PSF", 4) != 0) {
        err = "Invalid param.sfo signature";
        return false;
    }
    uint32_t ver=0, keys_off=0, vals_off=0, count=0;
    read_le(data, 4, ver);
    read_le(data, 8, keys_off);
    read_le(data, 12, vals_off);
    read_le(data, 16, count);
    if (count > 4096 || 20 + size_t(count) * 16 > data.size()) {
        err = "Invalid param.sfo header";
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t k_off=0, fmt=0;
        uint32_t len=0, cap=0, v_off=0;
        size_t e = 20 + size_t(i) * 16;
        read_le(data, e, k_off);
        read_le(data, e + 2, fmt);
        read_le(data, e + 4, len);
        read_le(data, e + 8, cap);
        read_le(data, e + 12, v_off);
        size_t ks = size_t(keys_off) + k_off;
        size_t vs = size_t(vals_off) + v_off;
        if (ks >= data.size() || vs + len > data.size()) continue;
        size_t ke = ks;
        while (ke < data.size() && data[ke] != 0) ++ke;
        std::string key(reinterpret_cast<const char*>(data.data() + ks), ke - ks);
        if (fmt == 0x0404 && len >= 4) {
            uint32_t iv = 0;
            read_le(data, vs, iv);
            if (key == "USER_DEFINED_PARAM_1") out.user_params[0] = iv;
            else if (key == "USER_DEFINED_PARAM_2") out.user_params[1] = iv;
            else if (key == "USER_DEFINED_PARAM_3") out.user_params[2] = iv;
            else if (key == "USER_DEFINED_PARAM_4") out.user_params[3] = iv;
        } else {
            size_t slen = len;
            while (slen > 0 && data[vs + slen - 1] == 0) --slen;
            std::string val(reinterpret_cast<const char*>(data.data() + vs), slen);
            if (key == "TITLE") out.title = val;
            else if (key == "TITLE_ID") out.title_id = val;
            else if (key == "APP_VER") out.app_ver = val;
            else if (key == "CONTENT_ID") out.content_id = val;
            else if (key == "CATEGORY") out.category = val;
        }
    }
    return true;
}

bool is_valid_game_dir(const std::filesystem::path& dir) {
    std::error_code ec;
    return std::filesystem::is_regular_file(dir / "eboot.bin", ec) &&
           std::filesystem::is_regular_file(dir / "sce_sys" / "param.sfo", ec) &&
           std::filesystem::is_regular_file(dir / "sce_module" / "libc.prx", ec);
}

std::vector<DlcEntry> scan_dlc_dir(const std::filesystem::path& dlc_dir, const std::string& expected_title_id) {
    std::vector<DlcEntry> result;
    std::error_code ec;
    if (dlc_dir.empty() || !std::filesystem::is_directory(dlc_dir, ec)) return result;

    std::vector<std::filesystem::path> dirs;
    for (const auto& ent : std::filesystem::directory_iterator(dlc_dir, ec)) {
        if (ent.is_directory(ec) && std::filesystem::is_regular_file(ent.path() / "sce_sys" / "param.sfo", ec)) {
            dirs.push_back(ent.path());
        }
    }
    std::sort(dirs.begin(), dirs.end(), [](const auto& a, const auto& b) {
        return a.filename().string() < b.filename().string();
    });

    for (const auto& p : dirs) {
        DlcEntry d;
        d.folder_name = p.filename().string();
        SfoInfo sfo;
        std::string err;
        if (!read_sfo(p / "sce_sys" / "param.sfo", sfo, err)) {
            d.error = "param.sfo: " + err;
            result.push_back(std::move(d));
            continue;
        }
        d.title = sfo.title.empty() ? d.folder_name : sfo.title;
        d.content_id = sfo.content_id;
        d.title_id = sfo.title_id;
        if (sfo.category != "ac") {
            d.error = "CATEGORY != ac";
        } else if (!expected_title_id.empty() && sfo.title_id != expected_title_id) {
            d.error = "TITLE_ID " + (sfo.title_id.empty() ? "?" : sfo.title_id) + " != " + expected_title_id;
        } else if (sfo.content_id.size() != 36) {
            d.error = "Invalid CONTENT_ID length";
        } else {
            std::string lbl = sfo.content_id.substr(20, 16);
            bool ok = (lbl.size() == 16);
            for (unsigned char c : lbl) {
                if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')) {
                    ok = false; break;
                }
            }
            if (!ok) {
                d.error = "Invalid entitlement label";
            } else {
                d.label = lbl;
                d.valid = true;
            }
        }
        result.push_back(std::move(d));
    }
    return result;
}

namespace {
bool hex_to_bytes(const std::string& hex, std::vector<uint8_t>& out) {
    out.clear();
    std::string clean;
    for (char c : hex) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        clean.push_back(c);
    }
    if (clean.size() % 2 != 0) return false;
    out.reserve(clean.size() / 2);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < clean.size(); i += 2) {
        int hi = nib(clean[i]), lo = nib(clean[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(uint8_t((hi << 4) | lo));
    }
    return true;
}

// Minimal JSON string/object scanner tailored to GoldHEN cheat JSON files.
struct MiniJson {
    const std::string& s;
    size_t i = 0;
    void ws() { while (i < s.size() && (s[i]==' '||s[i]=='\t'||s[i]=='\r'||s[i]=='\n')) ++i; }
    bool consume(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool parse_str(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i; out.clear();
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char e = s[++i];
                if (e == 'n') out.push_back('\n');
                else if (e == 't') out.push_back('\t');
                else if (e == 'r') out.push_back('\r');
                else out.push_back(e);
                ++i;
            } else {
                out.push_back(s[i++]);
            }
        }
        if (i >= s.size() || s[i] != '"') return false;
        ++i; return true;
    }
    void skip_value() {
        ws();
        if (i >= s.size()) return;
        if (s[i] == '"') { std::string tmp; parse_str(tmp); return; }
        if (s[i] == '{') {
            ++i;
            while (i < s.size()) {
                ws(); if (consume('}')) return;
                std::string k; if (!parse_str(k)) { ++i; continue; }
                consume(':'); skip_value(); consume(',');
            }
            return;
        }
        if (s[i] == '[') {
            ++i;
            while (i < s.size()) {
                ws(); if (consume(']')) return;
                skip_value(); consume(',');
            }
            return;
        }
        while (i < s.size() && s[i]!=',' && s[i]!='}' && s[i]!=']' && s[i]!=' ' && s[i]!='\t' && s[i]!='\r' && s[i]!='\n') ++i;
    }
};
} // namespace

std::vector<GoldHenMod> scan_goldhen_cheats(const std::filesystem::path& cheats_dir, const std::string& expected_title_id) {
    std::vector<GoldHenMod> mods;
    std::error_code ec;
    if (cheats_dir.empty() || !std::filesystem::is_directory(cheats_dir, ec)) return mods;

    std::vector<std::filesystem::path> files;
    for (const auto& ent : std::filesystem::directory_iterator(cheats_dir, ec)) {
        if (ent.is_regular_file(ec)) {
            auto ext = ent.path().extension().string();
            for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".json") files.push_back(ent.path());
        }
    }
    std::sort(files.begin(), files.end());

    for (const auto& fp : files) {
        std::ifstream ifs(fp, std::ios::binary);
        if (!ifs) continue;
        std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        MiniJson j{text, 0};
        if (!j.consume('{')) continue;
        std::string file_tid, file_ver;
        std::vector<GoldHenMod> file_mods;
        while (j.i < text.size()) {
            if (j.consume('}')) break;
            std::string key;
            if (!j.parse_str(key)) break;
            if (!j.consume(':')) break;
            if (key == "id") {
                j.parse_str(file_tid);
            } else if (key == "version") {
                j.parse_str(file_ver);
            } else if (key == "mods" && j.consume('[')) {
                int idx = 0;
                while (j.i < text.size()) {
                    if (j.consume(']')) break;
                    if (!j.consume('{')) { j.skip_value(); j.consume(','); continue; }
                    GoldHenMod m;
                    m.source_file = fp.filename().string();
                    m.uid = m.source_file + "::" + std::to_string(idx++);
                    while (j.i < text.size()) {
                        if (j.consume('}')) break;
                        std::string mk;
                        if (!j.parse_str(mk)) break;
                        if (!j.consume(':')) break;
                        if (mk == "name") {
                            j.parse_str(m.name);
                        } else if (mk == "memory" && j.consume('[')) {
                            while (j.i < text.size()) {
                                if (j.consume(']')) break;
                                if (!j.consume('{')) { j.skip_value(); j.consume(','); continue; }
                                std::string off_s, on_s, off_b_s;
                                while (j.i < text.size()) {
                                    if (j.consume('}')) break;
                                    std::string wk;
                                    if (!j.parse_str(wk)) break;
                                    if (!j.consume(':')) break;
                                    if (wk == "offset") j.parse_str(off_s);
                                    else if (wk == "on") j.parse_str(on_s);
                                    else if (wk == "off") j.parse_str(off_b_s);
                                    else j.skip_value();
                                    j.consume(',');
                                }
                                GoldHenWrite w;
                                try {
                                    w.offset = std::stoull(off_s, nullptr, 16);
                                } catch (...) {
                                    w.offset = 0;
                                }
                                if (w.offset > 0 && hex_to_bytes(on_s, w.on_bytes) && hex_to_bytes(off_b_s, w.off_bytes) &&
                                    !w.on_bytes.empty() && w.on_bytes.size() == w.off_bytes.size()) {
                                    m.writes.push_back(std::move(w));
                                }
                                j.consume(',');
                            }
                        } else {
                            j.skip_value();
                        }
                        j.consume(',');
                    }
                    if (!m.name.empty() && !m.writes.empty()) file_mods.push_back(std::move(m));
                    j.consume(',');
                }
            } else {
                j.skip_value();
            }
            j.consume(',');
        }
        if (!expected_title_id.empty() && !file_tid.empty() && file_tid != expected_title_id) continue;
        for (auto& m : file_mods) {
            m.title_id = file_tid;
            m.version = file_ver;
            mods.push_back(std::move(m));
        }
    }
    return mods;
}

bool prepare_game_image(const std::filesystem::path& game_dir,
                        const std::filesystem::path& out_dir,
                        const std::function<void(const std::string&)>& progress_cb,
                        std::string& err,
                        const std::vector<std::string>& enabled_dlc_labels) {
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);

    // 1. Always refresh content.bin (G3CONT02) from param.sfo + enabled DLC labels
    SfoInfo sfo;
    if (!read_sfo(game_dir / "sce_sys" / "param.sfo", sfo, err)) return false;
    {
        std::vector<std::string> valid_labels;
        for (const auto& lbl : enabled_dlc_labels) {
            if (lbl.size() == 16 && valid_labels.size() < 64) {
                valid_labels.push_back(lbl);
            }
        }
        Bytes cont;
        const char magic[8] = {'G','3','C','O','N','T','0','2'};
        cont.insert(cont.end(), magic, magic + 8);
        append_le<uint32_t>(cont, 3); // SKU = full
        for (int i = 0; i < 4; ++i) append_le<uint32_t>(cont, sfo.user_params[i]);
        append_le<uint32_t>(cont, uint32_t(valid_labels.size()));
        for (const auto& lbl : valid_labels) {
            cont.insert(cont.end(), lbl.begin(), lbl.end());
            cont.push_back(0);
        }
        if (!write_file_bytes(out_dir / "content.bin", cont.data(), cont.size(), err)) return false;
    }

    // 2. Check cache by eboot.bin SHA-256
    Bytes eboot_raw;
    if (!read_file_bytes(game_dir / "eboot.bin", eboot_raw, err)) return false;
    std::string eboot_sha = sha256_hex(eboot_raw.data(), eboot_raw.size());
    auto stamp_path = out_dir / "prepared.sha256";
    if (std::filesystem::is_regular_file(out_dir / "boot-linked.bin", ec) &&
        std::filesystem::is_regular_file(out_dir / "eboot.elf", ec) &&
        std::filesystem::is_regular_file(stamp_path, ec)) {
        std::ifstream sf(stamp_path);
        std::string cached;
        if (sf && std::getline(sf, cached) && cached == eboot_sha) {
            return true;
        }
    }

    if (progress_cb) progress_cb("正在解析 PS4 可执行映像 (eboot.bin)…");
    ElfModule main_mod;
    if (!load_module(game_dir / "eboot.bin", main_mod, err)) return false;

    std::vector<Phdr> main_loads;
    uint64_t main_size = 0;
    for (const auto& p : main_mod.ph) {
        if (p.type == 1 || p.type == 0x61000010) {
            if (p.filesz > p.memsz) { err = "Segment filesz exceeds memsz"; return false; }
            main_loads.push_back(p);
            main_size = std::max(main_size, p.vaddr + p.memsz);
        }
    }
    if (main_size == 0 || main_size > 512ULL * 1024 * 1024) {
        err = "Invalid main image size";
        return false;
    }

    auto is_mapped = [](const std::vector<Phdr>& loads, uint64_t addr, uint64_t sz = 8) {
        for (const auto& p : loads) {
            if (p.vaddr <= addr && addr + sz <= p.vaddr + p.memsz) return true;
        }
        return false;
    };
    if (!is_mapped(main_loads, main_mod.entry, 1)) { err = "Entry point outside mapped segments"; return false; }

    Bytes image(size_t(main_size), 0);
    std::vector<std::array<uint64_t, 3>> segments;
    for (const auto& p : main_loads) {
        std::memcpy(image.data() + p.vaddr, main_mod.elf.data() + p.offset, size_t(p.filesz));
        segments.push_back({p.vaddr, p.memsz, p.flags});
    }

    struct OutReloc { uint64_t target, kind; int64_t val, addend; };
    std::vector<OutReloc> relocs;
    std::map<uint32_t, uint32_t> main_import_idx;
    std::vector<std::string> names;
    std::map<ElfModule::SymId, uint32_t> identities;

    for (const auto& r : main_mod.relocs) {
        if (!is_mapped(main_loads, r.target)) { err = "Relocation outside mapped segments"; return false; }
        if (r.kind == 8) {
            relocs.push_back({r.target, 0, r.addend, 0});
        } else if (r.kind == 1 || r.kind == 6 || r.kind == 7) {
            const auto& sym = main_mod.symbols[r.sym];
            if (sym.section) {
                if (sym.section == 0xfff1) {
                    put_le<uint64_t>(image, size_t(r.target), sym.value + uint64_t(r.addend));
                } else {
                    relocs.push_back({r.target, 0, int64_t(sym.value) + r.addend, 0});
                }
            } else {
                auto it = main_import_idx.find(r.sym);
                uint32_t idx;
                if (it == main_import_idx.end()) {
                    idx = uint32_t(names.size());
                    main_import_idx[r.sym] = idx;
                    identities[sym.id] = idx;
                    names.push_back(canonical_name(sym.id, sym.name));
                } else {
                    idx = it->second;
                }
                uint64_t rk = (sym.type == 1) ? 2 : 1;
                if ((rk == 1 && r.addend != 0) || r.addend < 0 || r.addend >= 4096) {
                    err = "Unsupported import addend";
                    return false;
                }
                relocs.push_back({r.target, rk, int64_t(idx), r.addend});
            }
        } else {
            err = "Unsupported relocation type";
            return false;
        }
    }

    auto imported = [&](const ElfModule::Symbol& sym) -> uint32_t {
        auto it = identities.find(sym.id);
        if (it == identities.end()) {
            uint32_t idx = uint32_t(names.size());
            identities[sym.id] = idx;
            names.push_back(canonical_name(sym.id, sym.name));
            return idx;
        }
        return it->second;
    };

    patch_fs_loads(image, main_mod.ph, 0);

    if (progress_cb) progress_cb("正在链接系统模块 (libc.prx / libSceFios2.prx)…");
    struct ExportVal { uint64_t addr, kind; };
    std::map<ElfModule::SymId, ExportVal> exports;
    std::map<std::pair<std::string, std::string>, std::vector<ExportVal>> by_nid;
    struct ModTableEntry {
        uint64_t base, size, init, tls_addr, tls_memsz, tls_filesz, tls_mod;
    };
    std::vector<ModTableEntry> mod_table;
    uint64_t base = (main_size + 65535ULL) & ~65535ULL;
    uint64_t tls_module = 2;
    uint64_t init_env_flag = 0;

    const char* prx_names[2] = {"libc.prx", "libSceFios2.prx"};
    for (int mi = 0; mi < 2; ++mi) {
        ElfModule m;
        if (!load_module(game_dir / "sce_module" / prx_names[mi], m, err)) return false;
        if (mi == 0) init_env_flag = check_libc_init_env_is_ret(m) ? 1 : 0;

        std::vector<Phdr> loads;
        uint64_t modsize = 0;
        const Phdr* tls = nullptr;
        for (const auto& p : m.ph) {
            if (p.type == 1 || p.type == 0x61000010) {
                if (p.filesz > p.memsz) { err = "Invalid PRX segment size"; return false; }
                loads.push_back(p);
                modsize = std::max(modsize, p.vaddr + p.memsz);
            } else if (p.type == 7 && !tls) {
                tls = &p;
            }
        }
        if (base + modsize > 512ULL * 1024 * 1024) { err = "Linked image exceeds 512 MiB limit"; return false; }
        image.resize(size_t(base + modsize), 0);
        for (const auto& p : loads) {
            std::memcpy(image.data() + base + p.vaddr, m.elf.data() + p.offset, size_t(p.filesz));
            segments.push_back({base + p.vaddr, p.memsz, p.flags});
        }
        uint64_t module_id = 0;
        if (tls) {
            if (tls->filesz > tls->memsz || !is_mapped(loads, tls->vaddr, tls->memsz)) {
                err = "Unsupported PRX TLS layout";
                return false;
            }
            module_id = tls_module++;
        }
        for (const auto& r : m.relocs) {
            if (!is_mapped(loads, r.target)) { err = "PRX relocation outside image"; return false; }
            uint64_t tgt = r.target + base;
            if (r.kind == 8) {
                relocs.push_back({tgt, 0, int64_t(base) + r.addend, 0});
            } else if (r.kind == 16) {
                const auto& sym = m.symbols[r.sym];
                if (!sym.name.empty() || sym.type != 3 || r.addend != 0 || !module_id) {
                    err = "Unsupported external TLS relocation";
                    return false;
                }
                put_le<uint64_t>(image, size_t(tgt), module_id);
            } else if (r.kind == 1 || r.kind == 6 || r.kind == 7) {
                const auto& sym = m.symbols[r.sym];
                if (sym.section) {
                    if (sym.section == 0xfff1) {
                        put_le<uint64_t>(image, size_t(tgt), sym.value + uint64_t(r.addend));
                    } else {
                        relocs.push_back({tgt, 0, int64_t(base + sym.value) + r.addend, 0});
                    }
                } else if (!sym.id.valid && sym.binding == 2) {
                    put_le<uint64_t>(image, size_t(tgt), 0);
                } else {
                    uint64_t rk = (sym.type == 1) ? 2 : 1;
                    if ((rk == 1 && r.addend != 0) || r.addend < 0 || r.addend >= 4096) {
                        err = "Unsupported PRX import addend";
                        return false;
                    }
                    relocs.push_back({tgt, rk, int64_t(imported(sym)), r.addend});
                }
            } else {
                err = "Unsupported PRX relocation type";
                return false;
            }
        }
        for (const auto& s : m.symbols) {
            if (s.section && (s.binding == 1 || s.binding == 2) && s.id.valid && (s.type == 1 || s.type == 2)) {
                if (!is_mapped(loads, s.value, std::max<uint64_t>(1, s.size))) {
                    err = "PRX export outside load segments";
                    return false;
                }
                ExportVal ev{base + s.value, (s.type == 1) ? 2ULL : 1ULL};
                exports[s.id] = ev;
                by_nid[{s.id.nid, s.id.lib_name}].push_back(ev);
            }
        }
        patch_fs_loads(image, m.ph, base);
        uint64_t init_off = m.tags.count(12) ? m.tags[12] : 0;
        mod_table.push_back({
            base, modsize, base + init_off,
            tls ? base + tls->vaddr : 0, tls ? tls->memsz : 0, tls ? tls->filesz : 0, module_id
        });
        base = (base + modsize + 65535ULL) & ~65535ULL;
    }

    // Bind imports against exports (preserving exact import order by index)
    std::vector<std::pair<ElfModule::SymId, uint32_t>> ordered_ids(identities.begin(), identities.end());
    std::sort(ordered_ids.begin(), ordered_ids.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });
    std::vector<std::array<uint64_t, 3>> bindings;
    for (const auto& [id, idx] : ordered_ids) {
        auto it = exports.find(id);
        if (it != exports.end()) {
            bindings.push_back({idx, it->second.addr, it->second.kind});
        } else if (id.valid && id.lib_name == "libSceLibcInternal") {
            auto nit = by_nid.find({id.nid, "libc"});
            if (nit != by_nid.end() && nit->second.size() == 1) {
                bindings.push_back({idx, nit->second[0].addr, nit->second[0].kind});
            }
        }
    }

    uint64_t main_tls[4] = {0, 0, 0, 0};
    uint64_t procparam_vaddr = 0;
    for (const auto& p : main_mod.ph) {
        if (p.type == 7) { main_tls[0]=p.vaddr; main_tls[1]=p.filesz; main_tls[2]=p.memsz; main_tls[3]=p.align; }
        if (p.type == 0x61000001) procparam_vaddr = p.vaddr;
    }

    if (progress_cb) progress_cb("正在写入本地可执行映像 (boot-linked.bin)…");
    Bytes out_blob;
    out_blob.reserve(image.size() + 4 * 1024 * 1024);
    const char magic[8] = {'G','3','P','R','O','B','E','5'};
    out_blob.insert(out_blob.end(), magic, magic + 8);
    append_le<uint64_t>(out_blob, image.size());
    append_le<uint64_t>(out_blob, main_mod.entry);
    append_le<uint64_t>(out_blob, segments.size());
    append_le<uint64_t>(out_blob, relocs.size());
    append_le<uint64_t>(out_blob, names.size());
    append_le<uint64_t>(out_blob, init_env_flag);
    append_le<uint64_t>(out_blob, procparam_vaddr);
    for (int i = 0; i < 4; ++i) append_le<uint64_t>(out_blob, main_tls[i]);
    append_le<uint64_t>(out_blob, mod_table.size());
    for (const auto& t : mod_table) {
        append_le<uint64_t>(out_blob, t.base);
        append_le<uint64_t>(out_blob, t.size);
        append_le<uint64_t>(out_blob, t.init);
        append_le<uint64_t>(out_blob, t.tls_addr);
        append_le<uint64_t>(out_blob, t.tls_memsz);
        append_le<uint64_t>(out_blob, t.tls_filesz);
        append_le<uint64_t>(out_blob, t.tls_mod);
    }
    append_le<uint64_t>(out_blob, bindings.size());
    for (const auto& b : bindings) {
        append_le<uint64_t>(out_blob, b[0]);
        append_le<uint64_t>(out_blob, b[1]);
        append_le<uint64_t>(out_blob, b[2]);
    }
    for (const auto& s : segments) {
        append_le<uint64_t>(out_blob, s[0]);
        append_le<uint64_t>(out_blob, s[1]);
        append_le<uint64_t>(out_blob, s[2]);
    }
    for (const auto& n : names) {
        if (n.size() >= 128) { err = "Import name too long"; return false; }
        size_t pos = out_blob.size();
        out_blob.resize(pos + 128, 0);
        std::memcpy(out_blob.data() + pos, n.data(), n.size());
    }
    for (const auto& r : relocs) {
        append_le<uint64_t>(out_blob, r.target);
        append_le<uint64_t>(out_blob, r.kind);
        append_le<int64_t>(out_blob, r.val);
        append_le<int64_t>(out_blob, r.addend);
    }
    out_blob.insert(out_blob.end(), image.begin(), image.end());

    if (!write_file_bytes(out_dir / "boot-linked.bin", out_blob.data(), out_blob.size(), err)) return false;
    if (!write_file_bytes(out_dir / "eboot.elf", main_mod.elf.data(), main_mod.elf.size(), err)) return false;
    if (!write_file_bytes(stamp_path, eboot_sha.data(), eboot_sha.size(), err)) return false;
    return true;
}

std::pair<int, int> resolution_render_size(const std::string& res_key) {
    static const std::map<std::string, std::pair<int, int>> targets = {
        {"360p",  {640, 360}},  {"480p",  {854, 480}},  {"540p",  {960, 540}},
        {"720p",  {1280, 720}}, {"900p",  {1600, 900}}, {"native",{1920, 1080}},
        {"1440p", {2560, 1440}},{"1800p", {3200, 1800}},{"4K",    {3840, 2160}},
    };
    auto it = targets.find(res_key);
    auto [w, h] = (it != targets.end()) ? it->second : std::pair<int, int>{1920, 1080};
    auto round20 = [](int v) { return ((v + 19) / 20) * 20; };
    return {round20(w), round20(h)};
}

bool build_patches(const std::filesystem::path& elf_path,
                   const std::filesystem::path& out_path,
                   bool unlimited_fps,
                   const std::string& res_key,
                   int& out_write_count,
                   bool& out_fps_applied,
                   std::string& err,
                   uint32_t builtin_cheat_flags,
                   const std::vector<GoldHenMod>& enabled_goldhen_mods) {
    out_write_count = 0;
    out_fps_applied = false;
    Bytes elf;
    if (!read_file_bytes(elf_path, elf, err)) return false;

    uint64_t phoff = 0; uint16_t phentsize = 0, phnum = 0;
    read_le(elf, 0x20, phoff);
    read_le(elf, 0x36, phentsize);
    read_le(elf, 0x38, phnum);
    std::vector<std::array<uint64_t, 4>> loads; // vaddr, off, filesz, flags
    uint64_t max_end = 0;
    for (uint16_t i = 0; i < phnum; ++i) {
        size_t o = size_t(phoff) + size_t(i) * phentsize;
        uint32_t kind = 0, flags = 0; uint64_t off=0, vaddr=0, filesz=0;
        read_le(elf, o, kind);
        read_le(elf, o + 4, flags);
        read_le(elf, o + 8, off);
        read_le(elf, o + 16, vaddr);
        read_le(elf, o + 32, filesz);
        if (kind == 1) {
            loads.push_back({vaddr, off, filesz, flags});
            max_end = std::max(max_end, vaddr + filesz);
        }
    }
    Bytes img(size_t(max_end), 0);
    for (auto [vaddr, off, filesz, flags] : loads) {
        if (off + filesz <= elf.size()) std::memcpy(img.data() + vaddr, elf.data() + off, size_t(filesz));
    }

    struct Write { uint64_t offset; Bytes data; };
    std::vector<Write> writes;
    auto add_u32 = [&](uint64_t off, uint32_t v) {
        Bytes d; append_le(d, v); writes.push_back({off, std::move(d)});
    };
    auto add_pair = [&](uint64_t off, uint32_t w, uint32_t h) {
        Bytes d; append_le(d, w); append_le(d, h); writes.push_back({off, std::move(d)});
    };

    if (unlimited_fps) {
        struct LimiterSpec { const char* pat; size_t jb_off, jbe_off; uint8_t jb_disp; };
        static const LimiterSpec specs[2] = {
            {"c5 e2 5c d0 c5 f2 59 ca c5 f8 2e 0d ?? ?? ?? ?? 72 20 c4 e1 fa 2c c1 69 f8 e8 03 00 00 "
             "81 c7 18 fc ff ff e8 ?? ?? ?? ?? c5 fa 10 5d cc c5 fa 10 43 60 c5 f8 2e d8 "
             "c5 fb 10 4d d0 0f 86 ?? ?? ?? ??", 16, 59, 0x20},
            {"c5 da 5c d0 c5 fa 11 65 cc c5 f2 59 ca c5 f8 2e 0d ?? ?? ?? ?? 72 25 "
             "c4 e1 fa 2c c1 69 f8 e8 03 00 00 81 c7 18 fc ff ff e8 ?? ?? ?? ?? "
             "c5 fa 10 65 cc c5 fb 10 5d d0 c5 fa 10 43 60 c5 f8 2e e0 0f 86 ?? ?? ?? ??", 21, 64, 0x25},
        };
        for (const auto& sp : specs) {
            auto sites = find_pattern(img, sp.pat);
            if (sites.size() == 1) {
                size_t base = sites[0];
                size_t jbe = base + sp.jbe_off;
                int32_t disp = 0;
                read_le(img, jbe + 2, disp);
                writes.push_back({base + sp.jb_off, {0xeb, sp.jb_disp}});
                Bytes jmp; jmp.push_back(0xe9); append_le<int32_t>(jmp, disp + 1); jmp.push_back(0x90);
                writes.push_back({jbe, std::move(jmp)});
                out_fps_applied = true;
                break;
            }
        }
    }

    if (!res_key.empty() && res_key != "native") {
        auto [w, h] = resolution_render_size(res_key);
        for (size_t off : find_pattern(img, "41 c7 85 b8 00 00 00 80 07 00 00 41 c7 85 bc 00 00 00 38 04 00 00")) {
            add_u32(off + 7, uint32_t(w)); add_u32(off + 18, uint32_t(h));
        }
        for (size_t off : find_pattern(img, "48 b8 80 07 00 00 38 04 00 00 49 89 85 b8 00 00 00")) {
            add_pair(off + 2, uint32_t(w), uint32_t(h));
        }
        for (size_t off : find_pattern(img, "48 b8 80 07 00 00 38 04 00 00 4a 89 84 2b 80 ab 07 01")) {
            add_pair(off + 2, uint32_t(w), uint32_t(h));
        }
        for (size_t off : find_pattern(img, "48 b8 80 07 00 00 38 04 00 00 41 89 8d 30 07 08 01 49 89 84 1d 80 ab 07 01")) {
            add_pair(off + 2, uint32_t(w), uint32_t(h));
        }
        for (size_t off : find_pattern(img, "c7 83 c0 00 00 00 80 07 00 00 c7 83 c4 00 00 00 38 04 00 00")) {
            add_u32(off + 6, uint32_t(w)); add_u32(off + 16, uint32_t(h));
        }
        for (size_t off : find_pattern(img, "c7 83 b8 00 00 00 80 07 00 00 c7 83 bc 00 00 00 38 04 00 00")) {
            add_u32(off + 6, uint32_t(w)); add_u32(off + 16, uint32_t(h));
        }
        // Unclamp all 10 cGUI resolution scaling modes (Yukimura-den) so shrink-only / grow-only
        // UI elements scale proportionally with screen resolution instead of clamping at 1.0x.
        for (size_t off : find_pattern(
                 img,
                 "c5 5a 5f c8 c5 5a 5d d8 c5 f2 5e ca c5 f2 5f d8 c5 f2 5d d0 "
                 "c5 5a 5f d1 c5 5a 5d e1 c5 5a 5d c3 c5 da 5f eb c5 da 5f fa c5 da 5d e2")) {
            writes.push_back({off, {
                0xc5, 0x78, 0x28, 0xc8, // vmovaps xmm9,  xmm0 (x_scale)
                0xc5, 0x78, 0x28, 0xd8, // vmovaps xmm11, xmm0 (x_scale)
                0xc5, 0xf2, 0x5e, 0xca, // vdivss  xmm1,  xmm1, xmm2 (y_scale)
                0xc5, 0xf2, 0x5f, 0xd8, // vmaxss  xmm3,  xmm1, xmm0 (max(x, y))
                0xc5, 0xf2, 0x5d, 0xd0, // vminss  xmm2,  xmm1, xmm0 (min(x, y))
                0xc5, 0x78, 0x28, 0xd1, // vmovaps xmm10, xmm1 (y_scale)
                0xc5, 0x78, 0x28, 0xe1, // vmovaps xmm12, xmm1 (y_scale)
                0xc5, 0x78, 0x28, 0xc3, // vmovaps xmm8,  xmm3 (max(x, y))
                0xc5, 0xf8, 0x28, 0xeb, // vmovaps xmm5,  xmm3 (max(x, y))
                0xc5, 0xf8, 0x28, 0xfa, // vmovaps xmm7,  xmm2 (min(x, y))
                0xc5, 0xf8, 0x28, 0xe2, // vmovaps xmm4,  xmm2 (min(x, y))
            }});
        }
        for (size_t off : find_pattern(img, "c5 c2 5d ed c5 ca 5d e4 c5 fa 10 3d ?? ?? ?? ?? c5 da 59 d2 c5 d2 59 c9")) {
            writes.push_back({off, {0xc5, 0xf8, 0x28, 0xef}});
            writes.push_back({off + 4, {0xc5, 0xf8, 0x28, 0xe6}});
        }
        if (w < 960 || h < 540) {
            std::string mip_pat = "eb 47 66 2e 0f 1f 84 00 00 00 00 00 4c 89 c3 4c 89 d0 ";
            for (int i = 0; i < 55; ++i) mip_pat += "?? ";
            mip_pat += "4c 89 c3 48 c1 eb 26 81 e3 ff 1f 00 00 39 cb 77 b2 "
                       "4c 89 c3 48 c1 eb 33 39 d3 77 a7";
            for (size_t off : find_pattern(img, mip_pat.c_str())) {
                writes.push_back({off + 2, {0xf6,0x45,0xd8,0x3e,0x74,0x5d,0x90,0x90,0x90,0x90}});
                writes.push_back({off + 0x58, {0x77, 0xa8}});
                writes.push_back({off + 0x63, {0x77, 0x9d}});
            }
        }
        if (w > 1920 || h > 1080) {
            // Bypass all 4 redundant >1080p integer scaling multipliers in uGuiMap
            // (both map root position and world-to-map character icon projection).
            // Clang schedules vmulss / vmovss between cmp and jl at two of the four sites.
            for (size_t off : find_pattern(img, "81 f9 81 07 00 00 7c 22 48 63 d1")) {
                writes.push_back({off + 6, {0xeb}});
            }
            for (size_t off : find_pattern(img, "81 f9 81 07 00 00 c5 f2 59 c0 7c 22 48 63 d1")) {
                writes.push_back({off + 10, {0xeb}});
            }
            for (size_t off : find_pattern(img, "3d 39 04 00 00 7c 22 48 63 c8")) {
                writes.push_back({off + 5, {0xeb}});
            }
            for (size_t off : find_pattern(img, "3d 39 04 00 00 c5 fa 10 83 b4 06 00 00 7c 22 48 63 c8")) {
                writes.push_back({off + 13, {0xeb}});
            }
            for (size_t off : find_pattern(img, "ba 09 00 00 00 b9 00 00 00 80 45 31 c0 41 b9 06 02 00 00")) {
                add_u32(off + 6, 0xE0000000u);
            }
        }
    }

    // Built-in verified cheats (unique patterns in BOTH CUSA04918 and CUSA04243)
    if (builtin_cheat_flags & 1u) {
        // Bit 0: Bushin Gauge Won't Decrease (skip mBushinSub drain + negative level drop)
        auto s1 = find_pattern(img, "8b 93 80 3d 00 00 85 d2 0f 89 ab 02 00 00");
        if (s1.size() == 1) {
            writes.push_back({s1[0] + 8, {0xe9, 0xac, 0x02, 0x00, 0x00, 0x90}});
        }
        auto s2 = find_pattern(img, "85 c9 0f 89 3e 02 00 00 42 8b 84 2b 78 3d 00 00");
        if (s2.size() == 1) {
            writes.push_back({s2[0] + 2, {0xe9, 0x3f, 0x02, 0x00, 0x00, 0x90}});
        }
    }
    if (builtin_cheat_flags & 2u) {
        // Bit 1: Bushin Gauge x10 Gain (inline 16-byte replacement of AddBushin + trailing 8-byte NOP)
        auto s = find_pattern(img, "f0 01 b7 70 3d 00 00 c3 0f 1f 84 00 00 00 00 00");
        if (s.size() == 1) {
            // test esi, esi; jle +3; imul esi, esi, 10; lock add [rdi+0x3d70], esi; ret; nop
            writes.push_back({s[0], {
                0x85, 0xf6, 0x7e, 0x03, 0x6b, 0xf6, 0x0a,
                0xf0, 0x01, 0xb7, 0x70, 0x3d, 0x00, 0x00, 0xc3, 0x90
            }});
        }
    }
    if (builtin_cheat_flags & 4u) {
        // Bit 2: Sengoku Drive Stock Won't Decrease (NOP decl [r15+0x3d60])
        auto s = find_pattern(img, "41 ff 8f 60 3d 00 00");
        if (s.size() == 1) {
            writes.push_back({s[0], {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90}});
        }
    }

    // Optional user-imported GoldHEN JSON mods (with original-byte verification and cave relocation)
    if (!enabled_goldhen_mods.empty()) {
        // Locate an unused executable cave page between PT_LOAD segments (matching probe.c 512-page window)
        uint64_t cave_page = 0;
        constexpr uint64_t kPg = 0x1000;
        for (uint64_t pg = 0; pg + kPg <= max_end; pg += kPg) {
            bool overlap = false, exec_before = false, seg_after = false;
            for (auto [va, off, fsz, fl] : loads) {
                uint64_t s = va & ~(kPg - 1);
                uint64_t e = (va + fsz + kPg - 1) & ~(kPg - 1);
                if (pg < e && s < pg + kPg) { overlap = true; break; }
                if ((fl & 1) && e <= pg && pg - e <= 512 * kPg) exec_before = true;
                if (s >= pg + kPg && s - (pg + kPg) <= 512 * kPg) seg_after = true;
            }
            if (!overlap && exec_before && seg_after) { cave_page = pg; break; }
        }
        uint64_t cave_cursor = cave_page;
        for (const auto& mod : enabled_goldhen_mods) {
            struct Resolved { uint64_t off; Bytes on; bool is_cave; };
            std::vector<Resolved> caves, hooks;
            bool ok = true;
            for (const auto& w : mod.writes) {
                std::vector<uint64_t> cands = {w.offset};
                if (w.offset >= 0x400000ULL) cands.push_back(w.offset - 0x400000ULL);
                uint64_t matched = UINT64_MAX;
                for (uint64_t c : cands) {
                    if (c + w.off_bytes.size() <= img.size() &&
                        std::memcmp(img.data() + c, w.off_bytes.data(), w.off_bytes.size()) == 0) {
                        matched = c; break;
                    }
                }
                if (matched == UINT64_MAX) { ok = false; break; }
                bool all_zero = std::all_of(w.off_bytes.begin(), w.off_bytes.end(), [](uint8_t b){ return b == 0; });
                if (all_zero) caves.push_back({matched, w.on_bytes, true});
                else hooks.push_back({matched, w.on_bytes, false});
            }
            if (!ok) continue;
            if (caves.empty()) {
                for (const auto& h : hooks) writes.push_back({h.off, h.on});
            } else if (caves.size() == 1 && hooks.size() == 1 && cave_page != 0 &&
                       caves[0].on.size() >= 5 && caves[0].on[caves[0].on.size() - 5] == 0xE9 &&
                       hooks[0].on.size() >= 5 && hooks[0].on[0] == 0xE9) {
                cave_cursor = (cave_cursor + 15) & ~15ULL;
                if (cave_cursor + caves[0].on.size() <= cave_page + kPg) {
                    int32_t old_disp = 0;
                    std::memcpy(&old_disp, caves[0].on.data() + caves[0].on.size() - 4, 4);
                    int64_t ret_addr = int64_t(caves[0].off + caves[0].on.size()) + old_disp;
                    int64_t new_disp = ret_addr - int64_t(cave_cursor + caves[0].on.size());
                    Bytes reloc_cave = caves[0].on;
                    int32_t nd32 = int32_t(new_disp);
                    std::memcpy(reloc_cave.data() + reloc_cave.size() - 4, &nd32, 4);
                    Bytes reloc_hook(hooks[0].on.size(), 0x90);
                    reloc_hook[0] = 0xE9;
                    int32_t hdisp = int32_t(int64_t(cave_cursor) - int64_t(hooks[0].off + 5));
                    std::memcpy(reloc_hook.data() + 1, &hdisp, 4);
                    writes.push_back({cave_cursor, std::move(reloc_cave)});
                    writes.push_back({hooks[0].off, std::move(reloc_hook)});
                    cave_cursor += caves[0].on.size();
                }
            }
        }
    }

    Bytes blob;
    const char magic[8] = {'G','3','P','A','T','C','H','2'};
    blob.insert(blob.end(), magic, magic + 8);
    append_le<uint64_t>(blob, 0x400000ULL);
    append_le<uint64_t>(blob, writes.size());
    for (const auto& w : writes) {
        append_le<uint64_t>(blob, w.offset);
        append_le<uint64_t>(blob, w.data.size());
        blob.insert(blob.end(), w.data.begin(), w.data.end());
    }
    if (!write_file_bytes(out_path, blob.data(), blob.size(), err)) return false;
    out_write_count = int(writes.size());
    return true;
}

} // namespace yukimura
