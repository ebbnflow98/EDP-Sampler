// Gets REAPER's API when the plugin runs in REAPER as a VST3 (REAPER 5.02+ offers it to plugins).
#include "PluginProcessor.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wshadow-field-in-constructor", "-Wnon-virtual-dtor", "-Wpragma-pack", "-Wzero-as-null-pointer-constant", "-Wunused-parameter")
#include <pluginterfaces/base/ftypes.h>
#include <pluginterfaces/base/funknown.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

namespace reaper
{
    using namespace Steinberg;

    // from REAPER's SDK (reaper_vst3_interfaces.h)
    class IReaperHostApplication : public FUnknown
    {
    public:
        virtual void* PLUGIN_API getReaperApi (CStringA funcname) = 0;
        virtual void* PLUGIN_API getReaperParent (uint32 w) = 0;   // track (1), take (2), project (3), fxdsp (4), trackchan (5)
        virtual void* PLUGIN_API reaperExtended (uint32 call, void* parm1, void* parm2, void* parm3) = 0;
        static const FUID iid;
    };
    DECLARE_CLASS_IID (IReaperHostApplication, 0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C)
    DEF_CLASS_IID (IReaperHostApplication)
}

namespace
{
    struct Vst3Extensions final : juce::VST3ClientExtensions
    {
        explicit Vst3Extensions (SamplerProcessor& p) : proc (p) {}

        void setIHostApplication (Steinberg::FUnknown* ptr) override
        {
            if (ptr == nullptr) return;
            void* obj = nullptr;
            if (ptr->queryInterface (reaper::IReaperHostApplication::iid, &obj) == Steinberg::kResultOk && obj != nullptr)
            {
                auto* host = static_cast<reaper::IReaperHostApplication*> (obj);
                proc.reaper.lookup = [host] (const char* name) { return host->getReaperApi (name); };
                proc.reaper.parent = [host] (int w) { return host->getReaperParent ((Steinberg::uint32) w); };
            }
        }

        SamplerProcessor& proc;
    };
}

juce::VST3ClientExtensions* SamplerProcessor::getVST3ClientExtensions()
{
    if (vst3Extensions == nullptr) vst3Extensions = std::make_unique<Vst3Extensions> (*this);
    return vst3Extensions.get();
}
