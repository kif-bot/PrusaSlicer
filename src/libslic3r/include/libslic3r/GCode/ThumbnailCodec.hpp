#pragma once

#include "Slic3r/Domain/ConfigCommon.hpp"
#include "Slic3r/Domain/Image.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Slic3r::GCodeThumbnails {

// The most memory a decoder of decode_image() allocates before the size of the image is known.
inline constexpr std::uint64_t DECODER_HEADER_MEMORY{std::uint64_t{1} << 20};

/**
 * @brief Limits of decode_image(), checked before the pixels are allocated.
 */
struct DecodeLimits
{
    // The largest width and height.
    std::uint32_t max_side{8192};
    // The largest number of pixels.
    std::uint64_t max_pixels{std::uint64_t{1} << 24};
    // Called with the size of the image and the most memory the decoder allocates for its own
    // buffers (besides the pixels, DECODER_HEADER_MEMORY included) before either is allocated;
    // false refuses the image. The decoder fails rather than allocate more.
    std::function<bool(std::uint32_t width, std::uint32_t height, std::uint64_t decoder_bytes)>
        accept_size;
    // Polled while the image is decoded; true stops the decoding.
    std::function<bool()> should_stop;
};

/**
 * @brief The result of decode_image().
 */
struct DecodeResult
{
    // RGBA8, the first row is the top of the image; set on success only.
    std::optional<Domain::Image> image;
    // Why the data could not be decoded, empty if it was stopped.
    std::string error;
    // True if DecodeLimits::accept_size refused the size or DecodeLimits::should_stop stopped it.
    bool stopped{false};
};

/**
 * @brief The format of encoded image data from its signature: PNG, JPG (JFIF/EXIF) or QOI.
 */
std::optional<Domain::GCodeThumbnailsFormat> detect_image_format(std::string_view data);

/**
 * @brief Decodes a PNG, JPG (baseline or progressive) or QOI image into RGBA8 pixels.
 *
 * The data is read from the buffer only, with its bounds checked. The size limits are checked
 * before the pixels are allocated. Truncated or corrupt data (also data that the decoders could
 * otherwise recover from with a warning, and a wrong checksum of any PNG chunk) is an error,
 * except bytes after the end of the compressed image data of a PNG, which the PNG specification
 * says to ignore. The metadata of a PNG (its ancillary chunks except the transparency) is skipped
 * without being decompressed. The result does not depend on the platform: no gamma or color
 * management is applied, 16-bit channels are reduced to 8 bits, and JPG uses the exact integer
 * DCT.
 */
DecodeResult decode_image(std::string_view data, const DecodeLimits& limits);

/**
 * @brief Encodes RGBA8 pixels (`width` x `height`, rows of `width` * 4 bytes, the first row at the
 * top) with the encoders of the G-code thumbnails.
 *
 * @param jpg_quality JPG quality 1..100, ignored by the other formats.
 * @throw std::runtime_error if the image cannot be encoded.
 */
std::string encode_image(
    const unsigned char* rgba,
    std::uint32_t width,
    std::uint32_t height,
    Domain::GCodeThumbnailsFormat format,
    int jpg_quality = 85
);

/**
 * @brief Encodes an RGBA8 image, see the function above.
 */
std::string encode_image(
    const Domain::Image& image,
    Domain::GCodeThumbnailsFormat format,
    int jpg_quality = 85
);

/**
 * @brief The most memory encode_image() allocates at a time for an image of this size, the
 * returned data included.
 */
std::uint64_t encode_memory_bound(
    std::uint32_t width,
    std::uint32_t height,
    Domain::GCodeThumbnailsFormat format
);

} // namespace Slic3r::GCodeThumbnails
