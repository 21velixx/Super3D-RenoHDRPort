// NVN shader stages -> offline-translated SPIR-V (nvn_shaders.h, docs/nvn/TRANSLATOR.md "Runtime side").
//
// The meaning of each binding comes from the translator's own naming and numbering (Ryujinx.Graphics.Shader,
// Translation/ResourceManager.cs): uniform buffers are "<stage>_c<k>" at binding stageSlot * 18 + 1 + k, storage
// buffers "<stage>_s<slot>", textures "<stage>_t_tcb_<word hex>" (handle in the texture bank c[2]) or
// "<stage>_t_cb<k>_<word hex>" (handle in c[k]), images "<stage>_i_..." likewise with a format suffix. The one thing
// neither the names nor the numbers carry is the c[0] offset a storage buffer's address was loaded from; that comes
// from the harness's results.tsv (apply_harness).
#include "nvn_shaders.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#ifndef NX_SHADERS_STANDALONE
#include <memory>
#include <mutex>

#include <nx/runtime.h>

#include "nvn_vk.h"  // hdr_spirv_override
#include "platform.h"
#include "vk_bridge.h"
#endif

namespace nx::nvn {

// ---- SHA-1 --------------------------------------------------------------------------------------------------------

namespace {

inline uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

inline uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);  // little-endian host (arm64, x86-64), like the Switch
    return v;
}

}  // namespace

Sha1::Sha1() : h_{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0} {}

void Sha1::block(const uint8_t* p) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) f = (b & c) | (~b & d), k = 0x5a827999;
        else if (i < 40) f = b ^ c ^ d, k = 0x6ed9eba1;
        else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8f1bbcdc;
        else f = b ^ c ^ d, k = 0xca62c1d6;
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d, d = c, c = rol(b, 30), b = a, a = t;
    }
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e;
}

void Sha1::update(const void* data, size_t size) {
    auto* p = static_cast<const uint8_t*>(data);
    bytes_ += size;
    if (used_) {
        size_t n = std::min(size, 64 - used_);
        std::memcpy(buf_ + used_, p, n);
        used_ += n, p += n, size -= n;
        if (used_ < 64) return;
        block(buf_);
        used_ = 0;
    }
    for (; size >= 64; p += 64, size -= 64) block(p);
    std::memcpy(buf_, p, size);
    used_ = size;
}

void Sha1::finish(uint8_t digest[20]) {
    uint64_t bits = bytes_ * 8;
    uint8_t pad = 0x80;
    update(&pad, 1);
    pad = 0;
    while (used_ != 56) update(&pad, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; i++) len[i] = uint8_t(bits >> (56 - 8 * i));
    update(len, 8);
    for (int i = 0; i < 20; i++) digest[i] = uint8_t(h_[i / 4] >> (24 - 8 * (i % 4)));
}

std::string sha1_hex(const void* data, size_t size) {
    Sha1 s;
    s.update(data, size);
    uint8_t d[20];
    s.finish(d);
    static const char* kHex = "0123456789abcdef";
    std::string out(40, '0');
    for (int i = 0; i < 20; i++) out[2 * i] = kHex[d[i] >> 4], out[2 * i + 1] = kHex[d[i] & 15];
    return out;
}

std::string shader_hash(const uint8_t* code, uint32_t size) { return sha1_hex(code, size).substr(0, 16); }

// ---- control section ------------------------------------------------------------------------------------------------

ShaderControl read_control(const uint8_t* control) {
    ShaderControl c;
    c.valid = rd32(control) == kShaderControlMagic;
    c.program_size = rd32(control + 0x6f8);
    c.const_size = rd32(control + 0x6fc);
    c.const_offset = rd32(control + 0x700);
    c.code_size = rd32(control + 0x704);
    c.program_start = rd32(control + 0x708);
    for (int i = 0; i < 3; i++) c.local_size[i] = rd32(control + 0x748 + 4 * i);
    c.shared_size = rd32(control + 0x754);
    return c;
}

// ---- support buffer -------------------------------------------------------------------------------------------------

SupportBuffer support_buffer_defaults() {
    SupportBuffer sb;
    std::memset(&sb, 0, sizeof sb);
    for (auto& s : sb.render_scale) s[0] = 1.0f;  // Ryujinx's SupportBufferUpdater: (1, 0, 0, 0) for all 73
    sb.viewport_size[2] = 1.0f;  // horizontal render scale default (read by ultrawide gl_FragCoord.x patch)
    return sb;
}

void support_buffer_set_viewport(SupportBuffer& sb, float width, float height, bool transform_disabled,
                                 float render_scale) {
    const float scale = render_scale;
    sb.viewport_inverse[0] = width != 0 ? scale * 2.0f / width : 0.0f;
    sb.viewport_inverse[1] = height != 0 ? scale * 2.0f / height : 0.0f;
    sb.viewport_inverse[2] = 1.0f;
    sb.viewport_inverse[3] = transform_disabled ? 1.0f : 0.0f;
    sb.viewport_size[0] = width;
    sb.viewport_size[1] = height < 0 ? -height : height;
    sb.viewport_size[2] = 1.0f;
    sb.viewport_size[3] = 0.0f;
}

