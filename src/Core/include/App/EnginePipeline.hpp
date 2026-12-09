#ifndef ENGINE_PIPELINE_HPP
#define ENGINE_PIPELINE_HPP

#ifndef EIGHTY_HEADLESS
#include <Input/PlayerInput.hpp>
#endif

namespace eighty
{
    class EnginePipeline
    {
    public:
        EnginePipeline() = default;
        virtual ~EnginePipeline() = default;

        virtual void          Init() = 0;
        virtual void          Update() = 0;
        virtual void          PrepareFrame() = 0;
        virtual void          PresentFrame() = 0;
#ifndef EIGHTY_HEADLESS
        virtual PlayerInput * GetInputSystem() = 0;
#endif
    };
} // namespace eighty

#endif