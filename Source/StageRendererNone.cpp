#include "StageRenderer.h"

// Windows and Linux: no 3D stage view yet (its drawing is Metal, StageRendererMac.mm). The stage view doesn't offer it.

namespace sl::stage3d
{

bool Renderer::available() { return false; }

std::unique_ptr<Renderer> Renderer::create (std::string& error)
{
    error = "the 3D view isn't there yet on this system";
    return nullptr;
}

} // namespace sl::stage3d
