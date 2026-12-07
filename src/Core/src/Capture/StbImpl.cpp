// Single compilation unit for stb image implementations.
// These macros must be defined in exactly ONE .cpp file.

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4244 4996)
#endif

#include <stb_image.h>
#include <stb_image_write.h>

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <Capture/ScreenCapture.hpp>
#include <vector>

namespace eighty::jpeg
{

    static void WriteToVector(void* context, void* data, int size)
    {
        auto* out = static_cast<std::vector<uint8_t>*>(context);
        auto* bytes = static_cast<const uint8_t*>(data);
        out->insert(out->end(), bytes, bytes + size);
    }

    std::vector<uint8_t> Encode(const uint8_t* rgb, int w, int h, int quality)
    {
        std::vector<uint8_t> result;
        result.reserve(w * h / 4);  // rough estimate
        stbi_write_jpg_to_func(WriteToVector, &result, w, h, 3, rgb, quality);
        return result;
    }

    std::vector<uint8_t> Decode(const uint8_t* data, int len, int& w, int& h)
    {
        int comp = 0;
        uint8_t* pixels = stbi_load_from_memory(data, len, &w, &h, &comp, 3);
        if (!pixels) return {};

        std::vector<uint8_t> result(pixels, pixels + w * h * 3);
        stbi_image_free(pixels);
        return result;
    }

} // namespace eighty::jpeg
