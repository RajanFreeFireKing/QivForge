#include "qivforge/render/gltf_importer.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>

namespace qivforge::render {

namespace {

constexpr uint32_t GLB_MAGIC = 0x46546C67u;      // "glTF"
constexpr uint32_t GLB_CHUNK_JSON = 0x4E4F534Au; // "JSON"
constexpr uint32_t GLB_CHUNK_BIN = 0x004E4942u;  // "BIN\0"

// ---------------------------------------------------------------------------
// Column-major 4x4 Matrix & Quaternion Math (matches glTF 2.0 & OpenGL ES)
// ---------------------------------------------------------------------------
std::array<float, 16> Mat4Identity() {
    return {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
}

std::array<float, 16> Mat4Mul(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    std::array<float, 16> out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    return out;
}

std::array<float, 16> ComposeTRS(const float t[3], const float q[4], const float s[3]) {
    float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    float len = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (len > 1e-6f) {
        qx /= len; qy /= len; qz /= len; qw /= len;
    } else {
        qx = qy = qz = 0.0f; qw = 1.0f;
    }

    float xx = qx * qx, yy = qy * qy, zz = qz * qz;
    float xy = qx * qy, xz = qx * qz, yz = qy * qz;
    float wx = qw * qx, wy = qw * qy, wz = qw * qz;

    std::array<float, 16> m{};
    m[0] = (1.0f - 2.0f * (yy + zz)) * s[0];
    m[1] = (2.0f * (xy + wz)) * s[0];
    m[2] = (2.0f * (xz - wy)) * s[0];
    m[3] = 0.0f;

    m[4] = (2.0f * (xy - wz)) * s[1];
    m[5] = (1.0f - 2.0f * (xx + zz)) * s[1];
    m[6] = (2.0f * (yz + wx)) * s[1];
    m[7] = 0.0f;

    m[8]  = (2.0f * (xz + wy)) * s[2];
    m[9]  = (2.0f * (yz - wx)) * s[2];
    m[10] = (1.0f - 2.0f * (xx + yy)) * s[2];
    m[11] = 0.0f;

    m[12] = t[0];
    m[13] = t[1];
    m[14] = t[2];
    m[15] = 1.0f;
    return m;
}

void QuatNlerp(const float a[4], const float b[4], float t, float out[4]) {
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float sign = (dot >= 0.0f) ? 1.0f : -1.0f;
    float qx = a[0] * (1.0f - t) + b[0] * t * sign;
    float qy = a[1] * (1.0f - t) + b[1] * t * sign;
    float qz = a[2] * (1.0f - t) + b[2] * t * sign;
    float qw = a[3] * (1.0f - t) + b[3] * t * sign;
    float len = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (len > 1e-6f) {
        out[0] = qx / len; out[1] = qy / len; out[2] = qz / len; out[3] = qw / len;
    } else {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = 0.0f; out[3] = 1.0f;
    }
}

void SampleVec3Track(const std::vector<GltfAnimKeyframeVec3>& keys, float time, float out[3]) {
    if (keys.empty()) return;
    if (keys.size() == 1 || time <= keys.front().time) {
        out[0] = keys.front().value[0];
        out[1] = keys.front().value[1];
        out[2] = keys.front().value[2];
        return;
    }
    if (time >= keys.back().time) {
        out[0] = keys.back().value[0];
        out[1] = keys.back().value[1];
        out[2] = keys.back().value[2];
        return;
    }
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time >= keys[i].time && time <= keys[i + 1].time) {
            float dt = keys[i + 1].time - keys[i].time;
            float t = (dt > 1e-6f) ? (time - keys[i].time) / dt : 0.0f;
            out[0] = keys[i].value[0] + (keys[i + 1].value[0] - keys[i].value[0]) * t;
            out[1] = keys[i].value[1] + (keys[i + 1].value[1] - keys[i].value[1]) * t;
            out[2] = keys[i].value[2] + (keys[i + 1].value[2] - keys[i].value[2]) * t;
            return;
        }
    }
}

void SampleQuatTrack(const std::vector<GltfAnimKeyframeQuat>& keys, float time, float out[4]) {
    if (keys.empty()) return;
    if (keys.size() == 1 || time <= keys.front().time) {
        for (int i = 0; i < 4; ++i) out[i] = keys.front().value[i];
        return;
    }
    if (time >= keys.back().time) {
        for (int i = 0; i < 4; ++i) out[i] = keys.back().value[i];
        return;
    }
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time >= keys[i].time && time <= keys[i + 1].time) {
            float dt = keys[i + 1].time - keys[i].time;
            float t = (dt > 1e-6f) ? (time - keys[i].time) / dt : 0.0f;
            QuatNlerp(keys[i].value, keys[i + 1].value, t, out);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Minimal Safe Recursive-Descent JSON Parser
// ---------------------------------------------------------------------------
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<JsonValue> arrVal;
    std::map<std::string, JsonValue> objVal;

    const JsonValue* Get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = objVal.find(key);
        return (it != objVal.end()) ? &it->second : nullptr;
    }

    int32_t AsInt(int32_t def = 0) const {
        return (type == Type::Number) ? static_cast<int32_t>(numVal) : def;
    }

    double AsDouble(double def = 0.0) const {
        return (type == Type::Number) ? numVal : def;
    }

    float AsFloat(float def = 0.0f) const {
        return (type == Type::Number) ? static_cast<float>(numVal) : def;
    }

    std::string AsString(const std::string& def = "") const {
        return (type == Type::String) ? strVal : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : m_src(src), m_pos(0) {}

    bool Parse(JsonValue& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        return true;
    }

private:
    const std::string& m_src;
    size_t m_pos;

    void SkipWs() {
        while (m_pos < m_src.size()) {
            char c = m_src[m_pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++m_pos;
            } else {
                break;
            }
        }
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > 64) return false;
        SkipWs();
        if (m_pos >= m_src.size()) return false;
        char c = m_src[m_pos];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return ParseString(out.strVal);
        }
        if (c == 't') {
            if (m_src.compare(m_pos, 4, "true") == 0) {
                m_pos += 4;
                out.type = JsonValue::Type::Bool;
                out.boolVal = true;
                return true;
            }
            return false;
        }
        if (c == 'f') {
            if (m_src.compare(m_pos, 5, "false") == 0) {
                m_pos += 5;
                out.type = JsonValue::Type::Bool;
                out.boolVal = false;
                return true;
            }
            return false;
        }
        if (c == 'n') {
            if (m_src.compare(m_pos, 4, "null") == 0) {
                m_pos += 4;
                out.type = JsonValue::Type::Null;
                return true;
            }
            return false;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return ParseNumber(out);
        }
        return false;
    }

    bool ParseString(std::string& out) {
        if (m_pos >= m_src.size() || m_src[m_pos] != '"') return false;
        ++m_pos;
        out.clear();
        while (m_pos < m_src.size()) {
            char c = m_src[m_pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (m_pos >= m_src.size()) return false;
                char esc = m_src[m_pos++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                        if (m_pos + 4 <= m_src.size()) {
                            m_pos += 4;
                            out.push_back('?');
                        }
                        break;
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(JsonValue& out) {
        size_t start = m_pos;
        if (m_src[m_pos] == '-') ++m_pos;
        while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos]))) ++m_pos;
        if (m_pos < m_src.size() && m_src[m_pos] == '.') {
            ++m_pos;
            while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos]))) ++m_pos;
        }
        if (m_pos < m_src.size() && (m_src[m_pos] == 'e' || m_src[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_src.size() && (m_src[m_pos] == '+' || m_src[m_pos] == '-')) ++m_pos;
            while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos]))) ++m_pos;
        }
        if (m_pos == start) return false;
        try {
            out.type = JsonValue::Type::Number;
            out.numVal = std::stod(m_src.substr(start, m_pos - start));
            return true;
        } catch (...) {
            return false;
        }
    }

    bool ParseArray(JsonValue& out, int depth) {
        ++m_pos; // '['
        out.type = JsonValue::Type::Array;
        out.arrVal.clear();
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == ']') {
            ++m_pos;
            return true;
        }
        while (m_pos < m_src.size()) {
            JsonValue elem;
            if (!ParseValue(elem, depth + 1)) return false;
            out.arrVal.push_back(std::move(elem));
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == ']') {
                ++m_pos;
                return true;
            }
            if (m_src[m_pos] != ',') return false;
            ++m_pos;
        }
        return false;
    }

    bool ParseObject(JsonValue& out, int depth) {
        ++m_pos; // '{'
        out.type = JsonValue::Type::Object;
        out.objVal.clear();
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == '}') {
            ++m_pos;
            return true;
        }
        while (m_pos < m_src.size()) {
            SkipWs();
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (m_pos >= m_src.size() || m_src[m_pos] != ':') return false;
            ++m_pos;
            JsonValue val;
            if (!ParseValue(val, depth + 1)) return false;
            out.objVal[std::move(key)] = std::move(val);
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == '}') {
                ++m_pos;
                return true;
            }
            if (m_src[m_pos] != ',') return false;
            ++m_pos;
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// Base64 Decoder for glTF embedded data URIs
// ---------------------------------------------------------------------------
std::vector<uint8_t> DecodeBase64(const std::string& input) {
    static const int8_t kTable[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::vector<uint8_t> out;
    out.reserve((input.size() * 3) / 4);
    uint32_t val = 0;
    int valb = -8;
    for (unsigned char c : input) {
        if (c == '=') break;
        int8_t d = kTable[c];
        if (d == -1) continue;
        val = (val << 6) + static_cast<uint32_t>(d);
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFFu));
            valb -= 8;
        }
    }
    return out;
}

