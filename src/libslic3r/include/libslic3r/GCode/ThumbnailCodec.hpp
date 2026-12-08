#pragma once

#include "Slic3r/Domain/ConfigCommon.hpp"
#include "Slic3r/Domain/Image.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Slic3r::GCodeThumbnails {

/**
 * @brief Limits of decode_image(), checked before the pixels are allocated.
 */
struct DecodeLimits
{
    // The largest width and height.
    std::uint32_t max_side{8192};
    // The largest number of pixels.
    std::uint64_t max_pixels{std::uint64_t{1} << 24};
    // Called with the size of the image before its pixels are allocated; false refuses it.
    std::function<bool(std::uint32_t width, std::uint32_t height)> accept_size;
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
 * otherwise recover from with a warning) is an error. The result does not depend on the platform:
 * no gamma or color management is applied, 16-bit channels are reduced to 8 bits, and JPG uses
 * the exact integer DCT.
 */
DecodeResult decode_image(std::string_view data, const DecodeLimits& limits);

/**
 * @brief Encodes an RGBA8 image with the encoders of the G-code thumbnails.
 *
 * @param jpg_quality JPG quality 1..100, ignored by the other formats.
 * @throw std::runtime_error if the image cannot be encoded.
 */
std::string
encode_image(const Domain::Image& image, Domain::GCodeThumbnailsFormat format, int jpg_quality = 85);

} // namespace Slic3r::GCodeThumbnails
