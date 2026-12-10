#include "libslic3r/GCode/Thumbnails.hpp"

#include <magic_enum/magic_enum.hpp>
#include <qoi.h>
// jpeglib.h needs the declarations of stdio.h.
#include <cstdio>
#include <jpeglib.h>
#include <jmorecfg.h>
#include <stdlib.h>
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/format.hpp>
#include <string>
#include <cstdint>
#include <csetjmp>
#include <cstdlib>
#include <limits>
#include <magic_enum/magic_enum.hpp>

#include "Slic3r/Domain/enum_bitmask.hpp"

#include "Slic3r/Biz/Algorithms/MiniZWrapper.hpp" // IWYU pragma: keep
#include "libslic3r/Point.hpp"
#include "miniz.h"

namespace Slic3r::GCodeThumbnails {

using namespace std::literals;
using Domain::GCodeThumbnailsFormat;

struct CompressedPNG : CompressedImageBuffer 
{
    ~CompressedPNG() override { if (data) mz_free(data); }
    std::string_view tag() const override { return "thumbnail"sv; }
};

struct CompressedJPG : CompressedImageBuffer
{
    ~CompressedJPG() override { free(data); }
    std::string_view tag() const override { return "thumbnail_JPG"sv; }
};

struct CompressedQOI : CompressedImageBuffer 
{
    ~CompressedQOI() override { free(data); }
    std::string_view tag() const override { return "thumbnail_QOI"sv; }
};

namespace {

// The JPG data of an image is written into a buffer of this size at most: JPG data larger than
// the pixels is an error instead of a growing buffer.
std::uint64_t jpg_capacity(const int width, const int height)
{
    return std::uint64_t(width) * std::uint64_t(height) * 4 + (64 << 10);
}

// The initial capacity of the PNG writer of miniz (tdefl_write_image_to_png_file_in_memory_ex()).
std::uint64_t png_capacity(const int width, const int height)
{
    return 57 + std::max<std::uint64_t>(64, (1 + std::uint64_t(width) * 4) * std::uint64_t(height));
}

// libjpeg reports errors through error_exit, which must not return (its default one exits the
// process): it jumps back with longjmp. The function that calls libjpeg between setjmp and the
// end of the encoding keeps no C++ objects with destructors alive, only plain data.
struct JpgEncodeError
{
    jpeg_error_mgr manager;
    std::jmp_buf jump;
    char message[JMSG_LENGTH_MAX]{};
};

[[noreturn]] void jpg_encode_error_exit(j_common_ptr info)
{
    JpgEncodeError& error{*reinterpret_cast<JpgEncodeError*>(info->err)};
    (*info->err->format_message)(info, error.message);
    std::longjmp(error.jump, 1);
}

void jpg_encode_output_message(j_common_ptr) {}

// A destination of a fixed size.
struct JpgDestination
{
    jpeg_destination_mgr manager;
    unsigned char* buffer{nullptr};
    std::size_t capacity{0};
};

void jpg_destination_init(j_compress_ptr info)
{
    JpgDestination& destination{*reinterpret_cast<JpgDestination*>(info->dest)};
    destination.manager.next_output_byte = destination.buffer;
    destination.manager.free_in_buffer   = destination.capacity;
}

[[noreturn]] boolean jpg_destination_full(j_compress_ptr info)
{
    JpgEncodeError& error{*reinterpret_cast<JpgEncodeError*>(info->err)};
    std::snprintf(error.message, sizeof(error.message), "The JPG data is larger than the pixels");
    std::longjmp(error.jump, 1);
}

void jpg_destination_term(j_compress_ptr) {}

// Encodes the pixels into the destination: the size of the data, 0 on an error.
std::size_t jpg_encode(
    jpeg_compress_struct& info,
    JpgEncodeError& error,
    JpgDestination& destination,
    const unsigned char* rgba,
    const int width,
    const int height,
    const int quality
)
{
    if (setjmp(error.jump) != 0) {
        return 0;
    }
    jpeg_create_compress(&info);
    info.dest             = &destination.manager;
    info.image_width      = JDIMENSION(width);
    info.image_height     = JDIMENSION(height);
    info.input_components = 4;
    info.in_color_space   = JCS_EXT_RGBA;
    jpeg_set_defaults(&info);
    jpeg_set_quality(&info, quality, TRUE);
    jpeg_start_compress(&info, TRUE);
    const std::size_t row_size{std::size_t(width) * 4};
    while (info.next_scanline < info.image_height) {
        // libjpeg does not change the input rows.
        JSAMPROW row{const_cast<unsigned char*>(rgba + std::size_t(info.next_scanline) * row_size)};
        jpeg_write_scanlines(&info, &row, 1);
    }
    jpeg_finish_compress(&info);
    return destination.capacity - destination.manager.free_in_buffer;
}

} // namespace

std::unique_ptr<CompressedImageBuffer>
compress_rgba_png(const unsigned char* rgba, const int width, const int height)
{
    auto out = std::make_unique<CompressedPNG>();
    if (rgba == nullptr || width <= 0 || height <= 0) {
        return out;
    }
    out->data = tdefl_write_image_to_png_file_in_memory_ex(
        rgba,
        width,
        height,
        4,
        &out->size,
        MZ_DEFAULT_LEVEL,
        false
    );
    if (out->data == nullptr) {
        out->size = 0;
    }
    return out;
}

std::unique_ptr<CompressedImageBuffer>
compress_rgba_jpg(const unsigned char* rgba, const int width, const int height, const int quality)
{
    auto out = std::make_unique<CompressedJPG>();
    if (rgba == nullptr || width <= 0 || height <= 0) {
        return out;
    }
    const std::uint64_t capacity{jpg_capacity(width, height)};
    if (capacity > std::numeric_limits<std::size_t>::max()) {
        return out;
    }
    JpgDestination destination{};
    destination.buffer = static_cast<unsigned char*>(malloc(std::size_t(capacity)));
    if (destination.buffer == nullptr) {
        return out;
    }
    destination.capacity                    = std::size_t(capacity);
    destination.manager.init_destination    = &jpg_destination_init;
    destination.manager.empty_output_buffer = &jpg_destination_full;
    destination.manager.term_destination    = &jpg_destination_term;

    jpeg_compress_struct info{};
    JpgEncodeError error{};
    info.err                     = jpeg_std_error(&error.manager);
    error.manager.error_exit     = &jpg_encode_error_exit;
    error.manager.output_message = &jpg_encode_output_message;
    const std::size_t size{jpg_encode(info, error, destination, rgba, width, height, quality)};
    // Also a compressor that could not be created (jpeg_destroy_compress() accepts it).
    jpeg_destroy_compress(&info);
    if (size == 0) {
        free(destination.buffer);
        return out;
    }
    // Shrinking keeps the data if it fails.
    void* shrunk{realloc(destination.buffer, size)};
    out->data = shrunk != nullptr ? shrunk : destination.buffer;
    out->size = size;
    return out;
}

std::unique_ptr<CompressedImageBuffer>
compress_rgba_qoi(const unsigned char* rgba, const int width, const int height)
{
    auto out = std::make_unique<CompressedQOI>();
    if (rgba == nullptr || width <= 0 || height <= 0) {
        return out;
    }
    qoi_desc desc;
    desc.width      = unsigned(width);
    desc.height     = unsigned(height);
    desc.channels   = 4;
    desc.colorspace = QOI_SRGB;
    int size{0};
    out->data = qoi_encode(rgba, &desc, &size);
    out->size = out->data != nullptr && size > 0 ? std::size_t(size) : 0;
    return out;
}

std::uint64_t compress_rgba_memory_bound(
    const int width,
    const int height,
    const Domain::GCodeThumbnailsFormat format
)
{
    if (width <= 0 || height <= 0) {
        return 0;
    }
    const std::uint64_t pixels{std::uint64_t(width) * std::uint64_t(height)};
    switch (format) {
    case Domain::GCodeThumbnailsFormat::JPG:
        // The buffer of the data and a copy of the data; the buffers of libjpeg are a few rows.
        return 2 * jpg_capacity(width, height) + (1 << 20) + std::uint64_t(width) * 256;
    case Domain::GCodeThumbnailsFormat::QOI:
        // The data (qoi_encode() allocates its worst case) and a copy of it.
        return 2 * (pixels * 5 + 22);
    case Domain::GCodeThumbnailsFormat::PNG:
    default:
        // miniz doubles its buffer with realloc when the data exceeds the pixels, then a copy of
        // the data.
        return 4 * png_capacity(width, height) + sizeof(tdefl_compressor) + (64 << 10);
    }
}

std::unique_ptr<CompressedImageBuffer> compress_thumbnail_png(const Domain::Image& thumbnail)
{
    return compress_rgba_png(thumbnail.pixels.data(), thumbnail.width(), thumbnail.height());
}

std::unique_ptr<CompressedImageBuffer>
compress_thumbnail_jpg(const Domain::Image& thumbnail, const int quality)
{
    return compress_rgba_jpg(
        thumbnail.pixels.data(),
        thumbnail.width(),
        thumbnail.height(),
        quality
    );
}

std::unique_ptr<CompressedImageBuffer> compress_thumbnail_qoi(const Domain::Image& thumbnail)
{
    return compress_rgba_qoi(thumbnail.pixels.data(), thumbnail.width(), thumbnail.height());
}

std::unique_ptr<CompressedImageBuffer> compress_thumbnail(
    const Domain::Image& thumbnail,
    Domain::GCodeThumbnailsFormat format
)
{
    switch (format) {
    case Domain::GCodeThumbnailsFormat::PNG:
    default:
        return compress_thumbnail_png(thumbnail);
    case Domain::GCodeThumbnailsFormat::JPG:
        return compress_thumbnail_jpg(thumbnail);
    case Domain::GCodeThumbnailsFormat::QOI:
        return compress_thumbnail_qoi(thumbnail);
    }
}

tl::expected<RequestParsingResult, ThumbnailErrors> parse_request(
    const std::string& request,
    const std::string_view default_extension
)
{
    if (request.empty())
        return RequestParsingResult{};

    std::istringstream is(request);
    std::string point_str;

    ThumbnailErrors errors;

    RequestParsingResult result;
    while (std::getline(is, point_str, ',')) {
        Domain::Size size;
        std::istringstream iss(point_str);
        std::string coord_str;

        if (!std::getline(iss, coord_str, 'x') || coord_str.empty()) {
            errors = Domain::enum_bitmask(errors | ThumbnailError::InvalidVal);
            continue;
        }
        std::istringstream(coord_str) >> size.width;

        if (!std::getline(iss, coord_str, '/') || coord_str.empty()) {
            errors = Domain::enum_bitmask(errors | ThumbnailError::InvalidVal);
            continue;
        }
        std::istringstream(coord_str) >> size.height;

        if (0 >= size.width || size.width >= 1000 || 0 >= size.height || size.height >= 1000) {
            errors = Domain::enum_bitmask(errors | ThumbnailError::OutOfRange);
        }
        std::string ext_str;
        std::getline(iss, ext_str);

        if (ext_str.empty()) {
            ext_str = default_extension;
        }

        boost::to_upper(ext_str);
        auto format{magic_enum::enum_cast<Domain::GCodeThumbnailsFormat>(ext_str)};

        if (!format) {
            format = Domain::GCodeThumbnailsFormat::PNG;
            errors = Domain::enum_bitmask(errors | ThumbnailError::InvalidExt);
        }

        result.sizes.push_back(size);
        result.formats.push_back(*format);
    }

    if (errors != Domain::enum_bitmask<ThumbnailError>()) {
        return tl::unexpected{errors};
    }
    return result;
}

} // namespace Slic3r::GCodeThumbnails
