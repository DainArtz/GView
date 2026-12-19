#include "png.hpp"

#include <algorithm>

#ifdef GVIEW_PNG_USE_LIBPNG
#    include <png.h>
#endif

using namespace GView::Type::PNG;

namespace
{
constexpr uint32 CRC_BLOCK_SIZE = 0x10000;

uint32 BE32(const uint8* p)
{
    return (static_cast<uint32>(p[0]) << 24) | (static_cast<uint32>(p[1]) << 16) | (static_cast<uint32>(p[2]) << 8) | p[3];
}
uint16 BE16(const uint8* p)
{
    return static_cast<uint16>((p[0] << 8) | p[1]);
}

// control characters (new lines, tabs) would break the rows of the list views
std::string Printable(std::string_view s)
{
    std::string result(s.substr(0, MAX_TEXT_LENGTH));
    for (auto& ch : result)
        if (static_cast<uint8>(ch) < 0x20)
            ch = ' ';
    if (s.size() > MAX_TEXT_LENGTH)
        result += "...";
    return result;
}

// shortcut: a small zTXt/iTXt/iCCP can still inflate to ~1000x its size (input is capped at MAX_TEXT_SIZE), add an output cap if
// that ever matters
bool Inflate(std::string_view input, std::string& output)
{
    Buffer buffer;
    String message;
    uint64 consumed = 0;
    if (input.empty() || !GView::Decoding::ZLIB::DecompressStream(BufferView(input.data(), input.size()), buffer, message, consumed))
        return false;
    output.assign(reinterpret_cast<const char*>(buffer.GetData()), buffer.GetLength());
    return true;
}
} // namespace

std::string_view GView::Type::PNG::ColorTypeName(uint8 colorType)
{
    switch (colorType) {
    case 0:
        return "Grayscale";
    case 2:
        return "RGB (truecolor)";
    case 3:
        return "Indexed (palette)";
    case 4:
        return "Grayscale + alpha";
    case 6:
        return "RGBA (truecolor + alpha)";
    }
    return "Unknown";
}

uint32 PNGFile::ComputeCRC(uint64 offset, uint64 size)
{
    GView::Hashes::CRC32 crc;
    crc.Init(GView::Hashes::CRC32Type::JAMCRC); // init and final xor 0xFFFFFFFF = the CRC-32 of PNG (ISO 3309)
    auto& data = obj->GetData();
    while (size > 0) {
        const auto sz  = static_cast<uint32>(std::min<uint64>(size, CRC_BLOCK_SIZE));
        const auto buf = data.Get(offset, sz, true);
        if (!buf.IsValid())
            return 0;
        crc.Update(buf);
        offset += sz;
        size -= sz;
    }
    uint32 result = 0;
    crc.Final(result);
    return result;
}

void PNGFile::ValidateHeader()
{
    LocalString<256> tmp;
    if (ihdr.width == 0 || ihdr.height == 0 || ihdr.width > MAX_CHUNK_SIZE || ihdr.height > MAX_CHUNK_SIZE)
        issues.emplace_back(tmp.Format("IHDR: invalid image size %u x %u", ihdr.width, ihdr.height));

    uint32 allowedDepths = 0; // bit N set => bit depth N is allowed for this color type
    switch (ihdr.colorType) {
    case 0:
        allowedDepths = 0x10116; // 1, 2, 4, 8, 16
        break;
    case 3:
        allowedDepths = 0x116; // 1, 2, 4, 8
        break;
    case 2:
    case 4:
    case 6:
        allowedDepths = 0x10100; // 8, 16
        break;
    default:
        issues.emplace_back(tmp.Format("IHDR: invalid color type %u", ihdr.colorType));
    }
    if (allowedDepths && (ihdr.bitDepth >= 32 || ((allowedDepths >> ihdr.bitDepth) & 1) == 0))
        issues.emplace_back(tmp.Format("IHDR: bit depth %u is not allowed for color type %u", ihdr.bitDepth, ihdr.colorType));
    if (ihdr.compression != 0)
        issues.emplace_back(tmp.Format("IHDR: unknown compression method %u", ihdr.compression));
    if (ihdr.filter != 0)
        issues.emplace_back(tmp.Format("IHDR: unknown filter method %u", ihdr.filter));
    if (ihdr.interlace > 1)
        issues.emplace_back(tmp.Format("IHDR: unknown interlace method %u", ihdr.interlace));
}