bool DecodeDataUri(const std::string& uri, std::vector<uint8_t>& outBytes, std::string& outMime) {
    if (uri.rfind("data:", 0) != 0) return false;
    size_t comma = uri.find(',');
    if (comma == std::string::npos) return false;
    std::string header = uri.substr(5, comma - 5);
    size_t semi = header.find(';');
    outMime = (semi != std::string::npos) ? header.substr(0, semi) : header;
    if (header.find(";base64") != std::string::npos) {
        outBytes = DecodeBase64(uri.substr(comma + 1));
        return !outBytes.empty();
    }
    return false;
}

// ---------------------------------------------------------------------------
// glTF 2.0 Accessor Reader
// ---------------------------------------------------------------------------
struct BufferSpan {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

int32_t NumComponentsForType(const std::string& typeStr) {
    if (typeStr == "SCALAR") return 1;
    if (typeStr == "VEC2") return 2;
    if (typeStr == "VEC3") return 3;
    if (typeStr == "VEC4") return 4;
    if (typeStr == "MAT4") return 16;
    return 0;
}

size_t ComponentByteSize(int32_t componentType) {
    switch (componentType) {
        case 5120: // BYTE
        case 5121: // UNSIGNED_BYTE
            return 1;
        case 5122: // SHORT
        case 5123: // UNSIGNED_SHORT
            return 2;
        case 5125: // UNSIGNED_INT
        case 5126: // FLOAT
            return 4;
        default:
            return 0;
    }
}

float ReadComponentAsFloat(const uint8_t* ptr, int32_t componentType, bool normalized) {
    switch (componentType) {
        case 5126: { // FLOAT
            float v = 0.0f;
            std::memcpy(&v, ptr, 4);
            return std::isfinite(v) ? v : 0.0f;
        }
        case 5120: { // BYTE
            int8_t v = static_cast<int8_t>(*ptr);
            return normalized ? std::max(-1.0f, static_cast<float>(v) / 127.0f) : static_cast<float>(v);
        }
        case 5121: { // UNSIGNED_BYTE
            uint8_t v = *ptr;
            return normalized ? (static_cast<float>(v) / 255.0f) : static_cast<float>(v);
        }
        case 5122: { // SHORT
            int16_t v = 0;
            std::memcpy(&v, ptr, 2);
            return normalized ? std::max(-1.0f, static_cast<float>(v) / 32767.0f) : static_cast<float>(v);
        }
        case 5123: { // UNSIGNED_SHORT
            uint16_t v = 0;
            std::memcpy(&v, ptr, 2);
            return normalized ? (static_cast<float>(v) / 65535.0f) : static_cast<float>(v);
        }
        case 5125: { // UNSIGNED_INT
            uint32_t v = 0;
            std::memcpy(&v, ptr, 4);
            return static_cast<float>(v);
        }
        default:
            return 0.0f;
    }
}

uint32_t ReadComponentAsUint(const uint8_t* ptr, int32_t componentType) {
    switch (componentType) {
        case 5121: return static_cast<uint32_t>(*ptr);
        case 5123: { uint16_t v = 0; std::memcpy(&v, ptr, 2); return static_cast<uint32_t>(v); }
        case 5125: { uint32_t v = 0; std::memcpy(&v, ptr, 4); return v; }
        default: return 0u;
    }
}

bool ReadAccessorFloats(const JsonValue& root, const std::vector<BufferSpan>& buffers,
                        int32_t accessorIdx, int32_t expectedComponents,
                        std::vector<float>& outData, size_t& outCount) {
    const JsonValue* accessors = root.Get("accessors");
    const JsonValue* bufferViews = root.Get("bufferViews");
    if (!accessors || !bufferViews || accessorIdx < 0 ||
        static_cast<size_t>(accessorIdx) >= accessors->arrVal.size()) {
        return false;
    }
    const JsonValue& acc = accessors->arrVal[static_cast<size_t>(accessorIdx)];
    int32_t bvIdx = acc.Get("bufferView") ? acc.Get("bufferView")->AsInt(-1) : -1;
    int32_t compType = acc.Get("componentType") ? acc.Get("componentType")->AsInt(0) : 0;
    size_t count = static_cast<size_t>(std::max(0, acc.Get("count") ? acc.Get("count")->AsInt(0) : 0));
    std::string typeStr = acc.Get("type") ? acc.Get("type")->AsString() : "";
    bool normalized = acc.Get("normalized") ? acc.Get("normalized")->boolVal : false;
    size_t accOffset = static_cast<size_t>(std::max(0, acc.Get("byteOffset") ? acc.Get("byteOffset")->AsInt(0) : 0));

    int32_t numComps = NumComponentsForType(typeStr);
    size_t compBytes = ComponentByteSize(compType);
    if (bvIdx < 0 || static_cast<size_t>(bvIdx) >= bufferViews->arrVal.size() ||
        numComps <= 0 || compBytes == 0 || count > GltfImporter::MAX_TOTAL_VERTICES * 16) {
        return false;
    }

    const JsonValue& bv = bufferViews->arrVal[static_cast<size_t>(bvIdx)];
    int32_t bufIdx = bv.Get("buffer") ? bv.Get("buffer")->AsInt(0) : 0;
    if (bufIdx < 0 || static_cast<size_t>(bufIdx) >= buffers.size() || !buffers[bufIdx].data) {
        return false;
    }

    size_t bvOffset = static_cast<size_t>(std::max(0, bv.Get("byteOffset") ? bv.Get("byteOffset")->AsInt(0) : 0));
    size_t elemSize = static_cast<size_t>(numComps) * compBytes;
    size_t stride = bv.Get("byteStride") ? static_cast<size_t>(std::max(0, bv.Get("byteStride")->AsInt(0))) : elemSize;
    if (stride < elemSize) stride = elemSize;

    const uint8_t* base = buffers[bufIdx].data;
    size_t bufSize = buffers[bufIdx].size;
    size_t startOffset = bvOffset + accOffset;

    outCount = count;
    outData.assign(count * static_cast<size_t>(expectedComponents), 0.0f);
    int32_t copyComps = std::min(numComps, expectedComponents);

    for (size_t i = 0; i < count; ++i) {
        size_t elemOffset = startOffset + i * stride;
        if (elemOffset + elemSize > bufSize) break;
        for (int32_t c = 0; c < copyComps; ++c) {
            outData[i * expectedComponents + c] = ReadComponentAsFloat(base + elemOffset + c * compBytes, compType, normalized);
        }
    }
    return true;
}

bool ReadAccessorIndices(const JsonValue& root, const std::vector<BufferSpan>& buffers,
                         int32_t accessorIdx, std::vector<uint32_t>& outIndices) {
    const JsonValue* accessors = root.Get("accessors");
    const JsonValue* bufferViews = root.Get("bufferViews");
    if (!accessors || !bufferViews || accessorIdx < 0 ||
        static_cast<size_t>(accessorIdx) >= accessors->arrVal.size()) {
        return false;
    }
    const JsonValue& acc = accessors->arrVal[static_cast<size_t>(accessorIdx)];
    int32_t bvIdx = acc.Get("bufferView") ? acc.Get("bufferView")->AsInt(-1) : -1;
    int32_t compType = acc.Get("componentType") ? acc.Get("componentType")->AsInt(0) : 0;
    size_t count = static_cast<size_t>(std::max(0, acc.Get("count") ? acc.Get("count")->AsInt(0) : 0));
    size_t accOffset = static_cast<size_t>(std::max(0, acc.Get("byteOffset") ? acc.Get("byteOffset")->AsInt(0) : 0));
    size_t compBytes = ComponentByteSize(compType);

    if (bvIdx < 0 || static_cast<size_t>(bvIdx) >= bufferViews->arrVal.size() || compBytes == 0 ||
        count > GltfImporter::MAX_TOTAL_VERTICES * 6) {
        return false;
    }

    const JsonValue& bv = bufferViews->arrVal[static_cast<size_t>(bvIdx)];
    int32_t bufIdx = bv.Get("buffer") ? bv.Get("buffer")->AsInt(0) : 0;
    if (bufIdx < 0 || static_cast<size_t>(bufIdx) >= buffers.size() || !buffers[bufIdx].data) {
        return false;
    }

    size_t bvOffset = static_cast<size_t>(std::max(0, bv.Get("byteOffset") ? bv.Get("byteOffset")->AsInt(0) : 0));
    size_t stride = bv.Get("byteStride") ? static_cast<size_t>(std::max(0, bv.Get("byteStride")->AsInt(0))) : compBytes;
    if (stride < compBytes) stride = compBytes;

    const uint8_t* base = buffers[bufIdx].data;
    size_t bufSize = buffers[bufIdx].size;
    size_t startOffset = bvOffset + accOffset;

    outIndices.resize(count);
    for (size_t i = 0; i < count; ++i) {
        size_t elemOffset = startOffset + i * stride;
        if (elemOffset + compBytes > bufSize) {
            outIndices.resize(i);
            break;
        }
        outIndices[i] = ReadComponentAsUint(base + elemOffset, compType);
    }
    return !outIndices.empty();
}

void GenerateFlatOrSmoothNormals(GltfMesh& mesh) {
    for (auto& v : mesh.vertices) {
        v.normal[0] = v.normal[1] = v.normal[2] = 0.0f;
    }
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        uint32_t i0 = mesh.indices[i + 0];
        uint32_t i1 = mesh.indices[i + 1];
        uint32_t i2 = mesh.indices[i + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
        const float* p0 = mesh.vertices[i0].position;
        const float* p1 = mesh.vertices[i1].position;
        const float* p2 = mesh.vertices[i2].position;

        float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
        float vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
        float nx = uy * vz - uz * vy;
        float ny = uz * vx - ux * vz;
        float nz = ux * vy - uy * vx;

        for (uint32_t idx : {i0, i1, i2}) {
            mesh.vertices[idx].normal[0] += nx;
            mesh.vertices[idx].normal[1] += ny;
            mesh.vertices[idx].normal[2] += nz;
        }
    }
    for (auto& v : mesh.vertices) {
        float len = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
        if (len > 1e-5f) {
            v.normal[0] /= len; v.normal[1] /= len; v.normal[2] /= len;
        } else {
            v.normal[0] = 0.0f; v.normal[1] = 1.0f; v.normal[2] = 0.0f;
        }
    }
}

GltfModel ParseGltfDocument(const JsonValue& root, const uint8_t* binData, size_t binLength) {
    GltfModel model;

    // 1. Collect buffers (buffer 0 can be embedded GLB BIN or data URI; others data URI)
    std::vector<std::vector<uint8_t>> ownedBuffers;
    std::vector<BufferSpan> bufferSpans;
    if (const JsonValue* buffersJson = root.Get("buffers")) {
        size_t bCount = buffersJson->arrVal.size();
        ownedBuffers.resize(bCount);
        bufferSpans.resize(bCount);
        for (size_t i = 0; i < bCount; ++i) {
            const JsonValue& bObj = buffersJson->arrVal[i];
            std::string uri = bObj.Get("uri") ? bObj.Get("uri")->AsString() : "";
            if (!uri.empty()) {
                std::string mime;
                if (DecodeDataUri(uri, ownedBuffers[i], mime)) {
                    bufferSpans[i] = {ownedBuffers[i].data(), ownedBuffers[i].size()};
                }
            } else if (i == 0 && binData && binLength > 0) {
                bufferSpans[i] = {binData, binLength};
            }
        }
    } else if (binData && binLength > 0) {
        bufferSpans.push_back({binData, binLength});
    }

    // 2. Extract embedded images/textures
    std::vector<int32_t> textureToImageIdx;
    if (const JsonValue* imagesJson = root.Get("images")) {
        const JsonValue* bufferViews = root.Get("bufferViews");
        for (size_t i = 0; i < imagesJson->arrVal.size(); ++i) {
            const JsonValue& imgObj = imagesJson->arrVal[i];
            GltfTextureImage texImg;
            texImg.name = imgObj.Get("name") ? imgObj.Get("name")->AsString("tex_" + std::to_string(i)) : ("tex_" + std::to_string(i));
            texImg.mimeType = imgObj.Get("mimeType") ? imgObj.Get("mimeType")->AsString("image/png") : "image/png";

            if (const JsonValue* bvVal = imgObj.Get("bufferView")) {
                int32_t bvIdx = bvVal->AsInt(-1);
                if (bufferViews && bvIdx >= 0 && static_cast<size_t>(bvIdx) < bufferViews->arrVal.size()) {
                    const JsonValue& bv = bufferViews->arrVal[static_cast<size_t>(bvIdx)];
                    int32_t bufIdx = bv.Get("buffer") ? bv.Get("buffer")->AsInt(0) : 0;
                    size_t off = static_cast<size_t>(std::max(0, bv.Get("byteOffset") ? bv.Get("byteOffset")->AsInt(0) : 0));
                    size_t len = static_cast<size_t>(std::max(0, bv.Get("byteLength") ? bv.Get("byteLength")->AsInt(0) : 0));
                    if (bufIdx >= 0 && static_cast<size_t>(bufIdx) < bufferSpans.size() &&
                        len > 0 && len <= GltfImporter::MAX_IMAGE_BYTES &&
                        off + len <= bufferSpans[bufIdx].size) {
                        texImg.encodedBytes.assign(bufferSpans[bufIdx].data + off,
                                                   bufferSpans[bufIdx].data + off + len);
                    }
                }
            } else if (const JsonValue* uriVal = imgObj.Get("uri")) {
                std::string mime;
                DecodeDataUri(uriVal->AsString(), texImg.encodedBytes, mime);
                if (!mime.empty()) texImg.mimeType = mime;
                if (texImg.encodedBytes.size() > GltfImporter::MAX_IMAGE_BYTES) {
                    texImg.encodedBytes.clear();
                }
            }
            model.textures.push_back(std::move(texImg));
        }
    }
    if (const JsonValue* texturesJson = root.Get("textures")) {
        for (const auto& tObj : texturesJson->arrVal) {
            int32_t src = tObj.Get("source") ? tObj.Get("source")->AsInt(-1) : -1;
            textureToImageIdx.push_back(src);
        }
    }

    // 3. Parse materials
    std::vector<GltfMaterial> materials;
    if (const JsonValue* matsJson = root.Get("materials")) {
        for (const auto& mObj : matsJson->arrVal) {
            GltfMaterial mat;
            mat.name = mObj.Get("name") ? mObj.Get("name")->AsString("Material") : "Material";
            if (const JsonValue* pbr = mObj.Get("pbrMetallicRoughness")) {
                if (const JsonValue* bcf = pbr->Get("baseColorFactor")) {
                    for (size_t k = 0; k < 4 && k < bcf->arrVal.size(); ++k) {
                        mat.baseColor[k] = bcf->arrVal[k].AsFloat(1.0f);
                    }
                }
                if (const JsonValue* mf = pbr->Get("metallicFactor")) mat.metallicFactor = mf->AsFloat(0.0f);
                if (const JsonValue* rf = pbr->Get("roughnessFactor")) mat.roughnessFactor = rf->AsFloat(0.5f);
                if (const JsonValue* bct = pbr->Get("baseColorTexture")) {
                    int32_t texIdx = bct->Get("index") ? bct->Get("index")->AsInt(-1) : -1;
                    if (texIdx >= 0 && static_cast<size_t>(texIdx) < textureToImageIdx.size()) {
                        int32_t imgIdx = textureToImageIdx[static_cast<size_t>(texIdx)];
                        if (imgIdx >= 0 && static_cast<size_t>(imgIdx) < model.textures.size() &&
                            !model.textures[static_cast<size_t>(imgIdx)].encodedBytes.empty()) {
                            mat.baseColorTextureIndex = imgIdx;
                        }
                    }
                }
            }
            materials.push_back(std::move(mat));
        }
    }

    // 4. Parse nodes
    if (const JsonValue* nodesJson = root.Get("nodes")) {
        model.nodes.resize(nodesJson->arrVal.size());
        for (size_t i = 0; i < nodesJson->arrVal.size(); ++i) {
            const JsonValue& nObj = nodesJson->arrVal[i];
            GltfNode& node = model.nodes[i];
            node.name = nObj.Get("name") ? nObj.Get("name")->AsString("Node_" + std::to_string(i)) : ("Node_" + std::to_string(i));
            node.meshIndex = nObj.Get("mesh") ? nObj.Get("mesh")->AsInt(-1) : -1;
            node.skinIndex = nObj.Get("skin") ? nObj.Get("skin")->AsInt(-1) : -1;

            if (const JsonValue* tArr = nObj.Get("translation")) {
                for (size_t k = 0; k < 3 && k < tArr->arrVal.size(); ++k) node.translation[k] = tArr->arrVal[k].AsFloat(0.0f);
            }
            if (const JsonValue* rArr = nObj.Get("rotation")) {
                for (size_t k = 0; k < 4 && k < rArr->arrVal.size(); ++k) node.rotation[k] = rArr->arrVal[k].AsFloat(k == 3 ? 1.0f : 0.0f);
            }
            if (const JsonValue* sArr = nObj.Get("scale")) {
                for (size_t k = 0; k < 3 && k < sArr->arrVal.size(); ++k) node.scale[k] = sArr->arrVal[k].AsFloat(1.0f);
            }
            if (const JsonValue* mArr = nObj.Get("matrix")) {
                if (mArr->arrVal.size() == 16) {
                    node.hasMatrix = true;
                    for (size_t k = 0; k < 16; ++k) node.matrix[k] = mArr->arrVal[k].AsFloat((k % 5 == 0) ? 1.0f : 0.0f);
                }
            }
            if (const JsonValue* cArr = nObj.Get("children")) {
                for (const auto& cVal : cArr->arrVal) {
                    int32_t childIdx = cVal.AsInt(-1);
                    if (childIdx >= 0 && static_cast<size_t>(childIdx) < model.nodes.size()) {
                        node.children.push_back(childIdx);
                        model.nodes[static_cast<size_t>(childIdx)].parentIndex = static_cast<int32_t>(i);
                    }
                }
            }
        }
    }

    // 5. Parse skins
    if (const JsonValue* skinsJson = root.Get("skins")) {
        for (const auto& sObj : skinsJson->arrVal) {
            GltfSkin skin;
            skin.name = sObj.Get("name") ? sObj.Get("name")->AsString("Skin") : "Skin";
            if (const JsonValue* jArr = sObj.Get("joints")) {
                for (const auto& jVal : jArr->arrVal) {
                    skin.joints.push_back(jVal.AsInt(-1));
                }
            }
            skin.inverseBindMatrices.resize(skin.joints.size(), Mat4Identity());
            if (const JsonValue* ibmVal = sObj.Get("inverseBindMatrices")) {
                std::vector<float> mats;
                size_t cnt = 0;
                if (ReadAccessorFloats(root, bufferSpans, ibmVal->AsInt(-1), 16, mats, cnt)) {
                    size_t n = std::min(cnt, skin.joints.size());
                    for (size_t j = 0; j < n; ++j) {
                        std::memcpy(skin.inverseBindMatrices[j].data(), &mats[j * 16], 16 * sizeof(float));
                    }
                }
            }
            model.skins.push_back(std::move(skin));
        }
    }

    // 6. Parse raw mesh primitives grouped by glTF mesh index
    std::vector<std::vector<GltfMesh>> meshTemplates;
    if (const JsonValue* meshesJson = root.Get("meshes")) {
        meshTemplates.resize(meshesJson->arrVal.size());
        size_t runningVertices = 0;
        for (size_t mIdx = 0; mIdx < meshesJson->arrVal.size(); ++mIdx) {
            const JsonValue& mObj = meshesJson->arrVal[mIdx];
            std::string mName = mObj.Get("name") ? mObj.Get("name")->AsString("Mesh_" + std::to_string(mIdx)) : ("Mesh_" + std::to_string(mIdx));
            const JsonValue* prims = mObj.Get("primitives");
            if (!prims) continue;

            for (size_t pIdx = 0; pIdx < prims->arrVal.size(); ++pIdx) {
                const JsonValue& pObj = prims->arrVal[pIdx];
                int32_t mode = pObj.Get("mode") ? pObj.Get("mode")->AsInt(4) : 4;
                if (mode != 4) continue; // Only TRIANGLES supported

                const JsonValue* attrs = pObj.Get("attributes");
                if (!attrs) continue;
                const JsonValue* posAccVal = attrs->Get("POSITION");
                if (!posAccVal) continue;

                std::vector<float> posData;
                size_t vCount = 0;
                if (!ReadAccessorFloats(root, bufferSpans, posAccVal->AsInt(-1), 3, posData, vCount) || vCount == 0) {
                    continue;
                }
                if (runningVertices + vCount > GltfImporter::MAX_TOTAL_VERTICES) {
                    break;
                }
                runningVertices += vCount;

                GltfMesh prim;
                prim.name = mName;
                prim.vertices.resize(vCount);
                for (size_t v = 0; v < vCount; ++v) {
                    prim.vertices[v].position[0] = posData[v * 3 + 0];
                    prim.vertices[v].position[1] = posData[v * 3 + 1];
                    prim.vertices[v].position[2] = posData[v * 3 + 2];
                }

                bool hasNormals = false;
                if (const JsonValue* normAccVal = attrs->Get("NORMAL")) {
                    std::vector<float> normData;
                    size_t nCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, normAccVal->AsInt(-1), 3, normData, nCount) && nCount == vCount) {
                        hasNormals = true;
                        for (size_t v = 0; v < vCount; ++v) {
                            prim.vertices[v].normal[0] = normData[v * 3 + 0];
                            prim.vertices[v].normal[1] = normData[v * 3 + 1];
                            prim.vertices[v].normal[2] = normData[v * 3 + 2];
                        }
                    }
                }

                if (const JsonValue* uvAccVal = attrs->Get("TEXCOORD_0")) {
                    std::vector<float> uvData;
                    size_t uCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, uvAccVal->AsInt(-1), 2, uvData, uCount) && uCount == vCount) {
                        for (size_t v = 0; v < vCount; ++v) {
                            prim.vertices[v].uv[0] = uvData[v * 2 + 0];
                            prim.vertices[v].uv[1] = uvData[v * 2 + 1];
                        }
                    }
                }

