// Loads the built VST3 the way a DAW does.
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>

int main (int argc, char** argv)
{
    if (argc < 2) { std::cout << "usage: HostTest plugin.vst3" << std::endl; return 2; }
    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioPluginFormatManager fm;
    fm.addFormat (new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> found;
    juce::VST3PluginFormat().findAllTypesForFile (found, argv[1]);
    if (found.isEmpty()) { std::cout << "[FAIL] plug-in not found" << std::endl; return 1; }
    juce::String err;
    auto p = fm.createPluginInstance (*found[0], 48000.0, 256, err);
    if (p == nullptr) { std::cout << "[FAIL] " << err << std::endl; return 1; }
    p->setPlayConfigDetails (0, 2, 48000.0, 256);
    p->prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> b (2, 256);
    juce::MidiBuffer m;
    m.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
    p->processBlock (b, m);
    juce::MemoryBlock s;
    p->getStateInformation (s);
    p->setStateInformation (s.getData(), (int) s.getSize());
    auto* ed = p->createEditorIfNeeded();
    const bool ok = found[0]->isInstrument && s.getSize() > 0 && ed != nullptr && ed->getWidth() >= 1000;
    delete ed;
    p->releaseResources();
    p.reset();
    std::cout << (ok ? "[OK]   " : "[FAIL] ") << found[0]->name << " " << found[0]->version << " loads as an instrument, saves its state and opens its window" << std::endl;
    return ok ? 0 : 1;
}