void PNGFile::ParseChunk(const Chunk& c)
{
    LocalString<512> tmp;
    const auto t = c.Type();

    // only the size of these is shown: no need to read their content
    if (t == "IDAT" || t == "IEND")
        return;
    if (t == "PLTE") {
        metadata.emplace_back("Palette", tmp.Format("%u entries", c.length / 3));
        if (c.length == 0 || c.length % 3 != 0 || c.length > 256 * 3)
            issues.emplace_back(tmp.Format("PLTE: invalid size %u (must be a multiple of 3, at most 768)", c.length));
        return;
    }
    if (t == "tRNS") {
        metadata.emplace_back("Transparency (tRNS)", tmp.Format("%u bytes", c.length));
        return;
    }
    if (t == "eXIf") {
        metadata.emplace_back("EXIF data", tmp.Format("%u bytes", c.length));
        return;
    }
    if (c.length == 0)
        return;

    const auto buf = obj->GetData().CopyToBuffer(c.offset + 8, std::min<uint32>(c.length, MAX_TEXT_SIZE), true);
    if (!buf.IsValid())
        return;
    const uint8* p = buf.GetData();
    const auto n   = static_cast<uint32>(buf.GetLength());

    if (t == "IHDR") {
        if (&c != &chunks.front())
            return; // only the first IHDR describes the image
        if (n != IHDR_SIZE)
            issues.emplace_back(tmp.Format("IHDR: size is %u bytes instead of %u", n, IHDR_SIZE));
        if (n < IHDR_SIZE)
            return;
        memcpy(&ihdr, p, sizeof(ihdr));
        ihdr.width  = Endian::BigToNative(ihdr.width);
        ihdr.height = Endian::BigToNative(ihdr.height);
        ValidateHeader();
    } else if (t == "gAMA" && n == 4) {
        metadata.emplace_back("Gamma", tmp.Format("%.5f", BE32(p) / 100000.0));
    } else if (t == "cHRM" && n == 32) {
        double v[8];
        for (uint32 i = 0; i < 8; i++)
            v[i] = BE32(p + i * 4) / 100000.0;
        metadata.emplace_back(
              "Chromaticity",
              tmp.Format("white (%.4f, %.4f), red (%.4f, %.4f), green (%.4f, %.4f), blue (%.4f, %.4f)", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]));
    } else if (t == "sRGB" && n == 1) {
        constexpr std::string_view intents[] = { "Perceptual", "Relative colorimetric", "Saturation", "Absolute colorimetric" };
        metadata.emplace_back("sRGB rendering intent", p[0] < 4 ? intents[p[0]] : tmp.Format("Unknown (%u)", p[0]));
    } else if (t == "pHYs" && n == 9) {
        const auto x = BE32(p), y = BE32(p + 4);
        if (p[8] == 1)
            metadata.emplace_back("Physical size", tmp.Format("%u x %u pixels/meter (%.0f x %.0f DPI)", x, y, x * 0.0254, y * 0.0254));
        else
            metadata.emplace_back("Physical size", tmp.Format("%u x %u (aspect ratio, unit unknown)", x, y));
    } else if (t == "tIME" && n == 7) {
        metadata.emplace_back("Last modified", tmp.Format("%04u-%02u-%02u %02u:%02u:%02u UTC", BE16(p), p[2], p[3], p[4], p[5], p[6]));
    } else if (t == "bKGD") {
        if (n == 1)
            metadata.emplace_back("Background", tmp.Format("palette index %u", p[0]));
        else if (n == 2)
            metadata.emplace_back("Background", tmp.Format("gray %u", BE16(p)));
        else if (n == 6)
            metadata.emplace_back("Background", tmp.Format("RGB(%u, %u, %u)", BE16(p), BE16(p + 2), BE16(p + 4)));
    } else if (t == "sBIT") {
        std::string bits;
        for (uint32 i = 0; i < n && i < 4; i++)
            bits += (i ? ", " : "") + std::to_string(p[i]);
        metadata.emplace_back("Significant bits", bits);
    } else if (t == "acTL" && n == 8) {
        const auto plays = BE32(p + 4);
        metadata.emplace_back("Animation (APNG)", plays ? tmp.Format("%u frames, %u plays", BE32(p), plays) : tmp.Format("%u frames, infinite loop", BE32(p)));
    } else if (t == "iCCP" || t == "tEXt" || t == "zTXt" || t == "iTXt") {
        // all start with: keyword (1-79 bytes), null separator
        const std::string_view s(reinterpret_cast<const char*>(p), n);
        const auto nul = s.find('\0');
        if (nul == std::string_view::npos) {
            issues.emplace_back(tmp.Format("%s chunk at offset 0x%llX: keyword is not null terminated", c.type, c.offset));
            return;
        }
        auto rest = s.substr(nul + 1);
        if (t == "iCCP") {
            const auto profileSize = c.length > nul + 2 ? c.length - static_cast<uint32>(nul) - 2 : 0; // after keyword\0 and method
            metadata.emplace_back("ICC profile", tmp.Format("%s (%u bytes compressed)", Printable(s.substr(0, nul)).c_str(), profileSize));
            return;
        }

        TextEntry e{ std::string(t), Printable(s.substr(0, nul)), {} };
        std::string text;
        bool ok = true;
        if (t == "tEXt") {
            text = rest;
        } else if (t == "zTXt") {
            ok = rest.size() > 1 && Inflate(rest.substr(1), text); // first byte: compression method (0 = deflate)
        } else if (rest.size() < 2) { // iTXt: compression flag, method, language\0, translated keyword\0, text (UTF-8)
            ok = false;
        } else {
            const bool compressed = rest[0] != 0;
            rest                  = rest.substr(2);
            for (int skip = 0; skip < 2; skip++) { // language tag, translated keyword
                const auto end = rest.find('\0');
                rest           = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
            }
            if (compressed)
                ok = Inflate(rest, text);
            else
                text = rest;
        }
        if (!ok) {
            issues.emplace_back(tmp.Format("%s chunk at offset 0x%llX: text can not be decoded", c.type, c.offset));
            text = "<can not be decoded>";
        }
        e.text = Printable(text);
        texts.push_back(std::move(e));
    }
}