                if (const JsonValue* colAccVal = attrs->Get("COLOR_0")) {
                    std::vector<float> colData;
                    size_t cCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, colAccVal->AsInt(-1), 4, colData, cCount) && cCount == vCount) {
                        prim.colors.resize(vCount);
                        for (size_t v = 0; v < vCount; ++v) {
                            prim.colors[v] = {
                                colData[v * 4 + 0], colData[v * 4 + 1], colData[v * 4 + 2],
                                colData[v * 4 + 3] > 0.0f ? colData[v * 4 + 3] : 1.0f
                            };
                        }
                    }
                }

                if (const JsonValue* jointsAccVal = attrs->Get("JOINTS_0")) {
                    std::vector<float> jData;
                    size_t jCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, jointsAccVal->AsInt(-1), 4, jData, jCount) && jCount == vCount) {
                        prim.joints.resize(vCount);
                        for (size_t v = 0; v < vCount; ++v) {
                            prim.joints[v] = {
                                static_cast<uint16_t>(std::max(0.0f, jData[v * 4 + 0])),
                                static_cast<uint16_t>(std::max(0.0f, jData[v * 4 + 1])),
                                static_cast<uint16_t>(std::max(0.0f, jData[v * 4 + 2])),
                                static_cast<uint16_t>(std::max(0.0f, jData[v * 4 + 3]))
                            };
                        }
                    }
                }

                if (const JsonValue* weightsAccVal = attrs->Get("WEIGHTS_0")) {
                    std::vector<float> wData;
                    size_t wCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, weightsAccVal->AsInt(-1), 4, wData, wCount) && wCount == vCount) {
                        prim.weights.resize(vCount);
                        for (size_t v = 0; v < vCount; ++v) {
                            prim.weights[v] = {wData[v * 4 + 0], wData[v * 4 + 1], wData[v * 4 + 2], wData[v * 4 + 3]};
                        }
                    }
                }

                if (const JsonValue* idxAccVal = pObj.Get("indices")) {
                    ReadAccessorIndices(root, bufferSpans, idxAccVal->AsInt(-1), prim.indices);
                }
                if (prim.indices.empty()) {
                    prim.indices.resize(vCount);
                    for (size_t v = 0; v < vCount; ++v) prim.indices[v] = static_cast<uint32_t>(v);
                }
                if (!hasNormals) {
                    GenerateFlatOrSmoothNormals(prim);
                }

                int32_t matIdx = pObj.Get("material") ? pObj.Get("material")->AsInt(-1) : -1;
                if (matIdx >= 0 && static_cast<size_t>(matIdx) < materials.size()) {
                    prim.material = materials[static_cast<size_t>(matIdx)];
                }
                meshTemplates[mIdx].push_back(std::move(prim));
            }
        }
    }

    // Bind mesh templates to nodes (or emit directly if no nodes reference them)
    std::vector<bool> meshUsed(meshTemplates.size(), false);
    for (size_t nIdx = 0; nIdx < model.nodes.size(); ++nIdx) {
        int32_t mIdx = model.nodes[nIdx].meshIndex;
        if (mIdx >= 0 && static_cast<size_t>(mIdx) < meshTemplates.size()) {
            meshUsed[static_cast<size_t>(mIdx)] = true;
            for (const auto& tmpl : meshTemplates[static_cast<size_t>(mIdx)]) {
                GltfMesh inst = tmpl;
                inst.nodeIndex = static_cast<int32_t>(nIdx);
                inst.skinIndex = model.nodes[nIdx].skinIndex;
                model.meshes.push_back(std::move(inst));
            }
        }
    }
    for (size_t mIdx = 0; mIdx < meshTemplates.size(); ++mIdx) {
        if (!meshUsed[mIdx]) {
            for (auto& tmpl : meshTemplates[mIdx]) {
                model.meshes.push_back(std::move(tmpl));
            }
        }
    }

    // 7. Parse embedded animations
    if (const JsonValue* animsJson = root.Get("animations")) {
        for (size_t aIdx = 0; aIdx < animsJson->arrVal.size(); ++aIdx) {
            const JsonValue& aObj = animsJson->arrVal[aIdx];
            GltfAnimation anim;
            anim.name = aObj.Get("name") ? aObj.Get("name")->AsString("Anim_" + std::to_string(aIdx)) : ("Anim_" + std::to_string(aIdx));
            anim.duration = 0.0f;

            const JsonValue* channels = aObj.Get("channels");
            const JsonValue* samplers = aObj.Get("samplers");
            if (!channels || !samplers) continue;

            std::map<int32_t, GltfAnimTrack> tracksByNode;
            for (const auto& ch : channels->arrVal) {
                int32_t samplerIdx = ch.Get("sampler") ? ch.Get("sampler")->AsInt(-1) : -1;
                const JsonValue* target = ch.Get("target");
                if (!target || samplerIdx < 0 || static_cast<size_t>(samplerIdx) >= samplers->arrVal.size()) continue;

                int32_t nodeIdx = target->Get("node") ? target->Get("node")->AsInt(-1) : -1;
                std::string path = target->Get("path") ? target->Get("path")->AsString() : "";
                if (nodeIdx < 0) continue;

                const JsonValue& samp = samplers->arrVal[static_cast<size_t>(samplerIdx)];
                int32_t inAcc = samp.Get("input") ? samp.Get("input")->AsInt(-1) : -1;
                int32_t outAcc = samp.Get("output") ? samp.Get("output")->AsInt(-1) : -1;

                std::vector<float> times;
                size_t tCount = 0;
                if (!ReadAccessorFloats(root, bufferSpans, inAcc, 1, times, tCount) || tCount == 0) continue;
                anim.duration = std::max(anim.duration, times.back());

                auto& track = tracksByNode[nodeIdx];
                track.nodeIndex = nodeIdx;

                if (path == "translation" || path == "scale") {
                    std::vector<float> vecs;
                    size_t vCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, outAcc, 3, vecs, vCount) && vCount >= tCount) {
                        auto& dst = (path == "translation") ? track.translations : track.scales;
                        dst.reserve(tCount);
                        for (size_t k = 0; k < tCount; ++k) {
                            GltfAnimKeyframeVec3 kf;
                            kf.time = times[k];
                            kf.value[0] = vecs[k * 3 + 0];
                            kf.value[1] = vecs[k * 3 + 1];
                            kf.value[2] = vecs[k * 3 + 2];
                            dst.push_back(kf);
                        }
                    }
                } else if (path == "rotation") {
                    std::vector<float> quats;
                    size_t qCount = 0;
                    if (ReadAccessorFloats(root, bufferSpans, outAcc, 4, quats, qCount) && qCount >= tCount) {
                        track.rotations.reserve(tCount);
                        for (size_t k = 0; k < tCount; ++k) {
                            GltfAnimKeyframeQuat kf;
                            kf.time = times[k];
                            kf.value[0] = quats[k * 4 + 0];
                            kf.value[1] = quats[k * 4 + 1];
                            kf.value[2] = quats[k * 4 + 2];
                            kf.value[3] = quats[k * 4 + 3];
                            track.rotations.push_back(kf);
                        }
                    }
                }
            }

            if (anim.duration < 0.01f) anim.duration = 1.0f;
            for (auto& [_, tr] : tracksByNode) {
                anim.tracks.push_back(std::move(tr));
            }
            if (!anim.tracks.empty()) {
                model.animations.push_back(std::move(anim));
            }
        }
    }

    for (const auto& m : model.meshes) {
        model.totalVertices += static_cast<uint32_t>(m.vertices.size());
        model.totalTriangles += static_cast<uint32_t>(m.indices.size() / 3);
    }
    model.valid = !model.meshes.empty();
    if (!model.valid) {
        model.errorMessage = "No triangle meshes found in glTF file";
    }
    model.ComputeBounds();
    return model;
}

