// A picture Qt cannot read (HEIC from an iPhone) as a JPEG, through the
// libvips libsession uses (its loader whitelist applies). No Qt here: glib's
// headers have members named "signals", Qt's keyword.
#include <session/image/vips.hpp>
#include <vips/vips.h>

#include <stdexcept>
#include <string>

bool sessionJpegCopy(const std::string &from, const std::string &to, std::string &error)
{
    try {
        session::image::init();
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
    auto failed = [&](const char *what) {
        error = std::string(what) + ": " + vips_error_buffer();
        vips_error_clear();
        return false;
    };
    VipsImage *in = vips_image_new_from_file(from.c_str(), nullptr);
    if (!in)
        return failed("load");
    // upright, as the phone took it
    VipsImage *upright = nullptr;
    const int r = vips_autorot(in, &upright, nullptr);
    g_object_unref(in);
    if (r)
        return failed("rotate");
    const int w = vips_jpegsave(upright, to.c_str(), "Q", 90, nullptr);
    g_object_unref(upright);
    if (w)
        return failed("save");
    return true;
}
