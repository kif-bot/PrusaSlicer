#include "libslic3r/GCode/ThumbnailCodec.hpp"

#include "libslic3r/GCode/Thumbnails.hpp"

#include <png.h>
// jpeglib.h needs the declarations of stdio.h.
#include <cstdio>
#include <jpeglib.h>

#include <algorithm>
#include <array>
#include <csetjmp>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace Slic3r::GCodeThumbnails {

namespace {

using Domain::GCodeThumbnailsFormat;

// Rows decoded between two polls of DecodeLimits::should_stop.
constexpr std::uint32_t POLL_ROWS{32};
// The PNG decoder keeps a few rows of at most 8 bytes per pixel (16-bit RGBA before the
// transformations).
constexpr std::uint64_t PNG_ROW_MEMORY{4 * 8};
// The JPG decoder keeps a few rows of each component for the upsampling and the color conversion.
constexpr std::uint64_t JPG_ROW_MEMORY{512};
// The PNG decoder keeps at most this many ancillary chunks (they are all skipped anyway).
constexpr png_uint_32 PNG_CHUNK_CACHE{32};
// A progressive JPG with more scans is refused: each scan decodes the whole image again.
constexpr int JPG_MAX_SCANS{500};

constexpr std::array<unsigned char, 8> PNG_SIGNATURE{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
constexpr std::array<unsigned char, 4> QOI_MAGIC{'q', 'o', 'i', 'f'};
constexpr std::array<unsigned char, 8> QOI_END{0, 0, 0, 0, 0, 0, 0, 1};
constexpr std::size_t QOI_HEADER_SIZE{14};

bool starts_with(const std::string_view data, const unsigned char* prefix, const std::size_t size)
{
    return data.size() >= size && std::memcmp(data.data(), prefix, size) == 0;
}

// Never throws, so it can be called from the callbacks of the C decoders.
bool should_stop(const DecodeLimits& limits) noexcept
{
    try {
        return limits.should_stop && limits.should_stop();
    } catch (...) {
        return true;
    }
}

// The size check before the pixels are allocated: the error, or empty with `stopped` set if the
// caller refused the size, or nothing if the size is accepted.
std::optional<DecodeResult> check_size(
    const std::uint64_t width,
    const std::uint64_t height,
    const std::uint64_t decoder_bytes,
    const DecodeLimits& limits
)
{
    if (width == 0 || height == 0) {
        return DecodeResult{.error = "The image has no pixels."};
    }
    if (width > limits.max_side || height > limits.max_side || width * height > limits.max_pixels) {
        return DecodeResult{
            .error = "The image of "
                + std::to_string(width)
                + " x "
                + std::to_string(height)
                + " pixels exceeds the limit of "
                + std::to_string(limits.max_side)
                + " pixels per side and "
                + std::to_string(limits.max_pixels)
                + " pixels.",
        };
    }
    try {
        if (limits.accept_size
            && !limits.accept_size(std::uint32_t(width), std::uint32_t(height), decoder_bytes))
        {
            return DecodeResult{.stopped = true};
        }
    } catch (...) {
        return DecodeResult{.stopped = true};
    }
    return std::nullopt;
}

DecodeResult stopped()
{
    return DecodeResult{.stopped = true};
}

// ---- PNG --------------------------------------------------------------------------------------
//
// libpng reports errors with longjmp. The functions that call libpng between setjmp and the end
// of the decoding keep no C++ objects with destructors alive, only plain data. All memory of
// libpng comes from png_allocate(), which refuses to exceed the budget of the decoder.

struct PngState
{
    const unsigned char* data{nullptr};
    std::size_t size{0};
    std::size_t position{0};
    std::uint64_t memory_used{0};
    std::uint64_t memory_limit{DECODER_HEADER_MEMORY};
    char error[256]{};
    // The first warning: corrupt data that libpng would recover from, an error here.
    char warning[256]{};
};

// Each block of png_allocate() starts with its size.
constexpr std::size_t PNG_BLOCK_HEADER{
    alignof(std::max_align_t) > sizeof(std::uint64_t) ?
        alignof(std::max_align_t) :
        sizeof(std::uint64_t)
};

png_voidp png_allocate(png_structp png, const png_alloc_size_t size)
{
    PngState& state{*static_cast<PngState*>(png_get_mem_ptr(png))};
    if (size > state.memory_limit - std::min(state.memory_limit, state.memory_used)) {
        return nullptr;
    }
    auto* block{static_cast<unsigned char*>(std::malloc(PNG_BLOCK_HEADER + size))};
    if (block == nullptr) {
        return nullptr;
    }
    const std::uint64_t block_size{size};
    std::memcpy(block, &block_size, sizeof(block_size));
    state.memory_used += size;
    return block + PNG_BLOCK_HEADER;
}

void png_deallocate(png_structp png, const png_voidp pointer)
{
    if (pointer == nullptr) {
        return;
    }
    PngState& state{*static_cast<PngState*>(png_get_mem_ptr(png))};
    auto* block{static_cast<unsigned char*>(pointer) - PNG_BLOCK_HEADER};
    std::uint64_t block_size{0};
    std::memcpy(&block_size, block, sizeof(block_size));
    state.memory_used -= std::min(state.memory_used, block_size);
    std::free(block);
}

void png_read_data(png_structp png, png_bytep out, const png_size_t length)
{
    PngState& state{*static_cast<PngState*>(png_get_io_ptr(png))};
    if (length > state.size - state.position) {
        png_error(png, "The PNG data is truncated");
    }
    std::memcpy(out, state.data + state.position, length);
    state.position += length;
}

void png_on_error(png_structp png, png_const_charp message)
{
    PngState& state{*static_cast<PngState*>(png_get_error_ptr(png))};
    std::snprintf(state.error, sizeof(state.error), "%s", message != nullptr ? message : "");
    png_longjmp(png, 1);
}

// The one warning that is not an error: bytes after the end of the zlib stream of the image data.
// The PNG specification (11.2.3) says that a decoder should ignore them. libpng reports them as
// a benign error with this text, both while the last row is read and at the end of the data, so
// the text is the only signal; "Too much image data" (image data longer than the header
// declares) is another message and stays an error. A test pins the text to libpng.
constexpr std::string_view PNG_TRAILING_ZLIB_DATA{"IDAT: Extra compressed data"};

void png_on_warning(png_structp png, png_const_charp message)
{
    PngState& state{*static_cast<PngState*>(png_get_error_ptr(png))};
    if (message != nullptr && std::string_view{message} == PNG_TRAILING_ZLIB_DATA) {
        return;
    }
    if (state.warning[0] == '\0') {
        std::snprintf(
            state.warning,
            sizeof(state.warning),
            "%s",
            message != nullptr && message[0] != '\0' ? message : "warning"
        );
    }
}

struct PngHeader
{
    png_uint_32 width{0};
    png_uint_32 height{0};
    int passes{1};
};

// Reads the header and sets up the transformations to RGBA8. False on an error.
bool png_read_header(png_structp png, png_infop info, PngHeader& header, const DecodeLimits& limits)
{
    if (setjmp(png_jmpbuf(png)) != 0) {
        return false;
    }
    png_set_user_limits(png, limits.max_side, limits.max_side);
    png_set_chunk_malloc_max(png, 8 << 20);
    png_set_chunk_cache_max(png, PNG_CHUNK_CACHE);
    // The metadata is skipped (not decompressed nor stored), only the transparency is used.
    png_set_keep_unknown_chunks(png, PNG_HANDLE_CHUNK_NEVER, nullptr, -1);
    static constexpr png_byte TRNS[]{'t', 'R', 'N', 'S', '\0'};
    png_set_keep_unknown_chunks(png, PNG_HANDLE_CHUNK_AS_DEFAULT, TRNS, 1);
    // Every wrong checksum is an error. The errors libpng could ignore come as warnings, which
    // are errors too except PNG_TRAILING_ZLIB_DATA (see png_on_warning()).
    png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_set_benign_errors(png, 1);
    png_read_info(png, info);
    const int color_type{png_get_color_type(png, info)};
    const int bit_depth{png_get_bit_depth(png, info)};
    if (color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_palette_to_rgb(png);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    const bool transparency{png_get_valid(png, info, PNG_INFO_tRNS) != 0};
    if (transparency) {
        png_set_tRNS_to_alpha(png);
    }
    if (bit_depth == 16) {
        png_set_strip_16(png);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    if ((color_type & PNG_COLOR_MASK_ALPHA) == 0 && !transparency) {
        png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    }
    header.passes = png_set_interlace_handling(png);
    png_read_update_info(png, info);
    header.width  = png_get_image_width(png, info);
    header.height = png_get_image_height(png, info);
    if (png_get_rowbytes(png, info) != png_size_t(header.width) * 4) {
        png_error(png, "Unsupported PNG pixel format");
    }
    return true;
}

enum class RowsResult
{
    Done,
    Error,
    Stopped,
};

// Reads all rows (of all passes of an interlaced image) into the pixels.
RowsResult png_read_rows(
    png_structp png,
    unsigned char* pixels,
    const PngHeader& header,
    const DecodeLimits& limits
)
{
    if (setjmp(png_jmpbuf(png)) != 0) {
        return RowsResult::Error;
    }
    for (int pass = 0; pass < header.passes; ++pass) {
        for (png_uint_32 y = 0; y < header.height; ++y) {
            if (y % POLL_ROWS == 0 && should_stop(limits)) {
                return RowsResult::Stopped;
            }
            png_read_row(png, pixels + std::size_t(y) * header.width * 4, nullptr);
        }
    }
    // The rest of the data up to the end chunk, with its checksums: a truncated file is an error
    // also when its pixels are complete.
    png_read_end(png, nullptr);
    return RowsResult::Done;
}

DecodeResult decode_png(const std::string_view data, const DecodeLimits& limits)
{
    PngState state{
        .data = reinterpret_cast<const unsigned char*>(data.data()),
        .size = data.size(),
    };
    png_structp png{png_create_read_struct_2(
        PNG_LIBPNG_VER_STRING,
        &state,
        &png_on_error,
        &png_on_warning,
        &state,
        &png_allocate,
        &png_deallocate
    )};
    if (png == nullptr) {
        return DecodeResult{.error = "The PNG decoder could not be created."};
    }
    png_infop info{png_create_info_struct(png)};

    // Destroys the decoder however this function ends (libpng never jumps out of it).
    struct Guard
    {
        png_structp* png;
        png_infop* info;

        ~Guard()
        {
            png_destroy_read_struct(png, info, nullptr);
        }
    } guard{&png, &info};

    if (info == nullptr) {
        return DecodeResult{.error = "The PNG decoder could not be created."};
    }
    png_set_read_fn(png, &state, &png_read_data);

    const auto invalid = [&state]
    {
        return DecodeResult{
            .error = std::string{"Invalid PNG data: "}
                + (state.error[0] != '\0' ? state.error : state.warning),
        };
    };
    PngHeader header;
    if (!png_read_header(png, info, header, limits) || state.warning[0] != '\0') {
        return invalid();
    }
    // The rows of the decoder besides what it already holds.
    const std::uint64_t decoder_bytes{
        DECODER_HEADER_MEMORY + PNG_ROW_MEMORY * (std::uint64_t(header.width) + 8)
    };
    if (std::optional<DecodeResult>
            refused{check_size(header.width, header.height, decoder_bytes, limits)})
    {
        return std::move(*refused);
    }
    state.memory_limit = decoder_bytes;
    Domain::Image image{Domain::PixelFormat::RGBA8, int(header.width), int(header.height)};
    switch (png_read_rows(png, image.pixels.data(), header, limits)) {
    case RowsResult::Error:
        return invalid();
    case RowsResult::Stopped:
        return stopped();
    case RowsResult::Done:
        break;
    }
    if (state.warning[0] != '\0') {
        return invalid();
    }
    return DecodeResult{.image = std::move(image)};
}

// ---- JPG --------------------------------------------------------------------------------------
//
// libjpeg reports errors through error_exit, which must not return: it jumps back with longjmp.
// The functions that call libjpeg between setjmp and the end of the decoding keep no C++ objects
// with destructors alive, only plain data.

struct JpgError
{
    jpeg_error_mgr manager;
    std::jmp_buf jump;
    const DecodeLimits* limits{nullptr};
    bool stopped{false};
    char message[JMSG_LENGTH_MAX]{};
};

[[noreturn]] void jpg_error_exit(j_common_ptr info)
{
    JpgError& error{*reinterpret_cast<JpgError*>(info->err)};
    (*info->err->format_message)(info, error.message);
    std::longjmp(error.jump, 1);
}

// Warnings are corrupt data the decoder would recover from: they are errors here.
void jpg_emit_message(j_common_ptr info, const int level)
{
    if (level < 0) {
        jpg_error_exit(info);
    }
}

void jpg_output_message(j_common_ptr) {}

void jpg_progress(j_common_ptr info)
{
    JpgError& error{*reinterpret_cast<JpgError*>(info->err)};
    const auto* decompress{reinterpret_cast<j_decompress_ptr>(info)};
    if (should_stop(*error.limits)) {
        error.stopped = true;
        std::longjmp(error.jump, 1);
    }
    if (decompress->input_scan_number > JPG_MAX_SCANS) {
        std::snprintf(
            error.message,
            sizeof(error.message),
            "The JPG data has more than %d scans",
            JPG_MAX_SCANS
        );
        std::longjmp(error.jump, 1);
    }
}

bool jpg_create(jpeg_decompress_struct& info, JpgError& error)
{
    if (setjmp(error.jump) != 0) {
        return false;
    }
    jpeg_create_decompress(&info);
    return true;
}

bool jpg_read_header(jpeg_decompress_struct& info, JpgError& error, const std::string_view data)
{
    if (setjmp(error.jump) != 0) {
        return false;
    }
    jpeg_mem_src(
        &info,
        reinterpret_cast<const unsigned char*>(data.data()),
        static_cast<unsigned long>(data.size())
    );
    jpeg_read_header(&info, TRUE);
    info.out_color_space     = JCS_EXT_RGBA;
    info.dct_method          = JDCT_ISLOW;
    info.do_fancy_upsampling = TRUE;
    return true;
}

RowsResult jpg_read_rows(jpeg_decompress_struct& info, JpgError& error, unsigned char* pixels)
{
    if (setjmp(error.jump) != 0) {
        return error.stopped ? RowsResult::Stopped : RowsResult::Error;
    }
    jpeg_start_decompress(&info);
    if (info.output_components != 4) {
        std::snprintf(error.message, sizeof(error.message), "Unsupported JPG pixel format");
        return RowsResult::Error;
    }
    const std::size_t row_size{std::size_t(info.output_width) * 4};
    while (info.output_scanline < info.output_height) {
        if (info.output_scanline % POLL_ROWS == 0 && should_stop(*error.limits)) {
            return RowsResult::Stopped;
        }
        JSAMPROW row{pixels + std::size_t(info.output_scanline) * row_size};
        if (jpeg_read_scanlines(&info, &row, 1) != 1) {
            std::snprintf(error.message, sizeof(error.message), "The JPG data is truncated");
            return RowsResult::Error;
        }
    }
    // Reads up to the end marker: a missing one is a warning of libjpeg, an error here.
    jpeg_finish_decompress(&info);
    return RowsResult::Done;
}

// The memory of the decoder after the header: a few rows, and the coefficients of the whole image
// if it has several scans (a progressive image).
std::uint64_t jpg_decoder_memory(jpeg_decompress_struct& info)
{
    std::uint64_t bytes{
        DECODER_HEADER_MEMORY
        + JPG_ROW_MEMORY
            * std::uint64_t(info.image_width)
            * std::uint64_t(std::max(info.num_components, 1))
    };
    if (jpeg_has_multiple_scans(&info)) {
        for (int i = 0; i < info.num_components; ++i) {
            const jpeg_component_info& component{info.comp_info[i]};
            const auto round_up = [](const std::uint64_t value, const std::uint64_t step)
            { return step == 0 ? value : (value + step - 1) / step * step; };
            bytes += round_up(component.width_in_blocks, component.h_samp_factor)
                * round_up(component.height_in_blocks, component.v_samp_factor)
                * sizeof(JBLOCK);
        }
    }
    return bytes;
}

DecodeResult decode_jpg(const std::string_view data, const DecodeLimits& limits)
{
    jpeg_decompress_struct info{};
    JpgError error{};
    error.limits                 = &limits;
    info.err                     = jpeg_std_error(&error.manager);
    error.manager.error_exit     = &jpg_error_exit;
    error.manager.emit_message   = &jpg_emit_message;
    error.manager.output_message = &jpg_output_message;
    jpeg_progress_mgr progress{};
    progress.progress_monitor = &jpg_progress;

    // Destroys the decoder however this function ends (libjpeg never jumps out of it, and
    // jpeg_destroy_decompress() accepts a decoder that could not be created).
    struct Guard
    {
        jpeg_decompress_struct* info;

        ~Guard()
        {
            jpeg_destroy_decompress(info);
        }
    } guard{&info};

    if (!jpg_create(info, error)) {
        return DecodeResult{
            .error = std::string{"The JPG decoder could not be created: "} + error.message
        };
    }
    info.progress = &progress;
    // libjpeg checks the limit when it allocates the coefficients of a progressive image.
    info.mem->max_memory_to_use = long(DECODER_HEADER_MEMORY);

    if (!jpg_read_header(info, error, data)) {
        return DecodeResult{.error = std::string{"Invalid JPG data: "} + error.message};
    }
    const std::uint64_t decoder_bytes{jpg_decoder_memory(info)};
    if (std::optional<DecodeResult>
            refused{check_size(info.image_width, info.image_height, decoder_bytes, limits)})
    {
        return std::move(*refused);
    }
    info.mem->max_memory_to_use =
        long(std::min<std::uint64_t>(decoder_bytes, std::numeric_limits<long>::max()));
    Domain::Image image{Domain::PixelFormat::RGBA8, int(info.image_width), int(info.image_height)};
    switch (jpg_read_rows(info, error, image.pixels.data())) {
    case RowsResult::Error:
        return DecodeResult{.error = std::string{"Invalid JPG data: "} + error.message};
    case RowsResult::Stopped:
        return stopped();
    case RowsResult::Done:
        break;
    }
    if (info.output_width != info.image_width || info.output_height != info.image_height) {
        return DecodeResult{.error = "Invalid JPG data: unexpected output size"};
    }
    return DecodeResult{.image = std::move(image)};
}

// ---- QOI --------------------------------------------------------------------------------------

std::uint32_t read_be32(const unsigned char* bytes)
{
    return (std::uint32_t(bytes[0]) << 24)
        | (std::uint32_t(bytes[1]) << 16)
        | (std::uint32_t(bytes[2]) << 8)
        | std::uint32_t(bytes[3]);
}

/**
 * The QOI format (https://qoiformat.org/qoi-specification.pdf), strictly: the data must end with
 * the end marker right after the last pixel.
 */
DecodeResult decode_qoi(const std::string_view data, const DecodeLimits& limits)
{
    const auto* bytes{reinterpret_cast<const unsigned char*>(data.data())};
    if (data.size() < QOI_HEADER_SIZE + QOI_END.size()) {
        return DecodeResult{.error = "Invalid QOI data: the data is truncated"};
    }
    const std::uint32_t width{read_be32(bytes + 4)};
    const std::uint32_t height{read_be32(bytes + 8)};
    const unsigned char channels{bytes[12]};
    const unsigned char colorspace{bytes[13]};
    if ((channels != 3 && channels != 4) || colorspace > 1) {
        return DecodeResult{.error = "Invalid QOI data: invalid header"};
    }
    if (std::optional<DecodeResult> refused{check_size(width, height, 0, limits)}) {
        return std::move(*refused);
    }
    Domain::Image image{Domain::PixelFormat::RGBA8, int(width), int(height)};
    unsigned char* out{image.pixels.data()};
    std::array<std::array<unsigned char, 4>, 64> index{};
    std::array<unsigned char, 4> pixel{0, 0, 0, 255};
    // The chunks end before the end marker.
    const std::size_t end{data.size() - QOI_END.size()};
    std::size_t position{QOI_HEADER_SIZE};
    std::uint32_t run{0};
    const auto truncated = []
    { return DecodeResult{.error = "Invalid QOI data: the data is truncated"}; };
    const std::uint64_t count{std::uint64_t(width) * height};
    for (std::uint64_t i = 0; i < count; ++i) {
        if (i % (std::uint64_t(POLL_ROWS) * width) == 0 && should_stop(limits)) {
            return stopped();
        }
        if (run > 0) {
            --run;
        } else {
            if (position >= end) {
                return truncated();
            }
            const unsigned char tag{bytes[position++]};
            if (tag == 0xfe || tag == 0xff) {
                const std::size_t size{tag == 0xfe ? 3u : 4u};
                if (end - position < size) {
                    return truncated();
                }
                std::copy_n(bytes + position, size, pixel.begin());
                position += size;
            } else {
                switch (tag >> 6) {
                case 0: // QOI_OP_INDEX
                    pixel = index[tag];
                    break;
                case 1: // QOI_OP_DIFF
                    pixel[0] = static_cast<unsigned char>(pixel[0] + ((tag >> 4) & 0x03) - 2);
                    pixel[1] = static_cast<unsigned char>(pixel[1] + ((tag >> 2) & 0x03) - 2);
                    pixel[2] = static_cast<unsigned char>(pixel[2] + (tag & 0x03) - 2);
                    break;
                case 2: { // QOI_OP_LUMA
                    if (position >= end) {
                        return truncated();
                    }
                    const unsigned char next{bytes[position++]};
                    const int green{(tag & 0x3f) - 32};
                    pixel[0] =
                        static_cast<unsigned char>(pixel[0] + green - 8 + ((next >> 4) & 0x0f));
                    pixel[1] = static_cast<unsigned char>(pixel[1] + green);
                    pixel[2] = static_cast<unsigned char>(pixel[2] + green - 8 + (next & 0x0f));
                    break;
                }
                default: // QOI_OP_RUN
                    run = tag & 0x3f;
                    break;
                }
            }
            index[(pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64] = pixel;
        }
        std::copy(pixel.begin(), pixel.end(), out + i * 4);
    }
    if (run > 0 || position != end || std::memcmp(bytes + end, QOI_END.data(), QOI_END.size()) != 0)
    {
        return DecodeResult{
            .error = "Invalid QOI data: the pixel data does not end with the end marker"
        };
    }
    return DecodeResult{.image = std::move(image)};
}

} // namespace

std::optional<GCodeThumbnailsFormat> detect_image_format(const std::string_view data)
{
    if (starts_with(data, PNG_SIGNATURE.data(), PNG_SIGNATURE.size())) {
        return GCodeThumbnailsFormat::PNG;
    }
    if (data.size() >= 3
        && static_cast<unsigned char>(data[0]) == 0xff
        && static_cast<unsigned char>(data[1]) == 0xd8
        && static_cast<unsigned char>(data[2]) == 0xff)
    {
        return GCodeThumbnailsFormat::JPG;
    }
    if (starts_with(data, QOI_MAGIC.data(), QOI_MAGIC.size())) {
        return GCodeThumbnailsFormat::QOI;
    }
    return std::nullopt;
}

DecodeResult decode_image(const std::string_view data, const DecodeLimits& limits)
{
    const std::optional<GCodeThumbnailsFormat> format{detect_image_format(data)};
    if (!format) {
        return DecodeResult{.error = "Unknown image format, expected PNG, JPG or QOI data."};
    }
    switch (*format) {
    case GCodeThumbnailsFormat::PNG:
        return decode_png(data, limits);
    case GCodeThumbnailsFormat::JPG:
        return decode_jpg(data, limits);
    case GCodeThumbnailsFormat::QOI:
        return decode_qoi(data, limits);
    }
    return DecodeResult{.error = "Unknown image format."};
}

std::string encode_image(
    const unsigned char* rgba,
    const std::uint32_t width,
    const std::uint32_t height,
    const GCodeThumbnailsFormat format,
    const int jpg_quality
)
{
    if (rgba == nullptr
        || width == 0
        || height == 0
        || width > std::uint32_t(std::numeric_limits<int>::max())
        || height > std::uint32_t(std::numeric_limits<int>::max()))
    {
        throw std::runtime_error("The image to encode must have RGBA8 pixels.");
    }
    const int w{int(width)};
    const int h{int(height)};
    std::unique_ptr<CompressedImageBuffer> compressed;
    switch (format) {
    case GCodeThumbnailsFormat::JPG:
        compressed = compress_rgba_jpg(rgba, w, h, jpg_quality);
        break;
    case GCodeThumbnailsFormat::QOI:
        compressed = compress_rgba_qoi(rgba, w, h);
        break;
    case GCodeThumbnailsFormat::PNG:
    default:
        compressed = compress_rgba_png(rgba, w, h);
        break;
    }
    if (!compressed || compressed->data == nullptr || compressed->size == 0) {
        throw std::runtime_error("The image could not be encoded.");
    }
    return std::string{static_cast<const char*>(compressed->data), compressed->size};
}

std::string
encode_image(const Domain::Image& image, const GCodeThumbnailsFormat format, const int jpg_quality)
{
    if (image.format() != Domain::PixelFormat::RGBA8
        || image.width() <= 0
        || image.height() <= 0
        || image.pixels.size() != std::size_t(image.width()) * std::size_t(image.height()) * 4)
    {
        throw std::runtime_error("The image to encode must have RGBA8 pixels.");
    }
    return encode_image(
        image.pixels.data(),
        std::uint32_t(image.width()),
        std::uint32_t(image.height()),
        format,
        jpg_quality
    );
}

std::uint64_t encode_memory_bound(
    const std::uint32_t width,
    const std::uint32_t height,
    const GCodeThumbnailsFormat format
)
{
    if (width > std::uint32_t(std::numeric_limits<int>::max())
        || height > std::uint32_t(std::numeric_limits<int>::max()))
    {
        return std::numeric_limits<std::uint64_t>::max();
    }
    // The returned string is the copy of the data in the bound.
    return compress_rgba_memory_bound(int(width), int(height), format);
}

} // namespace Slic3r::GCodeThumbnails
