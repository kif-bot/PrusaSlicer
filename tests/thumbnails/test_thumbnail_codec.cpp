#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <libslic3r/GCode/ThumbnailCodec.hpp>
#include <libslic3r/GCode/Thumbnails.hpp>

#include "miniz.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace GCodeThumbnails;
using Catch::Matchers::ContainsSubstring;
using Domain::GCodeThumbnailsFormat;

namespace {

// An image whose pixels all differ, with some transparency.
Domain::Image test_image(const int width, const int height)
{
    Domain::Image image{Domain::PixelFormat::RGBA8, width, height};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned char* pixel{image.pixels.data() + (size_t(y) * width + x) * 4};
            pixel[0] = static_cast<unsigned char>(x * 7);
            pixel[1] = static_cast<unsigned char>(y * 13);
            pixel[2] = static_cast<unsigned char>((x + y) * 3);
            pixel[3] = static_cast<unsigned char>(x % 4 == 0 ? 128 : 255);
        }
    }
    return image;
}

// An opaque image with smooth gradients, which JPG keeps close to the original.
Domain::Image smooth_image(const int width, const int height)
{
    Domain::Image image{Domain::PixelFormat::RGBA8, width, height};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned char* pixel{image.pixels.data() + (size_t(y) * width + x) * 4};
            pixel[0] = static_cast<unsigned char>(x * 255 / std::max(1, width - 1));
            pixel[1] = static_cast<unsigned char>(y * 255 / std::max(1, height - 1));
            pixel[2] = 100;
            pixel[3] = 255;
        }
    }
    return image;
}

DecodeResult decode(const std::string& data)
{
    return decode_image(data, DecodeLimits{});
}

