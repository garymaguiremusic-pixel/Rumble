#include "ChainState.h"

using namespace juce;

namespace rstate
{
    var chainToVar (const rumble::ChainSpec& c)
    {
        auto* o = new DynamicObject();
        o->setProperty ("active", c.active);
        o->setProperty ("name", String (c.name));
        o->setProperty ("seed", (int64) c.seed);
        o->setProperty ("trim", (double) c.trimDb);

        Array<var> modules;
        for (auto& m : c.modules)
        {
            auto* mo = new DynamicObject();
            const auto& info = rumble::moduleInfo (m.type);
            mo->setProperty ("type", String (info.id));
            mo->setProperty ("bypass", m.bypassed);
            auto* values = new DynamicObject();
            for (int p = 0; p < info.numParams; ++p)
                values->setProperty (info.params[(size_t) p].id, (double) m.values[(size_t) p]);
            mo->setProperty ("values", var (values));
            modules.add (var (mo));
        }
        o->setProperty ("modules", modules);
        return var (o);
    }

    rumble::ChainSpec chainFromVar (const var& v)
    {
        rumble::ChainSpec c;
        if (! v.isObject())
            return c;
        c.active = (bool) v.getProperty ("active", false);
        c.name = v.getProperty ("name", "Init").toString().toStdString();
        c.seed = (std::uint32_t) (int64) v.getProperty ("seed", 0);
        c.trimDb = jlimit (-24.0f, 24.0f, (float) (double) v.getProperty ("trim", 0.0));

        if (auto* arr = v.getProperty ("modules", var()).getArray())
            for (auto& mv : *arr)
            {
                bool ok = false;
                const auto type = rumble::moduleTypeFromId (mv.getProperty ("type", "").toString().toStdString(), &ok);
                if (! ok || (int) c.modules.size() >= rumble::kMaxModules)
                    continue;
                auto m = rumble::ModuleSpec::make (type);
                m.bypassed = (bool) mv.getProperty ("bypass", false);
                const auto& info = rumble::moduleInfo (type);
                const auto values = mv.getProperty ("values", var());
                for (int p = 0; p < info.numParams; ++p)
                {
                    const auto& pi = info.params[(size_t) p];
                    if (values.hasProperty (pi.id))
                        m.values[(size_t) p] = (float) jlimit ((double) pi.min, (double) pi.max,
                                                               std::round ((double) values.getProperty (pi.id, pi.def)));
                }
                c.modules.push_back (m);
            }
        return c;
    }

    var curveToVar (const rumble::ClipCurve& c)
    {
        Array<var> a;
        for (float v : c)
            a.add (std::round (v * 10000.0) / 10000.0);
        return a;
    }

    rumble::ClipCurve curveFromVar (const var& v)
    {
        auto c = rumble::defaultClipCurve();
        if (auto* a = v.getArray(); a != nullptr && a->size() == rumble::kCurvePoints)
            for (int i = 0; i < rumble::kCurvePoints; ++i)
                c[(size_t) i] = jlimit (0.0f, 1.0f, (float) (double) (*a)[i]);
        return c;
    }

    int64 hashVar (const var& v)
    {
        return JSON::toString (v, true).hashCode64();
    }
}