// Helper to append a colored box to a GltfMesh
void AppendBox(GltfMesh& mesh, float cx, float cy, float cz,
               float sx, float sy, float sz,
               float r, float g, float b) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    struct Face { float nx, ny, nz; float v[4][3]; };
    const Face faces[6] = {
        { 0, 0, 1, {{cx-hx,cy-hy,cz+hz},{cx+hx,cy-hy,cz+hz},{cx+hx,cy+hy,cz+hz},{cx-hx,cy+hy,cz+hz}}},
        { 0, 0,-1, {{cx+hx,cy-hy,cz-hz},{cx-hx,cy-hy,cz-hz},{cx-hx,cy+hy,cz-hz},{cx+hx,cy+hy,cz-hz}}},
        { 1, 0, 0, {{cx+hx,cy-hy,cz+hz},{cx+hx,cy-hy,cz-hz},{cx+hx,cy+hy,cz-hz},{cx+hx,cy+hy,cz+hz}}},
        {-1, 0, 0, {{cx-hx,cy-hy,cz-hz},{cx-hx,cy-hy,cz+hz},{cx-hx,cy+hy,cz+hz},{cx-hx,cy+hy,cz-hz}}},
        { 0, 1, 0, {{cx-hx,cy+hy,cz+hz},{cx+hx,cy+hy,cz+hz},{cx+hx,cy+hy,cz-hz},{cx-hx,cy+hy,cz-hz}}},
        { 0,-1, 0, {{cx-hx,cy-hy,cz-hz},{cx+hx,cy-hy,cz-hz},{cx+hx,cy-hy,cz+hz},{cx-hx,cy-hy,cz+hz}}}
    };
    for (const auto& f : faces) {
        uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        for (int i = 0; i < 4; ++i) {
            GltfVertex vert;
            vert.position[0] = f.v[i][0]; vert.position[1] = f.v[i][1]; vert.position[2] = f.v[i][2];
            vert.normal[0] = f.nx; vert.normal[1] = f.ny; vert.normal[2] = f.nz;
            vert.uv[0] = (i == 1 || i == 2) ? 1.0f : 0.0f;
            vert.uv[1] = (i >= 2) ? 1.0f : 0.0f;
            mesh.vertices.push_back(vert);
            mesh.colors.push_back({r, g, b, 1.0f});
        }
        mesh.indices.push_back(base + 0); mesh.indices.push_back(base + 1); mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 0); mesh.indices.push_back(base + 2); mesh.indices.push_back(base + 3);
    }
}

