#ifndef FRAMEWORK_HPP
#define FRAMEWORK_HPP

#include <Dependency.hpp>
#include <Engine.hpp>

#ifndef EIGHTY_HEADLESS
#include <App/App.hpp>
#include <App/SDL2App.hpp>
#include <Graphics/Rendering.hpp>
#include <Graphics/Rendering/Entities/Camera.hpp>
#include <Transform.hpp>

CEREAL_REGISTER_TYPE(eighty::Camera);
CEREAL_REGISTER_TYPE(eighty::Renderable);
CEREAL_REGISTER_POLYMORPHIC_RELATION(eighty::Renderable, eighty::Camera)
#endif

#endif