// ---- one stage ------------------------------------------------------------------------------------------------------

bool make_shader_info(const uint8_t* code, const uint8_t* control, std::vector<uint32_t> spirv,
                      const std::string* resources, ShaderInfo& out, std::string* error) {
    auto fail = [&](std::string why) {
        if (error) *error = std::move(why);
        return false;
    };
    out = ShaderInfo{};
    out.control = read_control(control);
    const ShaderControl& c = out.control;
    if (!c.valid) return fail("control section without magic 0x98761234");
    if (c.code_size == 0 || c.code_size > 16u << 20) return fail("implausible code block size");
    out.hash = shader_hash(code, c.code_size);
    if (!reflect_spirv(spirv.data(), spirv.size(), out.refl, error)) return false;
    out.stage = out.refl.stage;
    out.spirv = std::move(spirv);
    if (c.const_size) {
        if (uint64_t(c.const_offset) + c.const_size > c.code_size) return fail("constant data outside the code block");
        out.constants.assign(code + c.const_offset, code + c.const_offset + c.const_size);
    }
    if (out.stage == ShaderStage::Compute)
        for (int i = 0; i < 3; i++) out.local_size[i] = std::max<uint32_t>(1, c.local_size[i]);
    if (resources) {
        std::vector<HarnessResource> list;
        if (!parse_harness_resources(*resources, list)) return fail("unreadable resources record");
        if (!apply_harness(out.refl, list)) return fail("resources record does not match the SPIR-V");
    }
    return true;
}

const char* stage_name(ShaderStage s) {
    switch (s) {
    case ShaderStage::Vertex: return "vertex";
    case ShaderStage::Fragment: return "fragment";
    case ShaderStage::Compute: return "compute";
    default: return "unknown";
    }
}

const char* source_name(NvnSource s) {
    switch (s) {
    case NvnSource::SupportBuffer: return "support buffer";
    case NvnSource::DriverConstants: return "c[0] driver constants";
    case NvnSource::ConstantData: return "c[1] constant data";
    case NvnSource::UniformBlock: return "uniform block";
    case NvnSource::StorageBuffer: return "storage buffer";
    case NvnSource::UniformAsStorage: return "uniform block (as storage)";
    case NvnSource::SamplerBinding: return "sampler binding";
    case NvnSource::ImageBinding: return "image binding";
    case NvnSource::HandleInUniform: return "handle in uniform block";
    default: return "unknown";
    }
}

// ---- the runtime cache ----------------------------------------------------------------------------------------------
#ifndef NX_SHADERS_STANDALONE

static_assert(uint32_t(DescriptorType::Sampler) == VK_DESCRIPTOR_TYPE_SAMPLER &&
                  uint32_t(DescriptorType::CombinedImageSampler) == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER &&
                  uint32_t(DescriptorType::SampledImage) == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE &&
                  uint32_t(DescriptorType::StorageImage) == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE &&
                  uint32_t(DescriptorType::UniformTexelBuffer) == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER &&
                  uint32_t(DescriptorType::StorageTexelBuffer) == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER &&
                  uint32_t(DescriptorType::UniformBuffer) == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&
                  uint32_t(DescriptorType::StorageBuffer) == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
              "DescriptorType mirrors VkDescriptorType");

uint64_t dynamic_uniform_bindings(const ShaderInfo* s);  // nvn_spirv_patch.cpp
uint64_t written_storage_bindings(const ShaderInfo* s);

namespace {

bool read_whole(const std::string& path, std::string& out) {
    FILE* f = plat::fopen_utf8(path, "rb");
    if (!f) return false;
    plat::fseek64(f, 0, SEEK_END);
    int64_t size = plat::ftell64(f);
    out.resize(size > 0 ? size_t(size) : 0);
    bool ok = size >= 0 && plat::read_at(f, 0, out.data(), out.size()) == out.size();
    std::fclose(f);
    return ok;
}

struct Cache {
    std::mutex lock;
    std::unordered_map<std::string, std::unique_ptr<ShaderInfo>> by_hash;  // null: no usable .spv (logged once)
    std::unordered_map<std::string, std::string> resources;                // results.tsv, hash -> resources
    bool resources_loaded = false;
};

Cache& cache() {
    static Cache c;
    return c;
}

}  // namespace

const ShaderInfo* shader_by_hash(const std::string& hash) {
    Cache& k = cache();
    std::lock_guard lk(k.lock);
    auto it = k.by_hash.find(hash);
    return it == k.by_hash.end() ? nullptr : it->second.get();
}