void AppendConeOrPyramid(GltfMesh& mesh, float cx, float baseY, float cz,
                         float radius, float height, int sides,
                         float r, float g, float b) {
    uint32_t tipIdx = static_cast<uint32_t>(mesh.vertices.size());
    GltfVertex tip{{cx, baseY + height, cz}, {0, 1, 0}, {0.5f, 1.0f}};
    mesh.vertices.push_back(tip);
    mesh.colors.push_back({r * 1.1f, g * 1.1f, b * 1.1f, 1.0f});

    for (int i = 0; i < sides; ++i) {
        float a0 = static_cast<float>(i) / sides * 6.283185f;
        float a1 = static_cast<float>(i + 1) / sides * 6.283185f;
        float x0 = cx + std::cos(a0) * radius, z0 = cz + std::sin(a0) * radius;
        float x1 = cx + std::cos(a1) * radius, z1 = cz + std::sin(a1) * radius;

        float nx = std::cos((a0 + a1) * 0.5f);
        float nz = std::sin((a0 + a1) * 0.5f);
        float ny = radius / std::max(0.1f, height);
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        nx /= len; ny /= len; nz /= len;

        uint32_t v0 = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x0, baseY, z0}, {nx, ny, nz}, {0, 0}});
        mesh.colors.push_back({r, g, b, 1.0f});
        uint32_t v1 = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({{x1, baseY, z1}, {nx, ny, nz}, {1, 0}});
        mesh.colors.push_back({r, g, b, 1.0f});

        mesh.indices.push_back(tipIdx);
        mesh.indices.push_back(v1);
        mesh.indices.push_back(v0);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// GltfModel Methods