bool PNGFile::Update()
{
    chunks.clear();
    metadata.clear();
    texts.clear();
    issues.clear();
    ihdr           = {};
    idatCount      = 0;
    idatSize       = 0;
    trailingOffset = 0;
    trailingSize   = 0;

    LocalString<256> tmp;
    auto& data        = obj->GetData();
    const uint64 size = data.GetSize();
    uint64 offset     = sizeof(SIGNATURE);
    bool hasIEND = false, hasPLTE = false, idatSplit = false;
    size_t lastIDAT = 0;

    while (offset + 8 <= size) {
        Chunk c{};
        c.offset = offset;
        uint32 rawType = 0;
        if (!data.Copy<uint32>(offset, c.length) || !data.Copy<uint32>(offset + 4, rawType))
            break;
        memcpy(c.type, &rawType, 4);
        c.length = Endian::BigToNative(c.length);
        if (c.length > MAX_CHUNK_SIZE) {
            issues.emplace_back(tmp.Format("Chunk at offset 0x%llX has an invalid length (0x%X): parsing stopped", offset, c.length));
            break;
        }
        if (std::any_of(c.type, c.type + 4, [](char ch) { return !((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')); })) {
            issues.emplace_back(tmp.Format("Chunk at offset 0x%llX has an invalid type: parsing stopped", offset));
            break;
        }
        if (offset + CHUNK_OVERHEAD + c.length > size) {
            c.truncated = true;
            chunks.push_back(c);
            issues.emplace_back(tmp.Format("%s chunk at offset 0x%llX is truncated (%u bytes declared)", c.type, offset, c.length));
            if (c.Type() == "IDAT") { // the image data is cut short, not missing: count the bytes that are there
                idatCount++;
                idatSize += size - offset - 8;
            }
            offset = size;
            break;
        }
        data.Copy<uint32>(offset + 8 + c.length, c.crc);
        c.crc         = Endian::BigToNative(c.crc);
        c.computedCrc = ComputeCRC(offset + 4, c.length + 4ULL);
        if (c.crc != c.computedCrc)
            issues.emplace_back(tmp.Format("%s chunk at offset 0x%llX: CRC is 0x%08X, expected 0x%08X", c.type, offset, c.crc, c.computedCrc));
        chunks.push_back(c);

        const auto t = c.Type();
        if (t == "IHDR") {
            if (chunks.size() > 1)
                issues.emplace_back(tmp.Format("IHDR chunk at offset 0x%llX: only one IHDR is allowed, as the first chunk", offset));
        } else if (t == "IDAT") {
            if (idatCount > 0 && lastIDAT != chunks.size() - 2)
                idatSplit = true;
            lastIDAT = chunks.size() - 1;
            idatCount++;
            idatSize += c.length;
        } else if (t == "PLTE") {
            hasPLTE = true;
            if (idatCount > 0)
                issues.emplace_back("PLTE chunk after the image data (IDAT)");
        } else if (t == "IEND")
            hasIEND = true;
        else if (c.IsCritical())
            issues.emplace_back(tmp.Format("Unknown critical chunk %s at offset 0x%llX", c.type, offset));

        ParseChunk(chunks.back());
        offset += CHUNK_OVERHEAD + c.length;
        if (hasIEND)
            break;
    }

    if (offset < size) {
        trailingOffset = offset;
        trailingSize   = size - offset;
        issues.emplace_back(tmp.Format("%llu bytes of data after the last chunk (offset 0x%llX)", trailingSize, trailingOffset));
    }
    if (chunks.empty() || chunks[0].Type() != "IHDR")
        issues.emplace_back("The first chunk is not IHDR");
    if (idatCount == 0)
        issues.emplace_back("No IDAT chunk (no image data)");
    if (idatSplit)
        issues.emplace_back("IDAT chunks are not consecutive");
    if (!hasIEND)
        issues.emplace_back("IEND chunk is missing (truncated file?)");
    if (ihdr.colorType == 3 && !hasPLTE)
        issues.emplace_back("Indexed image (color type 3) without a PLTE chunk");
    return true;
}

bool PNGFile::LoadImageToObject(Image& img, uint32 index)
{
    Buffer buf;
    auto bf = obj->GetData().GetEntireFile();
    if (bf.IsValid() == false) {
        buf = this->obj->GetData().CopyEntireFile();
        CHECK(buf.IsValid(), false, "Fail to copy Entire file");
        bf = (BufferView) buf;
    }
#ifdef GVIEW_PNG_USE_LIBPNG
    // AppCUI's Image::Create(BufferView) copies every PNG as 4 bytes/pixel even when libpng decoded RGB or gray,
    // so decode here and let libpng convert to the BGRA layout of AppCUI::Graphics::Pixel
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    CHECK(png_image_begin_read_from_memory(&image, bf.GetData(), bf.GetLength()), false, "libpng: %s", image.message);
    image.format = PNG_FORMAT_BGRA;
    // Image::Create multiplies width * height as uint32, and a forged IHDR must not make us allocate gigabytes
    if (static_cast<uint64>(image.width) * image.height > MAX_IMAGE_PIXELS || !img.Create(image.width, image.height)) {
        png_image_free(&image);
        RETURNERROR(false, "Can not create a %u x %u image", image.width, image.height);
    }
    CHECK(png_image_finish_read(&image, nullptr, img.GetPixelsBuffer(), 0, nullptr), false, "libpng: %s", image.message);
#else
    CHECK(img.Create(bf), false, "");
#endif
    return true;
}

GView::Utils::JsonBuilderInterface* PNGFile::GetSmartAssistantContext(const std::string_view& prompt, std::string_view displayPrompt)
{
    auto builder = GView::Utils::JsonBuilderInterface::Create();
    builder->AddU16String("Name", obj->GetName());
    builder->AddUInt("ContentSize", obj->GetData().GetSize());
    builder->AddUInt("Width", ihdr.width);
    builder->AddUInt("Height", ihdr.height);
    builder->AddUInt("BitDepth", ihdr.bitDepth);
    builder->AddString("ColorType", ColorTypeName(ihdr.colorType));
    builder->AddUInt("Chunks", chunks.size());
    builder->AddUInt("DataAfterLastChunk", trailingSize);
    builder->AddStringArray("Issues", issues);
    return builder;
}
