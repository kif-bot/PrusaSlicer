#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <libslic3r/GCode/ThumbnailCodec.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>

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
    for (const GCodeThumbnailsFormat format : {GCodeThumbnailsFormat::PNG, GCodeThumbnailsFormat::QOI}) {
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
        max_difference =
            std::max(max_difference, std::abs(int(image.pixels[i]) - int(decoded.image->pixels[i])));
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
    // The headers of a JPG of 1 x 1 pixels are larger than its pixels: the encoder moves the
    // output into a buffer of its own, which was read out of bounds and leaked.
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
    CHECK_THROWS(encode_image(Domain::Image{Domain::PixelFormat::RGB8, 2, 2}, GCodeThumbnailsFormat::PNG));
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
        for (size_t size = 0; size < encoded.size(); size += std::max<size_t>(1, encoded.size() / 97)) {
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
                corrupt[at] = static_cast<char>(corrupt[at] ^ static_cast<char>(1 + (seed >> 24) % 255));
            }
            const DecodeResult decoded{decode(corrupt)};
            if (decoded.image) {
                CHECK(decoded.image->pixels.size()
                      == size_t(decoded.image->width()) * size_t(decoded.image->height()) * 4);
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
        CHECK_THAT(decode(jpg_with_size(jpg, 60000, 60000)).error, ContainsSubstring("exceeds the limit"));
        CHECK_THAT(decode(jpg_with_size(jpg, 8193, 8)).error, ContainsSubstring("exceeds the limit"));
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
        DecodeLimits limits{
            .accept_size = [&asked](const uint32_t w, const uint32_t h)
            {
                asked = {w, h};
                return false;
            },
        };
        const DecodeResult result{decode_image(png, limits)};
        CHECK(result.stopped);
        CHECK_FALSE(result.image);
        CHECK(asked == std::array<uint32_t, 2>{4, 4});
        CHECK(decode_image(jpg, limits).stopped);
        CHECK(decode_image(qoi, limits).stopped);
    }

    SECTION("the caller stops the decoding")
    {
        const DecodeLimits limits{.should_stop = [] { return true; }};
        const std::string large_png{encode_image(test_image(64, 256), GCodeThumbnailsFormat::PNG)};
        const std::string large_jpg{encode_image(smooth_image(64, 256), GCodeThumbnailsFormat::JPG)};
        CHECK(decode_image(large_png, limits).stopped);
        CHECK(decode_image(large_jpg, limits).stopped);
    }
}