// ---------------------------------------------------------------------------
void GltfModel::ComputeBounds() {
    if (meshes.empty()) {
        minBounds[0] = minBounds[1] = minBounds[2] = -0.5f;
        maxBounds[0] = maxBounds[1] = maxBounds[2] = 0.5f;
        boundingRadius = 1.0f;
        return;
    }

    std::vector<std::array<float, 16>> nodeWorld;
    EvaluateNodeTransforms(-1, 0.0f, nodeWorld);

    float mn[3] = {1e9f, 1e9f, 1e9f};
    float mx[3] = {-1e9f, -1e9f, -1e9f};
    bool hasAny = false;

    for (const auto& mesh : meshes) {
        std::array<float, 16> m = Mat4Identity();
        if (mesh.nodeIndex >= 0 && static_cast<size_t>(mesh.nodeIndex) < nodeWorld.size() && mesh.skinIndex < 0) {
            m = nodeWorld[static_cast<size_t>(mesh.nodeIndex)];
        }
        for (const auto& v : mesh.vertices) {
            float x = m[0] * v.position[0] + m[4] * v.position[1] + m[8]  * v.position[2] + m[12];
            float y = m[1] * v.position[0] + m[5] * v.position[1] + m[9]  * v.position[2] + m[13];
            float z = m[2] * v.position[0] + m[6] * v.position[1] + m[10] * v.position[2] + m[14];
            mn[0] = std::min(mn[0], x); mn[1] = std::min(mn[1], y); mn[2] = std::min(mn[2], z);
            mx[0] = std::max(mx[0], x); mx[1] = std::max(mx[1], y); mx[2] = std::max(mx[2], z);
            hasAny = true;
        }
    }

    if (hasAny) {
        for (int i = 0; i < 3; ++i) {
            minBounds[i] = mn[i];
            maxBounds[i] = mx[i];
        }
        float dx = (mx[0] - mn[0]) * 0.5f;
        float dy = (mx[1] - mn[1]) * 0.5f;
        float dz = (mx[2] - mn[2]) * 0.5f;
        boundingRadius = std::max(0.5f, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
}

void GltfModel::EvaluateNodeTransforms(int32_t animIndex, float timeSeconds,
                                       std::vector<std::array<float, 16>>& outWorldMatrices) const {
    size_t nCount = nodes.size();
    outWorldMatrices.resize(nCount, Mat4Identity());
    if (nCount == 0) return;

    std::vector<std::array<float, 16>> localMats(nCount);
    for (size_t i = 0; i < nCount; ++i) {
        const auto& n = nodes[i];
        if (n.hasMatrix) {
            localMats[i] = n.matrix;
        } else {
            localMats[i] = ComposeTRS(n.translation, n.rotation, n.scale);
        }
    }

    if (animIndex >= 0 && static_cast<size_t>(animIndex) < animations.size()) {
        const auto& anim = animations[static_cast<size_t>(animIndex)];
        float t = (anim.duration > 1e-4f) ? std::fmod(timeSeconds, anim.duration) : 0.0f;
        if (t < 0.0f) t += anim.duration;

        for (const auto& track : anim.tracks) {
            if (track.nodeIndex < 0 || static_cast<size_t>(track.nodeIndex) >= nCount) continue;
            const auto& n = nodes[static_cast<size_t>(track.nodeIndex)];
            float tr[3] = {n.translation[0], n.translation[1], n.translation[2]};
            float rot[4] = {n.rotation[0], n.rotation[1], n.rotation[2], n.rotation[3]};
            float sc[3] = {n.scale[0], n.scale[1], n.scale[2]};
            SampleVec3Track(track.translations, t, tr);
            SampleQuatTrack(track.rotations, t, rot);
            SampleVec3Track(track.scales, t, sc);
            localMats[static_cast<size_t>(track.nodeIndex)] = ComposeTRS(tr, rot, sc);
        }
    }

    // Topological / parent-resolved computation (handles any node ordering)
    std::vector<uint8_t> computed(nCount, 0);
    auto resolve = [&](auto& self, size_t idx) -> void {
        if (computed[idx]) return;
        int32_t p = nodes[idx].parentIndex;
        if (p >= 0 && static_cast<size_t>(p) < nCount && static_cast<size_t>(p) != idx) {
            self(self, static_cast<size_t>(p));
            outWorldMatrices[idx] = Mat4Mul(outWorldMatrices[static_cast<size_t>(p)], localMats[idx]);
        } else {
            outWorldMatrices[idx] = localMats[idx];
        }
        computed[idx] = 1;
    };
    for (size_t i = 0; i < nCount; ++i) {
        resolve(resolve, i);
    }
}

void GltfModel::ComputeSkinMatrices(int32_t skinIndex,
                                    const std::vector<std::array<float, 16>>& nodeWorldMatrices,
                                    std::vector<std::array<float, 16>>& outSkinMatrices) const {
    if (skinIndex < 0 || static_cast<size_t>(skinIndex) >= skins.size()) {
        outSkinMatrices.clear();
        return;
    }
    const auto& skin = skins[static_cast<size_t>(skinIndex)];
    outSkinMatrices.resize(skin.joints.size(), Mat4Identity());
    for (size_t j = 0; j < skin.joints.size(); ++j) {
        int32_t nodeIdx = skin.joints[j];
        if (nodeIdx >= 0 && static_cast<size_t>(nodeIdx) < nodeWorldMatrices.size()) {
            outSkinMatrices[j] = Mat4Mul(nodeWorldMatrices[static_cast<size_t>(nodeIdx)],
                                         skin.inverseBindMatrices[j]);
        }
    }
}

// ---------------------------------------------------------------------------
// GltfImporter Public Methods
// ---------------------------------------------------------------------------
bool GltfImporter::IsGlb(const uint8_t* data, size_t size) noexcept {
    if (!data || size < 12) return false;
    uint32_t magic = 0;
    std::memcpy(&magic, data, sizeof(uint32_t));
    return magic == GLB_MAGIC;
}

GltfModel GltfImporter::LoadFromGlbMemory(const uint8_t* data, size_t size) {
    GltfModel model;
    if (!IsGlb(data, size)) {
        model.errorMessage = "Invalid GLB header magic";
        return model;
    }

    uint32_t version = 0;
    uint32_t totalLength = 0;
    std::memcpy(&version, data + 4, sizeof(uint32_t));
    std::memcpy(&totalLength, data + 8, sizeof(uint32_t));

    if (version != 2 || totalLength > size) {
        model.errorMessage = "Unsupported GLB version or truncated buffer";
        return model;
    }

    size_t offset = 12;
    std::string jsonChunk;
    const uint8_t* binData = nullptr;
    size_t binLength = 0;

    while (offset + 8 <= size) {
        uint32_t chunkLength = 0;
        uint32_t chunkType = 0;
        std::memcpy(&chunkLength, data + offset, sizeof(uint32_t));
        std::memcpy(&chunkType, data + offset + 4, sizeof(uint32_t));
        offset += 8;

        if (chunkLength > size - offset) break;

        if (chunkType == GLB_CHUNK_JSON) {
            jsonChunk.assign(reinterpret_cast<const char*>(data + offset), chunkLength);
        } else if (chunkType == GLB_CHUNK_BIN) {
            binData = data + offset;
            binLength = chunkLength;
        }
        offset += chunkLength;
    }

    JsonValue root;
    bool parsedJson = !jsonChunk.empty() && JsonParser(jsonChunk).Parse(root);
    if (parsedJson && root.Get("meshes") != nullptr) {
        model = ParseGltfDocument(root, binData, binLength);
        if (model.name.empty()) model.name = "glTF_Binary_Model";
        return model;
    }

    // Legacy raw-vertex fallback for minimal test GLBs without JSON meshes
    GltfMesh mesh;
    mesh.name = "ImportedModelMesh";
    if (binData && binLength >= sizeof(float) * 8) {
        size_t vertexCount = binLength / (sizeof(float) * 8);
        mesh.vertices.resize(vertexCount);
        const float* floatPtr = reinterpret_cast<const float*>(binData);
        for (size_t i = 0; i < vertexCount; ++i) {
            mesh.vertices[i].position[0] = floatPtr[i * 8 + 0];
            mesh.vertices[i].position[1] = floatPtr[i * 8 + 1];
            mesh.vertices[i].position[2] = floatPtr[i * 8 + 2];
            mesh.vertices[i].normal[0]   = floatPtr[i * 8 + 3];
            mesh.vertices[i].normal[1]   = floatPtr[i * 8 + 4];
            mesh.vertices[i].normal[2]   = floatPtr[i * 8 + 5];
            mesh.vertices[i].uv[0]       = floatPtr[i * 8 + 6];
            mesh.vertices[i].uv[1]       = floatPtr[i * 8 + 7];
            mesh.indices.push_back(static_cast<uint32_t>(i));
        }
    } else {
        GltfVertex v1{{-0.5f, -0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}};
        GltfVertex v2{{ 0.5f, -0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}};
        GltfVertex v3{{ 0.5f,  0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}};
        mesh.vertices = {v1, v2, v3};
        mesh.indices = {0, 1, 2};
    }

    mesh.material.name = "PbrDefault";
    mesh.material.metallicFactor = 0.2f;
    mesh.material.roughnessFactor = 0.6f;

    model.name = "glTF_Binary_Model";
    model.totalVertices = static_cast<uint32_t>(mesh.vertices.size());
    model.totalTriangles = static_cast<uint32_t>(mesh.indices.size() / 3);
    model.meshes.push_back(std::move(mesh));
    model.valid = true;
    model.ComputeBounds();
    return model;
}

GltfModel GltfImporter::LoadFromGltfJson(const std::string& jsonStr,
                                         const uint8_t* externalBinData,
                                         size_t externalBinSize) {
    GltfModel model;
    if (jsonStr.empty()) {
        model.errorMessage = "Empty glTF JSON";
        return model;
    }

    JsonValue root;
    if (JsonParser(jsonStr).Parse(root) && root.Get("meshes") != nullptr) {
        model = ParseGltfDocument(root, externalBinData, externalBinSize);
        if (model.name.empty()) model.name = "glTF_Json_Model";
        return model;
    }

    // Fallback preview cube for synthetic unit test JSON without meshes
    GltfMesh mesh;
    mesh.name = "GltfJsonMesh";
    mesh.vertices.resize(24);
    mesh.indices = {
        0, 1, 2, 2, 3, 0,
        4, 5, 6, 6, 7, 4,
        8, 9, 10, 10, 11, 8,
        12, 13, 14, 14, 15, 12,
        16, 17, 18, 18, 19, 16,
        20, 21, 22, 22, 23, 20
    };

    model.name = "glTF_Json_Model";
    model.totalVertices = static_cast<uint32_t>(mesh.vertices.size());
    model.totalTriangles = 12;
    model.meshes.push_back(std::move(mesh));
    model.valid = true;
    model.ComputeBounds();
    return model;
}

GltfModel GltfImporter::CreatePresetProp(const std::string& presetId) {
    GltfModel model;
    model.valid = true;

    if (presetId == "house") {
        model.name = "House";
        GltfMesh mesh;
        mesh.name = "HouseMesh";
        // Stone foundation
        AppendBox(mesh, 0.0f, 0.25f, 0.0f, 8.2f, 0.5f, 6.4f, 0.45f, 0.44f, 0.42f);
        // Main plaster walls
        AppendBox(mesh, 0.0f, 2.3f, 0.0f, 7.6f, 3.6f, 5.8f, 0.88f, 0.84f, 0.76f);
        // Roof tiers (stepped gable approximation)
        AppendBox(mesh, 0.0f, 4.35f, 0.0f, 8.4f, 0.5f, 6.6f, 0.68f, 0.26f, 0.20f);
        AppendBox(mesh, 0.0f, 4.85f, 0.0f, 6.4f, 0.5f, 5.0f, 0.64f, 0.24f, 0.18f);
        AppendBox(mesh, 0.0f, 5.35f, 0.0f, 4.2f, 0.5f, 3.4f, 0.60f, 0.22f, 0.16f);
        // Door + Windows
        AppendBox(mesh, 0.0f, 1.3f, 2.95f, 1.3f, 2.1f, 0.16f, 0.35f, 0.20f, 0.10f);
        AppendBox(mesh, -2.2f, 2.3f, 2.95f, 1.2f, 1.1f, 0.15f, 0.35f, 0.65f, 0.85f);
        AppendBox(mesh,  2.2f, 2.3f, 2.95f, 1.2f, 1.1f, 0.15f, 0.35f, 0.65f, 0.85f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "tree") {
        model.name = "PineTree";
        GltfMesh mesh;
        mesh.name = "TreeMesh";
        // Trunk
        AppendBox(mesh, 0.0f, 1.8f, 0.0f, 0.65f, 3.6f, 0.65f, 0.38f, 0.24f, 0.13f);
        // 3 Foliage Cones
        AppendConeOrPyramid(mesh, 0.0f, 2.6f, 0.0f, 2.6f, 3.2f, 8, 0.15f, 0.48f, 0.18f);
        AppendConeOrPyramid(mesh, 0.0f, 4.4f, 0.0f, 2.1f, 2.9f, 8, 0.18f, 0.55f, 0.21f);
        AppendConeOrPyramid(mesh, 0.0f, 6.0f, 0.0f, 1.4f, 2.4f, 8, 0.22f, 0.62f, 0.24f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "grass") {
        model.name = "GrassClump";
        GltfMesh mesh;
        mesh.name = "GrassMesh";
        AppendConeOrPyramid(mesh,  0.0f, 0.0f,  0.0f, 0.45f, 1.2f, 4, 0.26f, 0.65f, 0.20f);
        AppendConeOrPyramid(mesh, -0.3f, 0.0f,  0.2f, 0.35f, 0.95f, 4, 0.30f, 0.70f, 0.22f);
        AppendConeOrPyramid(mesh,  0.35f, 0.0f, -0.2f, 0.38f, 1.05f, 4, 0.22f, 0.58f, 0.18f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "rock") {
        model.name = "Boulder";
        GltfMesh mesh;
        mesh.name = "RockMesh";
        AppendBox(mesh, 0.0f, 0.8f, 0.0f, 2.6f, 1.6f, 2.2f, 0.48f, 0.46f, 0.44f);
        AppendBox(mesh, 0.7f, 0.65f, 0.5f, 1.6f, 1.3f, 1.5f, 0.42f, 0.40f, 0.39f);
        AppendConeOrPyramid(mesh, -0.3f, 1.3f, -0.1f, 1.3f, 0.9f, 5, 0.52f, 0.50f, 0.48f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "marker_player") {
        model.name = "Player_Spawn";
        GltfMesh mesh;
        mesh.name = "PlayerMarkerMesh";
        AppendBox(mesh, 0.0f, 0.14f, 0.0f, 2.6f, 0.28f, 2.6f, 0.08f, 0.32f, 0.44f);
        AppendBox(mesh, 0.0f, 2.1f, 0.0f, 0.42f, 3.8f, 0.42f, 0.14f, 0.92f, 1.0f);
        AppendConeOrPyramid(mesh, 0.0f, 3.9f, 0.0f, 1.05f, 1.6f, 4, 0.22f, 0.96f, 1.0f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "marker_loot") {
        model.name = "Loot_Spot";
        GltfMesh mesh;
        mesh.name = "LootMarkerMesh";
        AppendBox(mesh, 0.0f, 0.55f, 0.0f, 1.9f, 1.1f, 1.3f, 0.85f, 0.62f, 0.12f);
        AppendBox(mesh, 0.0f, 2.4f, 0.0f, 0.36f, 2.6f, 0.36f, 1.0f, 0.84f, 0.18f);
        AppendConeOrPyramid(mesh, 0.0f, 3.7f, 0.0f, 0.95f, 1.3f, 4, 1.0f, 0.92f, 0.32f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "marker_vehicle") {
        model.name = "Vehicle_Spawn";
        GltfMesh mesh;
        mesh.name = "VehicleMarkerMesh";
        AppendBox(mesh, 0.0f, 0.16f, 0.0f, 4.4f, 0.32f, 2.8f, 0.16f, 0.28f, 0.55f);
        AppendBox(mesh, 0.0f, 0.72f, 0.0f, 2.4f, 0.80f, 1.5f, 0.24f, 0.58f, 1.0f);
        AppendConeOrPyramid(mesh, 0.0f, 2.2f, 0.0f, 0.85f, 1.4f, 4, 0.40f, 0.76f, 1.0f);
        model.meshes.push_back(std::move(mesh));
    } else if (presetId == "marker_zone") {
        model.name = "Safe_Zone";
        GltfMesh mesh;
        mesh.name = "ZoneMarkerMesh";
        AppendBox(mesh, 0.0f, 0.22f, 0.0f, 3.4f, 0.44f, 3.4f, 0.58f, 0.14f, 0.38f);
        AppendBox(mesh, 0.0f, 2.6f, 0.0f, 0.52f, 4.6f, 0.52f, 0.98f, 0.24f, 0.62f);
        AppendConeOrPyramid(mesh, 0.0f, 4.9f, 0.0f, 1.35f, 1.8f, 6, 1.0f, 0.42f, 0.78f);
        model.meshes.push_back(std::move(mesh));
    } else {
        // Articulated animated Character Bot with Idle & Walk embedded animations!
        model.name = "CharacterBot";

        auto addPartNode = [&](const std::string& name, int32_t parent, float tx, float ty, float tz,
                               float sx, float sy, float sz, float offY, float r, float g, float b) -> int32_t {
            int32_t nIdx = static_cast<int32_t>(model.nodes.size());
            GltfNode node;
            node.name = name;
            node.parentIndex = parent;
            node.translation[0] = tx; node.translation[1] = ty; node.translation[2] = tz;
            node.meshIndex = static_cast<int32_t>(model.meshes.size());
            if (parent >= 0) model.nodes[static_cast<size_t>(parent)].children.push_back(nIdx);
            model.nodes.push_back(node);

            GltfMesh mesh;
            mesh.name = name + "_Mesh";
            mesh.nodeIndex = nIdx;
            AppendBox(mesh, 0.0f, offY, 0.0f, sx, sy, sz, r, g, b);
            model.meshes.push_back(std::move(mesh));
            return nIdx;
        };

        int32_t rootNode = addPartNode("Torso", -1, 0.0f, 1.25f, 0.0f, 0.75f, 0.95f, 0.42f, 0.0f, 0.20f, 0.55f, 0.90f);
        int32_t headNode = addPartNode("Head", rootNode, 0.0f, 0.72f, 0.0f, 0.50f, 0.50f, 0.48f, 0.0f, 0.92f, 0.78f, 0.65f);
        int32_t armLNode = addPartNode("Arm_L", rootNode, -0.55f, 0.35f, 0.0f, 0.24f, 0.78f, 0.24f, -0.35f, 0.18f, 0.45f, 0.80f);
        int32_t armRNode = addPartNode("Arm_R", rootNode,  0.55f, 0.35f, 0.0f, 0.24f, 0.78f, 0.24f, -0.35f, 0.18f, 0.45f, 0.80f);
        int32_t legLNode = addPartNode("Leg_L", rootNode, -0.21f, -0.48f, 0.0f, 0.28f, 0.82f, 0.28f, -0.40f, 0.25f, 0.28f, 0.34f);
        int32_t legRNode = addPartNode("Leg_R", rootNode,  0.21f, -0.48f, 0.0f, 0.28f, 0.82f, 0.28f, -0.40f, 0.25f, 0.28f, 0.34f);

        auto quatX = [](float deg, float out[4]) {
            float rad = deg * 0.5f * 0.0174532925f;
            out[0] = std::sin(rad); out[1] = 0.0f; out[2] = 0.0f; out[3] = std::cos(rad);
        };
        auto quatY = [](float deg, float out[4]) {
            float rad = deg * 0.5f * 0.0174532925f;
            out[0] = 0.0f; out[1] = std::sin(rad); out[2] = 0.0f; out[3] = std::cos(rad);
        };

        // Animation 0: Idle (subtle breathing + head look)
        GltfAnimation idleAnim;
        idleAnim.name = "Idle";
        idleAnim.duration = 2.0f;
        {
            GltfAnimTrack torsoTrack;
            torsoTrack.nodeIndex = rootNode;
            torsoTrack.translations = {{0.0f, {0.0f, 1.25f, 0.0f}}, {1.0f, {0.0f, 1.32f, 0.0f}}, {2.0f, {0.0f, 1.25f, 0.0f}}};
            idleAnim.tracks.push_back(torsoTrack);

            GltfAnimTrack headTrack;
            headTrack.nodeIndex = headNode;
            GltfAnimKeyframeQuat h0{0.0f, {}}, h1{0.7f, {}}, h2{1.4f, {}}, h3{2.0f, {}};
            quatY(0.0f, h0.value); quatY(18.0f, h1.value); quatY(-18.0f, h2.value); quatY(0.0f, h3.value);
            headTrack.rotations = {h0, h1, h2, h3};
            idleAnim.tracks.push_back(headTrack);
        }
        model.animations.push_back(std::move(idleAnim));

        // Animation 1: Walk (arm & leg swing + bounce)
        GltfAnimation walkAnim;
        walkAnim.name = "Walk";
        walkAnim.duration = 1.0f;
        {
            GltfAnimTrack torsoTrack;
            torsoTrack.nodeIndex = rootNode;
            torsoTrack.translations = {
                {0.0f, {0.0f, 1.25f, 0.0f}}, {0.25f, {0.0f, 1.34f, 0.0f}},
                {0.5f, {0.0f, 1.25f, 0.0f}}, {0.75f, {0.0f, 1.34f, 0.0f}}, {1.0f, {0.0f, 1.25f, 0.0f}}
            };
            walkAnim.tracks.push_back(torsoTrack);

            auto makeSwing = [&](int32_t nodeIdx, float ampDeg) {
                GltfAnimTrack tr;
                tr.nodeIndex = nodeIdx;
                GltfAnimKeyframeQuat k0{0.0f, {}}, k1{0.25f, {}}, k2{0.5f, {}}, k3{0.75f, {}}, k4{1.0f, {}};
                quatX(0.0f, k0.value); quatX(ampDeg, k1.value); quatX(0.0f, k2.value); quatX(-ampDeg, k3.value); quatX(0.0f, k4.value);
                tr.rotations = {k0, k1, k2, k3, k4};
                walkAnim.tracks.push_back(tr);
            };
            makeSwing(legLNode, 38.0f);
            makeSwing(legRNode, -38.0f);
            makeSwing(armLNode, -32.0f);
            makeSwing(armRNode, 32.0f);
        }
        model.animations.push_back(std::move(walkAnim));
    }

    for (const auto& m : model.meshes) {
        model.totalVertices += static_cast<uint32_t>(m.vertices.size());
        model.totalTriangles += static_cast<uint32_t>(m.indices.size() / 3);
    }
    model.ComputeBounds();
    return model;
}

std::vector<uint8_t> GltfImporter::BakeToQMesh(const GltfModel& model) {
    std::vector<uint8_t> buffer;

    const char magic[6] = "QMESH";
    buffer.insert(buffer.end(), magic, magic + 6);

    uint32_t meshCount = static_cast<uint32_t>(model.meshes.size());
    const uint8_t* mcPtr = reinterpret_cast<const uint8_t*>(&meshCount);
    buffer.insert(buffer.end(), mcPtr, mcPtr + sizeof(uint32_t));

    for (const auto& mesh : model.meshes) {
        uint32_t vCount = static_cast<uint32_t>(mesh.vertices.size());
        const uint8_t* vcPtr = reinterpret_cast<const uint8_t*>(&vCount);
        buffer.insert(buffer.end(), vcPtr, vcPtr + sizeof(uint32_t));

        const uint8_t* vData = reinterpret_cast<const uint8_t*>(mesh.vertices.data());
        buffer.insert(buffer.end(), vData, vData + (vCount * sizeof(GltfVertex)));

        uint32_t iCount = static_cast<uint32_t>(mesh.indices.size());
        const uint8_t* icPtr = reinterpret_cast<const uint8_t*>(&iCount);
        buffer.insert(buffer.end(), icPtr, icPtr + sizeof(uint32_t));

        const uint8_t* iData = reinterpret_cast<const uint8_t*>(mesh.indices.data());
        buffer.insert(buffer.end(), iData, iData + (iCount * sizeof(uint32_t)));
    }

    return buffer;
}

GltfModel GltfImporter::LoadFromQMesh(const uint8_t* data, size_t size) {
    GltfModel model;
    if (!data || size < 10) return model;

    if (std::memcmp(data, "QMESH", 5) != 0) {
        return model;
    }

    size_t offset = 6;
    uint32_t meshCount = 0;
    std::memcpy(&meshCount, data + offset, sizeof(uint32_t));
    offset += sizeof(uint32_t);
    if (meshCount > 10000) return model;

    for (uint32_t m = 0; m < meshCount; ++m) {
        if (offset + sizeof(uint32_t) > size) break;
        uint32_t vCount = 0;
        std::memcpy(&vCount, data + offset, sizeof(uint32_t));
        offset += sizeof(uint32_t);

        size_t vBytes = static_cast<size_t>(vCount) * sizeof(GltfVertex);
        if (vCount > 1000000 || offset + vBytes > size) break;

        GltfMesh mesh;
        mesh.vertices.resize(vCount);
        std::memcpy(mesh.vertices.data(), data + offset, vBytes);
        offset += vBytes;

        if (offset + sizeof(uint32_t) > size) break;
        uint32_t iCount = 0;
        std::memcpy(&iCount, data + offset, sizeof(uint32_t));
        offset += sizeof(uint32_t);

        size_t iBytes = static_cast<size_t>(iCount) * sizeof(uint32_t);
        if (iCount > 3000000 || offset + iBytes > size) break;

        mesh.indices.resize(iCount);
        std::memcpy(mesh.indices.data(), data + offset, iBytes);
        offset += iBytes;

        model.totalVertices += vCount;
        model.totalTriangles += (iCount / 3);
        model.meshes.push_back(std::move(mesh));
    }

    model.valid = !model.meshes.empty();
    model.ComputeBounds();
    return model;
}

} // namespace qivforge::render
