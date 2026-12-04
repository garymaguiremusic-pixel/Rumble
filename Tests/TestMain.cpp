// The test runner's main: JUCE is set up before the first test and shut down before main
// returns (a static initialiser would be torn down after JUCE's own statics, which crashes
// on exit on Windows).
#include <catch2/catch_session.hpp>
#include <juce_events/juce_events.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    return Catch::Session().run (argc, argv);
}