const ShaderInfo* shader_for(uint64_t code_host, uint64_t control) {
    if (!code_host || !control) return nullptr;
    auto* ctrl = reinterpret_cast<const uint8_t*>(control);
    ShaderControl c = read_control(ctrl);
    if (!c.valid || c.code_size == 0 || c.code_size > 16u << 20) {
        log("nvn: shader control %llx: bad section (magic %08x, code size %#x)", (unsigned long long)control,
            rd32(ctrl), c.code_size);
        return nullptr;
    }
    auto* code = reinterpret_cast<const uint8_t*>(code_host);
    std::string hash = shader_hash(code, c.code_size);

    Cache& k = cache();
    std::lock_guard lk(k.lock);
    if (auto it = k.by_hash.find(hash); it != k.by_hash.end()) return it->second.get();
    std::string dir = plat::data_root() + "/spirv/";
    if (!k.resources_loaded) {
        k.resources_loaded = true;
        std::string text;
        if (read_whole(dir + "results.tsv", text))
            log("nvn: %zu shader records from %sresults.tsv", parse_results_tsv(text, k.resources), dir.c_str());
        else
            log("nvn: no %sresults.tsv: storage buffers of translated shaders cannot be bound", dir.c_str());
    }
    std::unique_ptr<ShaderInfo>& slot = k.by_hash[hash];
    std::string bytes;
    const std::string hdr_path = hdr_spirv_override(hash);  // nvn_hdr.cpp
    if (!read_whole(hdr_path.empty() ? dir + hash + ".spv" : hdr_path, bytes) || bytes.size() % 4 || bytes.empty()) {
        log("nvn: shader %s (code %#x bytes, control %llx): no %s%s.spv", hash.c_str(), c.code_size,
            (unsigned long long)control, dir.c_str(), hash.c_str());
        if (std::getenv("NX_DUMP_SHADER_MISSES")) {  // for translating shaders the offline inventory missed
            std::string out = plat::data_root() + "/shader_misses/";
            plat::make_dirs(out);
            if (FILE* f = plat::fopen_utf8(out + "code_" + hash + ".bin", "wb")) {
                std::fwrite(code, 1, c.code_size, f);
                std::fclose(f);
            }
            if (FILE* f = plat::fopen_utf8(out + "ctrl_" + hash + ".bin", "wb")) {
                std::fwrite(ctrl, 1, 0x880, f);
                std::fclose(f);
            }
        }
        return nullptr;
    }
    std::vector<uint32_t> words(bytes.size() / 4);
    std::memcpy(words.data(), bytes.data(), bytes.size());
    auto res = k.resources.find(hash);
    auto info = std::make_unique<ShaderInfo>();
    std::string error;
    const std::string* record = res == k.resources.end() ? nullptr : &res->second;
    if (!make_shader_info(code, ctrl, std::move(words), record, *info, &error)) {
        log("nvn: shader %s: %s", hash.c_str(), error.c_str());
        return nullptr;
    }
    if (g_trace)
        log("nvn: shader %s %s: %zu bindings, %zu inputs, %zu outputs, c[1] %u bytes", hash.c_str(),
            stage_name(info->stage), info->refl.bindings.size(), info->refl.inputs.size(), info->refl.outputs.size(),
            uint32_t(info->constants.size()));
    // AglResource / agl_technique_pfx.sharcb / bloom_mask, pixel variants shared by
    // 1.0.0 and 1.2.2. Gaussian and compose variants also occur in unrelated effects.
    if (info->stage == ShaderStage::Fragment) {
        static constexpr const char* masks[] = {
            "035b192cee04b424", "03b8d209f381311f", "0453e09f4791962c", "075388da482aa56c",
            "08b98d0befe663b5", "0aee96b00f559c5e", "0b6494317d5e4689", "0cd0d8064b0b3ef3",
            "0fba0874ca62bcbd", "14b85c729b447287", "15725f792edec09f", "161a42254c4b9da5",
            "169fa3df45370a7f", "16ce9db33f1f59f3", "1b2b885ea1677d2c", "1b3f3a09e65da561",
            "1bb899f81d04b6fd", "1c50426085505cbc", "1d55e6d017037dbb", "201791bc2f5b3b37",
            "207fb7d49a0694ab", "218bafd1b77cf9f8", "2382a9273dfc2678", "23f4e6dd2cc55221",
            "2543b383de392c5c", "26a85f04a0194dc9", "27d182cb48c40b6c", "28c7c8cb6e2f80de",
            "2ac0eac3c2bc776f", "2acfd1150dc51150", "2aeb6f189dcc74ee", "2bd7fd36fb5389ed",
            "2bf2745643cbd9df", "2da55dd82860fdcd", "2dbd0e5f02675237", "2eb22c660638bb1a",
            "2ec826d6ac5ca7c5", "3087bc7d0105e397", "310905af33f0dab5", "31c6b513f04a9e78",
            "326770e40374290d", "335d4d5dce9ff4e1", "3648fcec95a7ce5c", "3873e10937ad68f3",
            "3a366fc9a639dd8a", "3b56ff1ab9f2621c", "3c0b9ee76c7f06ff", "3d0abaf2babce357",
            "3d7488eff229b23c", "3d7f0392fad54d62", "3fbb696bd05e59bf", "41064334fdb4ce9c",
            "43880efd085f9eb3", "43dd2b1a6ef6c9b6", "44105813ee17d7a1", "44b00b622fc3461b",
            "471e801afe37ad05", "476edd874042c3e7", "480068e983541e47", "4b7a05b72a3361ed",
            "4d26883c7ed6cfc3", "54c1aad4692a8c29", "5b34c93607fb4456", "5b684d8a9b7fdcde",
            "612d05c10907bcdc", "621a4ed72cafffbc", "6306dcc0dd2471ca", "65e58a4d1cebdb8c",
            "6821bd26c161634e", "68c980c8a9939596", "6a7c1e96be892ec7", "6c9b1843d657716a",
            "6eee9b1f82a87c8c", "6f3d178defc993cc", "70ce70ec7d05820e", "713ad99255e562d8",
            "73ad5f41626a12dd", "73bc72c1913a39dc", "7418d27a26598c8a", "741c6000e18269f0",
            "759e51bb206ec541", "7972f57865e739f8", "80772a25cb3e533e", "8135f4cd40ad6e15",
            "813d4c9c65d44949", "8395c77b6042829e", "842b17922ad9b1e8", "86f1a3af4b775730",
            "874c2cc5e3170326", "8b8aa075c6766977", "8c382f7c367b9a21", "8e4d4c6f1d89195d",
            "9104bf56090f1c78", "91f5294d8e6d4a7c", "920b0223ab1d92f6", "93830663fb5dcc07",
            "942444b8384ee72c", "95c36c34137f41b2", "95d8a7ab9283e97b", "98ff913556219ac1",
            "999b970665d1b779", "99c9c10814f6cc78", "9b0ebbe9eb28e1d9", "9c57c34a9d02f359",
            "9d58f91b241854c8", "a0144043496c68e0", "a05ded8d440d24f3", "a1405bd4f0977b22",
            "a339c71b40edfa03", "a576a7f1e75c45e1", "a5a8cd118fce314d", "a866eacf0f9f95bd",
            "a96ca313c0e7f842", "ae0d35a895d82a75", "af02ea99359ef663", "afa318882b12efef",
            "b0774cc5c2775819", "b0d3154fa52cf2b9", "b13ee89bcb33eaf5", "b1c12f4936144aff",
            "b5d7986358361370", "b9f8be00bfe265a2", "ba6b6932ff4cc7b8", "bd75154eca0bdae0",
            "bf9a26f42eeb2002", "c1d06d46c04b2527", "c2b719f0b09e6aa6", "c3a8673fa2b5df56",
            "c3b8856608b6cb16", "c55cb2ba1caaacd4", "c97c6406b49cad5a", "cb6902a279bd912b",
            "ce29cb7c2be48ac4", "d01db7d64c8ceb38", "d182434f7256f80c", "d2276793f33f3438",
            "d422c28eb96dc12d", "d90e00023094406a", "dc861bceb9b6f927", "dc9d4983562641db",
            "dd779f15662a5d25", "deeec2fa2ebab1a9", "e01d5924bbc2fdbd", "e2291195f20165ee",
            "e271a54f8b28c031", "e28e352698af8f89", "e33dc4fd3f4c4fed", "e3985e1bd5ed064f",
            "e60caf0566adf3a7", "e652529da6e6e553", "e6b0f6105a125b1a", "e79bf4d743ca209b",
            "e7c4f4e41132570b", "e99c6279afb65477", "ea0e9f01d1af9a0a", "eb64f3a39bcac021",
            "efae8f2c7b73fc2a", "f002b4648de1291e", "f00635dbc7f6f633", "f592c84cdb496daf",
            "f6dd1a91c97e1b64", "f74169b53b1dbc81", "f8ee07f4545646a1", "fa416d31fa34dcef",
            "fa7a8158cbb0650a", "fcc633f7afd6af6d", "fd5ca5475566469f", "fe5da9e0b0250fbf",
        };
        info->bloom_mask = std::binary_search(std::begin(masks), std::end(masks), hash);
    }
    info->dynamic_uniforms = dynamic_uniform_bindings(info.get());
    info->written_storage = written_storage_bindings(info.get());
    info->masks_known = true;
    slot = std::move(info);
    return slot.get();
}

#endif  // NX_SHADERS_STANDALONE

}  // namespace nx::nvn