uint32_t crc32(const std::string_view data)
{
    uint32_t crc{0xffffffffu};
    for (const char c : data) {
        crc ^= static_cast<unsigned char>(c);
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

void put_be32(std::string& data, const size_t offset, const uint32_t value)
{
    for (int i = 0; i < 4; ++i) {
        data[offset + i] = static_cast<char>((value >> (24 - 8 * i)) & 0xff);
    }
}

// A PNG of `encoded` with the size in its header changed, with a valid checksum.
std::string png_with_size(std::string png, const uint32_t width, const uint32_t height)
{
    // Signature (8), IHDR length (4), "IHDR" (4), width, height, ..., CRC of type and data.
    REQUIRE(png.substr(12, 4) == "IHDR");
    put_be32(png, 16, width);
    put_be32(png, 20, height);
    put_be32(png, 29, crc32(std::string_view{png}.substr(12, 17)));
    return png;
}

// A PNG chunk with its length and checksum.
std::string png_chunk(const std::string& type, const std::string& data)
{
    std::string chunk(4, '\0');
    put_be32(chunk, 0, uint32_t(data.size()));
    chunk += type + data;
    std::string crc(4, '\0');
    put_be32(crc, 0, crc32(std::string_view{chunk}.substr(4)));
    return chunk + crc;
}

std::string zlib_compress(const std::string& data)
{
    std::string out(mz_compressBound(mz_ulong(data.size())), '\0');
    mz_ulong size{mz_ulong(out.size())};
    REQUIRE(
        mz_compress(
            reinterpret_cast<unsigned char*>(out.data()),
            &size,
            reinterpret_cast<const unsigned char*>(data.data()),
            mz_ulong(data.size())
        )
        == MZ_OK
    );
    out.resize(size);
    return out;
}

const std::string PNG_SIGNATURE_BYTES{"\x89PNG\r\n\x1a\n", 8};

// The chunks of a PNG from its IHDR chunk (offset 8) up to and without its IEND chunk.
std::string png_chunks_before_end(const std::string& png)
{
    const size_t end{png.rfind("IEND")};
    REQUIRE(end != std::string::npos);
    return png.substr(8, end - 4 - 8);
}

// A JPG with the size in its frame header changed.
std::string jpg_with_size(std::string jpg, const uint16_t width, const uint16_t height)
{
    for (size_t i = 2; i + 9 < jpg.size(); ++i) {
        const auto marker{static_cast<unsigned char>(jpg[i + 1])};
        if (static_cast<unsigned char>(jpg[i]) == 0xff && (marker == 0xc0 || marker == 0xc2)) {
            jpg[i + 5] = static_cast<char>(height >> 8);
            jpg[i + 6] = static_cast<char>(height & 0xff);
            jpg[i + 7] = static_cast<char>(width >> 8);
            jpg[i + 8] = static_cast<char>(width & 0xff);
            return jpg;
        }
    }
    FAIL("The JPG has no frame header");
    return jpg;
}

} // namespace

TEST_CASE("PNG and QOI images survive encoding and decoding", "[ThumbnailCodec]")
{
    const Domain::Image image{test_image(37, 21)};
    for (const GCodeThumbnailsFormat format :
         {GCodeThumbnailsFormat::PNG, GCodeThumbnailsFormat::QOI})
    {
        const std::string encoded{encode_image(image, format)};
        CHECK(detect_image_format(encoded) == format);
        const DecodeResult decoded{decode(encoded)};
        INFO(decoded.error);
        REQUIRE(decoded.image);
        CHECK(decoded.image->width() == 37);
        CHECK(decoded.image->height() == 21);
        CHECK(decoded.image->format() == Domain::PixelFormat::RGBA8);
        CHECK(decoded.image->pixels == image.pixels);
    }
}

TEST_CASE("JPG images survive encoding and decoding", "[ThumbnailCodec]")
{
    const Domain::Image image{smooth_image(64, 48)};
    const std::string encoded{encode_image(image, GCodeThumbnailsFormat::JPG)};
    CHECK(detect_image_format(encoded) == GCodeThumbnailsFormat::JPG);
    const DecodeResult decoded{decode(encoded)};
    INFO(decoded.error);
    REQUIRE(decoded.image);
    CHECK(decoded.image->width() == 64);
    CHECK(decoded.image->height() == 48);
    int max_difference{0};
    for (size_t i = 0; i < image.pixels.size(); ++i) {
        max_difference = std::
            max(max_difference, std::abs(int(image.pixels[i]) - int(decoded.image->pixels[i])));
    }
    CHECK(max_difference <= 16);

    // The quality is passed to the encoder.
    CHECK(
        encode_image(image, GCodeThumbnailsFormat::JPG, 10).size()
        < encode_image(image, GCodeThumbnailsFormat::JPG, 100).size()
    );
}

TEST_CASE("A JPG of a tiny image is complete", "[ThumbnailCodec]")
{
    // The headers of a JPG of 1 x 1 pixels are larger than its pixels.
    const std::string encoded{encode_image(smooth_image(1, 1), GCodeThumbnailsFormat::JPG)};
    CHECK(encoded.size() > 100);
    const DecodeResult decoded{decode(encoded)};
    INFO(decoded.error);
    REQUIRE(decoded.image);
    CHECK(decoded.image->width() == 1);
}

TEST_CASE("Decoding rejects data that is not an image", "[ThumbnailCodec]")
{
    CHECK(decode("").error == "Unknown image format, expected PNG, JPG or QOI data.");
    CHECK_FALSE(decode("GIF89a.....").image);
    CHECK_FALSE(detect_image_format("not an image"));
    CHECK_THROWS(
        encode_image(Domain::Image{Domain::PixelFormat::RGB8, 2, 2}, GCodeThumbnailsFormat::PNG)
    );
}

TEST_CASE("Decoding rejects truncated and corrupt images", "[ThumbnailCodec]")
{
    const Domain::Image image{test_image(40, 30)};
    for (const GCodeThumbnailsFormat format :
         {GCodeThumbnailsFormat::PNG, GCodeThumbnailsFormat::JPG, GCodeThumbnailsFormat::QOI})
    {
        const std::string encoded{encode_image(image, format)};
        INFO("format " << int(format));
        // Every prefix is rejected, none is read beyond its end.
        for (size_t size = 0; size < encoded.size();
             size += std::max<size_t>(1, encoded.size() / 97))
        {
            INFO("size " << size);
            const DecodeResult decoded{decode(encoded.substr(0, size))};
            CHECK_FALSE(decoded.image);
            CHECK_FALSE(decoded.error.empty());
        }
        CHECK_FALSE(decode(encoded.substr(0, encoded.size() - 1)).image);

        // Changed bytes either decode to an image of the same size or fail, never crash.
        uint32_t seed{12345};
        for (int round = 0; round < 200; ++round) {
            std::string corrupt{encoded};
            for (int k = 0; k < 4; ++k) {
                seed = seed * 1103515245u + 12345u;
                const size_t at{8 + (seed >> 8) % (corrupt.size() - 8)};
                corrupt[at] =
                    static_cast<char>(corrupt[at] ^ static_cast<char>(1 + (seed >> 24) % 255));
            }
            const DecodeResult decoded{decode(corrupt)};
            if (decoded.image) {
                CHECK(
                    decoded.image->pixels.size()
                    == size_t(decoded.image->width()) * size_t(decoded.image->height()) * 4
                );
            } else {
                CHECK_FALSE(decoded.error.empty());
            }
        }
    }
}

TEST_CASE("QOI data must end with its end marker", "[ThumbnailCodec]")
{
    const std::string encoded{encode_image(test_image(8, 8), GCodeThumbnailsFormat::QOI)};
    CHECK_THAT(decode(encoded + "x").error, ContainsSubstring("end marker"));
    std::string no_marker{encoded};
    no_marker[no_marker.size() - 1] = 0;
    CHECK_FALSE(decode(no_marker).image);
}

TEST_CASE("Decoding checks the size before it allocates the pixels", "[ThumbnailCodec]")
{
    const std::string png{encode_image(test_image(4, 4), GCodeThumbnailsFormat::PNG)};
    const std::string jpg{encode_image(smooth_image(16, 16), GCodeThumbnailsFormat::JPG)};
    std::string qoi{encode_image(test_image(4, 4), GCodeThumbnailsFormat::QOI)};

    SECTION("a size over the limits")
    {
        CHECK_FALSE(decode(png_with_size(png, 100000, 100000)).image);
        CHECK_FALSE(decode(png_with_size(png, 9000, 1)).image);
        CHECK_THAT(
            decode(jpg_with_size(jpg, 60000, 60000)).error,
            ContainsSubstring("exceeds the limit")
        );
        CHECK_THAT(
            decode(jpg_with_size(jpg, 8193, 8)).error,
            ContainsSubstring("exceeds the limit")
        );
        put_be32(qoi, 4, 100000);
        put_be32(qoi, 8, 100000);
        CHECK_THAT(decode(qoi).error, ContainsSubstring("exceeds the limit"));
        // 8192 x 4096 pixels: each side is allowed, the number of pixels is not.
        put_be32(qoi, 4, 8192);
        put_be32(qoi, 8, 4096);
        CHECK_THAT(decode(qoi).error, ContainsSubstring("exceeds the limit"));
    }

    SECTION("the caller refuses the size")
    {
        std::array<uint32_t, 2> asked{};
        uint64_t decoder{0};
        DecodeLimits limits{
            .accept_size =
                [&asked, &decoder](const uint32_t w, const uint32_t h, const uint64_t decoder_bytes)
            {
                asked   = {w, h};
                decoder = decoder_bytes;
                return false;
            },
        };
        const DecodeResult result{decode_image(png, limits)};
        CHECK(result.stopped);
        CHECK_FALSE(result.image);
        CHECK(asked == std::array<uint32_t, 2>{4, 4});
        CHECK(decoder >= DECODER_HEADER_MEMORY);
        CHECK(decode_image(jpg, limits).stopped);
        CHECK(decoder >= DECODER_HEADER_MEMORY);
        // The QOI decoder needs no memory besides the pixels.
        CHECK(decode_image(qoi, limits).stopped);
        CHECK(decoder == 0);
    }

    SECTION("the caller stops the decoding")
    {
        const DecodeLimits limits{.should_stop = [] { return true; }};
        const std::string large_png{encode_image(test_image(64, 256), GCodeThumbnailsFormat::PNG)};
        const std::string large_jpg{
            encode_image(smooth_image(64, 256), GCodeThumbnailsFormat::JPG)
        };
        CHECK(decode_image(large_png, limits).stopped);
        CHECK(decode_image(large_jpg, limits).stopped);
    }
}

TEST_CASE("PNG metadata is skipped without being decompressed", "[ThumbnailCodec]")
{
    // Each zTXt chunk inflates to 8 MiB. Decompressed and kept, 300 of them need 2.4 GB; the
    // decoder may allocate at most DECODER_HEADER_MEMORY before it knows the size of the image,
    // and fails rather than allocate more.
    const std::string png{encode_image(test_image(4, 4), GCodeThumbnailsFormat::PNG)};
    const std::string zeros(size_t{8} << 20, '\0');
    const std::string ztxt{png_chunk("zTXt", std::string{"Comment\0\0", 9} + zlib_compress(zeros))};
    const std::string private_chunk{png_chunk("prVt", std::string(100000, 'x'))};
    const std::string itxt{
        png_chunk("iTXt", std::string{"Comment\0\1\0\0\0", 12} + zlib_compress(zeros))
    };
    const std::string ihdr{png.substr(8, 25)};
    std::string bomb{PNG_SIGNATURE_BYTES + ihdr};
    for (int i = 0; i < 300; ++i) {
        bomb += ztxt;
    }
    bomb += itxt + private_chunk + png.substr(8 + 25);
    REQUIRE(bomb.size() > 2'000'000);

    std::array<uint64_t, 1> charged{};
    const DecodeLimits limits{
        .accept_size = [&charged](const uint32_t, const uint32_t, const uint64_t decoder_bytes)
        {
            charged[0] = decoder_bytes;
            return true;
        },
    };
    const DecodeResult decoded{decode_image(bomb, limits)};
    INFO(decoded.error);
    REQUIRE(decoded.image);
    CHECK(decoded.image->pixels == test_image(4, 4).pixels);
    // What the decoder may still allocate for an image of 4 x 4 pixels.
    CHECK(charged[0] < DECODER_HEADER_MEMORY + 4096);
}

TEST_CASE("PNG with a wrong checksum or too much image data is an error", "[ThumbnailCodec]")
{
    const std::string png{encode_image(test_image(4, 4), GCodeThumbnailsFormat::PNG)};
    REQUIRE(decode(png).image);
    const std::string ihdr{png.substr(8, 25)};
    const std::string rest{png.substr(8 + 25)};

    SECTION("an ancillary chunk with a wrong checksum")
    {
        std::string text{png_chunk("tEXt", std::string{"Title\0test", 10})};
        REQUIRE(decode(PNG_SIGNATURE_BYTES + ihdr + text + rest).image);
        text[text.size() - 1] = static_cast<char>(text[text.size() - 1] ^ 1);
        const DecodeResult decoded{decode(PNG_SIGNATURE_BYTES + ihdr + text + rest)};
        CHECK_FALSE(decoded.image);
        CHECK_THAT(decoded.error, ContainsSubstring("CRC"));
    }
    SECTION("a skipped chunk after the image data with a wrong checksum")
    {
        std::string text{png_chunk("tEXt", std::string{"Title\0test", 10})};
        text[text.size() - 1] = static_cast<char>(text[text.size() - 1] ^ 1);
        CHECK_FALSE(
            decode(PNG_SIGNATURE_BYTES + png_chunks_before_end(png) + text + png_chunk("IEND", ""))
                .image
        );
    }
    SECTION("image data longer than the header declares")
    {
        // The header says 4 x 2 pixels, the data has 4 x 4.
        const DecodeResult decoded{decode(png_with_size(png, 4, 2))};
        CHECK_FALSE(decoded.image);
        CHECK_FALSE(decoded.error.empty());
    }
}

namespace {

// The PNG with `padding` appended to the zlib stream of its image data (one IDAT chunk), with
// valid checksums.
std::string png_with_padded_idat(const std::string& png, const std::string& padding)
{
    // Signature (8), IHDR (25), then the IDAT chunk: length, type, data, CRC.
    REQUIRE(png.substr(8 + 25 + 4, 4) == "IDAT");
    const uint32_t length{
        (uint32_t(static_cast<unsigned char>(png[33])) << 24)
        | (uint32_t(static_cast<unsigned char>(png[34])) << 16)
        | (uint32_t(static_cast<unsigned char>(png[35])) << 8)
        | uint32_t(static_cast<unsigned char>(png[36]))
    };
    const std::string data{png.substr(8 + 25 + 8, length)};
    return png.substr(0, 8 + 25)
        + png_chunk("IDAT", data + padding)
        + png.substr(8 + 25 + 8 + length + 4);
}

} // namespace

TEST_CASE("PNG ignores bytes after the compressed image data", "[ThumbnailCodec]")
{
    // The PNG specification (11.2.3): a decoder should ignore bytes after the zlib stream. libpng
    // reports them with a warning whose text the decoder recognizes; this test fails if libpng
    // changes it.
    const Domain::Image image{test_image(4, 4)};
    const std::string png{encode_image(image, GCodeThumbnailsFormat::PNG)};
    for (const std::string& padding :
         {std::string(1, '\0'), std::string{"padding"}, std::string(100, 'x')})
    {
        INFO("padding of " << padding.size() << " bytes");
        const DecodeResult decoded{decode(png_with_padded_idat(png, padding))};
        INFO(decoded.error);
        REQUIRE(decoded.image);
        CHECK(decoded.image->pixels == image.pixels);
    }

    SECTION("image data longer than the header declares stays an error, also padded")
    {
        const DecodeResult decoded{
            decode(png_with_size(png_with_padded_idat(png, "padding"), 4, 2))
        };
        CHECK_FALSE(decoded.image);
        CHECK_THAT(decoded.error, ContainsSubstring("Too much image data"));
    }
    SECTION("a wrong checksum of the padded image data stays an error")
    {
        std::string corrupt{png_with_padded_idat(png, "padding")};
        const size_t iend{corrupt.rfind("IEND")};
        // The last byte of the CRC of the IDAT chunk, right before the IEND chunk.
        corrupt[iend - 5] = static_cast<char>(corrupt[iend - 5] ^ 1);
        const DecodeResult decoded{decode(corrupt)};
        CHECK_FALSE(decoded.image);
        CHECK_THAT(decoded.error, ContainsSubstring("CRC"));
    }
}

TEST_CASE("PNG keeps the transparency of a palette", "[ThumbnailCodec]")
{
    // 2 x 1 pixels, 8-bit palette: red with alpha 7, opaque green.
    std::string ihdr(13, '\0');
    put_be32(ihdr, 0, 2);
    put_be32(ihdr, 4, 1);
    ihdr[8] = 8;
    ihdr[9] = 3;
    const std::string png{
        PNG_SIGNATURE_BYTES
        + png_chunk("IHDR", ihdr)
        + png_chunk("PLTE", std::string{"\xff\x00\x00\x00\xff\x00", 6})
        + png_chunk("tRNS", std::string{"\x07", 1})
        + png_chunk("IDAT", zlib_compress(std::string{"\x00\x00\x01", 3}))
        + png_chunk("IEND", "")
    };
    const DecodeResult decoded{decode(png)};
    INFO(decoded.error);
    REQUIRE(decoded.image);
    CHECK(decoded.image->pixels == std::vector<unsigned char>{255, 0, 0, 7, 0, 255, 0, 255});
}

TEST_CASE("An image the JPG encoder refuses is an error, not an exit", "[ThumbnailCodec]")
{
    // Wider than JPG allows (65500 pixels): libjpeg's default error handler exits the process.
    const std::vector<unsigned char> pixels(size_t{70000} * 4, 200);
    CHECK_THROWS_AS(
        encode_image(pixels.data(), 70000, 1, GCodeThumbnailsFormat::JPG),
        std::runtime_error
    );
    const auto compressed{compress_rgba_jpg(pixels.data(), 70000, 1)};
    REQUIRE(compressed);
    CHECK(compressed->data == nullptr);
    CHECK(compressed->size == 0);
    // The encoder still works.
    CHECK(decode(encode_image(smooth_image(16, 16), GCodeThumbnailsFormat::JPG)).image);
}

TEST_CASE("The memory bound of the encoders holds their result", "[ThumbnailCodec]")
{
    // Noise does not compress: the largest results.
    Domain::Image noise{Domain::PixelFormat::RGBA8, 300, 200};
    uint32_t seed{1};
    for (unsigned char& value : noise.pixels) {
        seed  = seed * 1103515245u + 12345u;
        value = static_cast<unsigned char>(seed >> 16);
    }
    for (const GCodeThumbnailsFormat format :
         {GCodeThumbnailsFormat::PNG, GCodeThumbnailsFormat::JPG, GCodeThumbnailsFormat::QOI})
    {
        INFO("format " << int(format));
        const std::string encoded{encode_image(noise, format, 100)};
        CHECK(encode_memory_bound(300, 200, format) >= 2 * encoded.size());
    }
}
