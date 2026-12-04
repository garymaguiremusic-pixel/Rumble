#pragma once

#include <juce_core/juce_core.h>
#include "DSP/RumbleChain.h"
#include "DSP/Blend.h"

/** JSON-friendly (juce::var) forms of the non-parameter state: chains and the clip curve.
    Used both by the plugin state and by preset files. */
namespace rstate
{
    juce::var chainToVar (const rumble::ChainSpec&);
    rumble::ChainSpec chainFromVar (const juce::var&);

    juce::var curveToVar (const rumble::ClipCurve&);
    rumble::ClipCurve curveFromVar (const juce::var&);

    /** A stable hash of any var (for "changed since loaded" checks). */
    juce::int64 hashVar (const juce::var&);
}
